#pragma once

#include "../stream_core/stream_types.h"
#include <cstdint>

namespace gamestream {

/// 带宽自适应统计信息
struct BandwidthStats {
    int      current_qp      = 28;     ///< 当前 QP（量化参数）
    uint32_t target_fps      = 60;     ///< 目标帧率
    uint64_t estimated_bw    = 0;      ///< 估计带宽 (bps)
    float    pid_error       = 0.0f;   ///< PID 误差项
    float    pid_integral    = 0.0f;   ///< PID 积分项
    float    pid_derivative  = 0.0f;   ///< PID 微分项
};

/// 带宽自适应控制器
/// 基于 PID 控制器根据网络状况动态调整编码 QP 和帧率
class BandwidthAdapter {
public:
    /// 根据网络统计信息更新自适应参数
    /// @param stats 网络统计信息
    void update(const NetworkStats& stats);

    /// 获取当前 QP 值
    /// @return QP 值 (18-35)
    int get_qp() const;

    /// 获取当前目标帧率
    /// @return 目标帧率 (30 或 60)
    uint32_t get_target_fps() const;

    /// 设置 PID 控制器参数
    /// @param kp 比例系数（默认 0.8）
    /// @param ki 积分系数（默认 0.1）
    /// @param kd 微分系数（默认 0.05）
    void set_pid_params(float kp, float ki, float kd);

    /// 设置目标带宽
    /// @param bps 目标带宽 (bps)
    void set_target_bandwidth(uint64_t bps);

    /// 获取当前估计带宽
    /// @return 估计带宽 (bps)
    uint64_t get_estimated_bandwidth() const;

    /// 获取带宽自适应统计信息
    /// @return 统计数据
    BandwidthStats get_stats() const;

private:
    /// PID 控制器参数
    float kp_ = 0.8f;    ///< 比例系数
    float ki_ = 0.1f;    ///< 积分系数
    float kd_ = 0.05f;   ///< 微分系数

    /// 目标带宽 (默认 50 Mbps)
    uint64_t target_bandwidth_ = 50'000'000;

    /// PID 控制器状态
    float error_      = 0.0f;   ///< 当前误差
    float integral_   = 0.0f;   ///< 积分累计
    float prev_error_ = 0.0f;   ///< 上一次误差
    float output_     = 0.0f;   ///< PID 输出

    /// 积分限幅（anti-windup）
    static constexpr float INTEGRAL_MAX = 50.0f;

    /// QP 范围
    static constexpr int QP_MIN = 18;
    static constexpr int QP_MAX = 35;

    /// 当前控制值
    int      current_qp_  = 28;   ///< 当前 QP
    uint32_t target_fps_  = 60;   ///< 当前目标帧率

    /// 带宽估计（指数移动平均）
    uint64_t estimated_bandwidth_ = 0;

    /// 指数移动平均系数
    static constexpr float EMA_ALPHA = 0.3f;

    /// 上一次更新时间戳（微秒）
    uint64_t last_update_time_us_ = 0;
};

} // namespace gamestream
