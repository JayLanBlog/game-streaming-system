#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

// FFmpeg 前向声明
extern "C" {
typedef struct AVCodecContext AVCodecContext;
typedef struct AVFrame AVFrame;
typedef struct AVPacket AVPacket;
}

#include "../stream_core/stream_config.h"

namespace gamestream {

/// 瓦片编码器 —— 将单个 RGBA 瓦片编码为独立码流
/// 每个瓦片独立编码为 I 帧 (gop_size=1)，便于独立解码和按需传输
class TileEncoder {
public:
    TileEncoder();
    ~TileEncoder();

    // 禁止拷贝
    TileEncoder(const TileEncoder&) = delete;
    TileEncoder& operator=(const TileEncoder&) = delete;

    /// 初始化瓦片编码器
    /// @param config    串流配置
    /// @param tile_w    瓦片宽度 (像素)
    /// @param tile_h    瓦片高度 (像素)
    /// @param tile_cols 瓦片列数
    /// @param tile_rows 瓦片行数
    /// @return 成功返回 true
    bool init(const StreamConfig& config,
              uint32_t tile_w, uint32_t tile_h,
              uint32_t tile_cols, uint32_t tile_rows);

    /// 销毁编码器，释放所有资源
    void destroy();

    /// 编码单个 RGBA 瓦片
    /// 内部执行 RGBA → YUV420P (BT.601) 转换，然后编码
    /// @param rgba_data  RGBA 像素数据 (行优先)
    /// @param pitch      行跨度 (字节)
    /// @param tile_col   瓦片列索引
    /// @param tile_row   瓦片行索引
    /// @param output     [输出] 编码后的数据
    /// @return 成功返回 true
    bool encode_tile(const uint8_t* rgba_data,
                     uint32_t pitch,
                     uint32_t tile_col,
                     uint32_t tile_row,
                     std::vector<uint8_t>& output);

    /// 获取瓦片宽度
    uint32_t get_tile_width() const;

    /// 获取瓦片高度
    uint32_t get_tile_height() const;

    /// 编码器是否已初始化
    bool is_initialized() const;

private:
    /// 尝试使用指定编码器名称初始化
    bool init_with_encoder(const std::string& encoder_name,
                           const StreamConfig& config,
                           uint32_t width, uint32_t height);

    /// RGBA 转 YUV420P (BT.601 色彩空间)
    /// @param rgba   输入 RGBA 数据
    /// @param pitch  输入行跨度
    /// @param w      宽度
    /// @param h      高度
    /// @param yuv    输出 YUV420P 数据 (大小至少 w*h*3/2)
    static void convert_rgba_to_yuv420p(const uint8_t* rgba,
                                        uint32_t pitch,
                                        uint32_t w, uint32_t h,
                                        uint8_t* yuv);

    AVCodecContext* codec_ctx_    = nullptr;   ///< FFmpeg 编码器上下文
    AVFrame*        frame_        = nullptr;   ///< FFmpeg 帧对象
    AVPacket*       packet_       = nullptr;   ///< FFmpeg 包对象
    uint32_t        tile_w_       = 0;         ///< 瓦片宽度
    uint32_t        tile_h_       = 0;         ///< 瓦片高度
    std::vector<uint8_t> yuv_buffer_;           ///< YUV 转换缓冲区

    /// 全局 PTS 计数器 (所有 TileEncoder 实例共享)
    static std::atomic<int64_t> global_pts_counter_;
};

} // namespace gamestream
