# Windows 游戏流调控面板 — 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 构建 PySide6 桌面调控面板，一键启动 Android 模拟器 → 安装 APK → 编码画面 → 实时传输 → 性能监控。

**Architecture:** 单进程 PySide6 应用，UI 层通过 Qt Signals 与业务逻辑层通信，底层通过 subprocess (adb/emulator)、ctypes (C++ DLL)、socket 适配外部工具。

**Tech Stack:** Python 3 + PySide6 + pyqtgraph + mss + numpy + Pillow + ctypes + socket

---

## 前置准备

- [ ] **Step 0: 安装 Python 依赖**

```powershell
pip install PySide6 pyqtgraph mss numpy Pillow
```

验证: `python -c "from PySide6.QtWidgets import QApplication; import pyqtgraph; import mss; import numpy; from PIL import Image; print('OK')"`

---

### Task 1: 项目骨架和入口

**Files:**
- Create: `control_panel/main.py`
- Create: `control_panel/config/settings.py`
- Create: `control_panel/config/__init__.py`
- Create: `control_panel/core/__init__.py`
- Create: `control_panel/ui/__init__.py`
- Create: `control_panel/ui/styles.py`

- [ ] **Step 1: 创建目录结构**

```powershell
New-Item -ItemType Directory -Force -Path "e:\AI\graph\game\game-stream-mobile\control_panel\config"
New-Item -ItemType Directory -Force -Path "e:\AI\graph\game\game-stream-mobile\control_panel\core"
New-Item -ItemType Directory -Force -Path "e:\AI\graph\game\game-stream-mobile\control_panel\ui"
```

- [ ] **Step 2: 写入 `config/settings.py` — 全局配置**

```python
"""全局配置常量"""
import os

# Android SDK 路径
ANDROID_SDK_ROOT = r"D:\LenovoSoftstore\code-soft\sdk"
EMULATOR_EXE = os.path.join(ANDROID_SDK_ROOT, "emulator", "emulator.exe")
ADB_EXE = os.path.join(ANDROID_SDK_ROOT, "platform-tools", "adb.exe")
AAPT2_EXE = os.path.join(ANDROID_SDK_ROOT, "build-tools", "36.0.0", "aapt2.exe")

# AVD
DEFAULT_AVD = "Pixel"
AVD_BOOT_TIMEOUT = 120  # 等待模拟器启动的最大秒数

# APK
APK_PATH = r"c:\Users\86178\.trae-cn\work\6a17859bffb3227e01d1045a\apk_build\app-signed.apk"
APP_PACKAGE = "com.gamestream.viewer"
APP_ACTIVITY = "com.gamestream.viewer.GameStreamActivity"

# 流传输
DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 9999
DEFAULT_MODE = "TCP"

# 编码参数默认值
DEFAULT_ENCODER = "NVENC"
DEFAULT_WIDTH = 1280
DEFAULT_HEIGHT = 720
DEFAULT_FPS = 60
DEFAULT_BITRATE = 12  # Mbps
DEFAULT_QP = 23
DEFAULT_GOP = 30
DEFAULT_MAX_B_FRAMES = 0
DEFAULT_TILE_COLS = 4
DEFAULT_TILE_ROWS = 4
DEFAULT_ZERO_LATENCY = True

# 性能采样
STATS_INTERVAL_MS = 100   # 统计采样间隔
CHART_WINDOW_SECS = 60    # 图表的 X 轴窗口
CHART_REFRESH_MS = 100    # 图表刷新间隔

# 主题色
THEME_DARK_BG = "#1a1a2e"
THEME_ACCENT = "#4fc3f7"
THEME_SUCCESS = "#66bb6a"
THEME_WARNING = "#ffa726"
THEME_ERROR = "#ef5350"
```

- [ ] **Step 3: 写入 `config/__init__.py`**

```python
from .settings import *
```

- [ ] **Step 4: 写入 `ui/styles.py` — QSS 暗色主题**

```python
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
```

- [ ] **Step 5: 写入 `main.py` — 入口**

```python
#!/usr/bin/env python3
"""GameStream 调控面板入口"""
import sys
import os

# 确保能找到 control_panel 包
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from PySide6.QtWidgets import QApplication
from PySide6.QtCore import Qt

from ui.main_window import MainWindow
from ui.styles import DARK_THEME


def main():
    app = QApplication(sys.argv)
    app.setStyleSheet(DARK_THEME)
    app.setApplicationName("GameStream Control Panel")
    
    window = MainWindow()
    window.setWindowTitle("🎮 GameStream — Windows 调控面板")
    window.resize(1280, 800)
    window.show()
    
    sys.exit(app.exec())


if __name__ == "__main__":
    main()
```

- [ ] **Step 6: 验证骨架可启动**

```powershell
cd e:\AI\graph\game\game-stream-mobile
python control_panel/main.py
```

预期: 出现空白主窗口（深色背景），无 Crash。Ctrl+C 退出。

---

### Task 2: 主窗口和标签页布局

**Files:**
- Create: `control_panel/ui/main_window.py`

- [ ] **Step 1: 写入 `main_window.py` — 主窗口框架 + 6 个标签页占位**

