#pragma once

#include <cstdint>
#include <string>
#include <vector>

// FFmpeg 前向声明
extern "C" {
typedef struct AVCodecContext AVCodecContext;
typedef struct AVFrame AVFrame;
typedef struct AVPacket AVPacket;
}

#include "../stream_core/stream_config.h"

namespace gamestream {

/// 硬件编码器 —— 支持 NVENC / AMF / QSV / CPU 软编码回退
/// 支持 H.264、H.265 (HEVC)、AV1 三种编解码器类型
class HardwareEncoder {
public:
    HardwareEncoder();
    ~HardwareEncoder();

    // 禁止拷贝
    HardwareEncoder(const HardwareEncoder&) = delete;
    HardwareEncoder& operator=(const HardwareEncoder&) = delete;

    /// 初始化编码器，根据 config.codec 依次尝试硬件编码器
    /// @param config  串流配置 (包含码率、QP、FPS、GOP 等)
    /// @param width   视频帧宽度
    /// @param height  视频帧高度
    /// @return 成功返回 true
    bool init(const StreamConfig& config, uint32_t width, uint32_t height);

    /// 销毁编码器，释放所有资源
    void destroy();

    /// 编码一帧 YUV 数据 (分离平面格式)
    /// @param y_plane   Y 平面数据指针
    /// @param u_plane   U 平面数据指针
    /// @param v_plane   V 平面数据指针
    /// @param y_pitch   Y 平面行跨度 (字节)
    /// @param uv_pitch  U/V 平面行跨度 (字节)
    /// @param output    [输出] 编码后的数据
    /// @return 成功返回 true
    bool encode_frame(const uint8_t* y_plane,
                      const uint8_t* u_plane,
                      const uint8_t* v_plane,
                      uint32_t y_pitch,
                      uint32_t uv_pitch,
                      std::vector<uint8_t>& output);

    /// 获取 FFmpeg 编码器上下文 (供零拷贝互操作等高级用途)
    AVCodecContext* get_context() const;

    /// 编码器是否已初始化
    bool is_initialized() const;

    /// 获取当前编码器名称 (如 "h264_nvenc")
    const char* get_encoder_name() const;

private:
    AVCodecContext* codec_ctx_    = nullptr;   ///< FFmpeg 编码器上下文
    AVFrame*        frame_        = nullptr;   ///< FFmpeg 帧对象
    AVPacket*       packet_       = nullptr;   ///< FFmpeg 包对象
    std::string     encoder_name_;             ///< 当前使用的编码器名称
    bool            initialized_  = false;     ///< 初始化标志
};

} // namespace gamestream
