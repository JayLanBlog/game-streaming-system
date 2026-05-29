/**
 * @file render_pipeline.h
 * @brief 渲染管线协调器 - 统一管理预测渲染各模块
 *
 * 协调运动预测、时间扭曲、注视追踪和 AI 超分辨率模块，
 * 提供统一的配置接口和推荐分辨率计算。
 * 所有方法均为内联实现。
 */

#ifndef GAMESTREAM_RENDER_PIPELINE_H
#define GAMESTREAM_RENDER_PIPELINE_H

#include "motion_predictor.h"
#include "time_warp.h"
#include "gaze_tracker.h"
#include "ai_super_resolution.h"
#include <vector>

namespace gamestream {

/**
 * @brief 渲染管线协调器
 *
 * 核心功能：
 * 1. 统一配置所有预测渲染模块
 * 2. 计算推荐串流分辨率 (考虑超分辨率缩放)
 * 3. 生成 ROI QP 调整图 (基于注视追踪)
 * 4. 提供各子模块的访问接口
 */
class RenderPipeline {
public:
    RenderPipeline() = default;
    ~RenderPipeline() = default;

    // 禁用拷贝，允许移动
    RenderPipeline(const RenderPipeline&) = delete;
    RenderPipeline& operator=(const RenderPipeline&) = delete;
    RenderPipeline(RenderPipeline&&) = default;
    RenderPipeline& operator=(RenderPipeline&&) = default;

    /**
     * @brief 配置渲染管线
     *
     * 根据配置启用/禁用各模块，设置超分辨率模型等。
     *
     * @param config 渲染管线配置
     */
    inline void configure(const RenderConfig& config) {
        config_ = config;

        // 配置超分辨率模型
        sr_.set_model(config.sr_model);

        // 如果配置变更，重置各模块状态
        motion_.reset();
        timewarp_.reset();
        gaze_.reset();
    }

    /**
     * @brief 获取推荐串流分辨率
     *
     * 如果启用了超分辨率，返回超分所需的输入分辨率；
     * 否则返回目标分辨率。
     *
     * @param screen_w   屏幕宽度
     * @param screen_h   屏幕高度
     * @param stream_w   输出推荐串流宽度
     * @param stream_h   输出推荐串流高度
     */
    inline void get_recommended_resolution(uint32_t screen_w, uint32_t screen_h,
                                            uint32_t& stream_w, uint32_t& stream_h) const {
        if (sr_.is_enabled()) {
            // 启用超分辨率时，计算所需输入分辨率
            sr_.get_input_resolution(config_.target_width, config_.target_height,
                                    stream_w, stream_h);
        } else {
            // 未启用超分辨率，直接使用目标分辨率
            stream_w = config_.target_width;
            stream_h = config_.target_height;
        }
    }

    /**
     * @brief 更新 ROI QP 调整图
     *
     * 如果启用了注视追踪，基于注视点位置生成 QP 调整图；
     * 否则生成全零图 (所有区域同等质量)。
     *
     * @param tile_cols  瓦片列数
     * @param tile_rows  瓦片行数
     * @param qp_deltas  输出 QP 调整图
     */
    inline void update_roi_qp(uint32_t tile_cols, uint32_t tile_rows,
                              std::vector<int>& qp_deltas) {
        if (config_.enable_gaze_tracking) {
            gaze_.get_qp_delta_map(tile_cols, tile_rows, qp_deltas);
        } else {
            // 未启用注视追踪，所有区域同等质量
            qp_deltas.assign(tile_cols * tile_rows, 0);
        }
    }

    /**
     * @brief 获取运动预测器
     * @return 运动预测器引用
     */
    inline MotionPredictor& motion_predictor() { return motion_; }

    /**
     * @brief 获取时间扭曲器
     * @return 时间扭曲器引用
     */
    inline TimeWarp& time_warp() { return timewarp_; }

    /**
     * @brief 获取注视追踪器
     * @return 注视追踪器引用
     */
    inline GazeTracker& gaze_tracker() { return gaze_; }

    /**
     * @brief 获取 AI 超分辨率配置器
     * @return AI 超分辨率配置器引用
     */
    inline AISuperResolution& super_resolution() { return sr_; }

    /**
     * @brief 获取当前渲染管线配置
     * @return 配置引用
     */
    inline const RenderConfig& get_config() const { return config_; }

private:
    RenderConfig config_;            ///< 渲染管线配置
    MotionPredictor motion_;         ///< 运动预测器
    TimeWarp timewarp_;              ///< 时间扭曲器
    GazeTracker gaze_;               ///< 注视追踪器
    AISuperResolution sr_;           ///< AI 超分辨率配置器
};

} // namespace gamestream

#endif // GAMESTREAM_RENDER_PIPELINE_H
