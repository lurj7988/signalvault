# Signal Vault 硬件工程

本目录保存 Signal Vault 的可编辑嘉立创 EDA 工程、PCB 生产文件和外壳设计。新会话处理硬件问题时，先阅读本文件，再阅读对应子目录的 README。

## 当前硬件方案

- 主控：ESP32-WROOM-32E 模组，直接焊接在 PCB 上，不使用开发板。
- 供电与烧录：USB-C 持续供电；CH340C USB 转串口；AMS1117 产生 3.3 V；不使用电池。
- 射频：F115/SYN115 433 MHz 发射模块和 SYN480R 433 MHz 接收模块放在同一块板上。
- 工作方式：接收记录和发射回放由 MQTT 命令触发，不会同时收发。
- GPIO：发射数据为 GPIO4，接收数据为 GPIO27。
- PCB：4 层、约 80.264 × 55.245 mm、1.6 mm FR-4；内层 1 为 GND，内层 2 为 +3V3。
- 自动贴装：26 个顶层 SMT 器件；J2、J3、J4、J5 收板后手工焊接。

## 目录说明

```text
hardware/
├── easyeda/
│   ├── signal-vault.eprj2   # 嘉立创 EDA 专业版可编辑工程源文件
│   └── README.md            # 工程同步和打开说明
├── manufacturing/
│   ├── signal-vault-gerber.zip
│   ├── jlcpcb-bom.csv
│   ├── jlcpcb-cpl.csv
│   ├── manual-assembly.csv
│   └── ORDER_NOTES.md
└── enclosure/
    ├── signal-vault-case.scad
    └── README.md
```

## 当前检查状态

- EasyEDA 原生 PCB DRC：0 个错误。
- 未布线网络：0。
- Gerber ZIP：17 个条目，压缩包完整性检查通过。
- BOM：14 行、共 26 个 SMT 器件。
- CPL：26 个顶层器件，不包含手焊的 J2–J5。
- USB D+/D- 长度差约 0.21 mm，供本板 USB Full-Speed 使用。

完整下单参数和手焊说明见 [manufacturing/ORDER_NOTES.md](manufacturing/ORDER_NOTES.md)。

## 下单前仍需确认

J1 当前工程型号为 `USB3.1TYPE-C16P`，封装为 `USB-C-SMD_TYPE-C-16PIN`，原库编号为 `C9900012665`。它是 16P、侧插、顶层 SMT USB-C 母座；PCB 还包含两个约 0.75 mm 的定位孔，中心距约 5.78 mm。

不要仅凭“16P”或“SMD”替换 J1。替代料必须同时匹配信号焊盘、外壳固定结构、定位孔、插口方向和机械尺寸。当前讨论过的 `C165948 / TYPE-C-31-M-12` 只是候选，尚未完成封装叠图确认，因此不能在 README 中视为已批准替代料。

## 重要约束

- F115 工作电压为 1.8–3.6 V，只接 3.3 V，禁止接 5 V。
- J2：1=+3V3，2=RF_TX，3=GND，4=TX_ANT。
- J3：1=+3V3，2=RF_RX，3=GND，4=RX_ANT。
- 不要把 `signal-vault-pick-and-place-raw.csv` 上传为最终 SMT 坐标文件；应上传 `jlcpcb-cpl.csv`。
- 修改 EDA 工程后必须重新生成并核对 Gerber、BOM、CPL，旧生产文件不会自动更新。
- 外壳仍按首件试装处理，尤其需要核对 USB-C 开口和模块实际高度。
