/**
 * @file ai_super_resolution.h
 * @brief AI 超分辨率配置 - 模型选择与参数计算
 *
 * 纯配置类，管理 AI 超分辨率模型参数，
 * 包括缩放因子、输入分辨率计算和推理耗时估算。
 * 不包含实际推理逻辑。
 */

#ifndef GAMESTREAM_AI_SUPER_RESOLUTION_H
#define GAMESTREAM_AI_SUPER_RESOLUTION_H

#include "../stream_core/stream_types.h"

namespace gamestream {

/**
 * @brief AI 超分辨率配置器
 *
 * 核心功能：
 * 1. 管理超分辨率模型选择
 * 2. 计算缩放因子和所需输入分辨率
 * 3. 估算推理耗时
 */
class AISuperResolution {
public:
    AISuperResolution() = default;
    ~AISuperResolution() = default;

    // 禁用拷贝，允许移动
    AISuperResolution(const AISuperResolution&) = delete;
    AISuperResolution& operator=(const AISuperResolution&) = delete;
    AISuperResolution(AISuperResolution&&) = default;
    AISuperResolution& operator=(AISuperResolution&&) = default;

    /**
     * @brief 设置超分辨率模型
     * @param model 模型类型
     */
    void set_model(AISRModel model) { model_ = model; }

    /**
     * @brief 获取当前缩放因子
     *
     * - ESRGAN_LITE:  1.5x
     * - REAL_ESRGAN:  1.5x
     * - FSRCNNX:      2.0x
     * - NONE:         1.0x (禁用)
     *
     * @return 缩放因子
     */
    float get_scale_factor() const;

    /**
     * @brief 根据目标分辨率计算所需输入分辨率
     *
     * 输入分辨率 = 目标分辨率 / 缩放因子，向下取偶数。
     *
     * @param target_w  目标宽度
     * @param target_h  目标高度
     * @param out_w     输出所需输入宽度
     * @param out_h     输出所需输入高度
     */
    void get_input_resolution(uint32_t target_w, uint32_t target_h,
                              uint32_t& out_w, uint32_t& out_h) const;

    /**
     * @brief 检查超分辨率是否启用
     * @return 模型不为 NONE 时返回 true
     */
    bool is_enabled() const { return model_ != AISRModel::NONE; }

    /**
     * @brief 估算推理耗时
     *
     * 基于输入分辨率和模型类型估算单帧推理时间 (毫秒)。
     * - FSRCNNX:      pixels / 500000
     * - ESRGAN_LITE:  pixels / 200000
     * - REAL_ESRGAN:  pixels / 100000
     *
     * @param input_w  输入宽度
     * @param input_h  输入高度
     * @return 估算耗时 (毫秒)
     */
    float get_estimated_time_ms(uint32_t input_w, uint32_t input_h) const;

    /**
     * @brief 获取当前模型类型
     * @return 模型类型
     */
    AISRModel get_model() const { return model_; }

    /**
     * @brief 重置为默认状态 (禁用)
     */
    void reset() { model_ = AISRModel::NONE; }

private:
    AISRModel model_ = AISRModel::NONE;  ///< 当前模型类型
};

} // namespace gamestream

#endif // GAMESTREAM_AI_SUPER_RESOLUTION_H
