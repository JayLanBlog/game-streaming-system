/**
 * @file stream_scheduler.h
 * @brief 串流调度器 - 协调变化检测、编码与传输的帧处理流水线
 *
 * StreamScheduler 是串流系统的核心调度模块，负责协调以下流水线阶段：
 *   1. 变化检测 (DETECTING) - GPUChangeDetector 检测脏瓦片
 *   2. 编码 (ENCODING) - 全帧编码或瓦片编码
 *   3. 传输 (TRANSMITTING) - 发送编码数据、FEC、重传记录
 *
 * 所有模块通过 setter 注入，支持部分模块缺失的降级运行。
 */

#ifndef GAMESTREAM_STREAM_SCHEDULER_H
#define GAMESTREAM_STREAM_SCHEDULER_H

#include <cstdint>
#include <chrono>

// 前向声明 reshade API 类型
namespace reshade { namespace api {
    struct command_list;
    struct resource;
}}

namespace gamestream {

// ============================================================================
// 前向声明所有依赖模块
// ============================================================================
class StreamConfig;
class GPUFrameProcessor;
class GPUChangeDetector;
class HardwareEncoder;
class TileEncoder;
class IStreamTransport;
class FECEncoder;
class SelectiveRetransmit;
class PTPSync;
class BandwidthAdapter;
class AsyncFrameCopier;

// ============================================================================
// 类型定义
// ============================================================================

/// 流水线阶段状态
enum class PipelineState : uint8_t {
    IDLE,           ///< 空闲，未启动
    DETECTING,      ///< 正在检测帧间变化
    ENCODING,       ///< 正在编码
    TRANSMITTING,   ///< 正在传输
};

/// 反馈数据包（从客户端接收）
struct FeedbackPacket {
    NetworkStats network_stats;   ///< 网络统计信息
    uint64_t     sync_t2_us = 0;  ///< PTP 同步：手机端收到 Sync 请求的时刻
    uint64_t     sync_t3_us = 0;  ///< PTP 同步：手机端发送 Sync 响应的时刻
    NackPacket   nack;            ///< NACK 重传请求
    bool         has_nack    = false;  ///< 是否携带 NACK
    bool         has_sync    = false;  ///< 是否携带 PTP 同步响应
};

/// 调度器处理结果
struct SchedulerResult {
    bool     success     = false;  ///< 处理是否成功
    uint32_t frame_id    = 0;      ///< 帧序号
    uint32_t encoded_size = 0;     ///< 编码后数据大小（字节）
    uint32_t tiles_encoded = 0;    ///< 本帧编码的瓦片数
    uint32_t tiles_skipped = 0;    ///< 本帧跳过的瓦片数
    double   encode_ms   = 0.0;    ///< 编码耗时（毫秒）
    double   detect_ms   = 0.0;    ///< 变化检测耗时（毫秒）
    double   send_ms     = 0.0;    ///< 传输耗时（毫秒）
};

/// 调度器统计信息
struct SchedulerStats {
    uint64_t total_frames      = 0;   ///< 总处理帧数
    uint64_t total_encoded_bytes = 0; ///< 总编码字节数
    uint64_t total_tiles_encoded = 0; ///< 总编码瓦片数
    uint64_t total_tiles_skipped = 0; ///< 总跳过瓦片数
    double   avg_encode_ms      = 0.0; ///< 平均编码耗时（毫秒）
    double   avg_detect_ms      = 0.0; ///< 平均检测耗时（毫秒）
    double   avg_send_ms        = 0.0; ///< 平均传输耗时（毫秒）
    double   fps                = 0.0; ///< 实际帧率
};

// ============================================================================
// StreamScheduler 类
// ============================================================================

/**
 * @brief 串流调度器
 *
 * 协调变化检测、编码和传输三个阶段的帧处理流水线。
 * 支持全帧编码和瓦片编码两种路径，以及 FEC 和选择性重传。
 */
class StreamScheduler {
public:
    StreamScheduler() = default;
    ~StreamScheduler() = default;

