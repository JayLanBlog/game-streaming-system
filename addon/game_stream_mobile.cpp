/**
 * @file game_stream_mobile.cpp
 * @brief ReShade Addon 入口 - 低延迟游戏串流至移动设备
 *
 * 本文件是 Game Stream Mobile 的 ReShade 插件入口，负责：
 *   1. 管理 addon 生命周期（初始化/销毁）
 *   2. 响应 F12 热键切换串流开关
 *   3. 创建和销毁所有串流模块
 *   4. 每帧调用调度器处理流水线
 *
 * 使用方法：
 *   - 按 F12 切换串流启停
 *   - 在 config 中配置目标设备 IP 和端口
 */

#include <reshade.hpp>

// 串流核心
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

// 调度器
#include "../stream_scheduler/stream_scheduler.h"

// GPU 模块
#include "../stream_gpu/gpu_frame_processor.h"
#include "../stream_gpu/gpu_change_detector.h"
#include "../stream_gpu/async_frame_copier.h"

// 编码器
#include "../stream_encoder/hardware_encoder.h"
#include "../stream_encoder/tile_encoder.h"

// 传输层
#include "../stream_transport/udp_transport.h"
#include "../stream_transport/rio_transport.h"

// 网络模块
#include "../stream_network/fec.h"
#include "../stream_network/selective_retransmit.h"
#include "../stream_network/ptp_sync.h"
#include "../stream_network/bandwidth_adapter.h"

#include <memory>
#include <chrono>
#include <cstdio>

using namespace reshade::api;

namespace gamestream {

// ============================================================================
// Addon 私有数据
// ============================================================================

/// Addon UUID（用于 ReShade addon 注册）
static constexpr const char* ADDON_UUID = "a1b2c3d4-e5f6-7890-abcd-ef1234567890";

/// Addon 名称
static constexpr const char* NAME = "Game Stream Mobile";

/// Addon 描述
static constexpr const char* DESCRIPTION = "Low-latency game streaming to mobile devices";

/// Addon 私有数据结构体
struct game_stream_data {
    // ---- 配置 ----
    StreamConfig config;  ///< 串流配置

    // ---- 状态标志 ----
    std::atomic<bool> streaming{false};    ///< 是否正在串流
    std::atomic<bool> initialized{false};  ///< 是否已初始化

    // ---- 模块实例（unique_ptr 管理生命周期）----
    std::unique_ptr<GPUFrameProcessor>   gpu_processor;       ///< GPU 帧处理器
    std::unique_ptr<GPUChangeDetector>   change_detector;     ///< GPU 变化检测器
    std::unique_ptr<AsyncFrameCopier>    async_copier;        ///< 异步帧拷贝器
    std::unique_ptr<HardwareEncoder>     encoder;             ///< 硬件编码器
    std::unique_ptr<TileEncoder>         tile_encoder;        ///< 瓦片编码器
    std::unique_ptr<IStreamTransport>    transport;           ///< 传输层
    std::unique_ptr<FECEncoder>          fec_encoder;         ///< FEC 编码器
    std::unique_ptr<SelectiveRetransmit> retransmit;          ///< 选择性重传
    std::unique_ptr<PTPSync>             ptp_sync;            ///< PTP 时钟同步
    std::unique_ptr<BandwidthAdapter>    bandwidth_adapter;   ///< 带宽自适应
    std::unique_ptr<StreamScheduler>     scheduler;           ///< 串流调度器

