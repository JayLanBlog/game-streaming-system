/**
 * @file test_integration.cpp
 * @brief 端到端集成测试
 *
 * 模拟完整的串流管线：帧构造 -> 变化检测 -> 编码 -> FEC，
 * 验证数据流在各模块间的完整性。
 */

#include "mock_reshade_api.h"
#include "test_framework.h"
#include "../stream_network/fec.h"
#include <cstring>

#ifdef HAS_FFMPEG
#include "../stream_encoder/tile_encoder.h"
#endif

using namespace gamestream;
using namespace gamestream::mock;

// ============================================================================
// 简化版 CPU 变化检测器（与 test_change_detection.cpp 中相同逻辑）
// ============================================================================

struct SimpleTileInfo {
    uint32_t index;
    uint32_t col;
    uint32_t row;
    float    change_ratio;
    bool     should_encode;
};

class SimpleChangeDetector {
public:
    bool init(uint32_t width, uint32_t height,
              uint32_t tile_cols = 4, uint32_t tile_rows = 4,
              float skip_threshold = 0.02f) {
        width_ = width; height_ = height;
        tile_cols_ = tile_cols; tile_rows_ = tile_rows;
        tile_width_ = width / tile_cols; tile_height_ = height / tile_rows;
        skip_threshold_ = skip_threshold;
        has_prev_frame_ = false;
        return true;
    }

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
                    info.change_ratio = 1.0f;
                    info.should_encode = true;
                } else {
                    info.change_ratio = compute_change_ratio(
                        rgba_data, prev_frame_data_.data(), col, row);
                    info.should_encode = (info.change_ratio >= skip_threshold_);
                }
                results_.push_back(info);
            }
        }
        uint32_t frame_size = width_ * height_ * 4;
        prev_frame_data_.assign(rgba_data, rgba_data + frame_size);
        has_prev_frame_ = true;
        return results_;
    }

