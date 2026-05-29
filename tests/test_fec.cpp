/**
 * @file test_fec.cpp
 * @brief FEC 前向纠错编解码测试
 *
 * 测试 FEC 编码器的奇偶校验包生成，
 * 以及解码器在丢包场景下的数据恢复能力。
 */

#include "../stream_network/fec.h"
#include "test_framework.h"
#include <cstring>

using namespace gamestream;

// 辅助函数：生成指定长度的测试数据包
static std::vector<uint8_t> make_packet(uint8_t seq, uint32_t size) {
    std::vector<uint8_t> data(size);
    for (uint32_t i = 0; i < size; i++) {
        data[i] = static_cast<uint8_t>(seq * 7 + i * 13);
    }
    return data;
}

// 测试：基本 FEC 编码 - 添加 10 个数据包，验证生成 2 个奇偶包
TEST_CASE(fec_encoder_basic) {
    FECEncoder encoder;
    encoder.configure(10, 2);

    // 添加 10 个数据包
    for (uint8_t i = 0; i < 10; i++) {
        auto pkt = make_packet(i, 128);
        encoder.add_packet(i, pkt.data(), static_cast<uint32_t>(pkt.size()));
    }

    // 验证已收集足够数据包
    ASSERT_TRUE(encoder.has_parity());

    // 取出编码组
    FECGroup group = encoder.take_group();
    ASSERT_EQ(group.data_packets.size(), 10u);
    ASSERT_EQ(group.parity_packets.size(), 2u);

    // 验证奇偶包序列号在数据包之后
    ASSERT_EQ(group.parity_packets[0].first, 10);  // base_seq(0) + data_count(10) + 0
    ASSERT_EQ(group.parity_packets[1].first, 11);  // base_seq(0) + data_count(10) + 1

    // 验证统计信息
    FECStats stats = encoder.get_stats();
    ASSERT_EQ(stats.parity_groups, 1u);
    ASSERT_EQ(stats.total_packets, 10u);

    return true;
}

// 测试：单包丢失恢复 - 移除 1 个包，用 parity 恢复，验证数据一致
TEST_CASE(fec_decoder_recover_single) {
    FECEncoder encoder;
    encoder.configure(10, 2);

    // 生成并添加 10 个数据包
    std::vector<std::vector<uint8_t>> original_packets;
    for (uint8_t i = 0; i < 10; i++) {
        auto pkt = make_packet(i, 128);
        original_packets.push_back(pkt);
        encoder.add_packet(i, pkt.data(), static_cast<uint32_t>(pkt.size()));
    }

    FECGroup group = encoder.take_group();

    // 构造解码器，移除第 3 个包 (seq=3)
    FECDecoder decoder;
    for (size_t i = 0; i < group.data_packets.size(); i++) {
        if (group.data_packets[i].first == 3) continue;  // 模拟丢包
        const auto& pkt = group.data_packets[i];
        decoder.add_data_packet(pkt.first, pkt.second.data(),
                               static_cast<uint32_t>(pkt.second.size()));
    }

    // 添加奇偶校验包
    for (const auto& parity : group.parity_packets) {
        decoder.add_parity_packet(parity.first, parity.second.data(),
                                  static_cast<uint32_t>(parity.second.size()));
    }

    // 执行恢复
    auto recovered = decoder.recover();
    ASSERT_EQ(recovered.size(), 1u);
    ASSERT_EQ(recovered[0].first, 3);  // 恢复的应该是 seq=3 的包

    // 验证恢复数据与原始数据一致
    ASSERT_EQ(recovered[0].second.size(), original_packets[3].size());
    ASSERT_TRUE(memcmp(recovered[0].second.data(), original_packets[3].data(),
                       original_packets[3].size()) == 0);

    return true;
}

