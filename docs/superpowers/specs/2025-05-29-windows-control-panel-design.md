# Windows 游戏流调控面板 — 设计规格书

> 版本: 1.0 | 日期: 2025-05-29 | 状态: 待实施

---

## 1. 概述

### 1.1 目标

构建一个 Windows 桌面调控面板（GUI），整合项目现有的 C++ 编码/网络模块与 Android 模拟器管理能力，提供**一键式的端到端游戏流传输控制与实时监控**。

### 1.2 范围

- **包含**：PySide6 GUI、模拟器生命周期管理、编码参数调控、流传输控制、实时性能图表、画面预览、录制回放
- **不包含**：新的编码器/协议开发、Android 端 UI 改造、云/远程控制功能

### 1.3 用户故事

> 作为开发者，我打开调控面板，选择要传输的桌面区域，点击"启动"，面板自动拉起 Android 模拟器 → 安装 APK → 开始编码和传输流 → 我在面板上实时看到 FPS/码率/延迟曲线 → 模拟器屏幕上收到实时画面。

---

## 2. 架构

### 2.1 整体分层

```
┌────────────────────────────────────────────────────────────────┐
│                   PySide6 Application (单进程)                    │
│                                                                  │
│  ┌───────────────────  UI 层 ───────────────────────────────┐   │
│  │ MainWindow (QMainWindow)                                    │   │
│  │   ├─ EmulatorPanel    模拟器控制面板（按钮+状态+日志）        │   │
│  │   ├─ EncoderPanel     编码参数面板（滑块/下拉/输入）          │   │
│  │   ├─ TransportPanel   传输控制面板（地址/端口/启停）          │   │
│  │   ├─ PerformancePanel 性能图表面板（pyqtgraph 实时曲线）      │   │
│  │   ├─ PreviewPanel     画面预览面板（QPixmap 缩略图）          │   │
│  │   └─ StatusBar        全局状态栏                              │   │
│  └─────────────────────────────────────────────────────────────┘   │
│                                                                  │
│  ┌─────────────────── 业务逻辑层 ─────────────────────────────┐   │
│  │ Controller (QObject)                                        │   │
│  │   ├─ EmulatorManager   模拟器生命周期（adb 子进程）          │   │
│  │   ├─ EncoderManager    编码器管理（DLL 调用 + 参数验证）     │   │
│  │   ├─ StreamSender      流发送（TCP/UDP socket）              │   │
│  │   ├─ StatsCollector    统计收集（FPS/码率/延迟/丢包）        │   │
│  │   └─ Recorder          录制/回放（文件 I/O）                 │   │
│  └─────────────────────────────────────────────────────────────┘   │
│                                                                  │
│  ┌─────────────────── 底层适配层 ─────────────────────────────┐   │
│  │   adb.exe           (platform-tools)                         │   │
│  │   emulator.exe       (AVD 管理)                               │   │
│  │   stream_encoder.dll (ctypes 调用)                            │   │
│  │   stream_network.dll (ctypes 调用)                            │   │
│  │   Python socket      (TCP/UDP 传输)                           │   │
│  └─────────────────────────────────────────────────────────────┘   │
└────────────────────────────────────────────────────────────────┘
```

### 2.2 模块职责与接口

| 模块 | 职责 | 输入 | 输出 | 依赖 |
|------|------|------|------|------|
| `EmulatorManager` | AVD 生命周期管理、APK 安装、adb 通信 | 启动/停止/安装命令 | 模拟器状态事件、adb 日志 | adb.exe, emulator.exe |
| `EncoderManager` | 编码参数配置、DLL 加载/调用、帧捕获 | StreamConfig 参数 | 编码后的 EncodedFrame 数据 | stream_encoder.dll |
| `StreamSender` | 网络连接管理、数据包封装和发送 | EncodedFrame + 目标地址 | 发送统计（字节/包数） | Python socket |
| `StatsCollector` | 实时统计聚合（FPS/码率/延迟/丢包）| 发送/接收统计 | StatsSnapshot（供图表消费）| numpy |
| `Recorder` | 流数据录制到文件、回放历史数据 | 录制开关 + 流数据 | 录制文件 (.gsr) | 文件 I/O |
| `Controller` | 各模块协调、信号转发、状态机管理 | UI 事件 | 各模块命令 + UI 状态更新 | 以上所有 |

### 2.3 数据流

