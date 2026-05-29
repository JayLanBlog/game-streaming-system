/**
 * @file motion_predictor.cpp
 * @brief 运动预测器实现 - 块匹配运动估计与帧外推
 */

#include "motion_predictor.h"
#include <cmath>
#include <algorithm>
#include <cstring>

namespace gamestream {

namespace detail {

/**
 * @brief 双线性插值采样
 *
 * 从图像中按亚像素坐标取值，使用双线性插值。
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
    // 将坐标限制在有效范围内
    x = std::max(0.0f, std::min(static_cast<float>(width - 1), x));
    y = std::max(0.0f, std::min(static_cast<float>(height - 1), y));

    int x0 = static_cast<int>(x);
    int y0 = static_cast<int>(y);
    int x1 = std::min(x0 + 1, static_cast<int>(width - 1));
    int y1 = std::min(y0 + 1, static_cast<int>(height - 1));

    float fx = x - static_cast<float>(x0);
    float fy = y - static_cast<float>(y0);

    // 四邻域像素值
    float v00 = static_cast<float>(data[y0 * pitch + x0]);
    float v10 = static_cast<float>(data[y0 * pitch + x1]);
    float v01 = static_cast<float>(data[y1 * pitch + x0]);
    float v11 = static_cast<float>(data[y1 * pitch + x1]);

    // 双线性插值
    float v0 = v00 * (1.0f - fx) + v10 * fx;
    float v1 = v01 * (1.0f - fx) + v11 * fx;
    float result = v0 * (1.0f - fy) + v1 * fy;

    return static_cast<uint8_t>(std::max(0.0f, std::min(255.0f, result)));
}

/**
 * @brief 计算两个块之间的 SAD (绝对差值和)
 *
 * @param prev   前一帧数据
 * @param curr   当前帧数据
 * @param pitch  行跨度
 * @param ox     前一帧块左上角 X
 * @param oy     前一帧块左上角 Y
 * @param cx     当前帧块左上角 X
 * @param cy     当前帧块左上角 Y
 * @param bw     块宽度
 * @param bh     块高度
 * @return SAD 值
 */
inline uint32_t compute_sad(const uint8_t* prev, const uint8_t* curr,
                             uint32_t pitch,
                             uint32_t ox, uint32_t oy,
                             uint32_t cx, uint32_t cy,
                             uint32_t bw, uint32_t bh) {
    uint32_t sad = 0;
    for (uint32_t j = 0; j < bh; ++j) {
        const uint8_t* p_row = prev + (oy + j) * pitch + ox;
        const uint8_t* c_row = curr + (cy + j) * pitch + cx;
        for (uint32_t i = 0; i < bw; ++i) {
            int diff = static_cast<int>(p_row[i]) - static_cast<int>(c_row[i]);
            sad += static_cast<uint32_t>(diff < 0 ? -diff : diff);
        }
    }
    return sad;
}

} // namespace detail

// ============================================================================
// 运动估计参数
// ============================================================================
static constexpr int    SEARCH_RANGE    = 4;      ///< 搜索范围 (±4 像素)
static constexpr int    SEARCH_STEP     = 1;      ///< 搜索步长
static constexpr float  SAD_SCENE_THRESHOLD = 8000.0f; ///< 场景切换 SAD 阈值 (每块)
static constexpr float  MOTION_THRESHOLD = 0.1f;  ///< 显著运动阈值 (像素)
static constexpr float  SMOOTH_ALPHA    = 0.3f;   ///< 运动向量指数平滑系数

void MotionPredictor::update(const uint8_t* prev_y, const uint8_t* curr_y,
                              uint32_t width, uint32_t height, uint32_t pitch,
                              uint32_t block_size) {
    // 第一帧无参考，直接拷贝并标记
    if (first_frame_ || prev_y == nullptr) {
        first_frame_ = false;
        smooth_motion_ = {0.0f, 0.0f};
        has_motion_ = false;
        return;
    }

    // 块匹配运动估计
    float total_dx = 0.0f;
    float total_dy = 0.0f;
    uint32_t block_count = 0;
    uint32_t scene_blocks = 0;

    // 遍历所有 16x16 块
    uint32_t blocks_x = width / block_size;
    uint32_t blocks_y = height / block_size;

    for (uint32_t by = 0; by < blocks_y; ++by) {
        for (uint32_t bx = 0; bx < blocks_x; ++bx) {
            uint32_t cx = bx * block_size;
            uint32_t cy = by * block_size;

            // 在搜索范围内寻找最佳匹配
            uint32_t best_sad = UINT32_MAX;
            int best_dx = 0;
            int best_dy = 0;

            for (int dy = -SEARCH_RANGE; dy <= SEARCH_RANGE; dy += SEARCH_STEP) {
                for (int dx = -SEARCH_RANGE; dx <= SEARCH_RANGE; dx += SEARCH_STEP) {
                    // 检查搜索位置是否在图像范围内
                    int ref_x = static_cast<int>(cx) + dx;
                    int ref_y = static_cast<int>(cy) + dy;
                    if (ref_x < 0 || ref_y < 0 ||
                        ref_x + static_cast<int>(block_size) > static_cast<int>(width) ||
                        ref_y + static_cast<int>(block_size) > static_cast<int>(height)) {
                        continue;
                    }

                    uint32_t sad = detail::compute_sad(
                        prev_y, curr_y, pitch,
                        static_cast<uint32_t>(ref_x), static_cast<uint32_t>(ref_y),
                        cx, cy, block_size, block_size);

                    if (sad < best_sad) {
                        best_sad = sad;
                        best_dx = dx;
                        best_dy = dy;
                    }
                }
            }

            // 场景切换检测: SAD 过大说明不是简单运动
            float avg_sad = static_cast<float>(best_sad) /
                            static_cast<float>(block_size * block_size);
            if (avg_sad > SAD_SCENE_THRESHOLD) {
                scene_blocks++;
                continue;
            }

            total_dx += static_cast<float>(best_dx);
            total_dy += static_cast<float>(best_dy);
            block_count++;
        }
    }

    // 如果超过一半的块触发场景切换，则认为是场景切换
    uint32_t total_blocks = blocks_x * blocks_y;
    if (total_blocks > 0 && scene_blocks > total_blocks / 2) {
        smooth_motion_ = {0.0f, 0.0f};
        has_motion_ = false;
        return;
    }

    // 计算平均运动向量
    if (block_count > 0) {
        float avg_dx = total_dx / static_cast<float>(block_count);
        float avg_dy = total_dy / static_cast<float>(block_count);

        // 指数平滑滤波
        smooth_motion_.dx = SMOOTH_ALPHA * avg_dx + (1.0f - SMOOTH_ALPHA) * smooth_motion_.dx;
        smooth_motion_.dy = SMOOTH_ALPHA * avg_dy + (1.0f - SMOOTH_ALPHA) * smooth_motion_.dy;
    }

    // 判断是否有显著运动
    float motion_mag = std::sqrt(smooth_motion_.dx * smooth_motion_.dx +
                                  smooth_motion_.dy * smooth_motion_.dy);
    has_motion_ = (motion_mag > MOTION_THRESHOLD);
}

void MotionPredictor::predict_frame(const uint8_t* curr_y, uint8_t* pred_y,
                                     uint32_t width, uint32_t height, uint32_t pitch,
                                     float extrapolation_factor) {
    if (curr_y == nullptr || pred_y == nullptr) {
        return;
    }

    // 计算外推位移: 当前运动向量 * 外推因子
    float shift_x = smooth_motion_.dx * extrapolation_factor;
    float shift_y = smooth_motion_.dy * extrapolation_factor;

    // 对每个像素沿运动方向偏移采样
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width; ++x) {
            // 从偏移后的位置采样 (反向映射)
            float src_x = static_cast<float>(x) - shift_x;
            float src_y = static_cast<float>(y) - shift_y;
            pred_y[y * pitch + x] = detail::bilinear_sample(
                curr_y, pitch, width, height, src_x, src_y);
        }
    }
}

void MotionPredictor::blend_with_real(uint8_t* dest, const uint8_t* real,
                                       const uint8_t* predicted,
                                       uint32_t width, uint32_t height, uint32_t pitch,
                                       float blend) {
    if (dest == nullptr || real == nullptr || predicted == nullptr) {
        return;
    }

    // 限制混合因子范围
    blend = std::max(0.0f, std::min(1.0f, blend));
    float inv_blend = 1.0f - blend;

    for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* r_row = real + y * pitch;
        const uint8_t* p_row = predicted + y * pitch;
        uint8_t* d_row = dest + y * pitch;
        for (uint32_t x = 0; x < width; ++x) {
            float val = static_cast<float>(r_row[x]) * inv_blend +
                        static_cast<float>(p_row[x]) * blend;
            d_row[x] = static_cast<uint8_t>(
                std::max(0.0f, std::min(255.0f, val)));
        }
    }
}

void MotionPredictor::reset() {
    smooth_motion_ = {0.0f, 0.0f};
    has_motion_ = false;
    first_frame_ = true;
}

} // namespace gamestream
