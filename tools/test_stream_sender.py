#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
test_stream_sender.py - 游戏串流测试发送端

模拟 PC 端发送合成 H.264 编码数据到 Android 客户端。
使用 24 字节 TilePacketHeader（与 Android 端对齐），通过 UDP 发送。

用法:
    python test_stream_sender.py [选项]

选项:
    --ip     目标 IP 地址 (默认: 127.0.0.1, 模拟器中用 10.0.2.2)
    --port   目标端口 (默认: 9999)
    --fps    发送帧率 (默认: 30)
    --width  视频宽度 (默认: 1280)
    --height 视频高度 (默认: 720)
    --duration 运行时长秒数 (默认: 0=无限)
    --tiles  每帧瓦片数行x列 (默认: 1x1, 即全帧不分割)
    --key-interval 关键帧间隔 (默认: 30)
    --verbose 详细输出
"""

import socket
import struct
import time
import sys
import argparse
import random
import threading
from datetime import datetime

# ============================================================================
# H.264 NALU 基本定义（用于生成合成数据）
# ============================================================================

# H.264 NALU 起始码
START_CODE = b'\x00\x00\x00\x01'

# SPS (Sequence Parameter Set) - 最小有效 SPS，1280x720
# 这是一个极小但有效的 H.264 SPS, baseline profile, level 3.1
SPS_BASELINE_1280_720 = bytes([
    0x67,                   # NALU type: SPS (7)
    0x42,                   # profile_idc=66 (Baseline), constraint flags
    0xC0,                   # level_idc=3.1 (1280x720@30fps max)
    0x1F,                   # seq_parameter_set_id=0, log2_max_frame_num_minus4=0..3
    0x95,                   # pic_order_cnt_type=2 (no POC)
    0xA0,                   # num_ref_frames=2
    0x09,                   # pic_width_in_mbs_minus1 = 79 -> 1280
    0x05,  # 1010 0000     # pic_height_in_map_units_minus1 = 44 -> 720
    0x01,                   # frame_mbs_only_flag=1
    0x68,                   # more SPS data...
    0xBE, 0x3C, 0x80       # rbsp trailing bits
])

# PPS (Picture Parameter Set) - 最小有效 PPS
PPS_BASELINE = bytes([
    0x68,                   # NALU type: PPS (8)
    0xCE,                   # pic_parameter_set_id=0, seq_parameter_set_id=0, entropy_coding_mode=0
    0x3C, 0x80              # num_slice_groups=1, trailing
])

# IDR (瞬时解码刷新 / 关键帧) - 携带极少数据的极小 IDR slice
# 实际解码器只需要头部信息来识别帧边界，内容可以忽略
IDR_SLICE_MINIMAL = bytes([
    0x65,                   # NALU type: IDR (5)
    0x88,                   # first_mb_in_slice=0, slice_type=2(I)
    0x84,                   # pic_parameter_set_id=0, frame_num bits
    0x00, 0x1F, 0xAC,       # idr_pic_id, etc.
    0x2C, 0x91, 0xE9,       # slice_qp_delta, etc.
    0xB4, 0x10, 0x00, 0x00, 0x03, 0x00, 0x10, 0x00, 0x00,
    0x03, 0x01, 0xE0, 0x80  # rbsp trailing
])

# P slice (非关键帧) - 同样极小
P_SLICE_MINIMAL = bytes([
    0x41,                   # NALU type: Coded slice of non-IDR (1)
    0x9A,                   # first_mb_in_slice=0, slice_type=0(P)
    0x00, 0x1D, 0x80,       # various header bits
    0x21, 0xE8, 0x01,       # more header
    0x00, 0x0F, 0x80        # rbsp trailing
])


def make_idr_frame(seq: int) -> bytes:
    """构造一个伪关键帧 (包含 SPS + PPS + IDR slice)"""
    frame = START_CODE + SPS_BASELINE_1280_720
    frame += START_CODE + PPS_BASELINE
    frame += START_CODE + IDR_SLICE_MINIMAL
    return frame


def make_p_frame(seq: int) -> bytes:
    """构造一个伪 P 帧"""
    return START_CODE + P_SLICE_MINIMAL


# ============================================================================
# TilePacketHeader 格式化 (24 字节, 小端序, 与 Android 对齐)
# ============================================================================
# Android TileHeader:
#   frameId:     UInt (4B, offset 0)
#   tileIndex:   UShort (2B, offset 4)
#   tileCol:     UShort (2B, offset 6)
#   tileRow:     UShort (2B, offset 8)
#   flags:       UShort (2B, offset 10)
#   dataSize:    UInt (4B, offset 12)
#   timestampUs: ULong (8B, offset 16)
# TOTAL: 24 bytes

HEADER_FORMAT = '<IHHHHIQ'  # Little-endian: I=4B, H=2B, I=4B, Q=8B
HEADER_SIZE = struct.calcsize(HEADER_FORMAT)
# 实际 = 4+2+2+2+2+4+8 = 24 字节

assert HEADER_SIZE == 24, f"包头大小应为 24 字节，实际为 {HEADER_SIZE}"


def pack_tile_header(frame_id, tile_index, tile_col, tile_row, flags, data_size, timestamp_us):
    """将 TilePacketHeader 打包为 24 字节二进制数据"""
    return struct.pack(HEADER_FORMAT, frame_id, tile_index, tile_col, tile_row, flags, data_size, timestamp_us)


def unpack_tile_header(data):
    """解包 TilePacketHeader (用于验证)"""
    frame_id, tile_index, tile_col, tile_row, flags, data_size, timestamp_us = struct.unpack(HEADER_FORMAT, data[:24])
    return {
        'frame_id': frame_id,
        'tile_index': tile_index,
        'tile_col': tile_col,
        'tile_row': tile_row,
        'flags': flags,
        'data_size': data_size,
        'timestamp_us': timestamp_us
    }


# ============================================================================
# TestStreamSender 类
# ============================================================================

class TestStreamSender:
    def __init__(self, target_ip='127.0.0.1', target_port=9999,
                 width=1280, height=720, fps=30, tiles_col=1, tiles_row=1,
                 key_interval=30):
        self.target_ip = target_ip
        self.target_port = target_port
        self.width = width
        self.height = height
        self.fps = fps
        self.tiles_col = tiles_col
        self.tiles_row = tiles_row
        self.key_interval = key_interval

        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.frame_id = 0
        self.total_bytes = 0
        self.total_packets = 0
        self.running = False
        self.start_time = None
        self.last_stats_time = 0

    def start(self):
        """启动发送循环"""
        self.running = True
        self.start_time = time.time()
        self.last_stats_time = self.start_time
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 2 * 1024 * 1024)

        print(f"[启动] 目标: {self.target_ip}:{self.target_port}")
        print(f"[启动] 视频: {self.width}x{self.height} @ {self.fps}fps")
        print(f"[启动] 瓦片: {self.tiles_col}x{self.tiles_row} = {self.tiles_col * self.tiles_row} tiles")
        print(f"[启动] 包头: {HEADER_SIZE} 字节 (与 Android 24B 对齐)")
        print(f"[启动] 关键帧间隔: 每 {self.key_interval} 帧")

    def send_frame(self):
        """发送一帧数据"""
        is_keyframe = (self.frame_id % self.key_interval == 0)
        flags = 0x01 if is_keyframe else 0x00

        total_tiles = self.tiles_col * self.tiles_row
        tiles_sent = 0

        for tile_row in range(self.tiles_row):
            for tile_col in range(self.tiles_col):
                tile_index = tile_row * self.tiles_col + tile_col

                # 构造合成编码数据:
                # 关键帧: SPS+PPS+IDR, 非关键帧: P slice
                # 仅第一个 tile 携带 SPS/PPS（避免重复）
                if tile_index == 0:
                    if is_keyframe:
                        payload = make_idr_frame(self.frame_id)
                    else:
                        payload = make_p_frame(self.frame_id)
                else:
                    if is_keyframe:
                        # 其他 tile 只带 IDR slice
                        payload = START_CODE + IDR_SLICE_MINIMAL
                    else:
                        payload = START_CODE + P_SLICE_MINIMAL

                data_size = len(payload)

                # 时间戳 (微秒)
                timestamp_us = int(time.time() * 1_000_000)

                # 打包包头
                header = pack_tile_header(
                    frame_id=self.frame_id,
                    tile_index=tile_index,
                    tile_col=tile_col,
                    tile_row=tile_row,
                    flags=flags,
                    data_size=data_size,
                    timestamp_us=timestamp_us
                )

                # 合并 header + payload
                packet = header + payload
                try:
                    self.sock.sendto(packet, (self.target_ip, self.target_port))
                    self.total_packets += 1
                    self.total_bytes += len(packet)
                    tiles_sent += 1
                except Exception as e:
                    print(f"[错误] 发送失败: {e}")
                    return False

        return tiles_sent == total_tiles

    def run(self, duration=0):
        """运行发送循环

        Args:
            duration: 运行时长 (秒), 0 表示无限运行
        """
        self.start()
        frame_time = 1.0 / self.fps
        end_time = time.time() + duration if duration > 0 else float('inf')

        try:
            while self.running and time.time() < end_time:
                loop_start = time.time()

                ok = self.send_frame()
                if not ok:
                    break
                self.frame_id += 1

                # 统计输出 (每秒)
                now = time.time()
                if now - self.last_stats_time >= 1.0:
                    elapsed = now - self.start_time
                    bitrate = (self.total_bytes * 8) / (elapsed * 1_000_000) if elapsed > 0 else 0
                    actual_fps = self.frame_id / elapsed if elapsed > 0 else 0
                    print(f"  [统计] 帧: {self.frame_id} | "
                          f"FPS: {actual_fps:.1f} | "
                          f"码率: {bitrate:.2f} Mbps | "
                          f"包数: {self.total_packets} | "
                          f"字节: {self.total_bytes:,}")
                    self.last_stats_time = now

                # 帧率控制
                elapsed = time.time() - loop_start
                sleep_time = frame_time - elapsed
                if sleep_time > 0:
                    time.sleep(sleep_time)

        except KeyboardInterrupt:
            print("\n[停止] 用户中断")
        except Exception as e:
            print(f"\n[错误] {e}")
        finally:
            elapsed = max(time.time() - (self.start_time or time.time()), 0.001)
            print(f"\n[汇总] 总帧数: {self.frame_id}")
            print(f"[汇总] 总包数: {self.total_packets}")
            print(f"[汇总] 总字节: {self.total_bytes:,}")
            print(f"[汇总] 平均FPS: {self.frame_id / elapsed:.1f}")
            bitrate = (self.total_bytes * 8) / (elapsed * 1_000_000) if elapsed > 0 else 0
            print(f"[汇总] 平均码率: {bitrate:.2f} Mbps")
            self.sock.close()

    def stop(self):
        """停止发送"""
        self.running = False


# ============================================================================
# 自测试：验证包头格式
# ============================================================================

def test_header_format():
    """验证 24 字节包头格式正确性"""
    print("=" * 60)
    print(" 包头格式自测试")
    print("=" * 60)

    # 打包
    header = pack_tile_header(
        frame_id=42,
        tile_index=5,
        tile_col=2,
        tile_row=1,
        flags=0x03,  # bit0=关键帧, bit1=最后包
        data_size=512,
        timestamp_us=1234567890123456
    )

    print(f"  打包后大小: {len(header)} 字节 (应为 24)")
    assert len(header) == 24, f"FAIL: 大小 {len(header)} != 24"
    print("  ✓ 大小验证通过 (24 字节)")

    # 解包
    unpacked = unpack_tile_header(header)
    print(f"  解包结果: {unpacked}")
    assert unpacked['frame_id'] == 42
    assert unpacked['tile_index'] == 5
    assert unpacked['tile_col'] == 2
    assert unpacked['tile_row'] == 1
    assert unpacked['flags'] == 0x03
    assert unpacked['data_size'] == 512
    assert unpacked['timestamp_us'] == 1234567890123456
    print("  ✓ 字段验证全部通过")

    # 跨平台兼容性验证 (模拟 Android 读取格式)
    print()
    print("  Android 端解析验证:")
    print(f"    frameId:     UInt(offset 0)  = {unpacked['frame_id']}")
    print(f"    tileIndex:   UShort(offset 4) = {unpacked['tile_index']}")
    print(f"    tileCol:     UShort(offset 6) = {unpacked['tile_col']}")
    print(f"    tileRow:     UShort(offset 8) = {unpacked['tile_row']}")
    print(f"    flags:       UShort(offset 10)= {unpacked['flags']}")
    print(f"    dataSize:    UInt(offset 12)  = {unpacked['data_size']}")
    print(f"    timestampUs: ULong(offset 16)  = {unpacked['timestamp_us']}")

    print()
    print("  所有测试通过! ✓")
    print("=" * 60)
    return True


# ============================================================================
# 主函数
# ============================================================================

def main():
    parser = argparse.ArgumentParser(description='游戏串流测试发送端')
    parser.add_argument('--ip', default='127.0.0.1',
                        help='目标 IP 地址 (默认: 127.0.0.1)')
    parser.add_argument('--port', type=int, default=9999,
                        help='目标端口 (默认: 9999)')
    parser.add_argument('--fps', type=int, default=30,
                        help='发送帧率 (默认: 30)')
    parser.add_argument('--width', type=int, default=1280,
                        help='视频宽度 (默认: 1280)')
    parser.add_argument('--height', type=int, default=720,
                        help='视频高度 (默认: 720)')
    parser.add_argument('--duration', type=int, default=5,
                        help='运行时长秒数 (默认: 5)')
    parser.add_argument('--tiles', type=str, default='1x1',
                        help='每帧瓦片数 行x列 (默认: 1x1)')
    parser.add_argument('--key-interval', type=int, default=30,
                        help='关键帧间隔 (默认: 30)')
    parser.add_argument('--test', action='store_true',
                        help='仅运行自测试')
    parser.add_argument('--verbose', action='store_true',
                        help='详细输出')

    args = parser.parse_args()

    # 自测试模式
    if args.test:
        test_header_format()
        return

    # 解析瓦片数量
    tiles = args.tiles.split('x')
    if len(tiles) != 2:
        print("错误: --tiles 格式应为 行x列, 如 2x2")
        sys.exit(1)
    tiles_row, tiles_col = int(tiles[0]), int(tiles[1])

    print("=" * 60)
    print("  游戏串流 - 测试发送端 (Python)")
    print(f"  启动时间: {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
    print(f"  包头格式: {HEADER_SIZE} 字节 (与 Android 对齐)")
    print("=" * 60)

    # 验证包头
    test_header_format()

    # 创建并运行发送端
    print()
    sender = TestStreamSender(
        target_ip=args.ip,
        target_port=args.port,
        width=args.width,
        height=args.height,
        fps=args.fps,
        tiles_col=tiles_col,
        tiles_row=tiles_row,
        key_interval=args.key_interval
    )
    sender.run(duration=args.duration)


if __name__ == '__main__':
    main()
