/**
 * @file change_detect_cs.hlsl
 * @brief Compute Shader - 瓦片变化检测
 *
 * 将帧画面划分为瓦片网格，比较当前帧与前一帧的像素差异，
 * 计算每个瓦片的变化比率。每个 thread group 处理一个瓦片，
 * 组内线程并行采样瓦片内像素，通过原子操作汇总变化像素数。
 *
 * 输出：tile_cols x tile_rows 大小的单通道浮点纹理，
 *       每个像素值表示对应瓦片的变化比率 (0.0 ~ 1.0)。
 */

// 当前帧纹理 (RGBA)
Texture2D<float4> CurrentFrame : register(t0);
// 前一帧纹理 (RGBA)
Texture2D<float4> PreviousFrame : register(t1);
// 输出瓦片变化比率 (tile_cols x tile_rows)
RWTexture2D<float> OutputTileChanges : register(u0);

// 变化检测参数
cbuffer ChangeDetectParams : register(b0) {
    uint2 FrameSize;      // 帧尺寸 (宽, 高)
    uint2 TileCount;      // 瓦片网格 (列数, 行数)
    uint2 TileSize;       // 每瓦片像素尺寸 (宽, 高)
    float DiffThreshold;  // 像素差异阈值 (默认 15.0)
    uint SampleStep;      // 采样步长 (默认 4，跳过部分像素加速检测)
};

// 采样器
SamplerState LinearSampler : register(s0);

[numthreads(16, 16, 1)]
void CSMain(uint3 group_id : SV_GroupID, uint3 thread_id : SV_GroupThreadID)
{
    // 每个 thread group 处理一个瓦片
    uint tile_col = group_id.x;
    uint tile_row = group_id.y;

    // 边界检查：超出瓦片网格范围的组直接退出
    if (tile_col >= TileCount.x || tile_row >= TileCount.y) return;

    // 计算瓦片左上角像素坐标
    uint2 tile_origin = uint2(tile_col * TileSize.x, tile_row * TileSize.y);

    uint changed_pixels = 0;  // 变化像素计数
    uint total_samples = 0;   // 总采样像素计数

    // 每个线程处理瓦片内的部分像素（步长 16 保证线程间不重叠）
    for (uint y = thread_id.y; y < TileSize.y; y += 16) {
        for (uint x = thread_id.x; x < TileSize.x; x += 16) {
            uint2 px = tile_origin + uint2(x, y);

            // 帧边界检查
            if (px.x >= FrameSize.x || px.y >= FrameSize.y) continue;

            // 采样当前帧和前一帧
            float4 curr = CurrentFrame[px];
            float4 prev = PreviousFrame[px];

            // 计算绝对差异之和 (SAD)
            float diff = abs(curr.r - prev.r)
                       + abs(curr.g - prev.g)
                       + abs(curr.b - prev.b);

            // 差异超过阈值 * 3.0（三通道累计阈值）则视为变化像素
            if (diff > DiffThreshold * 3.0) {
                changed_pixels++;
            }
            total_samples++;
        }
    }

    // 组内同步：等待所有线程完成采样
    GroupMemoryBarrierWithGroupSync();

    // 共享内存：组内原子计数
    shared uint group_changed;
    shared uint group_total;

    // 第一个线程初始化共享计数器
    if (all(thread_id == 0)) {
        group_changed = 0;
        group_total = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    // 原子累加各线程的统计结果
    InterlockedAdd(group_changed, changed_pixels);
    InterlockedAdd(group_total, total_samples);
    GroupMemoryBarrierWithGroupSync();

    // 第一个线程计算变化比率并写入输出
    if (all(thread_id == 0)) {
        float ratio = group_total > 0 ? (float)group_changed / (float)group_total : 0.0;
        OutputTileChanges[uint2(tile_col, tile_row)] = ratio;
    }
}
