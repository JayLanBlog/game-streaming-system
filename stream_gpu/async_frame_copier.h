/**
 * @file async_frame_copier.h
 * @brief 异步帧拷贝器 - 多缓冲 GPU→CPU 异步回读
 *
 * 使用三缓冲（triple buffering）策略实现 GPU 到 CPU 的异步帧拷贝，
 * 通过 GPU Fence 同步避免 CPU 等待 GPU 完成，最大化吞吐量。
 * 每个缓冲槽位拥有独立的回读资源和同步栅栏。
 */

#ifndef GAMESTREAM_ASYNC_FRAME_COPIER_H
#define GAMESTREAM_ASYNC_FRAME_COPIER_H

#include <cstdint>

// 前向声明 reshade API 类型
namespace reshade { namespace api {
    struct device;
    struct command_list;
    struct resource;
    struct fence;
}}

namespace gamestream {

class AsyncFrameCopier {
public:
    /// 缓冲槽位数量（三缓冲）
    static constexpr int BUFFER_COUNT = 3;

    AsyncFrameCopier();
    ~AsyncFrameCopier();

    // 禁止拷贝
    AsyncFrameCopier(const AsyncFrameCopier&) = delete;
    AsyncFrameCopier& operator=(const AsyncFrameCopier&) = delete;

    /**
     * @brief 初始化异步拷贝器
     * @param device Reshade 设备指针
     * @param width  帧宽度
     * @param height 帧高度
     * @param fmt    纹理格式（默认 RGBA8 UNORM）
     * @return true 初始化成功
     */
    bool init(reshade::api::device* device,
              uint32_t width, uint32_t height,
              reshade::api::format fmt = reshade::api::format::r8g8b8a8_unorm);

    /**
     * @brief 释放所有资源
     */
    void destroy();

    /**
     * @brief 提交一帧拷贝请求
     *
     * 将源纹理拷贝到当前写入槽位的回读资源，并提交 GPU 命令。
     * 内部自动轮换写入槽位。
     *
     * @param cmd_list 命令列表
     * @param source   源帧资源
     * @param frame_id 帧序号标识
     */
    void submit_copy(reshade::api::command_list* cmd_list,
                     reshade::api::resource source,
                     uint32_t frame_id);

    /**
     * @brief 尝试获取已完成的帧
     *
     * 非阻塞检查读取槽位对应的 GPU 栅栏是否已完成。
     * 如果完成，返回帧 ID 和槽位索引，调用方可通过 get_resource() 获取数据。
     *
     * @param out_frame_id    [输出] 完成的帧序号
     * @param out_slot_index  [输出] 完成的槽位索引
     * @return true 有帧已完成；false 尚无完成帧
     */
    bool try_get_ready_frame(uint32_t* out_frame_id, uint32_t* out_slot_index);

    /**
     * @brief 获取指定槽位的回读资源
     * @param slot_index 槽位索引 (0 ~ BUFFER_COUNT-1)
     * @return 回读资源句柄
     */
    reshade::api::resource get_resource(uint32_t slot_index) const;

    /// 获取帧宽度
    uint32_t get_width() const { return width_; }
    /// 获取帧高度
    uint32_t get_height() const { return height_; }

private:
    /**
     * @brief 单个缓冲槽位
     */
    struct FrameSlot {
        reshade::api::resource readback_resource = {};  ///< 回读资源
        reshade::api::fence*   copy_fence        = nullptr;  ///< 同步栅栏
        uint64_t               fence_value       = 0;    ///< 当前栅栏值
        uint32_t               frame_id          = 0;    ///< 帧序号
        bool                   in_use            = false; ///< 是否正在使用
        bool                   data_ready        = false; ///< 数据是否已就绪
    };

    FrameSlot slots_[BUFFER_COUNT] = {};  ///< 缓冲槽位数组
    uint32_t  write_idx_ = 0;            ///< 当前写入槽位索引
    uint32_t  read_idx_  = 0;            ///< 当前读取槽位索引

    reshade::api::device* device_ = nullptr;  ///< Reshade 设备指针
    uint32_t width_  = 0;   ///< 帧宽度
    uint32_t height_ = 0;   ///< 帧高度
    reshade::api::format format_ = reshade::api::format::r8g8b8a8_unorm; ///< 纹理格式

    bool initialized_ = false;  ///< 是否已初始化
};

} // namespace gamestream

#endif // GAMESTREAM_ASYNC_FRAME_COPIER_H
