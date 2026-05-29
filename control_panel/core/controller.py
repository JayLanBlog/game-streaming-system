"""主控制器"""
import time, os
from PySide6.QtCore import QObject, Signal

from core.emulator_manager import EmulatorManager
from core.stream_sender import StreamSender
from core.stats_collector import StatsCollector


class Controller(QObject):
    global_status = Signal(str)
    streaming_started = Signal()
    streaming_stopped = Signal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self.emulator = EmulatorManager(self)
        self.sender = StreamSender(self)
        self.stats = StatsCollector(self)

        self._config = {
            "encoder": "NVENC", "width": 1280, "height": 720,
            "fps": 60, "bitrate": 12, "qp": 23, "gop": 30,
            "max_b_frames": 0, "tile_cols": 4, "tile_rows": 4,
            "zero_latency": True, "video_path": "",
            "stream_mode": "tile",  # "tile" or "video"
        }

        self.sender.stats_updated.connect(self._on_stream_stats)

    def update_config(self, key, value):
        self._config[key] = value

    def get_config(self, key=None):
        return dict(self._config) if key is None else self._config.get(key)

    def start_all(self):
        self.global_status.emit("Starting...")

        if not self.emulator.check_device():
            self.global_status.emit("Starting emulator...")
            self.emulator.start_emulator()
        if not self.emulator.check_device():
            self.global_status.emit("Emulator not ready")
            return False

        self.emulator.setup_port_forward()
        self.global_status.emit("Launching app...")
        self.emulator.launch_app()
        time.sleep(3)

        self.global_status.emit("Connecting...")
        for i in range(5):
            if self.sender.connect(): break
            self.global_status.emit(f"Retry {i+1}/5...")
            time.sleep(1)
        else:
            self.global_status.emit("Connection failed")
            return False

        self.stats.start()
        mode = self._config.get("stream_mode", "tile")
        video_path = self._config.get("video_path", "")

        if mode == "video" and video_path and os.path.exists(video_path):
            self.global_status.emit("Video mode: JPEG stream...")
            self.sender.send_video_frames(video_path, fps=self._config["fps"])
        else:
            self.global_status.emit("Tile mode...")
            vp_default = r"E:\AI\graph\game\solo_preview\test_recording.mp4"
            vp = video_path if video_path and os.path.exists(video_path) else (
                vp_default if os.path.exists(vp_default) else None)
            self.sender.send_test_frames(
                frame_count=999999, fps=self._config["fps"],
                tile_cols=self._config["tile_cols"], tile_rows=self._config["tile_rows"],
                video_path=vp)

        self.streaming_started.emit()
        self.global_status.emit("Streaming...")
        return True

    def stop_all(self):
        self.sender.stop_sending()
        self.sender.disconnect()
        self.stats.stop()
        self.streaming_stopped.emit()
        self.global_status.emit("Stopped")

    def _on_stream_stats(self, stats_dict):
        self.stats.update_from_stream(stats_dict)
