# 开发指南 - ESP32 固件（firmware）

> Part: `main/`（embedded） | 生成日期: 2026-07-08

## 1. 前置条件

| 依赖 | 版本 | 说明 |
|------|------|------|
| ESP-IDF | v6.0.1 | `dependencies.lock` 与 `activate_idf.sh` 确认（README 写 v5.x 已过时） |
| Python | 3.12 | IDF 工具链所需虚拟环境 |
| 目标硬件 | ESP32-WROOM-32 + F115 + SYN480R | 见 [硬件文档](./hardware-documentation-firmware.md) |
| USB 串口驱动 | - | `/dev/ttyUSB0` 或 `/dev/cu.SLAB_USBtoUART` |

## 2. 环境搭建

```bash
# 激活 ESP-IDF v6.0.1（仓库提供快捷脚本）
source activate_idf.sh
# 等价于: source ~/.espressif/tools/activate_idf_v6.0.1.sh

# 验证
idf.py --version
```

> **注意**：README 中的 `export IDF_PYTHON_ENV_PATH=~/.espressif/python_env/idf5.5_py3.12_env` 指向 IDF 5.5 环境，与实际 v6.0.1 不符。优先使用 `activate_idf.sh`。

## 3. 配置

```bash
idf.py menuconfig
# 进入 SignalVault Configuration 菜单：
#   - WiFi SSID / Password
#   - RF TX GPIO（默认 4）/ RF RX GPIO（默认 5）
#   - MQTT Broker URL（默认 mqtts://lurj7988.cn）
#   - MQTT Username / Password（默认空）
#   - MQTT Control/Status Topic（默认 gate/control、gate/status）
#   - F115 发射自测 / SYN480R 调试级别 / 噪声底测量（调试用，默认关）
```

或直接编辑 `sdkconfig.defaults` 后 `idf.py reconfigure`。

> **安全提醒**：`sdkconfig` 已纳入 git 跟踪。提交前确保 WiFi 凭据为占位符（`your_wifi_ssid`），真实凭据仅在本地 menuconfig 设置，勿提交。

## 4. 构建 / 烧录 / 监视

```bash
idf.py build                          # 仅编译
idf.py -p /dev/ttyUSB0 flash monitor  # 烧录并监视串口
idf.py -p /dev/ttyUSB0 erase-flash    # 全擦（NVS 残留时排查用）
```

串口监视器中可见：
- `=== SignalVault 433MHz RF Manager ===`
- WiFi/MQTT 连接日志
- `Gate control ready (MQTT: mqtts://lurj7988.cn)`

## 5. 常用开发任务

| 任务 | 方法 |
|------|------|
| 验证 TX 连线 | `menuconfig` 启用 `CONFIG_F115_DEBUG_TEST`，启动时自动跑 `f115_test_all`，万用表测 GPIO4 |
| 调试 RX 噪声 | 启用 `CONFIG_SYN480R_DEBUG_ENABLE` + `SYN480R_DEBUG_NOISE_FLOOR`，启动时测 2s 噪声底 |
| 观察 RX 信号 | `SYN480R_DEBUG_LEVEL=VERBOSE/RAW`，打印脉宽直方图/原始符号 |
| 改 RF 引脚 | menuconfig 改 `RF_TX_GPIO` / `RF_RX_GPIO` |
| 换 MQTT Broker | menuconfig 改 `MQTT_BROKER_URL`（支持 `mqtt://`/`mqtts://`） |

## 6. 代码结构（修改指引）

| 想做什么 | 改哪里 |
|----------|--------|
| 加新 RF 协议 | `rf_control.c`：新增编码器 + 解码分支；`rf_control.h` 加 `RF_PROTOCOL_*` |
| 加新 MQTT 命令 | `mqtt_app.c::handle_command`：加 `action` 分支 + `cmd_msg_t` 字段 + `worker_task` 处理 |
| 改命令队列容量 | `mqtt_app.c::mqtt_app_init` 的 `xQueueCreate(2, ...)` |
| 改 PT2262 时序 | `rf_control.c` 顶部 `PT2262_*_US` 宏 |
| 调学习噪声过滤 | `rf_control.c` 的 `RF_SYMBOL_MIN_US` / `RF_SYNC_GAP_MIN_US` |

## 7. 测试

- **无自动化测试**。
- 硬件验证：`f115_debug` / `syn480r_debug`（见上表）。
- 端到端：用 `mosquitto_pub` 直接发命令，串口 + `gate/status` 订阅观察。

```bash
mosquitto_pub -h lurj7988.cn -p 8883 --tls-use-os-certs -t "gate/control" -m '{"action":"status"}'
# 期望串口/订阅看到 {"status":"online"}
```

## 8. 部署（烧录即部署）

无 OTA、无 Docker。固件通过 USB 烧录到 ESP32，配置在编译期固化于 `sdkconfig`。运行时需 WiFi + 可达 MQTT Broker。

## 9. 依赖管理

- 组件依赖声明于 `main/idf_component.yml`（cjson、mqtt）。
- 锁定版本在 `dependencies.lock`。
- `managed_components/` 由 IDF 自动恢复（gitignored），勿手动改。