private:
    float compute_change_ratio(const uint8_t* curr, const uint8_t* prev,
                               uint32_t col, uint32_t row) {
        uint32_t total = tile_width_ * tile_height_;
        uint32_t changed = 0;
        for (uint32_t y = 0; y < tile_height_; y++) {
            for (uint32_t x = 0; x < tile_width_; x++) {
                uint32_t px = col * tile_width_ + x;
                uint32_t py = row * tile_height_ + y;
                uint32_t off = (py * width_ + px) * 4;
                if (curr[off] != prev[off] || curr[off+1] != prev[off+1] ||
                    curr[off+2] != prev[off+2] || curr[off+3] != prev[off+3])
                    changed++;
            }
        }
        return static_cast<float>(changed) / static_cast<float>(total);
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
// 集成测试
// ============================================================================

// 测试：完整管线 - 帧构造 -> 变化检测 -> 编码(可选) -> FEC -> 验证
TEST_CASE(integration_full_pipeline) {
    // ---- 步骤 1: 创建 MockDevice ----
    MockDevice device;
    MockResourceDesc desc;
    desc.width = 128;
    desc.height = 72;
    desc.depth = 1;
    desc.layers = 1;
    desc.format = MockFormat::r8g8b8a8_unorm;
    desc.mip_levels = 1;
    desc.heap = MockMemoryHeap::gpu_only;
    desc.usage = 0;

    MockResource texture = device.create_resource(desc, MockResourceUsage::render_target);
    ASSERT_NE(texture, 0u);

    // ---- 步骤 2: 构造 RGBA 测试帧 (128x72, 纯色) ----
    uint32_t frame_size = 128 * 72 * 4;
    std::vector<uint8_t> frame_data(frame_size);
    for (uint32_t i = 0; i < 128 * 72; i++) {
        frame_data[i * 4 + 0] = 50;   // R
        frame_data[i * 4 + 1] = 100;  // G
        frame_data[i * 4 + 2] = 200;  // B
        frame_data[i * 4 + 3] = 255;  // A
    }

    // 写入 MockDevice 纹理
    device.set_texture_data(texture, frame_data, 128 * 4);

    // 验证数据已写入
    const MockTextureData* tex_data = device.get_texture_data(texture);
    ASSERT_TRUE(tex_data != nullptr);
    ASSERT_EQ(tex_data->pixel_data.size(), frame_size);
    ASSERT_TRUE(memcmp(tex_data->pixel_data.data(), frame_data.data(), frame_size) == 0);

    // ---- 步骤 3: 模拟变化检测 (CPU 比较) ----
    SimpleChangeDetector detector;
    detector.init(128, 72, 4, 4);

    // 第一帧：所有瓦片应 changed
    const auto& tiles1 = detector.detect(frame_data.data());
    ASSERT_EQ(tiles1.size(), 16u);
    uint32_t changed_count = 0;
    for (const auto& t : tiles1) {
        if (t.should_encode) changed_count++;
    }
    ASSERT_EQ(changed_count, 16u);  // 首帧全部 changed

    // ---- 步骤 4: 模拟编码 (如果 HAS_FFMPEG) ----
#ifdef HAS_FFMPEG
    {
        StreamConfig config;
        config.codec = CodecType::H264_CPU;
        config.target_fps = 60;
        config.bitrate = 4000000;
        config.qp = 28;
        config.zero_latency = true;
        config.gop_size = 1;
        config.max_b_frames = 0;

        TileEncoder encoder;
        bool ok = encoder.init(config, 32, 18, 4, 4);  // 128/4=32, 72/4=18
        ASSERT_TRUE(ok);

        // 编码第一个 changed 瓦片
        std::vector<uint8_t> encoded;
        ok = encoder.encode_tile(frame_data.data(), 128 * 4, 0, 0, encoded);
        ASSERT_TRUE(ok);
        ASSERT_GT(encoded.size(), 0u);

        encoder.destroy();
    }
#endif

    // ---- 步骤 5: 模拟 FEC 编码 ----
    FECEncoder fec_encoder;
    fec_encoder.configure(10, 2);

    // 模拟将帧数据分成 10 个数据包
    uint32_t pkt_size = frame_size / 10;
    for (uint8_t i = 0; i < 10; i++) {
        uint32_t offset = i * pkt_size;
        uint32_t size = (i == 9) ? (frame_size - offset) : pkt_size;
        fec_encoder.add_packet(i, frame_data.data() + offset, size);
    }

    ASSERT_TRUE(fec_encoder.has_parity());
    FECGroup fec_group = fec_encoder.take_group();
    ASSERT_EQ(fec_group.data_packets.size(), 10u);
    ASSERT_EQ(fec_group.parity_packets.size(), 2u);

    // ---- 步骤 6: 验证数据流完整性 ----
    // 模拟丢包后恢复
    FECDecoder fec_decoder;
    for (size_t i = 0; i < fec_group.data_packets.size(); i++) {
        if (fec_group.data_packets[i].first == 3) continue;  // 模拟丢失 seq=3
        const auto& pkt = fec_group.data_packets[i];
        fec_decoder.add_data_packet(pkt.first, pkt.second.data(),
                                    static_cast<uint32_t>(pkt.second.size()));
    }
    for (const auto& parity : fec_group.parity_packets) {
        fec_decoder.add_parity_packet(parity.first, parity.second.data(),
                                      static_cast<uint32_t>(parity.second.size()));
    }

    auto recovered = fec_decoder.recover();
    ASSERT_EQ(recovered.size(), 1u);
    ASSERT_EQ(recovered[0].first, 3);

    // 验证恢复数据正确
    uint32_t lost_offset = 3 * pkt_size;
    uint32_t lost_size = pkt_size;
    ASSERT_EQ(recovered[0].second.size(), lost_size);
    ASSERT_TRUE(memcmp(recovered[0].second.data(),
                       frame_data.data() + lost_offset, lost_size) == 0);

    // 清理 MockDevice 资源
    device.destroy_resource(texture);

    return true;
}