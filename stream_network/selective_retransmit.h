#pragma once

#include "../stream_core/stream_types.h"
#include <cstdint>
#include <vector>
#include <utility>
#include <unordered_map>

namespace gamestream {

/// 选择性重传统计信息
struct RetransmitStats {
    uint32_t retransmits_sent = 0;   ///< 已发送的重传包数
    uint32_t cache_hits       = 0;   ///< 缓存命中次数
    uint32_t cache_misses     = 0;   ///< 缓存未命中次数
    size_t   cache_size       = 0;   ///< 当前缓存大小（包数）
};

/// 选择性重传控制器
/// 基于 NACK 请求从本地缓存中查找并重传丢失的数据包
class SelectiveRetransmit {
public:
    /// 记录已发送的数据包到缓存
    /// @param frame_id   帧ID
    /// @param tile_index 瓦片索引
    /// @param data       数据指针
    /// @param size       数据大小
    void record_sent(uint32_t frame_id, uint16_t tile_index, const uint8_t* data, uint32_t size);

    /// 处理 NACK 重传请求
    /// @param nack NACK 请求包
    /// @return 需要重传的数据包列表 (tile_index, data)
    std::vector<std::pair<uint16_t, std::vector<uint8_t>>> process_nack(const NackPacket& nack);

    /// 获取重传统计信息
    /// @return 统计数据
    RetransmitStats get_stats() const;

    /// 设置缓存窗口大小（保留最近 N 帧）
    /// @param frames 帧数（默认 30）
    void set_cache_window(uint32_t frames);

    /// 清空缓存
    void clear_cache();

private:
    /// 清理超出窗口的旧帧
    void cleanup_old_frames();

    /// 包缓存: key = (frame_id << 16) | tile_index, value = 数据
    std::unordered_map<uint64_t, std::vector<uint8_t>> packet_cache_;

    /// 发送时间记录: key = (frame_id << 16) | tile_index, value = 发送时间戳
    std::unordered_map<uint64_t, uint64_t> send_time_;

    /// 缓存窗口大小（帧数）
    uint32_t cache_window_ = 30;

    /// 当前最大帧ID（用于判断旧帧）
    uint32_t max_frame_id_ = 0;

    /// 统计信息
    RetransmitStats stats_;
};

} // namespace gamestream
