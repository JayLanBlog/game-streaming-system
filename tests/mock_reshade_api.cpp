/**
 * @file mock_reshade_api.cpp
 * @brief Mock ReShade API 实现 - 用 CPU 内存模拟 GPU 纹理操作
 *
 * 使各模块可脱离 ReShade 独立进行单元测试。
 * 所有 GPU 资源操作均用 CPU 内存模拟。
 */

#include "mock_reshade_api.h"
#include <algorithm>

namespace gamestream {
namespace mock {

// ======================== MockDevice ========================

MockResource MockDevice::create_resource(const MockResourceDesc& desc, MockResourceUsage initial_usage) {
    std::lock_guard<std::mutex> lock(mutex_);

    // 分配唯一的资源 ID
    uint64_t id = next_resource_id_.fetch_add(1);

    // 计算行跨度：RGBA 格式每像素 4 字节，NV12 Y 平面每像素 1 字节
    uint32_t row_pitch = 0;
    uint32_t data_size = 0;
    if (desc.format == MockFormat::r8g8b8a8_unorm) {
        row_pitch = desc.width * 4;
        data_size = row_pitch * desc.height;
    } else if (desc.format == MockFormat::nv12) {
        // NV12: Y 平面 + UV 交错平面 (宽高各减半)
        uint32_t y_size = desc.width * desc.height;
        uint32_t uv_size = desc.width * (desc.height / 2);
        data_size = y_size + uv_size;
        row_pitch = desc.width;
    }

    // 创建纹理数据，初始化为零
    MockTextureData tex_data;
    tex_data.desc = desc;
    tex_data.row_pitch = row_pitch;
    tex_data.pixel_data.resize(data_size, 0);

    textures_[id] = std::move(tex_data);
    return id;
}

void MockDevice::destroy_resource(MockResource res) {
    std::lock_guard<std::mutex> lock(mutex_);
    textures_.erase(res);
}

MockFence MockDevice::create_fence(uint64_t initial_value, MockFenceFlags flags) {
    (void)flags;
    uint64_t id = next_fence_id_.fetch_add(1);
    std::lock_guard<std::mutex> lock(mutex_);
    fence_values_[id] = initial_value;
    return id;
}

void MockDevice::destroy_fence(MockFence fence) {
    std::lock_guard<std::mutex> lock(mutex_);
    fence_values_.erase(fence);
}

void MockDevice::signal(MockFence fence, uint64_t value) {
    std::lock_guard<std::mutex> lock(mutex_);
    fence_values_[fence] = value;
}

uint64_t MockDevice::get_completed_fence_value(MockFence fence) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = fence_values_.find(fence);
    if (it != fence_values_.end()) {
        return it->second;
    }
    return 0;
}

void MockDevice::wait(MockFence fence, uint64_t value) {
    // Mock 实现中，wait 是无阻塞的，因为 fence 值已同步设置
    (void)fence;
    (void)value;
}

bool MockDevice::check_capability(MockDeviceCaps cap) const {
    // Mock 设备支持所有能力
    (void)cap;
    return true;
}

MockResourceDesc MockDevice::get_resource_desc(MockResource res) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = textures_.find(res);
    if (it != textures_.end()) {
        return it->second.desc;
    }
    return {};
}

MockResource MockDevice::get_resource_from_view(MockResource view) const {
    // Mock 中 view 和 resource 是同一 ID
    return view;
}

bool MockDevice::map_texture_region(MockResource res, uint32_t subresource,
                                    const MockSubresourceBox* box,
                                    MockMapAccess access,
                                    MockSubresourceData* out_data) {
    (void)subresource;
    (void)access;

    std::lock_guard<std::mutex> lock(mutex_);
    auto it = textures_.find(res);
    if (it == textures_.end() || !out_data) {
        return false;
    }

    MockTextureData& tex = it->second;

    if (box) {
        // 映射指定区域
        uint32_t bpp = (tex.desc.format == MockFormat::r8g8b8a8_unorm) ? 4 : 1;
        uint32_t offset = (box->top * tex.row_pitch) + (box->left * bpp);
        out_data->data = tex.pixel_data.data() + offset;
        out_data->row_pitch = tex.row_pitch;
        out_data->slice_pitch = tex.row_pitch * (box->bottom - box->top);
    } else {
        // 映射整个纹理
        out_data->data = tex.pixel_data.data();
        out_data->row_pitch = tex.row_pitch;
        out_data->slice_pitch = static_cast<uint32_t>(tex.pixel_data.size());
    }

    return true;
}

