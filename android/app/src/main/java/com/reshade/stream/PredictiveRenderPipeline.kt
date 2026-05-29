package com.reshade.stream

import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.util.Log
import kotlin.math.*

/**
 * 预测渲染管线 - 手机端延迟补偿
 * 包含运动预测、时间扭曲、视线 ROI
 */
class PredictiveRenderPipeline : SensorEventListener {

    companion object {
        private const val TAG = "PredictiveRender"
    }

    // === 运动预测 ===
    data class MotionVector(val dx: Float, val dy: Float, val confidence: Float)

    private var currentMotion = MotionVector(0f, 0f, 0f)
    private var smoothedMotion = MotionVector(0f, 0f, 0f)

    fun updateMotion(prevFrame: ByteArray, currFrame: ByteArray,
                     width: Int, height: Int, blockSize: Int = 16): MotionVector {
        if (prevFrame.size != currFrame.size) return currentMotion

        val blocksX = width / blockSize
        val blocksY = height / blockSize
        val searchRange = 4
        var totalDx = 0f
        var totalDy = 0f
        var validBlocks = 0

        for (by in 0 until blocksY) {
            for (bx in 0 until blocksX) {
                val ox = bx * blockSize
                val oy = by * blockSize
                var bestDx = 0
                var bestDy = 0
                var bestSad = Int.MAX_VALUE

                for (dy in -searchRange..searchRange step 2) {
                    for (dx in -searchRange..searchRange step 2) {
                        val sx = ox + dx
                        val sy = oy + dy
                        if (sx < 0 || sy < 0 || sx + blockSize > width || sy + blockSize > height) continue

                        var sad = 0
                        for (py in 0 until blockSize step 2) {
                            for (px in 0 until blockSize step 2) {
                                val prevIdx = ((oy + py) * width + ox + px)
                                val currIdx = ((sy + py) * width + sx + px)
                                if (prevIdx < prevFrame.size && currIdx < currFrame.size) {
                                    sad += abs(prevFrame[prevIdx].toInt() - currFrame[currIdx].toInt())
                                }
                            }
                        }
                        if (sad < bestSad) { bestSad = sad; bestDx = dx; bestDy = dy }
                    }
                }

                val maxSad = blockSize * blockSize * 30
                if (bestSad < maxSad) {
                    totalDx += bestDx
                    totalDy += bestDy
                    validBlocks++
                }
            }
        }

        if (validBlocks > 0) {
            currentMotion = MotionVector(
                dx = totalDx / validBlocks,
                dy = totalDy / validBlocks,
                confidence = min(1f, validBlocks.toFloat() / (blocksX * blocksY))
            )
            smoothedMotion = MotionVector(
                dx = smoothedMotion.dx * 0.7f + currentMotion.dx * 0.3f,
                dy = smoothedMotion.dy * 0.7f + currentMotion.dy * 0.3f,
                confidence = smoothedMotion.confidence * 0.7f + currentMotion.confidence * 0.3f
            )
        }
        return smoothedMotion
    }

    // === 时间扭曲 ===
    @Volatile private var gyroX = 0f
    @Volatile private var gyroY = 0f
    @Volatile private var gyroZ = 0f
    @Volatile private var lastGyroTime = 0L
    private var rotationDeltaX = 0f
    private var rotationDeltaY = 0f

    fun applyTimeWarp(inputY: ByteArray, outputY: ByteArray,
                      width: Int, height: Int, predictionMs: Float = 8f): Boolean {
        if (rotationDeltaX == 0f && rotationDeltaY == 0f) return false

        val focalLength = width * 0.8f
        val shiftX = rotationDeltaY * (predictionMs / 16f) * focalLength
        val shiftY = -rotationDeltaX * (predictionMs / 16f) * focalLength

        for (y in 0 until height) {
            for (x in 0 until width) {
                val srcX = x + shiftX
                val srcY = y + shiftY
                val x0 = max(0, min(x.toInt(), width - 1))
                val y0 = max(0, min(y.toInt(), height - 1))
                val idx = y * width + x
                if (idx < outputY.size) {
                    outputY[idx] = if (srcX.toInt() in 0 until width && srcY.toInt() in 0 until height) {
                        inputY[srcY.toInt() * width + srcX.toInt()]
                    } else {
                        inputY[idx]
                    }
                }
            }
        }

        rotationDeltaX *= 0.1f
        rotationDeltaY *= 0.1f
        return true
    }

    // SensorEventListener
    override fun onSensorChanged(event: SensorEvent) {
        if (event.sensor.type == Sensor.TYPE_GYROSCOPE) {
            val now = event.timestamp
            val dt = if (lastGyroTime > 0) ((now - lastGyroTime) / 1e9f).coerceIn(0.001f, 0.1f) else 0.016f
            lastGyroTime = now

            rotationDeltaX += event.values[0] * dt
            rotationDeltaY += event.values[1] * dt
        }
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {}

    // === 视线 ROI ===
    data class GazePoint(val x: Float, val y: Float, val confidence: Float)

    private var currentGaze = GazePoint(0.5f, 0.5f, 0.5f)

    fun onTouchEvent(touchX: Float, touchY: Float, screenW: Int, screenH: Int) {
        val gp = GazePoint(touchX / screenW, touchY / screenH, 0.9f)
        currentGaze = GazePoint(
            x = currentGaze.x * 0.7f + gp.x * 0.3f,
            y = currentGaze.y * 0.7f + gp.y * 0.3f,
            confidence = currentGaze.confidence * 0.7f + gp.confidence * 0.3f
        )
    }

    fun getQpDeltaMap(tileCols: Int, tileRows: Int): IntArray {
        val result = IntArray(tileCols * tileRows)
        for (row in 0 until tileRows) {
            for (col in 0 until tileCols) {
                val tx = (col + 0.5f) / tileCols
                val ty = (row + 0.5f) / tileRows
                val dist = sqrt((tx - currentGaze.x).pow(2) + (ty - currentGaze.y).pow(2))
                val normalizedDist = dist / 0.707f
                var qpDelta = (-8f + 16f * normalizedDist).toInt().coerceIn(-10, 10)
                val effectiveConfidence = maxOf(currentGaze.confidence, 0.3f)
                qpDelta = (qpDelta * effectiveConfidence).toInt()
                result[row * tileCols + col] = qpDelta
            }
        }
        return result
    }
}