    // 禁止拷贝
    StreamScheduler(const StreamScheduler&) = delete;
    StreamScheduler& operator=(const StreamScheduler&) = delete;

    // ========================================================================
    // 模块注入（所有指针可为 nullptr，表示该模块未启用）
    // ========================================================================

    /// 设置串流配置
    void configure(StreamConfig* config);

    /// 设置 GPU 帧处理器
    void set_gpu_processor(GPUFrameProcessor* gpu);

    /// 设置 GPU 变化检测器
    void set_change_detector(GPUChangeDetector* detector);

    /// 设置硬件编码器
    void set_encoder(HardwareEncoder* encoder);

    /// 设置瓦片编码器
    void set_tile_encoder(TileEncoder* tile_encoder);

    /// 设置传输层
    void set_transport(IStreamTransport* transport);

    /// 设置 FEC 编码器
    void set_fec_encoder(FECEncoder* fec);

    /// 设置选择性重传控制器
    void set_retransmit(SelectiveRetransmit* retransmit);

    /// 设置 PTP 时钟同步器
    void set_ptp_sync(PTPSync* ptp);

    /// 设置带宽自适应控制器
    void set_bandwidth_adapter(BandwidthAdapter* bw);

    /// 设置异步帧拷贝器
    void set_async_copier(AsyncFrameCopier* copier);

    // ========================================================================
    // 核心处理
    // ========================================================================

    /**
     * @brief 处理一帧（流水线入口）
     * @param cmd_list  命令列表
     * @param frame     帧资源
     * @param frame_id  帧序号
     * @return 处理结果
     */
    SchedulerResult process_frame(reshade::api::command_list* cmd_list,
                                  reshade::api::resource frame,
                                  uint32_t frame_id);

    /**
     * @brief 处理客户端反馈
     * @param feedback 反馈数据包
     */
    void on_feedback(const FeedbackPacket& feedback);

    /// 获取当前统计信息
    SchedulerStats get_stats() const;

    /// 重置调度器状态和统计
    void reset();

    /// 查询是否已配置完成（至少有 config）
    bool is_configured() const;

private:
    // ========================================================================
    // 模块指针（均为 nullable）
    // ========================================================================
    StreamConfig*        config_        = nullptr;  ///< 串流配置
    GPUFrameProcessor*   gpu_processor_ = nullptr;  ///< GPU 帧处理器
    GPUChangeDetector*   change_detector_ = nullptr; ///< GPU 变化检测器
    HardwareEncoder*     encoder_       = nullptr;  ///< 硬件编码器
    TileEncoder*         tile_encoder_  = nullptr;  ///< 瓦片编码器
    IStreamTransport*    transport_     = nullptr;  ///< 传输层
    FECEncoder*          fec_encoder_   = nullptr;  ///< FEC 编码器
    SelectiveRetransmit* retransmit_    = nullptr;  ///< 选择性重传
    PTPSync*             ptp_sync_      = nullptr;  ///< PTP 时钟同步
    BandwidthAdapter*    bandwidth_adapter_ = nullptr; ///< 带宽自适应
    AsyncFrameCopier*    async_copier_ = nullptr;  ///< 异步帧拷贝器

    // ========================================================================
    // 内部状态
    // ========================================================================
    PipelineState state_ = PipelineState::IDLE;  ///< 当前流水线阶段
    SchedulerStats stats_;                         ///< 统计信息
    std::chrono::steady_clock::time_point start_time_;  ///< 调度器启动时间

    /// 指数移动平均系数
    static constexpr double EMA_ALPHA = 0.2;
    double avg_encode_ms_ = 0.0;  ///< 编码耗时指数移动平均
    double avg_detect_ms_ = 0.0;  ///< 检测耗时指数移动平均
    double avg_send_ms_   = 0.0;  ///< 传输耗时指数移动平均
};

} // namespace gamestream

#endif // GAMESTREAM_STREAM_SCHEDULER_H
