/**
 * @file time_warp.cpp
 * @brief 时间扭曲实现 - 基于 IMU 的帧重投影
 */

#include "time_warp.h"
#include <cmath>
#include <algorithm>

namespace gamestream {

namespace detail {

/**
 * @brief 双线性插值采样
 *
 * @param data   图像数据
 * @param pitch  行跨度
 * @param width  图像宽度
 * @param height 图像高度
 * @param x      采样 X 坐标 (浮点)
 * @param y      采样 Y 坐标 (浮点)
 * @return 插值后的像素值 [0, 255]
 */
inline uint8_t bilinear_sample(const uint8_t* data, uint32_t pitch,
                                uint32_t width, uint32_t height,
                                float x, float y) {
    x = std::max(0.0f, std::min(static_cast<float>(width - 1), x));
    y = std::max(0.0f, std::min(static_cast<float>(height - 1), y));

    int x0 = static_cast<int>(x);
    int y0 = static_cast<int>(y);
    int x1 = std::min(x0 + 1, static_cast<int>(width - 1));
    int y1 = std::min(y0 + 1, static_cast<int>(height - 1));

    float fx = x - static_cast<float>(x0);
    float fy = y - static_cast<float>(y0);

    float v00 = static_cast<float>(data[y0 * pitch + x0]);
    float v10 = static_cast<float>(data[y0 * pitch + x1]);
    float v01 = static_cast<float>(data[y1 * pitch + x0]);
    float v11 = static_cast<float>(data[y1 * pitch + x1]);

    float v0 = v00 * (1.0f - fx) + v10 * fx;
    float v1 = v01 * (1.0f - fx) + v11 * fx;
    float result = v0 * (1.0f - fy) + v1 * fy;

    return static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, result)));
}

} // namespace detail

// ============================================================================
// 时间扭曲参数
// ============================================================================
static constexpr double MIN_DT_MS = 1.0;    ///< 最小时间差 (毫秒)
static constexpr double MAX_DT_MS = 100.0;  ///< 最大时间差 (毫秒)
static constexpr float  WARP_DECAY = 0.1f;  ///< 应用后旋转增量衰减系数

void TimeWarp::update_imu(const IMUSample& sample) {
    // 计算与上次采样的时间差
    double dt_ms = 0.0;
    if (has_imu_ && last_timestamp_us_ > 0.0) {
        dt_ms = (sample.timestamp_us - last_timestamp_us_) / 1000.0;
        // 将时间差 clamp 到合理范围
        dt_ms = std::max(MIN_DT_MS, std::min(MAX_DT_MS, dt_ms));
    }

    last_timestamp_us_ = sample.timestamp_us;
    has_imu_ = true;

    // 将角速度 (弧度/秒) 乘以时间差 (秒) 得到旋转增量
    double dt_sec = dt_ms / 1000.0;
    rotation_delta_x_ += static_cast<float>(sample.gyro_x * dt_sec);
    rotation_delta_y_ += static_cast<float>(sample.gyro_y * dt_sec);
}

void TimeWarp::apply_warp(const uint8_t* input_y, uint8_t* output_y,
                           uint32_t width, uint32_t height, uint32_t pitch,
                           float prediction_ms) {
    if (input_y == nullptr || output_y == nullptr) {
        return;
    }

    // 如果没有 IMU 数据，直接拷贝
    if (!has_imu_) {
        // 安全检查：确保拷贝宽度不超过行跨度，防止缓冲区溢出
        uint32_t safe_width = (width <= pitch) ? width : pitch;
        for (uint32_t y = 0; y < height; ++y) {
            const uint8_t* src = input_y + y * pitch;
            uint8_t* dst = output_y + y * pitch;
            std::memcpy(dst, src, safe_width);
        }
        return;
    }

    // 焦距估算: 使用帧宽度的 0.8 倍作为焦距 (像素)
    float focal_length = static_cast<float>(width) * 0.8f;

    // 将旋转角度转换为像素位移
    // 像素位移 = 焦距 * tan(旋转角度) ≈ 焦距 * 旋转角度 (小角度近似)
    float pixel_shift_x = focal_length * rotation_delta_y_;  // Y 轴旋转 → X 位移
    float pixel_shift_y = focal_length * rotation_delta_x_;  // X 轴旋转 → Y 位移

    // 对每个像素进行重投影 (反向映射 + 双线性插值)
    float half_w = static_cast<float>(width) * 0.5f;
    float half_h = static_cast<float>(height) * 0.5f;

    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            // 计算相对于图像中心的偏移
            float rel_x = static_cast<float>(x) - half_w;
            float rel_y = static_cast<float>(y) - half_h;

            // 应用旋转引起的位移 (中心点不动，边缘位移最大)
            float warp_x = static_cast<float>(x) + pixel_shift_x * (rel_x / half_w);
            float warp_y = static_cast<float>(y) + pixel_shift_y * (rel_y / half_h);

            output_y[y * pitch + x] = detail::bilinear_sample(
                input_y, pitch, width, height, warp_x, warp_y);
        }
    }

    // 应用后衰减旋转增量，避免累积误差
    rotation_delta_x_ *= WARP_DECAY;
    rotation_delta_y_ *= WARP_DECAY;
}

void TimeWarp::reset() {
    rotation_delta_x_ = 0.0f;
    rotation_delta_y_ = 0.0f;
    last_timestamp_us_ = 0.0;
    has_imu_ = false;
}

} // namespace gamestream
