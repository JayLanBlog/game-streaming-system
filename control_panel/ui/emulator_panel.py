"""模拟器控制面板"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
    QPushButton, QComboBox, QLabel, QPlainTextEdit
)
from PySide6.QtCore import Qt


class EmulatorPanel(QWidget):
    def __init__(self, emulator_manager, parent=None):
        super().__init__(parent)
        self._mgr = emulator_manager

        layout = QVBoxLayout(self)

        # 控制按钮行
        ctrl_layout = QHBoxLayout()
        self.avd_combo = QComboBox()
        self.avd_combo.addItems(self._mgr.get_avd_list())
        ctrl_layout.addWidget(QLabel("AVD:"))
        ctrl_layout.addWidget(self.avd_combo)
        self.btn_start_emu = QPushButton("Start Emulator")
        self.btn_start_emu.clicked.connect(self._on_start_emu)
        ctrl_layout.addWidget(self.btn_start_emu)
        self.btn_stop_emu = QPushButton("Stop Emulator")
        self.btn_stop_emu.clicked.connect(self._mgr.stop_emulator)
        ctrl_layout.addWidget(self.btn_stop_emu)
        layout.addLayout(ctrl_layout)

        # APK / App 操作行
        apk_layout = QHBoxLayout()
        self.btn_install_apk = QPushButton("Install APK")
        self.btn_install_apk.clicked.connect(self._mgr.install_apk)
        apk_layout.addWidget(self.btn_install_apk)
        self.btn_launch_app = QPushButton("Launch App")
        self.btn_launch_app.clicked.connect(self._mgr.launch_app)
        apk_layout.addWidget(self.btn_launch_app)
        apk_layout.addStretch()
        layout.addLayout(apk_layout)

        # 状态行
        status_layout = QHBoxLayout()
        status_layout.addWidget(QLabel("Status:"))
        self.status_label = QLabel("Offline")
        self.status_label.setObjectName("statusOffline")
        status_layout.addWidget(self.status_label)
        status_layout.addStretch()
        layout.addLayout(status_layout)

        # 日志
        log_group = QGroupBox("ADB Log")
        log_lyt = QVBoxLayout(log_group)
        self.log_view = QPlainTextEdit()
        self.log_view.setReadOnly(True)
        self.log_view.setMaximumBlockCount(500)
        log_lyt.addWidget(self.log_view)
        layout.addWidget(log_group)

        self._mgr.status_changed.connect(self._on_status)
        self._mgr.log_message.connect(self._append_log)

    def _on_start_emu(self):
        avd = self.avd_combo.currentText() if self.avd_combo.count() > 0 else "Pixel"
        self._mgr.start_emulator(avd)

    def _on_status(self, status):
        status_map = {
            "online": ("Online", "statusOnline"),
            "offline": ("Offline", "statusOffline"),
            "starting": ("Starting...", "statusStarting"),
            "error": ("Error", "statusOffline"),
        }
        text, obj_name = status_map.get(status, ("Unknown", ""))
        self.status_label.setText(text)
        self.status_label.setObjectName(obj_name)
        self.status_label.style().unpolish(self.status_label)
        self.status_label.style().polish(self.status_label)

    def _append_log(self, msg):
        self.log_view.appendPlainText(msg)
