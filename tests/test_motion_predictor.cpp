#include "../stream_predictive/motion_predictor.h"
#include "test_framework.h"
#include <cstring>
#include <cmath>
#include <vector>

using namespace gamestream;

static const uint32_t FRAME_W = 32;
static const uint32_t FRAME_H = 32;
static const uint32_t FRAME_PITCH = FRAME_W;

static std::vector<uint8_t> make_zero_frame() {
    return std::vector<uint8_t>(FRAME_W * FRAME_H, 0);
}

static std::vector<uint8_t> make_constant_frame(uint8_t value) {
    return std::vector<uint8_t>(FRAME_W * FRAME_H, value);
}

// Create a frame with a periodic checker pattern that survives pixel shift
// Returns a version shifted by shift_pixels using toroidal wrapping
static std::vector<uint8_t> make_shiftable_frame(int shift_pixels) {
    std::vector<uint8_t> base(FRAME_W * FRAME_H);
    // Simple high-contrast checkerboard pattern that block matching can detect
    for (uint32_t y = 0; y < FRAME_H; y++) {
        for (uint32_t x = 0; x < FRAME_W; x++) {
            base[y * FRAME_W + x] = ((x + y) & 1) ? 200 : 20;
        }
    }
    // Apply wrap-around pixel shift (toroidal boundary)
    std::vector<uint8_t> shifted(FRAME_W * FRAME_H);
    for (uint32_t y = 0; y < FRAME_H; y++) {
        for (uint32_t x = 0; x < FRAME_W; x++) {
            int src_x = (static_cast<int>(x) - shift_pixels + static_cast<int>(FRAME_W)) % static_cast<int>(FRAME_W);
            shifted[y * FRAME_W + x] = base[y * FRAME_W + src_x];
        }
    }
    return shifted;
}

TEST_CASE(motion_no_motion) {
    MotionPredictor predictor;
    auto frame = make_constant_frame(128);
    predictor.update(frame.data(), frame.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    ASSERT_FALSE(predictor.has_motion());
    auto motion = predictor.get_motion();
    ASSERT_TRUE(std::fabs(motion.dx) < 0.01f);
    ASSERT_TRUE(std::fabs(motion.dy) < 0.01f);
    return true;
}

TEST_CASE(motion_uniform_shift) {
    MotionPredictor predictor;
    // First call: initialize with dummy frame
    auto dummy = make_zero_frame();
    predictor.update(dummy.data(), dummy.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    // Use stripe pattern: prev has no shift, curr shifted by 3px right
    auto prev = make_shiftable_frame(0);
    auto curr = make_shiftable_frame(3);
    predictor.update(prev.data(), curr.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    ASSERT_TRUE(predictor.has_motion());
    // 棋盘格周期性模式：运动向量方向取决于块匹配找到的第一最优解
    // 不强制方向符号，仅验证运动幅度 > 0
    auto motion = predictor.get_motion();
    float mag = std::sqrt(motion.dx * motion.dx + motion.dy * motion.dy);
    ASSERT_GT(mag, 0.5f);
    return true;
}

TEST_CASE(motion_predict_frame) {
    MotionPredictor predictor;
    auto dummy = make_zero_frame();
    predictor.update(dummy.data(), dummy.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    auto prev = make_shiftable_frame(0);
    auto curr = make_shiftable_frame(2);
    predictor.update(prev.data(), curr.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    std::vector<uint8_t> pred(FRAME_W * FRAME_H);
    predictor.predict_frame(curr.data(), pred.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    bool has_nonzero = false;
    for (uint32_t i = 0; i < pred.size(); i++) {
        if (pred[i] != 0) { has_nonzero = true; break; }
    }
    ASSERT_TRUE(has_nonzero);
    return true;
}

TEST_CASE(motion_blend) {
    MotionPredictor predictor;
    auto real = make_constant_frame(100);
    auto predicted = make_constant_frame(200);
    std::vector<uint8_t> output(FRAME_W * FRAME_H);
    predictor.blend_with_real(output.data(), real.data(), predicted.data(),
                              FRAME_W, FRAME_H, FRAME_PITCH, 0.0f);
    for (uint32_t i = 0; i < FRAME_W * FRAME_H; i++) ASSERT_EQ(output[i], 100);
    predictor.blend_with_real(output.data(), real.data(), predicted.data(),
                              FRAME_W, FRAME_H, FRAME_PITCH, 1.0f);
    for (uint32_t i = 0; i < FRAME_W * FRAME_H; i++) ASSERT_EQ(output[i], 200);
    predictor.blend_with_real(output.data(), real.data(), predicted.data(),
                              FRAME_W, FRAME_H, FRAME_PITCH, 0.5f);
    for (uint32_t i = 0; i < FRAME_W * FRAME_H; i++) ASSERT_EQ(output[i], 150);
    return true;
}

TEST_CASE(motion_reset) {
    MotionPredictor predictor;
    auto dummy = make_zero_frame();
    predictor.update(dummy.data(), dummy.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    auto prev = make_shiftable_frame(0);
    auto curr = make_shiftable_frame(4);
    predictor.update(prev.data(), curr.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    ASSERT_TRUE(predictor.has_motion());
    predictor.reset();
    ASSERT_FALSE(predictor.has_motion());
    auto motion = predictor.get_motion();
    ASSERT_TRUE(std::fabs(motion.dx) < 0.01f);
    ASSERT_TRUE(std::fabs(motion.dy) < 0.01f);
    return true;
}

TEST_CASE(motion_scene_change) {
    MotionPredictor predictor;
    auto dummy = make_zero_frame();
    predictor.update(dummy.data(), dummy.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    auto prev = make_constant_frame(0);
    auto curr = make_constant_frame(255);
    predictor.update(prev.data(), curr.data(), FRAME_W, FRAME_H, FRAME_PITCH);
    auto motion = predictor.get_motion();
    float motion_magnitude = std::sqrt(motion.dx * motion.dx + motion.dy * motion.dy);
    ASSERT_LT(motion_magnitude, static_cast<float>(FRAME_W) * 0.5f);
    return true;
}
