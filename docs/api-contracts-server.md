# API 契约 - Python 后端（server）

> Part: `server/`（backend） | 扫描深度: deep | 生成日期: 2026-07-08

SignalVault 后端并非传统 REST 服务，其"API"由三层接口构成：**MQTT 主题契约**（后端 ↔ 固件之间的核心协议）、**CLI 命令**（用户 ↔ 后端）、**Python 函数接口**（脚本内部可复用 API）。本文档完整记录三层契约。

---

## 1. MQTT 主题契约（核心 API）

后端通过 MQTT 与 ESP32 固件通信。后端订阅 `gate/status`、向 `gate/control` 发布命令；固件反之。所有消息为 JSON，QoS=1（至少一次送达）。

### 1.1 下行命令（后端 → 固件，topic = `gate/control`）

| action | 完整消息体 | 说明 | 固件处理 |
|--------|-----------|------|---------|
| `learn` | `{"action":"learn","timeout":15000}` | 学习信号，`timeout` 为毫秒超时（可选，默认 15000） | `rf_learn_signal()` 捕获后上报结果 |
| `send` (PT2262) | `{"action":"send","protocol":"PT2262","code":"0x1A2B"}` | 发射 PT2262 编码，`code` 为 16 位 hex 字符串 | `rf_send_pt2262()` |
| `send` (RAW) | `{"action":"send","protocol":"RAW","durations":[[l0,d0,l1,d1],...]}` | 发射原始波形，`durations` 为符号数组 | `rf_send_raw()` |
| `status` | `{"action":"status"}` | 查询在线状态 | 立即回复 `{"status":"online"}` |

**下行命令字段约束（固件侧校验，见 `mqtt_app.c::handle_command`）：**

- `action`：必填字符串，取值 `learn` / `send` / `status`，否则返回 `{"status":"error","message":"Unknown action: ..."}`
- `send` 必须带 `protocol`（`PT2262` 或 `RAW`），否则 `Missing protocol`
- PT2262 必须带 `code`（hex 字符串，解析后 0–0xFFFF），否则 `Missing code` / `Invalid code format`
- RAW 必须带 `durations` 数组，每项为 2 元素 `[d0,d1]` 或 4 元素 `[l0,d0,l1,d1]`；持续时间 1–32767μs，level 仅 0/1；符号数 ≤ 256；否则 `Invalid durations format`
- 命令解析后异步入队 `s_cmd_queue`（容量 2），队列满时返回 `Command queue busy`

### 1.2 上行状态（固件 → 后端，topic = `gate/status`）

| 触发 | 消息体 |
|------|--------|
| MQTT 连接成功 | `{"status":"online"}` |
| 学习成功（PT2262） | `{"status":"ok","action":"learn","protocol":"PT2262","code":"0xXXXX"}` |
| 学习成功（RAW） | `{"status":"ok","action":"learn","protocol":"RAW","symbol_count":N,"durations":[[l0,d0,l1,d1],...]}` |
| 学习失败 | `{"status":"error","action":"learn","message":"Learn failed, no signal detected"}` |
| 发射成功 | `{"status":"ok","action":"send"}` |
| 发射失败 | `{"status":"error","action":"send","message":"Send failed"}` |
| 状态查询响应 | `{"status":"online"}` |
| 各类参数错误 | `{"status":"error","message":"..."}` |

### 1.3 后端 MQTT 配置

定义在 `server/signal_manager.py` 顶部（常量，非配置文件）：

| 常量 | 值 | 说明 |
|------|----|------|
| `MQTT_URL` | `mqtts://lurj7988.cn` | Broker URL，`mqtts` 走 TLS(8883)，`mqtt` 走明文(1883) |
| `MQTT_CONTROL_TOPIC` | `gate/control` | 下行命令主题 |
| `MQTT_STATUS_TOPIC` | `gate/status` | 上行状态主题 |

TLS：当 scheme 为 `mqtts` 时，使用 `ssl.create_default_context()` 默认 CA 验证。未配置用户名/密码（与固件默认一致）。

---

## 2. CLI 命令接口（用户 → 后端）

入口：`python signal_manager.py [命令] [参数]`。无参数时进入交互模式。

| 命令 | 用法 | 行为 |
|------|------|------|
| `learn` | `signal_manager.py learn <name>` | 向固件下发学习命令，捕获后以 `<name>` 存入 SQLite（默认超时 20s） |
| `send` | `signal_manager.py send <name>` | 从 SQLite 取 `<name>` 信号，下发固件发射 |
| `delete` | `signal_manager.py delete <name>` | 从 SQLite 删除信号 |
| `list` | `signal_manager.py list` | 列出所有信号（名称、协议、创建时间） |
| （无参数） | `signal_manager.py` | 交互模式，循环读取 `learn/send/delete/list/q` |

交互模式命令格式：`learn <name> | send <name> | delete <name> | list | q 退出`。

---

## 3. Python 函数接口（程序matic API）

`signal_manager.py` 内部可复用函数，可作为库被外部脚本调用（如 Home Assistant `shell_command`）。

### 数据库层（`db_*`）

| 函数 | 签名 | 说明 |
|------|------|------|
| `db_init()` | `() -> None` | 建表（`CREATE TABLE IF NOT EXISTS signals`） |
| `db_list_signals()` | `() -> list[tuple]` | 返回 `[(name, protocol, code, created_at), ...]` |
| `db_add_signal(name, protocol, code=None, durations=None)` | `-> bool` | 插入或替换信号（`INSERT OR REPLACE`），重名返回 False |
| `db_delete_signal(name)` | `-> bool` | 删除，返回是否删除 |
| `db_get_signal(name)` | `-> dict\|None` | 返回 `{"protocol","code","durations"}` 或 None |

### MQTT / 业务层

| 函数 | 签名 | 说明 |
|------|------|------|
| `mqtt_init()` | `() -> None` | 初始化并连接 MQTT 客户端，启动后台 `loop_start()` 线程，10s 超时 |
| `send_command(payload, timeout=5)` | `(dict, int) -> dict` | 发布命令到 `gate/control`，等待 `gate/status` 响应（`status_event`），超时返回错误 |
| `do_learn(name, timeout=20)` | `(str, int) -> dict` | 完整学习流程：设 `pending_learn_name` → 下发 learn → 等待 `learn_event` → 返回结果 |
| `do_send(name)` | `(str) -> dict` | 取信号 → 下发 send → 返回结果 |

### 并发模型

- MQTT 回调在 `loop_start()` 后台线程执行；主线程为 CLI/交互。
- 跨线程传递：`status_event` / `learn_event`（`threading.Event`）+ `last_status` / `learn_result` 全局变量。
- `pending_learn_name` 受 `pending_learn_lock` 保护，确保学习结果与名称正确关联。
- 线程安全依赖 CPython GIL（源码注释已说明：一写一读，wait 返回后读）。

---

## 4. 集成要点

- 后端是 MQTT 契约的"主动方"：所有下行命令由后端或用户 CLI 发起；固件仅响应。
- 学习流程的"命名"发生在后端：固件上报的 `learn` 结果不含名称，后端用 `pending_learn_name` 关联后存库。
- 发射流程的"取值"发生在后端：固件不存任何信号，后端从 SQLite 取出 `code` 或 `durations` 下发。
- 错误约定：`status` 字段为 `ok`/`error`/`online`；`error` 必带 `message`。
