"""传输控制面板 — 支持瓦片/视频两种模式"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
    QPushButton, QLabel, QLineEdit, QSpinBox, QComboBox, QFileDialog
)
from config import settings


class TransportPanel(QWidget):
    def __init__(self, controller, parent=None):
        super().__init__(parent)
        self._ctrl = controller

        layout = QVBoxLayout(self)

        # 目标地址
        addr_lyt = QHBoxLayout()
        addr_lyt.addWidget(QLabel("Target:"))
        self.host_edit = QLineEdit(settings.DEFAULT_HOST)
        addr_lyt.addWidget(self.host_edit)
        addr_lyt.addWidget(QLabel("Port:"))
        self.port_spin = QSpinBox()
        self.port_spin.setRange(1024, 65535)
        self.port_spin.setValue(settings.DEFAULT_PORT)
        addr_lyt.addWidget(self.port_spin)
        layout.addLayout(addr_lyt)

        # 传输模式
        mode_lyt = QHBoxLayout()
        mode_lyt.addWidget(QLabel("Mode:"))
        self.mode_combo = QComboBox()
        self.mode_combo.addItems(["TCP", "UDP"])
        mode_lyt.addWidget(self.mode_combo)
        mode_lyt.addStretch()
        layout.addLayout(mode_lyt)

        # 流模式: 瓦片 / 真实视频
        stream_lyt = QHBoxLayout()
        stream_lyt.addWidget(QLabel("Stream:"))
        self.stream_combo = QComboBox()
        self.stream_combo.addItems(["Tile (4x4 blocks)", "Video (JPEG)"])
        self.stream_combo.currentIndexChanged.connect(self._on_stream_mode)
        stream_lyt.addWidget(self.stream_combo)
        layout.addLayout(stream_lyt)

        # 视频文件选择
        video_lyt = QHBoxLayout()
        video_lyt.addWidget(QLabel("Video:"))
        self.video_path_edit = QLineEdit(settings.DEFAULT_HOST)
        self.video_path_edit.setText(r"E:\AI\graph\game\solo_preview\test_recording.mp4")
        self.video_path_edit.setVisible(False)
        video_lyt.addWidget(self.video_path_edit)
        self.btn_browse = QPushButton("Browse")
        self.btn_browse.clicked.connect(self._browse_video)
        self.btn_browse.setVisible(False)
        video_lyt.addWidget(self.btn_browse)
        layout.addLayout(video_lyt)

        # 连接状态
        status_lyt = QHBoxLayout()
        status_lyt.addWidget(QLabel("Connection:"))
        self.status_label = QLabel("Disconnected")
        status_lyt.addWidget(self.status_label)
        status_lyt.addStretch()
        layout.addLayout(status_lyt)

        # 发送统计
        stats_group = QGroupBox("Send Stats")
        stats_lyt = QVBoxLayout(stats_group)
        self.stats_label = QLabel("Packets: 0 | Frames: 0 | Data: 0 KB | Errors: 0")
        stats_lyt.addWidget(self.stats_label)
        layout.addWidget(stats_group)

        # 启动/停止按钮
        btn_lyt = QHBoxLayout()
        self.btn_start = QPushButton("START")
        self.btn_start.setObjectName("startBtn")
        self.btn_start.clicked.connect(self._on_start)
        btn_lyt.addWidget(self.btn_start)
        self.btn_stop = QPushButton("STOP")
        self.btn_stop.setObjectName("stopBtn")
        self.btn_stop.clicked.connect(self._ctrl.stop_all)
        self.btn_stop.setEnabled(False)
        btn_lyt.addWidget(self.btn_stop)
        layout.addLayout(btn_lyt)
        layout.addStretch()

        self._ctrl.sender.connection_changed.connect(self._on_connection)
        self._ctrl.sender.stats_updated.connect(self._on_stats)
        self._ctrl.streaming_started.connect(self._on_streaming)
        self._ctrl.streaming_stopped.connect(self._on_stopped)

    def _on_stream_mode(self, idx):
        mode = "video" if idx == 1 else "tile"
        self._ctrl.update_config("stream_mode", mode)
        show_video = (idx == 1)
        self.video_path_edit.setVisible(show_video)
        self.btn_browse.setVisible(show_video)

    def _browse_video(self):
        path, _ = QFileDialog.getOpenFileName(
            self, "Select Video", "",
            "Video Files (*.mp4 *.avi *.mkv *.webm *.mov);;All Files (*.*)")
        if path:
            self.video_path_edit.setText(path)
            self._ctrl.update_config("video_path", path)

    def _on_start(self):
        vp = self.video_path_edit.text()
        if vp:
            self._ctrl.update_config("video_path", vp)
        self._ctrl.start_all()

    def _on_connection(self, connected):
        self.status_label.setText("Connected" if connected else "Disconnected")

    def _on_stats(self, data):
        self.stats_label.setText(
            f"Packets: {data['packets']} | Frames: {data['frames']} | "
            f"Data: {data['bytes']/1024:.1f} KB | Errors: {data['errors']}"
        )

    def _on_streaming(self):
        self.btn_start.setEnabled(False)
        self.btn_stop.setEnabled(True)

    def _on_stopped(self):
        self.btn_start.setEnabled(True)
        self.btn_stop.setEnabled(False)
