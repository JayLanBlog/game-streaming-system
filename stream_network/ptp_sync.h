#pragma once

#include <cstdint>

namespace gamestream {

/// PTP 时钟同步结果
struct SyncResult {
    int64_t  clock_offset_us  = 0;   ///< 时钟偏移量（微秒）
    uint32_t network_delay_us = 0;   ///< 网络延迟（微秒）
    bool     synced           = false; ///< 是否已完成同步
};

/// PTP 精确时间协议同步器
/// 基于 PTP (Precision Time Protocol) 原理实现 PC 与手机之间的时钟同步
///
/// 同步流程:
///   PC 端发送 Sync 请求 (记录 t1)
///   手机端收到后回复 (记录 t2, t3)
///   PC 端收到回复 (记录 t4)
///   clock_offset = ((t2 - t1) + (t3 - t4)) / 2
///   network_delay = (t4 - t1 - (t3 - t2)) / 2
class PTPSync {
public:
    /// 记录 Sync 请求发送时刻 (t1)
    void record_sync_send();

    /// 处理手机端返回的 Sync 响应
    /// @param t2_us 手机端收到 Sync 请求的时刻
    /// @param t3_us 手机端发送 Sync 响应的时刻
    void on_sync_request(uint64_t t2_us, uint64_t t3_us);

    /// 将 PC 时间转换为手机时间
    /// @param pc_time_us PC 端时间戳（微秒）
    /// @return 对应的手机端时间戳
    uint64_t to_phone_time(uint64_t pc_time_us) const;

    /// 获取当前估计的网络延迟
    /// @return 网络延迟（微秒）
    uint32_t get_network_delay_us() const;

    /// 检查是否已完成时钟同步
    /// @return true 表示已同步
    bool is_synced() const;

    /// 计算端到端延迟
    /// @param send_time_us    发送时间（PC 时间）
    /// @param receive_time_us 接收时间（PC 时间）
    /// @return 端到端延迟（微秒）
    int64_t calculate_latency(uint64_t send_time_us, uint64_t receive_time_us) const;

    /// 获取同步结果
    /// @return 同步结果结构体
    SyncResult get_sync_result() const;

    /// 重置同步状态
    void reset();

private:
    /// 执行 PTP 时钟偏移计算
    void calculate_offset();

    uint64_t t1_us_ = 0;              ///< PC 发送 Sync 请求的时刻
    uint64_t t2_us_ = 0;              ///< 手机收到 Sync 请求的时刻
    uint64_t t3_us_ = 0;              ///< 手机发送 Sync 响应的时刻
    uint64_t t4_us_ = 0;              ///< PC 收到 Sync 响应的时刻

    int64_t  clock_offset_us_  = 0;   ///< 计算得到的时钟偏移量
    uint32_t network_delay_us_ = 0;   ///< 计算得到的网络延迟
    bool     synced_           = false; ///< 同步完成标志

    /// 历史延迟记录，用于平滑估计
    static constexpr int MAX_HISTORY = 8;
    uint32_t delay_history_[MAX_HISTORY] = {}; ///< 延迟历史
    int      history_index_ = 0;               ///< 历史记录索引
    int      history_count_ = 0;               ///< 已记录的历史数量
};

} // namespace gamestream
