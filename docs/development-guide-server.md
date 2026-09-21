# 开发指南 - Python 后端（server）

> Part: `server/`（backend） | 生成日期: 2026-07-08

## 1. 前置条件

| 依赖 | 版本 | 说明 |
|------|------|------|
| Python | 3.10+（venv 实测 3.13.5） | README 声明 3.10+ |
| paho-mqtt | ≥2.0.0 | `requirements.txt`，注意 v2.x API（`CallbackAPIVersion.VERSION2`） |
| MQTT Broker | 可达 `mqtts://lurj7988.cn:8883` | 或自备 Broker 并改 `MQTT_URL` |
| sqlite3/ssl/threading | stdlib | 无需安装 |

## 2. 环境搭建

```bash
cd server

# 虚拟环境（已存在 .venv，3.13.5）
python3 -m venv .venv
source .venv/bin/activate

# 依赖
pip install -r requirements.txt
```

## 3. 配置

后端**无配置文件**，常量硬编码在 `server/signal_manager.py` 顶部：

| 常量 | 默认值 | 修改场景 |
|------|--------|----------|
| `MQTT_URL` | `mqtts://lurj7988.cn` | 换 Broker |
| `MQTT_CONTROL_TOPIC` | `gate/control` | 改主题 |
| `MQTT_STATUS_TOPIC` | `gate/status` | 改主题 |
| `DB_PATH` | `gate_signals.db` | 改数据库路径 |

> 改配置 = 改源码常量。如需环境变量化，可自行用 `os.environ.get(...)` 包装。

## 4. 运行

```bash
# 交互模式（无参数）
python signal_manager.py

# 单命令模式
python signal_manager.py learn button_a    # 学习
python signal_manager.py send button_a     # 发射
python signal_manager.py delete button_a   # 删除
python signal_manager.py list              # 列表
```

交互模式命令：`learn <name> | send <name> | delete <name> | list | q 退出`。

## 5. 常用开发任务

| 任务 | 方法 |
|------|------|
| 检查 Broker TLS 连通性 | `python check_mqtt_tls.py`（独立无依赖，手搓 MQTT CONNECT） |
| 查看信号库 | `sqlite3 server/gate_signals.db "SELECT * FROM signals;"` |
| 备份信号库 | 复制 `gate_signals.db`（单文件即完整备份） |
| 调 MQTT 通信 | 直接 `mosquitto_pub`/`mosquitto_sub` 验证契约 |
| 集成 Home Assistant | HA 配置 `shell_command` 调 `python signal_manager.py send <name>` |

## 6. 代码结构（修改指引）

| 想做什么 | 改哪里 |
|----------|--------|
| 加新 CLI 命令 | `cmd_*` 函数 + `interactive_mode` 分支 + `__main__` argv 分发 |
| 加新信号字段 | `signals` 表加列 + `db_add_signal`/`db_get_signal` SQL + `on_message`/`do_send` 序列化 |
| 换 paho-mqtt v1 | `mqtt_init`：`mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)` -> `mqtt.Client()`，回调签名不同 |
| 多设备支持 | 主题加 device_id 段，`MQTT_*_TOPIC` 改为模板 |
| 加 MQTT 认证 | `mqtt_client.username_pw_set(user, pass)` 在 `connect` 前 |

## 7. 测试

- **无自动化测试**。
- 连通性冒烟：`python check_mqtt_tls.py [--insecure] [--cafile ...]`。
- 端到端：固件烧录后 `python signal_manager.py learn test && python signal_manager.py send test`。
- 建议：为 `db_*` 用临时 SQLite 文件加 pytest。

## 8. 部署

无容器化/CI。部署 = 在常驻主机（PC/树莓派/HA 主机）上运行：

- **一次性运行**：每次 `python signal_manager.py <cmd>` 会新建 MQTT 连接，完成后 `loop_stop()`。
- **常驻服务**：可包一层 systemd unit 或 HA addon 持续运行交互模式；或仅用 HA `shell_command` 按需调用。
- 依赖：可达 MQTT Broker、Python 3.10+、paho-mqtt。

## 9. 依赖管理

- 仅 `paho-mqtt>=2.0.0`（`requirements.txt`）。
- 无 lock 文件；如需复现可 `pip freeze > requirements.lock`。
- `.venv/` 已 gitignored。
