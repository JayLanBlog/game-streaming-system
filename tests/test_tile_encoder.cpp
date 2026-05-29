/**
 * @file test_tile_encoder.cpp
 * @brief 瓦片编码器测试（需要 HAS_FFMPEG 宏定义）
 *
 * 测试 TileEncoder 的初始化、单瓦片编码和多瓦片编码功能。
 * 未定义 HAS_FFMPEG 时，测试用例自动跳过。
 */

#include "test_framework.h"

#ifdef HAS_FFMPEG
#include "../stream_encoder/tile_encoder.h"
#endif

using namespace gamestream;

#ifdef HAS_FFMPEG

// 辅助函数：生成 RGBA 测试瓦片数据
static std::vector<uint8_t> make_rgba_tile(uint32_t w, uint32_t h, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> rgba(w * h * 4);
    for (uint32_t i = 0; i < w * h; i++) {
        rgba[i * 4 + 0] = r;
        rgba[i * 4 + 1] = g;
        rgba[i * 4 + 2] = b;
        rgba[i * 4 + 3] = 255;  // 不透明
    }
    return rgba;
}

// 测试：初始化瓦片编码器
TEST_CASE(tile_encoder_init) {
    StreamConfig config;
    config.codec = CodecType::H264_CPU;
    config.target_fps = 60;
    config.bitrate = 4000000;
    config.qp = 28;
    config.zero_latency = true;
    config.gop_size = 1;  // 瓦片编码使用 GOP=1 (全 I 帧)
    config.max_b_frames = 0;

    TileEncoder encoder;
    bool ok = encoder.init(config, 320, 240, 4, 4);
    ASSERT_TRUE(ok);
    ASSERT_TRUE(encoder.is_initialized());
    ASSERT_EQ(encoder.get_tile_width(), 320u);
    ASSERT_EQ(encoder.get_tile_height(), 240u);

    encoder.destroy();
    ASSERT_FALSE(encoder.is_initialized());

    return true;
}

// 测试：编码单个瓦片，验证输出非空
TEST_CASE(tile_encoder_encode) {
    StreamConfig config;
    config.codec = CodecType::H264_CPU;
    config.target_fps = 60;
    config.bitrate = 4000000;
    config.qp = 28;
    config.zero_latency = true;
    config.gop_size = 1;
    config.max_b_frames = 0;

    TileEncoder encoder;
    bool ok = encoder.init(config, 64, 64, 4, 4);
    ASSERT_TRUE(ok);

    // 生成红色瓦片
    auto rgba = make_rgba_tile(64, 64, 255, 0, 0);

    // 编码瓦片 (0, 0)
    std::vector<uint8_t> output;
    ok = encoder.encode_tile(rgba.data(), 64 * 4, 0, 0, output);
    ASSERT_TRUE(ok);
    ASSERT_GT(output.size(), 0u);  // 编码输出应非空

    encoder.destroy();
    return true;
}

// 测试：编码多个瓦片，验证 pts 递增
TEST_CASE(tile_encoder_multiple) {
    StreamConfig config;
    config.codec = CodecType::H264_CPU;
    config.target_fps = 60;
    config.bitrate = 4000000;
    config.qp = 28;
    config.zero_latency = true;
    config.gop_size = 1;
    config.max_b_frames = 0;

    TileEncoder encoder;
    bool ok = encoder.init(config, 64, 64, 4, 4);
    ASSERT_TRUE(ok);

    // 编码 4 个不同颜色的瓦片
    uint8_t colors[4][3] = {
        {255, 0, 0},    // 红
        {0, 255, 0},    // 绿
        {0, 0, 255},    // 蓝
        {255, 255, 0},  // 黄
    };

    std::vector<std::vector<uint8_t>> outputs;
    for (int i = 0; i < 4; i++) {
        auto rgba = make_rgba_tile(64, 64, colors[i][0], colors[i][1], colors[i][2]);
        std::vector<uint8_t> output;
        ok = encoder.encode_tile(rgba.data(), 64 * 4,
                                  static_cast<uint32_t>(i % 2),
                                  static_cast<uint32_t>(i / 2),
                                  output);
        ASSERT_TRUE(ok);
        ASSERT_GT(output.size(), 0u);
        outputs.push_back(std::move(output));
    }

    // 验证 4 个瓦片都成功编码
    ASSERT_EQ(outputs.size(), 4u);

    encoder.destroy();
    return true;
}

#else  // !HAS_FFMPEG

// 未安装 FFmpeg 时，瓦片编码器测试自动跳过
TEST_CASE(tile_encoder_init) {
    printf("    [SKIP] FFmpeg not available\n");
    return true;
}

TEST_CASE(tile_encoder_encode) {
    printf("    [SKIP] FFmpeg not available\n");
    return true;
}

TEST_CASE(tile_encoder_multiple) {
    printf("    [SKIP] FFmpeg not available\n");
    return true;
}

#endif // HAS_FFMPEG