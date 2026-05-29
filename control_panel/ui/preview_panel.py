"""画面预览面板 — 支持瓦片 + JPEG视频帧预览"""
from PySide6.QtWidgets import QWidget, QVBoxLayout, QHBoxLayout, QLabel
from PySide6.QtGui import QPainter, QColor, QFont, QPixmap, QImage
from PySide6.QtCore import Qt


class PreviewPanel(QWidget):
    def __init__(self, controller, parent=None):
        super().__init__(parent)
        self._ctrl = controller

        layout = QVBoxLayout(self)

        self.canvas_label = QLabel("Start stream to see preview")
        self.canvas_label.setAlignment(Qt.AlignCenter)
        self.canvas_label.setStyleSheet(
            "background-color: #0d1117; border: 1px solid #2a2a4a; border-radius: 4px;")
        self.canvas_label.setMinimumSize(400, 300)
        layout.addWidget(self.canvas_label)

        info_lyt = QHBoxLayout()
        self.info_label = QLabel("Waiting for stream...")
        self.info_label.setStyleSheet("color: #888;")
        info_lyt.addWidget(self.info_label)
        info_lyt.addStretch()
        layout.addLayout(info_lyt)

        self._frame_id = 0
        self._tiles = [[(128, 128, 128) for _ in range(4)] for _ in range(4)]
        self._jpeg_data = None

        self._ctrl.sender.tile_sent.connect(self._on_tile)
        self._ctrl.sender.frame_preview.connect(self._on_jpeg_frame)
        self._ctrl.streaming_started.connect(self._on_start)
        self._ctrl.streaming_stopped.connect(self._on_stop)

    def _on_tile(self, frame_id, row, col, r, g, b):
        self._tiles[row][col] = (r, g, b)
        if frame_id != self._frame_id:
            self._frame_id = frame_id
            self._jpeg_data = None  # 瓦片模式，清除 JPEG
            self._repaint_tiles()

    def _on_jpeg_frame(self, jpeg_data):
        self._jpeg_data = jpeg_data
        self._repaint_jpeg()

    def _on_start(self):
        self.info_label.setText("Streaming...")

    def _on_stop(self):
        self.info_label.setText("Stopped")
        self.canvas_label.setText("Start stream to see preview")

    def _repaint_jpeg(self):
        if self._jpeg_data is None: return
        w = self.canvas_label.width()
        h = self.canvas_label.height()
        if w < 10 or h < 10: return

        try:
            qimg = QImage()
            qimg.loadFromData(self._jpeg_data, "JPEG")
            pixmap = QPixmap.fromImage(qimg).scaled(w, h, Qt.KeepAspectRatio, Qt.SmoothTransformation)
            self.canvas_label.setPixmap(pixmap)
        except:
            pass

    def _repaint_tiles(self):
        w = self.canvas_label.width()
        h = self.canvas_label.height()
        if w < 10 or h < 10: return

        pixmap = QPixmap(w, h)
        pixmap.fill(QColor("#0d1117"))
        painter = QPainter(pixmap)

        cols = self._ctrl.get_config("tile_cols")
        rows = self._ctrl.get_config("tile_rows")
        pad = 3
        tw = (w - pad) // cols - pad
        th = (h - pad * 2) // rows - pad
        ox = (w - cols * (tw + pad) + pad) // 2
        oy = (h - rows * (th + pad)) // 2

        for r in range(rows):
            for c in range(cols):
                rc, gc, bc = self._tiles[r][c]
                color = QColor(rc, gc, bc)
                x = ox + c * (tw + pad)
                y = oy + r * (th + pad)
                painter.setBrush(color)
                painter.setPen(QColor(42, 42, 74))
                painter.drawRoundedRect(x, y, tw, th, 6, 6)
                if th > 40:
                    painter.setPen(QColor(255, 255, 255, 180))
                    font = QFont("Consolas", max(8, th // 8))
                    painter.setFont(font)
                    painter.drawText(x + 4, y + th - 6, f"[{r},{c}]")

        painter.end()
        self.canvas_label.setPixmap(pixmap)

    def resizeEvent(self, event):
        super().resizeEvent(event)
        if self._jpeg_data:
            self._repaint_jpeg()
        else:
            self._repaint_tiles()
