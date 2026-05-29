#include "selective_retransmit.h"
#include <cstring>
#include <algorithm>

namespace gamestream {

void SelectiveRetransmit::record_sent(uint32_t frame_id, uint16_t tile_index,
                                       const uint8_t* data, uint32_t size) {
    // 使用 (frame_id << 16) | tile_index 作为缓存键
    uint64_t key = (static_cast<uint64_t>(frame_id) << 16) | tile_index;

    // 存储数据到缓存
    packet_cache_[key] = std::vector<uint8_t>(data, data + size);

    // 记录发送时间（使用当前时间戳的近似值）
    // 注意：实际实现中应使用高精度时钟
    send_time_[key] = 0;

    // 更新最大帧ID
    if (frame_id > max_frame_id_) {
        max_frame_id_ = frame_id;
    }

    // 检查是否需要清理旧帧
    cleanup_old_frames();
}

std::vector<std::pair<uint16_t, std::vector<uint8_t>>>
SelectiveRetransmit::process_nack(const NackPacket& nack) {
    std::vector<std::pair<uint16_t, std::vector<uint8_t>>> retransmit_list;

    // 从 NACK 包中提取帧ID和瓦片索引
    uint32_t frame_id   = nack.frame_index;
    // tile_index = (tile_col << 8) | tile_row (与 record_sent 保持一致)
    uint16_t tile_index = (static_cast<uint16_t>(nack.tile_col) << 8) | nack.tile_row;

    // start_seq == end_seq == 0 表示整个瓦片需要重传
    bool whole_tile = (nack.start_seq == 0 && nack.end_seq == 0);

    if (whole_tile) {
        // 直接用 tile_index 查找缓存
        uint64_t key = (static_cast<uint64_t>(frame_id) << 16) | tile_index;
        auto it = packet_cache_.find(key);
        if (it != packet_cache_.end()) {
            retransmit_list.emplace_back(tile_index, it->second);
            stats_.cache_hits++;
            stats_.retransmits_sent++;
        } else {
            stats_.cache_misses++;
        }
    } else {
        // 遍历 NACK 请求的包序号范围
        for (uint16_t seq = nack.start_seq; seq <= nack.end_seq; seq++) {
            uint16_t full_tile_index = (tile_index << 4) | (seq & 0x0F);
            uint64_t key = (static_cast<uint64_t>(frame_id) << 16) | full_tile_index;

            auto it = packet_cache_.find(key);
            if (it != packet_cache_.end()) {
                retransmit_list.emplace_back(full_tile_index, it->second);
                stats_.cache_hits++;
                stats_.retransmits_sent++;
            } else {
                stats_.cache_misses++;
            }
        }
    }

    return retransmit_list;
}

RetransmitStats SelectiveRetransmit::get_stats() const {
    RetransmitStats result = stats_;
    result.cache_size = packet_cache_.size();
    return result;
}

void SelectiveRetransmit::set_cache_window(uint32_t frames) {
    cache_window_ = frames;
    // 设置新窗口后立即清理
    cleanup_old_frames();
}

void SelectiveRetransmit::clear_cache() {
    packet_cache_.clear();
    send_time_.clear();
    max_frame_id_ = 0;
}

void SelectiveRetransmit::cleanup_old_frames() {
    // 计算需要保留的最小帧ID
    if (max_frame_id_ < cache_window_) {
        return;
    }

    uint32_t min_frame = max_frame_id_ - cache_window_;

    // 遍历缓存，删除超出窗口的旧帧
    for (auto it = packet_cache_.begin(); it != packet_cache_.end(); ) {
        uint32_t frame_id = static_cast<uint32_t>(it->first >> 16);
        if (frame_id < min_frame) {
            it = packet_cache_.erase(it);
        } else {
            ++it;
        }
    }

    // 同步清理发送时间记录
    for (auto it = send_time_.begin(); it != send_time_.end(); ) {
        uint32_t frame_id = static_cast<uint32_t>(it->first >> 16);
        if (frame_id < min_frame) {
            it = send_time_.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace gamestream
