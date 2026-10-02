# SignalVault

通过 ESP32 捕获、存储、重放 433MHz 射频信号，支持任意遥控器协议。SignalVault 由 ESP32 负责学习和回放信号，服务端负责保存、命名和再次下发信号。

## 工作原理

```
Python 后端 → MQTT → ESP32 → 433MHz RF → 目标设备
```

1. ESP32 通过 SYN480R 接收模块**捕获**任意 433MHz 遥控器信号
2. 捕获的信号数据通过 MQTT 上报给后端服务器，由 SQLite 数据库**存储管理**
3. 控制时后端将信号数据通过 MQTT **下发**给 ESP32，通过 F115 发射模块**重放**信号

## 硬件清单

| 器件 | 说明 | 参考价格 |
|------|------|----------|
| ESP32-WROOM-32 开发板 | 主控 | ¥15 |
| F115 433MHz 发射模块 | ASK/OOK 发射，Synoxo 芯片 | ¥1 |
| SYN480R 433MHz 接收模块 | 超外差接收 | ¥2 |
| 杜邦线若干 | 连接用 | ¥2 |
| 单芯铜线 x2 | 约 17.3cm，接在 ANT 引脚作为 433MHz 1/4 波长天线 | - |
| 100μF/16V 电解电容 | SYN480R 电源滤波（可选） | ¥0.1 |
| 0.1μF/50V 瓷片电容 | SYN480R 电源滤波（可选） | ¥0.1 |

## 电路连接

```
                        ┌──────────────────┐
                        │    ESP32 开发板    │
                        │                  │
  F115 发射模块          │                  │
  ┌──────────┐          │                  │
  │ VCC  ────┼──────────┼── 3.3V          │
  │ GND  ────┼─────┬────┼── GND           │
  │ DATA ────┼─────┼────┼── GPIO4         │
  │ ANT  ────┼──┐  │    │                  │
  └──────────┘  │  │    │                  │
        17.3cm  │  │    │                  │
        天线    │  │    │                  │
                │  │    SYN480R 接收模块    │
                │  │    ┌──────────┐       │
                │  │    │ VCC  ────┼───────┼── 3.3V
                │  └────┤ GND  ────┼──┬────┼── GND
                │       │ DO   ────┼──┼────┼── GPIO27
                │       │ ANT  ────┼──┐    │
                │       └──────────┘  │    │
                │              17.3cm  │    │
                │              天线    │    │
                │                     │    │
           ┌────┴─────┐               │    │
           │ 100μF +  │───────────────┘    │
           │ 0.1μF    │  (SYN480R VCC-GND) │
           └──────────┘                     │
                                            │
           100μF(+) ── SYN480R VCC          │
           100μF(-) ── SYN480R GND          │
           0.1μF    ── SYN480R VCC-GND      │
           └────────────────────────────────┘
```

### 引脚连接表

| 模块 | 引脚 | ESP32 引脚 | 说明 |
|------|------|-----------|------|
| F115 | VCC | 3.3V | 模块额定供电为 1.8–3.6V，禁止接 5V |
| F115 | GND | GND | 共地 |
| F115 | DATA | GPIO4 | RF 发射数据，可通过 menuconfig 修改 |
| F115 | ANT | - | 接 17.3cm 直导线作为天线 |
| SYN480R | VCC | 3.3V | 接收模块 3.3V 供电 |
| SYN480R | GND | GND | 共地 |
| SYN480R | DO | GPIO27 | RF 接收数据输出，可通过 menuconfig 修改 |
| SYN480R | ANT | - | 接 17.3cm 直导线作为天线 |

### 注意事项

- F115 发射模块的 DATA 引脚直连 ESP32 GPIO，无需上拉/下拉电阻
- SYN480R 空闲时 DO 引脚会持续输出噪声，软件已通过 RMT 最小信号宽度过滤处理
- VCC 与 GND 之间并联电容可提高接收稳定性
- 天线长度为 433.92MHz 的 1/4 波长 ≈ 17.3cm，使用直硬导线效果最佳

## 软件说明

### 环境要求

- ESP-IDF v5.x
- Python 3.10+
- MQTT Broker（默认使用 mqtts://lurj7988.cn）

### 项目结构

```
SignalVault/
├── CMakeLists.txt              # 项目构建配置
├── sdkconfig.defaults          # 默认 SDK 配置
├── main/
│   ├── CMakeLists.txt          # 组件构建配置
│   ├── Kconfig.projbuild       # menuconfig 配置项
│   ├── main.c                  # 入口，初始化各模块
│   ├── rf_control.c/h          # 433MHz RF 收发控制
│   ├── mqtt_app.c/h            # MQTT 客户端
│   ├── wifi_station.c/h        # WiFi Station 连接
│   ├── syn480r_debug.c/h       # SYN480R 接收调试模块
│   └── f115_debug.c/h          # F115 发射调试模块
└── server/
    ├── signal_manager.py       # Python 信号管理脚本
    └── requirements.txt        # Python 依赖
```

### 编译与烧录

1. 配置 WiFi、GPIO 和 MQTT：

