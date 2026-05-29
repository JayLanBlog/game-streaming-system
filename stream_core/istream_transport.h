/**
 * @file istream_transport.h
 * @brief 抽象传输接口 - 网络传输层统一抽象
 *
 * 本文件定义了 IStreamTransport 纯虚基类，为不同传输后端
 * （UDP、RIO、MLO 等）提供统一的发送/接收接口。
 * 具体传输实现（如 UdpTransport、RioTransport）需继承此接口。
 */

#ifndef GAMESTREAM_ISTREAM_TRANSPORT_H
#define GAMESTREAM_ISTREAM_TRANSPORT_H

#include "stream_types.h"
#include <cstdint>

namespace gamestream {

/**
 * @brief 串流传输抽象接口
 *
 * 定义了网络传输层的标准操作接口，包括初始化、销毁、
 * 数据收发、统计查询和 QoS 配置等功能。
 *
 * 使用示例：
 * @code
 *   IStreamTransport* transport = new UdpTransport();
 *   if (transport->init("192.168.1.100", 9999)) {
 *       transport->send(packet_data, packet_size);
 *   }
 *   transport->destroy();
 *   delete transport;
 * @endcode
 */
class IStreamTransport {
public:
    /**
     * @brief 虚析构函数
     */
    virtual ~IStreamTransport() = default;

    // ========================================================================
    // 生命周期管理
    // ========================================================================

    /**
     * @brief 初始化传输通道
     * @param target_ip 目标设备 IP 地址
     * @param port      目标接收端口号
     * @return true 初始化成功；false 初始化失败
     *
     * 创建套接字、绑定端口并配置目标地址。
     * 调用 send/recv 前必须先成功调用 init()。
     */
    virtual bool init(const char* target_ip, uint16_t port) = 0;

    /**
     * @brief 销毁传输通道，释放所有资源
     *
     * 关闭套接字、释放缓冲区等。销毁后需重新调用 init() 才能使用。
     */
    virtual void destroy() = 0;

    // ========================================================================
    // 数据收发
    // ========================================================================

    /**
     * @brief 发送数据
     * @param data 待发送数据指针
     * @param size 待发送数据大小（字节）
     * @return true 发送成功；false 发送失败
     */
    virtual bool send(const void* data, uint32_t size) = 0;

    /**
     * @brief 接收数据
     * @param buf        接收缓冲区指针
     * @param size       缓冲区最大容量（字节）
     * @param timeout_ms 超时时间（毫秒），-1 表示无限等待
     * @return 实际接收的字节数；<= 0 表示失败或超时
     */
    virtual int recv(void* buf, uint32_t size, int timeout_ms) = 0;

    // ========================================================================
    // 状态查询
    // ========================================================================

    /**
     * @brief 获取累计发送数据包总数
     * @return 已发送的数据包数量
     */
    virtual uint64_t get_total_sent() const = 0;

    /**
     * @brief 获取累计发送/接收总字节数
     * @return 已处理的字节总数
     */
    virtual uint64_t get_total_bytes() const = 0;

    /**
     * @brief 查询传输通道是否已初始化
     * @return true 已初始化且可用；false 未初始化或已销毁
     */
    virtual bool is_initialized() const = 0;

    /**
     * @brief 获取传输实现名称
     * @return 传输后端名称字符串（如 "UDP"、"RIO"、"MLO"）
     */
    virtual const char* name() const = 0;

    // ========================================================================
    // QoS 与缓冲区配置
    // ========================================================================

    /**
     * @brief 设置 QoS DSCP（差分服务代码点）标记
     * @param dscp DSCP 值（0-63），用于 IP 包头 TOS 字段
     * @return true 设置成功；false 设置失败
     *
     * 通过设置 DSCP 值，可让网络交换机/路由器对串流数据包
     * 进行优先级排队，降低传输延迟。
     */
    virtual bool set_qos_dscp(int dscp) = 0;

    /**
     * @brief 设置发送缓冲区大小
     * @param size 缓冲区大小（字节）
     * @return true 设置成功；false 设置失败
     *
     * 增大发送缓冲区可减少因缓冲区满导致的丢包，
     * 适用于高码率或突发流量场景。
     */
    virtual bool set_send_buffer_size(int size) = 0;
};

} // namespace gamestream

#endif // GAMESTREAM_ISTREAM_TRANSPORT_H