/**
 * @file rio_transport.cpp
 * @brief RIO 传输层实现 - Windows Registered I/O 内核旁路
 *
 * 利用 Windows 8+ 的 Registered I/O (RIO) 扩展实现高性能 UDP 传输。
 * RIO 通过以下机制减少内核开销：
 *   1. 预注册内存缓冲区，避免每次 I/O 的地址转换
 *   2. 完成队列（CQ）和请求队列（RQ）实现批量提交/完成
 *   3. 绕过传统 Winsock 的锁和上下文切换
 *
 * RIO 函数通过 WSAIoctl(SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER) 动态加载，
 * 如果系统不支持 RIO，所有方法返回 false，is_rio_supported() 返回 false。
 */

#include "rio_transport.h"
#include "../stream_core/istream_transport.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#include <winsock2.h>
#include <mswsock.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <cstring>

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "mswsock.lib")

namespace gamestream {

// ============================================================================
// RIO 函数指针类型定义
// ============================================================================

/// RIOReceive 函数签名
typedef INT(WINAPI* PFN_RIORECEIVE)(
    RIO_RQ SocketQueue,
    PRIO_BUF pDataBuf,
    ULONG BufferCount,
    DWORD Flags,
    ULONG64 RequestContext
);

/// RIOSend 函数签名
typedef INT(WINAPI* PFN_RIOSEND)(
    RIO_RQ SocketQueue,
    PRIO_BUF pDataBuf,
    ULONG BufferCount,
    DWORD Flags,
    ULONG64 RequestContext
);

/// RIOCloseCompletionQueue 函数签名
typedef VOID(WINAPI* PFN_RIOCLOSECQ)(RIO_CQ CQ);

/// RIOCreateCompletionQueue 函数签名
typedef RIO_CQ(WINAPI* PFN_RIOCREATECQ)(
    SOCKET Socket,
    ULONG QueueSize,
    PVOID NotifyContext,
    PVOID NotificationCompletionRoutine,
    BOOL CreateFlags
);

/// RIOCreateRequestQueue 函数签名
typedef RIO_RQ(WINAPI* PFN_RIOCREATERQ)(
    SOCKET Socket,
    ULONG OutstandingReceive,
    ULONG MaxReceiveBufferCount,
    ULONG OutstandingSend,
    ULONG MaxSendBufferCount,
    RIO_CQ ReceiveCQ,
    RIO_CQ SendCQ,
    PVOID SocketContext,
    DWORD Flags
);

/// RIODequeueCompletion 函数签名
typedef ULONG(WINAPI* PFN_RIODEQUEUECOMPLETION)(
    RIO_CQ CQ,
    PRIORESULT Array,
    ULONG ArraySize
);

/// RIODeregisterBuffer 函数签名
typedef VOID(WINAPI* PFN_RIODEREGISTERBUFFER)(RIO_BUFFERID BufferId);

/// RIORegisterBuffer 函数签名
typedef RIO_BUFFERID(WINAPI* PFN_RIOREGISTERBUFFER)(
    PVOID DataBuffer,
    ULONG DataLength
);

/// RIOResizeCompletionQueue 函数签名
typedef BOOL(WINAPI* PFN_RIORESIZECQ)(RIO_CQ CQ, ULONG QueueSize);

/// RIOResizeRequestQueue 函数签名
typedef BOOL(WINAPI* PFN_RIORESIZERQ)(
    RIO_RQ RQ,
    ULONG OutstandingReceive,
    ULONG OutstandingSend
);

/// RIOSendEx 函数签名
typedef INT(WINAPI* PFN_RIOSENDEX)(
    RIO_RQ SocketQueue,
    PRIO_BUF pDataBuf,
    ULONG BufferCount,
    PRIO_SEND_EX pSendEx,
    ULONG64 RequestContext
);

// ============================================================================
// RIO GUID - 用于 WSAIoctl 加载 RIO 函数表
// ============================================================================

// {0x850921a2, 0xc4e0, 0x4b0d, {0xa2, 0x5c, 0x5e, 0x04, 0x68, 0x9c, 0x40, 0x0a}}
static const GUID WSAID_MULTIPLE_RIO =
    { 0x850921a2, 0xc4e0, 0x4b0d, { 0xa2, 0x5c, 0x5e, 0x04, 0x68, 0x9c, 0x40, 0x0a } };

// ============================================================================
// 构造 / 析构
// ============================================================================

RIOTransport::RIOTransport()
    : rio_cq_(nullptr)
    , rio_rq_(nullptr)
    , rio_buffer_(nullptr)
    , rio_buffer_id_(nullptr)
    , sock_(INVALID_SOCKET)
    , send_request_buffer_(nullptr)
    , total_sent_(0)
    , total_bytes_(0)
    , initialized_(false)
{
    memset(&phone_addr_, 0, sizeof(phone_addr_));
}

RIOTransport::~RIOTransport()
{
    destroy();
}

// ============================================================================
// 静态方法：检测 RIO 是否可用
// ============================================================================

bool RIOTransport::is_rio_supported()
{
    // 检测 Windows 版本是否 >= Windows 8 (6.2)
    // RIO 扩展从 Windows 8 开始支持
    OSVERSIONINFOEXW osvi = {};
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    osvi.dwMajorVersion = 6;
    osvi.dwMinorVersion = 2;

    DWORDLONG cond = 0;
    VER_SET_CONDITION(cond, VER_MAJORVERSION, VER_GREATER_EQUAL);
    VER_SET_CONDITION(cond, VER_MINORVERSION, VER_GREATER_EQUAL);

    if (!VerifyVersionInfoW(&osvi, VER_MAJORVERSION | VER_MINORVERSION, cond)) {
        return false;
    }

    // 尝试启动 Winsock 并加载 RIO 函数
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        return false;
    }

