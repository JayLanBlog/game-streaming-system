/**
 * @file gaze_tracker.cpp
 * @brief 注视追踪器实现 - 关注区域检测与 QP 调整
 */

#include "gaze_tracker.h"
#include <cmath>
#include <algorithm>

namespace gamestream {

// ============================================================================
// 注视追踪参数
// ============================================================================
static constexpr float GAZE_SMOOTH_ALPHA = 0.3f;    ///< 注视点指数平滑系数
static constexpr int   QP_DELTA_MIN = -8;            ///< QP 最小增量 (最高质量)
static constexpr int   QP_DELTA_MAX = 8;             ///< QP 最大增量 (最低质量)
static constexpr float MIN_CONFIDENCE = 0.3f;        ///< 最低有效置信度

void GazeTracker::on_touch_event(float touch_x, float touch_y,
                                  uint32_t screen_w, uint32_t screen_h) {
    if (screen_w == 0 || screen_h == 0) {
        return;
    }

    // 将触控坐标归一化到 [0, 1]
    float norm_x = std::max(0.0f, std::min(1.0f, touch_x / static_cast<float>(screen_w)));
    float norm_y = std::max(0.0f, std::min(1.0f, touch_y / static_cast<float>(screen_h)));

    // 触控事件置信度较高 (用户明确交互)
    on_gaze_detected(norm_x, norm_y, 0.9f);
}

void GazeTracker::on_gaze_detected(float gaze_x, float gaze_y, float confidence) {
    // 限制输入范围
    gaze_x = std::max(0.0f, std::min(1.0f, gaze_x));
    gaze_y = std::max(0.0f, std::min(1.0f, gaze_y));
    confidence = std::max(0.0f, std::min(1.0f, confidence));

    // 指数平滑更新注视点
    gaze_.x = GAZE_SMOOTH_ALPHA * gaze_x + (1.0f - GAZE_SMOOTH_ALPHA) * gaze_.x;
    gaze_.y = GAZE_SMOOTH_ALPHA * gaze_y + (1.0f - GAZE_SMOOTH_ALPHA) * gaze_.y;
    gaze_.confidence = GAZE_SMOOTH_ALPHA * confidence + (1.0f - GAZE_SMOOTH_ALPHA) * gaze_.confidence;
}

void GazeTracker::get_qp_delta_map(uint32_t tile_cols, uint32_t tile_rows,
                                    std::vector<int>& qp_deltas) const {
    qp_deltas.resize(tile_cols * tile_rows);

    if (tile_cols == 0 || tile_rows == 0) {
        return;
    }

    // 使用有效置信度 (最低 0.3，确保即使低置信度也有一定效果)
    float effective_conf = std::max(MIN_CONFIDENCE, gaze_.confidence);

    for (uint32_t row = 0; row < tile_rows; ++row) {
        for (uint32_t col = 0; col < tile_cols; ++col) {
            // 计算瓦片中心坐标 (归一化)
            float tile_cx = (static_cast<float>(col) + 0.5f) / static_cast<float>(tile_cols);
            float tile_cy = (static_cast<float>(row) + 0.5f) / static_cast<float>(tile_rows);

            // 计算瓦片中心到注视点的欧氏距离
            float dx = tile_cx - gaze_.x;
            float dy = tile_cy - gaze_.y;
            float dist = std::sqrt(dx * dx + dy * dy);

            // 距离越近 QP 越低 (质量越高)
            // 对角线最大距离约为 sqrt(2) ≈ 1.414
            // 将距离映射到 [0, 1] 范围
            float normalized_dist = std::min(1.0f, dist / 1.414f);

            // QP 增量: 距离 0 → -8 (最高质量), 距离最大 → +8 (最低质量)
            int qp_delta = static_cast<int>(
                QP_DELTA_MIN + (QP_DELTA_MAX - QP_DELTA_MIN) * normalized_dist);

            // 乘以置信度: 高置信度 → 效果更强，低置信度 → 效果减弱
            // 当 confidence = MIN_CONFIDENCE 时，效果约为原来的 30%
            qp_delta = static_cast<int>(static_cast<float>(qp_delta) * effective_conf);

            // 限制范围
            qp_delta = std::max(QP_DELTA_MIN, std::min(QP_DELTA_MAX, qp_delta));

            qp_deltas[row * tile_cols + col] = qp_delta;
        }
    }
}

void GazeTracker::reset() {
    gaze_ = {0.5f, 0.5f, 0.5f};  // 默认注视点: 屏幕中心
}

} // namespace gamestream
