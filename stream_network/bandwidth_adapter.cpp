#include "bandwidth_adapter.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace gamestream {

void BandwidthAdapter::update(const NetworkStats& stats) {
    // 获取当前时间戳
    auto now = std::chrono::steady_clock::now();
    uint64_t now_us = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now.time_since_epoch()).count()
    );

    // 计算时间步长 dt（秒）
    float dt = 1.0f / 60.0f; // 默认 60fps 的时间步长
    if (last_update_time_us_ > 0) {
        float dt_us = static_cast<float>(now_us - last_update_time_us_);
        dt = dt_us / 1'000'000.0f;
        // 限制 dt 范围，避免异常值
        dt = std::max(0.001f, std::min(dt, 1.0f));
    }
    last_update_time_us_ = now_us;

    // 将带宽从 kbps 转换为 bps
    uint64_t actual_bandwidth = static_cast<uint64_t>(stats.bandwidth_kbps * 1000.0f);

    // 指数移动平均更新估计带宽
    if (estimated_bandwidth_ == 0) {
        // 第一次更新，直接使用实际值
        estimated_bandwidth_ = actual_bandwidth;
    } else {
        estimated_bandwidth_ = static_cast<uint64_t>(
            EMA_ALPHA * actual_bandwidth + (1.0f - EMA_ALPHA) * estimated_bandwidth_
        );
    }

    // ========== PID 控制器计算 ==========

    // 1. 计算误差 = 目标带宽 - 实际带宽（归一化到 Mbps）
    float target_mbps = static_cast<float>(target_bandwidth_) / 1'000'000.0f;
    float actual_mbps = static_cast<float>(estimated_bandwidth_) / 1'000'000.0f;
    error_ = target_mbps - actual_mbps;

    // 2. P 项 = Kp * error
    float p_term = kp_ * error_;

    // 3. I 项 += Ki * error * dt（带积分限幅 anti-windup）
    integral_ += ki_ * error_ * dt;
    // 积分限幅，防止积分饱和
    integral_ = std::max(-INTEGRAL_MAX, std::min(integral_, INTEGRAL_MAX));
    float i_term = integral_;

    // 4. D 项 = Kd * (error - prev_error) / dt
    float d_term = 0.0f;
    if (dt > 0.0001f) {
        d_term = kd_ * (error_ - prev_error_) / dt;
    }

    // 5. PID 输出 = P + I + D
    output_ = p_term + i_term + d_term;

    // 更新上一次误差
    prev_error_ = error_;

    // ========== 根据实际带宽调整 QP 和 FPS ==========

    // 用实际带宽(非EMA)判断：足够则提画质(降QP)，不足则降画质(升QP)
    int new_qp;
    if (actual_mbps >= target_mbps * 0.85f) {
        // 带宽充足：每步降低 1 QP（逐步提高画质），直到 QP_MIN
        new_qp = std::max(QP_MIN, current_qp_ - 1);
    } else {
        // 带宽不足：按比例提高 QP
        float deficit_ratio = (target_mbps - actual_mbps) / target_mbps;
        int qp_raise = static_cast<int>(deficit_ratio * 15.0f + 1.0f);
        new_qp = std::min(QP_MAX, current_qp_ + qp_raise);
    }

    // 限制 QP 范围 [18, 35]
    new_qp = std::max(QP_MIN, std::min(new_qp, QP_MAX));
    current_qp_ = new_qp;

    // FPS 调整：当带宽严重不足时降帧
    // 使用丢包率作为辅助判断
    if (stats.packet_loss > 0.1f && actual_mbps < target_mbps * 0.5f) {
        // 丢包率超过 10% 且带宽不足目标的一半，降帧到 30fps
        target_fps_ = 30;
    } else if (stats.packet_loss < 0.02f && actual_mbps > target_mbps * 0.8f) {
        // 丢包率低于 2% 且带宽接近目标，恢复 60fps
        target_fps_ = 60;
    }
    // 其他情况保持当前帧率不变
}

int BandwidthAdapter::get_qp() const {
    return current_qp_;
}

uint32_t BandwidthAdapter::get_target_fps() const {
    return target_fps_;
}

void BandwidthAdapter::set_pid_params(float kp, float ki, float kd) {
    kp_ = kp;
    ki_ = ki;
    kd_ = kd;
}

void BandwidthAdapter::set_target_bandwidth(uint64_t bps) {
    target_bandwidth_ = bps;
}

uint64_t BandwidthAdapter::get_estimated_bandwidth() const {
    return estimated_bandwidth_;
}

BandwidthStats BandwidthAdapter::get_stats() const {
    BandwidthStats result;
    result.current_qp     = current_qp_;
    result.target_fps     = target_fps_;
    result.estimated_bw   = estimated_bandwidth_;
    result.pid_error      = error_;
    result.pid_integral   = integral_;
    result.pid_derivative = kd_ * (error_ - prev_error_);
    return result;
}

} // namespace gamestream
