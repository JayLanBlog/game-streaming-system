/**
 * @file gpu_frame_processor.cpp
 * @brief GPU 帧处理器实现 - 帧缩放、NV12 转换与回读
 *
 * 实现流程：
 * 1. init()   - 创建缩放目标纹理、NV12 纹理和回读资源
 * 2. process_frame() - barrier → 缩放拷贝 → NV12 转换 → 回读
 * 3. convert_rgba_to_yuv420p() - CPU BT.601 色彩空间转换回退
 */

#include "gpu_frame_processor.h"
#include "../stream_core/stream_config.h"
#include "../stream_core/stream_types.h"

#include <reshade.hpp>

#include <cstring>
#include <algorithm>

namespace gamestream {

// ============================================================================
// 构造 / 析构
// ============================================================================

GPUFrameProcessor::GPUFrameProcessor() = default;

GPUFrameProcessor::~GPUFrameProcessor()
{
    destroy();
}

// ============================================================================
// 初始化
// ============================================================================

bool GPUFrameProcessor::init(reshade::api::device* device,
                              uint32_t src_w, uint32_t src_h,
                              uint32_t dst_w, uint32_t dst_h)
{
    if (!device || src_w == 0 || src_h == 0 || dst_w == 0 || dst_h == 0) {
        return false;
    }

    // 如果已初始化，先释放旧资源
    destroy();

    device_     = device;
    src_width_  = src_w;
    src_height_ = src_h;
    dst_width_  = dst_w;
    dst_height_ = dst_h;

    // ---- 创建缩放目标纹理 (RGBA8 UNORM, GPU 专用) ----
    reshade::api::resource_desc scaled_desc;
    scaled_desc.type         = reshade::api::resource_type::texture_2d;
    scaled_desc.width        = dst_w;
    scaled_desc.height       = dst_h;
    scaled_desc.depth        = 1;
    scaled_desc.layers       = 1;
    scaled_desc.levels       = 1;
    scaled_desc.format       = reshade::api::format::r8g8b8a8_unorm;
    scaled_desc.usage        = reshade::api::resource_usage::copy_dest |
                               reshade::api::resource_usage::render_target;
    scaled_desc.flags        = reshade::api::resource_flags::none;

    if (!device->create_resource(scaled_desc, nullptr, reshade::api::resource_usage::gpu_only, &scaled_resource_)) {
        destroy();
        return false;
    }

    // ---- 创建 NV12 纹理 (GPU 专用，用于后续 GPU NV12 CS 转换) ----
    // NV12 格式在 Reshade 中没有直接对应，使用 R8 UNORM 作为 Y 平面占位
    // 实际 NV12 转换当前使用 CPU 回退，此资源预留
    reshade::api::resource_desc nv12_desc;
    nv12_desc.type    = reshade::api::resource_type::texture_2d;
    nv12_desc.width   = dst_w;
    nv12_desc.height  = dst_h * 3 / 2;  // NV12: Y 全分辨率 + UV 半分辨率
    nv12_desc.depth   = 1;
    nv12_desc.layers  = 1;
    nv12_desc.levels  = 1;
    nv12_desc.format  = reshade::api::format::r8_unorm;
    nv12_desc.usage   = reshade::api::resource_usage::copy_dest |
                        reshade::api::resource_usage::shader_resource;
    nv12_desc.flags   = reshade::api::resource_flags::none;

    if (!device->create_resource(nv12_desc, nullptr, reshade::api::resource_usage::gpu_only, &nv12_resource_)) {
        destroy();
        return false;
    }

    // ---- 创建回读资源 (CPU 可读) ----
    reshade::api::resource_desc readback_desc;
    readback_desc.type    = reshade::api::resource_type::texture_2d;
    readback_desc.width   = dst_w;
    readback_desc.height  = dst_h;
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

    // ---- 预分配 YUV420P CPU 转换缓冲区 ----
    // Y 平面: w * h，U 平面: (w/2) * (h/2)，V 平面: (w/2) * (h/2)
    uint32_t y_size  = dst_w * dst_h;
    uint32_t uv_size = (dst_w / 2) * (dst_h / 2);
    yuv420p_buffer_.resize(y_size + uv_size * 2);

    // ---- 检查 GPU NV12 CS 可用性（当前预留，默认不可用）----
    gpu_nv12_available_ = false;

    initialized_ = true;
    return true;
}

// ============================================================================
// 释放资源
// ============================================================================

void GPUFrameProcessor::destroy()
{
    if (device_) {
        if (scaled_resource_.handle != 0) {
            device_->destroy_resource(scaled_resource_);
            scaled_resource_ = {};
        }
        if (nv12_resource_.handle != 0) {
            device_->destroy_resource(nv12_resource_);
            nv12_resource_ = {};
        }
        if (readback_resource_.handle != 0) {
            device_->destroy_resource(readback_resource_);
            readback_resource_ = {};
        }
    }

    yuv420p_buffer_.clear();
    yuv420p_buffer_.shrink_to_fit();

    device_             = nullptr;
    gpu_nv12_available_ = false;
    initialized_        = false;
}

// ============================================================================
// 帧处理
// ============================================================================

bool GPUFrameProcessor::process_frame(reshade::api::command_list* cmd_list,
                                      reshade::api::resource source,
                                      reshade::api::resource* nv12_output)
{
    if (!initialized_ || !cmd_list || source.handle == 0) {
        return false;
    }

    // ---- 步骤 1: barrier - 将源资源转为拷贝源状态 ----
    reshade::api::resource_barrier barrier;
    barrier.resource = source;
    barrier.state_before = reshade::api::resource_usage::render_target;
    barrier.state_after  = reshade::api::resource_usage::copy_source;
    cmd_list->barrier(1, &barrier);

    // ---- 步骤 2: 缩放拷贝 - 将源纹理拷贝到目标尺寸的 scaled_resource_ ----
    // 使用 copy_texture_region 进行缩放（需要设备支持 blit 能力）
    reshade::api::texture_copy_info copy_info;
    copy_info.src_resource  = source;
    copy_info.src_box       = { 0, 0, 0, src_width_, src_height_, 1 };
    copy_info.dst_resource  = scaled_resource_;
    copy_info.dst_x         = 0;
    copy_info.dst_y         = 0;
    copy_info.dst_z         = 0;
    cmd_list->copy_texture_region(copy_info);

    // ---- 步骤 3: NV12 转换 ----
    if (gpu_nv12_available_) {
        // 预留 GPU Compute Shader NV12 转换接口
        // TODO: 创建 CS pipeline，dispatch NV12 转换
        // 当前回退到 CPU 转换
    }

    // ---- 步骤 4: 将 scaled_resource_ 拷贝到回读资源 ----
    reshade::api::resource_barrier rb_barrier;
    rb_barrier.resource      = scaled_resource_;
    rb_barrier.state_before  = reshade::api::resource_usage::copy_dest;
    rb_barrier.state_after   = reshade::api::resource_usage::copy_source;
    cmd_list->barrier(1, &rb_barrier);

    reshade::api::texture_copy_info readback_copy;
    readback_copy.src_resource = scaled_resource_;
    readback_copy.src_box      = { 0, 0, 0, dst_width_, dst_height_, 1 };
    readback_copy.dst_resource = readback_resource_;
    readback_copy.dst_x        = 0;
    readback_copy.dst_y        = 0;
    readback_copy.dst_z        = 0;
    cmd_list->copy_texture_region(readback_copy);

    // 提交输出 NV12 资源（当前为预留）
    if (nv12_output) {
        *nv12_output = nv12_resource_;
    }

    return true;
}

// ============================================================================
// CPU RGBA → YUV420P 转换 (BT.601)
// ============================================================================

const uint8_t* GPUFrameProcessor::convert_rgba_to_yuv420p(
    const uint8_t* rgba, uint32_t pitch, uint32_t w, uint32_t h,
    const uint8_t*& out_y, const uint8_t*& out_u, const uint8_t*& out_v,
    uint32_t& y_pitch, uint32_t& uv_pitch)
{
    // 确保缓冲区大小足够
    uint32_t y_size  = w * h;
    uint32_t uv_size = (w / 2) * (h / 2);
    uint32_t total   = y_size + uv_size * 2;
    if (yuv420p_buffer_.size() < total) {
        yuv420p_buffer_.resize(total);
    }

    uint8_t* y_ptr  = yuv420p_buffer_.data();
    uint8_t* u_ptr  = y_ptr + y_size;
    uint8_t* v_ptr  = u_ptr + uv_size;

    y_pitch  = w;
    uv_pitch = w / 2;

    // BT.601 色彩空间转换系数
    // Y  =  0.299R + 0.587G + 0.114B
    // Cb = -0.169R - 0.331G + 0.500B + 128
    // Cr =  0.500R - 0.419G - 0.081B + 128

    for (uint32_t row = 0; row < h; ++row) {
        const uint8_t* src_row = rgba + row * pitch;

        for (uint32_t col = 0; col < w; ++col) {
            float r = static_cast<float>(src_row[col * 4 + 0]);
            float g = static_cast<float>(src_row[col * 4 + 1]);
            float b = static_cast<float>(src_row[col * 4 + 2]);

            // 计算 Y 值
            float y_val = 0.299f * r + 0.587f * g + 0.114f * b;
            y_ptr[row * w + col] = static_cast<uint8_t>(
                std::clamp(y_val, 0.0f, 255.0f));
        }
    }

    // U/V 平面 2x2 降采样
    uint32_t uv_w = w / 2;
    uint32_t uv_h = h / 2;

    for (uint32_t uv_row = 0; uv_row < uv_h; ++uv_row) {
        for (uint32_t uv_col = 0; uv_col < uv_w; ++uv_col) {
            // 对应 2x2 像素块
            uint32_t px = uv_col * 2;
            uint32_t py = uv_row * 2;

            float cb_sum = 0.0f;
            float cr_sum = 0.0f;

            for (uint32_t dy = 0; dy < 2 && (py + dy) < h; ++dy) {
                for (uint32_t dx = 0; dx < 2 && (px + dx) < w; ++dx) {
                    const uint8_t* pixel = rgba + (py + dy) * pitch + (px + dx) * 4;
                    float r = static_cast<float>(pixel[0]);
                    float g = static_cast<float>(pixel[1]);
                    float b = static_cast<float>(pixel[2]);

                    // BT.601 Cb (U)
                    cb_sum += -0.168736f * r - 0.331264f * g + 0.5f * b;
                    // BT.601 Cr (V)
                    cr_sum +=  0.5f * r - 0.418688f * g - 0.081312f * b;
                }
            }

            // 取 4 个像素的平均值并偏移 128
            u_ptr[uv_row * uv_w + uv_col] = static_cast<uint8_t>(
                std::clamp(cb_sum / 4.0f + 128.0f, 0.0f, 255.0f));
            v_ptr[uv_row * uv_w + uv_col] = static_cast<uint8_t>(
                std::clamp(cr_sum / 4.0f + 128.0f, 0.0f, 255.0f));
        }
    }

    out_y = y_ptr;
    out_u = u_ptr;
    out_v = v_ptr;

    return yuv420p_buffer_.data();
}

// ============================================================================
// 查询方法
// ============================================================================

reshade::api::resource GPUFrameProcessor::get_readback_resource() const
{
    return readback_resource_;
}

bool GPUFrameProcessor::is_gpu_nv12_available() const
{
    return gpu_nv12_available_;
}

} // namespace gamestream
