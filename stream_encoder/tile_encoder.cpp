#include "tile_encoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
#include <libavutil/imgutils.h>
}

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace gamestream {

// ============================================================================
// 静态成员定义
// ============================================================================

/// 全局 PTS 计数器，所有 TileEncoder 实例共享，确保时间戳唯一递增
std::atomic<int64_t> TileEncoder::global_pts_counter_{0};

// ============================================================================
// 构造 / 析构
// ============================================================================

TileEncoder::TileEncoder()
    : codec_ctx_(nullptr)
    , frame_(nullptr)
    , packet_(nullptr)
    , tile_w_(0)
    , tile_h_(0)
{
}

TileEncoder::~TileEncoder()
{
    destroy();
}

// ============================================================================
// 公共接口
// ============================================================================

bool TileEncoder::init(const StreamConfig& config,
                       uint32_t tile_w, uint32_t tile_h,
                       uint32_t tile_cols, uint32_t tile_rows)
{
    if (codec_ctx_) {
        destroy();
    }

    tile_w_ = tile_w;
    tile_h_ = tile_h;

    // 自动选择硬件编码器: h264_nvenc -> h264_amf -> h264_qsv -> CPU 回退
    const char* encoder_candidates[] = {
        "h264_nvenc",
        "h264_amf",
        "h264_qsv",
        "libx264",
    };

    for (const char* name : encoder_candidates) {
        if (init_with_encoder(name, config, tile_w, tile_h)) {
            return true;
        }
        destroy();
    }

    return false;
}

void TileEncoder::destroy()
{
    // RAII 风格安全释放，允许重复调用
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

    yuv_buffer_.clear();
    yuv_buffer_.shrink_to_fit();
    tile_w_ = 0;
    tile_h_ = 0;
}

bool TileEncoder::encode_tile(const uint8_t* rgba_data,
                              uint32_t pitch,
                              uint32_t tile_col,
                              uint32_t tile_row,
                              std::vector<uint8_t>& output)
{
    if (!codec_ctx_ || !frame_) {
        return false;
    }

    // RGBA -> YUV420P 色彩空间转换 (BT.601)
    yuv_buffer_.resize(tile_w_ * tile_h_ * 3 / 2);
    convert_rgba_to_yuv420p(rgba_data, pitch, tile_w_, tile_h_, yuv_buffer_.data());

    // 设置帧数据指针
    frame_->data[0] = yuv_buffer_.data();                            // Y 平面
    frame_->data[1] = yuv_buffer_.data() + tile_w_ * tile_h_;       // U 平面
    frame_->data[2] = yuv_buffer_.data() + tile_w_ * tile_h_ * 5 / 4; // V 平面

    // 设置全局递增 PTS
    frame_->pts = global_pts_counter_.fetch_add(1, std::memory_order_relaxed);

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

        // 追加编码数据到输出
        output.insert(output.end(),
                      packet_->data,
                      packet_->data + packet_->size);

        av_packet_unref(packet_);
    }

    return !output.empty();
}

uint32_t TileEncoder::get_tile_width() const
{
    return tile_w_;
}

uint32_t TileEncoder::get_tile_height() const
{
    return tile_h_;
}

bool TileEncoder::is_initialized() const
{
    return (codec_ctx_ != nullptr);
}

// ============================================================================
// 私有方法 —— 编码器初始化
// ============================================================================

bool TileEncoder::init_with_encoder(const std::string& encoder_name,
                                    const StreamConfig& config,
                                    uint32_t width, uint32_t height)
{
    const AVCodec* codec = avcodec_find_encoder_by_name(encoder_name.c_str());
    if (!codec) {
        return false;
    }

    codec_ctx_ = avcodec_alloc_context3(codec);
    if (!codec_ctx_) {
        return false;
    }

    // 基本参数
    codec_ctx_->width    = static_cast<int>(width);
    codec_ctx_->height   = static_cast<int>(height);
    codec_ctx_->time_base = {1, static_cast<int>(config.target_fps)};
    codec_ctx_->framerate = {static_cast<int>(config.target_fps), 1};

    // 瓦片编码关键参数:
    // gop_size=1: 每个瓦片都是独立 I 帧，无需参考其他帧
    // max_b_frames=0: 不使用 B 帧，降低延迟
    codec_ctx_->gop_size     = 1;
    codec_ctx_->max_b_frames = 0;
    codec_ctx_->pix_fmt      = AV_PIX_FMT_YUV420P;

    // 根据编码器类型设置专用参数
    if (encoder_name == "h264_nvenc") {
        // NVENC 低延迟配置
        av_opt_set(codec_ctx_->priv_data, "preset",    "p1",        0);
        av_opt_set(codec_ctx_->priv_data, "tune",      "ll",        0);
        av_opt_set(codec_ctx_->priv_data, "rc",        "cqp",       0);
        av_opt_set(codec_ctx_->priv_data, "multipass", "disabled",  0);
        av_opt_set_int(codec_ctx_->priv_data, "qp", config.qp, 0);
        codec_ctx_->profile = FF_PROFILE_H264_HIGH;
    } else if (encoder_name == "h264_amf") {
        // AMF 低延迟配置
        av_opt_set(codec_ctx_->priv_data, "usage", "lowlatency", 0);
        int qp_i = (config.qp > 3) ? (config.qp - 3) : 0;
        av_opt_set_int(codec_ctx_->priv_data, "qp_i", qp_i, 0);
        av_opt_set_int(codec_ctx_->priv_data, "qp_p", config.qp, 0);
        codec_ctx_->profile = FF_PROFILE_H264_HIGH;
    } else if (encoder_name == "h264_qsv") {
        // QSV 配置
        av_opt_set(codec_ctx_->priv_data, "preset", "veryfast", 0);
        av_opt_set(codec_ctx_->priv_data, "rc",     "cqp",      0);
        av_opt_set_int(codec_ctx_->priv_data, "qp", config.qp, 0);
        codec_ctx_->profile = FF_PROFILE_H264_HIGH;
    } else if (encoder_name == "libx264") {
        // x264 软编码配置
        av_opt_set(codec_ctx_->priv_data, "preset", "ultrafast",   0);
        av_opt_set(codec_ctx_->priv_data, "tune",   "zerolatency", 0);
        av_opt_set_int(codec_ctx_->priv_data, "qp", config.qp, 0);
        codec_ctx_->profile = FF_PROFILE_H264_HIGH;
    }

    // 尝试打开编码器
    if (avcodec_open2(codec_ctx_, codec, nullptr) < 0) {
        avcodec_free_context(&codec_ctx_);
        codec_ctx_ = nullptr;
        return false;
    }

    // 分配帧和包
    frame_  = av_frame_alloc();
    packet_ = av_packet_alloc();
    if (!frame_ || !packet_) {
        destroy();
        return false;
    }

    // 设置帧格式 (YUV420P 分离平面)
    frame_->format = AV_PIX_FMT_YUV420P;
    frame_->width  = static_cast<int>(width);
    frame_->height = static_cast<int>(height);

    // 注意: 不分配帧缓冲区，因为 encode_tile 中直接指向 yuv_buffer_
    // 仅设置 linesize 供编码器参考
    frame_->linesize[0] = static_cast<int>(width);       // Y 行跨度
    frame_->linesize[1] = static_cast<int>(width) / 2;   // U 行跨度
    frame_->linesize[2] = static_cast<int>(width) / 2;   // V 行跨度

    return true;
}

