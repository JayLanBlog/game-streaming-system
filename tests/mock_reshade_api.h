#pragma once
#include <cstdint>
#include <cstring>
#include <vector>
#include <memory>
#include <atomic>
#include <unordered_map>
#include <mutex>

namespace gamestream {
namespace mock {

// 模拟资源类型
using MockResource = uint64_t;
using MockFence = uint64_t;

// 模拟格式
enum class MockFormat {
    r8g8b8a8_unorm = 28,
    nv12 = 103
};

// 模拟资源用途
enum class MockResourceUsage {
    render_target = 1,
    shader_resource = 2,
    copy_source = 4,
    copy_dest = 8,
    unordered_access = 16
};

// 模拟内存堆
enum class MockMemoryHeap {
    gpu_only = 0,
    readback = 2
};

// 模拟资源描述
struct MockResourceDesc {
    uint32_t width, height, depth, layers;
    MockFormat format;
    uint32_t mip_levels;
    MockMemoryHeap heap;
    uint32_t usage;
};

// 模拟子资源数据
struct MockSubresourceData {
    void* data;
    uint32_t row_pitch;
    uint32_t slice_pitch;
};

// 模拟子资源区域
struct MockSubresourceBox {
    uint32_t left, top, front;
    uint32_t right, bottom, back;
};

// 模拟设备能力
enum class MockDeviceCaps {
    blit = 1
};

// 模拟 fence flags
enum class MockFenceFlags {
    none = 0
};

// 模拟 map 访问
enum class MockMapAccess {
    read_only = 0,
    write_only = 1,
    read_write = 2
};

// 模拟 filter mode
enum class MockFilterMode {
    min_mag_mip_point = 0,
    min_mag_linear_mip_point = 1
};

// 模拟资源 - 用 CPU 内存模拟 GPU 纹理
struct MockTextureData {
    MockResourceDesc desc;
    std::vector<uint8_t> pixel_data;  // RGBA 或 NV12 数据
    uint32_t row_pitch;
};

// Mock 设备
class MockDevice {
public:
    MockResource create_resource(const MockResourceDesc& desc, MockResourceUsage initial_usage);
    void destroy_resource(MockResource res);
    MockFence create_fence(uint64_t initial_value, MockFenceFlags flags);
    void destroy_fence(MockFence fence);
    void signal(MockFence fence, uint64_t value);
    uint64_t get_completed_fence_value(MockFence fence);
    void wait(MockFence fence, uint64_t value);
    bool check_capability(MockDeviceCaps cap) const;
    MockResourceDesc get_resource_desc(MockResource res) const;
    MockResource get_resource_from_view(MockResource view) const;
    bool map_texture_region(MockResource res, uint32_t subresource, const MockSubresourceBox* box,
                            MockMapAccess access, MockSubresourceData* out_data);
    void unmap_texture_region(MockResource res, uint32_t subresource);
    void flush_immediate_command_list(); // no-op for mock

    // 获取纹理数据（用于测试验证）
    const MockTextureData* get_texture_data(MockResource res) const;
    void set_texture_data(MockResource res, const std::vector<uint8_t>& data, uint32_t row_pitch);

private:
    std::atomic<uint64_t> next_resource_id_{1};
    std::atomic<uint64_t> next_fence_id_{1};
    std::unordered_map<uint64_t, MockTextureData> textures_;
    std::unordered_map<uint64_t, uint64_t> fence_values_;
    mutable std::mutex mutex_;
};

// Mock 命令列表
class MockCommandList {
public:
    void barrier(MockResource res, MockResourceUsage before, MockResourceUsage after);
    void copy_texture_region(MockResource src, uint32_t src_subresource, const MockSubresourceBox* src_box,
                             MockResource dst, uint32_t dst_subresource, const MockSubresourceBox* dst_box,
                             MockFilterMode filter = MockFilterMode::min_mag_mip_point);
    void set_device(MockDevice* device) { device_ = device; }
private:
    MockDevice* device_ = nullptr;
};

} // namespace mock
} // namespace gamestream
