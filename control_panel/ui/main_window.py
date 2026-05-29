"""主窗口 — 标签页容器"""
from PySide6.QtWidgets import (
    QMainWindow, QTabWidget, QStatusBar, QLabel
)

from core.controller import Controller
from ui.emulator_panel import EmulatorPanel
from ui.encoder_panel import EncoderPanel
from ui.transport_panel import TransportPanel
from ui.performance_panel import PerformancePanel
from ui.preview_panel import PreviewPanel
from ui.recorder_panel import RecorderPanel


class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()

        # 创建核心控制器
        self.controller = Controller(self)

        # 标签页
        self.tab_widget = QTabWidget()
        self.setCentralWidget(self.tab_widget)

        self.tab_emulator = EmulatorPanel(self.controller.emulator)
        self.tab_encoder = EncoderPanel(self.controller)
        self.tab_transport = TransportPanel(self.controller)
        self.tab_performance = PerformancePanel(self.controller.stats)
        self.tab_preview = PreviewPanel(self.controller)
        self.tab_recorder = RecorderPanel()

        self.tab_widget.addTab(self.tab_emulator, "Emulator")
        self.tab_widget.addTab(self.tab_encoder, "Encoder")
        self.tab_widget.addTab(self.tab_transport, "Transport")
        self.tab_widget.addTab(self.tab_performance, "Performance")
        self.tab_widget.addTab(self.tab_preview, "Preview")
        self.tab_widget.addTab(self.tab_recorder, "Record")

        # 状态栏
        self.status_bar = QStatusBar()
        self.setStatusBar(self.status_bar)
        self.status_label = QLabel("Ready - Configure and click START in Transport tab")
        self.status_bar.addWidget(self.status_label)
        self.controller.global_status.connect(self.status_label.setText)