```python
"""主窗口 — 标签页容器"""
from PySide6.QtWidgets import (
    QMainWindow, QTabWidget, QWidget, QVBoxLayout,
    QStatusBar, QLabel
)
from PySide6.QtCore import Qt

# 暂时直接内联占位面板，后续替换为实际模块
class _PlaceholderPanel(QWidget):
    def __init__(self, title):
        super().__init__()
        layout = QVBoxLayout(self)
        label = QLabel(f"{title} — 开发中")
        label.setAlignment(Qt.AlignCenter)
        label.setStyleSheet("color: #888; font-size: 18px;")
        layout.addWidget(label)


class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()

        self.tab_widget = QTabWidget()
        self.setCentralWidget(self.tab_widget)

        # 占位面板（Task 3-8 逐个替换）
        self.tab_emulator = _PlaceholderPanel("📱 模拟器控制")
        self.tab_encoder = _PlaceholderPanel("🎬 编码器控制")
        self.tab_transport = _PlaceholderPanel("📡 传输控制")
        self.tab_performance = _PlaceholderPanel("📊 性能监控")
        self.tab_preview = _PlaceholderPanel("🖥️ 画面预览")
        self.tab_recorder = _PlaceholderPanel("💾 录制回放")

        self.tab_widget.addTab(self.tab_emulator, "📱 模拟器")
        self.tab_widget.addTab(self.tab_encoder, "🎬 编码器")
        self.tab_widget.addTab(self.tab_transport, "📡 传输")
        self.tab_widget.addTab(self.tab_performance, "📊 性能")
        self.tab_widget.addTab(self.tab_preview, "🖥️ 预览")
        self.tab_widget.addTab(self.tab_recorder, "💾 录制")

        # 状态栏
        self.status_bar = QStatusBar()
        self.setStatusBar(self.status_bar)
        self.status_label = QLabel("🟡 就绪 — 请配置参数后点击启动")
        self.status_bar.addWidget(self.status_label)
```

- [ ] **Step 2: 运行验证**

```powershell
python control_panel/main.py
```

预期: 带标签页的主窗口，6 个标签页各有"开发中"占位文字。

---

### Task 3: 模拟器管理器 (EmulatorManager)

**Files:**
- Create: `control_panel/core/emulator_manager.py`

- [ ] **Step 1: 写入 `emulator_manager.py`**

```python
"""模拟器生命周期管理"""
import subprocess
import time
import re
from PySide6.QtCore import QObject, Signal

from config import settings


class EmulatorManager(QObject):
    # 信号
    status_changed = Signal(str)       # "offline" | "starting" | "online" | "error"
    log_message = Signal(str)          # 日志消息
    boot_progress = Signal(int)        # 启动进度百分比

    def __init__(self, parent=None):
        super().__init__(parent)
        self._emulator_proc = None
        self._status = "offline"
        self._adb = settings.ADB_EXE
        self._emulator = settings.EMULATOR_EXE
        self._avd = settings.DEFAULT_AVD

    @property
    def status(self):
        return self._status

    def get_avd_list(self):
        """获取可用 AVD 列表"""
        try:
            result = subprocess.run(
                [self._emulator, "-list-avds"],
                capture_output=True, text=True, timeout=10
            )
            avds = [line.strip() for line in result.stdout.strip().split("\n") if line.strip()]
            if not avds:
                adb_avds = self._list_avds_from_config()
                avds.extend(adb_avds)
            return list(set(avds))
        except Exception as e:
            self.log_message.emit(f"获取 AVD 列表失败: {e}")
            return ["Pixel", "Pixel_7", "test_lg"]

    def _list_avds_from_config(self):
        """从 .android/avd 目录读取"""
        import os
        avd_dir = os.path.expanduser("~/.android/avd")
        if not os.path.exists(avd_dir):
            return []
        return [
            f.replace(".ini", "")
            for f in os.listdir(avd_dir)
            if f.endswith(".ini")
        ]

    def check_device(self):
        """检查模拟器是否已连接"""
        try:
            result = subprocess.run(
                [self._adb, "devices"],
                capture_output=True, text=True, timeout=5
            )
            if "emulator" in result.stdout and "device" in result.stdout:
                return True
            return False
        except:
            return False

    def start_emulator(self, avd_name=None):
        """启动模拟器"""
        if avd_name:
            self._avd = avd_name

        if self.check_device():
            self._status = "online"
            self.status_changed.emit("online")
            self.log_message.emit("模拟器已在线，无需启动")
            return True

        try:
            self._status = "starting"
            self.status_changed.emit("starting")
            self.log_message.emit(f"正在启动 AVD: {self._avd}...")

            self._emulator_proc = subprocess.Popen(
                [
                    self._emulator, "-avd", self._avd,
                    "-no-snapshot-load",
                    "-gpu", "swiftshader_indirect",
                    "-no-boot-anim"
                ],
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL
            )

            # 等待设备上线
            for i in range(settings.AVD_BOOT_TIMEOUT):
                time.sleep(1)
                self.boot_progress.emit(int(i / settings.AVD_BOOT_TIMEOUT * 100))
                if i % 10 == 0:
                    self.log_message.emit(f"  等待模拟器启动... ({i}s)")
                if self.check_device():
                    self._status = "online"
                    self.status_changed.emit("online")
                    self.log_message.emit(f"✅ 模拟器启动成功! (耗时 {i+1}s)")
                    return True

            self._status = "error"
            self.status_changed.emit("error")
            self.log_message.emit("❌ 模拟器启动超时")
            return False

        except Exception as e:
            self._status = "error"
            self.status_changed.emit("error")
            self.log_message.emit(f"❌ 启动失败: {e}")
            return False

    def stop_emulator(self):
        """停止模拟器"""
        try:
            subprocess.run(
                [self._adb, "-s", "emulator-5554", "emu", "kill"],
                capture_output=True, timeout=10
            )
        except:
            pass

        if self._emulator_proc:
            try:
                self._emulator_proc.terminate()
                self._emulator_proc.wait(timeout=5)
            except:
                self._emulator_proc.kill()

        self._emulator_proc = None
        self._status = "offline"
        self.status_changed.emit("offline")
        self.log_message.emit("模拟器已停止")

    def install_apk(self, apk_path=None):
        """安装 APK 到模拟器"""
        apk = apk_path or settings.APK_PATH
        try:
            self.log_message.emit(f"正在安装 APK...")
            result = subprocess.run(
                [self._adb, "install", "-r", apk],
                capture_output=True, text=True, timeout=30
            )
            if "Success" in result.stdout:
                self.log_message.emit("✅ APK 安装成功")
                return True
            else:
                self.log_message.emit(f"⚠️ APK 安装: {result.stdout.strip()}")
                return "Success" in result.stdout
        except Exception as e:
            self.log_message.emit(f"❌ APK 安装失败: {e}")
            return False

    def launch_app(self):
        """启动 GameStreamActivity"""
        try:
            result = subprocess.run(
                [self._adb, "shell", "am", "start",
                 "-n", f"{settings.APP_PACKAGE}/{settings.APP_ACTIVITY}"],
                capture_output=True, text=True, timeout=10
            )
            if "Error" not in result.stdout:
                self.log_message.emit("✅ 应用已启动")
                return True
            else:
                self.log_message.emit(f"⚠️ 启动异常: {result.stdout.strip()}")
                return False
        except Exception as e:
            self.log_message.emit(f"❌ 启动失败: {e}")
            return False

    def setup_port_forward(self, port=9999):
        """设置 adb 端口转发"""
        try:
            subprocess.run(
                [self._adb, "forward", f"tcp:{port}", f"tcp:{port}"],
                capture_output=True, timeout=5
            )
            self.log_message.emit(f"✅ 端口转发 tcp:{port} → emulator:{port}")
            return True
        except Exception as e:
            self.log_message.emit(f"❌ 端口转发失败: {e}")
            return False
```

