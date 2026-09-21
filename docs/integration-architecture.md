# 集成架构

> 仓库类型: multi-part | 扫描深度: deep | 生成日期: 2026-07-08

SignalVault 由两个独立 part 组成，**唯一的集成面是 MQTT**。无共享代码、无共享数据库、无直接函数调用、无 REST/gRPC。两 part 可独立构建、独立部署、独立替换。

---

## 1. 集成点总览

| 集成点 | from | to | 类型 | 协议/格式 | 详情 |
|--------|------|----|------|----------|------|
| 下行命令 | server | firmware | MQTT pub/sub | JSON over mqtts://lurj7988.cn:8883, topic `gate/control`, QoS1 | `learn` / `send`(PT2262\|RAW) / `status` |
| 上行状态 | firmware | server | MQTT pub/sub | JSON over mqtts://lurj7988.cn:8883, topic `gate/status`, QoS1 | 学习结果 / 发射结果 / online / error |
| 物理媒介 | firmware | 目标设备 | 433MHz RF (ASK/OOK) | 电磁波 | F115 发射，SYN480R 接收 |

两 part 通过外部 MQTT Broker（`mqtts://lurj7988.cn`）解耦，互不感知对方实现语言/平台。

---

## 2. 数据流

### 2.1 学习信号流

```
用户 CLI: learn button_a
    │
    ▼
server/signal_manager.py
  do_learn("button_a")
  ├─ set pending_learn_name = "button_a"
  ├─ send_command({"action":"learn","timeout":20000})  ──publish──> gate/control
  │                                                              │
  │                                                              ▼
  │                                          main/mqtt_app.c (固件)
  │                                          MQTT_EVENT_DATA -> handle_command()
  │                                          -> 入队 s_cmd_queue
  │                                          -> worker_task: rf_learn_signal()
  │                                          -> RMT 捕获 + PT2262/RAW 解码
  │                                          -> publish_learn_result() ──publish──> gate/status
  │                                                                              │
  ▼                                                                              ▼
  learn_event.wait()  <────────────────────────────────────── on_message() 回调
  ├─ 取 learn_result (protocol + code/durations)                 ├─ json.loads
  └─ db_add_signal("button_a", protocol, code, durations)        ├─ status=="ok" && action=="learn"
     -> SQLite signals 表                                          ├─ 关联 pending_learn_name
                                                                    └─ db_add_signal()
```

### 2.2 发射信号流

```
用户 CLI: send button_a
    │
    ▼
server/signal_manager.py
  do_send("button_a")
  ├─ db_get_signal("button_a") -> {protocol, code, durations}
  ├─ 拼 payload (PT2262: code; RAW: durations)
  └─ send_command(payload) ──publish──> gate/control
                                         │
                                         ▼
                              main/mqtt_app.c (固件)
                              handle_command() -> 入队
                              -> worker_task: rf_send_pt2262() / rf_send_raw()
                              -> RMT 发射 433MHz -> F115 -> 目标设备动作
                              -> publish_str({"status":"ok","action":"send"}) ──> gate/status
                                                                                    │
  status_event.wait()  <────────────────────────────────────────────── on_message()
  └─ 返回结果给 CLI 显示                                                  └─ last_status = data
```

### 2.3 在线状态流

固件 MQTT 连接成功后立即发布 `{"status":"online"}` 到 `gate/status`；收到 `{"action":"status"}` 命令时也回复 online。

---

## 3. 契约约束（双方需共同遵守）

详见 [api-contracts-server.md](./api-contracts-server.md)。关键不变量：

1. **JSON 编码**：所有消息为 UTF-8 JSON，QoS=1。
2. **action 枚举**：`learn` / `send` / `status`（下行）；`learn` / `send` / `online`（上行 action 字段）。
3. **protocol 枚举**：`PT2262` / `RAW`。PT2262 携带 `code`（hex 字符串），RAW 携带 `durations`（嵌套数组）。
4. **durations 格式**：`[[l0,d0,l1,d1], ...]` 或 `[[d0,d1], ...]`（2 元素简写，level 默认 1/0）；duration 单位 μs，1–32767；level 仅 0/1；符号数 ≤ 256。
5. **错误约定**：`status` 为 `error` 时必带 `message` 字符串。
6. **学习结果无名称**：固件上报的 learn 结果不含信号名，命名/关联由后端用 `pending_learn_name` 完成。

---

## 4. 部署拓扑

```
┌─────────────────────────┐         ┌──────────────────────┐
│  server/ (Python 后端)   │         │  main/ (ESP32 固件)   │
│  signal_manager.py       │         │  烧录到 ESP32-WROOM-32│
│  + gate_signals.db       │         │  + F115 / SYN480R     │
└───────────┬─────────────┘         └──────────┬───────────┘
            │                                  │
            │  mqtts://lurj7988.cn:8883        │
            │  gate/control ◄────publish───────┤  (固件发 status)
            │  gate/status  ────publish───────►│  (后端发 control)
            │                                  │
            ▼                                  ▼
   ┌────────────────────┐              ┌──────────────────┐
   │  MQTT Broker        │              │  433MHz RF        │
   │  (lurj7988.cn:8883) │              │  -> 目标遥控设备   │
   │  TLS, 无认证(默认)   │              └──────────────────┘
   └────────────────────┘
```

- 后端可运行在任何能访问 Broker 的主机（PC/树莓派/HA）。
- 固件通过 WiFi 接入网络后连 Broker。
- 多个 ESP32 共用同一主题时需注意：当前契约无设备 ID 区分，单 Broker+主题组合适用于单设备场景。

---

## 5. 安全模型

| 维度 | 现状 | 建议 |
|------|------|------|
| 传输 | TLS（mqtts://，固件用 ESP CRT bundle，后端用 ssl 默认 CA） | ✓ 已加密 |
| 认证 | MQTT 用户名/密码默认空 | 生产环境应在 menuconfig / signal_manager.py 配置认证 |
| 授权 | 无主题级 ACL | 任何能连 Broker的客户端均可下发 control |
| 信号数据 | SQLite 本地文件，无加密 | 依赖主机文件权限 |

---

## 6. 集成演进建议

- **多设备支持**：当前 `gate/control` / `gate/status` 为全局主题。如需多设备，可引入设备 ID（如 `gate/<device_id>/control`）。
- **Home Assistant 集成**：通过 `shell_command` 调用 `signal_manager.py send <name>`，或直接用 HA MQTT 集成发布 control 消息。
- **断线重连**：固件 MQTT 客户端由 esp_mqtt 组件自动重连；后端 paho-mqtt `loop_start()` 亦自动重连，但当前未处理重连后重新订阅失败的场景（依赖 paho 默认行为）。
