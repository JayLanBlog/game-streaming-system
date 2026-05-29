"""编码器参数面板"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGridLayout,
    QComboBox, QSpinBox, QDoubleSpinBox, QSlider, QCheckBox,
    QLabel
)
from PySide6.QtCore import Qt
from config import settings


class EncoderPanel(QWidget):
    def __init__(self, controller, parent=None):
        super().__init__(parent)
        self._ctrl = controller

        layout = QVBoxLayout(self)

        # 编码器选择
        enc_lyt = QHBoxLayout()
        enc_lyt.addWidget(QLabel("Codec:"))
        self.encoder_combo = QComboBox()
        self.encoder_combo.addItems(["NVENC", "CPU", "AMF", "QSV"])
        self.encoder_combo.currentTextChanged.connect(
            lambda v: self._ctrl.update_config("encoder", v)
        )
        enc_lyt.addWidget(self.encoder_combo)
        enc_lyt.addStretch()
        layout.addLayout(enc_lyt)

        # 参数网格
        grid = QGridLayout()

        grid.addWidget(QLabel("Resolution:"), 0, 0)
        self.spin_w = QSpinBox()
        self.spin_w.setRange(320, 3840)
        self.spin_w.setSingleStep(2)
        self.spin_w.setValue(settings.DEFAULT_WIDTH)
        self.spin_w.valueChanged.connect(lambda v: self._ctrl.update_config("width", v))
        grid.addWidget(self.spin_w, 0, 1)
        grid.addWidget(QLabel("x"), 0, 2)
        self.spin_h = QSpinBox()
        self.spin_h.setRange(320, 3840)
        self.spin_h.setSingleStep(2)
        self.spin_h.setValue(settings.DEFAULT_HEIGHT)
        self.spin_h.valueChanged.connect(lambda v: self._ctrl.update_config("height", v))
        grid.addWidget(self.spin_h, 0, 3)

        grid.addWidget(QLabel("FPS:"), 1, 0)
        self.fps_slider = QSlider(Qt.Horizontal)
        self.fps_slider.setRange(1, 240)
        self.fps_slider.setValue(settings.DEFAULT_FPS)
        grid.addWidget(self.fps_slider, 1, 1, 1, 2)
        self.fps_spin = QSpinBox()
        self.fps_spin.setRange(1, 240)
        self.fps_spin.setValue(settings.DEFAULT_FPS)
        self.fps_spin.valueChanged.connect(self.fps_slider.setValue)
        self.fps_slider.valueChanged.connect(self.fps_spin.setValue)
        self.fps_slider.valueChanged.connect(lambda v: self._ctrl.update_config("fps", v))
        grid.addWidget(self.fps_spin, 1, 3)

        grid.addWidget(QLabel("Bitrate (Mbps):"), 2, 0)
        self.bitrate_slider = QSlider(Qt.Horizontal)
        self.bitrate_slider.setRange(5, 500)
        self.bitrate_slider.setValue(settings.DEFAULT_BITRATE * 10)
        grid.addWidget(self.bitrate_slider, 2, 1, 1, 2)
        self.bitrate_spin = QDoubleSpinBox()
        self.bitrate_spin.setRange(0.5, 50)
        self.bitrate_spin.setSingleStep(0.5)
        self.bitrate_spin.setValue(settings.DEFAULT_BITRATE)
        self.bitrate_spin.valueChanged.connect(lambda v: self.bitrate_slider.setValue(int(v * 10)))
        self.bitrate_slider.valueChanged.connect(lambda v: self.bitrate_spin.setValue(v / 10.0))
        self.bitrate_slider.valueChanged.connect(lambda v: self._ctrl.update_config("bitrate", v / 10.0))
        grid.addWidget(self.bitrate_spin, 2, 3)

        grid.addWidget(QLabel("QP:"), 3, 0)
        self.qp_slider = QSlider(Qt.Horizontal)
        self.qp_slider.setRange(0, 51)
        self.qp_slider.setValue(settings.DEFAULT_QP)
        grid.addWidget(self.qp_slider, 3, 1, 1, 2)
        self.qp_spin = QSpinBox()
        self.qp_spin.setRange(0, 51)
        self.qp_spin.setValue(settings.DEFAULT_QP)
        self.qp_spin.valueChanged.connect(self.qp_slider.setValue)
        self.qp_slider.valueChanged.connect(self.qp_spin.setValue)
        self.qp_slider.valueChanged.connect(lambda v: self._ctrl.update_config("qp", v))
        grid.addWidget(self.qp_spin, 3, 3)

        grid.addWidget(QLabel("GOP:"), 4, 0)
        self.gop_spin = QSpinBox()
        self.gop_spin.setRange(1, 300)
        self.gop_spin.setValue(settings.DEFAULT_GOP)
        self.gop_spin.valueChanged.connect(lambda v: self._ctrl.update_config("gop", v))
        grid.addWidget(self.gop_spin, 4, 1)

        grid.addWidget(QLabel("Tile Cols:"), 4, 2)
        self.tile_cols_spin = QSpinBox()
        self.tile_cols_spin.setRange(1, 8)
        self.tile_cols_spin.setValue(settings.DEFAULT_TILE_COLS)
        self.tile_cols_spin.valueChanged.connect(lambda v: self._ctrl.update_config("tile_cols", v))
        grid.addWidget(self.tile_cols_spin, 4, 3)

        grid.addWidget(QLabel("Tile Rows:"), 5, 0)
        self.tile_rows_spin = QSpinBox()
        self.tile_rows_spin.setRange(1, 8)
        self.tile_rows_spin.setValue(settings.DEFAULT_TILE_ROWS)
        self.tile_rows_spin.valueChanged.connect(lambda v: self._ctrl.update_config("tile_rows", v))
        grid.addWidget(self.tile_rows_spin, 5, 1)

        self.zero_latency_cb = QCheckBox("Zero Latency")
        self.zero_latency_cb.setChecked(settings.DEFAULT_ZERO_LATENCY)
        self.zero_latency_cb.toggled.connect(lambda v: self._ctrl.update_config("zero_latency", v))
        grid.addWidget(self.zero_latency_cb, 5, 2, 1, 2)

        layout.addLayout(grid)

        # 预设
        preset_lyt = QHBoxLayout()
        preset_lyt.addWidget(QLabel("Preset:"))
        self.preset_combo = QComboBox()
        self.preset_combo.addItems(["Custom", "Low Latency", "Balanced", "High Quality"])
        self.preset_combo.currentTextChanged.connect(self._on_preset)
        preset_lyt.addWidget(self.preset_combo)
        preset_lyt.addStretch()
        layout.addLayout(preset_lyt)
        layout.addStretch()

    def _on_preset(self, name):
        presets = {
            "Low Latency": {"fps": 120, "bitrate": 8, "qp": 28, "gop": 60},
            "Balanced": {"fps": 60, "bitrate": 12, "qp": 23, "gop": 30},
            "High Quality": {"fps": 30, "bitrate": 25, "qp": 18, "gop": 15},
        }
        if name in presets:
            p = presets[name]
            self.fps_slider.setValue(p["fps"])
            self.bitrate_slider.setValue(p["bitrate"] * 10)
            self.qp_slider.setValue(p["qp"])
            self.gop_spin.setValue(p["gop"])
