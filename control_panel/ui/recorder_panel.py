"""录制回放面板"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
    QPushButton, QLabel
)


class RecorderPanel(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)

        layout = QVBoxLayout(self)

        rec_group = QGroupBox("Recording")
        rec_lyt = QVBoxLayout(rec_group)
        rec_btn_lyt = QHBoxLayout()
        self.btn_record = QPushButton("Start Recording")
        rec_btn_lyt.addWidget(self.btn_record)
        self.rec_status = QLabel("Not recording")
        rec_btn_lyt.addWidget(self.rec_status)
        rec_btn_lyt.addStretch()
        rec_lyt.addLayout(rec_btn_lyt)
        layout.addWidget(rec_group)

        play_group = QGroupBox("Playback")
        play_lyt = QVBoxLayout(play_group)
        play_btn_lyt = QHBoxLayout()
        self.btn_load = QPushButton("Open File")
        play_btn_lyt.addWidget(self.btn_load)
        self.btn_play = QPushButton("Play")
        play_btn_lyt.addWidget(self.btn_play)
        play_btn_lyt.addStretch()
        play_lyt.addLayout(play_btn_lyt)
        self.file_label = QLabel("No file selected")
        play_lyt.addWidget(self.file_label)
        layout.addWidget(play_group)
        layout.addStretch()
