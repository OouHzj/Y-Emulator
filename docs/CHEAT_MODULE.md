# 内置金手指/作弊模块 —— 设计与实测（v1，2026-10-06）

> 依据：用户提供的手机端金手指库 `usrcheat(9).dat`（已复制为 `r49/usrcheat.dat`）实测解析结果。
> 结论先行：**它不是"一串地址=值"，而是含 Action Replay 指令的码流** ⇒ 内置模块必须实现一个 **AR/R4 码解释器**。

---

## 一、来源与格式（已坐实）

| 项 | 值 |
|---|---|
| 文件 | `cheats/usrcheat.dat`（R4 格式外部金手指库，由用户自行准备）|
| 类型 | **R4 usrcheat.dat** 金手指库 |
| 魔数 | `"R4 CheatCode"` @0x00；`u32 gameListOffset = 0x100` @0x0C；库名 `CMP NDS Cheat Database 220713` |
| 条目数 | **3204 款游戏** |
| 格式依据 | Kaitai Struct 规范（gist `edo9300/usrcheat.ksy`） |

结构（已用实测数据逐字段对上）：
```
header : "R4 CheatCode"(12) + u32 gameListOffset + comment[0xF0]
entry  : game_code u4 + crc32 u4 + file_offset u64            (0x10 字节/条)
block  : game_name strz + align4 + u32(cheat_count b28 | active_flag b4)
         + master_codes[4] (u4 addr,u4 val) + cheat_array[]
item   : u32(cheat_length b24 | cheat_flags b4 | cheat_type b4)
         + name strz + description strz + align4
         + 非文件夹: u32 num_words + u32[num_words]      ← ★ 计的是 u4 字数，1 条码 = 2 字
         + 文件夹  : children[cheat_length]
         flags&1 = "One Hot"(互斥)；type&1 = 是文件夹
```

**找到目标**：`ABCJ` @0x1230，crc32 `6D1DE6B6`，库内名称 **「牧场物语 精灵电台」**，**335 条**，`active_flag=0`。
（注：库内标题用字是"电台"，与 ROM 的"驿站"不同字，但游戏码 `ABCJ` 一致 ⇒ 匹配以游戏码为准。）

---

## 二、码型实测（ABCJ，484 条码行）——**这就是内置解释器的实现清单**

| 类型 | 含义 | 次数 | 实现要点 |
|---|---|---|---|
| `0x0` | 32 位写（addr = 低 28 位） | **378** | 基础 |
| `0x1` | 16 位写 | **45** | 基础 |
| `0x2` | 8 位写 | **29** | 基础 |
| `0xD0` / `0xD1` | 16 位条件（== / !=）| 2 | 条件栈 |
| `0xD2` | 条件结束 | 4 | 出栈/复位 |
| `0xD5` | 载入"写偏移/循环值" | 3 | 偏移寄存器 |
| `0xD8` | 偏移加 | 3 | 偏移寄存器 |
| `0xDC` | 偏移自增 | 3 | 偏移寄存器 |
| `0xC0` | 循环（重复 N 次）| 3 | 循环栈 |
| `0xE0` / `0xE2` | **整块裸字节拷贝** | 4 | ★ 后续字是**机器码载荷**，不是码对 |
| `0xF0` | 延时/定点 | 3 | 帧计数 |
| `0x94` | R4 扩展：**按键条件**（`94000130 FCFB0000`）| 1 | 读 KEYINPUT |
| 其它 | —— | ≤6 | 待核（样本极小）|

> **★ 关键陷阱**：`E0000000 000000A8` 之后的 **0xA8 字节（42 个字）是 ARM 补丁机器码**
> （如 `E28F0001` = `ADD r0,pc,#1`、`012FFF11` = `BX r1`），**必须当字节流整体写入**，
> 不能按"地址=值"逐条执行 —— 否则会把它们误判成 `0x8/0xA/0x4` 等"未知类型"。
> 典型用例：`DS Lite亮度调节` 会把 `023FE074`（ARM9 DTCM）写成 `BX r1` 做 hook。

---

## 三、模块设计（**内置，不单独出软件**）

### 3.1 数据流
```
usrcheat.dat ──(解析)──> 每游戏一份「条目树(JSON)」
                          │
        ┌─────────────────┴──────────────────┐
        │  金手指面板（hack/终端美学 UI）      │  ← 主界面一页，与"设置/画面/音频"同级
        │  分类折叠 / 搜索 / 批量开关 / 中英对照│
        └─────────────────┬──────────────────┘
                          │ 勾选状态
                    [ AR 码解释器 ]  ← 每帧（或每 N 帧）在内存补丁层执行
                          │
                    WriteMem / 直接内存读改写（不侵入 CPU 内核）
```

