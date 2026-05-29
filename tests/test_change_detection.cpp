/**
 * @file test_change_detection.cpp
 * @brief 变化检测测试 - 使用 CPU 采样逻辑验证瓦片变化检测
 *
 * 由于 GPUChangeDetector 依赖 reshade::api，这里创建一个简化的
 * CPU 版本，直接构造像素数据进行比较，验证变化检测逻辑的正确性。
 */

#include "mock_reshade_api.h"
#include "test_framework.h"
#include <cmath>

using namespace gamestream;
using namespace gamestream::mock;

// ============================================================================
// 简化的 CPU 变化检测器（模拟 GPUChangeDetector 的核心逻辑）
// ============================================================================

/// 简化版瓦片信息
struct SimpleTileInfo {
    uint32_t index;
    uint32_t col;
    uint32_t row;
    float    change_ratio;
    bool     should_encode;
};

/// 简化版 CPU 变化检测器
class SimpleChangeDetector {
public:
    bool init(uint32_t width, uint32_t height,
              uint32_t tile_cols = 4, uint32_t tile_rows = 4,
              float skip_threshold = 0.02f) {
        width_ = width;
        height_ = height;
        tile_cols_ = tile_cols;
        tile_rows_ = tile_rows;
        tile_width_ = width / tile_cols;
        tile_height_ = height / tile_rows;
        skip_threshold_ = skip_threshold;
        has_prev_frame_ = false;
        return true;
    }

    /// 检测当前帧相对于上一帧的瓦片变化
    const std::vector<SimpleTileInfo>& detect(const uint8_t* rgba_data) {
        results_.clear();

        for (uint32_t row = 0; row < tile_rows_; row++) {
            for (uint32_t col = 0; col < tile_cols_; col++) {
                uint32_t index = row * tile_cols_ + col;
                SimpleTileInfo info;
                info.index = index;
                info.col = col;
                info.row = row;

                if (!has_prev_frame_) {
                    // 首帧：所有瓦片标记为 changed
                    info.change_ratio = 1.0f;
                    info.should_encode = true;
                } else {
                    // 计算变化比率
                    info.change_ratio = compute_change_ratio(
                        rgba_data, prev_frame_data_.data(), col, row);
                    info.should_encode = (info.change_ratio >= skip_threshold_);
                }

                results_.push_back(info);
            }
        }

        // 保存当前帧作为下一帧的参考
        uint32_t frame_size = width_ * height_ * 4;
        prev_frame_data_.assign(rgba_data, rgba_data + frame_size);
        has_prev_frame_ = true;

        return results_;
    }

private:
    /// 计算单个瓦片的变化比率
    float compute_change_ratio(const uint8_t* curr, const uint8_t* prev,
                               uint32_t col, uint32_t row) {
        uint32_t total_pixels = tile_width_ * tile_height_;
        uint32_t changed_pixels = 0;

        for (uint32_t y = 0; y < tile_height_; y++) {
            for (uint32_t x = 0; x < tile_width_; x++) {
                uint32_t px = col * tile_width_ + x;
                uint32_t py = row * tile_height_ + y;
                uint32_t offset = (py * width_ + px) * 4;

                // 比较 RGBA 四个通道
                bool diff = (curr[offset + 0] != prev[offset + 0] ||
                             curr[offset + 1] != prev[offset + 1] ||
                             curr[offset + 2] != prev[offset + 2] ||
                             curr[offset + 3] != prev[offset + 3]);
                if (diff) changed_pixels++;
            }
        }

        return static_cast<float>(changed_pixels) / static_cast<float>(total_pixels);
    }

    uint32_t width_ = 0, height_ = 0;
    uint32_t tile_cols_ = 4, tile_rows_ = 4;
    uint32_t tile_width_ = 0, tile_height_ = 0;
    float skip_threshold_ = 0.02f;
    bool has_prev_frame_ = false;
    std::vector<uint8_t> prev_frame_data_;
    std::vector<SimpleTileInfo> results_;
};

// ============================================================================
// 辅助函数
// ============================================================================

/// 生成纯色 RGBA 帧
static std::vector<uint8_t> make_solid_frame(uint32_t w, uint32_t h,
                                              uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> frame(w * h * 4);
    for (uint32_t i = 0; i < w * h; i++) {
        frame[i * 4 + 0] = r;
        frame[i * 4 + 1] = g;
        frame[i * 4 + 2] = b;
        frame[i * 4 + 3] = 255;
    }
    return frame;
}

