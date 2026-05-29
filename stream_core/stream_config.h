/**
 * @file stream_config.h
 * @brief 串流配置 - 编码器、网络与分片参数
 *
 * 本文件定义了游戏串流系统的核心配置结构体 StreamConfig，
 * 包含视频编码参数、目标设备地址、分片策略和传输模式等。
 * 所有参数均设有合理默认值，并提供校验与辅助查询方法。
 */

#ifndef GAMESTREAM_STREAM_CONFIG_H
#define GAMESTREAM_STREAM_CONFIG_H

#include "stream_types.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace gamestream {

// ============================================================================
// 编码器类型枚举
// ============================================================================

/**
 * @brief 硬件/软件编码器类型枚举
 *
 * 涵盖 NVIDIA NVENC、AMD AMF、Intel QSV 硬件编码器
 * 以及 CPU 软件编码器，支持 H.264、H.265 和 AV1 三种编码格式。
 */
enum class CodecType : uint8_t {
    H264_NVENC = 0,   ///< NVIDIA NVENC H.264 编码器
    H264_AMF = 1,     ///< AMD AMF H.264 编码器
    H264_QSV = 2,     ///< Intel Quick Sync Video H.264 编码器
    H264_CPU = 3,     ///< CPU 软件 H.264 编码器（libx264）
    H265_NVENC = 4,   ///< NVIDIA NVENC H.265 编码器
    AV1_NVENC = 5     ///< NVIDIA NVENC AV1 编码器
};

// ============================================================================
// 传输模式枚举
// ============================================================================

/**
 * @brief 网络传输模式枚举
 */
enum class TransportMode : uint8_t {
    UDP = 0,   ///< 标准 UDP 传输
    RIO = 1,   ///< RIO（Registered I/O）高性能传输
    MLO = 2    ///< MLO（Multi-Link Operation）多链路聚合传输
};

// ============================================================================
// 串流配置结构体
// ============================================================================

/**
 * @brief 串流核心配置
 *
 * 集中管理视频编码、网络传输和分片策略的全部参数。
 * 使用前应调用 validate() 进行参数合法性校验。
 */
struct StreamConfig {
    // ---- 视频参数 ----
    uint32_t target_width  = 1280;       ///< 目标视频宽度（像素）
    uint32_t target_height = 720;        ///< 目标视频高度（像素）
    uint32_t target_fps    = 60;         ///< 目标帧率
    uint32_t bitrate       = 12000000;   ///< 目标码率（比特/秒），默认 12 Mbps
    int32_t  qp            = 23;         ///< 量化参数（0-51，越小质量越高）

    // ---- 编码器 ----
    CodecType codec = CodecType::H264_NVENC;  ///< 编码器类型，默认 NVIDIA NVENC H.264

    // ---- 编码器高级参数 ----
    bool     zero_latency  = true;   ///< 零延迟模式（禁用 look-ahead 等延迟优化）
    int32_t  gop_size      = 30;     ///< GOP 大小（关键帧间隔）
    int32_t  max_b_frames  = 0;      ///< 最大 B 帧数量（0 表示禁用 B 帧）
    int32_t  rc_lookahead  = 0;      ///< 码率控制前瞻帧数（0 表示禁用）

    // ---- 网络参数 ----
    char     phone_ip[64]  = "192.168.1.100";  ///< 手机端 IP 地址
    uint16_t phone_port    = 9999;              ///< 手机端接收端口
    bool     enable_network = false;            ///< 是否启用网络传输

    // ---- 分片参数 ----
    uint32_t tile_cols = 4;   ///< 水平分片列数
    uint32_t tile_rows = 4;   ///< 垂直分片行数

    // ---- 传输模式 ----
    TransportMode transport = TransportMode::UDP;  ///< 传输模式，默认 UDP

    // ========================================================================
    // 校验方法
    // ========================================================================

    /**
     * @brief 校验所有配置参数的合法性
     * @return true 所有参数合法；false 存在非法参数
     *
     * 检查项：
     * - 宽度和高度必须为偶数
     * - 帧率范围 1 ~ 240
     * - 量化参数范围 0 ~ 51
     * - 分片列数和行数均 >= 1，且乘积不超过 64
     * - IP 地址字符串非空
     */
    bool validate() const {
        // 宽高必须为偶数（大多数编码器要求）
        if (target_width % 2 != 0 || target_height % 2 != 0) {
            return false;
        }

        // 帧率范围检查
        if (target_fps < 1 || target_fps > 240) {
            return false;
        }

        // 量化参数范围检查
        if (qp < 0 || qp > 51) {
            return false;
        }

        // 分片参数检查：列数和行数至少为 1，总数量不超过 64
        if (tile_cols < 1 || tile_rows < 1) {
            return false;
        }
        if (tile_cols * tile_rows > 64) {
            return false;
        }

        // IP 地址非空检查
        if (std::strlen(phone_ip) == 0) {
            return false;
        }

        return true;
    }

    // ========================================================================
    // 辅助查询方法
    // ========================================================================

    /**
     * @brief 获取单个分片的宽度（像素）
     * @return 分片宽度，向下取整到偶数
     */
    uint32_t get_tile_width() const {
        uint32_t tw = target_width / tile_cols;
        // 确保为偶数
        return (tw / 2) * 2;
    }

    /**
     * @brief 获取单个分片的高度（像素）
     * @return 分片高度，向下取整到偶数
     */
    uint32_t get_tile_height() const {
        uint32_t th = target_height / tile_rows;
        // 确保为偶数
        return (th / 2) * 2;
    }

    /**
     * @brief 获取当前编码器对应的 FFmpeg 编码器名称
     * @return FFmpeg 编码器名称字符串（如 "h264_nvenc"）
     */
    const char* get_codec_name() const {
        switch (codec) {
            case CodecType::H264_NVENC: return "h264_nvenc";
            case CodecType::H264_AMF:   return "h264_amf";
            case CodecType::H264_QSV:   return "h264_qsv";
            case CodecType::H264_CPU:   return "libx264";
            case CodecType::H265_NVENC: return "hevc_nvenc";
            case CodecType::AV1_NVENC:  return "av1_nvenc";
            default:                    return "h264_nvenc";
        }
    }

    /**
     * @brief 获取当前编码器对应的 MIME 类型字符串
     * @return MIME 类型（如 "video/avc"）
     */
    const char* get_codec_mime() const {
        switch (codec) {
            case CodecType::H264_NVENC:
            case CodecType::H264_AMF:
            case CodecType::H264_QSV:
            case CodecType::H264_CPU:
                return "video/avc";
            case CodecType::H265_NVENC:
                return "video/hevc";
            case CodecType::AV1_NVENC:
                return "video/av1";
            default:
                return "video/avc";
        }
    }
};

} // namespace gamestream

#endif // GAMESTREAM_STREAM_CONFIG_H