// ============================================================================
// 私有方法 —— RGBA 转 YUV420P (BT.601)
// ============================================================================

void TileEncoder::convert_rgba_to_yuv420p(const uint8_t* rgba,
                                          uint32_t pitch,
                                          uint32_t w, uint32_t h,
                                          uint8_t* yuv)
{
    // BT.601 色彩空间转换系数
    // Y  =  0.299*R + 0.587*G + 0.114*B
    // U  = -0.169*R - 0.331*G + 0.500*B + 128
    // V  =  0.500*R - 0.419*G - 0.081*B + 128

    // 使用定点数优化 (16.16 格式)
    // Y 系数: 0.299*65536 = 19595, 0.587*65536 = 38470, 0.114*65536 = 7471
    // U 系数: -0.169*65536 = -11072, -0.331*65536 = -21710, 0.500*65536 = 32768
    // V 系数:  0.500*65536 = 32768, -0.419*65536 = -27440, -0.081*65536 = -5310

    const int32_t Y_R = 19595, Y_G = 38470, Y_B = 7471;
    const int32_t U_R = -11072, U_G = -21710, U_B = 32768;
    const int32_t V_R = 32768, V_G = -27440, V_B = -5310;

    uint8_t* y_plane = yuv;
    uint8_t* u_plane = yuv + w * h;
    uint8_t* v_plane = yuv + w * h * 5 / 4;

    // 逐像素转换 Y 平面
    for (uint32_t row = 0; row < h; ++row) {
        const uint8_t* src_row = rgba + row * pitch;
        uint8_t* dst_row = y_plane + row * w;

        for (uint32_t col = 0; col < w; ++col) {
            int32_t r = src_row[col * 4 + 0];
            int32_t g = src_row[col * 4 + 1];
            int32_t b = src_row[col * 4 + 2];

            // 计算 Y 值并限幅到 [0, 255]
            int32_t y = (Y_R * r + Y_G * g + Y_B * b + 32768) >> 16;
            dst_row[col] = static_cast<uint8_t>(
                std::clamp(y, static_cast<int32_t>(0), static_cast<int32_t>(255)));
        }
    }

    // 2x2 降采样计算 U/V 平面 (4:2:0 色度子采样)
    uint32_t chroma_w = w / 2;
    uint32_t chroma_h = h / 2;

    for (uint32_t cy = 0; cy < chroma_h; ++cy) {
        for (uint32_t cx = 0; cx < chroma_w; ++cx) {
            // 取 2x2 块的四个像素平均值
            uint32_t sx = cx * 2;
            uint32_t sy = cy * 2;

            const uint8_t* p00 = rgba + sy * pitch + sx * 4;
            const uint8_t* p01 = rgba + sy * pitch + (sx + 1) * 4;
            const uint8_t* p10 = rgba + (sy + 1) * pitch + sx * 4;
            const uint8_t* p11 = rgba + (sy + 1) * pitch + (sx + 1) * 4;

            // 取四个像素的 R/G/B 均值
            int32_t avg_r = (p00[0] + p01[0] + p10[0] + p11[0]) >> 2;
            int32_t avg_g = (p00[1] + p01[1] + p10[1] + p11[1]) >> 2;
            int32_t avg_b = (p00[2] + p01[2] + p10[2] + p11[2]) >> 2;

            // 计算 U 值
            int32_t u = (U_R * avg_r + U_G * avg_g + U_B * avg_b + 8388608) >> 16;
            u_plane[cy * chroma_w + cx] = static_cast<uint8_t>(
                std::clamp(u, static_cast<int32_t>(0), static_cast<int32_t>(255)));

            // 计算 V 值
            int32_t v = (V_R * avg_r + V_G * avg_g + V_B * avg_b + 8388608) >> 16;
            v_plane[cy * chroma_w + cx] = static_cast<uint8_t>(
                std::clamp(v, static_cast<int32_t>(0), static_cast<int32_t>(255)));
        }
    }
}

} // namespace gamestream
