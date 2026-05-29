/**
 * @file rgba_to_nv12_cs.hlsl
 * @brief Compute Shader - RGBA 到 NV12 色彩空间转换
 *
 * 将 RGBA 纹理转换为 NV12 格式（Y 平面 + 交错 UV 平面）。
 * Y 平面保持全分辨率，UV 平面进行 2x2 降采样。
 * 使用 BT.601 标准色彩空间系数。
 *
 * NV12 布局：
 *   - Y 平面：width x height，每像素 1 字节
 *   - UV 平面：width/2 x height/2，每像素 2 字节（U 和 V 交错存储）
 */

// 输入 RGBA 纹理
Texture2D<float4> InputRGBA : register(t0);
// 输出 Y 平面（全分辨率）
RWTexture2D<float> OutputY : register(u0);
// 输出 UV 平面（半分辨率，NV12 交错格式）
RWTexture2D<float2> OutputUV : register(u1);

// NV12 转换参数
cbuffer NV12Params : register(b0) {
    uint2 FrameSize;  // 帧尺寸 (宽, 高)
};

// BT.601 色彩空间系数
static const float KR = 0.299f;   // 红色亮度权重
static const float KG = 0.587f;   // 绿色亮度权重
static const float KB = 0.114f;   // 蓝色亮度权重

[numthreads(16, 16, 1)]
void CSMain(uint3 dispatch_thread_id : SV_DispatchThreadID)
{
    uint2 px = dispatch_thread_id.xy;

    // 帧边界检查
    if (px.x >= FrameSize.x || px.y >= FrameSize.y) return;

    // 采样输入 RGBA 像素
    float4 rgba = InputRGBA[px];

    // ---- Y 平面（全分辨率）----
    // Y = KR * R + KG * G + KB * B
    float y = KR * rgba.r + KG * rgba.g + KB * rgba.b;
    OutputY[px] = y;

    // ---- UV 平面（2x2 降采样）----
    // 仅在偶数坐标的像素上执行，每个线程处理一个 2x2 块
    if ((px.x % 2 == 0) && (px.y % 2 == 0)) {
        uint2 uv_px = px / 2;

        // 采样 2x2 邻域的四个像素
        float4 s00 = InputRGBA[px];                                              // 左上
        float4 s10 = InputRGBA[min(px + uint2(1, 0), FrameSize - 1)];           // 右上
        float4 s01 = InputRGBA[min(px + uint2(0, 1), FrameSize - 1)];           // 左下
        float4 s11 = InputRGBA[min(px + uint2(1, 1), FrameSize - 1)];           // 右下

        // 2x2 邻域平均
        float4 avg = (s00 + s10 + s01 + s11) * 0.25;

        // BT.601 色度计算（加 0.5 偏移保证非负）
        // U = -0.169 * R - 0.331 * G + 0.5 * B + 0.5
        float u = -0.169f * avg.r - 0.331f * avg.g + 0.5f * avg.b + 0.5f;

        // V = 0.5 * R - 0.419 * G - 0.081 * B + 0.5
        float v = 0.5f * avg.r - 0.419f * avg.g - 0.081f * avg.b + 0.5f;

        // NV12 交错格式：U 和 V 存储在同一平面的相邻位置
        OutputUV[uv_px] = float2(u, v);
    }
}