---

### Task 4: 流发送器 (StreamSender)

**Files:**
- Create: `control_panel/core/stream_sender.py`

- [ ] **Step 1: 写入 `stream_sender.py`**

```python
"""网络流发送器 — TCP/UDP 封装"""
import socket
import struct
import time
import threading
from PySide6.QtCore import QObject, Signal


class StreamSender(QObject):
    # 信号
    packet_sent = Signal(int, int, int)  # frame_id, data_size, timestamp_us
    stats_updated = Signal(dict)          # {fps, bitrate, bytes_sent, packets, errors}
    error_occurred = Signal(str)
    connection_changed = Signal(bool)

    HEADER_SIZE = 24  # TilePacketHeader

    def __init__(self, parent=None):
        super().__init__(parent)
        self._sock = None
        self._connected = False
        self._running = False
        self._thread = None

        # 统计
        self._total_frames = 0
        self._total_packets = 0
        self._total_bytes = 0
        self._total_errors = 0
        self._start_time = 0

    @property
    def connected(self):
        return self._connected

    def connect(self, host="127.0.0.1", port=9999, mode="TCP"):
        """建立连接"""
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
            self.error_occurred.emit(f"连接失败: {e}")
            return False

    def disconnect(self):
        """断开连接"""
        self._running = False
        if self._sock:
            try:
                self._sock.close()
            except:
                pass
        self._sock = None
        self._connected = False
        self.connection_changed.emit(False)

    @staticmethod
    def build_packet(frame_id, tile_index, tile_col, tile_row, flags, data):
        """构建 24 字节头 + 数据的完整包"""
        timestamp_us = int(time.time() * 1_000_000)
        header = struct.pack(
            "<IHHHHIQ",
            frame_id, tile_index, tile_col, tile_row,
            flags, len(data), timestamp_us
        )
        return header + data

    def send_packet(self, frame_id, tile_index, tile_col, tile_row, flags, data):
        """发送单个瓦片数据包"""
        if not self._connected or self._sock is None:
            return False
        try:
            packet = self.build_packet(frame_id, tile_index, tile_col, tile_row, flags, data)
            self._sock.sendall(packet)
            self._total_packets += 1
            self._total_bytes += len(packet)
            self.packet_sent.emit(frame_id, len(packet), int(time.time() * 1_000_000))
            return True
        except Exception as e:
            self._total_errors += 1
            return False

    def send_test_frames(self, frame_count=300, fps=60, tile_cols=4, tile_rows=4):
        """后台线程：发送测试帧数据流"""
        self._running = True
        self._start_time = time.time()
        self._total_frames = 0
        self._total_packets = 0
        self._total_bytes = 0
        self._total_errors = 0

        def run():
            frame_interval = 1.0 / fps
            for frame_id in range(frame_count):
                if not self._running:
                    break

                frame_start = time.time()
                is_keyframe = (frame_id % 30 == 0)

                for row in range(tile_rows):
                    for col in range(tile_cols):
                        tile_index = row * tile_cols + col
                        flags = 0x01 if is_keyframe else 0x00
                        if is_keyframe:
                            data = bytes([0x00, 0x00, 0x00, 0x01, 0x65] + [0x88] * 100)
                        else:
                            data = bytes([0x00, 0x00, 0x00, 0x01, 0x41] + [0x99] * 50)
                        self.send_packet(frame_id, tile_index, col, row, flags, data)

                self._total_frames += 1

                # 发布统计
                elapsed = time.time() - self._start_time
                if elapsed > 0:
                    stats = {
                        "fps": self._total_frames / elapsed,
                        "bitrate": (self._total_bytes * 8) / elapsed / 1_000_000,
                        "frames": self._total_frames,
                        "packets": self._total_packets,
                        "bytes": self._total_bytes,
                        "errors": self._total_errors,
                    }
                    self.stats_updated.emit(stats)

                # 帧率控制
                sleep_time = frame_interval - (time.time() - frame_start)
                if sleep_time > 0:
                    time.sleep(sleep_time)

        self._thread = threading.Thread(target=run, daemon=True)
        self._thread.start()

    def stop_sending(self):
        """停止发送"""
        self._running = False
```

---

### Task 5: 统计采集器 (StatsCollector)

**Files:**
- Create: `control_panel/core/stats_collector.py`

- [ ] **Step 1: 写入 `stats_collector.py`**