    // ---- 统计 ----
    uint64_t frame_count    = 0;  ///< 帧计数
    uint64_t encoded_bytes  = 0;  ///< 编码总字节数
    std::chrono::steady_clock::time_point start_time;  ///< 启动时间
};

// ============================================================================
// 事件回调
// ============================================================================

/**
 * @brief 初始化回调 - 创建私有数据
 */
static void on_init(device* device)
{
    // 创建私有数据并附加到设备
    auto* data = new game_stream_data();
    device->set_private_data<game_stream_data*>(ADDON_UUID, data);

    reshade::log::message(reshade::log::level::info,
        "[GameStream] Addon 已初始化");
}

/**
 * @brief 销毁回调 - 释放所有资源
 */
static void on_destroy(device* device)
{
    // 获取私有数据
    game_stream_data* data = nullptr;
    if (!device->get_private_data(ADDON_UUID, &data) || data == nullptr) {
        return;
    }

    // 如果正在串流，先停止
    if (data->streaming.load()) {
        data->streaming.store(false);
    }

    // 销毁所有模块（unique_ptr 自动释放）
    data->scheduler.reset();
    data->bandwidth_adapter.reset();
    data->ptp_sync.reset();
    data->retransmit.reset();
    data->fec_encoder.reset();
    data->transport.reset();
    data->tile_encoder.reset();
    data->encoder.reset();
    data->async_copier.reset();
    data->change_detector.reset();
    data->gpu_processor.reset();

    // 打印最终统计
    if (data->frame_count > 0) {
        auto now = std::chrono::steady_clock::now();
        double elapsed_sec = std::chrono::duration<double>(now - data->start_time).count();
        double fps = elapsed_sec > 0.0
            ? static_cast<double>(data->frame_count) / elapsed_sec
            : 0.0;

        reshade::log::message(reshade::log::level::info,
            "[GameStream] Addon 已销毁 | 总帧数 %llu | 总编码字节 %llu | 平均 FPS %.1f",
            static_cast<unsigned long long>(data->frame_count),
            static_cast<unsigned long long>(data->encoded_bytes),
            fps);
    }

    // 释放私有数据
    delete data;
    device->erase_private_data(ADDON_UUID);

    reshade::log::message(reshade::log::level::info,
        "[GameStream] Addon 已清理完毕");
}

/**
 * @brief 每帧后处理回调 - 串流核心逻辑
 *
 * F12 切换串流开关。
 * 启动时创建所有模块并配置调度器。
 * 运行时每帧调用调度器处理流水线。
 * 停止时销毁所有模块。
 */
static void on_reshade_finish_effects(effect_runtime* runtime, command_list* cmd_list, resource rtv)
{
    // 获取私有数据
    game_stream_data* data = nullptr;
    if (!runtime->get_device()->get_private_data(ADDON_UUID, &data) || data == nullptr) {
        return;
    }

    // ---- F12 热键切换串流 ----
    if (runtime->is_key_pressed(reshade::input::key_f12)) {
        bool expected = !data->streaming.load();
        if (data->streaming.compare_exchange_strong(expected, !expected)) {
            // 切换状态
            bool new_state = !expected;

            if (new_state) {
                // ============ 启动串流 ============

                reshade::log::message(reshade::log::level::info,
                    "[GameStream] 正在启动串流...");

                // 重置统计
                data->frame_count = 0;
                data->encoded_bytes = 0;
                data->start_time = std::chrono::steady_clock::now();

                // 获取设备指针
                device* dev = runtime->get_device();

                // 获取渲染分辨率
                uint32_t src_width = 0, src_height = 0;
                runtime->get_frame_width_and_height(&src_width, &src_height);

                // 创建 GPU 帧处理器
                data->gpu_processor = std::make_unique<GPUFrameProcessor>();
                if (!data->gpu_processor->init(dev, src_width, src_height,
                        data->config.target_width, data->config.target_height)) {
                    reshade::log::message(reshade::log::level::error,
                        "[GameStream] GPU 帧处理器初始化失败");
                    data->gpu_processor.reset();
                }

                // 创建 GPU 变化检测器
                data->change_detector = std::make_unique<GPUChangeDetector>();
                if (!data->change_detector->init(dev, src_width, src_height,
                        data->config.tile_cols, data->config.tile_rows)) {
                    reshade::log::message(reshade::log::level::error,
                        "[GameStream] GPU 变化检测器初始化失败");
                    data->change_detector.reset();
                }

                // 创建异步帧拷贝器
                data->async_copier = std::make_unique<AsyncFrameCopier>();
                if (!data->async_copier->init(dev,
                        data->config.target_width, data->config.target_height)) {
                    reshade::log::message(reshade::log::level::error,
                        "[GameStream] 异步帧拷贝器初始化失败");
                    data->async_copier.reset();
                }

                // 创建硬件编码器
                data->encoder = std::make_unique<HardwareEncoder>();
                if (!data->encoder->init(data->config,
                        data->config.target_width, data->config.target_height)) {
                    reshade::log::message(reshade::log::level::error,
                        "[GameStream] 硬件编码器初始化失败");
                    data->encoder.reset();
                }

                // 创建瓦片编码器
                data->tile_encoder = std::make_unique<TileEncoder>();
                if (!data->tile_encoder->init(data->config,
                        data->config.get_tile_width(), data->config.get_tile_height(),
                        data->config.tile_cols, data->config.tile_rows)) {
                    reshade::log::message(reshade::log::level::error,
                        "[GameStream] 瓦片编码器初始化失败");
                    data->tile_encoder.reset();
                }

                // 根据传输模式创建传输层
                if (data->config.enable_network) {
                    switch (data->config.transport) {
                        case TransportMode::RIO:
                            data->transport = std::make_unique<RIOTransport>();
                            break;
                        case TransportMode::UDP:
                        default:
                            data->transport = std::make_unique<UDPTransport>();
                            break;
                    }

                    if (data->transport && !data->transport->init(
                            data->config.phone_ip, data->config.phone_port)) {
                        reshade::log::message(reshade::log::level::error,
                            "[GameStream] 传输层初始化失败 (%s -> %s:%d)",
                            data->transport->name(),
                            data->config.phone_ip,
                            data->config.phone_port);
                        data->transport.reset();
                    }
                }

                // 创建 FEC 编码器
                data->fec_encoder = std::make_unique<FECEncoder>();
                data->fec_encoder->configure(10, 2);  // 每组 10 个数据包，2 个奇偶校验包

                // 创建选择性重传控制器
                data->retransmit = std::make_unique<SelectiveRetransmit>();
                data->retransmit->set_cache_window(30);  // 保留最近 30 帧

                // 创建 PTP 时钟同步器
                data->ptp_sync = std::make_unique<PTPSync>();

                // 创建带宽自适应控制器
                data->bandwidth_adapter = std::make_unique<BandwidthAdapter>();
                data->bandwidth_adapter->set_target_bandwidth(
                    static_cast<uint64_t>(data->config.bitrate));

                // 创建调度器并配置所有模块
                data->scheduler = std::make_unique<StreamScheduler>();
                data->scheduler->configure(&data->config);
                data->scheduler->set_gpu_processor(data->gpu_processor.get());
                data->scheduler->set_change_detector(data->change_detector.get());
                data->scheduler->set_encoder(data->encoder.get());
                data->scheduler->set_tile_encoder(data->tile_encoder.get());
                data->scheduler->set_transport(data->transport.get());
                data->scheduler->set_fec_encoder(data->fec_encoder.get());
                data->scheduler->set_retransmit(data->retransmit.get());
                data->scheduler->set_ptp_sync(data->ptp_sync.get());
                data->scheduler->set_bandwidth_adapter(data->bandwidth_adapter.get());
                data->scheduler->set_async_copier(data->async_copier.get());

                reshade::log::message(reshade::log::level::info,
                    "[GameStream] 串流已启动 | 分辨率 %ux%u -> %ux%u | 编码器 %s | 传输 %s",
                    src_width, src_height,
                    data->config.target_width, data->config.target_height,
                    data->config.get_codec_name(),
                    data->transport ? data->transport->name() : "disabled");

            } else {
                // ============ 停止串流 ============

                reshade::log::message(reshade::log::level::info,
                    "[GameStream] 正在停止串流...");

                // 打印最终统计
                if (data->scheduler) {
                    auto stats = data->scheduler->get_stats();
                    reshade::log::message(reshade::log::level::info,
                        "[GameStream] 统计 | 总帧数 %llu | 编码字节 %llu | FPS %.1f | "
                        "编码瓦片 %llu | 跳过瓦片 %llu",
                        static_cast<unsigned long long>(stats.total_frames),
                        static_cast<unsigned long long>(stats.total_encoded_bytes),
                        stats.fps,
                        static_cast<unsigned long long>(stats.total_tiles_encoded),
                        static_cast<unsigned long long>(stats.total_tiles_skipped));
                }

                // 销毁所有模块
                data->scheduler.reset();
                data->bandwidth_adapter.reset();
                data->ptp_sync.reset();
                data->retransmit.reset();
                data->fec_encoder.reset();
                data->transport.reset();
                data->tile_encoder.reset();
                data->encoder.reset();
                data->async_copier.reset();
                data->change_detector.reset();
                data->gpu_processor.reset();

                reshade::log::message(reshade::log::level::info,
                    "[GameStream] 串流已停止");
            }
        }
    }

    // ---- 运行时：每帧处理 ----
    if (data->streaming.load() && data->scheduler) {
        data->frame_count++;

        // 调用调度器处理当前帧
        auto result = data->scheduler->process_frame(
            cmd_list, rtv, static_cast<uint32_t>(data->frame_count));

        // 累计编码字节数
        data->encoded_bytes += result.encoded_size;
    }
}

// ============================================================================
// Addon 注册入口
// ============================================================================

/**
 * @brief Addon 初始化入口
 *
 * 注册 addon 并绑定三个事件回调：
 *   - on_init: 创建私有数据
 *   - on_destroy: 销毁所有模块
 *   - on_reshade_finish_effects: 每帧处理
 */
BOOL APIENTRY DllMain(HMODULE hModule, DWORD fdwReason, LPVOID lpReserved)
{
    switch (fdwReason) {
        case DLL_PROCESS_ATTACH:
            reshade::log::message(reshade::log::level::info,
                "[GameStream] DLL 加载");
            break;
        case DLL_PROCESS_DETACH:
            reshade::log::message(reshade::log::level::info,
                "[GameStream] DLL 卸载");
            break;
    }
    return TRUE;
}

} // namespace gamestream

