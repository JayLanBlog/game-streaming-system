"""全局配置常量"""
import os

# Android SDK 路径
ANDROID_SDK_ROOT = r"D:\LenovoSoftstore\code-soft\sdk"
EMULATOR_EXE = os.path.join(ANDROID_SDK_ROOT, "emulator", "emulator.exe")
ADB_EXE = os.path.join(ANDROID_SDK_ROOT, "platform-tools", "adb.exe")
AAPT2_EXE = os.path.join(ANDROID_SDK_ROOT, "build-tools", "36.0.0", "aapt2.exe")

# AVD
DEFAULT_AVD = "Pixel"
AVD_BOOT_TIMEOUT = 120

# APK
APK_PATH = r"c:\Users\86178\.trae-cn\work\6a17859bffb3227e01d1045a\apk_build\app-signed.apk"
APP_PACKAGE = "com.gamestream.viewer"
APP_ACTIVITY = "com.gamestream.viewer.GameStreamActivity"

# 流传输
DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 9999
DEFAULT_MODE = "TCP"
DEFAULT_VIDEO_PATH = r"E:\AI\graph\game\solo_preview\test_recording.mp4"

# 编码参数默认值
DEFAULT_ENCODER = "NVENC"
DEFAULT_WIDTH = 1280
DEFAULT_HEIGHT = 720
DEFAULT_FPS = 60
DEFAULT_BITRATE = 12
DEFAULT_QP = 23
DEFAULT_GOP = 30
DEFAULT_MAX_B_FRAMES = 0
DEFAULT_TILE_COLS = 4
DEFAULT_TILE_ROWS = 4
DEFAULT_ZERO_LATENCY = True

# 性能采样
STATS_INTERVAL_MS = 100
CHART_WINDOW_SECS = 60
CHART_REFRESH_MS = 100

# 主题色
THEME_DARK_BG = "#1a1a2e"
THEME_ACCENT = "#4fc3f7"
THEME_SUCCESS = "#66bb6a"
THEME_WARNING = "#ffa726"
THEME_ERROR = "#ef5350"
