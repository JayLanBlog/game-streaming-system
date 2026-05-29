/**
 * @file async_frame_copier.cpp
 * @brief 异步帧拷贝器实现 - 多缓冲 GPU→CPU 异步回读
 *
 * 实现流程：
 * 1. init()            - 为每个槽位创建回读资源和同步栅栏
 * 2. submit_copy()     - barrier + 拷贝 + flush + signal fence
 * 3. try_get_ready_frame() - 非阻塞检查 fence 是否已完成
 * 4. destroy()         - 释放所有资源和栅栏
 */

#include "async_frame_copier.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#include <reshade.hpp>

namespace gamestream {

// ============================================================================
// 构造 / 析构
// ============================================================================

AsyncFrameCopier::AsyncFrameCopier() = default;

AsyncFrameCopier::~AsyncFrameCopier()
{
    destroy();
}

// ============================================================================
// 初始化
// ============================================================================

bool AsyncFrameCopier::init(reshade::api::device* device,
                             uint32_t width, uint32_t height,
                             reshade::api::format fmt)
{
    if (!device || width == 0 || height == 0) {
        return false;
    }

    destroy();

    device_ = device;
    width_  = width;
    height_ = height;
    format_ = fmt;

    // ---- 为每个缓冲槽位创建回读资源和同步栅栏 ----
    for (int i = 0; i < BUFFER_COUNT; ++i) {
        // 创建回读资源（CPU 可读）
        reshade::api::resource_desc desc;
        desc.type    = reshade::api::resource_type::texture_2d;
        desc.width   = width;
        desc.height  = height;
        desc.depth   = 1;
        desc.layers  = 1;
        desc.levels  = 1;
        desc.format  = fmt;
        desc.usage   = reshade::api::resource_usage::copy_dest;
        desc.flags   = reshade::api::resource_flags::none;

        if (!device->create_resource(desc, nullptr, reshade::api::resource_usage::cpu_read,
                                     &slots_[i].readback_resource)) {
            // 创建失败，清理已创建的资源
            for (int j = 0; j < i; ++j) {
                if (slots_[j].readback_resource.handle != 0) {
                    device->destroy_resource(slots_[j].readback_resource);
                }
                if (slots_[j].copy_fence) {
                    device->destroy_fence(slots_[j].copy_fence);
                }
            }
            device_ = nullptr;
            return false;
        }

        // 创建同步栅栏
        slots_[i].copy_fence = device->create_fence(0);
        if (!slots_[i].copy_fence) {
            // 栅栏创建失败，清理
            device->destroy_resource(slots_[i].readback_resource);
            for (int j = 0; j < i; ++j) {
                if (slots_[j].readback_resource.handle != 0) {
                    device->destroy_resource(slots_[j].readback_resource);
                }
                if (slots_[j].copy_fence) {
                    device->destroy_fence(slots_[j].copy_fence);
                }
            }
            slots_[i].readback_resource = {};
            device_ = nullptr;
            return false;
        }

        // 初始化槽位状态
        slots_[i].fence_value = 0;
        slots_[i].frame_id    = 0;
        slots_[i].in_use      = false;
        slots_[i].data_ready  = false;
    }

    write_idx_ = 0;
    read_idx_  = 0;

    initialized_ = true;
    return true;
}

// ============================================================================
// 释放资源
// ============================================================================

void AsyncFrameCopier::destroy()
{
    if (device_) {
        for (int i = 0; i < BUFFER_COUNT; ++i) {
            if (slots_[i].readback_resource.handle != 0) {
                device_->destroy_resource(slots_[i].readback_resource);
                slots_[i].readback_resource = {};
            }
            if (slots_[i].copy_fence) {
                device_->destroy_fence(slots_[i].copy_fence);
                slots_[i].copy_fence = nullptr;
            }
            slots_[i].fence_value = 0;
            slots_[i].frame_id    = 0;
            slots_[i].in_use      = false;
            slots_[i].data_ready  = false;
        }
    }

    device_      = nullptr;
    width_       = 0;
    height_      = 0;
    write_idx_   = 0;
    read_idx_    = 0;
    initialized_ = false;
}

// ============================================================================
// 提交拷贝
// ============================================================================

void AsyncFrameCopier::submit_copy(reshade::api::command_list* cmd_list,
                                    reshade::api::resource source,
                                    uint32_t frame_id)
{
    if (!initialized_ || !cmd_list || source.handle == 0) {
        return;
    }

    FrameSlot& slot = slots_[write_idx_];

    // ---- 步骤 1: barrier - 将源资源转为拷贝源状态 ----
    reshade::api::resource_barrier barrier;
    barrier.resource     = source;
    barrier.state_before = reshade::api::resource_usage::render_target;
    barrier.state_after  = reshade::api::resource_usage::copy_source;
    cmd_list->barrier(1, &barrier);

    // ---- 步骤 2: 拷贝源纹理到当前写入槽位的回读资源 ----
    reshade::api::texture_copy_info copy_info;
    copy_info.src_resource = source;
    copy_info.src_box      = { 0, 0, 0, width_, height_, 1 };
    copy_info.dst_resource = slot.readback_resource;
    copy_info.dst_x        = 0;
    copy_info.dst_y        = 0;
    copy_info.dst_z        = 0;
    cmd_list->copy_texture_region(copy_info);

    // ---- 步骤 3: 提交命令 ----
    cmd_list->flush();

    // ---- 步骤 4: 递增栅栏值并 signal ----
    ++slot.fence_value;
    slot.frame_id   = frame_id;
    slot.in_use     = true;
    slot.data_ready = false;

    cmd_list->signal_fence(slot.copy_fence, slot.fence_value);

    // ---- 步骤 5: 轮换写入槽位 ----
    write_idx_ = (write_idx_ + 1) % BUFFER_COUNT;
}

// ============================================================================
// 尝试获取已完成的帧
// ============================================================================

bool AsyncFrameCopier::try_get_ready_frame(uint32_t* out_frame_id,
                                            uint32_t* out_slot_index)
{
    if (!initialized_) {
        return false;
    }

    // 从读取槽位开始检查
    for (int i = 0; i < BUFFER_COUNT; ++i) {
        uint32_t idx = (read_idx_ + i) % BUFFER_COUNT;
        FrameSlot& slot = slots_[idx];

        // 跳过未使用的槽位
        if (!slot.in_use) {
            continue;
        }

        // 跳过已标记为就绪的槽位（避免重复返回）
        if (slot.data_ready) {
            continue;
        }

        // 检查 GPU 栅栏是否已完成
        uint64_t completed_value = device_->get_completed_fence_value(slot.copy_fence);
        if (completed_value >= slot.fence_value) {
            // GPU 已完成拷贝，数据就绪
            slot.data_ready = true;

            if (out_frame_id) {
                *out_frame_id = slot.frame_id;
            }
            if (out_slot_index) {
                *out_slot_index = static_cast<uint32_t>(idx);
            }

            // 更新读取槽位
            read_idx_ = (idx + 1) % BUFFER_COUNT;

            return true;
        }
    }

    return false;
}

// ============================================================================
// 获取资源
// ============================================================================

reshade::api::resource AsyncFrameCopier::get_resource(uint32_t slot_index) const
{
    if (slot_index >= static_cast<uint32_t>(BUFFER_COUNT)) {
        return {};
    }
    return slots_[slot_index].readback_resource;
}

} // namespace gamestream
