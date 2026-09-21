# 源码树分析

> 仓库类型: multi-part | 扫描深度: deep | 生成日期: 2026-07-08

SignalVault 是 **multi-part** 仓库：`main/`（ESP32 固件，embedded）与 `server/`（Python 后端，backend）通过 MQTT 通信。两 part 无共享构建工作区，各自独立构建/运行。

---

## 1. 完整目录树（带标注）

```
signal-vault/
├── CMakeLists.txt              # ESP-IDF 顶层构建（include IDF project.cmake, project(signal_vault)）
├── dependencies.lock           # IDF 组件依赖锁（cjson 1.7.19, mqtt 1.0.0, idf 6.0.1, target=esp32）
├── sdkconfig                   # 当前 SDK 配置（git 跟踪，含 WiFi/MQTT 占位符）
├── sdkconfig.defaults          # 默认配置（mqtts broker + mbedTLS 证书 bundle）
├── sdkconfig.old               # 旧配置备份（非必需）
├── activate_idf.sh             # ESP-IDF v6.0.1 环境激活脚本（source 用）
├── README.md                   # ★项目主文档（用途/原理/硬件/构建/使用/MQTT 协议/FAQ）
├── LICENSE
├── .gitignore
│
├── main/                       # ─── Part: firmware（embedded，ESP-IDF 组件）───
│   ├── CMakeLists.txt          # 组件构建：SRCS + REQUIRES（esp_wifi/rmt/gpio/nvs...）
│   ├── idf_component.yml       # 组件清单（依赖 espressif/cjson, espressif/mqtt）
│   ├── Kconfig.projbuild       # menuconfig 配置项（WiFi/RF GPIO/MQTT/调试开关）
│   ├── main.c                  # ★入口 app_main()：NVS→RF→(调试)→WiFi→MQTT 顺序初始化
│   ├── rf_control.c/.h         # 433MHz RF 收发核心：RMT TX/RX、PT2262 编解码、RAW 录制回放、学习
│   ├── mqtt_app.c/.h           # MQTT 客户端：解析 gate/control 命令 → 命令队列 → worker 任务 → 上报 status
│   ├── wifi_station.c/.h       # WiFi Station 连接管理
│   ├── syn480r_debug.c/.h      # SYN480R 接收调试（统计/直方图/噪声底，Kconfig 开关）
│   └── f115_debug.c/.h         # F115 发射自测（GPIO/载波/PT2262/方波 4 级，Kconfig 开关）
│
├── server/                     # ─── Part: server（backend，Python）───
│   ├── signal_manager.py       # ★入口：MQTT 订阅 + SQLite 持久化 + CLI/交互模式
│   ├── check_mqtt_tls.py       # MQTTS TLS 连通性检查工具（无依赖，手搓 MQTT CONNECT）
│   ├── requirements.txt        # 依赖：paho-mqtt>=2.0.0
│   └── .venv/                  # Python 虚拟环境（gitignored，非源码）
│
├── docs/                       # 文档输出目录（本工作流产物）
│   ├── index.md                # ★主索引（AI 检索入口）
│   ├── project-overview.md     # 项目概览
│   ├── architecture-firmware.md / architecture-server.md
│   ├── source-tree-analysis.md # 本文件
│   ├── api-contracts-server.md
│   ├── data-models-server.md
│   ├── hardware-documentation-firmware.md
│   ├── integration-architecture.md
│   ├── development-guide-firmware.md / development-guide-server.md
│   └── project-scan-report.json# 工作流状态文件
│
├── build/                      # ESP-IDF 构建产物（gitignored）
├── managed_components/         # IDF 管理的第三方组件（gitignored，由 dependencies.lock 恢复）
├── _bmad/                      # BMAD 工作流框架（脚本/配置/技能）
└── _bmad-output/               # BMAD 规划/实现产物
```

---

## 2. 关键目录说明

### 2.1 `main/` — 固件（embedded）

