/**
 * @file gpu_change_detector.h
 * @brief GPU 变化检测器 - 基于瓦片的帧间变化检测
 *
 * 将帧画面划分为若干瓦片（tile），通过比较当前帧与前一帧的差异，
 * 计算每个瓦片的变化比率，决定哪些瓦片需要重新编码。
 * 当前使用 CPU 采样比较，预留 GPU Compute Shader 接口。
 */

#ifndef GAMESTREAM_GPU_CHANGE_DETECTOR_H
#define GAMESTREAM_GPU_CHANGE_DETECTOR_H

#include <cstdint>
#include <vector>

// 前向声明 reshade API 类型
namespace reshade { namespace api {
    struct device;
    struct command_list;
    struct resource;
}}

namespace gamestream {

class GPUChangeDetector {
public:
    /**
     * @brief 瓦片信息结构体
     *
     * 描述单个瓦片的检测结果，包括位置、变化比率和是否需要编码。
     */
    struct TileInfo {
        uint32_t index         = 0;     ///< 瓦片索引（线性编号）
        uint32_t col           = 0;     ///< 瓦片列索引
        uint32_t row           = 0;     ///< 瓦片行索引
        float    change_ratio  = 0.0f;  ///< 变化比率 (0.0 ~ 1.0)
        bool     should_encode = true;  ///< 是否需要编码（变化超过阈值）
    };

    GPUChangeDetector();
    ~GPUChangeDetector();

    // 禁止拷贝
    GPUChangeDetector(const GPUChangeDetector&) = delete;
    GPUChangeDetector& operator=(const GPUChangeDetector&) = delete;

    /**
     * @brief 初始化变化检测器
     * @param device    Reshade 设备指针
     * @param width     帧宽度
     * @param height    帧高度
     * @param tile_cols 水平瓦片数（默认 4）
     * @param tile_rows 垂直瓦片数（默认 4）
     * @return true 初始化成功
     */
    bool init(reshade::api::device* device,
              uint32_t width, uint32_t height,
              uint32_t tile_cols = 4, uint32_t tile_rows = 4);

    /**
     * @brief 释放所有 GPU 资源
     */
    void destroy();

    /**
     * @brief 检测当前帧相对于上一帧的瓦片变化
     * @param cmd_list     命令列表
     * @param current_frame 当前帧资源（RGBA 纹理）
     * @return 各瓦片的检测结果列表
     */
    const std::vector<TileInfo>& detect_changes(
        reshade::api::command_list* cmd_list,
        reshade::api::resource current_frame);

    /// 获取单个瓦片宽度
    uint32_t get_tile_width() const { return tile_width_; }
    /// 获取单个瓦片高度
    uint32_t get_tile_height() const { return tile_height_; }
    /// 获取水平瓦片列数
    uint32_t get_tile_cols() const { return tile_cols_; }
    /// 获取垂直瓦片行数
    uint32_t get_tile_rows() const { return tile_rows_; }
    /// 获取瓦片总数
    uint32_t get_total_tiles() const { return tile_cols_ * tile_rows_; }

    /**
     * @brief 设置跳过编码阈值（低于此比率的瓦片不编码）
     * @param t 阈值 (0.0 ~ 1.0)，默认 0.02
     */
    void set_skip_threshold(float t);

    /**
     * @brief 设置低质量编码阈值（低于此比率使用低质量编码）
     * @param t 阈值 (0.0 ~ 1.0)，默认 0.10
     */
    void set_low_quality_threshold(float t);

    /**
     * @brief 查询 GPU 变化检测 Compute Shader 是否可用
     * @return true 可用；false 使用 CPU 回退
     */
    bool is_gpu_detect_available() const;

private:
    /**
     * @brief 计算单个瓦片的变化比率
     * @param tile_index 瓦片索引
     * @return 变化比率 (0.0 ~ 1.0)
     */
    float compute_tile_change_ratio(uint32_t tile_index);

    reshade::api::device*    device_ = nullptr;          ///< Reshade 设备指针
    reshade::api::resource   prev_frame_resource_ = {};  ///< 上一帧 GPU 资源
    reshade::api::resource   readback_resource_ = {};    ///< 回读资源

    bool has_prev_frame_ = false;   ///< 是否已有前一帧数据
    std::vector<uint8_t>  prev_frame_data_;  ///< 上一帧 CPU 数据缓存

    std::vector<float>         tile_change_ratios_;  ///< 各瓦片变化比率
    std::vector<TileInfo>      changed_tiles_;       ///< 瓦片检测结果列表
    std::vector<uint8_t>       current_frame_data_;  ///< 当前帧 CPU 数据缓存

    uint32_t width_      = 0;   ///< 帧宽度
    uint32_t height_     = 0;   ///< 帧高度
    uint32_t tile_cols_  = 4;   ///< 水平瓦片列数
    uint32_t tile_rows_  = 4;   ///< 垂直瓦片行数
    uint32_t tile_width_ = 0;   ///< 单个瓦片宽度
    uint32_t tile_height_= 0;   ///< 单个瓦片高度

    float skip_threshold_         = 0.02f;  ///< 跳过编码阈值
    float low_quality_threshold_  = 0.10f;  ///< 低质量编码阈值

    bool gpu_detect_available_ = false;  ///< GPU 变化检测是否可用
    bool initialized_ = false;           ///< 是否已初始化
};

} // namespace gamestream

#endif // GAMESTREAM_GPU_CHANGE_DETECTOR_H
