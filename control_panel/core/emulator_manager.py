"""模拟器生命周期管理"""
import subprocess
import time
from PySide6.QtCore import QObject, Signal

from config import settings


class EmulatorManager(QObject):
    status_changed = Signal(str)
    log_message = Signal(str)
    boot_progress = Signal(int)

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
        try:
            result = subprocess.run(
                [self._emulator, "-list-avds"],
                capture_output=True, text=True, timeout=10
            )
            avds = [line.strip() for line in result.stdout.strip().split("\n") if line.strip()]
            if not avds:
                import os
                avd_dir = os.path.expanduser("~/.android/avd")
                if os.path.exists(avd_dir):
                    avds = [f.replace(".ini", "") for f in os.listdir(avd_dir) if f.endswith(".ini")]
            return list(set(avds)) if avds else ["Pixel", "Pixel_7", "test_lg"]
        except Exception as e:
            self.log_message.emit(f"获取 AVD 列表失败: {e}")
            return ["Pixel", "Pixel_7", "test_lg"]

    def check_device(self):
        try:
            result = subprocess.run(
                [self._adb, "devices"],
                capture_output=True, text=True, timeout=5
            )
            return "emulator" in result.stdout and "device" in result.stdout
        except:
            return False

    def start_emulator(self, avd_name=None):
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

            for i in range(settings.AVD_BOOT_TIMEOUT):
                time.sleep(1)
                self.boot_progress.emit(int(i / settings.AVD_BOOT_TIMEOUT * 100))
                if i % 10 == 0:
                    self.log_message.emit(f"  等待模拟器启动... ({i}s)")
                if self.check_device():
                    self._status = "online"
                    self.status_changed.emit("online")
                    self.log_message.emit(f"模拟器启动成功! (耗时 {i+1}s)")
                    return True

            self._status = "error"
            self.status_changed.emit("error")
            self.log_message.emit("模拟器启动超时")
            return False

        except Exception as e:
            self._status = "error"
            self.status_changed.emit("error")
            self.log_message.emit(f"启动失败: {e}")
            return False

    def stop_emulator(self):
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
        apk = apk_path or settings.APK_PATH
        try:
            self.log_message.emit("正在安装 APK...")
            result = subprocess.run(
                [self._adb, "install", "-r", apk],
                capture_output=True, text=True, timeout=30
            )
            if "Success" in result.stdout:
                self.log_message.emit("APK 安装成功")
                return True
            else:
                self.log_message.emit(f"APK 安装: {result.stdout.strip()}")
                return "Success" in result.stdout
        except Exception as e:
            self.log_message.emit(f"APK 安装失败: {e}")
            return False

    def launch_app(self):
        try:
            result = subprocess.run(
                [self._adb, "shell", "am", "start",
                 "-n", f"{settings.APP_PACKAGE}/{settings.APP_ACTIVITY}"],
                capture_output=True, text=True, timeout=10
            )
            if "Error" not in result.stdout:
                self.log_message.emit("应用已启动")
                return True
            else:
                self.log_message.emit(f"启动异常: {result.stdout.strip()}")
                return False
        except Exception as e:
            self.log_message.emit(f"启动失败: {e}")
            return False

    def setup_port_forward(self, port=9999):
        try:
            subprocess.run(
                [self._adb, "forward", f"tcp:{port}", f"tcp:{port}"],
                capture_output=True, timeout=5
            )
            self.log_message.emit(f"端口转发 tcp:{port} -> emulator:{port}")
            return True
        except Exception as e:
            self.log_message.emit(f"端口转发失败: {e}")
            return False