    // 创建临时 socket 用于加载 RIO 函数
    SOCKET tmp_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (tmp_sock == INVALID_SOCKET) {
        WSACleanup();
        return false;
    }

    // 尝试通过 WSAIoctl 获取 RIO 函数表
    // RIO_EXTENSION_FUNCTION_TABLE 结构体大小为 21 个函数指针
    static const int kRioFuncCount = 21;
    void* rio_func_table[kRioFuncCount] = {};

    DWORD bytes_returned = 0;
    GUID rio_guid = WSAID_MULTIPLE_RIO;
    int rc = WSAIoctl(tmp_sock,
                      SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &rio_guid,
                      sizeof(rio_guid),
                      rio_func_table,
                      sizeof(rio_func_table),
                      &bytes_returned,
                      nullptr,
                      nullptr);

    closesocket(tmp_sock);
    WSACleanup();

    return (rc == 0);
}

// ============================================================================
// 加载 RIO 扩展函数
// ============================================================================

bool RIOTransport::load_rio_functions()
{
    if (sock_ == INVALID_SOCKET) {
        return false;
    }

    // 通过 WSAIoctl 加载 RIO 扩展函数表
    // RIO_EXTENSION_FUNCTION_TABLE 包含 21 个函数指针
    static const int kRioFuncCount = 21;
    void* rio_func_table[kRioFuncCount] = {};

    DWORD bytes_returned = 0;
    GUID rio_guid = WSAID_MULTIPLE_RIO;
    int rc = WSAIoctl(sock_,
                      SIO_GET_MULTIPLE_EXTENSION_FUNCTION_POINTER,
                      &rio_guid,
                      sizeof(rio_guid),
                      rio_func_table,
                      sizeof(rio_func_table),
                      &bytes_returned,
                      nullptr,
                      nullptr);

    if (rc != 0) {
        return false;
    }

    // 从函数表中提取各个函数指针
    // 索引对应 RIO_EXTENSION_FUNCTION_TABLE 中的顺序
    rio_fn_RIOReceive               = rio_func_table[0];
    rio_fn_RIOSend                  = rio_func_table[1];
    rio_fn_RIOCloseCompletionQueue  = rio_func_table[2];
    rio_fn_RIOCreateCompletionQueue = rio_func_table[3];
    rio_fn_RIOCreateRequestQueue    = rio_func_table[4];
    rio_fn_RIODequeueCompletion     = rio_func_table[5];
    rio_fn_RIODeregisterBuffer      = rio_func_table[6];
    rio_fn_RIORegisterBuffer        = rio_func_table[7];
    rio_fn_RIOResizeCompletionQueue = rio_func_table[8];
    rio_fn_RIOResizeRequestQueue    = rio_func_table[9];
    rio_fn_RIOSendEx                = rio_func_table[10];

    // 验证关键函数指针是否加载成功
    if (!rio_fn_RIOReceive || !rio_fn_RIOSend ||
        !rio_fn_RIOCloseCompletionQueue || !rio_fn_RIOCreateCompletionQueue ||
        !rio_fn_RIOCreateRequestQueue || !rio_fn_RIODequeueCompletion ||
        !rio_fn_RIODeregisterBuffer || !rio_fn_RIORegisterBuffer) {
        unload_rio_functions();
        return false;
    }

    return true;
}

