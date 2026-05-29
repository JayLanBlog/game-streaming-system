/**
 * @file gaze_tracker.h
 * @brief 注视追踪器 - 基于触控/眼动的关注区域检测
 *
 * 追踪用户的注视点 (触控位置或眼动追踪数据)，
 * 生成 QP (量化参数) 调整图，实现关注区域高质量编码。
 */

#ifndef GAMESTREAM_GAZE_TRACKER_H
#define GAMESTREAM_GAZE_TRACKER_H

#include "../stream_core/stream_types.h"
#include <vector>

namespace gamestream {

/**
 * @brief 注视追踪器
 *
 * 核心功能：
 * 1. 接收触控事件或眼动追踪数据
 * 2. 使用指数平滑更新注视点
 * 3. 生成基于注视距离的 QP 调整图
 */
class GazeTracker {
public:
    GazeTracker() = default;
    ~GazeTracker() = default;

    // 禁用拷贝，允许移动
    GazeTracker(const GazeTracker&) = delete;
    GazeTracker& operator=(const GazeTracker&) = delete;
    GazeTracker(GazeTracker&&) = default;
    GazeTracker& operator=(GazeTracker&&) = default;

    /**
     * @brief 处理触控事件
     *
     * 将触控坐标归一化到 [0, 1] 范围并更新注视点。
     *
     * @param touch_x   触控 X 坐标 (像素)
     * @param touch_y   触控 Y 坐标 (像素)
     * @param screen_w  屏幕宽度 (像素)
     * @param screen_h  屏幕高度 (像素)
     */
    void on_touch_event(float touch_x, float touch_y,
                        uint32_t screen_w, uint32_t screen_h);

    /**
     * @brief 处理眼动追踪检测结果
     *
     * @param gaze_x      归一化注视 X 坐标 [0, 1]
     * @param gaze_y      归一化注视 Y 坐标 [0, 1]
     * @param confidence  检测置信度 [0, 1]
     */
    void on_gaze_detected(float gaze_x, float gaze_y, float confidence);

    /**
     * @brief 获取当前注视点
     * @return 注视点引用
     */
    const GazePoint& get_gaze() const { return gaze_; }

    /**
     * @brief 生成 QP 调整图
     *
     * 根据每个瓦片中心到注视点的距离，计算 QP 增量。
     * 距离注视点越近，QP 越低 (质量越高)。
     * 范围: -8 (最高质量) 到 +8 (最低质量)。
     *
     * @param tile_cols   瓦片列数
     * @param tile_rows   瓦片行数
     * @param qp_deltas   输出 QP 调整图 (大小 = tile_cols * tile_rows)
     */
    void get_qp_delta_map(uint32_t tile_cols, uint32_t tile_rows,
                          std::vector<int>& qp_deltas) const;

    /**
     * @brief 重置注视追踪器状态
     */
    void reset();

private:
    GazePoint gaze_;  ///< 当前注视点
};

} // namespace gamestream

#endif // GAMESTREAM_GAZE_TRACKER_H
