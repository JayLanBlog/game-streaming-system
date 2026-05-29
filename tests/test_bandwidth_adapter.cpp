/**
 * @file test_bandwidth_adapter.cpp
 * @brief PID 带宽自适应控制器测试
 *
 * 测试 BandwidthAdapter 在不同网络条件下的 QP 和帧率调整行为。
 */

#include "../stream_network/bandwidth_adapter.h"
#include "test_framework.h"

using namespace gamestream;

// 辅助函数：构造 NetworkStats
static NetworkStats make_stats(float bandwidth_kbps, float loss, float rtt_ms) {
    NetworkStats stats;
    stats.bandwidth_kbps = bandwidth_kbps;
    stats.packet_loss = loss;
    stats.rtt_ms = rtt_ms;
    return stats;
}

// 测试：稳定网络 - 模拟稳定 50Mbps，验证 QP 收敛到低值
TEST_CASE(pid_stable_network) {
    BandwidthAdapter adapter;
    adapter.set_target_bandwidth(50'000'000);  // 50 Mbps 目标

    // 模拟 50 次稳定 50Mbps 的网络更新
    for (int i = 0; i < 50; i++) {
        auto stats = make_stats(50000.0f, 0.0f, 5.0f);
        adapter.update(stats);
    }

    // 稳定网络下 QP 应收敛到较低值
    int qp = adapter.get_qp();
    ASSERT_LT(qp, 25);  // 应低于初始值 28

    // 帧率应保持 60fps
    ASSERT_EQ(adapter.get_target_fps(), 60u);

    return true;
}

// 测试：网络劣化 - 模拟带宽从 50Mbps 降到 10Mbps，验证 QP 上升
TEST_CASE(pid_degrading_network) {
    BandwidthAdapter adapter;
    adapter.set_target_bandwidth(50'000'000);  // 50 Mbps 目标

    // 先稳定在 50Mbps
    for (int i = 0; i < 20; i++) {
        adapter.update(make_stats(50000.0f, 0.0f, 5.0f));
    }
    int qp_before = adapter.get_qp();

    // 模拟带宽下降到 10Mbps
    for (int i = 0; i < 30; i++) {
        adapter.update(make_stats(10000.0f, 0.01f, 20.0f));
    }
    int qp_after = adapter.get_qp();

    // QP 应上升（画质下降以适应低带宽）
    ASSERT_GT(qp_after, qp_before);

    return true;
}

// 测试：网络恢复 - 模拟带宽恢复，验证 QP 下降
TEST_CASE(pid_recovering_network) {
    BandwidthAdapter adapter;
    adapter.set_target_bandwidth(50'000'000);

    // 先劣化到 10Mbps
    for (int i = 0; i < 30; i++) {
        adapter.update(make_stats(10000.0f, 0.01f, 20.0f));
    }
    int qp_degraded = adapter.get_qp();

    // 模拟带宽恢复到 50Mbps
    for (int i = 0; i < 30; i++) {
        adapter.update(make_stats(50000.0f, 0.0f, 5.0f));
    }
    int qp_recovered = adapter.get_qp();

    // QP 应下降（画质恢复）
    ASSERT_LT(qp_recovered, qp_degraded);

    return true;
}

// 测试：高丢包率 - 模拟 15% 丢包，验证降帧到 30fps
TEST_CASE(pid_high_loss) {
    BandwidthAdapter adapter;
    adapter.set_target_bandwidth(50'000'000);

    // 模拟高丢包 + 低带宽
    for (int i = 0; i < 30; i++) {
        adapter.update(make_stats(10000.0f, 0.15f, 50.0f));
    }

    // 丢包率 15% > 10% 且带宽 < 目标 50%，应降帧到 30fps
    ASSERT_EQ(adapter.get_target_fps(), 30u);

    return true;
}

// 测试：PID 参数设置 - 验证 set_pid_params 生效
TEST_CASE(pid_params) {
    BandwidthAdapter adapter;

    // 设置自定义 PID 参数
    adapter.set_pid_params(1.5f, 0.2f, 0.1f);

    // 目标50Mbps,实际30Mbps: 30 < 50*0.85=42.5 → 带宽不足 → QP应上升
    adapter.update(make_stats(30000.0f, 0.0f, 10.0f));

    // 获取统计信息验证参数已生效
    BandwidthStats stats = adapter.get_stats();

    // 带宽不足(30<50*0.85)，QP应从28向上调整
    ASSERT_GT(stats.current_qp, 28);

    return true;
}