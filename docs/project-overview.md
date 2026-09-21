# 项目概览 - SignalVault

> 生成日期: 2026-07-08 | 扫描深度: deep | 仓库类型: multi-part

## 项目用途

**SignalVault** 是一个 433MHz 射频信号的捕获、存储、重放系统，支持任意遥控器协议。由 ESP32 负责现场学习与重放信号，后端服务器负责信号的命名、持久化（SQLite）与再次下发。典型用途：把多个 433MHz 遥控器（车库门、电动门、灯具等）统一为可编程、可集成的信号库。

## 执行摘要

```
Python 后端 ──MQTT──> ESP32 ──433MHz RF──> 目标设备
                <──MQTT──
```

- **学习**：ESP32 通过 SYN480R 接收模块捕获遥控器信号，RMT 外设记录波形，先尝试 PT2262 协议解码，失败则保存原始波形（RAW），结果经 MQTT 上报后端存库。
- **重放**：后端从 SQLite 取出信号，经 MQTT 下发，ESP32 通过 F115 发射模块重放，F115 用 RMT 编码 PT2262 或回放 RAW 波形。
- **解耦**：ESP32 不存任何信号，所有状态集中在后端 SQLite；两 part 仅通过 MQTT 主题 `gate/control`/`gate/status` 通信。

## 技术栈摘要

| Part | 类型 | 技术栈 | 入口 |
|------|------|--------|------|
| `main/` | embedded（固件） | ESP-IDF 6.0.1 / C / ESP32 / RMT / mqtt+cjson | `main.c::app_main` |
| `server/` | backend（后端） | Python 3.10+ / paho-mqtt / SQLite / ssl / threading | `signal_manager.py __main__` |

## 架构类型

**Multi-part**：嵌入式固件 + Python 后端，通过 MQTT 解耦。无共享代码/数据库/构建工作区。

## 仓库结构

```
signal-vault/
├── main/        # ESP32 固件（embedded）— WiFi/MQTT/RF 收发
├── server/      # Python 后端（backend）— MQTT+SQLite 信号管理
├── docs/        # 本文档目录
├── README.md    # 项目主文档
└── (构建/依赖目录: build/, managed_components/, server/.venv/ — 均 gitignored)
```

详见 [source-tree-analysis.md](./source-tree-analysis.md)。

## 快速开始

### 固件
```bash
source activate_idf.sh           # 激活 ESP-IDF v6.0.1
idf.py menuconfig                # 配置 WiFi / RF GPIO / MQTT
idf.py -p /dev/ttyUSB0 flash monitor
```

### 后端
```bash
cd server
pip install -r requirements.txt
python signal_manager.py         # 交互模式
```

### 使用
```bash
# 学习信号（15s 内按遥控器）
python signal_manager.py learn button_a
# 发射信号
python signal_manager.py send button_a
```

详见 [development-guide-firmware.md](./development-guide-firmware.md) 与 [development-guide-server.md](./development-guide-server.md)。

## 文档导航

- [架构 - 固件](./architecture-firmware.md)
- [架构 - 后端](./architecture-server.md)
- [集成架构](./integration-architecture.md)
- [API 契约 - 后端](./api-contracts-server.md)
- [数据模型 - 后端](./data-models-server.md)
- [硬件文档 - 固件](./hardware-documentation-firmware.md)
- [源码树分析](./source-tree-analysis.md)
- [开发指南 - 固件](./development-guide-firmware.md)
- [开发指南 - 后端](./development-guide-server.md)

## 已知风险

- README 写 ESP-IDF v5.x、引用 `idf5.5_py3.12_env`，但 `dependencies.lock` 与 `activate_idf.sh` 实际为 v6.0.1（文档漂移）。
- server `.venv` 为 Python 3.13.5（README 仅写 3.10+，兼容但未记录）。
- 两 part 均无自动化测试。
- 无 CONTRIBUTING / CI / Dockerfile。
