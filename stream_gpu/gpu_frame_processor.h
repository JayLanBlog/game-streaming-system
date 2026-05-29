/**
 * @file gpu_frame_processor.h
 * @brief GPU 帧处理器 - 负责帧缩放、NV12 转换与回读
 *
 * 本模块将游戏渲染的 RGBA 帧通过 GPU 缩放到目标分辨率，
 * 转换为 NV12 格式（YUV420），并回读到 CPU 侧供编码器使用。
 * 当 GPU NV12 Compute Shader 不可用时，自动回退到 CPU BT.601 转换。
 */

#ifndef GAMESTREAM_GPU_FRAME_PROCESSOR_H
#define GAMESTREAM_GPU_FRAME_PROCESSOR_H

#include <cstdint>
#include <vector>

// 前向声明 reshade API 类型，避免在头文件中暴露完整头文件
namespace reshade { namespace api {
    struct device;
    struct command_list;
    struct resource;
}}

namespace gamestream {

class GPUFrameProcessor {
public:
    GPUFrameProcessor();
    ~GPUFrameProcessor();

    // 禁止拷贝
    GPUFrameProcessor(const GPUFrameProcessor&) = delete;
    GPUFrameProcessor& operator=(const GPUFrameProcessor&) = delete;

    /**
     * @brief 初始化 GPU 帧处理器
     * @param device  Reshade 设备指针
     * @param src_w   源帧宽度（游戏渲染分辨率）
     * @param src_h   源帧高度
     * @param dst_w   目标帧宽度（编码分辨率）
     * @param dst_h   目标帧高度
     * @return true 初始化成功；false 失败
     */
    bool init(reshade::api::device* device,
              uint32_t src_w, uint32_t src_h,
              uint32_t dst_w, uint32_t dst_h);

    /**
     * @brief 释放所有 GPU 资源
     */
    void destroy();

    /**
     * @brief 处理一帧：缩放 + NV12 转换 + 回读
     * @param cmd_list    命令列表
     * @param source      源帧资源（RGBA 纹理）
     * @param nv12_output 输出 NV12 资源（可为 nullptr 仅做回读）
     * @return true 处理成功
     */
    bool process_frame(reshade::api::command_list* cmd_list,
                       reshade::api::resource source,
                       reshade::api::resource* nv12_output);

    /**
     * @brief 获取回读资源（NV12 格式，用于 CPU 读取）
     * @return 回读资源句柄
     */
    reshade::api::resource get_readback_resource() const;

    /**
     * @brief CPU 回退：将 RGBA 数据转换为 YUV420P (I420) 格式
     *
     * 使用 BT.601 标准进行色彩空间转换，U/V 平面进行 2x2 降采样。
     * 转换结果存储在内部缓冲区，通过输出参数返回各平面指针。
     *
     * @param rgba      输入 RGBA 像素数据
     * @param pitch     输入行跨度（字节）
     * @param w         图像宽度
     * @param h         图像高度
     * @param out_y     [输出] Y 平面指针
     * @param out_u     [输出] U 平面指针
     * @param out_v     [输出] V 平面指针
     * @param y_pitch   [输出] Y 平面行跨度
     * @param uv_pitch  [输出] U/V 平面行跨度
     * @return 指向内部缓冲区的指针（包含完整的 YUV420P 数据）
     */
    const uint8_t* convert_rgba_to_yuv420p(
        const uint8_t* rgba, uint32_t pitch, uint32_t w, uint32_t h,
        const uint8_t*& out_y, const uint8_t*& out_u, const uint8_t*& out_v,
        uint32_t& y_pitch, uint32_t& uv_pitch);

    /**
     * @brief 查询 GPU NV12 Compute Shader 是否可用
     * @return true 可用；false 需使用 CPU 回退
     */
    bool is_gpu_nv12_available() const;

    /// 获取源帧宽度
    uint32_t get_src_width() const { return src_width_; }
    /// 获取源帧高度
    uint32_t get_src_height() const { return src_height_; }
    /// 获取目标帧宽度
    uint32_t get_dst_width() const { return dst_width_; }
    /// 获取目标帧高度
    uint32_t get_dst_height() const { return dst_height_; }

private:
    reshade::api::device*    device_ = nullptr;      ///< Reshade 设备指针
    reshade::api::resource   scaled_resource_ = {};  ///< 缩放后的 RGBA GPU 纹理
    reshade::api::resource   nv12_resource_ = {};    ///< NV12 格式 GPU 纹理
    reshade::api::resource   readback_resource_ = {};///< NV12 回读资源（CPU 可读）

    std::vector<uint8_t>     yuv420p_buffer_;        ///< YUV420P CPU 转换缓冲区

    uint32_t src_width_  = 0;   ///< 源帧宽度
    uint32_t src_height_ = 0;   ///< 源帧高度
    uint32_t dst_width_  = 0;   ///< 目标帧宽度
    uint32_t dst_height_ = 0;   ///< 目标帧高度

    bool gpu_nv12_available_ = false;  ///< GPU NV12 CS 是否可用
    bool initialized_ = false;         ///< 是否已初始化
};

} // namespace gamestream

#endif // GAMESTREAM_GPU_FRAME_PROCESSOR_H
