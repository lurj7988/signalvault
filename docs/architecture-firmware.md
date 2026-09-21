# 架构文档 - ESP32 固件（firmware）

> Part: `main/`（embedded） | 扫描深度: deep | 生成日期: 2026-07-08

---

## 1. 执行摘要

SignalVault 固件运行于 ESP32-WROOM-32，负责 433MHz 射频信号的**学习**（SYN480R 接收 + RMT 捕获 + 协议解码）与**重放**（F115 发射 + RMT 编码），通过 MQTT 与后端通信。基于 ESP-IDF v6.0.1，C 语言，模块化分层架构，事件驱动（MQTT 命令 -> RF 动作）。

## 2. 技术栈

| 类别 | 技术 | 版本 | 说明 |
|------|------|------|------|
| 框架 | ESP-IDF | 6.0.1 | `dependencies.lock` 确认（README 误写 v5.x） |
| 语言 | C | C11（IDF 默认） | 全部源码 |
| 目标 MCU | ESP32 | - | `target=esp32` |
| RTOS | FreeRTOS | IDF 内置 | 任务/队列/事件 |
| WiFi | esp_wifi | IDF 内置 | Station 模式 |
| MQTT | espressif/mqtt | 1.0.0 | 组件依赖 |
| JSON | espressif/cjson | 1.7.19 | 组件依赖 |
| RF 驱动 | esp_driver_rmt, esp_driver_gpio | IDF 内置 | RMT 外设收发 |
| 存储 | nvs_flash | IDF 内置 | WiFi 配置存储 |
| TLS | mbedTLS cert bundle | IDF 内置 | `sdkconfig.defaults` 启用 full bundle |

## 3. 架构模式

**模块化分层固件 + 事件驱动**：

- **应用层** `main.c`：`app_main()` 顺序初始化（NVS → RF → 调试 → WiFi → MQTT），之后空循环保活。
- **通信层** `mqtt_app`：MQTT 事件回调 → JSON 解析（cJSON）→ 命令入队 → 独立 `worker_task` 执行 → 发布 status。命令队列（`s_cmd_queue`，容量 2）解耦 MQTT 回调与 RF 执行。
- **RF 层** `rf_control`：RMT TX/RX 通道管理、PT2262 编解码器、RAW 录制回放、信号学习（噪声过滤 + 重复帧检测）。
- **网络层** `wifi_station`：WiFi Station 连接管理。
- **调试层** `syn480r_debug` / `f115_debug`：可选，Kconfig 开关控制，硬件验证用。

## 4. 数据架构

固件**不持久化任何信号数据**。所有信号存储在后端 SQLite。固件仅：
- 临时保存 RMT 捕获的符号（`rf_learn_result_t`，最多 256 符号）于栈/局部，学习完成后立即通过 MQTT 上报并丢弃。
- NVS 仅用于 WiFi 凭据（ESP-IDF 标准 `nvs_flash`）。

## 5. API / 通信设计

固件对外接口即 MQTT 主题契约（见 [api-contracts-server.md](./api-contracts-server.md)）：
- 订阅 `gate/control`，解析 `action`（learn/send/status）。
- 发布 `gate/status`，上报执行结果。
- 命令解析严格校验（`handle_command` + `parse_durations`），错误返回 JSON error。

## 6. 模块概览

| 模块 | 职责 | 关键 API |
|------|------|---------|
| `main.c` | 入口与初始化编排 | `app_main()` |
| `rf_control` | RF 收发核心 | `rf_control_init`, `rf_learn_signal`, `rf_send_pt2262`, `rf_send_raw` |
| `mqtt_app` | MQTT 客户端 + 命令分发 | `mqtt_app_init`, `mqtt_app_start`, `mqtt_app_publish_status` |
| `wifi_station` | WiFi 连接 | `wifi_station_init`, `wifi_station_is_connected` |
| `syn480r_debug` | RX 调试监控 | `syn480r_debug_init/start/stop/capture` |
| `f115_debug` | TX 自测 | `f115_test_all` 等 4 级测试 |

## 7. 源码树

见 [source-tree-analysis.md](./source-tree-analysis.md) §2.1。

## 8. 开发工作流

1. `source activate_idf.sh`（激活 ESP-IDF v6.0.1）
2. `idf.py menuconfig`（配置 WiFi / RF GPIO / MQTT）
3. `idf.py -p /dev/ttyUSB0 flash monitor`

详见 [development-guide-firmware.md](./development-guide-firmware.md)。

## 9. 部署架构

- 部署 = 烧录固件到 ESP32。无 OTA（当前版本）、无 Docker。
- 运行时依赖：WiFi 网络 + 可达的 MQTT Broker。
- 配置全部通过 `sdkconfig`（menuconfig）在编译期固化。

## 10. 测试策略

- **无自动化测试**。当前依赖：
  - `f115_debug`（Kconfig `CONFIG_F115_DEBUG_TEST`）：启动时 TX 自测，万用表/接收模块验证。
  - `syn480r_debug`（Kconfig `CONFIG_SYN480R_DEBUG_*`）：RX 监控统计、噪声底测量。
  - 串口日志（`ESP_LOGI/W/E`）+ MQTT 消息观察。
- 建议：可引入 `unity`（IDF 自带）为 PT2262 编解码、`parse_durations`、`detect_repeating_frame` 等纯函数添加单元测试。

## 11. 硬件接口

见 [hardware-documentation-firmware.md](./hardware-documentation-firmware.md)。F115 TX=GPIO4，SYN480R RX=GPIO27（默认，可改）。
