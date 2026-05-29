/**
 * @file udp_transport.cpp
 * @brief UDP 传输层实现
 *
 * 基于 Winsock2 的标准 UDP 传输实现。
 * 初始化时创建非阻塞 UDP socket，设置 DSCP QoS (EF=0x88)，
 * 发送缓冲区默认 2MB。
 * 收发通过 sendto / recvfrom 实现，接收支持 select 超时。
 */

#include "udp_transport.h"
#include "../stream_core/istream_transport.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstring>

#pragma comment(lib, "ws2_32.lib")

namespace gamestream {

// ============================================================================
// 构造 / 析构
// ============================================================================

UDPTransport::UDPTransport()
    : sock_(INVALID_SOCKET)
    , total_sent_(0)
    , total_bytes_(0)
    , initialized_(false)
    , wsa_initialized_(false)
{
    memset(&phone_addr_, 0, sizeof(phone_addr_));
}

UDPTransport::~UDPTransport()
{
    destroy();
}

// ============================================================================
// 初始化
// ============================================================================

bool UDPTransport::init(const char* target_ip, uint16_t port)
{
    if (initialized_) {
        return true;
    }

    // --- 启动 Winsock ---
    WSADATA wsa_data;
    int rc = WSAStartup(MAKEWORD(2, 2), &wsa_data);
    if (rc != 0) {
        return false;
    }
    wsa_initialized_ = true;

    // --- 创建 UDP socket ---
    sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_ == INVALID_SOCKET) {
        WSACleanup();
        wsa_initialized_ = false;
        return false;
    }

    // --- 设置非阻塞模式 ---
    u_long mode = 1;
    if (ioctlsocket(sock_, FIONBIO, &mode) == SOCKET_ERROR) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        WSACleanup();
        wsa_initialized_ = false;
        return false;
    }

    // --- 设置目标地址 ---
    memset(&phone_addr_, 0, sizeof(phone_addr_));
    phone_addr_.sin_family = AF_INET;
    phone_addr_.sin_port = htons(port);
    if (inet_pton(AF_INET, target_ip, &phone_addr_.sin_addr) != 1) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        WSACleanup();
        wsa_initialized_ = false;
        return false;
    }

    // --- 设置 DSCP QoS: EF (Expedited Forwarding) = 0x88 ---
    set_qos_dscp(0x88);

    // --- 设置发送缓冲区为 2MB ---
    set_send_buffer_size(2 * 1024 * 1024);

    initialized_ = true;
    return true;
}

// ============================================================================
// 销毁
// ============================================================================

void UDPTransport::destroy()
{
    if (sock_ != INVALID_SOCKET) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }

    if (wsa_initialized_) {
        WSACleanup();
        wsa_initialized_ = false;
    }

    initialized_ = false;
    total_sent_ = 0;
    total_bytes_ = 0;
    memset(&phone_addr_, 0, sizeof(phone_addr_));
}

// ============================================================================
// 发送
// ============================================================================

bool UDPTransport::send(const void* data, uint32_t size)
{
    if (!initialized_ || sock_ == INVALID_SOCKET) {
        return false;
    }

    int sent = sendto(sock_,
                      static_cast<const char*>(data),
                      static_cast<int>(size),
                      0,
                      reinterpret_cast<const sockaddr*>(&phone_addr_),
                      sizeof(phone_addr_));

    if (sent == SOCKET_ERROR) {
        int err = WSAGetLastError();
        // WSAEWOULDBLOCK 表示非阻塞模式下发送缓冲区满，不算致命错误
        if (err != WSAEWOULDBLOCK) {
            return false;
        }
        return false;
    }

    total_sent_++;
    total_bytes_ += sent;
    return true;
}

// ============================================================================
// 接收
// ============================================================================

