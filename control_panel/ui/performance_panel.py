"""性能监控面板"""
import time
import pyqtgraph as pg
from PySide6.QtWidgets import QWidget, QVBoxLayout
from PySide6.QtCore import QTimer


class PerformancePanel(QWidget):
    def __init__(self, stats_collector, parent=None):
        super().__init__(parent)
        self._stats = stats_collector

        layout = QVBoxLayout(self)

        pg.setConfigOption("background", "#16213e")
        pg.setConfigOption("foreground", "#e0e0e0")

        self.graph_widget = pg.GraphicsLayoutWidget()

        self.fps_plot = self.graph_widget.addPlot(row=0, col=0, title="FPS")
        self.fps_plot.setLabel("left", "FPS")
        self.fps_plot.setYRange(0, 120)
        self.fps_curve = self.fps_plot.plot(pen=pg.mkPen("#4fc3f7", width=2))

        self.bitrate_plot = self.graph_widget.addPlot(row=0, col=1, title="Bitrate (Mbps)")
        self.bitrate_plot.setLabel("left", "Mbps")
        self.bitrate_plot.setYRange(0, 50)
        self.bitrate_curve = self.bitrate_plot.plot(pen=pg.mkPen("#66bb6a", width=2))

        self.latency_plot = self.graph_widget.addPlot(row=1, col=0, title="Latency (ms)")
        self.latency_plot.setLabel("left", "ms")
        self.latency_plot.setYRange(0, 200)
        self.latency_curve = self.latency_plot.plot(pen=pg.mkPen("#ffa726", width=2))

        self.loss_plot = self.graph_widget.addPlot(row=1, col=1, title="Packet Loss (%)")
        self.loss_plot.setLabel("left", "%")
        self.loss_plot.setYRange(0, 10)
        self.loss_curve = self.loss_plot.plot(pen=pg.mkPen("#ef5350", width=2))

        layout.addWidget(self.graph_widget)

        self._timer = QTimer()
        self._timer.timeout.connect(self._refresh)
        self._timer.start(100)

    def _refresh(self):
        snapshots = self._stats.get_recent(60)
        if not snapshots:
            return
        now = time.time()
        times = [now - s.timestamp for s in snapshots]
        self.fps_curve.setData(times, [s.fps for s in snapshots])
        self.bitrate_curve.setData(times, [s.bitrate for s in snapshots])
        self.latency_curve.setData(times, [s.latency_ms for s in snapshots])
        self.loss_curve.setData(times, [s.packet_loss for s in snapshots])