### 3.2 必须实现的能力（对齐 melonDS / DraStic）
- **码型**：上表全部（含 `E` 型整块拷贝、`C0` 循环、`D_` 条件与偏移、`94` 按键条件、`F0` 延时）。
- **每游戏独立配置**：以游戏码 + crc32 为键，保存"勾选了哪些条目"（落盘 ⇐ 存储不限、换内存）。
- **导入/导出**：直接读 `usrcheat.dat`；导出为 JSON/Markdown（本仓库 `tools/usrcheat.py` 已能双向导出）。
- **即时启停**：面板开关立即生效（无需重启游戏）。
- **补充**：自建条目的增删改、RAW/AR 手输、命中验证。

### 3.3 UI 风格并存
- 外壳（场景/画面/音频）走 **iOS 风格**（用户已选 Qt6 QML）；
- 金手指页走 **hack/终端美学**（等宽字体、绿/琥珀色、扫描线、近乎命令行的列表）；
- 由**主题系统**驱动，两套风格可共存、可整体禁用（"高自由度"要求）。

### 3.4 自动化流程 + 长期记忆（用户明确要求）
- 自动化：**扫描 → 定位 → 验证**流水线（找值 → 改值 → `--shot` 截图验证 → 写结论）。
- 长期记忆：把 **功能 ↔ 地址 ↔ 验证结论** 写进项目记忆（`.workbuddy/memory/`），跨会话可检索；
  与平台三层记忆（工作区 `MEMORY.md` + 当日 `YYYY-MM-DD.md` + 云记忆检索）对齐。

---

## 四、工具：`tools/usrcheat.py`（本轮新增，已可用）

```bash
python tools/usrcheat.py info   r49/usrcheat.dat                # 库头信息
python tools/usrcheat.py list   r49/usrcheat.dat 40             # 前 N 款
python tools/usrcheat.py find   r49/usrcheat.dat 精灵           # 按游戏名/码搜索
python tools/usrcheat.py game   r49/usrcheat.dat ABCJ           # 打印该游戏条目树+码
python tools/usrcheat.py export r49/usrcheat.dat ABCJ out.md out.json
```
（Windows 控制台建议加 `PYTHONIOENCODING=utf-8`。）

---

## 五、长期记忆库（第 74 轮，`src/core/memlib.{h,cpp}` + `src/core/json.{h,cpp}`）

**为什么要有**：扫描（R72）与验证（R73）的结论原本只活在那一条命令里，下次开机得重跑。
记忆库把「**功能 ↔ 地址 ↔ 证据 ↔ AR 码 ↔ 结论**」钉成 `cheat_memory.json` ⇒ 跨会话检索 + 一键导入面板。

**结论三态与升级门**（★ 本模块的硬口径）：

| verdict | 怎么得到 | 谁能改 |
|---|---|---|
| `CANDIDATE` | `--mem-add` 从扫描候选 + 写监视证据入库 | 机器 |
| `VERIFIED` | `--mem-check` 读回 == 期望值 **且** 对照组（`--mem-dump` 产出、同帧数不挂金手指）!= 期望值 | 只有读回关口 |
| `REJECTED` | 人工在 JSON 里写（留库避免重复扫描） | 人 |

- ★ **VERIFIED 不可伪造**：`check != "PASS"` 的条目在 `Add()` 里一律被降回 `CANDIDATE`。
- ★ **对照组是必需的**：只比"写进去 == 读回来"是自己证明自己，废地址也能 PASS；`对照 == 期望 ⇒ NO-EFFECT`，不升级。
- 合并键 `(game, addr, size)`；人工 `note` 不被机器重扫覆盖；期望值变了 ⇒ 旧读回作废。
- 导入面板：`--mem-import`（只送 VERIFIED）/ `--mem-import-all`；同一条码已在面板 ⇒ **复用**不重复追加；
  **没有 usrcheat.dat 也能用**（合成游戏壳，面板表头据此显示 `记忆库`）。

用法与实测见 `r74/round74_report.md` §三–§五。

---

## 六、待办 / 风险

0. **记忆库只覆盖"单写码"这一类**：复合码（`D5/C0/D8/DC/D2` 链，如"全体村民好感度MAX"）需要 `codes[]` 数组才能进库（第 74 轮已知限制）。

1. **`E` 型载荷边界**：`E0000000 N` 的 `N` 是**字节数**；解释器需按字节游标推进，不能按码对推进（已定位，待实现）。
2. **`0xD5/0xD8/0xDC/0xC0` 的精确语义**需照 melonDS `Cheats.cpp` 的 AR 实现对齐后逐条验证（本库出现频次低，验证面小）。
3. **≤6 条"未知类型"** 需在实现解释器后回扫确认（大概率是 `E` 型载荷被误读）。
4. **内存补丁层性能**：目标"运行时内存占用尽可能低" ⇒ 码解释结果应缓存为"写指令表"，每帧只跑命中项。
5. 库内标题用字与汉化版 ROM 不一致（"电台" vs "驿站"）⇒ **匹配以游戏码 `ABCJ` 为准**，不要按名字匹配。
