"""网络流发送器 — 支持瓦片模式 + JPEG视频模式"""
import socket
import struct
import time
import math
import threading
import os
import numpy as np
from PySide6.QtCore import QObject, Signal


class StreamSender(QObject):
    packet_sent = Signal(int, int)
    tile_sent = Signal(int, int, int, int, int, int)
    frame_preview = Signal(object)          # JPEG bytes for preview panel
    stats_updated = Signal(dict)
    error_occurred = Signal(str)
    connection_changed = Signal(bool)

    HEADER_SIZE = 24

    def __init__(self, parent=None):
        super().__init__(parent)
        self._sock = None
        self._connected = False
        self._running = False
        self._thread = None
        self._total_frames = 0
        self._total_packets = 0
        self._total_bytes = 0
        self._total_errors = 0
        self._start_time = 0
        self._mode = "tile"  # "tile" or "video"

    @property
    def connected(self):
        return self._connected

    def connect(self, host="127.0.0.1", port=9999, mode="TCP"):
        try:
            if mode == "TCP":
                self._sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                self._sock.settimeout(5)
                self._sock.connect((host, port))
            else:
                self._sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._connected = True
            self.connection_changed.emit(True)
            return True
        except Exception as e:
            self._connected = False
            self.error_occurred.emit(f"Connection failed: {e}")
            return False

    def disconnect(self):
        self._running = False
        if self._sock:
            try: self._sock.close()
            except: pass
        self._sock = None
        self._connected = False
        self.connection_changed.emit(False)

    @staticmethod
    def build_packet(frame_id, tile_index, tile_col, tile_row, flags, data):
        timestamp_us = int(time.time() * 1_000_000)
        header = struct.pack("<IHHHHIQ", frame_id, tile_index, tile_col, tile_row, flags, len(data), timestamp_us)
        return header + data

    def send_packet(self, frame_id, tile_index, tile_col, tile_row, flags, data):
        if not self._connected or self._sock is None:
            return False
        try:
            packet = self.build_packet(frame_id, tile_index, tile_col, tile_row, flags, data)
            self._sock.sendall(packet)
            self._total_packets += 1
            self._total_bytes += len(packet)
            self.packet_sent.emit(frame_id, len(packet))
            return True
        except:
            self._total_errors += 1
            return False

    def send_test_frames(self, frame_count=300, fps=60, tile_cols=4, tile_rows=4, video_path=None):
        """瓦片模式: 合成/视频帧 → 4×4平均色 → 瓦片发送"""
        self._mode = "tile"
        self._running = True
        self._start_time = time.time()
        self._total_frames = 0
        self._total_packets = 0
        self._total_bytes = 0
        self._total_errors = 0
        tw, th = 1280 // tile_cols, 720 // tile_rows

        video_frames = None
        if video_path and os.path.exists(video_path):
            try:
                import cv2
                cap = cv2.VideoCapture(video_path)
                video_frames = []
                while True:
                    ret, frame = cap.read()
                    if not ret: break
                    h, w = frame.shape[:2]
                    ratio = 1280 / 720
                    if w / h > ratio:
                        nw = int(h * ratio)
                        frame = frame[:, (w - nw) // 2:(w + nw) // 2]
                    elif w / h < ratio:
                        nh = int(w / ratio)
                        frame = frame[(h - nh) // 2:(h + nh) // 2, :]
                    video_frames.append(cv2.resize(frame, (1280, 720)))
                cap.release()
            except Exception as e:
                print(f"Video load error: {e}")
                video_frames = None

        def _gen_frame(fid):
            img = np.zeros((720, 1280, 3), dtype=np.float32)
            t = fid * 0.02
            for y in range(720):
                img[y, :, 0] = np.clip(30 + 30 * np.sin(t + y / 720 * 3.14), 0, 255)
                img[y, :, 1] = np.clip(20 + 20 * np.sin(t + y / 720 * 5), 0, 255)
                img[y, :, 2] = np.clip(50 + 40 * np.sin(t + y / 720 * 2), 0, 255)
            return img.astype(np.uint8)

        def _tile_avg(img, tx, ty, tw, th):
            tile = img[ty:ty + th, tx:tx + tw]
            avg = tile.mean(axis=(0, 1))
            return int(avg[2]), int(avg[1]), int(avg[0])

        def run():
            frame_interval = 1.0 / fps
            vf_idx, vf_count = 0, len(video_frames) if video_frames else 0
            for frame_id in range(frame_count):
                if not self._running: break
                frame_start = time.time()
                img = video_frames[vf_idx] if vf_count > 0 else _gen_frame(frame_id)
                if vf_count > 0: vf_idx = (vf_idx + 1) % vf_count
                is_keyframe = (frame_id % 30 == 0)

                for row in range(tile_rows):
                    for col in range(tile_cols):
                        tile_index = row * tile_cols + col
                        flags = 0x01 if is_keyframe else 0x00
                        rc, gc, bc = _tile_avg(img, col * tw, row * th, tw, th)
                        payload = bytes([rc, gc, bc] * 33)
                        data = bytes([0x00, 0x00, 0x00, 0x01, 0x65]) + payload
                        if self.send_packet(frame_id, tile_index, col, row, flags, data):
                            self.tile_sent.emit(frame_id, row, col, rc, gc, bc)

                self._total_frames += 1
                self._emit_stats()
                st = frame_interval - (time.time() - frame_start)
                if st > 0: time.sleep(st)

        self._thread = threading.Thread(target=run, daemon=True)
        self._thread.start()

    def send_video_frames(self, video_path, fps=60, jpeg_quality=60):
        """视频 JPEG 模式: 视频帧 → JPEG编码 → 12B头+数据 → TCP发送"""
        self._mode = "video"
        self._running = True
        self._start_time = time.time()
        self._total_frames = 0
        self._total_bytes = 0
        self._total_errors = 0

        def run():
            try:
                import cv2
                cap = cv2.VideoCapture(video_path)
                if not cap.isOpened():
                    self.error_occurred.emit(f"Cannot open video: {video_path}")
                    self._running = False
                    return

                frame_interval = 1.0 / fps
                vf_loop = 0

                while self._running:
                    frame_start = time.time()
                    ret, frame = cap.read()
                    if not ret:
                        vf_loop += 1
                        cap.set(cv2.CAP_PROP_POS_FRAMES, 0)
                        continue

                    # 裁剪+缩放
                    h, w = frame.shape[:2]
                    ratio = 640 / 360
                    if w / h > ratio:
                        nw = int(h * ratio)
                        frame = frame[:, (w - nw) // 2:(w + nw) // 2]
                    elif w / h < ratio:
                        nh = int(w / ratio)
                        frame = frame[(h - nh) // 2:(h + nh) // 2, :]
                    frame = cv2.resize(frame, (640, 360))
                    _, jpeg_data = cv2.imencode('.jpg', frame,
                                                [cv2.IMWRITE_JPEG_QUALITY, jpeg_quality])
                    jpeg_bytes = jpeg_data.tobytes()

                    # 12B header: magic(4) + frame_id(4) + size(4)
                    header = struct.pack('<4sII', b'GSF\0', self._total_frames, len(jpeg_bytes))
                    try:
                        self._sock.sendall(header + jpeg_bytes)
                    except:
                        self._total_errors += 1
                        self._running = False
                        break

                    self._total_bytes += len(jpeg_bytes)
                    self._total_frames += 1
                    self.frame_preview.emit(jpeg_bytes)
                    self._emit_stats()

                    st = frame_interval - (time.time() - frame_start)
                    if st > 0: time.sleep(st)

                cap.release()
            except Exception as e:
                self.error_occurred.emit(f"Video stream error: {e}")
                self._running = False

        self._thread = threading.Thread(target=run, daemon=True)
        self._thread.start()

    def _emit_stats(self):
        elapsed = time.time() - self._start_time
        if elapsed <= 0: return
        self.stats_updated.emit({
            "fps": self._total_frames / elapsed,
            "bitrate": (self._total_bytes * 8) / elapsed / 1_000_000,
            "frames": self._total_frames,
            "packets": self._total_packets,
            "bytes": self._total_bytes,
            "errors": self._total_errors,
        })

    def __del__(self):
        self.stop_sending()

    def stop_sending(self):
        self._running = False
        if self._thread and self._thread.is_alive():
            self._thread.join(timeout=2)