| 目录/文件 | 角色 | 备注 |
|-----------|------|------|
| `main.c` | **入口** | `app_main()` 顺序初始化各模块，最后进入空循环保活 |
| `rf_control.*` | RF 核心 | RMT 外设驱动，PT2262 + RAW 双协议；学习/发射公共 API |
| `mqtt_app.*` | 通信层 | MQTT 事件回调 → JSON 解析 → 命令队列 → `worker_task` 执行 → 发布 status |
| `wifi_station.*` | 网络层 | WiFi Station 连接，`wifi_station_is_connected()` 状态查询 |
| `syn480r_debug.*` | 调试（RX） | 可选，Kconfig `CONFIG_SYN480R_DEBUG_*` 控制 |
| `f115_debug.*` | 调试（TX） | 可选，Kconfig `CONFIG_F115_DEBUG_TEST` 控制 |
| `Kconfig.projbuild` | 配置 | `SignalVault Configuration` 菜单全部选项 |
| `idf_component.yml` | 依赖 | 声明 cjson + mqtt 组件依赖 |

模块依赖方向：`main.c` → `rf_control` / `mqtt_app` / `wifi_station` / `*_debug`；`mqtt_app` → `rf_control`（执行 RF 动作）。

### 2.2 `server/` — 后端（backend）

| 文件 | 角色 | 备注 |
|------|------|------|
| `signal_manager.py` | **入口** + 全部业务 | 单文件含 SQLite 层（`db_*`）、MQTT 层（`on_*`/`mqtt_init`）、业务层（`do_*`）、CLI（`cmd_*`/`interactive_mode`） |
| `check_mqtt_tls.py` | 运维工具 | 独立脚本，手搓 MQTT CONNECT 包测 TLS 连通性，无第三方依赖 |
| `requirements.txt` | 依赖 | 仅 `paho-mqtt>=2.0.0`（sqlite3/ssl/threading 均为 stdlib） |

后端为单文件架构，无子目录划分。

---

## 3. 入口点

| Part | 入口 | 位置 | 说明 |
|------|------|------|------|
| firmware | `app_main()` | `main/main.c:28` | ESP-IDF 调用，初始化后 `while(1) vTaskDelay` 保活 |
| server | `if __name__ == "__main__"` | `server/signal_manager.py:268` | `db_init()` + `mqtt_init()` 后按 argv 分发 CLI 或进交互模式 |

---

## 4. 跨 Part 集成点

两部分**唯一**的耦合面是 **MQTT 主题**（无共享代码、无直接调用、无共享数据库）：

```
server/signal_manager.py                          main/mqtt_app.c
        │                                                │
        │  publish gate/control (JSON 命令)              │
        │ ─────────────────────────────────────────────> │ handle_command() → 命令队列 → worker
        │                                                │
        │  publish gate/status (JSON 状态/结果)          │
        │ <───────────────────────────────────────────── │ publish_str() / publish_learn_result()
        │                                                │
   on_message() 回调                              mqtt_event_handler()
```

- **下行** `gate/control`：后端（CLI/Home Assistant）发布，固件订阅执行
- **上行** `gate/status`：固件发布，后端订阅接收（学习结果存库 / 发射结果回显）
- 协议细节见 [api-contracts-server.md](./api-contracts-server.md)，集成架构见 [integration-architecture.md](./integration-architecture.md)

---

## 5. 构建产物与忽略目录

| 目录 | 状态 | 说明 |
|------|------|------|
| `build/` | gitignored | ESP-IDF 构建输出 |
| `managed_components/` | gitignored | IDF 管理的第三方组件（cjson/mqtt），由 `dependencies.lock` 恢复 |
| `server/.venv/` | gitignored | Python 虚拟环境 |
| `server/gate_signals.db` | gitignored | 运行时生成的 SQLite 数据库 |
| `.cache/` `_bmad/` `.agents/` | gitignored | 工具/代理相关 |
