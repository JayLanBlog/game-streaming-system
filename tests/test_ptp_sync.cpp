#include "../stream_network/ptp_sync.h"
#include "test_framework.h"
#include <chrono>
#include <thread>

using namespace gamestream;

static uint64_t now_us() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}

TEST_CASE(ptp_basic_sync) {
    PTPSync ptp;
    ptp.record_sync_send();
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    auto base = now_us();
    // Simulate: phone received 10ms after send, replied 1ms later
    ptp.on_sync_request(base - 4000, base - 3000);
    ASSERT_TRUE(ptp.is_synced());
    SyncResult result = ptp.get_sync_result();
    ASSERT_GT(result.network_delay_us, 0u);
    ASSERT_LT(result.network_delay_us, 100000u);
    return true;
}

TEST_CASE(ptp_zero_delay) {
    PTPSync ptp;
    ptp.record_sync_send();
    auto base = now_us();
    // Zero delay between t2 and t3
    ptp.on_sync_request(base, base);
    SyncResult result = ptp.get_sync_result();
    ASSERT_TRUE(result.synced);
    ASSERT_LT(result.network_delay_us, 10000u);
    return true;
}

TEST_CASE(ptp_to_phone_time) {
    PTPSync ptp;
    ptp.record_sync_send();
    auto base = now_us();
    ptp.on_sync_request(base + 100, base + 100);
    uint64_t phone_time = ptp.to_phone_time(base);
    ASSERT_NE(phone_time, base);
    return true;
}

TEST_CASE(ptp_latency_calc) {
    PTPSync ptp;
    ptp.record_sync_send();
    std::this_thread::sleep_for(std::chrono::milliseconds(3));
    auto base = now_us();
    // Phone received ~3ms after send, replied immediately
    ptp.on_sync_request(base - 1000, base - 500);
    // Simple latency test: recv after send
    uint64_t send_time = base;
    uint64_t recv_time = base + 5000;
    int64_t latency = ptp.calculate_latency(send_time, recv_time);
    ASSERT_GT(latency, 0);
    uint32_t delay = ptp.get_network_delay_us();
    ASSERT_GT(delay, 0u);
    return true;
}
