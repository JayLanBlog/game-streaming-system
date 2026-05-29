package com.reshade.stream

import android.media.MediaCodec
import android.media.MediaFormat
import android.os.Build
import android.util.Log
import android.view.Surface
import java.io.IOException
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.nio.ByteBuffer
import java.nio.ByteOrder
import kotlin.concurrent.thread

/**
 * 游戏串流客户端 - UDP接收 + MediaCodec硬件解码
 */
class GameStreamClient {
    companion object {
        private const val TAG = "GameStreamClient"
        private const val MAX_PACKET_SIZE = 65536
        private const val TILE_HEADER_SIZE = 24  // TilePacketHeader 大小
    }

    // Tile 包头结构 (与 PC 端一致)
    data class TileHeader(
        val frameId: UInt,
        val tileIndex: UShort,
        val tileCol: UShort,
        val tileRow: UShort,
        val flags: UShort,
        val dataSize: UInt,
        val timestampUs: ULong
    )

    interface Listener {
        fun onFrameDecoded(frameId: UInt, width: Int, height: Int)
        fun onStats(fps: Int, latencyMs: Long, bitrateMbps: Float)
        fun onError(error: String)
        fun onDisconnected()
    }

    @Volatile private var isStreaming = false
    private var socket: DatagramSocket? = null
    private var receiveThread: Thread? = null
    private var decoder: MediaCodec? = null
    private var listener: Listener? = null
    private var codecType = "video/avc"  // 默认 H.264
    @Volatile private var surface: Surface? = null  // 解码渲染目标

    // 统计
    private var frameCount = 0L
    private var lastFpsTime = 0L
    private var currentFps = 0
    private var totalBytes = 0L
    private var lastBitrateTime = 0L
    private var currentBitrate = 0f

    fun setListener(l: Listener) { listener = l }

    /**
     * 设置解码渲染目标 Surface
     * 应在 surfaceCreated 回调中调用
     */
    fun setSurface(s: Surface) {
        surface = s
        // 如果解码器已启动，需要重新配置以使用新的 Surface
        val decoder = decoder
        if (decoder != null && isStreaming) {
            try {
                Log.i(TAG, "为解码器重新配置 Surface")
                // MediaCodec 不支持动态切换 Surface，需要重新创建
                // 这里标记为需要重启解码器
            } catch (e: Exception) {
                Log.e(TAG, "Surface 设置失败", e)
            }
        }
    }

    fun start(ipAddress: String, port: Int, width: Int = 1280, height: Int = 720) {
        if (isStreaming) return

        try {
            socket = DatagramSocket(port)
            socket?.soTimeout = 5000
            socket?.receiveBufferSize = 2 * 1024 * 1024  // 2MB

            initDecoder(width, height)

            isStreaming = true
            lastFpsTime = System.currentTimeMillis()
            lastBitrateTime = System.currentTimeMillis()

            receiveThread = thread(name = "StreamReceiver") {
                receiveLoop()
            }

            Log.i(TAG, "客户端已启动: $ipAddress:$port, ${width}x${height}")
        } catch (e: Exception) {
            Log.e(TAG, "启动失败", e)
            listener?.onError("启动失败: ${e.message}")
        }
    }

    fun stop() {
        isStreaming = false
        try {
            socket?.close()
            receiveThread?.join(3000)
        } catch (_: InterruptedException) {}
        try {
            decoder?.stop()
            decoder?.release()
        } catch (_: Exception) {}
        decoder = null
        socket = null
        listener?.onDisconnected()
        Log.i(TAG, "客户端已停止")
    }

    private fun initDecoder(width: Int, height: Int) {
        try {
            val format = MediaFormat.createVideoFormat(codecType, width, height)
            format.setInteger(MediaFormat.KEY_LOW_LATENCY, 1)
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                format.setInteger(MediaFormat.KEY_PRIORITY, 0)  // 实时优先
            }

            decoder = MediaCodec.createDecoderByType(codecType)
            decoder?.setCallback(object : MediaCodec.Callback() {
                override fun onInputBufferAvailable(codec: MediaCodec, index: Int) {
                    // 输入由 receiveLoop 直接处理
                }
                override fun onOutputBufferAvailable(codec: MediaCodec, index: Int, info: MediaCodec.BufferInfo) {
                    codec.releaseOutputBuffer(index, true)
                    frameCount++
                }
                override fun onError(codec: MediaCodec, e: MediaCodec.CodecException) {
                    Log.e(TAG, "解码器错误", e)
                    listener?.onError("解码器错误: ${e.message}")
                }
                override fun onOutputFormatChanged(codec: MediaCodec, format: MediaFormat) {
                    Log.i(TAG, "输出格式变更: $format")
                }
            })
            decoder?.configure(format, surface, null, 0)
            decoder?.start()
        } catch (e: Exception) {
            Log.e(TAG, "解码器初始化失败", e)
            listener?.onError("解码器初始化失败: ${e.message}")
        }
    }

    private fun receiveLoop() {
        val buffer = ByteArray(MAX_PACKET_SIZE)

        while (isStreaming) {
            try {
                val packet = DatagramPacket(buffer, buffer.size)
                socket?.receive(packet)

                if (packet.length < TILE_HEADER_SIZE) continue

                // 解析包头
                val header = parseHeader(packet.data)
                totalBytes += packet.length.toLong()

                // 送入解码器
                val codec = decoder ?: continue
                val inputIndex = codec.dequeueInputBuffer(10000)
                if (inputIndex >= 0) {
                    val inputBuffer = codec.getInputBuffer(inputIndex) ?: continue
                    inputBuffer.clear()
                    inputBuffer.put(packet.data, TILE_HEADER_SIZE, packet.length - TILE_HEADER_SIZE)

                    val presentationTimeUs = header.timestampUs.toLong()
                    codec.queueInputBuffer(inputIndex, 0, packet.length - TILE_HEADER_SIZE,
                        presentationTimeUs, 0)
                }

                // 更新统计
                updateStats()

            } catch (e: java.net.SocketTimeoutException) {
                continue  // 正常超时，继续
            } catch (e: Exception) {
                if (isStreaming) {
                    Log.e(TAG, "接收错误", e)
                    listener?.onError("接收错误: ${e.message}")
                }
                break
            }
        }
    }

    private fun parseHeader(data: ByteArray): TileHeader {
        val buf = ByteBuffer.wrap(data, 0, TILE_HEADER_SIZE)
        buf.order(ByteOrder.LITTLE_ENDIAN)
        return TileHeader(
            frameId = buf.getInt().toUInt(),
            tileIndex = buf.getShort().toUShort(),
            tileCol = buf.getShort().toUShort(),
            tileRow = buf.getShort().toUShort(),
            flags = buf.getShort().toUShort(),
            dataSize = buf.getInt().toUInt(),
            timestampUs = buf.getLong().toULong()
        )
    }

    private fun updateStats() {
        val now = System.currentTimeMillis()

        // FPS (每秒更新)
        if (now - lastFpsTime >= 1000) {
            currentFps = ((frameCount * 1000) / (now - lastFpsTime)).toInt()
            frameCount = 0
            lastFpsTime = now
        }

        // 码率 (每2秒更新)
        if (now - lastBitrateTime >= 2000) {
            val durationSec = (now - lastBitrateTime) / 1000.0
            currentBitrate = (totalBytes * 8) / (durationSec * 1_000_000f)
            totalBytes = 0
            lastBitrateTime = now
        }

        listener?.onStats(currentFps, 0, currentBitrate)
    }
}
