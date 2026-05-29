/**
 * @file test_selective_retransmit.cpp
 * @brief 选择性重传控制器测试
 *
 * 测试 SelectiveRetransmit 的缓存记录、NACK 处理、
 * 缓存窗口清理、统计信息等功能。
 */

#include "../stream_network/selective_retransmit.h"
#include "test_framework.h"
#include <cstring>

using namespace gamestream;

// 辅助函数：生成指定长度的测试数据
static std::vector<uint8_t> make_tile_data(uint32_t frame_id, uint16_t tile_index, uint32_t size) {
    std::vector<uint8_t> data(size);
    for (uint32_t i = 0; i < size; i++) {
        data[i] = static_cast<uint8_t>((frame_id * 31 + tile_index * 17 + i) & 0xFF);
    }
    return data;
}

// 测试：基本重传流程 - record_sent + process_nack
TEST_CASE(retransmit_basic) {
    SelectiveRetransmit retransmit;

    // 发送帧 1 的瓦片 0
    auto data = make_tile_data(1, 0, 128);
    retransmit.record_sent(1, 0, data.data(), static_cast<uint32_t>(data.size()));

    // 构造 NACK 请求：帧 1，瓦片 (0,0)，整个瓦片重传 (start_seq=0, end_seq=0)
    NackPacket nack{};
    nack.frame_index = 1;
    nack.tile_col = 0;
    nack.tile_row = 0;
    nack.start_seq = 0;
    nack.end_seq = 0;

    // 处理 NACK，应返回重传数据
    auto result = retransmit.process_nack(nack);
    ASSERT_EQ(result.size(), 1u);

    // 验证重传数据与原始数据一致
    ASSERT_EQ(result[0].second.size(), data.size());
    ASSERT_TRUE(memcmp(result[0].second.data(), data.data(), data.size()) == 0);

    return true;
}

// 测试：缓存命中 - 发送后 NACK 请求，验证缓存命中
TEST_CASE(retransmit_cache_hit) {
    SelectiveRetransmit retransmit;

    // 发送帧 5 的瓦片 3
    auto data = make_tile_data(5, 3, 256);
    retransmit.record_sent(5, 3, data.data(), static_cast<uint32_t>(data.size()));

    // NACK 请求帧 5 的瓦片 (0,3)
    NackPacket nack{};
    nack.frame_index = 5;
    nack.tile_col = 0;
    nack.tile_row = 3;
    nack.start_seq = 0;
    nack.end_seq = 0;

    auto result = retransmit.process_nack(nack);
    ASSERT_EQ(result.size(), 1u);

    // 验证统计信息中有一次缓存命中
    auto stats = retransmit.get_stats();
    ASSERT_EQ(stats.cache_hits, 1u);
    ASSERT_EQ(stats.cache_misses, 0u);

    return true;
}

// 测试：缓存未命中 - NACK 请求不存在的包
TEST_CASE(retransmit_cache_miss) {
    SelectiveRetransmit retransmit;

    // 只发送帧 1 的瓦片 0
    auto data = make_tile_data(1, 0, 64);
    retransmit.record_sent(1, 0, data.data(), static_cast<uint32_t>(data.size()));

    // NACK 请求帧 2 的瓦片 0（从未发送过）
    NackPacket nack{};
    nack.frame_index = 2;
    nack.tile_col = 0;
    nack.tile_row = 0;
    nack.start_seq = 0;
    nack.end_seq = 0;

    auto result = retransmit.process_nack(nack);
    ASSERT_EQ(result.size(), 0u);  // 无重传数据

    // 验证统计信息中有一次缓存未命中
    auto stats = retransmit.get_stats();
    ASSERT_EQ(stats.cache_misses, 1u);
    ASSERT_EQ(stats.cache_hits, 0u);

    return true;
}

// 测试：缓存窗口 - 设置 cache_window=5，发送 10 帧后验证旧帧被清理
TEST_CASE(retransmit_cache_window) {
    SelectiveRetransmit retransmit;
    retransmit.set_cache_window(5);

    // 发送 10 帧，每帧 1 个瓦片
    for (uint32_t f = 0; f < 10; f++) {
        auto data = make_tile_data(f, 0, 64);
        retransmit.record_sent(f, 0, data.data(), static_cast<uint32_t>(data.size()));
    }

    // 窗口大小为 5，当前 max_frame_id=9，min_frame = 9 - 5 = 4
    // 帧 0~3 应被清理，帧 4~9 应保留
    auto stats = retransmit.get_stats();
    ASSERT_EQ(stats.cache_size, 6u);  // 帧 4,5,6,7,8,9

    // 验证帧 0 已被清理（NACK 请求应缓存未命中）
    NackPacket nack{};
    nack.frame_index = 0;
    nack.tile_col = 0;
    nack.tile_row = 0;
    nack.start_seq = 0;
    nack.end_seq = 0;
    auto result = retransmit.process_nack(nack);
    ASSERT_EQ(result.size(), 0u);

    // 验证帧 9 仍在缓存中（NACK 请求应缓存命中）
    nack.frame_index = 9;
    result = retransmit.process_nack(nack);
    ASSERT_EQ(result.size(), 1u);

    return true;
}