void RIOTransport::unload_rio_functions()
{
    rio_fn_RIOReceive               = nullptr;
    rio_fn_RIOSend                  = nullptr;
    rio_fn_RIOCloseCompletionQueue  = nullptr;
    rio_fn_RIOCreateCompletionQueue = nullptr;
    rio_fn_RIOCreateRequestQueue    = nullptr;
    rio_fn_RIODequeueCompletion     = nullptr;
    rio_fn_RIODeregisterBuffer      = nullptr;
    rio_fn_RIORegisterBuffer        = nullptr;
    rio_fn_RIOResizeCompletionQueue = nullptr;
    rio_fn_RIOResizeRequestQueue    = nullptr;
    rio_fn_RIOSendEx                = nullptr;
}

// ============================================================================
// 初始化
// ============================================================================

bool RIOTransport::init(const char* target_ip, uint16_t port)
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

    // --- 创建 UDP socket ---
    sock_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock_ == INVALID_SOCKET) {
        WSACleanup();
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
        return false;
    }

    // --- 加载 RIO 扩展函数 ---
    if (!load_rio_functions()) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        WSACleanup();
        return false;
    }

    // --- 分配 RIO 缓冲区 ---
    rio_buffer_ = VirtualAlloc(nullptr,
                               kRIOBufferSize,
                               MEM_COMMIT | MEM_RESERVE,
                               PAGE_READWRITE);
    if (!rio_buffer_) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        unload_rio_functions();
        WSACleanup();
        return false;
    }

    // 注册 RIO 缓冲区
    auto pfnRegisterBuffer = reinterpret_cast<PFN_RIOREGISTERBUFFER>(rio_fn_RIORegisterBuffer);
    rio_buffer_id_ = pfnRegisterBuffer(rio_buffer_, kRIOBufferSize);
    if (!rio_buffer_id_) {
        VirtualFree(rio_buffer_, 0, MEM_RELEASE);
        rio_buffer_ = nullptr;
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        unload_rio_functions();
        WSACleanup();
        return false;
    }

    // --- 创建 RIO 完成队列 ---
    auto pfnCreateCQ = reinterpret_cast<PFN_RIOCREATECQ>(rio_fn_RIOCreateCompletionQueue);
    // 完成队列大小：足够容纳发送和接收的完成通知
    rio_cq_ = pfnCreateCQ(sock_,
                           1024,       // 队列大小
                           nullptr,    // 通知上下文
                           nullptr,    // 通知回调
                           0);         // 创建标志
    if (!rio_cq_) {
        auto pfnDeregisterBuffer = reinterpret_cast<PFN_RIODEREGISTERBUFFER>(rio_fn_RIODeregisterBuffer);
        pfnDeregisterBuffer(rio_buffer_id_);
        rio_buffer_id_ = nullptr;
        VirtualFree(rio_buffer_, 0, MEM_RELEASE);
        rio_buffer_ = nullptr;
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        unload_rio_functions();
        WSACleanup();
        return false;
    }

    // --- 创建 RIO 请求队列 ---
    auto pfnCreateRQ = reinterpret_cast<PFN_RIOCREATERQ>(rio_fn_RIOCreateRequestQueue);
    rio_rq_ = pfnCreateRQ(sock_,
                          128,    // 最大未完成接收数
                          1,      // 最大接收缓冲区数
                          128,    // 最大未完成发送数
                          1,      // 最大发送缓冲区数
                          rio_cq_,  // 接收完成队列
                          rio_cq_,  // 发送完成队列
                          nullptr,  // Socket 上下文
                          0);       // 标志
    if (!rio_rq_) {
        auto pfnCloseCQ = reinterpret_cast<PFN_RIOCLOSECQ>(rio_fn_RIOCloseCompletionQueue);
        pfnCloseCQ(rio_cq_);
        rio_cq_ = nullptr;
        auto pfnDeregisterBuffer = reinterpret_cast<PFN_RIODEREGISTERBUFFER>(rio_fn_RIODeregisterBuffer);
        pfnDeregisterBuffer(rio_buffer_id_);
        rio_buffer_id_ = nullptr;
        VirtualFree(rio_buffer_, 0, MEM_RELEASE);
        rio_buffer_ = nullptr;
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        unload_rio_functions();
        WSACleanup();
        return false;
    }

    // --- 分配发送请求扩展结构 ---
    send_request_buffer_ = new (std::nothrow) RIO_SEND_EX();
    if (!send_request_buffer_) {
        // 清理已创建的资源
        auto pfnCloseCQ = reinterpret_cast<PFN_RIOCLOSECQ>(rio_fn_RIOCloseCompletionQueue);
        pfnCloseCQ(rio_cq_);
        rio_cq_ = nullptr;
        auto pfnDeregisterBuffer = reinterpret_cast<PFN_RIODEREGISTERBUFFER>(rio_fn_RIODeregisterBuffer);
        pfnDeregisterBuffer(rio_buffer_id_);
        rio_buffer_id_ = nullptr;
        VirtualFree(rio_buffer_, 0, MEM_RELEASE);
        rio_buffer_ = nullptr;
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
        unload_rio_functions();
        WSACleanup();
        return false;
    }
    memset(send_request_buffer_, 0, sizeof(RIO_SEND_EX));

    // --- 设置 DSCP QoS ---
    set_qos_dscp(0x88);

    initialized_ = true;
    return true;
}

