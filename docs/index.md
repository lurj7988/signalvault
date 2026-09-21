# SignalVault 文档索引

> 主 AI 检索入口 | 生成日期: 2026-07-08 | 扫描深度: deep

本索引是 SignalVault 项目文档的主入口，供 AI 辅助开发时定位上下文。所有文档为中文。

---

## 项目概览

- **项目名：** SignalVault
- **用途：** 433MHz 射频信号的捕获、存储、重放系统（ESP32 学习/重放 + 后端命名/持久化）
- **类型：** multi-part（嵌入式固件 + Python 后端，经 MQTT 通信）
- **主语言：** C（固件）/ Python（后端）
- **架构：** 事件驱动，MQTT 解耦，ESP32 不存状态，SQLite 集中存储

## 快速参考

### Part: firmware（`main/`，embedded）

- **类型：** embedded
- **技术栈：** ESP-IDF 6.0.1 / C / ESP32 / RMT / espressif/mqtt + cjson
- **入口：** `main/main.c::app_main`
- **根目录：** `main/`

### Part: server（`server/`，backend）

- **类型：** backend
- **技术栈：** Python 3.10+ / paho-mqtt ≥2.0 / sqlite3 / ssl / threading
- **入口：** `server/signal_manager.py::__main__`
- **根目录：** `server/`

### 集成

- **协议：** MQTT pub/sub，JSON，QoS1，TLS（`mqtts://lurj7988.cn:8883`）
- **主题：** `gate/control`（下行命令）/ `gate/status`（上行状态）
- **SQLite：** `server/gate_signals.db`，单表 `signals`（仅后端访问）

---

## 生成的文档

### 项目级

- [项目概览](./project-overview.md) - 用途、技术栈摘要、快速开始、已知风险
- [源码树分析](./source-tree-analysis.md) - 带标注的完整目录树、关键目录、入口点、集成点
- [集成架构](./integration-architecture.md) - 两 part 间的 MQTT 数据流、契约约束、部署拓扑、安全模型
- [项目元数据](./project-parts.json) - 机器可读的 part/integration 结构

### Part: firmware（固件）

- [架构 - 固件](./architecture-firmware.md) - 技术栈、模块化分层、模块概览、测试策略
- [硬件文档 - 固件](./hardware-documentation-firmware.md) - BOM、电路图、引脚表、Kconfig、RMT 接口、调试模块
- [开发指南 - 固件](./development-guide-firmware.md) - ESP-IDF 环境、menuconfig、构建烧录、修改指引

### Part: server（后端）

- [架构 - 后端](./architecture-server.md) - 单文件服务架构、模块分区、并发模型、安全
- [API 契约 - 后端](./api-contracts-server.md) - MQTT 主题契约、CLI 命令、Python 函数接口
- [数据模型 - 后端](./data-models-server.md) - SQLite `signals` 表结构、CRUD、数据流
- [开发指南 - 后端](./development-guide-server.md) - venv、配置常量、运行、修改指引、部署

---

## 现有文档

- [README.md](../README.md) - 项目主文档（工作原理、硬件清单、电路连接、引脚表、构建烧录、使用方法、MQTT 协议参考、FAQ）

---

## Getting Started

**固件：**
```bash
source activate_idf.sh
idf.py menuconfig            # 配置 WiFi / RF GPIO / MQTT
idf.py -p /dev/ttyUSB0 flash monitor
```

**后端：**
```bash
cd server && pip install -r requirements.txt
python signal_manager.py     # 交互模式
```

**学习并发射信号：**
```bash
python signal_manager.py learn button_a   # 15s 内按遥控器
python signal_manager.py send button_a
```

详见 [项目概览](./project-overview.md) 与各 part 开发指南。

---

## 文档覆盖说明

以下文档因项目特性未生成（非缺失）：

- **组件清单（component-inventory）：** 两 part 均 `requires_ui_components=false`，无 UI 组件。
- **部署指南（deployment-guide）：** 无 Dockerfile/k8s/CI 配置；部署信息已并入各 part 开发指南的"部署"章节。
- **贡献指南（contribution-guide）：** 无 `CONTRIBUTING.md`，无约定可记录。

## 已知风险（详见 project-overview.md）

1. README 写 ESP-IDF v5.x / `idf5.5_py3.12_env`，实际为 v6.0.1（文档漂移）。
2. server `.venv` 为 Python 3.13.5（README 仅写 3.10+）。
3. 两 part 均无自动化测试。
4. 无 CONTRIBUTING / CI / Dockerfile。

---

## 工作流状态

- 状态文件：[project-scan-report.json](./project-scan-report.json)
- 工作流版本：1.2.0 | 模式：initial_scan | 扫描深度：deep
