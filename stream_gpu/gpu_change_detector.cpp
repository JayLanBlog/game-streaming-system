/**
 * @file gpu_change_detector.cpp
 * @brief GPU 变化检测器实现 - 基于瓦片的帧间变化检测
 *
 * 实现流程：
 * 1. init()          - 创建前一帧 GPU 资源和回读资源
 * 2. detect_changes() - 首帧标记全部变化，后续帧 CPU 采样比较
 * 3. compute_tile_change_ratio() - 每 4 像素采样，使用指数移动平均平滑
 */

#include "gpu_change_detector.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#include <reshade.hpp>

#include <cstring>
#include <cmath>
#include <algorithm>

namespace gamestream {

// ============================================================================
// 常量定义
// ============================================================================

/// 像素差异阈值（RGB 各通道差值之和超过此值视为变化）
static constexpr int DIFF_THRESHOLD = 15;

/// 指数移动平均系数 (0.0 ~ 1.0)，越大越倾向新值
static constexpr float EMA_ALPHA = 0.3f;

/// CPU 采样步长（每隔 N 个像素采样一次）
static constexpr uint32_t SAMPLE_STEP = 4;

// ============================================================================
// 构造 / 析构
// ============================================================================

GPUChangeDetector::GPUChangeDetector() = default;

GPUChangeDetector::~GPUChangeDetector()
{
    destroy();
}

// ============================================================================
// 初始化
// ============================================================================

bool GPUChangeDetector::init(reshade::api::device* device,
                              uint32_t width, uint32_t height,
                              uint32_t tile_cols, uint32_t tile_rows)
{
    if (!device || width == 0 || height == 0 || tile_cols == 0 || tile_rows == 0) {
        return false;
    }

    destroy();

    device_    = device;
    width_     = width;
    height_    = height;
    tile_cols_ = tile_cols;
    tile_rows_ = tile_rows;
    tile_width_  = width / tile_cols;
    tile_height_ = height / tile_rows;

    // 确保瓦片尺寸为偶数
    tile_width_  = (tile_width_ / 2) * 2;
    tile_height_ = (tile_height_ / 2) * 2;
    // 最小尺寸保护
    tile_width_  = std::max(tile_width_, 2u);
    tile_height_ = std::max(tile_height_, 2u);

    // ---- 创建前一帧 GPU 资源 (RGBA8, GPU 专用) ----
    reshade::api::resource_desc frame_desc;
    frame_desc.type    = reshade::api::resource_type::texture_2d;
    frame_desc.width   = width;
    frame_desc.height  = height;
    frame_desc.depth   = 1;
    frame_desc.layers  = 1;
    frame_desc.levels  = 1;
    frame_desc.format  = reshade::api::format::r8g8b8a8_unorm;
    frame_desc.usage   = reshade::api::resource_usage::copy_dest |
                         reshade::api::resource_usage::copy_source;
    frame_desc.flags   = reshade::api::resource_flags::none;

    if (!device->create_resource(frame_desc, nullptr, reshade::api::resource_usage::gpu_only, &prev_frame_resource_)) {
        destroy();
        return false;
    }

    // ---- 创建回读资源 (CPU 可读) ----
    reshade::api::resource_desc readback_desc;
    readback_desc.type    = reshade::api::resource_type::texture_2d;
    readback_desc.width   = width;
    readback_desc.height  = height;
    readback_desc.depth   = 1;
    readback_desc.layers  = 1;
    readback_desc.levels  = 1;
    readback_desc.format  = reshade::api::format::r8g8b8a8_unorm;
    readback_desc.usage   = reshade::api::resource_usage::copy_dest;
    readback_desc.flags   = reshade::api::resource_flags::none;

    if (!device->create_resource(readback_desc, nullptr, reshade::api::resource_usage::cpu_read, &readback_resource_)) {
        destroy();
        return false;
    }

    // 预分配 CPU 缓存（RGBA 格式，每像素 4 字节）
    uint32_t frame_size = width * height * 4;
    prev_frame_data_.resize(frame_size);
    current_frame_data_.resize(frame_size);

    // 初始化变化比率数组和结果列表
    uint32_t total = tile_cols * tile_rows;
    tile_change_ratios_.resize(total, 0.0f);
    changed_tiles_.resize(total);

    // 初始化瓦片信息
    for (uint32_t row = 0; row < tile_rows; ++row) {
        for (uint32_t col = 0; col < tile_cols; ++col) {
            uint32_t idx = row * tile_cols + col;
            changed_tiles_[idx].index = idx;
            changed_tiles_[idx].col   = col;
            changed_tiles_[idx].row   = row;
            changed_tiles_[idx].change_ratio  = 0.0f;
            changed_tiles_[idx].should_encode = true;
        }
    }

    // GPU 变化检测当前不可用，预留接口
    gpu_detect_available_ = false;
    has_prev_frame_       = false;

    initialized_ = true;
    return true;
}

// ============================================================================
// 释放资源
// ============================================================================

void GPUChangeDetector::destroy()
{
    if (device_) {
        if (prev_frame_resource_.handle != 0) {
            device_->destroy_resource(prev_frame_resource_);
            prev_frame_resource_ = {};
        }
        if (readback_resource_.handle != 0) {
            device_->destroy_resource(readback_resource_);
            readback_resource_ = {};
        }
    }

    prev_frame_data_.clear();
    prev_frame_data_.shrink_to_fit();
    current_frame_data_.clear();
    current_frame_data_.shrink_to_fit();
    tile_change_ratios_.clear();
    changed_tiles_.clear();

    device_              = nullptr;
    has_prev_frame_      = false;
    gpu_detect_available_ = false;
    initialized_         = false;
}

// ============================================================================
// 变化检测
// ============================================================================

const std::vector<GPUChangeDetector::TileInfo>& GPUChangeDetector::detect_changes(
    reshade::api::command_list* cmd_list,
    reshade::api::resource current_frame)
{
    if (!initialized_ || !cmd_list || current_frame.handle == 0) {
        return changed_tiles_;
    }

    uint32_t total_tiles = tile_cols_ * tile_rows_;

    // ---- 首帧处理：标记所有瓦片为 changed ----
    if (!has_prev_frame_) {
        // 将当前帧拷贝到 prev_frame_resource_ 保存
        reshade::api::resource_barrier barrier;
        barrier.resource     = current_frame;
        barrier.state_before = reshade::api::resource_usage::render_target;
        barrier.state_after  = reshade::api::resource_usage::copy_source;
        cmd_list->barrier(1, &barrier);

        reshade::api::texture_copy_info copy_info;
        copy_info.src_resource = current_frame;
        copy_info.src_box      = { 0, 0, 0, width_, height_, 1 };
        copy_info.dst_resource = prev_frame_resource_;
        copy_info.dst_x        = 0;
        copy_info.dst_y        = 0;
        copy_info.dst_z        = 0;
        cmd_list->copy_texture_region(copy_info);

        // 同时拷贝到回读资源以获取 CPU 数据
        reshade::api::texture_copy_info rb_copy;
        rb_copy.src_resource = current_frame;
        rb_copy.src_box      = { 0, 0, 0, width_, height_, 1 };
        rb_copy.dst_resource = readback_resource_;
        rb_copy.dst_x        = 0;
        rb_copy.dst_y        = 0;
        rb_copy.dst_z        = 0;
        cmd_list->copy_texture_region(rb_copy);

        // 提交命令并等待 GPU 完成
        cmd_list->flush();

        // 映射回读资源，读取数据到 prev_frame_data_
        reshade::api::subresource_data mapped;
        if (device_->map_resource(readback_resource_, 0, reshade::api::map_access::read_only, &mapped)) {
            uint32_t row_pitch = static_cast<uint32_t>(mapped.row_pitch);
            // 安全检查：确保源行跨度不小于目标行宽度，防止读取越界
            uint32_t copy_bytes = (row_pitch >= width_ * 4) ? width_ * 4 : row_pitch;
            for (uint32_t row = 0; row < height_; ++row) {
                const uint8_t* src = static_cast<const uint8_t*>(mapped.data) + row * row_pitch;
                // 安全检查：确保目标偏移不超出 prev_frame_data_ 缓冲区范围
                uint32_t dst_offset = row * width_ * 4;
                uint32_t dst_remaining = static_cast<uint32_t>(prev_frame_data_.size()) - dst_offset;
                uint32_t safe_copy = (copy_bytes <= dst_remaining) ? copy_bytes : dst_remaining;
                std::memcpy(prev_frame_data_.data() + dst_offset, src, safe_copy);
            }
            device_->unmap_resource(readback_resource_, 0);
        }

        // 首帧：所有瓦片标记为需要编码
        for (uint32_t i = 0; i < total_tiles; ++i) {
            changed_tiles_[i].change_ratio  = 1.0f;
            changed_tiles_[i].should_encode = true;
            tile_change_ratios_[i] = 1.0f;
        }

        has_prev_frame_ = true;
        return changed_tiles_;
    }

    // ---- 后续帧处理：CPU 采样比较 ----

    // 步骤 1: 将当前帧拷贝到回读资源
    reshade::api::resource_barrier barrier;
    barrier.resource     = current_frame;
    barrier.state_before = reshade::api::resource_usage::render_target;
    barrier.state_after  = reshade::api::resource_usage::copy_source;
    cmd_list->barrier(1, &barrier);

    reshade::api::texture_copy_info copy_info;
    copy_info.src_resource = current_frame;
    copy_info.src_box      = { 0, 0, 0, width_, height_, 1 };
    copy_info.dst_resource = readback_resource_;
    copy_info.dst_x        = 0;
    copy_info.dst_y        = 0;
    copy_info.dst_z        = 0;
    cmd_list->copy_texture_region(copy_info);

    // 提交并等待 GPU 完成
    cmd_list->flush();

    // 步骤 2: 映射回读资源，读取当前帧数据
    reshade::api::subresource_data mapped;
    if (!device_->map_resource(readback_resource_, 0, reshade::api::map_access::read_only, &mapped)) {
        return changed_tiles_;
    }

    uint32_t row_pitch = static_cast<uint32_t>(mapped.row_pitch);
    // 安全检查：确保源行跨度不小于目标行宽度，防止读取越界
    uint32_t copy_bytes = (row_pitch >= width_ * 4) ? width_ * 4 : row_pitch;
    for (uint32_t row = 0; row < height_; ++row) {
        const uint8_t* src = static_cast<const uint8_t*>(mapped.data) + row * row_pitch;
        // 安全检查：确保目标偏移不超出 current_frame_data_ 缓冲区范围
        uint32_t dst_offset = row * width_ * 4;
        uint32_t dst_remaining = static_cast<uint32_t>(current_frame_data_.size()) - dst_offset;
        uint32_t safe_copy = (copy_bytes <= dst_remaining) ? copy_bytes : dst_remaining;
        std::memcpy(current_frame_data_.data() + dst_offset, src, safe_copy);
    }
    device_->unmap_resource(readback_resource_, 0);

    // 步骤 3: 逐瓦片计算变化比率
    for (uint32_t i = 0; i < total_tiles; ++i) {
        float ratio = compute_tile_change_ratio(i);

        // 使用指数移动平均平滑变化比率
        tile_change_ratios_[i] = EMA_ALPHA * ratio + (1.0f - EMA_ALPHA) * tile_change_ratios_[i];

        changed_tiles_[i].change_ratio = tile_change_ratios_[i];

        // 根据阈值决定是否需要编码
        if (tile_change_ratios_[i] < skip_threshold_) {
            // 变化极小，跳过编码
            changed_tiles_[i].should_encode = false;
        } else {
            changed_tiles_[i].should_encode = true;
        }
    }

    // 步骤 4: 更新 prev_frame_data_ 和 prev_frame_resource_
    std::swap(prev_frame_data_, current_frame_data_);

    // 将当前帧保存到 prev_frame_resource_（供下一帧比较）
    reshade::api::resource_barrier src_barrier;
    src_barrier.resource     = current_frame;
    src_barrier.state_before = reshade::api::resource_usage::copy_source;
    src_barrier.state_after  = reshade::api::resource_usage::copy_source;
    cmd_list->barrier(1, &src_barrier);

    reshade::api::texture_copy_info prev_copy;
    prev_copy.src_resource = current_frame;
    prev_copy.src_box      = { 0, 0, 0, width_, height_, 1 };
    prev_copy.dst_resource = prev_frame_resource_;
    prev_copy.dst_x        = 0;
    prev_copy.dst_y        = 0;
    prev_copy.dst_z        = 0;
    cmd_list->copy_texture_region(prev_copy);

    return changed_tiles_;
}

// ============================================================================
// 计算单个瓦片变化比率
// ============================================================================

float GPUChangeDetector::compute_tile_change_ratio(uint32_t tile_index)
{
    uint32_t col = tile_index % tile_cols_;
    uint32_t row = tile_index / tile_cols_;

    // 瓦片在帧中的像素范围
    uint32_t x_start = col * tile_width_;
    uint32_t y_start = row * tile_height_;
    uint32_t x_end   = std::min(x_start + tile_width_, width_);
    uint32_t y_end   = std::min(y_start + tile_height_, height_);

    uint32_t sampled_count = 0;   // 采样像素总数
    uint32_t changed_count = 0;   // 变化像素数

    // 每隔 SAMPLE_STEP 个像素采样
    for (uint32_t y = y_start; y < y_end; y += SAMPLE_STEP) {
        for (uint32_t x = x_start; x < x_end; x += SAMPLE_STEP) {
            uint32_t offset = (y * width_ + x) * 4;

            const uint8_t* prev_pixel = prev_frame_data_.data() + offset;
            const uint8_t* curr_pixel = current_frame_data_.data() + offset;

            // 计算各通道差值绝对值之和
            int diff_r = std::abs(static_cast<int>(curr_pixel[0]) - static_cast<int>(prev_pixel[0]));
            int diff_g = std::abs(static_cast<int>(curr_pixel[1]) - static_cast<int>(prev_pixel[1]));
            int diff_b = std::abs(static_cast<int>(curr_pixel[2]) - static_cast<int>(prev_pixel[2]));

            int total_diff = diff_r + diff_g + diff_b;

            if (total_diff > DIFF_THRESHOLD) {
                ++changed_count;
            }

            ++sampled_count;
        }
    }

    if (sampled_count == 0) {
        return 0.0f;
    }

    return static_cast<float>(changed_count) / static_cast<float>(sampled_count);
}

// ============================================================================
// 阈值设置
// ============================================================================

void GPUChangeDetector::set_skip_threshold(float t)
{
    skip_threshold_ = std::clamp(t, 0.0f, 1.0f);
}

void GPUChangeDetector::set_low_quality_threshold(float t)
{
    low_quality_threshold_ = std::clamp(t, 0.0f, 1.0f);
}

bool GPUChangeDetector::is_gpu_detect_available() const
{
    return gpu_detect_available_;
}

} // namespace gamestream