```python
"""实时统计采集器"""
import time
import threading
import collections
from PySide6.QtCore import QObject, Signal


class StatsSnapshot:
    """统计快照"""
    def __init__(self):
        self.timestamp = time.time()
        self.fps = 0.0
        self.bitrate = 0.0      # Mbps
        self.latency_ms = 0.0
        self.packet_loss = 0.0  # %
        self.frames_total = 0
        self.packets_total = 0
        self.bytes_total = 0
        self.errors_total = 0


class StatsCollector(QObject):
    """采集并聚合传输统计，提供历史窗口供图表消费"""

    snapshot_ready = Signal(object)  # StatsSnapshot

    def __init__(self, parent=None):
        super().__init__(parent)
        self._history = collections.deque(maxlen=3600)  # 最多 60s @ 60 采样/s
        self._running = False
        self._interval = 0.1  # 100ms 采样
        self._thread = None

    def start(self):
        self._running = True
        self._thread = threading.Thread(target=self._loop, daemon=True)
        self._thread.start()

    def stop(self):
        self._running = False

    def _loop(self):
        while self._running:
            snapshot = StatsSnapshot()
            self._history.append(snapshot)
            self.snapshot_ready.emit(snapshot)
            time.sleep(self._interval)

    def update_from_stream(self, stats_dict):
        """从 StreamSender 的统计更新最新快照"""
        if not self._history:
            return
        latest = self._history[-1]
        latest.fps = stats_dict.get("fps", 0)
        latest.bitrate = stats_dict.get("bitrate", 0)
        latest.frames_total = stats_dict.get("frames", 0)
        latest.packets_total = stats_dict.get("packets", 0)
        latest.bytes_total = stats_dict.get("bytes", 0)
        latest.errors_total = stats_dict.get("errors", 0)

    def get_recent(self, seconds=60):
        """获取最近 N 秒内的快照列表（供图表绘制）"""
        now = time.time()
        return [s for s in self._history if now - s.timestamp <= seconds]

    def get_latest(self):
        """获取最新快照"""
        return self._history[-1] if self._history else StatsSnapshot()
```

---

### Task 6: 控制器 (Controller)

**Files:**
- Create: `control_panel/core/controller.py`

- [ ] **Step 1: 写入 `controller.py`**

```python
"""主控制器 — 协调各模块"""
from PySide6.QtCore import QObject, Signal

from core.emulator_manager import EmulatorManager
from core.stream_sender import StreamSender
from core.stats_collector import StatsCollector


class Controller(QObject):
    """调控面板中央控制器"""

    # 全局状态信号
    global_status = Signal(str)  # 状态描述文本
    streaming_started = Signal()
    streaming_stopped = Signal()

    def __init__(self, parent=None):
        super().__init__(parent)

        # 子模块
        self.emulator = EmulatorManager(self)
        self.sender = StreamSender(self)
        self.stats = StatsCollector(self)

        # 配置
        self._config = {
            "encoder": "NVENC",
            "width": 1280,
            "height": 720,
            "fps": 60,
            "bitrate": 12,
            "qp": 23,
            "gop": 30,
            "max_b_frames": 0,
            "tile_cols": 4,
            "tile_rows": 4,
            "zero_latency": True,
        }

        # 连线：sender stats → stats collector
        self.sender.stats_updated.connect(self._on_stream_stats)

    def update_config(self, key, value):
        """更新编码/传输配置"""
        self._config[key] = value

    def get_config(self, key=None):
        """获取配置"""
        if key:
            return self._config.get(key)
        return dict(self._config)

    def start_all(self):
        """一键启动完整流程"""
        self.global_status.emit("🚀 正在启动...")

        # 1. 确保模拟器运行
        if not self.emulator.check_device():
            self.global_status.emit("📱 启动模拟器...")
            self.emulator.start_emulator()

        if not self.emulator.check_device():
            self.global_status.emit("❌ 模拟器未就绪")
            return False

        # 2. 设置端口转发
        self.emulator.setup_port_forward()

        # 3. 安装 APK
        self.global_status.emit("📦 安装 APK...")
        self.emulator.install_apk()

        # 4. 启动应用
        self.global_status.emit("▶️ 启动应用...")
        self.emulator.launch_app()

        # 5. 连接并开始发送
        self.global_status.emit("📡 连接并发送...")
        if self.sender.connect():
            self.stats.start()
            self.sender.send_test_frames(
                frame_count=999999,  # 持续发送
                fps=self._config["fps"],
                tile_cols=self._config["tile_cols"],
                tile_rows=self._config["tile_rows"],
            )
            self.streaming_started.emit()
            self.global_status.emit("🟢 流传输中...")
            return True
        else:
            self.global_status.emit("❌ 连接失败")
            return False

    def stop_all(self):
        """停止一切"""
        self.sender.stop_sending()
        self.sender.disconnect()
        self.stats.stop()
        self.streaming_stopped.emit()
        self.global_status.emit("⏹️ 已停止")

    def _on_stream_stats(self, stats_dict):
        """转发流统计到 StatsCollector"""
        self.stats.update_from_stream(stats_dict)
```

---

### Task 7: 模拟器面板 UI

**Files:**
- Create: `control_panel/ui/emulator_panel.py`
- Modify: `control_panel/ui/main_window.py`

- [ ] **Step 1: 写入 `emulator_panel.py`**

