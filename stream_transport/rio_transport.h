/**
 * @file rio_transport.h
 * @brief RIO 传输层 - Windows Registered I/O 内核旁路传输实现
 *
 * 利用 Windows 8+ 提供的 Registered I/O (RIO) 扩展，
 * 实现内核旁路的高性能 UDP 传输。
 * RIO 通过预注册缓冲区和完成队列，减少系统调用和内存拷贝开销。
 *
 * 注意：RIO 仅在 Windows 8 及以上版本可用。
 *       使用前请调用 is_rio_supported() 检测可用性。
 */

#ifndef GAMESTREAM_RIO_TRANSPORT_H
#define GAMESTREAM_RIO_TRANSPORT_H

#include "../stream_core/istream_transport.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <mswsock.h>
#include <cstdint>

// RIO 相关类型前向声明（避免头文件依赖）
// 实际类型定义在 <mswsock.h> 中，但需要通过动态加载获取

// RIO 缓冲区 ID
typedef struct RIO_BUFFERID_t* RIO_BUFFERID;

// RIO 完成队列
typedef struct RIO_CQ_t* RIO_CQ;

// RIO 请求队列
typedef struct RIO_RQ_t* RIO_RQ;

// RIO 结果条目
typedef struct _RIORESULT {
    ULONG BytesTransferred;    ///< 传输的字节数
    ULONG SocketContext;       ///< Socket 上下文
    ULONGLONG RequestContext;  ///< 请求上下文
    DWORD ErrorCode;           ///< 错误码
} RIORESULT, *PRIORESULT;

// RIO 发送扩展结构
typedef struct _RIO_SEND_EX {
    LPOVERLAPPED           Overlapped;          ///< 重叠结构
    ULONG                  RequestContext;       ///< 请求上下文
    ULONGLONG              SocketContext;        ///< Socket 上下文
    DWORD                  Flags;                ///< 标志位
    LPWSABUF               DataBuffer;           ///< 数据缓冲区
    ULONG                  DataBufferCount;      ///< 数据缓冲区数量
    LPWSAMSG               RemoteAddress;        ///< 远端地址（可选）
    LPQOS                  Qos;                  ///< QoS（可选）
    ULONG                  ControlBufferLength;  ///< 控制缓冲区长度
    PVOID                  ControlBuffer;        ///< 控制缓冲区
} RIO_SEND_EX, *PRIO_SEND_EX;

namespace gamestream {

class RIOTransport : public IStreamTransport {
public:
    RIOTransport();
    ~RIOTransport() override;

    // --- IStreamTransport 接口实现 ---

    /// 初始化 RIO 传输层
    bool init(const char* target_ip, uint16_t port) override;

    /// 销毁传输层，释放所有 RIO 资源
    void destroy() override;

    /// 使用 RIOSendEx 发送数据
    bool send(const void* data, uint32_t size) override;

    /// 使用 RIOReceive 接收数据，通过 RIODequeueCompletion 检查完成状态
    int recv(void* buf, uint32_t size, int timeout_ms) override;

    /// 获取累计发送数据包数
    uint64_t get_total_sent() const override;

    /// 获取累计发送字节数
    uint64_t get_total_bytes() const override;

    /// 检查传输层是否已初始化
    bool is_initialized() const override;

    /// 获取传输层名称
    const char* name() const override { return "RIO"; }

    /// 设置 DSCP QoS 标记值
    bool set_qos_dscp(int dscp) override;

    /// 设置发送缓冲区大小
    bool set_send_buffer_size(int size) override;

    // --- 静态方法 ---

    /// 检测当前系统是否支持 Windows RIO 扩展
    /// @return true 表示 RIO 可用
    static bool is_rio_supported();

private:
    /// 加载 RIO 扩展函数表
    bool load_rio_functions();

    /// 释放 RIO 扩展函数表
    void unload_rio_functions();

    // --- RIO 完成队列 ---
    RIO_CQ    rio_cq_ = nullptr;    ///< RIO 完成队列（发送和接收共用）

    // --- RIO 请求队列 ---
    RIO_RQ    rio_rq_ = nullptr;    ///< RIO 请求队列

    // --- RIO 注册缓冲区 ---
    void*         rio_buffer_    = nullptr;  ///< RIO 注册的内存缓冲区
    RIO_BUFFERID  rio_buffer_id_ = nullptr;  ///< RIO 缓冲区 ID

    // --- 基础 socket ---
    SOCKET      sock_ = INVALID_SOCKET;  ///< UDP 套接字
    sockaddr_in phone_addr_{};           ///< 目标（手机端）地址

    // --- 发送请求缓冲区 ---
    RIO_SEND_EX* send_request_buffer_ = nullptr;  ///< RIO 发送扩展请求缓冲区

    // --- 统计 ---
    uint64_t    total_sent_  = 0;  ///< 累计发送数据包数
    uint64_t    total_bytes_ = 0;  ///< 累计发送字节数
    bool        initialized_ = false;  ///< 是否已初始化

    // --- RIO 函数指针（通过 WSAIoctl 动态加载） ---
    // 使用 void* 存储函数指针，避免头文件兼容性问题
    // 实际类型在 .cpp 中通过函数指针类型转换使用
    void* rio_fn_RIOReceive                  = nullptr;  ///< RIOReceive 函数指针
    void* rio_fn_RIOSend                     = nullptr;  ///< RIOSend 函数指针
    void* rio_fn_RIOCloseCompletionQueue     = nullptr;  ///< RIOCloseCompletionQueue 函数指针
    void* rio_fn_RIOCreateCompletionQueue    = nullptr;  ///< RIOCreateCompletionQueue 函数指针
    void* rio_fn_RIOCreateRequestQueue       = nullptr;  ///< RIOCreateRequestQueue 函数指针
    void* rio_fn_RIODequeueCompletion        = nullptr;  ///< RIODequeueCompletion 函数指针
    void* rio_fn_RIODeregisterBuffer         = nullptr;  ///< RIODeregisterBuffer 函数指针
    void* rio_fn_RIORegisterBuffer           = nullptr;  ///< RIORegisterBuffer 函数指针
    void* rio_fn_RIOResizeCompletionQueue    = nullptr;  ///< RIOResizeCompletionQueue 函数指针
    void* rio_fn_RIOResizeRequestQueue       = nullptr;  ///< RIOResizeRequestQueue 函数指针
    void* rio_fn_RIOSendEx                   = nullptr;  ///< RIOSendEx 函数指针

    // --- 缓冲区大小常量 ---
    static const uint32_t kRIOBufferSize = 4 * 1024 * 1024;  ///< RIO 缓冲区大小 4MB
};

} // namespace gamestream

#endif // GAMESTREAM_RIO_TRANSPORT_H
