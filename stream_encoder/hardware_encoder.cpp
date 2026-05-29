#include "hardware_encoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

#include <cstring>
#include <stdexcept>

namespace gamestream {

// ============================================================================
// 构造 / 析构
// ============================================================================

HardwareEncoder::HardwareEncoder()
    : codec_ctx_(nullptr)
    , frame_(nullptr)
    , packet_(nullptr)
    , initialized_(false)
{
}

HardwareEncoder::~HardwareEncoder()
{
    destroy();
}

// ============================================================================
// 公共接口
// ============================================================================

bool HardwareEncoder::init(const StreamConfig& config, uint32_t width, uint32_t height)
{
    // 如果已初始化，先销毁
    if (initialized_) {
        destroy();
    }

    // 根据 CodecType 直接映射到编码器名称
    const char* encoder_name = nullptr;

    switch (config.codec) {
        case StreamConfig::CodecType::H264_NVENC:
            encoder_name = "h264_nvenc"; break;
        case StreamConfig::CodecType::H264_AMF:
            encoder_name = "h264_amf"; break;
        case StreamConfig::CodecType::H264_QSV:
            encoder_name = "h264_qsv"; break;
        case StreamConfig::CodecType::H265_NVENC:
            encoder_name = "hevc_nvenc"; break;
        case StreamConfig::CodecType::AV1_NVENC:
            encoder_name = "av1_nvenc"; break;
        case StreamConfig::CodecType::H264_CPU:
        default:
            encoder_name = "libx264"; break;
    }

    const AVCodec* codec = avcodec_find_encoder_by_name(encoder_name);
    if (!codec) {
        // 回退到 CPU
        codec = avcodec_find_encoder(AV_CODEC_ID_H264);
        if (!codec) return false;
    }

    codec_ctx_ = avcodec_alloc_context3(codec);
    if (!codec_ctx_) return false;

    codec_ctx_->width = width;
    codec_ctx_->height = height;
    codec_ctx_->time_base = { 1, config.target_fps };
    codec_ctx_->framerate = { config.target_fps, 1 };

    // 根据是否硬件编码设置像素格式
    bool is_hw = (config.codec != StreamConfig::CodecType::H264_CPU);
    codec_ctx_->pix_fmt = is_hw ? AV_PIX_FMT_NV12 : AV_PIX_FMT_YUV420P;

    if (!is_hw) {
        codec_ctx_->bit_rate = config.bitrate;
    }

    codec_ctx_->gop_size = config.gop_size;
    codec_ctx_->max_b_frames = config.max_b_frames;

    // 通用低延迟参数
    if (is_hw) {
        // 硬件编码器参数
        av_opt_set(codec_ctx_->priv_data, "preset", "p1", 0);
        av_opt_set(codec_ctx_->priv_data, "tune", "ll", 0);
        av_opt_set(codec_ctx_->priv_data, "rc", "cqp", 0);
        av_opt_set_int(codec_ctx_->priv_data, "qp", config.qp, 0);
        av_opt_set_int(codec_ctx_->priv_data, "rc-lookahead", config.rc_lookahead, 0);
        av_opt_set(codec_ctx_->priv_data, "multipass", "disabled", 0);
    } else {
        // CPU 编码器参数
        av_opt_set(codec_ctx_->priv_data, "preset", "ultrafast", 0);
        av_opt_set(codec_ctx_->priv_data, "tune", "zerolatency", 0);
    }

    codec_ctx_->thread_count = 0;  // 自动

    if (avcodec_open2(codec_ctx_, codec, nullptr) < 0) {
        reshade::log::message(reshade::log::level::error, "编码器初始化失败: %s", encoder_name);
        return false;
    }

    frame_ = av_frame_alloc();
    if (!frame_) {
        reshade::log::message(reshade::log::level::error, "av_frame_alloc 分配失败");
        return false;
    }

    packet_ = av_packet_alloc();
    if (!packet_) {
        reshade::log::message(reshade::log::level::error, "av_packet_alloc 分配失败");
        av_frame_free(&frame_);
        frame_ = nullptr;
        return false;
    }

    frame_->format = codec_ctx_->pix_fmt;
    frame_->width = codec_ctx_->width;
    frame_->height = codec_ctx_->height;

    encoder_name_ = encoder_name;
    initialized_ = true;

    reshade::log::message(reshade::log::level::info, "编码器初始化成功: %s (%ux%u)", encoder_name, width, height);
    return true;
}

void HardwareEncoder::destroy()
{
    // 安全释放 FFmpeg 资源 (RAII 风格，允许重复调用)
    if (frame_) {
        av_frame_free(&frame_);
        frame_ = nullptr;
    }
    if (packet_) {
        av_packet_free(&packet_);
        packet_ = nullptr;
    }
    if (codec_ctx_) {
        avcodec_free_context(&codec_ctx_);
        codec_ctx_ = nullptr;
    }

    encoder_name_.clear();
    initialized_ = false;
}

bool HardwareEncoder::encode_frame(const uint8_t* y_plane,
                                   const uint8_t* u_plane,
                                   const uint8_t* v_plane,
                                   uint32_t y_pitch,
                                   uint32_t uv_pitch,
                                   std::vector<uint8_t>& output)
{
    if (!initialized_ || !codec_ctx_ || !frame_) {
        return false;
    }

    // 设置 Y 平面
    frame_->data[0]     = const_cast<uint8_t*>(y_plane);
    frame_->linesize[0] = static_cast<int>(y_pitch);

    // 设置 U/V 平面
    if (codec_ctx_->pix_fmt == AV_PIX_FMT_NV12) {
        // NV12: 交错 UV 平面
        frame_->data[1]     = const_cast<uint8_t*>(u_plane);
        frame_->linesize[1] = static_cast<int>(uv_pitch);
    } else {
        // YUV420P: 分离 U/V 平面
        frame_->data[1]     = const_cast<uint8_t*>(u_plane);
        frame_->linesize[1] = static_cast<int>(uv_pitch);
        frame_->data[2]     = const_cast<uint8_t*>(v_plane);
        frame_->linesize[2] = static_cast<int>(uv_pitch);
    }

    frame_->pts = av_rescale_q(av_gettime(), {1, AV_TIME_BASE}, codec_ctx_->time_base);

    // 发送帧到编码器
    int ret = avcodec_send_frame(codec_ctx_, frame_);
    if (ret < 0) {
        return false;
    }

    // 接收编码后的包
    output.clear();
    while (ret >= 0) {
        ret = avcodec_receive_packet(codec_ctx_, packet_);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) {
            break;
        }
        if (ret < 0) {
            return false;
        }

        // 将包数据追加到输出
        output.insert(output.end(),
                      packet_->data,
                      packet_->data + packet_->size);

        av_packet_unref(packet_);
    }

    return !output.empty();
}

AVCodecContext* HardwareEncoder::get_context() const
{
    return codec_ctx_;
}

bool HardwareEncoder::is_initialized() const
{
    return initialized_;
}

const char* HardwareEncoder::get_encoder_name() const
{
    return encoder_name_.c_str();
}

} // namespace gamestream
