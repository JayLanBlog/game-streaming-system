#include "ptp_sync.h"
#include <algorithm>
#include <chrono>

namespace gamestream {

void PTPSync::record_sync_send() {
    // 记录 t1: PC 发送 Sync 请求的时刻
    auto now = std::chrono::steady_clock::now();
    t1_us_ = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count()
    );
}

void PTPSync::on_sync_request(uint64_t t2_us, uint64_t t3_us) {
    // 记录手机端返回的时间戳
    t2_us_ = t2_us;
    t3_us_ = t3_us;

    // 记录 t4: PC 收到 Sync 响应的时刻
    auto now = std::chrono::steady_clock::now();
    t4_us_ = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count()
    );

    // 执行 PTP 偏移计算
    calculate_offset();
}

void PTPSync::calculate_offset() {
    // PTP 时钟偏移公式:
    // clock_offset = ((t2 - t1) + (t3 - t4)) / 2
    // network_delay = (t4 - t1 - (t3 - t2)) / 2

    int64_t t2_minus_t1 = static_cast<int64_t>(t2_us_) - static_cast<int64_t>(t1_us_);
    int64_t t3_minus_t4 = static_cast<int64_t>(t3_us_) - static_cast<int64_t>(t4_us_);

    // 计算时钟偏移
    clock_offset_us_ = (t2_minus_t1 + t3_minus_t4) / 2;

    // 计算网络延迟 (RTT / 2)
    int64_t rtt = static_cast<int64_t>(t4_us_) - static_cast<int64_t>(t1_us_)
                - (static_cast<int64_t>(t3_us_) - static_cast<int64_t>(t2_us_));
    if (rtt > 0) {
        network_delay_us_ = static_cast<uint32_t>(rtt / 2);
    } else {
        // RTT 为负值说明时钟偏差过大，使用简单估计
        network_delay_us_ = static_cast<uint32_t>(
            (t4_us_ - t1_us_) / 2
        );
    }

    // 记录到延迟历史（滑动窗口平均）
    delay_history_[history_index_] = network_delay_us_;
    history_index_ = (history_index_ + 1) % MAX_HISTORY;
    if (history_count_ < MAX_HISTORY) {
        history_count_++;
    }

    // 使用历史平均值平滑网络延迟
    uint64_t sum = 0;
    for (int i = 0; i < history_count_; i++) {
        sum += delay_history_[i];
    }
    network_delay_us_ = static_cast<uint32_t>(sum / history_count_);

    // 标记同步完成
    synced_ = true;
}

uint64_t PTPSync::to_phone_time(uint64_t pc_time_us) const {
    if (!synced_) {
        return pc_time_us;
    }
    // 手机时间 = PC 时间 - 时钟偏移
    return static_cast<uint64_t>(
        static_cast<int64_t>(pc_time_us) - clock_offset_us_
    );
}

uint32_t PTPSync::get_network_delay_us() const {
    return network_delay_us_;
}

bool PTPSync::is_synced() const {
    return synced_;
}

int64_t PTPSync::calculate_latency(uint64_t send_time_us, uint64_t receive_time_us) const {
    if (!synced_) {
        return static_cast<int64_t>(receive_time_us - send_time_us);
    }
    // 端到端延迟 = (接收时间 + 时钟偏移) - 发送时间
    // 这里 receive_time_us 是 PC 时间，send_time_us 也是 PC 时间
    // 实际延迟需要考虑时钟偏移修正
    return (static_cast<int64_t>(receive_time_us) + clock_offset_us_)
         - static_cast<int64_t>(send_time_us);
}

SyncResult PTPSync::get_sync_result() const {
    SyncResult result;
    result.clock_offset_us  = clock_offset_us_;
    result.network_delay_us = network_delay_us_;
    result.synced           = synced_;
    return result;
}

void PTPSync::reset() {
    t1_us_ = 0;
    t2_us_ = 0;
    t3_us_ = 0;
    t4_us_ = 0;
    clock_offset_us_  = 0;
    network_delay_us_ = 0;
    synced_           = false;
    history_index_    = 0;
    history_count_    = 0;
    for (int i = 0; i < MAX_HISTORY; i++) {
        delay_history_[i] = 0;
    }
}

} // namespace gamestream