```python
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

        # ── 控制按钮行 ──
        ctrl_layout = QHBoxLayout()

        self.avd_combo = QComboBox()
        self.avd_combo.addItems(self._mgr.get_avd_list())
        ctrl_layout.addWidget(QLabel("AVD:"))
        ctrl_layout.addWidget(self.avd_combo)

        self.btn_start_emu = QPushButton("▶ 启动模拟器")
        self.btn_start_emu.clicked.connect(self._on_start_emu)
        ctrl_layout.addWidget(self.btn_start_emu)

        self.btn_stop_emu = QPushButton("⏹ 停止模拟器")
        self.btn_stop_emu.clicked.connect(self._mgr.stop_emulator)
        ctrl_layout.addWidget(self.btn_stop_emu)

        layout.addLayout(ctrl_layout)

        # ── APK / App 操作行 ──
        apk_layout = QHBoxLayout()

        self.btn_install_apk = QPushButton("📦 安装 APK")
        self.btn_install_apk.clicked.connect(self._mgr.install_apk)
        apk_layout.addWidget(self.btn_install_apk)

        self.btn_launch_app = QPushButton("▶ 启动 App")
        self.btn_launch_app.clicked.connect(self._mgr.launch_app)
        apk_layout.addWidget(self.btn_launch_app)

        apk_layout.addStretch()

        layout.addLayout(apk_layout)

        # ── 状态行 ──
        status_layout = QHBoxLayout()
        status_layout.addWidget(QLabel("状态:"))
        self.status_label = QLabel("🔴 离线")
        self.status_label.setObjectName("statusOffline")
        status_layout.addWidget(self.status_label)
        status_layout.addStretch()
        layout.addLayout(status_layout)

        # ── 日志 ──
        log_group = QGroupBox("ADB 日志")
        log_lyt = QVBoxLayout(log_group)
        self.log_view = QPlainTextEdit()
        self.log_view.setReadOnly(True)
        self.log_view.setMaximumBlockCount(500)
        log_lyt.addWidget(self.log_view)
        layout.addWidget(log_group)

        # ── 连线信号 ──
        self._mgr.status_changed.connect(self._on_status)
        self._mgr.log_message.connect(self._append_log)

    def _on_start_emu(self):
        avd = self.avd_combo.currentText() if self.avd_combo.count() > 0 else "Pixel"
        self._mgr.start_emulator(avd)

    def _on_status(self, status):
        status_map = {
            "online": ("🟢 在线", "statusOnline"),
            "offline": ("🔴 离线", "statusOffline"),
            "starting": ("🟡 启动中...", "statusStarting"),
            "error": ("🔴 错误", "statusOffline"),
        }
        text, obj_name = status_map.get(status, ("❓ 未知", ""))
        self.status_label.setText(text)
        self.status_label.setObjectName(obj_name)
        # 刷新样式
        self.status_label.style().unpolish(self.status_label)
        self.status_label.style().polish(self.status_label)

    def _append_log(self, msg):
        self.log_view.appendPlainText(msg)
```

- [ ] **Step 2: 更新 `main_window.py` 集成 EmulatorPanel**

将之前的占位替换为：

```python
# 顶部导入添加
from core.emulator_manager import EmulatorManager
from ui.emulator_panel import EmulatorPanel

# __init__ 中修改
class MainWindow(QMainWindow):
    def __init__(self):
        super().__init__()

        # 先创建管理器
        self.emulator_mgr = EmulatorManager(self)

        self.tab_widget = QTabWidget()
        self.setCentralWidget(self.tab_widget)

        self.tab_emulator = EmulatorPanel(self.emulator_mgr)
        self.tab_encoder = _PlaceholderPanel("🎬 编码器控制")
        self.tab_transport = _PlaceholderPanel("📡 传输控制")
        self.tab_performance = _PlaceholderPanel("📊 性能监控")
        self.tab_preview = _PlaceholderPanel("🖥️ 画面预览")
        self.tab_recorder = _PlaceholderPanel("💾 录制回放")
        # ... addTab 同前 ...
```

- [ ] **Step 3: 验证模拟器面板可交互**

```powershell
python control_panel/main.py
```

预期: 模拟器面板有 AVD 下拉框、启动/停止按钮、日志区域。

---

### Task 8: 编码器面板 + 传输面板 + 性能面板 + 预览面板 + 录制面板

使用 `superpowers:dispatching-parallel-agents` 并行创建 5 个面板文件。

### Task 8a: 编码器面板

**Files:**
- Create: `control_panel/ui/encoder_panel.py`

- [ ] **写入 encoder_panel.py**