// ============================================================================
// ReShade Addon 导出函数
// ============================================================================

/**
 * @brief ReShade Addon 初始化
 *
 * 注册 addon 信息并绑定事件回调。
 */
extern "C" __declspec(dllexport) void AddonInit(reshade::api::effect_runtime* runtime)
{
    using namespace gamestream;

    // 注册 addon
    reshade::register_addon(NAME, DESCRIPTION);

    // 绑定事件回调
    runtime->register_event<reshade::addon_event::init>(
        reinterpret_cast<void(*)(void*)>(on_init));
    runtime->register_event<reshade::addon_event::destroy>(
        reinterpret_cast<void(*)(void*)>(on_destroy));
    runtime->register_event<reshade::addon_event::reshade_finish_effects>(
        reinterpret_cast<void(*)(void*)>(on_reshade_finish_effects));

    reshade::log::message(reshade::log::level::info,
        "[GameStream] Addon 注册完成 | %s", NAME);
}

/**
 * @brief ReShade Addon 反初始化
 *
 * 注销 addon，释放所有资源。
 */
extern "C" __declspec(dllexport) void AddonUninit()
{
    using namespace gamestream;

    // 注销 addon
    reshade::unregister_addon();

    reshade::log::message(reshade::log::level::info,
        "[GameStream] Addon 已注销");
}
