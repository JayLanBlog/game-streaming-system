/**
 * @file udp_transport.h
 * @brief UDP 传输层 - 标准 UDP 数据报传输实现
 *
 * 基于 Winsock2 的 UDP 传输层，支持非阻塞收发、
 * DSCP QoS 标记、发送缓冲区调整等功能。
 * 提供 send_tile / send_config 等便捷方法用于合并头部与数据单次发送。
 */

#ifndef GAMESTREAM_UDP_TRANSPORT_H
#define GAMESTREAM_UDP_TRANSPORT_H

#include "../stream_core/istream_transport.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstdint>

namespace gamestream {

class UDPTransport : public IStreamTransport {
public:
    UDPTransport();
    ~UDPTransport() override;

    // --- IStreamTransport 接口实现 ---

    /// 初始化 UDP 传输层，创建 socket 并绑定目标地址
    bool init(const char* target_ip, uint16_t port) override;

    /// 销毁传输层，关闭 socket 并清理 Winsock 资源
    void destroy() override;

    /// 发送原始数据到目标地址
    bool send(const void* data, uint32_t size) override;

    /// 接收数据，支持超时控制
    /// @return 实际接收字节数，超时返回 0，错误返回 -1
    int recv(void* buf, uint32_t size, int timeout_ms) override;

    /// 获取累计发送数据包数
    uint64_t get_total_sent() const override;

    /// 获取累计发送字节数
    uint64_t get_total_bytes() const override;

    /// 检查传输层是否已初始化
    bool is_initialized() const override;

    /// 获取传输层名称
    const char* name() const override { return "UDP"; }

    /// 设置 DSCP QoS 标记值
    bool set_qos_dscp(int dscp) override;

    /// 设置发送缓冲区大小（字节）
    bool set_send_buffer_size(int size) override;

    // --- 扩展方法 ---

    /// 合并 TilePacketHeader 和数据，单次 sendto 发送
    bool send_tile(const TilePacketHeader& header, const uint8_t* data, uint32_t size);

    /// 发送配置数据
    bool send_config(const uint8_t* data, uint32_t size);

private:
    SOCKET      sock_ = INVALID_SOCKET;  ///< UDP 套接字
    sockaddr_in phone_addr_{};           ///< 目标（手机端）地址
    uint64_t    total_sent_  = 0;        ///< 累计发送数据包数
    uint64_t    total_bytes_ = 0;        ///< 累计发送字节数
    bool        initialized_ = false;    ///< 是否已初始化
    bool        wsa_initialized_ = false; ///< Winsock 是否已启动
};

} // namespace gamestream

#endif // GAMESTREAM_UDP_TRANSPORT_H