void MockDevice::unmap_texture_region(MockResource res, uint32_t subresource) {
    // no-op: CPU 内存不需要 unmap
    (void)res;
    (void)subresource;
}

void MockDevice::flush_immediate_command_list() {
    // no-op for mock
}

const MockTextureData* MockDevice::get_texture_data(MockResource res) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = textures_.find(res);
    if (it != textures_.end()) {
        return &it->second;
    }
    return nullptr;
}

void MockDevice::set_texture_data(MockResource res, const std::vector<uint8_t>& data, uint32_t row_pitch) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = textures_.find(res);
    if (it != textures_.end()) {
        it->second.pixel_data = data;
        it->second.row_pitch = row_pitch;
    }
}

// ======================== MockCommandList ========================

void MockCommandList::barrier(MockResource res, MockResourceUsage before, MockResourceUsage after) {
    // Mock 中 barrier 是 no-op
    (void)res;
    (void)before;
    (void)after;
}

void MockCommandList::copy_texture_region(MockResource src, uint32_t src_subresource,
                                          const MockSubresourceBox* src_box,
                                          MockResource dst, uint32_t dst_subresource,
                                          const MockSubresourceBox* dst_box,
                                          MockFilterMode filter) {
    (void)filter;
    (void)src_subresource;
    (void)dst_subresource;

    if (!device_) return;

    // 获取源纹理数据
    const MockTextureData* src_tex = device_->get_texture_data(src);
    if (!src_tex) return;

    // 获取目标纹理数据
    const MockTextureData* dst_tex = device_->get_texture_data(dst);
    if (!dst_tex) return;

    // 确定源区域参数
    uint32_t src_left   = src_box ? src_box->left : 0;
    uint32_t src_top    = src_box ? src_box->top : 0;
    uint32_t src_right  = src_box ? src_box->right : src_tex->desc.width;
    uint32_t src_bottom = src_box ? src_box->bottom : src_tex->desc.height;

    // 确定目标区域参数
    uint32_t dst_left   = dst_box ? dst_box->left : 0;
    uint32_t dst_top    = dst_box ? dst_box->top : 0;
    uint32_t dst_right  = dst_box ? dst_box->right : dst_tex->desc.width;
    uint32_t dst_bottom = dst_box ? dst_box->bottom : dst_tex->desc.height;

    // 计算拷贝区域尺寸
    uint32_t copy_width  = std::min(src_right - src_left, dst_right - dst_left);
    uint32_t copy_height = std::min(src_bottom - src_top, dst_bottom - dst_top);

    // 每像素字节数
    uint32_t bpp = (src_tex->desc.format == MockFormat::r8g8b8a8_unorm) ? 4 : 1;

    // 执行逐行 CPU 内存拷贝（支持缩放/区域拷贝）
    std::vector<uint8_t> dst_data = dst_tex->pixel_data;
    for (uint32_t y = 0; y < copy_height; y++) {
        uint32_t src_offset = (src_top + y) * src_tex->row_pitch + src_left * bpp;
        uint32_t dst_offset = (dst_top + y) * dst_tex->row_pitch + dst_left * bpp;
        uint32_t line_bytes = copy_width * bpp;

        if (src_offset + line_bytes <= src_tex->pixel_data.size() &&
            dst_offset + line_bytes <= dst_data.size()) {
            std::memcpy(dst_data.data() + dst_offset,
                        src_tex->pixel_data.data() + src_offset,
                        line_bytes);
        }
    }

    // 写回目标纹理数据
    device_->set_texture_data(dst, dst_data, dst_tex->row_pitch);
}

} // namespace mock
} // namespace gamestream
