#pragma once

#include <cstdint>
#include <vector>

// FFmpeg 前向声明 (避免头文件暴露)
extern "C" {
typedef struct AVCodecContext AVCodecContext;
typedef struct AVFrame AVFrame;
typedef struct AVPacket AVPacket;
}

namespace gamestream {

/// 编解码器族标识
enum class CodecFamily {
    H264,
    H265,
    AV1,
    Unknown,
};

/// 瓦片数据包头部 (网络传输用，与 Android 端 24 字节对齐)
#pragma pack(push, 1)
struct TilePacketHeader {
    uint32_t frame_id;          ///< 帧 ID (与 Android UInt frameId 对齐)
    uint16_t tile_index;        ///< 瓦片序号 (与 Android UShort tileIndex 对齐)
    uint16_t tile_col;          ///< 瓦片列索引 (与 Android UShort tileCol 对齐)
    uint16_t tile_row;          ///< 瓦片行索引 (与 Android UShort tileRow 对齐)
    uint16_t flags;             ///< 标志位: bit0=关键帧, bit1=最后包
    uint32_t data_size;         ///< 负载数据大小
    uint64_t timestamp_us;      ///< 时间戳 (微秒)
};
#pragma pack(pop)

/// NACK 重传请求包
#pragma pack(push, 1)
struct NackPacket {
    uint8_t  frame_index;       ///< 缺失帧序号
    uint8_t  tile_col;          ///< 缺失瓦片列
    uint8_t  tile_row;          ///< 缺失瓦片行
    uint16_t start_seq;         ///< 缺失起始包序号
    uint16_t end_seq;           ///< 缺失结束包序号
};
#pragma pack(pop)

/// 网络统计信息
struct NetworkStats {
    float    rtt_ms          = 0.0f;    ///< 往返延迟 (毫秒)
    float    packet_loss     = 0.0f;    ///< 丢包率 (0.0 ~ 1.0)
    uint32_t bytes_sent      = 0;       ///< 已发送字节数
    uint32_t bytes_received  = 0;       ///< 已接收字节数
    uint32_t packets_sent    = 0;       ///< 已发送包数
    uint32_t packets_lost    = 0;       ///< 丢失包数
    uint32_t packets_retrans = 0;       ///< 重传包数
    float    bandwidth_kbps  = 0.0f;    ///< 估计带宽 (kbps)
};

/// 编码帧输出
struct EncodedFrame {
    std::vector<uint8_t> data;          ///< 编码后的数据
    bool     is_keyframe    = false;    ///< 是否为关键帧
    int64_t  pts            = 0;        ///< 显示时间戳
    int64_t  dts            = 0;        ///< 解码时间戳
};

} // namespace gamestream

// ============================================================================
// 预测渲染模块类型定义
// ============================================================================

namespace gamestream {

/// 运动向量 (像素级位移)
struct MotionVector {
    float dx = 0.0f;  ///< 水平位移 (像素)
    float dy = 0.0f;  ///< 垂直位移 (像素)
};

/// IMU 传感器采样数据
struct IMUSample {
    float gyro_x = 0.0f;      ///< 陀螺仪 X 轴角速度 (弧度/秒)
    float gyro_y = 0.0f;      ///< 陀螺仪 Y 轴角速度 (弧度/秒)
    float gyro_z = 0.0f;      ///< 陀螺仪 Z 轴角速度 (弧度/秒)
    float accel_x = 0.0f;     ///< 加速度计 X 轴 (m/s^2)
    float accel_y = 0.0f;     ///< 加速度计 Y 轴 (m/s^2)
    float accel_z = 0.0f;     ///< 加速度计 Z 轴 (m/s^2)
    double timestamp_us = 0.0; ///< 采样时间戳 (微秒)
};

/// 注视点 (归一化坐标)
struct GazePoint {
    float x = 0.5f;          ///< 归一化 X 坐标 [0, 1]
    float y = 0.5f;          ///< 归一化 Y 坐标 [0, 1]
    float confidence = 0.5f; ///< 置信度 [0, 1]
};

/// AI 超分辨率模型类型
enum class AISRModel {
    NONE = 0,         ///< 禁用超分辨率
    ESRGAN_LITE = 1,  ///< 轻量 ESRGAN (1.5x)
    REAL_ESRGAN = 2,  ///< Real-ESRGAN (1.5x)
    FSRCNNX = 3,      ///< FSRCNNX (2.0x)
};

/// 渲染管线配置
struct RenderConfig {
    bool enable_motion_prediction = true;   ///< 启用运动预测
    bool enable_time_warp = true;           ///< 启用时间扭曲
    bool enable_gaze_tracking = true;       ///< 启用注视追踪
    AISRModel sr_model = AISRModel::NONE;   ///< 超分辨率模型
    float prediction_ms = 8.0f;             ///< 预测时间 (毫秒)
    float motion_blend = 0.5f;              ///< 运动预测混合比例
    uint32_t target_width = 1280;           ///< 目标渲染宽度
    uint32_t target_height = 720;           ///< 目标渲染高度
};

} // namespace gamestream
