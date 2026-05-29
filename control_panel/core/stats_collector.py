"""实时统计采集器"""
import time
import threading
import collections
from PySide6.QtCore import QObject, Signal


class StatsSnapshot:
    def __init__(self):
        self.timestamp = time.time()
        self.fps = 0.0
        self.bitrate = 0.0
        self.latency_ms = 0.0
        self.packet_loss = 0.0
        self.frames_total = 0
        self.packets_total = 0
        self.bytes_total = 0
        self.errors_total = 0


class StatsCollector(QObject):
    snapshot_ready = Signal(object)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._history = collections.deque(maxlen=3600)
        self._running = False
        self._interval = 0.1
        self._thread = None

    def start(self):
        self._running = True
        self._thread = threading.Thread(target=self._loop, daemon=True)
        self._thread.start()

    def stop(self):
        self._running = False

    def _loop(self):
        while self._running:
            snapshot = StatsSnapshot()
            self._history.append(snapshot)
            self.snapshot_ready.emit(snapshot)
            time.sleep(self._interval)

    def update_from_stream(self, stats_dict):
        if not self._history:
            return
        latest = self._history[-1]
        latest.fps = stats_dict.get("fps", 0)
        latest.bitrate = stats_dict.get("bitrate", 0)
        latest.frames_total = stats_dict.get("frames", 0)
        latest.packets_total = stats_dict.get("packets", 0)
        latest.bytes_total = stats_dict.get("bytes", 0)
        latest.errors_total = stats_dict.get("errors", 0)

    def get_recent(self, seconds=60):
        now = time.time()
        return [s for s in self._history if now - s.timestamp <= seconds]

    def get_latest(self):
        return self._history[-1] if self._history else StatsSnapshot()
