package com.reshade.stream

import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.SurfaceHolder
import android.view.SurfaceView
import android.view.View
import android.widget.Button
import android.widget.EditText
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity

class GameStreamActivity : AppCompatActivity(), SurfaceHolder.Callback,
    GameStreamClient.Listener {

    companion object {
        private const val TAG = "GameStreamActivity"
    }

    private lateinit var surfaceView: SurfaceView
    private lateinit var etIpAddress: EditText
    private lateinit var etPort: EditText
    private lateinit var btnConnect: Button
    private lateinit var tvFps: TextView
    private lateinit var tvLatency: TextView
    private lateinit var tvBitrate: TextView
    private lateinit var tvStatus: TextView
    private lateinit var connectPanel: View

    private val client = GameStreamClient()
    private val handler = Handler(Looper.getMainLooper())
    @Volatile private var isStreaming = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_game_stream)

        surfaceView = findViewById(R.id.surfaceView)
        etIpAddress = findViewById(R.id.etIpAddress)
        etPort = findViewById(R.id.etPort)
        btnConnect = findViewById(R.id.btnConnect)
        tvFps = findViewById(R.id.tvFps)
        tvLatency = findViewById(R.id.tvLatency)
        tvBitrate = findViewById(R.id.tvBitrate)
        tvStatus = findViewById(R.id.tvStatus)
        connectPanel = findViewById(R.id.connectPanel)

        surfaceView.holder.addCallback(this)
        client.setListener(this)

        btnConnect.setOnClickListener {
            if (isStreaming) {
                stopStreaming()
            } else {
                startStreaming()
            }
        }
    }

    private fun startStreaming() {
        val ip = etIpAddress.text.toString().trim()
        val port = etPort.text.toString().trim().toIntOrNull() ?: 9999

        if (ip.isEmpty()) {
            tvStatus.text = getString(R.string.status_disconnected)
            return
        }

        isStreaming = true
        btnConnect.text = getString(R.string.btn_disconnect)
        connectPanel.visibility = View.GONE
        tvStatus.text = getString(R.string.status_connecting)
        tvStatus.setTextColor(getColor(R.color.status_disconnected))

        client.start(ip, port)
    }

    private fun stopStreaming() {
        isStreaming = false
        client.stop()
        btnConnect.text = getString(R.string.btn_connect)
        connectPanel.visibility = View.VISIBLE
        tvStatus.text = getString(R.string.status_disconnected)
        tvStatus.setTextColor(getColor(R.color.status_disconnected))
    }

    override fun onFrameDecoded(frameId: UInt, width: Int, height: Int) {
        // 帧解码回调 (可用于统计)
    }

    override fun onStats(fps: Int, latencyMs: Long, bitrateMbps: Float) {
        handler.post {
            tvFps.text = getString(R.string.stats_fps, fps)
            tvLatency.text = getString(R.string.stats_latency, latencyMs.toInt())
            tvBitrate.text = getString(R.string.stats_bitrate, bitrateMbps)
        }
    }

    override fun onError(error: String) {
        handler.post {
            tvStatus.text = error
            tvStatus.setTextColor(getColor(R.color.status_disconnected))
        }
    }

    override fun onDisconnected() {
        handler.post {
            if (!isStreaming) return
            stopStreaming()
        }
    }

    // SurfaceHolder.Callback
    override fun surfaceCreated(holder: SurfaceHolder) {
        Log.d(TAG, "Surface 已创建, 传递给解码器")
        client.setSurface(holder.surface)
    }

    override fun surfaceChanged(holder: SurfaceHolder, format: Int, width: Int, height: Int) {
        Log.d(TAG, "Surface 尺寸变更: ${width}x${height}")
    }

    override fun surfaceDestroyed(holder: SurfaceHolder) {
        if (isStreaming) stopStreaming()
    }

    override fun onDestroy() {
        super.onDestroy()
        if (isStreaming) stopStreaming()
    }
}
