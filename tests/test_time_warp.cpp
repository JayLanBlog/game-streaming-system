/**
 * @file test_time_warp.cpp
 * @brief 时间扭曲测试
 *
 * 测试 TimeWarp 的 IMU 数据处理、帧重投影、
 * 重置、大角度旋转和旋转衰减等功能。
 */

#include "../stream_predictive/time_warp.h"
#include "test_framework.h"
#include <cmath>
#include <vector>

using namespace gamestream;

// 测试帧尺寸
static const uint32_t TW_FRAME_W = 64;
static const uint32_t TW_FRAME_H = 64;
static const uint32_t TW_FRAME_PITCH = TW_FRAME_W;

// 辅助函数：创建渐变测试帧
static std::vector<uint8_t> make_gradient_frame() {
    std::vector<uint8_t> frame(TW_FRAME_W * TW_FRAME_H);
    for (uint32_t y = 0; y < TW_FRAME_H; y++) {
        for (uint32_t x = 0; x < TW_FRAME_W; x++) {
            frame[y * TW_FRAME_W + x] = static_cast<uint8_t>((x + y) & 0xFF);
        }
    }
    return frame;
}

// 测试：无 IMU 数据 - 初始状态 has_imu()==false
TEST_CASE(timewarp_no_imu) {
    TimeWarp warp;

    // 初始状态应无 IMU 数据
    ASSERT_FALSE(warp.has_imu());

    return true;
}

// 测试：注入 IMU 数据 - 验证 has_imu()==true
TEST_CASE(timewarp_with_imu) {
    TimeWarp warp;

    // 注入 IMU 采样数据
    IMUSample sample{};
    sample.gyro_x = 0.1f;   // X 轴角速度
    sample.gyro_y = 0.05f;  // Y 轴角速度
    sample.gyro_z = 0.0f;
    sample.timestamp_us = 1000.0;  // 1ms

    warp.update_imu(sample);

    // 注入后应有 IMU 数据
    ASSERT_TRUE(warp.has_imu());

    return true;
}

// 测试：应用时间扭曲 - apply_warp 验证输出帧大小正确
TEST_CASE(timewarp_apply) {
    TimeWarp warp;

    // 注入 IMU 数据以启用时间扭曲
    IMUSample sample{};
    sample.gyro_x = 0.05f;
    sample.gyro_y = 0.0f;
    sample.timestamp_us = 1000.0;
    warp.update_imu(sample);

    // 准备输入帧
    auto input = make_gradient_frame();
    std::vector<uint8_t> output(TW_FRAME_W * TW_FRAME_H);

    // 应用时间扭曲
    warp.apply_warp(input.data(), output.data(), TW_FRAME_W, TW_FRAME_H, TW_FRAME_PITCH);

    // 验证输出帧已填充数据（不全为零）
    bool has_nonzero = false;
    for (uint32_t i = 0; i < output.size(); i++) {
        if (output[i] != 0) {
            has_nonzero = true;
            break;
        }
    }
    ASSERT_TRUE(has_nonzero);

    return true;
}

// 测试：重置 - reset 后验证状态清零
TEST_CASE(timewarp_reset) {
    TimeWarp warp;

    // 注入 IMU 数据
    IMUSample sample{};
    sample.gyro_x = 0.1f;
    sample.gyro_y = 0.2f;
    sample.timestamp_us = 1000.0;
    warp.update_imu(sample);
    ASSERT_TRUE(warp.has_imu());

    // 重置
    warp.reset();

    // 重置后应无 IMU 数据
    ASSERT_FALSE(warp.has_imu());

    return true;
}

// 测试：大角度旋转 - 大角度旋转验证不崩溃
TEST_CASE(timewarp_large_rotation) {
    TimeWarp warp;

    // 注入大角度旋转的 IMU 数据
    IMUSample sample{};
    sample.gyro_x = 3.14159f;  // 约 180 度/秒
    sample.gyro_y = 1.5708f;   // 约 90 度/秒
    sample.timestamp_us = 1000.0;
    warp.update_imu(sample);

    // 准备输入帧
    auto input = make_gradient_frame();
    std::vector<uint8_t> output(TW_FRAME_W * TW_FRAME_H);

    // 应用时间扭曲 - 不应崩溃
    warp.apply_warp(input.data(), output.data(), TW_FRAME_W, TW_FRAME_H, TW_FRAME_PITCH);

    // 验证输出帧已填充（即使大部分是边界填充值）
    bool has_nonzero = false;
    for (uint32_t i = 0; i < output.size(); i++) {
        if (output[i] != 0) {
            has_nonzero = true;
            break;
        }
    }
    ASSERT_TRUE(has_nonzero);

    return true;
}

// 测试：旋转衰减 - 连续 apply 验证旋转衰减
TEST_CASE(timewarp_decay) {
    TimeWarp warp;

    // 注入一次 IMU 数据
    IMUSample sample{};
    sample.gyro_x = 0.5f;
    sample.gyro_y = 0.0f;
    sample.timestamp_us = 1000.0;
    warp.update_imu(sample);

    // 准备输入帧
    auto input = make_gradient_frame();
    std::vector<uint8_t> output(TW_FRAME_W * TW_FRAME_H);

    // 第一次 apply：旋转增量较大
    warp.apply_warp(input.data(), output.data(), TW_FRAME_W, TW_FRAME_H, TW_FRAME_PITCH);

    // 第二次 apply（不注入新 IMU）：旋转增量应已衰减
    // apply_warp 内部会将旋转增量乘以 0.1
    std::vector<uint8_t> output2(TW_FRAME_W * TW_FRAME_H);
    warp.apply_warp(input.data(), output2.data(), TW_FRAME_W, TW_FRAME_H, TW_FRAME_PITCH);

    // 第三次 apply：旋转增量应进一步衰减
    std::vector<uint8_t> output3(TW_FRAME_W * TW_FRAME_H);
    warp.apply_warp(input.data(), output3.data(), TW_FRAME_W, TW_FRAME_H, TW_FRAME_PITCH);

    // 衰减后输出应越来越接近原始输入
    // 计算 output2 与 input 的差异，以及 output3 与 input 的差异
    uint32_t diff2 = 0, diff3 = 0;
    for (uint32_t i = 0; i < input.size(); i++) {
        int d2 = static_cast<int>(output2[i]) - static_cast<int>(input[i]);
        int d3 = static_cast<int>(output3[i]) - static_cast<int>(input[i]);
        diff2 += static_cast<uint32_t>(d2 > 0 ? d2 : -d2);
        diff3 += static_cast<uint32_t>(d3 > 0 ? d3 : -d3);
    }

    // 第三次扭曲的差异应小于等于第二次（衰减效果）
    ASSERT_LT(diff3, diff2 + 1);  // +1 容忍整数舍入误差

    return true;
}