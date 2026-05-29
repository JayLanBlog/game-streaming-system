"""全局 QSS 样式表"""

DARK_THEME = """
QMainWindow {
    background-color: #1a1a2e;
    color: #e0e0e0;
}
QWidget {
    background-color: #16213e;
    color: #e0e0e0;
    font-size: 13px;
}
QGroupBox {
    border: 1px solid #2a2a4a;
    border-radius: 6px;
    margin-top: 12px;
    padding-top: 16px;
    font-weight: bold;
    color: #4fc3f7;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 12px;
    padding: 0 6px;
}
QPushButton {
    background-color: #0f3460;
    color: white;
    border: none;
    border-radius: 4px;
    padding: 8px 16px;
    font-weight: bold;
}
QPushButton:hover {
    background-color: #1a4a8a;
}
QPushButton:pressed {
    background-color: #0a2a4a;
}
QPushButton#startBtn {
    background-color: #2e7d32;
    font-size: 16px;
    padding: 12px 32px;
}
QPushButton#startBtn:hover {
    background-color: #388e3c;
}
QPushButton#stopBtn {
    background-color: #c62828;
    font-size: 16px;
    padding: 12px 32px;
}
QPushButton#stopBtn:hover {
    background-color: #d32f2f;
}
QComboBox, QSpinBox, QDoubleSpinBox {
    background-color: #0f3460;
    color: white;
    border: 1px solid #2a2a4a;
    border-radius: 4px;
    padding: 4px 8px;
}
QSlider::groove:horizontal {
    height: 6px;
    background: #0f3460;
    border-radius: 3px;
}
QSlider::handle:horizontal {
    width: 16px;
    height: 16px;
    margin: -5px 0;
    background: #4fc3f7;
    border-radius: 8px;
}
QLabel#statusOnline { color: #66bb6a; font-weight: bold; }
QLabel#statusOffline { color: #ef5350; font-weight: bold; }
QLabel#statusStarting { color: #ffa726; font-weight: bold; }
QPlainTextEdit {
    background-color: #0d1117;
    color: #8b949e;
    font-family: "Consolas", monospace;
    font-size: 11px;
    border: 1px solid #2a2a4a;
    border-radius: 4px;
}
QTabWidget::pane {
    border: 1px solid #2a2a4a;
    background-color: #16213e;
}
QTabBar::tab {
    background-color: #0f3460;
    color: #e0e0e0;
    padding: 8px 16px;
    border-top-left-radius: 4px;
    border-top-right-radius: 4px;
}
QTabBar::tab:selected {
    background-color: #1a4a8a;
    color: #4fc3f7;
}
"""