```python
"""编码器参数面板"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGridLayout, QGroupBox,
    QComboBox, QSpinBox, QDoubleSpinBox, QSlider, QCheckBox,
    QLabel, QPushButton
)
from PySide6.QtCore import Qt
from config import settings


class EncoderPanel(QWidget):
    def __init__(self, controller, parent=None):
        super().__init__(parent)
        self._ctrl = controller

        layout = QVBoxLayout(self)

        # ── 编码器选择 ──
        enc_lyt = QHBoxLayout()
        enc_lyt.addWidget(QLabel("编码器:"))
        self.encoder_combo = QComboBox()
        self.encoder_combo.addItems(["NVENC", "CPU", "AMF", "QSV"])
        self.encoder_combo.currentTextChanged.connect(
            lambda v: self._ctrl.update_config("encoder", v)
        )
        enc_lyt.addWidget(self.encoder_combo)
        enc_lyt.addStretch()
        layout.addLayout(enc_lyt)

        # ── 参数网格 ──
        grid = QGridLayout()

        # 分辨率
        grid.addWidget(QLabel("分辨率:"), 0, 0)
        self.spin_w = QSpinBox()
        self.spin_w.setRange(320, 3840)
        self.spin_w.setSingleStep(2)
        self.spin_w.setValue(settings.DEFAULT_WIDTH)
        self.spin_w.valueChanged.connect(lambda v: self._ctrl.update_config("width", v))
        grid.addWidget(self.spin_w, 0, 1)
        grid.addWidget(QLabel("×"), 0, 2)
        self.spin_h = QSpinBox()
        self.spin_h.setRange(320, 3840)
        self.spin_h.setSingleStep(2)
        self.spin_h.setValue(settings.DEFAULT_HEIGHT)
        self.spin_h.valueChanged.connect(lambda v: self._ctrl.update_config("height", v))
        grid.addWidget(self.spin_h, 0, 3)

        # 帧率
        grid.addWidget(QLabel("帧率:"), 1, 0)
        self.fps_slider = QSlider(Qt.Horizontal)
        self.fps_slider.setRange(1, 240)
        self.fps_slider.setValue(settings.DEFAULT_FPS)
        grid.addWidget(self.fps_slider, 1, 1, 1, 2)
        self.fps_spin = QSpinBox()
        self.fps_spin.setRange(1, 240)
        self.fps_spin.setValue(settings.DEFAULT_FPS)
        self.fps_spin.valueChanged.connect(self.fps_slider.setValue)
        self.fps_slider.valueChanged.connect(self.fps_spin.setValue)
        self.fps_slider.valueChanged.connect(
            lambda v: self._ctrl.update_config("fps", v)
        )
        grid.addWidget(self.fps_spin, 1, 3)

        # 码率
        grid.addWidget(QLabel("码率 (Mbps):"), 2, 0)
        self.bitrate_slider = QSlider(Qt.Horizontal)
        self.bitrate_slider.setRange(5, 500)
        self.bitrate_slider.setValue(settings.DEFAULT_BITRATE * 10)
        grid.addWidget(self.bitrate_slider, 2, 1, 1, 2)
        self.bitrate_spin = QDoubleSpinBox()
        self.bitrate_spin.setRange(0.5, 50)
        self.bitrate_spin.setSingleStep(0.5)
        self.bitrate_spin.setValue(settings.DEFAULT_BITRATE)
        self.bitrate_spin.valueChanged.connect(
            lambda v: self.bitrate_slider.setValue(int(v * 10))
        )
        self.bitrate_slider.valueChanged.connect(
            lambda v: self.bitrate_spin.setValue(v / 10.0)
        )
        self.bitrate_slider.valueChanged.connect(
            lambda v: self._ctrl.update_config("bitrate", v / 10.0)
        )
        grid.addWidget(self.bitrate_spin, 2, 3)

        # QP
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
        self.qp_slider.valueChanged.connect(
            lambda v: self._ctrl.update_config("qp", v)
        )
        grid.addWidget(self.qp_spin, 3, 3)

        # GOP
        grid.addWidget(QLabel("GOP:"), 4, 0)
        self.gop_spin = QSpinBox()
        self.gop_spin.setRange(1, 300)
        self.gop_spin.setValue(settings.DEFAULT_GOP)
        self.gop_spin.valueChanged.connect(lambda v: self._ctrl.update_config("gop", v))
        grid.addWidget(self.gop_spin, 4, 1)

        # 瓦片列
        grid.addWidget(QLabel("瓦片列:"), 4, 2)
        self.tile_cols_spin = QSpinBox()
        self.tile_cols_spin.setRange(1, 8)
        self.tile_cols_spin.setValue(settings.DEFAULT_TILE_COLS)
        self.tile_cols_spin.valueChanged.connect(lambda v: self._ctrl.update_config("tile_cols", v))
        grid.addWidget(self.tile_cols_spin, 4, 3)

        # 瓦片行
        grid.addWidget(QLabel("瓦片行:"), 5, 0)
        self.tile_rows_spin = QSpinBox()
        self.tile_rows_spin.setRange(1, 8)
        self.tile_rows_spin.setValue(settings.DEFAULT_TILE_ROWS)
        self.tile_rows_spin.valueChanged.connect(lambda v: self._ctrl.update_config("tile_rows", v))
        grid.addWidget(self.tile_rows_spin, 5, 1)

        # 零延迟
        self.zero_latency_cb = QCheckBox("零延迟模式")
        self.zero_latency_cb.setChecked(settings.DEFAULT_ZERO_LATENCY)
        self.zero_latency_cb.toggled.connect(
            lambda v: self._ctrl.update_config("zero_latency", v)
        )
        grid.addWidget(self.zero_latency_cb, 5, 2, 1, 2)

        layout.addLayout(grid)

        # ── 预设 ──
        preset_lyt = QHBoxLayout()
        preset_lyt.addWidget(QLabel("预设:"))
        self.preset_combo = QComboBox()
        self.preset_combo.addItems(["自定义", "低延迟", "均衡", "高质量"])
        self.preset_combo.currentTextChanged.connect(self._on_preset)
        preset_lyt.addWidget(self.preset_combo)
        preset_lyt.addStretch()
        layout.addLayout(preset_lyt)

        layout.addStretch()

    def _on_preset(self, name):
        presets = {
            "低延迟": {"fps": 120, "bitrate": 8, "qp": 28, "gop": 60},
            "均衡": {"fps": 60, "bitrate": 12, "qp": 23, "gop": 30},
            "高质量": {"fps": 30, "bitrate": 25, "qp": 18, "gop": 15},
        }
        if name in presets:
            p = presets[name]
            self.fps_slider.setValue(p["fps"])
            self.bitrate_slider.setValue(p["bitrate"] * 10)
            self.qp_slider.setValue(p["qp"])
            self.gop_spin.setValue(p["gop"])
```

### Task 8b: 传输面板

**Files:**
- Create: `control_panel/ui/transport_panel.py`

- [ ] **写入 transport_panel.py**