// 测试：清空缓存 - clear_cache 后验证 cache_size == 0
TEST_CASE(retransmit_clear_cache) {
    SelectiveRetransmit retransmit;

    // 发送若干帧
    for (uint32_t f = 0; f < 5; f++) {
        auto data = make_tile_data(f, 0, 64);
        retransmit.record_sent(f, 0, data.data(), static_cast<uint32_t>(data.size()));
    }

    // 验证缓存不为空
    auto stats = retransmit.get_stats();
    ASSERT_GT(stats.cache_size, 0u);

    // 清空缓存
    retransmit.clear_cache();

    // 验证缓存已清空
    stats = retransmit.get_stats();
    ASSERT_EQ(stats.cache_size, 0u);

    // NACK 请求应全部缓存未命中
    NackPacket nack{};
    nack.frame_index = 3;
    nack.tile_col = 0;
    nack.tile_row = 0;
    nack.start_seq = 0;
    nack.end_seq = 0;
    auto result = retransmit.process_nack(nack);
    ASSERT_EQ(result.size(), 0u);

    return true;
}

// 测试：统计信息 - 验证 get_stats() 返回正确的 retransmits_sent/cache_hits/cache_misses
TEST_CASE(retransmit_stats) {
    SelectiveRetransmit retransmit;

    // 发送帧 1 的瓦片 0 和瓦片 1
    auto data0 = make_tile_data(1, 0, 64);
    auto data1 = make_tile_data(1, 1, 64);
    retransmit.record_sent(1, 0, data0.data(), static_cast<uint32_t>(data0.size()));
    retransmit.record_sent(1, 1, data1.data(), static_cast<uint32_t>(data1.size()));

    // NACK 请求帧 1 瓦片 0（命中）
    NackPacket nack_hit{};
    nack_hit.frame_index = 1;
    nack_hit.tile_col = 0;
    nack_hit.tile_row = 0;
    nack_hit.start_seq = 0;
    nack_hit.end_seq = 0;
    retransmit.process_nack(nack_hit);

    // NACK 请求帧 2 瓦片 0（未命中，从未发送）
    NackPacket nack_miss{};
    nack_miss.frame_index = 2;
    nack_miss.tile_col = 0;
    nack_miss.tile_row = 0;
    nack_miss.start_seq = 0;
    nack_miss.end_seq = 0;
    retransmit.process_nack(nack_miss);

    // 验证统计信息
    auto stats = retransmit.get_stats();
    ASSERT_EQ(stats.retransmits_sent, 1u);  // 只有 1 次命中产生了重传
    ASSERT_EQ(stats.cache_hits, 1u);
    ASSERT_EQ(stats.cache_misses, 1u);
    ASSERT_EQ(stats.cache_size, 2u);  // 帧 1 的 2 个瓦片

    return true;
}

// 测试：同一帧多个瓦片的 NACK
TEST_CASE(retransmit_multiple_tiles) {
    SelectiveRetransmit retransmit;

    // 发送帧 10 的 4 个瓦片
    for (uint16_t t = 0; t < 4; t++) {
        auto data = make_tile_data(10, t, 128);
        retransmit.record_sent(10, t, data.data(), static_cast<uint32_t>(data.size()));
    }

    // NACK 请求帧 10 的瓦片 1 和瓦片 3
    // 瓦片 1: tile_col=0, tile_row=1 -> tile_index = (0 << 8) | 1 = 1
    NackPacket nack1{};
    nack1.frame_index = 10;
    nack1.tile_col = 0;
    nack1.tile_row = 1;
    nack1.start_seq = 0;
    nack1.end_seq = 0;
    auto result1 = retransmit.process_nack(nack1);
    ASSERT_EQ(result1.size(), 1u);

    // 瓦片 3: tile_col=0, tile_row=3 -> tile_index = (0 << 8) | 3 = 3
    NackPacket nack3{};
    nack3.frame_index = 10;
    nack3.tile_col = 0;
    nack3.tile_row = 3;
    nack3.start_seq = 0;
    nack3.end_seq = 0;
    auto result3 = retransmit.process_nack(nack3);
    ASSERT_EQ(result3.size(), 1u);

    // 验证重传数据正确
    auto expected1 = make_tile_data(10, 1, 128);
    ASSERT_TRUE(memcmp(result1[0].second.data(), expected1.data(), expected1.size()) == 0);

    auto expected3 = make_tile_data(10, 3, 128);
    ASSERT_TRUE(memcmp(result3[0].second.data(), expected3.data(), expected3.size()) == 0);

    // 验证统计信息
    auto stats = retransmit.get_stats();
    ASSERT_EQ(stats.cache_hits, 2u);
    ASSERT_EQ(stats.retransmits_sent, 2u);
    ASSERT_EQ(stats.cache_misses, 0u);

    return true;
}