// ============================================================================
// 销毁
// ============================================================================

void RIOTransport::destroy()
{
    initialized_ = false;

    // 释放发送请求缓冲区
    if (send_request_buffer_) {
        delete send_request_buffer_;
        send_request_buffer_ = nullptr;
    }

    // 关闭 RIO 请求队列
    if (rio_rq_) {
        // RIO 没有显式的关闭请求队列函数
        // 请求队列在 socket 关闭时自动释放
        rio_rq_ = nullptr;
    }

    // 关闭 RIO 完成队列
    if (rio_cq_ && rio_fn_RIOCloseCompletionQueue) {
        auto pfnCloseCQ = reinterpret_cast<PFN_RIOCLOSECQ>(rio_fn_RIOCloseCompletionQueue);
        pfnCloseCQ(rio_cq_);
        rio_cq_ = nullptr;
    }

    // 注销 RIO 缓冲区
    if (rio_buffer_id_ && rio_fn_RIODeregisterBuffer) {
        auto pfnDeregisterBuffer = reinterpret_cast<PFN_RIODEREGISTERBUFFER>(rio_fn_RIODeregisterBuffer);
        pfnDeregisterBuffer(rio_buffer_id_);
        rio_buffer_id_ = nullptr;
    }

    // 释放 RIO 内存缓冲区
    if (rio_buffer_) {
        VirtualFree(rio_buffer_, 0, MEM_RELEASE);
        rio_buffer_ = nullptr;
    }

    // 关闭 socket
    if (sock_ != INVALID_SOCKET) {
        closesocket(sock_);
        sock_ = INVALID_SOCKET;
    }

    // 清理 Winsock
    WSACleanup();

    // 清理函数指针
    unload_rio_functions();

    // 重置统计
    total_sent_ = 0;
    total_bytes_ = 0;
    memset(&phone_addr_, 0, sizeof(phone_addr_));
}

// ============================================================================
// 发送
// ============================================================================

bool RIOTransport::send(const void* data, uint32_t size)
{
    if (!initialized_ || !rio_rq_ || !rio_buffer_id_) {
        return false;
    }

    // 检查数据是否超出 RIO 缓冲区大小
    if (size > kRIOBufferSize) {
        return false;
    }

    // 将数据拷贝到 RIO 注册缓冲区
    // 安全检查：size 已在上方检查不超过 kRIOBufferSize，此处再次确认
    uint32_t safe_size = (size <= kRIOBufferSize) ? size : kRIOBufferSize;
    memcpy(rio_buffer_, data, safe_size);

    // 构造 RIO_BUF 描述符
    RIO_BUF rio_buf;
    rio_buf.BufferId = rio_buffer_id_;
    rio_buf.Offset   = 0;
    rio_buf.Length   = size;

    // 使用 RIOSendEx 发送数据
    if (rio_fn_RIOSendEx && send_request_buffer_) {
        // 设置远端地址
        WSAMSG msg = {};
        msg.name = reinterpret_cast<LPSOCKADDR>(&phone_addr_);
        msg.namelen = sizeof(phone_addr_);

        memset(send_request_buffer_, 0, sizeof(RIO_SEND_EX));
        send_request_buffer_->RemoteAddress = &msg;

        auto pfnSendEx = reinterpret_cast<PFN_RIOSENDEX>(rio_fn_RIOSendEx);
        INT rc = pfnSendEx(rio_rq_, &rio_buf, 1, send_request_buffer_, 0);

        if (rc != 0) {
            return false;
        }
    } else if (rio_fn_RIOSend) {
        // 回退到普通 RIOSend（使用已连接的 socket）
        auto pfnSend = reinterpret_cast<PFN_RIOSEND>(rio_fn_RIOSend);
        INT rc = pfnSend(rio_rq_, &rio_buf, 1, 0, 0);

        if (rc != 0) {
            return false;
        }
    } else {
        return false;
    }

    // 排队完成通知以更新统计
    // 注意：RIO 是异步的，这里先乐观更新统计
    // 实际完成字节数通过 RIODequeueCompletion 获取
    total_sent_++;
    total_bytes_ += size;

    return true;
}

