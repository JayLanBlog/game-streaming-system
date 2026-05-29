/**
 * @file ai_super_resolution.cpp
 * @brief AI 超分辨率配置实现
 */

#include "ai_super_resolution.h"
#include <cmath>

namespace gamestream {

float AISuperResolution::get_scale_factor() const {
    switch (model_) {
        case AISRModel::ESRGAN_LITE:
            return 1.5f;
        case AISRModel::REAL_ESRGAN:
            return 1.5f;
        case AISRModel::FSRCNNX:
            return 2.0f;
        case AISRModel::NONE:
        default:
            return 1.0f;
    }
}

void AISuperResolution::get_input_resolution(uint32_t target_w, uint32_t target_h,
                                              uint32_t& out_w, uint32_t& out_h) const {
    float scale = get_scale_factor();

    // 目标分辨率 / 缩放因子
    float raw_w = static_cast<float>(target_w) / scale;
    float raw_h = static_cast<float>(target_h) / scale;

    // 向下取偶数 (大多数模型要求偶数尺寸输入)
    uint32_t w = static_cast<uint32_t>(raw_w);
    uint32_t h = static_cast<uint32_t>(raw_h);

    // 确保为偶数
    out_w = (w / 2) * 2;
    out_h = (h / 2) * 2;

    // 确保最小尺寸
    if (out_w < 2) out_w = 2;
    if (out_h < 2) out_h = 2;
}

float AISuperResolution::get_estimated_time_ms(uint32_t input_w, uint32_t input_h) const {
    if (model_ == AISRModel::NONE) {
        return 0.0f;
    }

    // 计算输入像素数
    float pixels = static_cast<float>(input_w) * static_cast<float>(input_h);

    // 根据模型类型估算耗时 (毫秒)
    switch (model_) {
        case AISRModel::FSRCNNX:
            // FSRCNNX: 轻量模型，处理速度较快
            return pixels / 500000.0f;
        case AISRModel::ESRGAN_LITE:
            // ESRGAN_LITE: 中等复杂度
            return pixels / 200000.0f;
        case AISRModel::REAL_ESRGAN:
            // REAL_ESRGAN: 高质量模型，处理较慢
            return pixels / 100000.0f;
        default:
            return 0.0f;
    }
}

} // namespace gamestream
