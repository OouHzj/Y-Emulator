# 内置金手指与内存扫描模块 · Cheat Engine & Memory Scanner

Y-Emulator 将金手指解析、Action Replay 码执行与实时内存数值搜索作为**内置核心模块**（`src/core/cheat.{h,cpp}`、`src/core/cheat_text.{h,cpp}`、`src/core/scanner.{h,cpp}`、`src/core/memlib.{h,cpp}`）提供，在 Windows 桌面端与 Android 端均可直接开关使用。

---

## 一、支持的输入格式

1. **R4 `usrcheat.dat` 二进制数据库**：
   - 解析 `"R4 CheatCode"` 头部、游戏索引（按 4 字符游戏码与 CRC32 匹配）、分类文件夹、互斥单选（One Hot）与码字列表；
   - 配套脚本 [`tools/usrcheat.py`](../tools/usrcheat.py) 支持查询库信息、搜索游戏与导出 JSON/Markdown。
2. **纯文本金手指文件（`cheats/*.txt`）**：
   - 支持标准 Action Replay 文本块与导出文本去重导入（按「名称 + 码序列」指纹去重，只增不删）。

> 本仓库**不附带**任何第三方整理的 `usrcheat.dat` 文件，用户可自行导入本地合法金手指库。

---

## 二、Action Replay / R4 码解释器

解释器在每帧的内存补丁层执行，不侵入 CPU 指令解码器，支持常用码型：

| 码型前缀 | 功能 |
| :--- | :--- |
| `0x0` / `0x1` / `0x2` | 32 位 / 16 位 / 8 位内存写入 |
| `0x3` – `0xA` | 32 位 / 16 位比较条件与按键条件（含 `0x94` 按键掩码扩展） |
| `0xC0` | 循环执行块（循环栈） |
| `0xD0` – `0xD2` | 结束条件 / 结束循环 / 全状态复位 |
| `0xD3` – `0xDC` | 偏移寄存器与数据寄存器载入、累加、自增 |
| `0xE0` / `0xE2` | 整块裸字节拷贝（支持写入 ARM/Thumb 补丁载荷） |
| `0xF0` | 内存块拷贝与定点操作 |

- **地址写冲突提示**：若多条已启用金手指同时写入同一内存地址，面板会高亮提示冲突地址，便于用户排查。

---

## 三、实时内存搜索与持久化记忆库 (`memlib`)

- **增量内存扫描（`src/core/scanner.*`）**：支持精确数值、增大/减小/变化/未变等多轮过滤，定位目标地址后可直接生成并测试修改规则。
- **长期记忆库（`src/core/memlib.*`）**：可将验证过的地址、数据宽度、说明与 AR 码持久化为本地 JSON（`cheat_memory.json`），区分 `CANDIDATE`、`VERIFIED`、`REJECTED` 三态，便于跨会话复用。
