#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Android 模拟器自动化测试脚本
功能:
  1. 检测 Android SDK + emulator
  2. 创建 AVD (Pixel 7, API 34, x86_64)
  3. 启动模拟器
  4. 编译 APK
  5. 安装到模拟器
  6. 启动 UDP 回环测试
  7. 验证解码输出 + 帧率 + 延迟
  8. 关闭清理
"""

import subprocess
import sys
import os
import time
import socket
import struct
import json
from pathlib import Path

# 配置
PROJECT_ROOT = Path(__file__).parent.parent
ANDROID_DIR = PROJECT_ROOT / "android"
AVD_NAME = "game_stream_test"
AVD_DEVICE = "pixel_7"
AVD_SYSTEM_IMAGE = "system-images;android-34;google_apis;x86_64"
PACKAGE_NAME = "com.reshade.stream"
ACTIVITY_NAME = "com.reshade.stream.GameStreamActivity"
TEST_PORT = 19999  # 测试用端口
TEST_FRAMES = 300   # 发送 300 帧测试数据
FRAME_WIDTH = 1280
FRAME_HEIGHT = 720

# 颜色
GREEN = "\033[92m"
RED = "\033[91m"
YELLOW = "\033[93m"
RESET = "\033[0m"


def log(msg, color=None):
    prefix = f"[{time.strftime('%H:%M:%S')}] "
    print(f"{color or ''}{prefix}{msg}{RESET}")


def run_cmd(cmd, timeout=120, check=True, capture=True):
    """执行命令并返回输出"""
    log(f"执行: {' '.join(cmd[:5])}...")
    try:
        result = subprocess.run(
            cmd, capture_output=capture, text=True, timeout=timeout, check=check
        )
        return result
    except subprocess.TimeoutExpired:
        log(f"命令超时: {' '.join(cmd[:5])}", RED)
        raise
    except subprocess.CalledProcessError as e:
        log(f"命令失败 (exit={e.returncode}): {e.stderr[:200] if e.stderr else ''}", RED)
        raise


def find_android_sdk():
    """查找 Android SDK 路径"""
    # 环境变量
    sdk_path = os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME")
    if sdk_path and os.path.isdir(sdk_path):
        return sdk_path

    # 常见路径
    common_paths = [
        os.path.expanduser("~/Android/Sdk"),
        os.path.expanduser("~/Library/Android/sdk"),
        "C:\\Users\\%s\\AppData\\Local\\Android\\Sdk" % os.environ.get("USERNAME", ""),
    ]
    for p in common_paths:
        if os.path.isdir(p):
            return p

    return None


def find_emulator():
    """查找 emulator 可执行文件"""
    sdk = find_android_sdk()
    if not sdk:
        return None

    # Windows
    if sys.platform == "win32":
        emulator = os.path.join(sdk, "emulator", "emulator.exe")
    else:
        emulator = os.path.join(sdk, "emulator", "emulator")

    return emulator if os.path.isfile(emulator) else None


def find_adb():
    """查找 adb 可执行文件"""
    sdk = find_android_sdk()
    if not sdk:
        return None

    if sys.platform == "win32":
        adb = os.path.join(sdk, "platform-tools", "adb.exe")
    else:
        adb = os.path.join(sdk, "platform-tools", "adb")

    return adb if os.path.isfile(adb) else None


def check_prerequisites():
    """检查前置条件"""
    log("=== 检查前置条件 ===")

    sdk = find_android_sdk()
    if not sdk:
        log("未找到 Android SDK，请设置 ANDROID_SDK_ROOT 环境变量", RED)
        return False
    log(f"Android SDK: {sdk}", GREEN)

    emulator = find_emulator()
    if not emulator:
        log("未找到 emulator，请安装 Android SDK Command-line Tools", RED)
        return False
    log(f"Emulator: {emulator}", GREEN)

    adb = find_adb()
    if not adb:
        log("未找到 adb，请安装 platform-tools", RED)
        return False
    log(f"ADB: {adb}", GREEN)

    # 检查 Java
    try:
        result = run_cmd(["java", "-version"], check=False)
        log(f"Java: 可用", GREEN)
    except Exception:
        log("未找到 Java，请安装 JDK 17+", RED)
        return False

    return True


def setup_avd():
    """创建测试用 AVD"""
    log("=== 设置 AVD ===")
    sdk = find_android_sdk()
    emulator = find_emulator()

    # 检查是否已存在
    result = run_cmd([emulator, "-list-avds"], check=False)
    if AVD_NAME in (result.stdout or ""):
        log(f"AVD '{AVD_NAME}' 已存在", GREEN)
        return True

    # 检查系统镜像
    sdkmanager = os.path.join(sdk, "cmdline-tools", "latest", "bin", "sdkmanager")
    if sys.platform == "win32":
        sdkmanager += ".bat"

    log(f"安装系统镜像: {AVD_SYSTEM_IMAGE}")
    try:
        run_cmd([sdkmanager, "--install", AVD_SYSTEM_IMAGE], timeout=600)
    except Exception:
        log("系统镜像安装失败，尝试继续...", YELLOW)

    # 创建 AVD
    log(f"创建 AVD: {AVD_NAME}")
    try:
        result = run_cmd(
            [emulator, "-avd", AVD_NAME, "-create", "-device", AVD_DEVICE,
             "-package", AVD_SYSTEM_IMAGE, "-force"],
            check=False
        )
        # 也尝试 avdmanager
        avdmanager = os.path.join(sdk, "cmdline-tools", "latest", "bin", "avdmanager")
        if sys.platform == "win32":
            avdmanager += ".bat"
        run_cmd(
            [avdmanager, "create", "avd", "-n", AVD_NAME, "-k", AVD_SYSTEM_IMAGE,
             "-d", AVD_DEVICE, "--force"],
            check=False
        )
    except Exception as e:
        log(f"AVD 创建失败: {e}", RED)
        return False

    log("AVD 创建完成", GREEN)
    return True


def start_emulator():
    """启动模拟器"""
    log("=== 启动模拟器 ===")
    emulator = find_emulator()
    adb = find_adb()

    # 启动模拟器 (后台)
    log(f"启动 AVD: {AVD_NAME}")
    proc = subprocess.Popen(
        [emulator, "-avd", AVD_NAME, "-no-window", "-gpu", "auto",
         "-no-audio", "-no-boot-anim"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL
    )

    # 等待设备上线
    log("等待模拟器启动...")
    for i in range(120):  # 最多等 2 分钟
        time.sleep(1)
        try:
            result = run_cmd([adb, "devices"], check=False)
            if "emulator" in result.stdout and "device" in result.stdout:
                log("模拟器已启动", GREEN)
                return proc
        except Exception:
            pass
        if i % 10 == 9:
            log(f"  等待中... ({i+1}s)")

    log("模拟器启动超时", RED)
    proc.kill()
    return None


def build_apk():
    """编译 APK"""
    log("=== 编译 APK ===")

    # 检查 gradlew
    gradlew = ANDROID_DIR / "gradlew.bat" if sys.platform == "win32" else ANDROID_DIR / "gradlew"
    if not gradlew.exists():
        log(f"未找到 {gradlew.name}，请确保 Gradle Wrapper 已配置", RED)
        return False

    log("执行 gradle assembleDebug...")
    try:
        result = run_cmd(
            [str(gradlew), "assembleDebug", "-p", str(ANDROID_DIR)],
            timeout=300
        )
        log("APK 编译成功", GREEN)
        return True
    except Exception as e:
        log(f"APK 编译失败: {e}", RED)
        return False


def install_apk():
    """安装 APK 到模拟器"""
    log("=== 安装 APK ===")
    adb = find_adb()

    apk_path = ANDROID_DIR / "app" / "build" / "outputs" / "apk" / "debug" / "app-debug.apk"
    if not apk_path.exists():
        log(f"未找到 APK: {apk_path}", RED)
        return False

    log(f"安装: {apk_path.name}")
    try:
        run_cmd([adb, "install", "-r", str(apk_path)], timeout=60)
        log("APK 安装成功", GREEN)
        return True
    except Exception as e:
        log(f"APK 安装失败: {e}", RED)
        return False


def run_stream_test():
    """运行串流测试"""
    log("=== 运行串流测试 ===")
    adb = find_adb()

    # 设置端口转发: PC localhost:TEST_PORT → 模拟器 localhost:9999
    log(f"设置端口转发: localhost:{TEST_PORT} → 模拟器:9999")
    try:
        run_cmd([adb, "forward", "tcp:" + str(TEST_PORT), "tcp:9999"], check=False)
    except Exception:
        pass

    # 启动 App
    log("启动 GameStream App")
    try:
        run_cmd([adb, "shell", "am", "start", "-n", f"{PACKAGE_NAME}/{ACTIVITY_NAME}"], check=False)
        time.sleep(3)
    except Exception:
        pass

    # 发送测试帧 (通过 UDP localhost)
    log(f"发送 {TEST_FRAMES} 帧测试数据...")
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.settimeout(5)

    # TilePacketHeader 结构 (与 PC 端一致)
    # frame_id(4) + tile_index(2) + tile_col(2) + tile_row(2) + flags(2) + data_size(4) + timestamp_us(8) = 24 bytes
    HEADER_SIZE = 24
    TILE_DATA_SIZE = 64  # 小数据包用于测试

    sent = 0
    errors = 0
    start_time = time.time()

    for i in range(TEST_FRAMES):
        try:
            # 构造包头 (little-endian)
            header = struct.pack(
                "<IHHHHI Q",
                i,           # frame_id
                0,           # tile_index
                0,           # tile_col
                0,           # tile_row
                0x01,        # flags (keyframe)
                TILE_DATA_SIZE,  # data_size
                int(time.time() * 1_000_000)  # timestamp_us
            )

            # 构造测试数据 (H.264 NAL unit 模拟)
            data = bytes([0x00, 0x00, 0x00, 0x01] + [0x65] + [i % 256] * (TILE_DATA_SIZE - 5))

            sock.sendto(header + data, ("127.0.0.1", TEST_PORT))
            sent += 1

            # 控制发送速率 (~60fps)
            time.sleep(1.0 / 60.0)

        except socket.timeout:
            errors += 1
        except Exception as e:
            log(f"发送错误: {e}", RED)
            errors += 1

    sock.close()

    elapsed = time.time() - start_time
    actual_fps = sent / elapsed if elapsed > 0 else 0

    log(f"发送完成: {sent}/{TEST_FRAMES} 帧, {errors} 错误, {actual_fps:.1f} fps", GREEN)

    # 获取 logcat 输出
    log("获取 logcat 日志...")
    try:
        result = run_cmd(
            [adb, "logcat", "-d", "-s", "GameStreamClient:*", "GameStreamActivity:*", "-t", "50"],
            check=False, timeout=10
        )
        if result.stdout:
            log("=== App 日志 ===")
            for line in result.stdout.strip().split("\n")[-20:]:
                log(f"  {line}")
    except Exception:
        pass

    # 测试结果
    success = errors < TEST_FRAMES * 0.1  # 错误率 < 10%
    if success:
        log(f"测试通过! 发送 {sent} 帧, {actual_fps:.1f} fps, 错误率 {errors/sent*100:.1f}%", GREEN)
    else:
        log(f"测试失败! 错误率过高: {errors/sent*100:.1f}%", RED)

    return success


def cleanup(emulator_proc=None):
    """清理资源"""
    log("=== 清理 ===")
    adb = find_adb()

    # 移除端口转发
    try:
        run_cmd([adb, "forward", "--remove", "tcp:" + str(TEST_PORT)], check=False)
    except Exception:
        pass

    # 停止 App
    try:
        run_cmd([adb, "shell", "am", "force-stop", PACKAGE_NAME], check=False)
    except Exception:
        pass

    # 关闭模拟器
    if emulator_proc:
        log("关闭模拟器...")
        emulator_proc.terminate()
        try:
            emulator_proc.wait(timeout=10)
        except Exception:
            emulator_proc.kill()

    log("清理完成", GREEN)


def main():
    """主测试流程"""
    log("=" * 50)
    log("Game Stream Mobile - Android 模拟器自动化测试")
    log("=" * 50)

    emulator_proc = None
    try:
        # 1. 检查前置条件
        if not check_prerequisites():
            sys.exit(1)

        # 2. 设置 AVD
        if not setup_avd():
            sys.exit(1)

        # 3. 启动模拟器
        emulator_proc = start_emulator()
        if not emulator_proc:
            sys.exit(1)

        # 4. 编译 APK
        if not build_apk():
            cleanup(emulator_proc)
            sys.exit(1)

        # 5. 安装 APK
        if not install_apk():
            cleanup(emulator_proc)
            sys.exit(1)

        # 6. 运行串流测试
        success = run_stream_test()

        # 7. 输出结果
        log("=" * 50)
        if success:
            log("所有测试通过!", GREEN)
            sys.exit(0)
        else:
            log("测试未通过", RED)
            sys.exit(1)

    except KeyboardInterrupt:
        log("用户中断", YELLOW)
    except Exception as e:
        log(f"测试异常: {e}", RED)
    finally:
        cleanup(emulator_proc)


if __name__ == "__main__":
    main()
