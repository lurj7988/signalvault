# 硬件文档 - ESP32 固件（firmware）

> Part: `main/`（embedded） | 扫描深度: deep | 生成日期: 2026-07-08

SignalVault 硬件由 ESP32 主控 + 两片 433MHz 模块组成：**F115 发射**（TX）与 **SYN480R 接收**（RX），均为 ASK/OOK 基带。本文件汇总硬件清单、电路连接、引脚映射与可配置项。原始 ASCII 电路图与引脚表见 `README.md`，本仓库**无独立原理图/PCB 文件**（无 `.fzz`/`.kicad_pcb`/`schematics/` 等）。

---

## 1. 硬件清单（BOM）

| 器件 | 说明 | 参考价格 |
|------|------|----------|
| ESP32-WROOM-32 开发板 | 主控 MCU | ¥15 |
| F115 433MHz 发射模块 | ASK/OOK 发射，Synoxo 芯片 | ¥1 |
| SYN480R 433MHz 接收模块 | 超外差接收 | ¥2 |
| 杜邦线若干 | 连接用 | ¥2 |
| 单芯铜线 ×2 | 约 17.3cm，接 ANT 引脚作 433MHz 1/4 波长天线 | - |
| 100μF/16V 电解电容 | SYN480R 电源滤波（可选） | ¥0.1 |
| 0.1μF/50V 瓷片电容 | SYN480R 电源滤波（可选） | ¥0.1 |

---

## 2. 引脚连接表

GPIO 可通过 `menuconfig` 修改（见 §4）。下表为默认配置。

| 模块 | 模块引脚 | ESP32 引脚 | 默认 GPIO | 说明 |
|------|---------|-----------|-----------|------|
| F115（发射） | VCC | 3.3V | - | 模块额定供电为 1.8–3.6V，禁止接 5V |
| F115 | GND | GND | - | 共地 |
| F115 | DATA | GPIO4 | `CONFIG_RF_TX_GPIO=4` | RF 发射数据，直连无需上拉/下拉 |
| F115 | ANT | - | - | 接 17.3cm 直导线天线 |
| SYN480R（接收） | VCC | 3.3V | - | 接收模块 3.3V 供电 |
| SYN480R | GND | GND | - | 共地 |
| SYN480R | DO | GPIO27 | `CONFIG_RF_RX_GPIO=27` | RF 接收数据输出 |
| SYN480R | ANT | - | - | 接 17.3cm 直导线天线 |

**电源滤波（可选）：** 100μF 电解 + 0.1μF 瓷片并联于 SYN480R 的 VCC-GND 之间，提升接收稳定性。

**天线：** 433.92MHz 的 1/4 波长 ≈ 17.3cm，使用直硬导线、尽量竖直放置效果最佳。

---

## 3. 电路连接示意

```
                        ┌──────────────────┐
                        │    ESP32 开发板    │
  F115 发射模块          │                  │
  ┌──────────┐          │                  │
  │ VCC  ────┼──────────┼── 3.3V           │
  │ GND  ────┼─────┬────┼── GND            │
  │ DATA ────┼─────┼────┼── GPIO4 (TX)     │
  │ ANT  ────┼──┐  │    │                  │
  └──────────┘  │  │    │                  │
       17.3cm   │  │   SYN480R 接收模块     │
       天线      │  │    ┌──────────┐       │
                │  │    │ VCC  ────┼───────┼── 3.3V
                │  └────┤ GND  ────┼──┬────┼── GND
                │       │ DO   ────┼──┼────┼── GPIO27 (RX)
                │       │ ANT  ────┼──┐    │
                │       └──────────┘  │    │
                │           17.3cm    │    │
                │           天线       │    │
           ┌────┴─────┐               │    │
           │ 100μF +  │───────────────┘    │
           │ 0.1μF    │ (SYN480R VCC-GND)  │
           └──────────┘                    │
```

完整电路图与注意事项见 `README.md` 的"电路连接"章节。

---

## 4. 硬件相关配置（Kconfig）

定义在 `main/Kconfig.projbuild` 的 `SignalVault Configuration` 菜单，通过 `idf.py menuconfig` 修改：

| 配置项 | 类型 | 默认 | 说明 |
|--------|------|------|------|
| `CONFIG_RF_TX_GPIO` | int | 4 | F115 DATA 引脚（RMT TX 通道） |
| `CONFIG_RF_RX_GPIO` | int | 27 | SYN480R DO 引脚（RMT RX 通道） |
| `CONFIG_F115_DEBUG_TEST` | bool | n | 启动时运行 F115 发射自测（验证 TX 连线） |
| `CONFIG_SYN480R_DEBUG_ENABLE` | bool | n | 启用 SYN480R 接收调试监控 |
| `CONFIG_SYN480R_DEBUG_LEVEL` | choice | BASIC | 调试详细度：BASIC / VERBOSE / RAW（仅 ENABLE 时生效） |
| `CONFIG_SYN480R_DEBUG_NOISE_FLOOR` | bool | n | 启动时测 2s 噪声底（仅 ENABLE 时生效） |

---

## 5. RF 硬件接口（RMT 外设）

固件通过 ESP32 **RMT 外设**（而非 bit-bang）处理 433MHz 基带信号，见 `main/rf_control.c`：

- **分辨率**：1MHz（1 tick = 1μs），`RF_RESOLUTION_HZ=1000000`
- **TX 通道**：无载波调制（ASK/OOK 基带直出），`mem_block_symbols=64`，`trans_queue_depth=4`
- **RX 通道**：`mem_block_symbols=192`（3 内存块，容纳多帧用于重复检测）
- **接收过滤**：`signal_range_min_ns=3000`（RMT 硬件下限）、`signal_range_max_ns=15000000`（15ms，覆盖 PT2262 同步头）；软件再过滤 `RF_SYMBOL_MIN_US=200` 以下的短脉冲噪声
- **协议**：
  - PT2262：短脉冲 320μs / 长脉冲 960μs / 同步头 320μs 高 + 10000μs 低，16 位（12 地址 + 4 数据），帧重复 4 次，解码容差 150μs
  - RAW：原始波形录制回放，符号数上限 `RF_RAW_SYMBOLS_MAX=256`，发射时重复 5 次

---

## 6. 调试模块（硬件验证工具）

| 模块 | 文件 | 用途 |
|------|------|------|
| F115 调试 | `main/f115_debug.c/h` | 4 级 TX 自测：GPIO 翻转 → 载波发射 → PT2262 发射 → 原始方波。由 `CONFIG_F115_DEBUG_TEST` 在启动时触发 `f115_test_all()` |
| SYN480R 调试 | `main/syn480r_debug.c/h` | 持续监控接收：脉冲统计、脉宽直方图、原始符号转储、噪声底测量。由 `CONFIG_SYN480R_DEBUG_*` 控制，可在学习期间自动暂停（通过 `rf_control.learn_notify` 回调） |

---

## 7. 待补充

- 无独立原理图/PCB 文件。如有 KiCad/Eagle/Fritzing 原理图或 PCB Gerber，建议放入 `hardware/` 目录并在本文引用。
- 无引脚分配图（pinout diagram）的图片资源，仅有 `README.md` 中的 ASCII 文字图。
