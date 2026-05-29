/**
 * @file test_gaze_tracker.cpp
 * @brief 注视追踪器测试
 *
 * 测试 GazeTracker 的默认注视点、触控事件处理、
 * 指数平滑、QP 调整图生成、重置和置信度影响等功能。
 */

#include "../stream_predictive/gaze_tracker.h"
#include "test_framework.h"
#include <algorithm>
#include <cmath>
#include <vector>

using namespace gamestream;

// 测试：默认注视点 - 默认注视点在屏幕中心
TEST_CASE(gaze_default) {
    GazeTracker tracker;

    auto gaze = tracker.get_gaze();

    // 默认注视点应在屏幕中心 (0.5, 0.5)
    ASSERT_TRUE(std::fabs(gaze.x - 0.5f) < 0.01f);
    ASSERT_TRUE(std::fabs(gaze.y - 0.5f) < 0.01f);

    // 默认置信度应为 0.5
    ASSERT_TRUE(std::fabs(gaze.confidence - 0.5f) < 0.01f);

    return true;
}

// 测试：触控事件更新注视点
TEST_CASE(gaze_touch_event) {
    GazeTracker tracker;

    // 模拟触控事件：点击屏幕 (800, 450)，屏幕大小 1600x900
    tracker.on_touch_event(800.0f, 450.0f, 1600, 900);
    auto gaze = tracker.get_gaze();
    // 指数平滑后应该接近 (0.5, 0.5)
    ASSERT_TRUE(std::fabs(gaze.x - 0.5f) < 0.01f);
    ASSERT_TRUE(std::fabs(gaze.y - 0.5f) < 0.01f);

    // 测试左上角点击：多次点击让EMA趋近 (0.1, 0.1)
    for (int i = 0; i < 15; i++) {
        tracker.on_touch_event(160.0f, 90.0f, 1600, 900);
    }
    gaze = tracker.get_gaze();
    ASSERT_TRUE(std::fabs(gaze.x - 0.1f) < 0.05f);
    ASSERT_TRUE(std::fabs(gaze.y - 0.1f) < 0.05f);

    return true;
}

// 测试：指数平滑 - 多次触控验证指数平滑
TEST_CASE(gaze_smooth) {
    GazeTracker tracker;

    // 第一次触控：左上角 (0.0, 0.0)
    tracker.on_touch_event(0.0f, 0.0f, 100, 100);
    auto gaze1 = tracker.get_gaze();

    // 第二次触控：右下角 (1.0, 1.0)
    tracker.on_touch_event(100.0f, 100.0f, 100, 100);
    auto gaze2 = tracker.get_gaze();

    // 由于指数平滑，第二次触控后注视点不应立即跳到 (1.0, 1.0)
    // 而应在 (0.0, 0.0) 和 (1.0, 1.0) 之间
    ASSERT_GT(gaze2.x, gaze1.x);  // X 应向右移动
    ASSERT_GT(gaze2.y, gaze1.y);  // Y 应向下移动
    ASSERT_LT(gaze2.x, 1.0f);    // 但不应到达右边界
    ASSERT_LT(gaze2.y, 1.0f);    // 但不应到达下边界

    // 继续多次触控右下角，注视点应逐渐趋近 (1.0, 1.0)
    for (int i = 0; i < 50; i++) {
        tracker.on_touch_event(100.0f, 100.0f, 100, 100);
    }
    auto gaze_final = tracker.get_gaze();
    ASSERT_GT(gaze_final.x, 0.9f);  // 应接近 1.0
    ASSERT_GT(gaze_final.y, 0.9f);  // 应接近 1.0

    return true;
}

// 测试：QP delta map - 验证 QP delta map 大小和范围
TEST_CASE(gaze_qp_delta_map) {
    GazeTracker tracker;

    // 生成 4x3 瓦片网格的 QP 调整图
    std::vector<int> qp_deltas;
    tracker.get_qp_delta_map(4, 3, qp_deltas);

    // 验证大小
    ASSERT_EQ(qp_deltas.size(), 12u);  // 4 * 3 = 12

    // 验证每个值在 [-8, +8] 范围内
    for (int delta : qp_deltas) {
        ASSERT_TRUE(delta >= -8 && delta <= 8);
    }

    return true;
}

// 测试：中心注视点时中心瓦片 QP 最低
TEST_CASE(gaze_qp_delta_center_focus) {
    GazeTracker tracker;

    // 确保注视点在中心
    tracker.on_touch_event(50.0f, 50.0f, 100, 100);

    // 生成 3x3 瓦片网格的 QP 调整图
    std::vector<int> qp_deltas;
    tracker.get_qp_delta_map(3, 3, qp_deltas);

    ASSERT_EQ(qp_deltas.size(), 9u);

    // 中心瓦片 (索引 4) 的 QP delta 应最小（负值最大）
    int center_qp = qp_deltas[4];  // 中心瓦片
    for (int i = 0; i < 9; i++) {
        if (i != 4) {
            ASSERT_TRUE(qp_deltas[i] >= center_qp);  // 中心瓦片 QP 应最低
        }
    }

    return true;
}

// 测试：重置 - reset 后恢复默认
TEST_CASE(gaze_reset) {
    GazeTracker tracker;

    // 多次触控右下角，使注视点趋近 (1.0, 1.0)
    for (int i = 0; i < 20; i++) {
        tracker.on_touch_event(100.0f, 100.0f, 100, 100);
    }
    auto gaze_before = tracker.get_gaze();
    // 经过多次指数平滑后应接近右下角
    ASSERT_GT(gaze_before.x, 0.9f);

    // 重置
    tracker.reset();

    // 重置后应恢复默认值
    auto gaze_after = tracker.get_gaze();
    ASSERT_TRUE(std::fabs(gaze_after.x - 0.5f) < 0.01f);
    ASSERT_TRUE(std::fabs(gaze_after.y - 0.5f) < 0.01f);
    ASSERT_TRUE(std::fabs(gaze_after.confidence - 0.5f) < 0.01f);

    return true;
}

// 测试：低置信度时 QP delta 范围缩小
TEST_CASE(gaze_confidence_effect) {
    GazeTracker tracker;

    // 高置信度注视点
    tracker.on_gaze_detected(0.5f, 0.5f, 1.0f);

    std::vector<int> qp_high;
    tracker.get_qp_delta_map(3, 3, qp_high);

    // 低置信度注视点
    tracker.on_gaze_detected(0.5f, 0.5f, 0.1f);

    std::vector<int> qp_low;
    tracker.get_qp_delta_map(3, 3, qp_low);

    // 计算高置信度和低置信度的 QP delta 范围
    int range_high = *std::max_element(qp_high.begin(), qp_high.end())
                   - *std::min_element(qp_high.begin(), qp_high.end());
    int range_low = *std::max_element(qp_low.begin(), qp_low.end())
                  - *std::min_element(qp_low.begin(), qp_low.end());

    // 低置信度时 QP delta 范围应小于或等于高置信度
    ASSERT_LT(range_low, range_high + 1);  // +1 容忍整数舍入

    return true;
}