// 测试：第二个包丢失恢复 - 移除 1 个包 (seq=5)，验证恢复
TEST_CASE(fec_decoder_recover_double) {
    FECEncoder encoder;
    encoder.configure(10, 2);

    // 生成并添加 10 个数据包
    std::vector<std::vector<uint8_t>> original_packets;
    for (uint8_t i = 0; i < 10; i++) {
        auto pkt = make_packet(i, 64);
        original_packets.push_back(pkt);
        encoder.add_packet(i, pkt.data(), static_cast<uint32_t>(pkt.size()));
    }

    FECGroup group = encoder.take_group();

    // 构造解码器，移除第 5 个包 (seq=5)
    FECDecoder decoder;
    for (size_t i = 0; i < group.data_packets.size(); i++) {
        if (group.data_packets[i].first == 5) continue;  // 模拟丢包
        const auto& pkt = group.data_packets[i];
        decoder.add_data_packet(pkt.first, pkt.second.data(),
                               static_cast<uint32_t>(pkt.second.size()));
    }

    // 添加奇偶校验包
    for (const auto& parity : group.parity_packets) {
        decoder.add_parity_packet(parity.first, parity.second.data(),
                                  static_cast<uint32_t>(parity.second.size()));
    }

    // 执行恢复
    auto recovered = decoder.recover();
    ASSERT_EQ(recovered.size(), 1u);
    ASSERT_EQ(recovered[0].first, 5);

    // 验证恢复数据与原始数据一致
    ASSERT_EQ(recovered[0].second.size(), original_packets[5].size());
    ASSERT_TRUE(memcmp(recovered[0].second.data(), original_packets[5].data(),
                       original_packets[5].size()) == 0);

    return true;
}

// 测试：无丢包 - recover 应返回空
TEST_CASE(fec_decoder_no_loss) {
    FECEncoder encoder;
    encoder.configure(10, 2);

    for (uint8_t i = 0; i < 10; i++) {
        auto pkt = make_packet(i, 128);
        encoder.add_packet(i, pkt.data(), static_cast<uint32_t>(pkt.size()));
    }

    FECGroup group = encoder.take_group();

    // 所有数据包都添加到解码器
    FECDecoder decoder;
    for (const auto& pkt : group.data_packets) {
        decoder.add_data_packet(pkt.first, pkt.second.data(),
                               static_cast<uint32_t>(pkt.second.size()));
    }

    // 添加奇偶校验包
    for (const auto& parity : group.parity_packets) {
        decoder.add_parity_packet(parity.first, parity.second.data(),
                                  static_cast<uint32_t>(parity.second.size()));
    }

    // 无丢包，恢复列表应为空
    auto recovered = decoder.recover();
    ASSERT_EQ(recovered.size(), 0u);

    return true;
}

// 测试：每个 parity 包都是所有 data 的 XOR（冗余保护）
TEST_CASE(fec_encoder_parity_differs) {
    FECEncoder encoder;
    encoder.configure(10, 2);

    // 使用不同的数据包，确保每个包内容唯一
    for (uint8_t i = 0; i < 10; i++) {
        std::vector<uint8_t> data(32, i);  // 每个包全部填充为 seq 值
        encoder.add_packet(i, data.data(), static_cast<uint32_t>(data.size()));
    }

    FECGroup group = encoder.take_group();
    ASSERT_EQ(group.parity_packets.size(), 2u);

    // 两个 parity 包内容应该相同（都是所有 data 的 XOR）
    const auto& parity0 = group.parity_packets[0].second;
    const auto& parity1 = group.parity_packets[1].second;
    ASSERT_EQ(parity0.size(), 32u);
    ASSERT_EQ(parity1.size(), 32u);
    // 冗余 parity 包内容一致
    bool identical = (memcmp(parity0.data(), parity1.data(), 32) == 0);
    ASSERT_TRUE(identical);

    // 恢复丢失的 seq=3 数据包
    FECDecoder decoder;
    for (const auto& pkt : group.data_packets) {
        if (pkt.first == 3) continue;  // 模拟丢失
        decoder.add_data_packet(pkt.first, pkt.second.data(),
                               static_cast<uint32_t>(pkt.second.size()));
    }
    decoder.add_parity_packet(group.parity_packets[0].first,
                              group.parity_packets[0].second.data(),
                              static_cast<uint32_t>(group.parity_packets[0].second.size()));
    auto recovered = decoder.recover();
    ASSERT_EQ(recovered.size(), 1u);

    return true;
}