```python
"""传输控制面板"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
    QPushButton, QLabel, QLineEdit, QSpinBox, QComboBox
)
from PySide6.QtCore import Qt
from config import settings


class TransportPanel(QWidget):
    def __init__(self, controller, parent=None):
        super().__init__(parent)
        self._ctrl = controller

        layout = QVBoxLayout(self)

        # ── 目标地址 ──
        addr_lyt = QHBoxLayout()
        addr_lyt.addWidget(QLabel("目标:"))
        self.host_edit = QLineEdit(settings.DEFAULT_HOST)
        addr_lyt.addWidget(self.host_edit)
        addr_lyt.addWidget(QLabel("端口:"))
        self.port_spin = QSpinBox()
        self.port_spin.setRange(1024, 65535)
        self.port_spin.setValue(settings.DEFAULT_PORT)
        addr_lyt.addWidget(self.port_spin)
        layout.addLayout(addr_lyt)

        # ── 传输模式 ──
        mode_lyt = QHBoxLayout()
        mode_lyt.addWidget(QLabel("模式:"))
        self.mode_combo = QComboBox()
        self.mode_combo.addItems(["TCP", "UDP"])
        mode_lyt.addWidget(self.mode_combo)
        mode_lyt.addStretch()
        layout.addLayout(mode_lyt)

        # ── 连接状态 ──
        status_lyt = QHBoxLayout()
        status_lyt.addWidget(QLabel("连接状态:"))
        self.status_label = QLabel("⚪ 未连接")
        status_lyt.addWidget(self.status_label)
        status_lyt.addStretch()
        layout.addLayout(status_lyt)

        # ── 发送统计 ──
        stats_group = QGroupBox("发送统计")
        stats_lyt = QVBoxLayout(stats_group)
        self.stats_label = QLabel("包: 0 | 帧: 0 | 数据: 0 KB | 错误: 0")
        stats_lyt.addWidget(self.stats_label)
        layout.addWidget(stats_group)

        # ── 启动/停止 (大海) ──
        btn_lyt = QHBoxLayout()
        self.btn_start = QPushButton("🚀 一键启动")
        self.btn_start.setObjectName("startBtn")
        self.btn_start.clicked.connect(self._ctrl.start_all)
        btn_lyt.addWidget(self.btn_start)

        self.btn_stop = QPushButton("⏹ 停止")
        self.btn_stop.setObjectName("stopBtn")
        self.btn_stop.clicked.connect(self._ctrl.stop_all)
        self.btn_stop.setEnabled(False)
        btn_lyt.addWidget(self.btn_stop)

        layout.addLayout(btn_lyt)
        layout.addStretch()

        # ── 连线 ──
        self._ctrl.sender.connection_changed.connect(self._on_connection)
        self._ctrl.sender.stats_updated.connect(self._on_stats)
        self._ctrl.streaming_started.connect(self._on_streaming)
        self._ctrl.streaming_stopped.connect(self._on_stopped)

    def _on_connection(self, connected):
        self.status_label.setText("🟢 已连接" if connected else "⚪ 未连接")

    def _on_stats(self, data):
        self.stats_label.setText(
            f"包: {data['packets']} | 帧: {data['frames']} | "
            f"数据: {data['bytes']/1024:.1f} KB | 错误: {data['errors']}"
        )

    def _on_streaming(self):
        self.btn_start.setEnabled(False)
        self.btn_stop.setEnabled(True)

    def _on_stopped(self):
        self.btn_start.setEnabled(True)
        self.btn_stop.setEnabled(False)
```

### Task 8c: 性能面板

**Files:**
- Create: `control_panel/ui/performance_panel.py`

- [ ] **写入 performance_panel.py**

```python
"""性能监控面板 — pyqtgraph 实时曲线"""
import time
import pyqtgraph as pg
from PySide6.QtWidgets import QWidget, QVBoxLayout
from PySide6.QtCore import QTimer
import numpy as np


class PerformancePanel(QWidget):
    def __init__(self, stats_collector, parent=None):
        super().__init__(parent)
        self._stats = stats_collector

        layout = QVBoxLayout(self)

        # 配置 pyqtgraph
        pg.setConfigOption("background", "#16213e")
        pg.setConfigOption("foreground", "#e0e0e0")

        self.graph_widget = pg.GraphicsLayoutWidget()

        # FPS 图
        self.fps_plot = self.graph_widget.addPlot(row=0, col=0, title="FPS")
        self.fps_plot.setLabel("left", "FPS")
        self.fps_plot.setYRange(0, 120)
        self.fps_curve = self.fps_plot.plot(pen=pg.mkPen("#4fc3f7", width=2))

        # 码率图
        self.bitrate_plot = self.graph_widget.addPlot(row=0, col=1, title="Bitrate (Mbps)")
        self.bitrate_plot.setLabel("left", "Mbps")
        self.bitrate_plot.setYRange(0, 50)
        self.bitrate_curve = self.bitrate_plot.plot(pen=pg.mkPen("#66bb6a", width=2))

        # 延迟图
        self.latency_plot = self.graph_widget.addPlot(row=1, col=0, title="Latency (ms)")
        self.latency_plot.setLabel("left", "ms")
        self.latency_plot.setYRange(0, 200)
        self.latency_curve = self.latency_plot.plot(pen=pg.mkPen("#ffa726", width=2))

        # 丢包率图
        self.loss_plot = self.graph_widget.addPlot(row=1, col=1, title="Packet Loss (%)")
        self.loss_plot.setLabel("left", "%")
        self.loss_plot.setYRange(0, 10)
        self.loss_curve = self.loss_plot.plot(pen=pg.mkPen("#ef5350", width=2))

        layout.addWidget(self.graph_widget)

        # 定时刷新图表
        self._timer = QTimer()
        self._timer.timeout.connect(self._refresh)
        self._timer.start(100)

        self._start_time = time.time()

    def _refresh(self):
        snapshots = self._stats.get_recent(60)
        if not snapshots:
            return

        now = time.time()
        times = [now - s.timestamp for s in snapshots]  # x: 相对秒数（过去的）
        fps_vals = [s.fps for s in snapshots]
        br_vals = [s.bitrate for s in snapshots]
        lat_vals = [s.latency_ms for s in snapshots]
        loss_vals = [s.packet_loss for s in snapshots]

        if times:
            self.fps_curve.setData(times, fps_vals)
            self.bitrate_curve.setData(times, br_vals)
            self.latency_curve.setData(times, lat_vals)
            self.loss_curve.setData(times, loss_vals)
```

### Task 8d: 画面预览面板

**Files:**
- Create: `control_panel/ui/preview_panel.py`

- [ ] **写入 preview_panel.py**