/// 生成部分变化的帧（指定瓦片区域填充不同颜色）
static std::vector<uint8_t> make_partial_change_frame(uint32_t w, uint32_t h,
                                                      uint32_t tile_cols, uint32_t tile_rows,
                                                      const std::vector<bool>& changed_tiles,
                                                      uint8_t base_r, uint8_t base_g, uint8_t base_b,
                                                      uint8_t change_r, uint8_t change_g, uint8_t change_b) {
    auto frame = make_solid_frame(w, h, base_r, base_g, base_b);
    uint32_t tw = w / tile_cols;
    uint32_t th = h / tile_rows;

    for (uint32_t idx = 0; idx < changed_tiles.size() && idx < (uint32_t)(tile_cols * tile_rows); idx++) {
        if (!changed_tiles[idx]) continue;
        uint32_t col = idx % tile_cols;
        uint32_t row = idx / tile_cols;
        for (uint32_t y = row * th; y < (row + 1) * th; y++) {
            for (uint32_t x = col * tw; x < (col + 1) * tw; x++) {
                uint32_t offset = (y * w + x) * 4;
                frame[offset + 0] = change_r;
                frame[offset + 1] = change_g;
                frame[offset + 2] = change_b;
                frame[offset + 3] = 255;
            }
        }
    }
    return frame;
}

// ============================================================================
// 测试用例
// ============================================================================

// 测试：首帧所有瓦片标记为 changed
TEST_CASE(change_detect_first_frame) {
    SimpleChangeDetector detector;
    detector.init(128, 72, 4, 4);

    auto frame = make_solid_frame(128, 72, 100, 150, 200);
    const auto& results = detector.detect(frame.data());

    ASSERT_EQ(results.size(), 16u);  // 4x4 = 16 个瓦片

    // 首帧所有瓦片都应标记为 changed
    for (const auto& tile : results) {
        ASSERT_TRUE(tile.should_encode);
        ASSERT_EQ(tile.change_ratio, 1.0f);
    }

    return true;
}

// 测试：相同帧，所有瓦片应标记为 skipped
TEST_CASE(change_detect_no_change) {
    SimpleChangeDetector detector;
    detector.init(128, 72, 4, 4);

    // 第一帧
    auto frame = make_solid_frame(128, 72, 100, 150, 200);
    detector.detect(frame.data());

    // 第二帧完全相同
    const auto& results = detector.detect(frame.data());
    ASSERT_EQ(results.size(), 16u);

    // 所有瓦片的变化比率应为 0，不需要编码
    for (const auto& tile : results) {
        ASSERT_FALSE(tile.should_encode);
        ASSERT_EQ(tile.change_ratio, 0.0f);
    }

    return true;
}

// 测试：部分变化，只有变化瓦片被标记
TEST_CASE(change_detect_partial_change) {
    SimpleChangeDetector detector;
    detector.init(128, 72, 4, 4);

    // 第一帧：纯蓝色
    auto frame1 = make_solid_frame(128, 72, 0, 0, 255);
    detector.detect(frame1.data());

    // 第二帧：只有瓦片 (col=1,row=1) 和 (col=3,row=2) 变为红色
    std::vector<bool> changed = {
        false, false, false, false,
        false, true,  false, false,
        false, false, false, true,
        false, false, false, false,
    };
    auto frame2 = make_partial_change_frame(128, 72, 4, 4, changed,
                                            0, 0, 255, 255, 0, 0);
    const auto& results = detector.detect(frame2.data());

    ASSERT_EQ(results.size(), 16u);

    // 验证只有变化的瓦片被标记为需要编码
    uint32_t changed_count = 0;
    for (const auto& tile : results) {
        if (tile.should_encode) {
            changed_count++;
            // 变化的瓦片索引应为 5 (col=1,row=1) 和 11 (col=3,row=2)
            ASSERT_TRUE(tile.index == 5 || tile.index == 11);
            ASSERT_GT(tile.change_ratio, 0.0f);
        } else {
            ASSERT_EQ(tile.change_ratio, 0.0f);
        }
    }
    ASSERT_EQ(changed_count, 2u);

    return true;
}

// 测试：完全不同的帧，所有瓦片 changed
TEST_CASE(change_detect_full_change) {
    SimpleChangeDetector detector;
    detector.init(128, 72, 4, 4);

    // 第一帧：纯蓝色
    auto frame1 = make_solid_frame(128, 72, 0, 0, 255);
    detector.detect(frame1.data());

    // 第二帧：纯红色（完全不同）
    auto frame2 = make_solid_frame(128, 72, 255, 0, 0);
    const auto& results = detector.detect(frame2.data());

    ASSERT_EQ(results.size(), 16u);

    // 所有瓦片都应标记为 changed
    for (const auto& tile : results) {
        ASSERT_TRUE(tile.should_encode);
        ASSERT_GT(tile.change_ratio, 0.0f);
    }

    return true;
}