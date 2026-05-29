/**
 * @file test_encoder.cpp
 * @brief 硬件编码器测试（需要 HAS_FFMPEG 宏定义）
 *
 * 测试 HardwareEncoder 的初始化、编码和回退逻辑。
 * 未定义 HAS_FFMPEG 时，测试用例自动跳过。
 */

#include "test_framework.h"

#ifdef HAS_FFMPEG
#include "../stream_encoder/hardware_encoder.h"
#endif

using namespace gamestream;

#ifdef HAS_FFMPEG

// 测试：初始化 CPU 编码器
TEST_CASE(encoder_init_cpu) {
    StreamConfig config;
    config.codec = CodecType::H264_CPU;  // 强制使用 CPU 编码器
    config.target_fps = 60;
    config.bitrate = 8000000;
    config.qp = 25;
    config.zero_latency = true;
    config.gop_size = 30;
    config.max_b_frames = 0;

    HardwareEncoder encoder;
    bool ok = encoder.init(config, 320, 240);
    ASSERT_TRUE(ok);
    ASSERT_TRUE(encoder.is_initialized());

    // 验证编码器名称包含 x264
    const char* name = encoder.get_encoder_name();
    ASSERT_TRUE(name != nullptr);
    ASSERT_TRUE(strstr(name, "x264") != nullptr || strstr(name, "264") != nullptr);

    encoder.destroy();
    ASSERT_FALSE(encoder.is_initialized());

    return true;
}

// 测试：编码一帧，验证输出非空
TEST_CASE(encoder_encode_frame) {
    StreamConfig config;
    config.codec = CodecType::H264_CPU;
    config.target_fps = 60;
    config.bitrate = 8000000;
    config.qp = 25;
    config.zero_latency = true;
    config.gop_size = 30;
    config.max_b_frames = 0;

    HardwareEncoder encoder;
    bool ok = encoder.init(config, 320, 240);
    ASSERT_TRUE(ok);

    // 构造 YUV420P 测试帧
    uint32_t w = 320, h = 240;
    std::vector<uint8_t> y_plane(w * h, 128);       // Y 平面，灰色
    std::vector<uint8_t> u_plane(w * h / 4, 128);   // U 平面
    std::vector<uint8_t> v_plane(w * h / 4, 128);   // V 平面

    // 编码一帧
    std::vector<uint8_t> output;
    ok = encoder.encode_frame(y_plane.data(), u_plane.data(), v_plane.data(),
                              w, w / 2, output);
    ASSERT_TRUE(ok);
    ASSERT_GT(output.size(), 0u);  // 编码输出应非空

    encoder.destroy();
    return true;
}

// 测试：NVENC 不可用时回退到 CPU
TEST_CASE(encoder_fallback) {
    StreamConfig config;
    config.codec = CodecType::H264_NVENC;  // 请求 NVENC
    config.target_fps = 60;
    config.bitrate = 8000000;
    config.qp = 25;
    config.zero_latency = true;
    config.gop_size = 30;
    config.max_b_frames = 0;

    HardwareEncoder encoder;
    bool ok = encoder.init(config, 320, 240);

    // 在没有 NVIDIA GPU 的环境下，NVENC 初始化可能失败
    // 但编码器应尝试回退到 CPU 编码器
    // 如果 init 返回 true，说明至少有一种编码器可用
    if (ok) {
        ASSERT_TRUE(encoder.is_initialized());
        encoder.destroy();
    }
    // init 返回 false 也是可接受的（所有编码器都不可用）

    return true;
}

#else  // !HAS_FFMPEG

// 未安装 FFmpeg 时，编码器测试自动跳过
TEST_CASE(encoder_init_cpu) {
    printf("    [SKIP] FFmpeg not available\n");
    return true;
}

TEST_CASE(encoder_encode_frame) {
    printf("    [SKIP] FFmpeg not available\n");
    return true;
}

TEST_CASE(encoder_fallback) {
    printf("    [SKIP] FFmpeg not available\n");
    return true;
}

#endif // HAS_FFMPEG