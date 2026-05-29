#!/usr/bin/env python3
"""GameStream 调控面板入口"""
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from PySide6.QtWidgets import QApplication

from ui.main_window import MainWindow
from ui.styles import DARK_THEME


def main():
    app = QApplication(sys.argv)
    app.setStyleSheet(DARK_THEME)
    app.setApplicationName("GameStream Control Panel")
    
    window = MainWindow()
    window.setWindowTitle("GameStream - Windows Control Panel")
    window.resize(1280, 800)
    window.show()
    
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
