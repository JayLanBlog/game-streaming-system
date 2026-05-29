/**
 * @file test_udp_transport.cpp
 * @brief UDP 传输层测试
 *
 * 测试 UDPTransport 的初始化、本地回环收发、瓦片包发送和统计功能。
 * 需要 Winsock 环境。
 */

#include "../stream_transport/udp_transport.h"
#include "../stream_core/stream_types.h"
#include "test_framework.h"
#include <cstring>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

using namespace gamestream;

// 测试：初始化 UDP 传输到 127.0.0.1
TEST_CASE(udp_init) {
    // 初始化 Winsock
    WSADATA wsa_data;
    int rc = WSAStartup(MAKEWORD(2, 2), &wsa_data);
    if (rc != 0) {
        printf("    [SKIP] WSAStartup failed\n");
        return true;
    }

    UDPTransport transport;
    bool ok = transport.init("127.0.0.1", 19999);
    ASSERT_TRUE(ok);
    ASSERT_TRUE(transport.is_initialized());
    ASSERT_TRUE(strcmp(transport.name(), "UDP") == 0);

    // 验证初始统计为零
    ASSERT_EQ(transport.get_total_sent(), 0u);
    ASSERT_EQ(transport.get_total_bytes(), 0u);

    transport.destroy();
    ASSERT_FALSE(transport.is_initialized());

    WSACleanup();
    return true;
}

// 测试：本地回环发送接收
TEST_CASE(udp_send_recv_loopback) {
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        printf("    [SKIP] WSAStartup failed\n");
        return true;
    }

    // 创建发送端
    UDPTransport sender;
    bool ok = sender.init("127.0.0.1", 19998);
    ASSERT_TRUE(ok);

    // 创建接收端 socket
    SOCKET recv_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ASSERT_TRUE(recv_sock != INVALID_SOCKET);

    // 绑定接收端口
    sockaddr_in recv_addr{};
    recv_addr.sin_family = AF_INET;
    recv_addr.sin_port = htons(19998);
    recv_addr.sin_addr.s_addr = INADDR_ANY;
    int bind_rc = bind(recv_sock, reinterpret_cast<sockaddr*>(&recv_addr), sizeof(recv_addr));
    ASSERT_TRUE(bind_rc == 0);

    // 设置接收超时
    DWORD timeout = 2000;  // 2 秒
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    // 发送测试数据
    const char* test_msg = "Hello GameStream!";
    ok = sender.send(test_msg, static_cast<uint32_t>(strlen(test_msg)));
    ASSERT_TRUE(ok);

    // 接收数据
    char buf[256] = {};
    sockaddr_in from_addr{};
    int from_len = sizeof(from_addr);
    int recv_len = recvfrom(recv_sock, buf, sizeof(buf), 0,
                            reinterpret_cast<sockaddr*>(&from_addr), &from_len);
    ASSERT_GT(recv_len, 0);
    ASSERT_TRUE(strcmp(buf, test_msg) == 0);

    // 验证发送统计
    ASSERT_EQ(sender.get_total_sent(), 1u);
    ASSERT_EQ(sender.get_total_bytes(), strlen(test_msg));

    // 清理
    closesocket(recv_sock);
    sender.destroy();
    WSACleanup();
    return true;
}

// 测试：发送 TilePacketHeader + 数据
TEST_CASE(udp_send_tile) {
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        printf("    [SKIP] WSAStartup failed\n");
        return true;
    }

    // 创建发送端
    UDPTransport sender;
    bool ok = sender.init("127.0.0.1", 19997);
    ASSERT_TRUE(ok);

    // 创建接收端
    SOCKET recv_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    ASSERT_TRUE(recv_sock != INVALID_SOCKET);

    sockaddr_in recv_addr{};
    recv_addr.sin_family = AF_INET;
    recv_addr.sin_port = htons(19997);
    recv_addr.sin_addr.s_addr = INADDR_ANY;
    bind(recv_sock, reinterpret_cast<sockaddr*>(&recv_addr), sizeof(recv_addr));

    DWORD timeout = 2000;
    setsockopt(recv_sock, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&timeout), sizeof(timeout));

    // 构造 TilePacketHeader
    TilePacketHeader header;
    header.frame_id = 5;
    header.tile_col = 2;
    header.tile_row = 1;
    header.tile_index = 0;
    header.flags = 0x01;  // 关键帧
    header.data_size = 64;
    header.timestamp_us = 12345678;

    // 构造模拟瓦片数据
    std::vector<uint8_t> tile_data(64, 0xAB);

    // 使用 send_tile 发送
    ok = sender.send_tile(header, tile_data.data(), static_cast<uint32_t>(tile_data.size()));
    ASSERT_TRUE(ok);

    // 接收并验证
    uint8_t recv_buf[256] = {};
    sockaddr_in from_addr{};
    int from_len = sizeof(from_addr);
    int recv_len = recvfrom(recv_sock, reinterpret_cast<char*>(recv_buf), sizeof(recv_buf), 0,
                            reinterpret_cast<sockaddr*>(&from_addr), &from_len);
    ASSERT_GT(recv_len, 0);

    // 验证接收到的数据包含 TilePacketHeader
    ASSERT_GE(recv_len, (int)sizeof(TilePacketHeader));
    TilePacketHeader* recv_header = reinterpret_cast<TilePacketHeader*>(recv_buf);
    ASSERT_EQ(recv_header->frame_id, 5u);
    ASSERT_EQ(recv_header->tile_col, 2);
    ASSERT_EQ(recv_header->tile_row, 1);
    ASSERT_EQ(recv_header->flags, 0x01);
    ASSERT_EQ(recv_header->data_size, 64u);
    ASSERT_EQ(recv_header->timestamp_us, 12345678ull);

    // 验证负载数据
    uint8_t* payload = recv_buf + sizeof(TilePacketHeader);
    bool payload_match = true;
    for (uint32_t i = 0; i < 64; i++) {
        if (payload[i] != 0xAB) { payload_match = false; break; }
    }
    ASSERT_TRUE(payload_match);

    // 清理
    closesocket(recv_sock);
    sender.destroy();
    WSACleanup();
    return true;
}

// 测试：验证发送统计
TEST_CASE(udp_stats) {
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        printf("    [SKIP] WSAStartup failed\n");
        return true;
    }

    UDPTransport transport;
    bool ok = transport.init("127.0.0.1", 19996);
    ASSERT_TRUE(ok);

    // 发送多个数据包
    uint32_t total_bytes = 0;
    for (int i = 0; i < 5; i++) {
        std::vector<uint8_t> data(100 + i * 50, static_cast<uint8_t>(i));
        ok = transport.send(data.data(), static_cast<uint32_t>(data.size()));
        ASSERT_TRUE(ok);
        total_bytes += static_cast<uint32_t>(data.size());
    }

    // 验证统计
    ASSERT_EQ(transport.get_total_sent(), 5u);
    ASSERT_EQ(transport.get_total_bytes(), total_bytes);

    transport.destroy();
    WSACleanup();
    return true;
}