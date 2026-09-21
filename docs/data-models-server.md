# 数据模型 - Python 后端（server）

> Part: `server/`（backend） | 扫描深度: deep | 生成日期: 2026-07-08

后端使用 **SQLite**（Python 标准库 `sqlite3`）持久化信号数据。数据库文件 `gate_signals.db` 位于运行目录（即 `server/` 下，已加入 `.gitignore`）。无迁移系统——表结构在每次启动时通过 `CREATE TABLE IF NOT EXISTS` 幂等创建（见 `signal_manager.py::db_init`）。

---

## 1. 数据库概览

| 项 | 值 |
|----|----|
| 引擎 | SQLite（文件型，单文件 `gate_signals.db`） |
| 驱动 | Python `sqlite3`（标准库） |
| 连接策略 | 每次操作新建连接，`finally: conn.close()`（无连接池，单用户场景足够） |
| 迁移策略 | 无独立迁移工具；`db_init()` 幂等建表 |
| 并发 | 单进程，主线程 + MQTT 回调线程共享（GIL 保护） |

---

## 2. 表结构：`signals`

存储学习到的 433MHz 信号。每条信号由用户命名，支持两种协议。

| 字段 | 类型 | 约束 | 说明 |
|------|------|------|------|
| `id` | INTEGER | PRIMARY KEY AUTOINCREMENT | 自增主键 |
| `name` | TEXT | UNIQUE NOT NULL | 用户赋予的信号名称（如 `button_a`），唯一 |
| `protocol` | TEXT | NOT NULL | 协议标识：`PT2262` 或 `RAW` |
| `code` | TEXT | 可空 | PT2262 编码的 hex 字符串（如 `0x1A2B`）；RAW 协议时为 NULL |
| `durations` | TEXT | 可空 | RAW 波形的 JSON 字符串（`[[l0,d0,l1,d1], ...]`）；PT2262 时为 NULL |
| `created_at` | TIMESTAMP | DEFAULT CURRENT_TIMESTAMP | 创建时间 |

### 建表 SQL（`db_init`）

```sql
CREATE TABLE IF NOT EXISTS signals (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT UNIQUE NOT NULL,
    protocol TEXT NOT NULL,
    code TEXT,
    durations TEXT,
    created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP
)
```

---

## 3. 字段语义与协议映射

`protocol` 决定 `code` / `durations` 哪个有效，二者互斥：

| protocol | 有效字段 | 内容格式 | 示例 |
|----------|---------|---------|------|
| `PT2262` | `code` | 16 位 hex 字符串（固件 `strtol(base=0)` 解析，范围 0–0xFFFF） | `0x1A2B` |
| `RAW` | `durations` | JSON 数组字符串，每项 `[level0, duration0, level1, duration1]`，单位 μs | `[[1,320,0,960],[1,320,0,320]]` |

**注意：** `durations` 在数据库中以 JSON 字符串存储。`on_message` 收到固件上报时用 `json.dumps(data.get("durations"))` 序列化写入；`do_send` 取出时用 `json.loads()` 反序列化后下发。`code` 始终是字符串，固件侧再解析为整数。

---

## 4. 数据访问模式（CRUD）

均通过 `db_*` 函数封装，无 ORM：

| 操作 | 函数 | SQL |
|------|------|-----|
| 创建/更新 | `db_add_signal(name, protocol, code, durations)` | `INSERT OR REPLACE INTO signals (name, protocol, code, durations) VALUES (?,?,?,?)` |
| 读取单条 | `db_get_signal(name)` | `SELECT protocol, code, durations FROM signals WHERE name = ?` |
| 读取列表 | `db_list_signals()` | `SELECT name, protocol, code, created_at FROM signals ORDER BY id` |
| 删除 | `db_delete_signal(name)` | `DELETE FROM signals WHERE name = ?` |

`INSERT OR REPLACE` 意味着同名信号会被覆盖（`name` 有 UNIQUE 约束）。`db_add_signal` 捕获 `sqlite3.IntegrityError` 仅作为兜底（实际由 OR REPLACE 避免）。

---

## 5. 数据流

```
学习：固件 RMT 捕获 → MQTT gate/status (protocol+code/durations)
       → 后端 on_message → db_add_signal(name, ...) → SQLite

发射：用户 CLI send <name> → db_get_signal(name) → 拼 MQTT payload
       → MQTT gate/control → 固件 RMT 发射
```

ESP32 本身不存储任何信号，所有信号状态集中在此 SQLite 库；ESP32 断电不影响数据。

---

## 6. 备份与运维

- 数据库文件：`server/gate_signals.db`（运行目录下生成）
- 备份方式：直接复制该文件（SQLite 单文件，离线复制即完整备份）
- 已纳入 `.gitignore`，不会误提交
- 无索引（`name` 的 UNIQUE 隐含索引足够查询）；信号量级通常为数十条，无需优化