```
用户点击"启动"
  → Controller.start()
    → EmulatorManager.ensure_emulator_running()
      → 检查 AVD 状态 → 必要时启动模拟器 → 等待 adb online
    → EmulatorManager.install_apk()
      → adb install → 确认安装成功
    → EncoderManager.start(config)
      → 加载 DLL → 初始化编码器 → 开始帧捕获
    → StreamSender.connect(host, port)
      → TCP 连接 → adb forward 设置
    → StreamSender.send_loop()
      → 从 EncoderManager 取帧 → 封装 TilePacketHeader → sendall
      → StatsCollector.record(timestamp, bytes, frame_id)
    → StatsCollector.emit_stats() (每 500ms)
      → PerformancePanel.update_chart(stats)
      → StatusBar.update(stats)
  → PreviewPanel 循环刷新（每 100ms）
```

---

## 3. 组件详设

### 3.1 模拟器面板 (EmulatorPanel)

**控件清单：**

| 控件 | 类型 | 功能 |
|------|------|------|
| AVD 选择 | QComboBox | 列出可用 AVD，默认 "Pixel" |
| 启动/停止按钮 | QPushButton | 控制模拟器生命周期 |
| 状态指示灯 | QLabel (带颜色) | 绿=在线 / 黄=启动中 / 红=离线 |
| ADB 日志 | QPlainTextEdit | 实时 adb logcat 输出（只读） |
| 安装 APK 按钮 | QPushButton | 安装 app-signed.apk |
| 启动 App 按钮 | QPushButton | am start 启动 GameStreamActivity |

**状态机：**
```
OFFLINE → STARTING (等待 boot) → ONLINE → APP_RUNNING
  ↑                                              │
  └──────────── STOPPING ←───────────────────────┘
```

### 3.2 编码器面板 (EncoderPanel)

**控件清单：**

| 控件 | 类型 | 范围/选项 | 默认值 |
|------|------|-----------|--------|
| 编码器类型 | QComboBox | NVENC / CPU / AMF / QSV | NVENC |
| 目标分辨率 | 两个 QSpinBox | 320~3840, 步长 2 | 1280×720 |
| 目标帧率 | QSlider + QSpinBox | 1~240 | 60 |
| 码率 (Mbps) | QSlider + QDoubleSpinBox | 0.5~50, 步长 0.5 | 12 |
| QP 值 | QSlider + QSpinBox | 0~51 | 23 |
| GOP 大小 | QSpinBox | 1~300 | 30 |
| 最大 B 帧 | QSpinBox | 0~16 | 0 |
| 瓦片列数 | QSpinBox | 1~8 | 4 |
| 瓦片行数 | QSpinBox | 1~8 | 4 |
| 零延迟模式 | QCheckBox | on/off | on |
| 屏幕捕获区域 | QPushButton → 区域选择器 | 桌面坐标 | 全屏 |
| 参数预设 | QComboBox | 低延迟/均衡/高质量/自定义 | 均衡 |

**参数验证规则（来自 stream_config.h）：**
- 宽高必须为偶数
- QP ∈ [0, 51]
- 帧率 ∈ [1, 240]
- 瓦片数 ≤ 64

### 3.3 传输面板 (TransportPanel)

**控件清单：**

| 控件 | 类型 | 功能 |
|------|------|------|
| 目标地址 | QLineEdit | 默认 "127.0.0.1" |
| 目标端口 | QSpinBox | 默认 9999 |
| 传输模式 | QComboBox | TCP / UDP |
| 连接状态 | QLabel (带颜色) | 已连接/断开/连接中 |
| 启动/停止流 | QPushButton (大按钮) | 控制流传输 |
| 端口转发状态 | QLabel | 显示 adb forward 状态 |
| 发送统计 | QLabel | 包数/字节/错误数实时更新 |

### 3.4 性能面板 (PerformancePanel)

使用 **pyqtgraph** 实现 4 个实时曲线图：

| 图表 | X 轴 | Y 轴 | 刷新率 |
|------|------|------|--------|
| FPS 曲线 | 时间 (最近 60s) | 帧率 (0~120) | 10Hz |
| 码率曲线 | 时间 (最近 60s) | Mbps (0~50) | 10Hz |
| 延迟曲线 | 序列号 (最近 100 点) | 毫秒 (0~200) | 10Hz |
| 丢包率 | 时间 (最近 60s) | % (0~10) | 1Hz |

StatsCollector 每 100ms 采集一个快照，图表每 100ms 刷新。

### 3.5 画面预览 (PreviewPanel)

- 显示发送端正在编码的画面缩略图（使用 mss 库捕获屏幕）
- 叠加瓦片网格可视化（半透明网格线）
- 高亮显示当前已编码/发送的瓦片
- 分辨率：320×180（16:9 缩略图）

### 3.6 录制回放 (Recorder)

**录制格式 `.gsr`（Game Stream Recording）：**
```
文件头: magic(4B "GSR1") + config_json_size(4B) + config_json(variable) + 帧数据...
每帧: timestamp_us(8B) + frame_id(4B) + packet_count(4B) + packets...
每包: header(24B) + data_size(4B) + payload(variable)
```

