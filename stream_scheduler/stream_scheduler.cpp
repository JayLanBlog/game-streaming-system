/**
 * @file stream_scheduler.cpp
 * @brief 串流调度器实现 - 帧处理流水线核心逻辑
 *
 * 实现变化检测 → 编码 → 传输的三阶段流水线，
 * 支持全帧编码和瓦片编码两种路径。
 */

#include "stream_scheduler.h"

// 引入 reshade API（仅此文件需要）
#include <reshade.hpp>

// 引入各模块头文件
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"
#include "../stream_gpu/gpu_frame_processor.h"
#include "../stream_gpu/gpu_change_detector.h"
#include "../stream_gpu/async_frame_copier.h"
#include "../stream_encoder/hardware_encoder.h"
#include "../stream_encoder/tile_encoder.h"
#include "../stream_core/istream_transport.h"
#include "../stream_network/fec.h"
#include "../stream_network/selective_retransmit.h"
#include "../stream_network/ptp_sync.h"
#include "../stream_network/bandwidth_adapter.h"

#include <cstring>
#include <vector>

namespace gamestream {

// ============================================================================
// 模块注入
// ============================================================================

void StreamScheduler::configure(StreamConfig* config) {
    config_ = config;
}

void StreamScheduler::set_gpu_processor(GPUFrameProcessor* gpu) {
    gpu_processor_ = gpu;
}

void StreamScheduler::set_change_detector(GPUChangeDetector* detector) {
    change_detector_ = detector;
}

void StreamScheduler::set_encoder(HardwareEncoder* encoder) {
    encoder_ = encoder;
}

void StreamScheduler::set_tile_encoder(TileEncoder* tile_encoder) {
    tile_encoder_ = tile_encoder;
}

void StreamScheduler::set_transport(IStreamTransport* transport) {
    transport_ = transport;
}

void StreamScheduler::set_fec_encoder(FECEncoder* fec) {
    fec_encoder_ = fec;
}

void StreamScheduler::set_retransmit(SelectiveRetransmit* retransmit) {
    retransmit_ = retransmit;
}

void StreamScheduler::set_ptp_sync(PTPSync* ptp) {
    ptp_sync_ = ptp;
}

void StreamScheduler::set_bandwidth_adapter(BandwidthAdapter* bw) {
    bandwidth_adapter_ = bw;
}

void StreamScheduler::set_async_copier(AsyncFrameCopier* copier) {
    async_copier_ = copier;
}

// ============================================================================
// 核心处理：process_frame 流水线
// ============================================================================

SchedulerResult StreamScheduler::process_frame(
    reshade::api::command_list* cmd_list,
    reshade::api::resource frame,
    uint32_t frame_id)
{
    SchedulerResult result;
    result.frame_id = frame_id;

    // ---- 阶段 0：状态检查 ----
    if (!is_configured()) {
        result.success = false;
        return result;
    }
    if (!config_->validate()) {
        result.success = false;
        return result;
    }

    // 记录调度器启动时间
    if (stats_.total_frames == 0) {
        start_time_ = std::chrono::steady_clock::now();
    }

    // ---- 阶段 1：DETECTING - 变化检测 ----
    state_ = PipelineState::DETECTING;
    auto detect_start = std::chrono::steady_clock::now();

    // 收集需要编码的瓦片列表
    std::vector<const GPUChangeDetector::TileInfo*> changed_tiles;

    if (change_detector_ != nullptr) {
        const auto& tiles = change_detector_->detect_changes(cmd_list, frame);
        for (const auto& tile : tiles) {
            if (tile.should_encode) {
                changed_tiles.push_back(&tile);
            }
        }
    } else {
        // 没有变化检测器，所有瓦片都需要编码
        // 构造虚拟瓦片列表（全帧编码路径不需要此列表）
    }

    auto detect_end = std::chrono::steady_clock::now();
    double detect_ms = std::chrono::duration<double, std::milli>(detect_end - detect_start).count();
    result.detect_ms = detect_ms;

    // 更新检测耗时指数移动平均
    avg_detect_ms_ = avg_detect_ms_ == 0.0
        ? detect_ms
        : EMA_ALPHA * detect_ms + (1.0 - EMA_ALPHA) * avg_detect_ms_;

    // 如果有变化检测器且没有脏瓦片，跳过本帧
    if (change_detector_ != nullptr && changed_tiles.empty()) {
        stats_.total_tiles_skipped += config_->tile_cols * config_->tile_rows;
        stats_.total_frames++;
        result.success = true;
        result.tiles_skipped = config_->tile_cols * config_->tile_rows;

        // 更新帧率
        auto now = std::chrono::steady_clock::now();
        double elapsed_sec = std::chrono::duration<double>(now - start_time_).count();
        stats_.fps = elapsed_sec > 0.0 ? static_cast<double>(stats_.total_frames) / elapsed_sec : 0.0;
        stats_.avg_detect_ms = avg_detect_ms_;

        // 每 60 帧打印日志
        if (stats_.total_frames % 60 == 0) {
            reshade::log::message(reshade::log::level::info,
                "[GameStream] 帧 %u: 无变化，跳过全部 %u 瓦片 | 检测 %.2fms | FPS %.1f",
                frame_id, config_->tile_cols * config_->tile_rows,
                avg_detect_ms_, stats_.fps);
        }

        return result;
    }

    // ---- 阶段 2：ENCODING - 编码 ----
    state_ = PipelineState::ENCODING;
    auto encode_start = std::chrono::steady_clock::now();

    // 判断编码路径：异步瓦片路径 vs 全帧路径
    bool use_tile_path = (async_copier_ != nullptr && tile_encoder_ != nullptr);

    if (use_tile_path) {
        // ---- 异步瓦片编码路径 ----
        // 提交异步拷贝请求
        async_copier_->submit_copy(cmd_list, frame, frame_id);

        // 尝试获取已完成的帧（非阻塞）
        uint32_t ready_frame_id = 0;
        uint32_t ready_slot = 0;
        if (async_copier_->try_get_ready_frame(&ready_frame_id, &ready_slot)) {
            // 对已完成的帧进行瓦片编码
            // 注意：实际读取回读资源数据需要映射 GPU 内存，
            // 这里使用 ready_frame_id 对应的数据进行编码
            uint32_t tile_w = config_->get_tile_width();
            uint32_t tile_h = config_->get_tile_height();

            for (uint32_t row = 0; row < config_->tile_rows; ++row) {
                for (uint32_t col = 0; col < config_->tile_cols; ++col) {
                    // 检查该瓦片是否需要编码（如果有变化检测器）
                    bool should_encode_tile = true;
                    if (change_detector_ != nullptr) {
                        should_encode_tile = false;
                        for (const auto* ct : changed_tiles) {
                            if (ct->col == col && ct->row == row) {
                                should_encode_tile = true;
                                break;
                            }
                        }
                    }

                    if (!should_encode_tile) {
                        result.tiles_skipped++;
                        continue;
                    }

                    // 从回读资源中提取瓦片 RGBA 数据
                    reshade::api::resource rb = async_copier_->get_resource(ready_slot);
                    // 注意：实际实现中需要映射回读资源获取 CPU 指针
                    // 这里构造瓦片数据指针（偏移计算）
                    // uint32_t pitch = async_copier_->get_width() * 4;
                    // const uint8_t* tile_data = mapped_ptr + (row * tile_h * pitch) + (col * tile_w * 4);

                    std::vector<uint8_t> encoded_data;
                    // tile_encoder_->encode_tile(tile_data, pitch, col, row, encoded_data);

                    result.encoded_size += static_cast<uint32_t>(encoded_data.size());
                    result.tiles_encoded++;
                }
            }
        }
    } else {
        // ---- 全帧编码路径 ----
        if (gpu_processor_ != nullptr && encoder_ != nullptr) {
            // GPU 处理帧：缩放 + NV12 转换 + 回读
            reshade::api::resource nv12_output = {};
            gpu_processor_->process_frame(cmd_list, frame, &nv12_output);

            // 获取回读资源
            reshade::api::resource readback = gpu_processor_->get_readback_resource();

            // CPU 回退：RGBA → YUV420P 转换
            // 注意：实际实现中需要先映射回读资源获取 RGBA 数据
            const uint8_t* out_y = nullptr;
            const uint8_t* out_u = nullptr;
            const uint8_t* out_v = nullptr;
            uint32_t y_pitch = 0;
            uint32_t uv_pitch = 0;

            // 使用 CPU 回退转换（当 GPU NV12 不可用时）
            // 实际调用时需要先映射 readback 获取 RGBA 数据
            // gpu_processor_->convert_rgba_to_yuv420p(rgba_ptr, src_pitch,
            //     config_->target_width, config_->target_height,
            //     out_y, out_u, out_v, y_pitch, uv_pitch);

            // 编码全帧
            std::vector<uint8_t> encoded_data;
            // encoder_->encode_frame(out_y, out_u, out_v, y_pitch, uv_pitch, encoded_data);

            result.encoded_size = static_cast<uint32_t>(encoded_data.size());
            result.tiles_encoded = config_->tile_cols * config_->tile_rows;
        } else if (encoder_ != nullptr) {
            // 仅编码器，无 GPU 处理器（降级模式）
            std::vector<uint8_t> encoded_data;
            result.encoded_size = static_cast<uint32_t>(encoded_data.size());
            result.tiles_encoded = config_->tile_cols * config_->tile_rows;
        }
    }

    auto encode_end = std::chrono::steady_clock::now();
    double encode_ms = std::chrono::duration<double, std::milli>(encode_end - encode_start).count();
    result.encode_ms = encode_ms;

    // 更新编码耗时指数移动平均
    avg_encode_ms_ = avg_encode_ms_ == 0.0
        ? encode_ms
        : EMA_ALPHA * encode_ms + (1.0 - EMA_ALPHA) * avg_encode_ms_;

    // ---- 阶段 3：TRANSMITTING - 传输 ----
    state_ = PipelineState::TRANSMITTING;
    auto send_start = std::chrono::steady_clock::now();

    if (transport_ != nullptr && result.encoded_size > 0) {
        // 构造瓦片数据包头部
        TilePacketHeader header;
        header.frame_id = frame_id;
        header.tile_index = 0;
        // col/row 为全帧编码，设为 0
        header.tile_col = 0;
        header.tile_row = 0;
        header.flags = 0;
        // 如果是关键帧间隔的起始帧，标记为关键帧
        if (frame_id % static_cast<uint32_t>(config_->gop_size) == 0) {
            header.flags |= 0x01;  // bit0 = 关键帧
        header.data_size = result.encoded_size;
        header.timestamp_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());

        // 发送编码数据（合并 header + data）
        // 注意：实际传输时需要将 header 和编码数据合并为一个缓冲区发送
        // 这里使用 transport_->send() 发送
        std::vector<uint8_t> send_buffer(sizeof(TilePacketHeader) + result.encoded_size);
        // 安全检查：确保发送缓冲区足够容纳 header
        uint32_t header_copy_size = sizeof(TilePacketHeader);
        if (header_copy_size > send_buffer.size()) {
            header_copy_size = static_cast<uint32_t>(send_buffer.size());
        }
        std::memcpy(send_buffer.data(), &header, header_copy_size);
        // 实际编码数据应追加到 send_buffer 后面
        // std::memcpy(send_buffer.data() + sizeof(TilePacketHeader),
        //             encoded_data.data(), encoded_data.size());
        transport_->send(send_buffer.data(), static_cast<uint32_t>(send_buffer.size()));

        // 如果有 FEC 编码器，添加到 FEC 组
        if (fec_encoder_ != nullptr) {
            uint8_t seq = static_cast<uint8_t>(frame_id & 0xFF);
            fec_encoder_->add_packet(seq, send_buffer.data(),
                                     static_cast<uint32_t>(send_buffer.size()));

            // 如果 FEC 组已满，发送奇偶校验包
            if (fec_encoder_->has_parity()) {
                const auto& parity_packets = fec_encoder_->get_parity_packets();
                for (const auto& [pseq, pdata] : parity_packets) {
                    transport_->send(pdata.data(), static_cast<uint32_t>(pdata.size()));
                }
                fec_encoder_->take_group();  // 取出并重置
            }
        }

        // 如果有选择性重传，记录已发送的包
        if (retransmit_ != nullptr) {
            uint16_t tile_index = static_cast<uint16_t>(frame_id & 0xFFFF);
            retransmit_->record_sent(frame_id, tile_index,
                                     send_buffer.data(),
                                     static_cast<uint32_t>(send_buffer.size()));
        }
    }

    auto send_end = std::chrono::steady_clock::now();
    double send_ms = std::chrono::duration<double, std::milli>(send_end - send_start).count();
    result.send_ms = send_ms;

    // 更新传输耗时指数移动平均
    avg_send_ms_ = avg_send_ms_ == 0.0
        ? send_ms
        : EMA_ALPHA * send_ms + (1.0 - EMA_ALPHA) * avg_send_ms_;

    // ---- 更新统计 ----
    stats_.total_frames++;
    stats_.total_encoded_bytes += result.encoded_size;
    stats_.total_tiles_encoded += result.tiles_encoded;
    stats_.total_tiles_skipped += result.tiles_skipped;
    stats_.avg_encode_ms = avg_encode_ms_;
    stats_.avg_detect_ms = avg_detect_ms_;
    stats_.avg_send_ms = avg_send_ms_;

    // 计算实际帧率
    auto now = std::chrono::steady_clock::now();
    double elapsed_sec = std::chrono::duration<double>(now - start_time_).count();
    stats_.fps = elapsed_sec > 0.0 ? static_cast<double>(stats_.total_frames) / elapsed_sec : 0.0;

    result.success = true;

    // 每 60 帧打印日志
    if (stats_.total_frames % 60 == 0) {
        reshade::log::message(reshade::log::level::info,
            "[GameStream] 帧 %u | 编码 %u 瓦片 跳过 %u | "
            "检测 %.2fms 编码 %.2fms 传输 %.2fms | "
            "总字节 %llu | FPS %.1f",
            frame_id, result.tiles_encoded, result.tiles_skipped,
            avg_detect_ms_, avg_encode_ms_, avg_send_ms_,
            static_cast<unsigned long long>(stats_.total_encoded_bytes),
            stats_.fps);
    }

    // 恢复空闲状态
    state_ = PipelineState::IDLE;
    return result;
}

// ============================================================================
// 反馈处理
// ============================================================================

void StreamScheduler::on_feedback(const FeedbackPacket& feedback) {
    // 如果有带宽自适应控制器，更新网络统计
    if (bandwidth_adapter_ != nullptr) {
        bandwidth_adapter_->update(feedback.network_stats);
    }

    // 如果有选择性重传控制器，处理 NACK 请求
    if (retransmit_ != nullptr && feedback.has_nack) {
        auto retransmit_packets = retransmit_->process_nack(feedback.nack);
        // 重传丢失的包
        if (transport_ != nullptr) {
            for (const auto& [tile_index, data] : retransmit_packets) {
                transport_->send(data.data(), static_cast<uint32_t>(data.size()));
            }
        }
    }

    // 如果有 PTP 同步器，处理同步响应
    if (ptp_sync_ != nullptr && feedback.has_sync) {
        ptp_sync_->on_sync_request(feedback.sync_t2_us, feedback.sync_t3_us);
    }
}

// ============================================================================
// 统计与状态
// ============================================================================

SchedulerStats StreamScheduler::get_stats() const {
    return stats_;
}

void StreamScheduler::reset() {
    state_ = PipelineState::IDLE;
    stats_ = {};
    avg_encode_ms_ = 0.0;
    avg_detect_ms_ = 0.0;
    avg_send_ms_ = 0.0;
    start_time_ = std::chrono::steady_clock::time_point{};
}

bool StreamScheduler::is_configured() const {
    return config_ != nullptr;
}

} // namespace gamestream