int UDPTransport::recv(void* buf, uint32_t size, int timeout_ms)
{
    if (!initialized_ || sock_ == INVALID_SOCKET) {
        return -1;
    }

    // 使用 select 实现超时等待
    if (timeout_ms > 0) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(sock_, &read_fds);

        timeval tv;
        tv.tv_sec  = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;

        int sel = select(0, &read_fds, nullptr, nullptr, &tv);
        if (sel == SOCKET_ERROR) {
            return -1;
        }
        if (sel == 0) {
            // 超时，无数据可读
            return 0;
        }
    }

    // 接收数据
    sockaddr_in from_addr{};
    int from_len = sizeof(from_addr);
    int received = recvfrom(sock_,
                            static_cast<char*>(buf),
                            static_cast<int>(size),
                            0,
                            reinterpret_cast<sockaddr*>(&from_addr),
                            &from_len);

    if (received == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK) {
            return 0;  // 非阻塞模式，暂无数据
        }
        return -1;
    }

    return received;
}

// ============================================================================
// 统计
// ============================================================================

uint64_t UDPTransport::get_total_sent() const
{
    return total_sent_;
}

uint64_t UDPTransport::get_total_bytes() const
{
    return total_bytes_;
}

bool UDPTransport::is_initialized() const
{
    return initialized_;
}

// ============================================================================
// QoS / 缓冲区设置
// ============================================================================

bool UDPTransport::set_qos_dscp(int dscp)
{
    if (sock_ == INVALID_SOCKET) {
        return false;
    }

    // Windows 上通过 IP_TOS 设置 DSCP 值
    // DSCP 值在 IP TOS 字节的高 6 位，需要左移 2 位
    int tos = (dscp & 0xFC);  // 取高 6 位
    if (setsockopt(sock_, IPPROTO_IP, IP_TOS,
                   reinterpret_cast<const char*>(&tos), sizeof(tos)) == SOCKET_ERROR) {
        return false;
    }
    return true;
}

bool UDPTransport::set_send_buffer_size(int size)
{
    if (sock_ == INVALID_SOCKET) {
        return false;
    }

    if (setsockopt(sock_, SOL_SOCKET, SO_SNDBUF,
                   reinterpret_cast<const char*>(&size), sizeof(size)) == SOCKET_ERROR) {
        return false;
    }
    return true;
}

// ============================================================================
// 扩展方法
// ============================================================================

bool UDPTransport::send_tile(const TilePacketHeader& header, const uint8_t* data, uint32_t size)
{
    if (!initialized_ || sock_ == INVALID_SOCKET) {
        return false;
    }

    // 合并 header 和 data 到单次发送缓冲区
    uint32_t total_size = sizeof(TilePacketHeader) + size;
    // 使用栈上缓冲区，避免频繁堆分配（假设 tile 数据不会太大）
    // 如果数据过大则使用动态分配
    const uint32_t kStackThreshold = 64 * 1024;  // 64KB 栈阈值
    uint8_t stack_buf[kStackThreshold];
    uint8_t* send_buf = stack_buf;

    if (total_size > kStackThreshold) {
        send_buf = new (std::nothrow) uint8_t[total_size];
        if (!send_buf) {
            return false;
        }
    }

    // 拷贝 header
    // 安全检查：确保发送缓冲区足够容纳 header
    uint32_t header_size = sizeof(TilePacketHeader);
    uint32_t safe_header_copy = (header_size <= total_size) ? header_size : total_size;
    memcpy(send_buf, &header, safe_header_copy);
    // 拷贝 payload 数据
    if (size > 0 && data != nullptr) {
        // 安全检查：确保发送缓冲区剩余空间足够容纳 payload
        uint32_t payload_space = (total_size > header_size) ? (total_size - header_size) : 0;
        uint32_t safe_payload_copy = (size <= payload_space) ? size : payload_space;
        memcpy(send_buf + header_size, data, safe_payload_copy);
    }

    // 单次 sendto 发送
    bool result = send(send_buf, total_size);

    // 释放动态分配的缓冲区
    if (total_size > kStackThreshold) {
        delete[] send_buf;
    }

    return result;
}

bool UDPTransport::send_config(const uint8_t* data, uint32_t size)
{
    if (!initialized_ || !data || size == 0) {
        return false;
    }
    return send(data, size);
}

} // namespace gamestream
