/**
 * @file motion_predictor.h
 * @brief 运动预测器 - 基于块匹配的运动估计与帧外推
 *
 * 通过 16x16 块匹配算法估计帧间运动向量，
 * 并利用运动向量进行帧外推预测，用于降低串流延迟感知。
 */

#ifndef GAMESTREAM_MOTION_PREDICTOR_H
#define GAMESTREAM_MOTION_PREDICTOR_H

#include "../stream_core/stream_types.h"

namespace gamestream {

/**
 * @brief 运动预测器
 *
 * 核心功能：
 * 1. 基于块匹配的运动估计 (SAD 准则)
 * 2. 运动向量的指数平滑滤波
 * 3. 基于运动向量的帧外推预测
 * 4. 预测帧与真实帧的线性混合
 */
class MotionPredictor {
public:
    MotionPredictor() = default;
    ~MotionPredictor() = default;

    // 禁用拷贝，允许移动
    MotionPredictor(const MotionPredictor&) = delete;
    MotionPredictor& operator=(const MotionPredictor&) = delete;
    MotionPredictor(MotionPredictor&&) = default;
    MotionPredictor& operator=(MotionPredictor&&) = default;

    /**
     * @brief 更新运动估计
     *
     * 对当前帧与前帧进行 16x16 块匹配运动估计，
     * 使用 SAD (绝对差值和) 作为匹配准则。
     * 检测到场景切换时自动重置运动向量。
     *
     * @param prev_y     前一帧 Y 平面数据
     * @param curr_y     当前帧 Y 平面数据
     * @param width      帧宽度 (像素)
     * @param height     帧高度 (像素)
     * @param pitch      行跨度 (字节)
     * @param block_size 块大小，默认 16
     */
    void update(const uint8_t* prev_y, const uint8_t* curr_y,
                uint32_t width, uint32_t height, uint32_t pitch,
                uint32_t block_size = 16);

    /**
     * @brief 基于运动向量外推预测帧
     *
     * 根据平滑后的运动向量，将当前帧像素沿运动方向偏移，
     * 生成预测帧。使用双线性插值处理亚像素位移。
     *
     * @param curr_y              当前帧 Y 平面数据
     * @param pred_y              输出预测帧 Y 平面 (需预分配)
     * @param width               帧宽度
     * @param height              帧高度
     * @param pitch               行跨度
     * @param extrapolation_factor 外推因子，1.0 = 标准外推
     */
    void predict_frame(const uint8_t* curr_y, uint8_t* pred_y,
                       uint32_t width, uint32_t height, uint32_t pitch,
                       float extrapolation_factor = 1.0f);

    /**
     * @brief 混合真实帧与预测帧
     *
     * 对每个像素进行线性插值: dest = real * (1 - blend) + predicted * blend
     *
     * @param dest       输出混合帧
     * @param real       真实帧数据
     * @param predicted  预测帧数据
     * @param width      帧宽度
     * @param height     帧高度
     * @param pitch      行跨度
     * @param blend      预测帧权重 [0, 1]，0.5 = 各半
     */
    void blend_with_real(uint8_t* dest, const uint8_t* real,
                         const uint8_t* predicted,
                         uint32_t width, uint32_t height, uint32_t pitch,
                         float blend = 0.5f);

    /**
     * @brief 获取当前平滑后的运动向量
     * @return 运动向量引用
     */
    const MotionVector& get_motion() const { return smooth_motion_; }

    /**
     * @brief 检测是否有显著运动
     * @return 运动幅度超过阈值时返回 true
     */
    bool has_motion() const { return has_motion_; }

    /**
     * @brief 重置运动预测器状态
     */
    void reset();

private:
    MotionVector smooth_motion_;  ///< 平滑后的运动向量
    bool has_motion_ = false;    ///< 是否检测到显著运动
    bool first_frame_ = true;    ///< 是否为第一帧 (无前帧参考)
};

} // namespace gamestream

#endif // GAMESTREAM_MOTION_PREDICTOR_H
