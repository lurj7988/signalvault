# 嘉立创 EDA 工程源文件

`signal-vault.eprj2` 是 Signal Vault 的嘉立创 EDA 专业版可编辑工程文件，包含原理图、PCB、器件和工程历史。它是 SQLite 格式的单文件工程，但应通过嘉立创 EDA 专业版打开，不要手工编辑数据库内容。

## 来源

本机工作工程路径：

```text
/Users/lurenjie/Documents/LCEDA-Pro/projects/signal-vault.eprj2
```

仓库快照路径：

```text
hardware/easyeda/signal-vault.eprj2
```

仓库中的文件是本机工作工程的原样副本，已通过 SHA-256 对比确认逐字节一致，并通过 `PRAGMA integrity_check` 检查。

## 在嘉立创 EDA 中恢复

1. 将 `signal-vault.eprj2` 复制到本机单独的工作目录。
2. 在嘉立创 EDA 专业版中打开该文件。
3. 打开后检查原理图页和 PCB 页是否齐全，再继续编辑。

该文件可以直接使用嘉立创 EDA 专业版打开。需要同时保留一个独立工作副本时，也可以先复制到 `Documents/LCEDA-Pro/projects/` 再打开。

## 更新仓库快照

1. 在嘉立创 EDA 中保存工程。
2. 确认源文件为 `Documents/LCEDA-Pro/projects/signal-vault.eprj2`。
3. 将原工程文件直接复制并覆盖仓库快照。
4. 对仓库快照运行 `PRAGMA integrity_check`，结果必须为 `ok`。
5. 如果电路或 PCB 有变化，重新导出并核对 `hardware/manufacturing/` 中的 Gerber、BOM 和 CPL。

示例命令：

```bash
cp /Users/lurenjie/Documents/LCEDA-Pro/projects/signal-vault.eprj2 \
  hardware/easyeda/signal-vault.eprj2
sqlite3 -readonly hardware/easyeda/signal-vault.eprj2 \
  'PRAGMA integrity_check;'
```

## 新会话交接

新会话开始硬件工作时，依次读取：

1. `hardware/README.md`
2. `hardware/manufacturing/ORDER_NOTES.md`
3. 本文件

若要通过 `easyeda-agent` 操作当前 EDA 页面，必须先执行该 skill 要求的版本门禁。工程文件可以直接从 Git 获取，但当前 EasyEDA 页面、连接器状态和未保存修改仍需现场检查。