// ============================================================================
// 接收
// ============================================================================

int RIOTransport::recv(void* buf, uint32_t size, int timeout_ms)
{
    if (!initialized_ || !rio_rq_ || !rio_buffer_id_) {
        return -1;
    }

    // 先检查完成队列中是否有已完成的接收操作
    if (rio_fn_RIODequeueCompletion && rio_cq_) {
        auto pfnDequeue = reinterpret_cast<PFN_RIODEQUEUECOMPLETION>(rio_fn_RIODequeueCompletion);
        RIORESULT results[16];
        ULONG count = pfnDequeue(rio_cq_, results, 16);

        for (ULONG i = 0; i < count; i++) {
            if (results[i].BytesTransferred > 0 && results[i].ErrorCode == 0) {
                // 从 RIO 缓冲区拷贝数据到用户缓冲区
                uint32_t copy_size = static_cast<uint32_t>(results[i].BytesTransferred);
                // 安全检查：限制拷贝大小不超过用户缓冲区和 RIO 缓冲区
                if (copy_size > size) {
                    copy_size = size;
                }
                if (copy_size > kRIOBufferSize) {
                    copy_size = kRIOBufferSize;
                }
                memcpy(buf, rio_buffer_, copy_size);
                return static_cast<int>(copy_size);
            }
        }
    }

    // 如果没有已完成的接收，提交新的接收请求
    if (rio_fn_RIOReceive) {
        RIO_BUF rio_buf;
        rio_buf.BufferId = rio_buffer_id_;
        rio_buf.Offset   = 0;
        rio_buf.Length   = (size > kRIOBufferSize) ? kRIOBufferSize : size;

        auto pfnReceive = reinterpret_cast<PFN_RIORECEIVE>(rio_fn_RIOReceive);
        INT rc = pfnReceive(rio_rq_, &rio_buf, 1, 0, 0);
        if (rc != 0) {
            return -1;
        }

        // 等待完成（轮询方式）
        if (timeout_ms > 0) {
            DWORD start_tick = GetTickCount();
            while (true) {
                DWORD elapsed = GetTickCount() - start_tick;
                if (elapsed >= static_cast<DWORD>(timeout_ms)) {
                    return 0;  // 超时
                }

                // 检查完成队列
                if (rio_fn_RIODequeueCompletion && rio_cq_) {
                    auto pfnDequeue = reinterpret_cast<PFN_RIODEQUEUECOMPLETION>(rio_fn_RIODequeueCompletion);
                    RIORESULT results[16];
                    ULONG count = pfnDequeue(rio_cq_, results, 16);

                    for (ULONG i = 0; i < count; i++) {
                        if (results[i].BytesTransferred > 0 && results[i].ErrorCode == 0) {
                            uint32_t copy_size = static_cast<uint32_t>(results[i].BytesTransferred);
                            // 安全检查：限制拷贝大小不超过用户缓冲区和 RIO 缓冲区
                            if (copy_size > size) {
                                copy_size = size;
                            }
                            if (copy_size > kRIOBufferSize) {
                                copy_size = kRIOBufferSize;
                            }
                            memcpy(buf, rio_buffer_, copy_size);
                            return static_cast<int>(copy_size);
                        }
                    }
                }

                // 短暂休眠避免 CPU 空转
                Sleep(0);
            }
        }
    }

    return 0;  // 无数据
}

// ============================================================================
// 统计
// ============================================================================

uint64_t RIOTransport::get_total_sent() const
{
    return total_sent_;
}

uint64_t RIOTransport::get_total_bytes() const
{
    return total_bytes_;
}

bool RIOTransport::is_initialized() const
{
    return initialized_;
}

// ============================================================================
// QoS / 缓冲区设置
// ============================================================================

bool RIOTransport::set_qos_dscp(int dscp)
{
    if (sock_ == INVALID_SOCKET) {
        return false;
    }

    // Windows 上通过 IP_TOS 设置 DSCP 值
    int tos = (dscp & 0xFC);
    if (setsockopt(sock_, IPPROTO_IP, IP_TOS,
                   reinterpret_cast<const char*>(&tos), sizeof(tos)) == SOCKET_ERROR) {
        return false;
    }
    return true;
}

bool RIOTransport::set_send_buffer_size(int size)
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

} // namespace gamestream