```python
"""画面预览面板"""
import mss
import numpy as np
from PySide6.QtWidgets import QWidget, QVBoxLayout, QLabel, QHBoxLayout
from PySide6.QtGui import QPixmap, QImage, QPainter, QPen, QColor
from PySide6.QtCore import QTimer, Qt


class PreviewPanel(QWidget):
    def __init__(self, controller, parent=None):
        super().__init__(parent)
        self._ctrl = controller

        layout = QVBoxLayout(self)

        # 预览图片
        self.image_label = QLabel("等待流传输...")
        self.image_label.setAlignment(Qt.AlignCenter)
        self.image_label.setStyleSheet("background-color: #0d1117; border: 1px solid #2a2a4a; border-radius: 4px;")
        self.image_label.setMinimumSize(320, 180)
        layout.addWidget(self.image_label)

        # 提示
        info_lyt = QHBoxLayout()
        info_lyt.addWidget(QLabel("缩略图预览 (320×180)，叠加瓦片网格"))
        info_lyt.addStretch()
        layout.addLayout(info_lyt)

        # 定时截图
        self._timer = QTimer()
        self._timer.timeout.connect(self._capture)
        self._sct = mss.mss()

    def start_preview(self):
        self._timer.start(200)  # 5 FPS 缩略图

    def stop_preview(self):
        self._timer.stop()

    def _capture(self):
        try:
            monitor = self._sct.monitors[1]  # 主显示器
            img = self._sct.grab(monitor)

            # 转换为 QImage
            qimg = QImage(img.bgra, img.width, img.height, QImage.Format_RGBA8888)

            # 缩放到 320×180
            pixmap = QPixmap.fromImage(qimg).scaled(
                320, 180, Qt.KeepAspectRatio, Qt.SmoothTransformation
            )

            # 叠加瓦片网格
            painter = QPainter(pixmap)
            pen = QPen(QColor(79, 195, 247, 120))
            pen.setWidth(1)
            painter.setPen(pen)

            tile_cols = self._ctrl.get_config("tile_cols")
            tile_rows = self._ctrl.get_config("tile_rows")
            tw = 320 // tile_cols
            th = 180 // tile_rows

            for r in range(tile_rows + 1):
                painter.drawLine(0, r * th, 320, r * th)
            for c in range(tile_cols + 1):
                painter.drawLine(c * tw, 0, c * tw, 180)

            painter.end()

            self.image_label.setPixmap(pixmap)
        except Exception:
            pass
```

### Task 8e: 录制回放面板

**Files:**
- Create: `control_panel/ui/recorder_panel.py`

- [ ] **写入 recorder_panel.py**

```python
"""录制回放面板"""
from PySide6.QtWidgets import (
    QWidget, QVBoxLayout, QHBoxLayout, QGroupBox,
    QPushButton, QLabel
)


class RecorderPanel(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)

        layout = QVBoxLayout(self)

        # ── 录制状态 ──
        rec_group = QGroupBox("录制控制")
        rec_lyt = QVBoxLayout(rec_group)
        rec_btn_lyt = QHBoxLayout()

        self.btn_record = QPushButton("🔴 开始录制")
        rec_btn_lyt.addWidget(self.btn_record)

        self.rec_status = QLabel("未录制")
        rec_btn_lyt.addWidget(self.rec_status)
        rec_btn_lyt.addStretch()
        rec_lyt.addLayout(rec_btn_lyt)
        layout.addWidget(rec_group)

        # ── 回放 ──
        play_group = QGroupBox("回放控制")
        play_lyt = QVBoxLayout(play_group)
        play_btn_lyt = QHBoxLayout()

        self.btn_load = QPushButton("📂 打开文件")
        play_btn_lyt.addWidget(self.btn_load)

        self.btn_play = QPushButton("▶ 回放")
        play_btn_lyt.addWidget(self.btn_play)

        play_btn_lyt.addStretch()
        play_lyt.addLayout(play_btn_lyt)

        self.file_label = QLabel("未选择文件")
        play_lyt.addWidget(self.file_label)

        layout.addWidget(play_group)
        layout.addStretch()
```

---

### Task 9: 整合所有面板到主窗口

**Files:**
- Modify: `control_panel/ui/main_window.py`

- [ ] **Step 1: 重写 `main_window.py` — 整合所有面板**

```python
"""主窗口 — 标签页容器"""
from PySide6.QtWidgets import (
    QMainWindow, QTabWidget, QWidget, QVBoxLayout,
    QStatusBar, QLabel, QPushButton, QHBoxLayout
)
from PySide6.QtCore import Qt

from core.emulator_manager import EmulatorManager
from core.stream_sender import StreamSender
from core.stats_collector import StatsCollector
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

        # 创建核心模块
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

        self.tab_widget.addTab(self.tab_emulator, "📱 模拟器")
        self.tab_widget.addTab(self.tab_encoder, "🎬 编码器")
        self.tab_widget.addTab(self.tab_transport, "📡 传输")
        self.tab_widget.addTab(self.tab_performance, "📊 性能")
        self.tab_widget.addTab(self.tab_preview, "🖥️ 预览")
        self.tab_widget.addTab(self.tab_recorder, "💾 录制")

        # 流状态监听
        self.controller.streaming_started.connect(self._on_stream_started)
        self.controller.streaming_stopped.connect(self._on_stream_stopped)

        # 状态栏
        self.status_bar = QStatusBar()
        self.setStatusBar(self.status_bar)
        self.status_label = QLabel("🟡 就绪 — 请配置参数后点击「📡 传输」页的「一键启动」")
        self.status_bar.addWidget(self.status_label)
        self.controller.global_status.connect(self.status_label.setText)

    def _on_stream_started(self):
        self.tab_preview.start_preview()

    def _on_stream_stopped(self):
        self.tab_preview.stop_preview()
```

---

### Task 10: 端到端验证

- [ ] **Step 1: 从 GUI 启动完整流程**

```powershell
cd e:\AI\graph\game\game-stream-mobile
python control_panel/main.py
```

操作步骤：
1. 查看 📱 模拟器 标签 — AVD 选择 "Pixel"，点击 "启动模拟器"
2. 等待日志显示 "✅ 模拟器启动成功!"
3. 点击 "安装 APK"，等待 "✅ APK 安装成功"
4. 点击 "启动 App"
5. 切换到 🎬 编码器 标签 — 调整参数（或保持默认）
6. 切换到 📡 传输 标签 — 点击 "🚀 一键启动"
7. 切换到 📊 性能 标签 — 观察 FPS/码率实时曲线
8. 切换到 🖥️ 预览 标签 — 观察屏幕缩略图 + 瓦片网格
9. 查看模拟器窗口 — 应看到 4×4 彩色瓦片动态更新

预期结果：所有面板正常交互，流数据实时传输，模拟器显示彩色画面。

- [ ] **Step 2: 提交代码**

```bash
git add control_panel/
git commit -m "feat: add Windows control panel with PySide6 GUI"
```
