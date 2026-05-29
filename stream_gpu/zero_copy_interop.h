/**
 * @file zero_copy_interop.h
 * @brief 零拷贝互操作接口 - GPU 显存直通 NVENC 编码器
 *
 * 定义 ZeroCopyInterop 抽象接口，用于将 GPU 纹理直接注册为
 * NVENC 编码器的输入表面，避免 GPU→CPU→GPU 的冗余拷贝。
 *
 * 实现需要 CUDA SDK 支持（CUgraphicsResource 注册 / CUDA interop）。
 * 当前仅定义接口，工厂方法 create() 在无 CUDA 环境时返回 nullptr。
 */

#ifndef GAMESTREAM_ZERO_COPY_INTEROP_H
#define GAMESTREAM_ZERO_COPY_INTEROP_H

#include <cstdint>
#include <memory>

// 前向声明 reshade API 类型
namespace reshade { namespace api {
    struct device;
    struct resource;
}}

namespace gamestream {

/**
 * @brief 零拷贝互操作抽象接口
 *
 * 通过此接口，编码器可直接访问 GPU 显存中的帧数据，
 * 省去 readback 和重新上传的开销。
 *
 * 使用流程：
 * 1. 调用 init() 初始化 CUDA interop 环境
 * 2. 调用 register_resource() 注册 GPU 纹理，获取编码器句柄
 * 3. 调用 get_nvenc_input_ptr() 获取 NVENC 可直接使用的输入指针
 * 4. 使用完毕后调用 unregister_resource() 释放注册
 * 5. 调用 destroy() 清理所有资源
 */
class ZeroCopyInterop {
public:
    virtual ~ZeroCopyInterop() = default;

    /**
     * @brief 初始化零拷贝互操作环境
     * @param device Reshade 设备指针（用于获取底层 D3D11/D3D12 设备）
     * @return true 初始化成功；false CUDA 不可用或初始化失败
     */
    virtual bool init(reshade::api::device* device) = 0;

    /**
     * @brief 释放所有 CUDA interop 资源
     */
    virtual void destroy() = 0;

    /**
     * @brief 注册 GPU 资源到 CUDA，获取编码器可用的句柄
     * @param gpu_resource      GPU 纹理资源
     * @param out_encoder_handle [输出] 编码器句柄（不透明指针）
     * @return true 注册成功
     */
    virtual bool register_resource(reshade::api::resource gpu_resource,
                                   void** out_encoder_handle) = 0;

    /**
     * @brief 取消注册 GPU 资源
     * @param encoder_handle 编码器句柄
     * @return true 取消注册成功
     */
    virtual bool unregister_resource(void* encoder_handle) = 0;

    /**
     * @brief 获取 NVENC 编码器可直接使用的输入指针
     *
     * 返回的指针指向 GPU 显存中的帧数据，
     * 可直接传递给 NVENC API 作为编码输入表面。
     *
     * @param encoder_handle 编码器句柄
     * @return NVENC 输入表面指针，失败返回 nullptr
     */
    virtual void* get_nvenc_input_ptr(void* encoder_handle) = 0;

    /**
     * @brief 查询零拷贝互操作是否可用
     * @return true 可用（CUDA SDK 已加载且设备支持）
     */
    virtual bool is_available() const = 0;

    /**
     * @brief 工厂方法：创建 ZeroCopyInterop 实例
     *
     * 尝试加载 CUDA SDK 并初始化 interop 环境。
     * 如果 CUDA SDK 不可用或设备不支持，返回 nullptr。
     *
     * @return 智能指针指向创建的实例，或 nullptr
     */
    static std::unique_ptr<ZeroCopyInterop> create();
};

} // namespace gamestream

#endif // GAMESTREAM_ZERO_COPY_INTEROP_H
