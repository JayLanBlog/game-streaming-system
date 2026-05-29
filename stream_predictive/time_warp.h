/**
 * @file time_warp.h
 * @brief 时间扭曲 - 基于 IMU 数据的帧重投影
 *
 * 利用设备 IMU 传感器数据，在帧渲染与显示之间补偿头部/设备旋转，
 * 减少运动到光子 (MTP) 延迟。
 */

#ifndef GAMESTREAM_TIME_WARP_H
#define GAMESTREAM_TIME_WARP_H

#include "../stream_core/stream_types.h"

namespace gamestream {

/**
 * @brief 时间扭曲器
 *
 * 核心功能：
 * 1. 接收并累积 IMU 旋转增量
 * 2. 将旋转角度转换为像素位移
 * 3. 使用双线性插值进行帧重投影
 */
class TimeWarp {
public:
    TimeWarp() = default;
    ~TimeWarp() = default;

    // 禁用拷贝，允许移动
    TimeWarp(const TimeWarp&) = delete;
    TimeWarp& operator=(const TimeWarp&) = delete;
    TimeWarp(TimeWarp&&) = default;
    TimeWarp& operator=(TimeWarp&&) = default;

    /**
     * @brief 更新 IMU 传感器数据
     *
     * 从 IMU 陀螺仪数据计算旋转增量并累积。
     * 自动处理时间差计算，clamp 到合理范围 (1ms-100ms)。
     *
     * @param sample IMU 采样数据 (含陀螺仪角速度和时间戳)
     */
    void update_imu(const IMUSample& sample);

    /**
     * @brief 应用时间扭曲变换
     *
     * 根据累积的旋转增量，对输入帧进行重投影。
     * 旋转角度通过焦距转换为像素位移，使用双线性插值。
     * 应用后自动衰减旋转增量 (乘以 0.1)。
     *
     * @param input_y   输入帧 Y 平面数据
     * @param output_y  输出扭曲帧 Y 平面 (需预分配)
     * @param width     帧宽度
     * @param height    帧高度
     * @param pitch     行跨度
     * @param prediction_ms 预测时间 (毫秒)，默认 8ms
     */
    void apply_warp(const uint8_t* input_y, uint8_t* output_y,
                    uint32_t width, uint32_t height, uint32_t pitch,
                    float prediction_ms = 8.0f);

    /**
     * @brief 检查是否已接收到有效的 IMU 数据
     * @return 已收到 IMU 数据返回 true
     */
    bool has_imu() const { return has_imu_; }

    /**
     * @brief 重置时间扭曲器状态
     */
    void reset();

private:
    float rotation_delta_x_ = 0.0f;  ///< 累积 X 轴旋转增量 (弧度)
    float rotation_delta_y_ = 0.0f;  ///< 累积 Y 轴旋转增量 (弧度)
    double last_timestamp_us_ = 0.0; ///< 上一次 IMU 时间戳 (微秒)
    bool has_imu_ = false;           ///< 是否已收到 IMU 数据
};

} // namespace gamestream

#endif // GAMESTREAM_TIME_WARP_H
