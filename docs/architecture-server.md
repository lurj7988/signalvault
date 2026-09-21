# 架构文档 - Python 后端（server）

> Part: `server/`（backend） | 扫描深度: deep | 生成日期: 2026-07-08

---

## 1. 执行摘要

SignalVault 后端是单文件 Python 服务（`signal_manager.py`），承担信号**持久化**（SQLite）与**人机交互**（CLI/交互模式）职责，通过 MQTT 与 ESP32 固件协作完成信号的"命名-存储-下发"。无 Web 框架、无 REST、无 ORM，仅用标准库 + paho-mqtt。

## 2. 技术栈

| 类别 | 技术 | 版本 | 说明 |
|------|------|------|------|
| 语言 | Python | 3.10+（venv 实测 3.13.5） | README 声明 3.10+ |
| MQTT | paho-mqtt | ≥2.0.0 | `requirements.txt` |
| 数据库 | SQLite | stdlib `sqlite3` | 文件 `gate_signals.db` |
| TLS | ssl | stdlib | `ssl.create_default_context()` |
| 并发 | threading | stdlib | `Event`/`Lock`，GIL 依赖 |

## 3. 架构模式

**单文件服务 + 事件驱动 + 后台线程**：

- **入口层** `__main__`：`db_init()` + `mqtt_init()` 后按 argv 分发 CLI 或进交互模式。
- **MQTT 层**：`loop_start()` 启动后台线程，`on_connect` 订阅 `gate/status`，`on_message` 处理上行状态（学习结果存库）。
- **业务层** `do_learn` / `do_send`：编排"下发命令 → 等待响应"流程，靠 `status_event`/`learn_event` 同步。
- **持久层** `db_*`：每次操作新建 SQLite 连接（无连接池），`INSERT OR REPLACE` 实现 upsert。
- **表现层** `cmd_*` / `interactive_mode`：CLI 输出与交互循环。

跨线程同步：MQTT 回调线程写 `last_status`/`learn_result`，主线程 `wait()` 返回后读；`pending_learn_name` 受 `pending_learn_lock` 保护。

## 4. 数据架构

见 [data-models-server.md](./data-models-server.md)。单表 `signals`，6 字段，`name` 唯一。无迁移系统，`CREATE TABLE IF NOT EXISTS` 幂等建表。

## 5. API / 通信设计

见 [api-contracts-server.md](./api-contracts-server.md)。三层接口：
1. **MQTT 主题契约**（与固件）：`gate/control` 下行、`gate/status` 上行。
2. **CLI**（与用户）：`learn/send/delete/list` + 交互模式。
3. **Python 函数**（与外部脚本）：`db_*` / `do_*` 可作库调用。

## 6. 模块概览

`signal_manager.py` 内部按功能分区（非独立文件）：

| 区 | 函数 | 职责 |
|----|------|------|
| SQLite | `db_init`, `db_list_signals`, `db_add_signal`, `db_delete_signal`, `db_get_signal` | CRUD |
| MQTT | `on_connect`, `on_message`, `mqtt_init`, `send_command` | 连接/回调/发布 |
| 业务 | `do_learn`, `do_send` | 编排学习/发射流程 |
| CLI | `cmd_learn`, `cmd_send`, `cmd_delete`, `cmd_list`, `print_usage`, `interactive_mode` | 用户界面 |

辅助：`check_mqtt_tls.py` 独立运维工具（手搓 MQTT CONNECT 包测 TLS，无第三方依赖）。

## 7. 源码树

见 [source-tree-analysis.md](./source-tree-analysis.md) §2.2。

## 8. 开发工作流

1. `cd server`
2. `python -m venv .venv && source .venv/bin/activate`（已存在 .venv，3.13.5）
3. `pip install -r requirements.txt`
4. `python signal_manager.py`（交互模式）或带命令参数

详见 [development-guide-server.md](./development-guide-server.md)。

## 9. 部署架构

- 部署 = 在能访问 MQTT Broker 的主机上运行 Python 脚本。无容器化、无 CI。
- 可常驻运行（如 systemd/HA shell_command 调用）。
- 依赖：可达 `mqtts://lurj7988.cn:8883`、Python 3.10+、paho-mqtt。

## 10. 测试策略

- **无自动化测试**。`check_mqtt_tls.py` 可视为连通性冒烟工具。
- 建议：可为 `db_*`（用临时 SQLite 文件）和 `parse_mqtt_url` 逻辑（已内联在 `mqtt_init`）添加 pytest。

## 11. 安全

- TLS：`ssl.create_default_context()`（验证 Broker 证书）。
- 认证：MQTT 用户名/密码默认空（与固件一致）。生产建议配置。
- 信号数据：本地 `gate_signals.db`，依赖主机文件权限。