**控件：**
- 录制开关（QPushButton 切换录制/停止）
- 回放文件选择（QFileDialog）
- 回放速度控制（QSlider 0.1x~5x）

---

## 4. 文件结构

```
game-stream-mobile/
├── control_panel/                    # 新增：调控面板代码
│   ├── main.py                       # 入口
│   ├── ui/
│   │   ├── __init__.py
│   │   ├── main_window.py            # QMainWindow 容器
│   │   ├── emulator_panel.py         # 模拟器面板
│   │   ├── encoder_panel.py          # 编码器面板
│   │   ├── transport_panel.py        # 传输面板
│   │   ├── performance_panel.py      # 性能图表
│   │   ├── preview_panel.py          # 画面预览
│   │   └── styles.py                 # QSS 样式表
│   ├── core/
│   │   ├── __init__.py
│   │   ├── controller.py             # 主控制器
│   │   ├── emulator_manager.py       # ADB/AVD 管理
│   │   ├── encoder_manager.py        # C++ DLL 桥接
│   │   ├── stream_sender.py          # 网络发送
│   │   ├── stats_collector.py        # 统计采集
│   │   └── recorder.py              # 录制回放
│   └── config/
│       ├── __init__.py
│       ├── settings.py               # 默认参数
│       └── presets.py                # 参数预设
├── tools/
│   ├── demo_sender.py                # 已有
│   ├── android_emulator_test.py      # 已有
│   └── ...                           # 已有
├── stream_core/                      # 已有
├── stream_encoder/                   # 已有
├── ...                               # 已有
└── docs/superpowers/specs/           # 已有
    └── 2025-05-29-windows-control-panel-design.md  # 本文档
```

---

## 5. 依赖与环境

### 5.1 Python 依赖

| 包 | 版本 | 用途 |
|----|------|------|
| PySide6 | ≥6.5 | GUI 框架 |
| pyqtgraph | ≥0.13 | 实时性能图表 |
| mss | ≥9.0 | 屏幕捕获 |
| numpy | ≥1.24 | 数值计算（统计） |
| Pillow | ≥10.0 | 图像处理（预览） |

### 5.2 系统依赖

| 工具 | 路径 | 版本要求 |
|------|------|---------|
| adb.exe | SDK/platform-tools/ | 任意 |
| emulator.exe | SDK/emulator/ | ≥35.0 |
| aapt2.exe | SDK/build-tools/36.0.0/ | 36.0.0 |
| stream_encoder.dll | 构建输出 | — |
| APK | apk_build/app-signed.apk | — |

### 5.3 运行方式

```powershell
# 安装依赖
pip install PySide6 pyqtgraph mss numpy Pillow

# 启动面板
python control_panel/main.py
```

---

## 6. 错误处理策略

| 错误场景 | 处理方式 |
|----------|---------|
| 模拟器启动失败 | 弹窗提示 + 显示 emulator.exe 错误输出 |
| ADB 连接断开 | 自动重试 3 次，失败后标记状态为离线 |
| DLL 加载失败 | 弹窗提示 + 显示缺失的 DLL 名称 |
| 编码器初始化失败 | 回退到 CPU 编码提示 |
| TCP 连接断开 | 自动重连 + 发送队列缓存（最多 60 帧） |
| 磁盘空间不足 | 录制自动停止 + 警告提示 |

---

## 7. 测试策略

| 测试类型 | 内容 | 工具 |
|---------|------|------|
| 单元测试 | controller / manager 类的纯逻辑 | pytest |
| 集成测试 | 模拟器启动 → APK 安装 → 流传输 | Python 脚本 |
| UI 测试 | 面板控件交互、参数验证 | 手动 |
| 性能测试 | 1000 帧连续传输的稳定性 | Python 脚本 |

---

## 8. 实施优先级

| 优先级 | 模块 | 理由 |
|--------|------|------|
| P0 | 模拟器面板 + 传输面板 + 控制器 | 最小可用产品：启动模拟器 + 发送流 |
| P1 | 编码器面板 + 性能面板 | 核心价值：参数调控 + 实时监控 |
| P2 | 画面预览 | 提升体验：看到效果 |
| P3 | 录制回放 | 锦上添花：调试分析 |

---

## 9. 名词对照

| 缩写/术语 | 全称 |
|-----------|------|
| AVD | Android Virtual Device |
| ADB | Android Debug Bridge |
| APK | Android Package |
| NVENC | NVIDIA Encoder |
| GOP | Group of Pictures |
| QP | Quantization Parameter |
| DLL | Dynamic Link Library |