```bash
# 加载 ESP-IDF 环境（注意使用 Python 3.12 虚拟环境）
export IDF_PATH=~/esp/esp-idf
export IDF_PYTHON_ENV_PATH=~/.espressif/python_env/idf5.5_py3.12_env
source ~/esp/esp-idf/export.sh

idf.py menuconfig
# 进入 SignalVault Configuration
# 设置 WiFi SSID / Password
# 设置 RF TX GPIO（默认 GPIO4）/ RF RX GPIO（默认 GPIO27）
# 设置 MQTT Broker URL（默认 mqtts://lurj7988.cn）
# 设置 MQTT 主题（默认 gate/control、gate/status）
```

或直接修改 `sdkconfig.defaults`：

```
CONFIG_ESP_WIFI_SSID="你的WiFi名称"
CONFIG_ESP_WIFI_PASSWORD="你的WiFi密码"
```

2. 编译烧录：

```bash
idf.py -p /dev/ttyUSB0 flash monitor
```

3. 串口监视器中会显示 MQTT 连接成功的信息。

### 使用方法

#### 方式一：直接通过 MQTT

学习信号（15 秒内按遥控器）：

```bash
mosquitto_pub -h lurj7988.cn -p 8883 --tls-use-os-certs -t "gate/control" -m '{"action":"learn"}'
```

ESP32 捕获信号后通过 `gate/status` 上报：

```json
{"status":"ok","action":"learn","protocol":"PT2262","code":"0x1A2B"}
```

发射信号：

```bash
# PT2262 编码
mosquitto_pub -h lurj7988.cn -p 8883 --tls-use-os-certs -t "gate/control" \
  -m '{"action":"send","protocol":"PT2262","code":"0x1A2B"}'

# 原始波形（完整 RMT 符号格式：[level0,duration0,level1,duration1]）
mosquitto_pub -h lurj7988.cn -p 8883 --tls-use-os-certs -t "gate/control" \
  -m '{"action":"send","protocol":"RAW","durations":[[1,320,0,960],[1,320,0,320],...]}'
```

#### 方式二：通过后端管理信号

1. 安装依赖：

```bash
cd server
pip install -r requirements.txt
```

2. 命令行使用：

```bash
# 学习信号
python signal_manager.py learn button_a

# 发送信号
python signal_manager.py send button_a

# 删除信号
python signal_manager.py delete button_a

# 列出所有信号
python signal_manager.py list

# 交互模式
python signal_manager.py
```

3. 交互模式示例：

```
433MHz RF 信号管理
命令: learn <name> | send <name> | delete <name> | list | q 退出
--------------------------------------------------

> learn button_a
学习信号 'button_a'，请在 15 秒内按遥控器...
学习成功: PT2262 0x1A2B

> list
  button_a (PT2262) [2026-05-18 10:00:00]
  button_b (RAW) [2026-05-18 10:01:00]

> send button_a
发送成功: {"status":"ok","action":"send"}

> delete button_b
已删除信号: button_b

> q
再见!
```

信号数据存储在 SQLite 数据库 `gate_signals.db` 中，重启不会丢失。

可以给信号取任意名称，适用于任何 433MHz 遥控设备。

## MQTT 协议参考

| 主题 | 方向 | 消息格式 | 说明 |
|------|------|----------|------|
| `gate/control` | 下发 | `{"action":"learn","timeout":15000}` | 学习信号（毫秒超时，默认 15 秒） |
| `gate/control` | 下发 | `{"action":"send","protocol":"PT2262","code":"0x1A2B"}` | 发射 PT2262 编码 |
| `gate/control` | 下发 | `{"action":"send","protocol":"RAW","durations":[[l0,d0,l1,d1],...]}` | 发射原始波形 |
| `gate/control` | 下发 | `{"action":"status"}` | 查询在线状态 |
| `gate/status` | 上报 | `{"status":"ok","action":"learn","protocol":"PT2262","code":"0xXXXX"}` | 学习结果 |
| `gate/status` | 上报 | `{"status":"ok","action":"send"}` | 发射结果 |
| `gate/status` | 上报 | `{"status":"online"}` | ESP32 上线通知 |

所有消息均为 JSON 格式，QoS 为 1（至少一次送达）。

## 常见问题

**Q: 信号学习失败怎么办？**
A: 确保遥控器靠近 SYN480R 接收模块（10cm 以内），按下遥控器按钮保持 1-2 秒。也可以多次尝试，系统会自动选择最新捕获的信号。

**Q: 发射距离不够远？**
A: F115 发射模块应使用 3.3V 供电（额定范围 1.8–3.6V，禁止接 5V）。确保天线为 17.3cm 直导线且尽量竖直放置。

**Q: ESP32 断电后信号会丢失吗？**
A: 信号数据存储在后端服务器的 SQLite 数据库中，ESP32 断电不影响。ESP32 本身不存储信号。

**Q: MQTT Broker 安全吗？**
A: 当前默认使用 `mqtts://lurj7988.cn` 通过 TLS 连接。生产环境仍建议配置用户名/密码认证，并可在 `menuconfig` 中修改 Broker 地址和认证信息。

**Q: 如何与 Home Assistant 集成？**
A: 在 Home Assistant 中配置 MQTT 集成，通过 `shell_command` 调用 `python signal_manager.py send <name>` 发射信号，或直接通过 MQTT 发送包含信号数据的 JSON 命令。
