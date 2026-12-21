# 开发者手册（R302）

> 面向"接手继续做"的人：**架构、构建、闸门、加核流程、约定与坑**。
> 只写能验证的事实；每条命令都能在本机直接跑。

## 1. 目录与分层

```
src/
  main.cpp            外壳：窗口/消息循环、UI 状态机、命令行、所有考卷（--*-exam）
  common.h            基础类型 + 日志（LogWrite/LogSetLevel/LogSetFilter）+ UTF-8 打开
  core/
    core_api.h/.cpp   IEmulatorCore 统一接口 + 10 个核的适配器（唯一的核间边界）
    nds*.cpp gba* gb* nes* md* pce* wsc* sfc* n64* dos* jvm*
    cheat.*           金手指：usrcheat.dat 读、AR/R4 码解释器、导入导出、冲突检测
    library.*         游戏库（library.json）
    json.h            极简 JSON 读
  ui/
    display.*         显示设置与纯函数：缩放/采样/扫描线/布局/旋转/色彩/DPI/窗口几何
    shell.*           自绘外壳：顶栏、设置面板（滚动+检索）、主界面、覆盖层
    theme.* i18n.* keymap.* replay.* pad.* audio.* memstat.*
tools/
  build.py            唯一构建入口（增量、并行、ASCII 临时目录）
  regress.py          回归闸门（47 条考卷 + 7 条渲染 + 黄金/行为/打包/CLI 等）
  round.py            轮次驱动（status/next/check/done）
  package.py          出绿色包 dist/Y-<日期>-win64/
  make_installer.py   生成 Inno Setup .iss
docs/                 STATE.md（状态板）/ ROUNDS.md（台账）/ FEATURES.md / USER_GUIDE.md / INSTALL.md
```

**边界规则**：`core/` 不许 include `ui/`；外壳只通过 `IEmulatorCore` 与核交互；一切显示层参数走 `DisplayConfig`。

## 2. 构建与回归

```powershell
python tools/build.py                 # 增量构建 build/hmds.exe（失败会打印具体文件）
python tools/build.py --clean         # 全量重编（约 24s）
python tools/build.py --jobs 8        # 指定并行度（0/缺省 = 自适应）
python tools/build.py --deps-report   # 只输出头文件依赖图 → build/deps.json
python tools/build.py --cli           # 跨平台 headless（CMake 也要能过）
python tools/regress.py               # 全量回归（114 项，约 3 分钟）
python tools/regress.py --only layout-exam           # 单闸门（子串匹配，大小写不敏感）
python tools/regress.py --only docs-check,perf-bench # ★ R363：逗号列表，考卷与流程闸门同一套过滤
```

**两个 `--only` 不是一回事**（R448 记一笔，避免混）：

| 命令 | 过滤的是 | 典型用途 |
|---|---|---|
| `python tools/regress.py --only perf-bench,doctor` | **闸门**（regress 里的检查项） | 改完某块代码，只跑相关闸门 |
| `hmds.exe --perf-bench 30 --bench-only sweep` | **基准里的表**（sweep/filters/percore） | 调一张表的实现，只测那张 |

`--bench-only` 生成的 `build/perf.json` 会带 `"partial": true`，`--doctor` 见到会 WARN；
跑一次完整 `--perf-bench` 即可恢复。

```bat
python tools/check_docs.py            # 文档里的 --flag 与源码对账（缺失退出码 2）
python tools/round.py status|next|check|done
```

### 2.1 构建统计与增量判据（R285/R286）

- `build/buildstats.json`：每次成功构建追加一条（耗时/并行度/对象数/告警数/字节数），保留最近 20 条；
  构建结束会打印"与上次的差值"。闸门 `build-stats` 只校验它能解析且字段齐全。
- **增量判据是"逐源传递依赖"**：`scan_deps()` 递归解析 `#include "..."`，
  只重编"自身或某个依赖头比对象新"的源；依赖扫不出来（或系统头）时退回保守判据（任意头更新即重编）。
  实测：改 `src/ui/display.h` → 只重编 2 个源；改 `src/core/cheat.h` → 23 个源。
- 官方统计：全量 48 源 / 347 条依赖边；`src/main.cpp` 直接+传递依赖 43 个头。
  闸门 `deps-graph` 断言 `edges > 100` 且 `main.cpp` 含 `display.h`。

- 构建警告：**基线是 0 条**（R362 起）。最后那条"既有告警"（`nds_boot.cpp` 的
  aggressive-loop 推断，R106 时当成误报放过）R362 查实是**真的越界读**——扫描上界写死
  `0xA8000`，而 `vram` 只有 `0xA4000`——已按 bug 修掉。现在构建有告警就是要处理；
  `build-stats` 闸门断言"最近一次构建 0 告警"（增量构建只覆盖改过的源，全量干净请跑
  `python tools/build.py --clean`）。
- 链接产物先落 ASCII 临时目录（build.py 已处理中文路径下的 `ld` 偶发失败）。

## 3. 闸门体系（为什么它能防回归）

**三类闸门**（共 58 考卷 + 7 渲染 + 28 流程 = **93 条**，全部登记在 `FLOW_GATES` / `EXAMS` / `RENDER_DEMO`）：

| 类型 | 例子 | 判据 |
|---|---|---|
| **考卷**（58） | `--display-exam` **168**、`--library-exam` **116**、`--cheat-ui-exam` **62**、`--keymap-exam` **46**、`--stats-exam` 37、`--log-exam` 41、`--theme-exam` 40、`--cheat-core-test` 19 | PASS 数 ≥ 阈值（**只许变多**） |
| **渲染**（7） | `md/pce/wsc/nes/sfc/n64/dos-render` | 固定 ROM + 固定帧号 + 帧缓冲哈希 |
| **流程**（27） | `package`、`crash-guard`、`sfx-cpu-ext`、`spc-diff-ext`、`perf-bench`、`docs-check`、`version`、`claim-consistency`、`check-rom`、`n64/dos/sfc/gba/gb-status` … | 退出码 / 日志片段 / 产物内容 |
| **黄金**（含在流程里） | `nds-vhash900`、`nds-screen900`、`nds-guard` | NDS 双哈希**逐位一致**（最硬红线） |

### 3.1 清单自洽（R347/R353）

- 每条考卷在 `EXAMS` 里那行**注释就是它的用途**，`--list-gates` 与 `docs/GATES.md` 都从这里自取；
  没有注释的行会显示 `—`，而 `list-gates` 闸门**要求 `—` 行为 0**（说不出用途的闸门不许存在）。
- 每条流程闸门必须登记进 `FLOW_GATES`；`list-gates` 闸门会扫描 regress.py 的**代码行**里
  `rows.append(("xxx"` 的集合，与 `FLOW_GATES` **完全相等才算过**（加闸门忘登记 ⇒ 立刻红）。
- `docs/GATES.md`、`docs/CORE_GAPS.md` 是**生成物**：
  `python tools/check_docs.py --write-gates` / `--write-coregaps`；
  `docs-check` 会校验它们没过期（行数、用途、5 核缺口）。
  - **R361 起更严格**：`docs/GATES.md` 与「当前台账渲染结果」**逐字节比对**——改过
    `EXAMS`/`FLOW_GATES` 里的任何描述却忘了 `--write-gates`，`docs-check` 直接失败
    （汇总行显示 `最新=否`）。以前只查"行数 ≥ 50、`—` 为 0"，改文案不会红。
  - **R365 起同样严格**：`docs/CORE_GAPS.md` 与「当前 `--<核>-status` 输出渲染结果」逐字节比对，
    改了某核的缺口文案却忘了 `--write-coregaps` 也会红（汇总行两个 `最新=` 都得是"是"）。
  - 生成逻辑 `write_gates_doc()` 在 R361 拆成 `render_gates_doc()`（只渲染）+
    `write_gates_doc()`（写盘）；`write_core_gaps()` 在 R365 同样拆成 `render_core_gaps()` +
    写盘——**比对与写盘走同一份渲染**，不会出现"两套实现互相漂移"。
- 注意：扫描自身源码时要**剔除注释行**，否则注释里的示例会被当成真实闸门（R353 踩过）。

### 3.1b 功能表可用率（R364）

`docs/FEATURES.md` 里号称"可用率 9x%"，但那个数字以前是**手写**的：抬头写"76 项"、
结尾写"总项 111 / OK 85 / 部分 17 / 缺 9"，还各给了一个不同的百分比（90.8% 与 84.2%）——
数字一旦手写就必然会与表格分家。

现在 `docs-check` 会：

1. 按表格行第 3 格首词（`OK` / `部分` / `缺`）**重数全文**；
2. 用 `(OK + 0.5×部分) / 总项` 重算可用率；
3. 与文档里「当前统计」那 5 行比对，不一致 ⇒ 失败（汇总行显示 `一致=否`）；
4. 顺带查**编号重复**（R364 之前 `89/90` 两条被挤成一行，正是重数时才发现的）。

改了状态就刷新一次：`python tools/check_docs.py --write-features`。

### 3.2 新增闸门的固定动作

1. 在 `main.cpp` 里写 `RunXxxExam()`（纯函数断言优先，别依赖窗口）；
2. 命令行分发；流程闸门则加到 `tools/regress.py` 的 `rows.append(...)`；
3. **登记**：考卷进 `EXAMS`（阈值写实测通过数）、流程闸门进 `FLOW_GATES`（写一句用途）；
4. 重跑 `--list-gates` 与 `docs-check`，确认清单自洽；报告里贴实跑输出。

### 3.3 四条必守规矩（都是实测踩出来的）

1. **考卷要放在它用到的类型/函数之后**。把考卷插在 `struct SlotInfo` 定义之前，
   GCC 报的是 `invalid types 'const int[int]' for subscript` 这种完全不相干的错（R291）。
2. **断言本身会写日志**。凡断言的对象就是日志缓冲/日志文件（如 `--log-exam` 的环形缓冲），
   必须用"相对尾部"判据，或先把待检查内容拷成 `std::string` 再断言（R283）。
3. **`printf("%s", std::string)` 是 UB**（实测输出乱码），必须 `.c_str()`；
   `std::count(f().begin(), f().end(), …)` 里两次调函数会得到**两个临时对象**，直接崩溃（R284）。
4. **批量改数字/文案时，脚本必须断言"改前值"确实存在**。R479–R482 三轮我都用
   `$t.Replace('…（88 条…）', '…（88 条…）')` 之类去更新 `--dos-exam` 的条数，
   而文件里其实一直是 **67**（更早的替换就没生效）——每次"patched"都打印成功，
   但位置从来没匹配上。到 R484 改成 Python `assert m.count(old) == 1` 才当场暴露。
   **判据：脚本先 `assert` 旧串出现恰好 1 次，再做替换**；只打印"有改动"不算证据。

### 3.4 出问题先跑这三条命令

```powershell
hmds.exe --doctor                        # 环境体检（14 项：…/DOS 沙箱/ROM 体检与按核统计/快捷键冲突）
hmds.exe --check-rom rom                 # 卡带体检（目录批量）
hmds.exe --check-rom rom --json          # 机读版（CI/脚本用）
hmds.exe --export-log out.zip            # 打包日志（含脱敏）
```

### 3.5 子系统的"排查三件套"（以 J2ME RMS 为例）

任何一种**有磁盘落盘**的子系统，光有考卷不够——用户的问题是"我的文件怎么了"，不是"你的单元测试过了吗"。
J2ME RecordStore 这一块最后落成三层，可以作为模板：

| 层 | 命令 | 面向 | 输出特征 |
|---|---|---|---|
| ① 单文件 | `--rms-info <文件>` | 人 | 库名 / 记录数 / 每条字节数 |
| ② 整目录 | `--rms-info <目录> [--json]` | 人 + 脚本 | 每库一行 + **记录数合计**；坏库点名但不中断；`verdict` 对应退出码 |
| ③ 只验不展 | `--rms-verify <目录>` | 脚本 / CI | 不打印内容，只用**退出码**回答"能不能读"（0 / 2） |

三条设计约束（踩过才写下来）：

1. **退出码要能区分"没问题"和"有问题"**，别把结论只放在 stdout（脚本读不到中文）；
2. **坏文件不能中断扫描**：`--rms-info <目录>` 遇到坏库继续列其余，最后用退出码汇总；
3. **JSON 里不许出现裸的 Windows 路径**：反斜杠必须过 `JsonEscape()`（转成双反斜杠），否则 `json.loads` 直接炸（R466 实测）。

对应的闸门也要三层：单元（`rms-exam`）、CLI 形态（`rms-cli`）、CI 形态（`rms-verify`）。
只写单元测试的话，"目录模式"和"退出码"这两件事永远不会被验证。

### 3.6 出包检查清单（R496）

`python tools/package.py` 会把下面每一条都做一遍，做完还让包**自己证明自己**。
失败任一条就以非 0 退出——出包不是"文件凑齐了"就算完。

| 该有的东西 | 谁保证 | 失败会怎样 |
|---|---|---|
| 主程序 `hmds.exe` + `VERSION.txt` | 脚本写入 + 清单登记 | `--version` 跑不起来 → 打包失败 |
| `README.txt`（速查）/ `内测说明.txt`（逐核口径） | 闸门 `package` 断言 ≥1500 字节且含关键词 | 空文件凑数会被抓出来 |
| `发布说明-<版本>.txt` / `兼容矩阵.txt` | 版本号从 `src/version.h` 取，缺文件就报 | 版本与文档对不上会被抓出来 |
| `启动.cmd` | 断言**纯 ASCII、无 BOM** | cmd 会把 BOM 当命令执行 |
| `MANIFEST.txt`（文件大小 + `hmds.exe` sha256） | 出包末尾生成，**清单即白名单** | 清单外的文件不进包也不进 zip |
| 包内自检 `--version` / `--selfcheck` | 在包目录里真跑一遍 | 跑不起来 → 打包失败 |
| 包自校验 `--verify-package` | 用包里的 exe 校验这个包 | 清单/文件/sha256 任一处不符 → 打包失败 |

两条容易踩的次序问题（都真踩过）：

1. **清单必须在所有文件写完之后生成**（R493 第一版放在 `VERSION.txt` 之前，清单里只有 7 个文件）；
2. **自检会往当前目录写东西**（`dos_out/`、`build/dos_find/`、`build/rms_exam/`、`emu_log.txt`），
   所以「清场 + 清单」必须在自检**之后**做，且考卷自己要把夹具删干净（R496 修的）。

用户侧的校验命令只有一条（见 `docs/USER_GUIDE.md`）：

```
hmds.exe --verify-package .
```

它只信清单：文件少了/多了、大小变了、`hmds.exe` 被改过、清单里的版本与本程序不符，都会逐条报出来。

### 3.7 JSON 字段约定（R521）

`--json` 不是"随便打印一串键"。同一个含义在各命令里**必须同名**，否则脚本要为每条命令写一份适配。
本轮把撞名的一处改掉了：`version`/`round` 在 `--verify-package` 里曾是**清单头部自称**的版本，
在 `--doctor` 里是**本程序**的版本——同名不同义。

| 字段 | 含义 | 出现在 |
|---|---|---|
| `programVersion` / `programRound` | **本程序**的版本与轮次（`src/version.h`） | 所有 `--json` |
| `manifestVersion` / `manifestRound` | **清单头部自称**的版本与轮次 | `--verify-package` |
| `manifestPath` | 这次**实际用的清单文件**（默认 `<目录>/MANIFEST.txt`；`--manifest` 时就是那个路径，R569——`manifest` 只是条数，看不出用的哪份） | `--verify-package` |
| `version` / `round` | 兼容键：`--verify-package` 里等于 `manifest*`，`--doctor` 里等于 `program*` | 同上两者 |
| `ok` | 该命令的结论布尔 | `--verify-package` / `--rms-verify` |
| `--summary-only` | 只输出 `summary` 一行（退出码照旧），且与 JSON 的 `summary` **逐字相等**（闸门 `summary-align` 守着） | `--verify-package` / `--doctor` / `--rms-verify` |
| `summary` | 一句话结论（日志/邮件可直接用）：`--verify-package` 好包「包完整」/坏包「包不完整」，`--strict` 时两者都多带 `（严格）`（R564：摘要自报口径，脱离 JSON 的 `strict` 字段也看得懂）；`--rms-verify` 「存档库正常」/「有坏库」/「无法校验：目录不存在（目录）」（第三种与主路径同一套字段，未测项 -1）；`--doctor` 「体检 N 项：P PASS / W WARN / F FAIL(，包校验通过/未通过)」 | 三条命令都是这个字段 |
| `verdict` | 与退出码一致（0 = 好，2 = 有问题） | 所有 `--json` |
| `problems` / `problemKinds` / `problemCount` | 问题的人话数组 / 机读数组（`kind/file/listed/actual`） / **条数**；三者必须相等 | `--verify-package` |
| `files[]` | 清单项明细 `{name, size, actual, ok}`：`size` 是清单声称值、`actual` 是实际字节（缺失 `-1`） | `--verify-package` |
| `packageCheck` | `{present, ok, problem, manifest}`：`manifest` = 实际用的清单文件名（没有清单就是空串，R568——CI 能分清「没清单」和「清单不对」） | `--doctor` |
| `perf` | `{available, placeMs, blitMs, convertMs, totalMs, total2xMs, ofBudget}`：前六个**抄自** `build/perf.json`，`ofBudget` **现算**（`totalMs×100/16.7`） | `--doctor` |
| `stageShare` | `{placeMs, blitMs, convertMs, placePct, blitPct, convertPct, sumMs, ofBudget}`：三个百分比按 **三段之和**归一（不是按 `totalMs`），与 `statsParts` 的 `hashPct` 系列同口径 | `build/perf.json`（`--perf-bench`） |
| `items[]` | 体检每条 `{name, level, detail, fix}`；`fix` 是下一步命令 | `--doctor` |
| `consistent` | 自我一致性：`packageCheck` 不通过时 `fail ≥ 1`（不许「知道包坏了却报没问题」） | `--doctor` |
| `stores[]` | 每个存档库一条，**统一六键**：`{name, ok, records, badRecord, bytes, err}` | `--rms-info` / `--rms-verify` |
| `worst` | 最坏的库 `{name, badRecord, headerOnly}` | `--rms-verify` |

约定三条：

1. **同一含义只有一个名字**；要区分"程序 vs 清单"时用前缀，不用顺序猜。
2. **没有数据就写 `available:false` 或 `-1`**，不写 0（0 会被读成"极快/极好"）。
3. **`verdict` 必须等于退出码**——脚本可以只看退出码，也可以只看 JSON，两者不能打架。
4. **文本与 JSON 共用同一份 `summary`**：三条命令的终端都会打一行 `摘要：…`，内容与 JSON 的 `summary` 逐字相同（R536–R538）——不要各拼一套。
6. **两个输出标志同时给出时，窄的优先**：`--json` 与 `--summary-only` 并存 ⇒ 只输出摘要那一行（闸门 `summary-align` 断言「不是 JSON、只有一行」）。理由：同时写两个标志通常是想「顺便也给我一句人话」，而输出两份会让解析方必须先判断「这次是不是 JSON」。
7. **用法行是契约**：凡是实际支持的开关，都必须在「不带参数 / `--help`」时打印出来，并且**示例要覆盖主要组合**（闸门 `usage` 按「开关名是否出现 + 示例里是否出现关键用法」断言）。理由：用法行是用户最先看到的接口文档，而开关是逐轮加上去的，最容易「加一个忘一个」；示例一旦写歪，用户会照着错的抄——**示例错了比没有示例更糟**。

5. **同一件事的多份出口要能互相对上**：`problemCount == len(problems) == len(problemKinds)`，`files[]` 条数 == `manifest` 条数；对不上就说明有一条路径绕过统一入口写了数据。

> **为什么 `stageShare` 的百分比按三段之和归一**：`totalMs` 就是三段之和（摆屏 + 放大 + 转换），所以两种算法在 1× 口径下数值相同；但 2× 口径的 `total2xMs` 用的是 `blit2xMs`，若拿它当分母，`placePct/blitPct/convertPct` 三个数就不再描述同一件事。
> 另一个容易踩的点：`perf` 段里的 `ofBudget` 是 **doctor 现算**的，`perf.json` 里没有这个键——看到文档写「读 perf.json」时不要以为它也在文件里。

### 3.8 踩坑清单：printf 参数、JSON 顺序、临时目录、早退分支（R533/R563）

这三条都是**最近三轮内各踩一次**的真事，写在这里是因为它们都不会被编译器/类型系统拦住。

**① printf 的格式串与参数表必须逐项对照着数**

R528/R529 连续两轮栽在同一处：往多行 `printf` 里插参数时插错了位置。

- R528：把 `probs.size()` 插在 `manifestRound` 与 legacy `round` 之间 ⇒
  `problemCount` 吃掉了 `HMDS_ROUND`（输出 `491`），后面的 `%s` 又去吃整数（`Unterminated string`）。
- R529：把 `summary` 的实参插在 `sha256Ok` 之后，但格式串里它在 legacy `version` **之前** ⇒
  `programVersion` 收到 summary、`programRound` 收到野指针（`-1341893038`）。

规矩：
1. **先读格式串里 `%s`/`%d` 的顺序，再照顺序摆实参**；插新字段就插在**最后一组之后**最安全。
2. `-Wformat` 只能抓"类型对不上"，抓不到"顺序错但类型恰好对得上"——所以只能靠**看**和**测**。
3. 因此 JSON 闸门要校验**数量级**：`programRound` 必须在 `[1, 10000]` 这种范围里，
   一旦参数错位把整数换成了指针，范围断言立刻红。

**② JSON 是顺序敏感的字符串拼装**

R519 往 `--doctor --json` 里插 `perf` 段时，插在了 `"items": [` **之后**，
输出变成 `"items": [ "perf": {...}`，`json.loads` 直接 `Expecting ',' delimiter`。
规矩：新增段要么拼进**主格式串**（字段顺序固定写下），要么在**收尾前**统一输出；不要"在某行之后追加"。

**④ 补丁里的"锚点"与"守卫"最容易骗自己（R543）**

改代码用脚本替换时踩了两个坑，都和"以为自己改到了"有关：

- **锚点用了 `\n` 结尾，可文件是 CRLF** ⇒ 匹配 0 次。规矩：行级锚点先算
  `nl = "\r\n" if "\r\n" in s else "\n"`，或用**行首片段**（不含换行）当锚点。
- **用"某句注释文本是否存在"当幂等守卫** ⇒ `--summary-only 只吐一行` 这句话在 doctor/verify-package 的注释里也有，
  守卫判定"已插入"直接跳过，结果新代码根本没进去（输出还是 4 行）。
  规矩：守卫要用**结构**判断（例如"该函数段里是否已出现 `vSumOnly`"），
  并且改完必须**验证行为**（跑一次命令看输出行数），不要只看"脚本没报错"。

> 一句话：**"脚本跑通了"不等于"代码改了"，"代码改了"不等于"行为对了"** —— 三者要分别验证。

**③ 临时目录的寿命不能跨闸门假设**

R516 复用 R512 解压好的包目录，结果 R512 那段跑完就 `rmtree` 了 ⇒ `_tops2` 为空、断言恒假。
规矩：**谁用谁解**（每段自己解压/自己建、`finally` 自己删），别依赖"上一段留下的东西"。

**⑤ 早退分支最容易漏掉一半的出口（R563）**

`--verify-package` 的「目录不存在」早退只写了 `--json` 的旧字段：`--summary-only` **一个字都不打**、
JSON 里**没有 `summary`**、文本也**没告诉用户参数该指向哪儿**（三条出口各说各话）。
§3.7 那条「文本与 JSON 共用一份 summary」对**每一条出口**都成立，早退同样要先拼出那份 `summary` 再分支。

规矩：**新增一个 `return`，就照主路径的三段顺序（`summaryOnly` → `json` → 文本）把出口补齐**；
闸门里对同一份 summary 做**逐字比对**（`_l63 == [_s63]`），而不是三种输出各 `in` 一下就算过 ——
`in` 只证明"说了"，逐字比对才证明"说的是同一句"。

## 4. 加一个新核（照检查单做）

1. 在 `core/` 写 `Xxx` 类：`LoadROM/Reset/RunFrame/SetInput/GetScreen/ScreenWidth/ScreenHeight`；
   需要的话覆写 `ScreenCount/SampleRate/PopAudio/SaveState/LoadState`（见 `IEmulatorCore`）。
2. 在 `core_api.cpp` 增加全局实例 + `CoreById("xxx")` 路由 + `CreateCoreForPath` 扩展名映射。
3. `tools/build.py` 的源文件列表若为显式枚举，补一行（否则增量构建会漏）。
4. 加一个最小考卷（CPU 指令或寄存器行为），并在 `--list-cores` 里出现；
   渲染类核再加一条 `xxx-render` 闸门（固定 ROM + 哈希）。
5. 跑 `python tools/regress.py`，确认既有闸门零回归。

> 现有 10 核：nds / gba / gb / nes / md / pce / wsc / sfc / n64 / dos + Java(J2ME) 运行环境。
> N64/DOS/J2ME 目前按"最小可用"交付（演示 ROM 级），加核时不要假装它们是完整实现。

## 5. 显示层约定（最容易踩的地方）

- **两级缩放**：核画面 → 逻辑画布 512×768（整数倍、像素精确，`DisplayPlaceScreen`）；
  逻辑画布 → 窗口客户区（`DisplayBlit`：contain/integer/cover 三档 + 滤波 + 扫描线 + 色彩）。
- 所有显示决策必须是**纯函数**（`display.cpp`），因为考卷要逐像素断言；不要在 `PresentScreens` 里写业务判断。
- 输入反推必须走 `DisplayClientToCanvas` + `DisplayCanvasToScreen`（已处理窗口缩放、布局、旋转、镜像）；
  不要再写 `x/2, (y-384)/2` 这类"假设客户区恰好 512×768"的代码。
- 呈现层不碰核帧缓冲：NDS 双哈希是红线，改显示只应影响画布。

## 6. 约定与坑（本机实测）

1. **中文路径**：文件打开一律 `FileOpenUTF8`（内部 `_wfopen`）；`fopen` 在中文路径下必失败（R248 真踩过）。
2. **MinGW `swprintf`**：宽字符串用 `%ls`，`%s` 会输出乱码（R247 真踩过）。
3. **PowerShell**：本仓库用 5.1 兼容写法；here-string 会吞反引号，带反斜杠的文本用脚本文件写。
4. **窗口几何**：`window.json` 存的是**外框**尺寸，还原时不能再过一次 `AdjustWindowRect`（R230 踩过）。
5. **全屏**：`WS_POPUP` 下 `GetWindowPlacement` 的 `rcNormalPosition` 是全屏矩形，退出保存要用进全屏前的备份（R231 踩过）。
6. **配置写盘**：`fprintf` 的格式串占位符数量必须与实参一致——多传的会被静默丢弃（R239 踩过：`fpsLimit/vsync/mouseTouch` 曾漏写）。
7. **任务卡/台账**：`round.py` 以 `docs/ROUNDS.md` 为"已完成"的唯一事实来源；先写报告目录再 `done` 是安全的。

## 6.5 测试钩子与配置口径（R302）

- **纯函数优先**：能做成 `f(输入) → 输出` 的都别放窗口里（摆位、进度文案、过滤、映射、对比度…），
  这样考卷不依赖窗口/显卡，跑起来 0.0s。
- **测试钩子**：`GameLibrary::PushForTest(entry)`、`ShellState` 的 `cheatImport*/slotLines/logLines/tagNames`
  都是给"数据先填好、绘制只读"用的；绘制层不查文件系统、不排序。
- **配置文件名固定在 CWD**：`display.json` / `window.json` / `library.json` / `keymap.json` /
  `i18n.json` / `audio.json` / `pad.json` / `theme.json`；运行时目录 `covers/ screenshots/ records/ crash/`。
- **中文路径**一律走 `FileOpenUTF8` / `_wfopen` / `GetFileAttributesW`；
  用 ANSI 版 API 会"扫得到但打不开"（R134/R274 两次踩坑）。
- **版本号只在 `src/version.h`**；`--version`、包内 `VERSION.txt`、安装器 `AppVersion` 全读它（闸门 `version` 守）。

**按 诊断打点的三条铁律（R965/R966 实战）**

R965 的全量回归里出现了一条谁也没预料到的红：`soak` 报 `sfc 17fps`（基线 ~1000）。
功能闸门全绿，只有一个计时闸门看见了它 —— 罪魁是我在 R963 加的调试打点：

```cpp
if (getenv("SFC_TRACE") && bg == 1 && x == 3 && y == 3) LOGI(...);   // 错：getenv 在最前
```

`&&` 从左到右求值，`getenv` 在**每个像素**都执行一次环境查找，SFC 直接掉了 60 倍。

1. **廉价条件放最前**：写成 `if (y == 0 && x == 7 && getenv("X"))`，
   只有坐标命中时才去查环境；
2. **`getenv` 绝不出现在 `&&` 链首位**：已由 `tools/check_traces.py` +
   `traces` 闸门强制（当前 88 处打点，0 处违规）；
3. **热路径不打字符串**：`LOGI(fmt, ...)` 的参数要便宜，别在每像素上拼 `std::string`
   或调 `c_str()` 之外的转换；需要复杂信息时先落标志位，帧末再汇总输出。

> 附带一条：**功能全绿不等于代码没问题**。计时闸门（`soak`）与静态体检闸门
> （`traces`）是两类不同保险，缺一类就会把性能回退当成"没事"。

## 6.6 呈现链路的优化方法论（R321–R341 实战总结）

> 这一段是"怎么把 512×768 画布搬到窗口"这件事的**可复用打法**，四轮改动把双线性+扫描线从
> 14.75 ms 压到 3.18 ms、锐化从 8.87 压到 4.44 ms。按顺序做，别跳步。

### 第一步：先把尺子校准（否则你会优化幻觉）

- **别用 `GetTickCount64`**：粒度约 15.6 ms，会把"21 次 6 MB 拷贝"整段测成 `0.000 ms`（R329 的真实事故）。
  用 `PerfNowMs()`（`QueryPerformanceCounter`）。
- 基准要**分段**：摆屏 / 画布→窗口 / 像素转换 / 画面统计 / 缩放扫描 / 滤镜组合，
  每段单独计时（`--perf-bench` 就是这么长出来的）。
- 每个数字都要能**单独复跑**，并写进 `build/perf.json` 供跨轮对比。

### 第二步：把"每像素重算"变成"每行/每列算一次"

- 列索引、行索引、权重都预计算到数组（`cxa/cx1/cwx`、`sxs/sxas/sxbs`…），内层只剩取像素与算术。
- 快路径的**入口条件要写全**：滤镜、扫描线、色彩调整、是否整数倍、目标是否越界——
  条件漏一个，就会出现"某些配置下画面错了但基准很好看"。
- 实测收益：双线性 13.6 → 7.3 ms；锐化 8.87 → 5.08 ms。

### 第三步：可分离就分离（separable）

- 双线性拆成"水平混合（按源行缓存）+ 垂直插值"；2× 放大时每个源行被用两次 ⇒ 水平只算一次。
- 扫描线**在行缓冲上压暗一次**（同一源行会被拷 ky 次，奇偶判断相同）。
- 实测收益：双线性 7.3 → 1.6 ms；最近邻+扫描线 2.34 → 0.93 ms。

### 第四步：找"精确特例"，不要近似

- 整数倍缩放的权重只可能是 0/128（2×）或 85/170（3×）：
  - `w==0` ⇒ 直接返回左边像素；
  - `w==128` ⇒ 三通道位并行平均 `(a&b) + (((a^b)&0xFEFEFEFE) >> 1)`（`0xFE` 掩码保证字节不进位）。
- 多通道运算可用"打包 + 偏置防借位"：锐化把 R/B 打包成两半区，
  加 `1024` 偏置保证 `5*0-4*255+1024 > 0`，全程无借位、无溢出。
- 实测收益：双线性 7.1 → 1.6 ms；锐化 5.10 → 4.44 ms。

### 第五步（最重要）：等价性必须是**独立参考实现**

优化像素代码最大的风险是"更快了但画错了"。做法：

- 在考卷里**重新实现一遍原公式**（不复用被优化的函数），逐像素对照；
  双线性的 `DisplaySample` 会一起被改掉，所以 P93 直接在考卷里用逐通道算术算期望值。
- 覆盖**每种组合**：整数倍/非整数倍、开/关扫描线、横线/栅格样式（P85/P86/P87/P88/P89/P91/P92/P93）。
- 硬门槛兜底：`nds-screen900` / `nds-guard` 的双哈希逐位不变——这条最省事也最硬。

### 验收口径

- 每轮：构建 0 新告警 + 本轮闸门（exam 条数只增不减）+ 全量 103 项零回归 + 双哈希未漂。
- 数字进文档时**同时写命令**（`--perf-bench 40`），别让读者只能相信结论。

## 7. 发布前检查单

```
python tools/build.py            # 0 新增告警
python tools/regress.py          # 全绿（当前 114 项）
python tools/package.py          # dist/Y-<日期>-win64/（含自检）
dist 包内 hmds.exe --selfcheck   # 13 项 / 338 断言
python tools/make_installer.py   # 需要安装包时再跑
```

发布说明写"能/不能"清单（参考 `docs/BETA_NOTES.md` 与 `FEATURES.md` 的 84.2% 口径）。

- `tools/core_verdicts.py --write`：重新生成 `docs/CORE_VERDICTS.md`（判定表不手改）

## `round.py done` 会自动同步计数表（R1653）

`python tools/round.py done "..."` 在记账的同时调用 `sync_counts()`，
按文件真值重写 `docs/STATE.md` 的两个计数行：

| 行 | 真值来源 |
|---|---|
| `regress 条目` | `tools/regress.py` 里 `("name", ["--flag"]` 的条目数 |
| `GATES 行` | `docs/GATES.md` 的表格行数 |

**为什么加这个**：R1650 与 R1651 两次出现「STATE 的 GATES 行被回退」——
计数表原来没有任何自动写入方，靠人记住「加闸门要三处同步」。
现在每轮落账时一定是最新值。

## 手工抽查四口径（R1657）

```bash
python tools/spotcheck_cores.py cps2 ss neogeo     # 指定核
python tools/spotcheck_cores.py                    # 默认抽 3 个
```

对每个核跑 `--<core>-exam`（stdout + `emu_log.txt`）与 `--<core>-sample`，
与 `docs/CORE_VERDICTS.md` 的「✅ N 条」「✅ 指标 X」逐项对比，不一致返回 1。

**为什么要有这个工具**：闸门（`core-verdicts-fresh`）只证明「表 == 探针」，
`exam-count-sample` 只抽查 2 个核的条数。**四口径的实测值本身需要定期人工核**，
R1647 就是这样抓出判定表双计的。

`spotcheck_cores.py` 的 all 选项会按 `CORE_VERDICTS.md` 的核顺序跑全部 18 个；
list 选项只列核名。内置场景核（msx/zx/psx）走 `_builtin_sample`，不吃 ROM 路径。

## `docs/SPOTCHECK.md` 的记录格式（R1663）

每条记录必须是一行标题 + 若干要点：

```
### R<轮次> · <核数>/<一致数> 一致
- 首次 <x>/<y>（<不一致的核>）
- 原因：<一句话>
- 修复后：**<n>/<m> 全部一致**
```

约定：

| 项 | 要求 |
|---|---|
| 标题 | `### R<数字> · <数字>/<数字> 一致`（正则 `^### R(\d+) · (\d+)/(\d+) 一致$`）|
| 轮次 | 必须是真实完成过的轮次（与 ROUNDS.md 对得上）|
| 数字 | `核数/一致数`，一致数可以小于核数（说明有 MISMATCH）|
| 有 MISMATCH | 必须写「原因」与「修复后」两行 |

`spotcheck_cadence_probe.py` 会校验**最新一条**的标题格式；格式不对 ⇒ `spotcheck-cadence` 红。

## APK 复制要自证（R1668）

`tools/build_android.py` 复制 APK 到 `dist/` 后会**重新取源/目标大小并比对**，日志形如：

```
OK: 已复制到 ...\dist\Y-arm64-debug.apk（src=4302325 dst=4302325 字节，sha256 8e743fc1f211c468）
```

大小不一致直接 `FAIL` 并返回 1。

**为什么**：R1664/R1667 出现过「打印 302322 字节、`Get-Item` 显示 4302322 字节」的怪事，
之后无法复现。一个只打印目标大小的日志**没法自证**；把源和目的都打出来，才能证明复制是完整的。

## dist 历史产物要定期归档（R1669）

```bash
python tools/prune_dist.py           # 预览
python tools/prune_dist.py apply     # 执行（第二个参数写 apply）
```

规则：保留 `Y-arm64-debug.apk` + 最近 3 个 release，其余移到 `dist/archive/`。
闸门 `dist-count` 要求 `dist/` 根目录 APK **≤ 12 个**。

> 曾累积到 313 个（约 800MB+）。归档后根目录 4 个（14MB）。

## 写判据前，先构造反例（R1681）

> 来源：本仓库三次「判据自己错了」的实例 —— R1671（bbox 形状）、R1676（节拍周期）、R1678（fill 被 bbox 骗过）。

### 四步法

1. **写判据**：明确它要拒绝什么、接受什么；
2. **造反例**：手工构造一个**应该被拒绝**的输入（改一个字节、砍一半、清零一块）；
3. **验证拒绝**：跑判据，必须返回「不通过」；
4. **把反例自检放进闸门**：以后每次跑闸门都会重放这个反例。

### 模板

```python
def judge(frame):
    """返回 (ok, 原因列表)"""
    ...

ok, why = judge(good_frame)
assert ok, why                    # 正常输入必须通过

bad = half_of(good_frame)         # 构造反例：砍掉一半
ok2, why2 = judge(bad)
assert not ok2, "反例竟然通过了：%s" % why2   # 反例必须被拒绝
```

### 三条经验

| 经验 | 出处 |
|---|---|
| 判据比实现更容易错 | R1671 / R1676 / R1678 三次 |
| 想不出反例 ⇒ 判据没在测东西 | R1678 的 fill 反例 |
| 反例自检要写进闸门，不能只做一次 | 否则下次改判据又会漏 |

### 检查清单（新写一条闸门时）

- [ ] 判据有明确的「接受/拒绝」边界；
- [ ] 至少有一个反例，且它确实被拒绝；
- [ ] 反例自检在闸门里每次重放；
- [ ] 失败信息说得清「哪个量、期望多少、实际多少」。

## 文档里不许有手写数字：标记 + 生成器 + 逐字校验（R1708）

> 来源：R1691 发现跨段污染后，数字曾散落在 STATE、NDS_3D.md 四处、五条探针断言里；
> R1698 又抓到「声明表抄错一个数」。现在统一成一条链路。

### 三步

1. **标记**：在文档里用注释划出受管区域
   ```
   <!-- X-BEGIN -->
   （由生成器写入）
   <!-- X-END -->
   ```
2. **生成器**：`tools/gen_xxx.py --write` 从快照/实测数据重写这个区域；
   `--check` 重新生成并与文档里的内容**逐字比对**。
3. **闸门**：每轮跑 `--check`，不一致就红。

### 表格生成器模板

```python
B, E = "<!-- X-BEGIN -->", "<!-- X-END -->"
txt = open(DOC, encoding="utf-8").read()
if "--write" in argv:
    txt = txt[:txt.index(B) + len(B)] + "\n" + table + "\n" + txt[txt.index(E):]
    open(DOC, "w", encoding="utf-8", newline="\n").write(txt)
elif "--check" in argv:
    cur = txt[txt.index(B) + len(B):txt.index(E)]
    assert cur.strip() == table.strip(), "表格与数据不一致"
```

### 两条硬规则

1. **按标题定位，别按表头定位** —— R1704 曾把 §66 的标记插进 §61 的表，
   因为两张表都以 `| 样例 |` 开头；改成先找 `## 66.` 再找它之后的第一张表。
2. **数据只有一份来源**：快照（`NDS_3D_PIXELS.json`）由实测生成，
   文档表格由快照生成，人只写「判据」和「闸门名」。

### 现有实例
| 文档区域 | 生成器 | 闸门 |
|---|---|---|
| `NDS_3D.md` §66 | `gen_nds3d_table.py` | `nds3d-table-fresh` |
| `NDS_3D.md` §64.3 ×2 / §68 | 同上 | 同上 |
| `docs/GATES.md` | `check_docs.py --write-gates` | `docs-check` |
| `docs/CORE_VERDICTS.md` | `core_verdicts.py --write` | `core-verdicts-fresh` |

## 快照失效检查清单（R1731）

> 背景：R1727 证明了「同一份 exe 连跑两次，帧逐字节相同」，所以快照不需要定期重测。
> 但这条结论有前提 —— **exe 没换**。下面四条任何一条成立，快照就失效，必须重建。

| 触发条件 | 判断依据 | 处置命令 |
|---|---|---|
| 换了编译器或工具链 | 换 g++ / MSVC / Clang，或换 NDK 版本 | `python tools/nds_3d_pixels.py --write` |
| 改了优化等级 | `tools/build.py` 里的 `-O` 档位变化 | 同上 |
| 改了渲染代码 | `src/core/nds.cpp` 的 GE 绘制路径 | 同上 + `python tools/nds_3d_segments.py --write` |
| 改了样例内容 | `tools/mk_nds_3d_rom.py` 的 `Y_NDS3D_*` 分支 | 两者都跑一遍 |
| 改了快照工具字段 | `nds_3d_pixels.py` / `nds_3d_segments.py` 输出结构变化 | 同上（且原因写「改快照字段」）|
| **改了像素统计/截图格式** | 换 BMP 位深、dump 格式、通道顺序 | **先跑地面真值**（见下），再重建快照 |

### 怎么知道该重建了
不是靠记性 —— 闸门会告诉你：

```
FAIL nds3d-table-fresh   §66 表格与快照不一致（请跑 --write）
FAIL nds-3d-pixels-fresh 项 x 快照={...} 实测={...}
```

看到这两条同时出现，就说明**渲染结果变了**：先确认是预期改动（上述四条之一），
再重建快照并**在报告里写明原因**。不许直接 `--write` 了事。

### 地面真值（R1764 / R1771）

重建快照前，先用两条**不依赖快照**的真值确认「测量本身没坏」：

| 域 | 真值 | 出处 |
|---|---|---|
| 2D | `nds-2d.nds` = **红 64 / 蓝 49088** | R1764（BMP 是 32 位 BGRA，通道读反过一次）|
| 3D | `nds-3d.nds` = **角落 0 / 中心 0x7FFF** | R1771（RGB555 原始 dump）|

跑法：`python tools/nds_2d_matrix.py`（2D）与 `python tools/nds_3d_pixels.py --check`（3D，先跑真值再比快照）。
**真值不过，不要重建快照** —— 那只会把测量错误固化成「基准」。

### 反例（R1716 / R1718 的教训）
同一个数字测两次不一致时，第一反应常是「多测几次取平均」。
正确做法是先问：**这份测量本身靠谱吗？**（R1718 就是靠扩样把 1.48 顶到 1.58）

## 考卷条数规则链（R1742）

考卷条数是**第二处容易各处走偏的数字**（第一处是快照）。规则链同构：

| 环节 | 落点 | 闸门 |
|---|---|---|
| 实跑 | `python tools/exams.py` | — |
| 落盘 | `docs/EXAM_COUNTS.md`（`--write`）| `exam-counts-fresh`（`--check`）|
| 引用 | STATE / 各核文档 | `exam-count-samples` 抽样 |
| 入口 | `docs/README.md` 开发者表 | 探针关键词 |

### 判据
`--check` 只比**数据行**（跳过表头文案），因为表头措辞会随时间微调，
而数据行必须与实跑逐字相同。发现不一致的处置只有一条：跑 `--write`，**并在报告里解释为什么变了**。

### 与快照链条的区别
快照失效要归入五类原因；**考卷条数增加不需要理由** —— 加考卷本来就是好事，
但它必须让 `EXAM_COUNTS.md` 与实跑保持一致，否则文档会撒谎。

## 新增样例五步（R1769）

> 起因：R1767 发现 `samples/nds-2d-layers.nds` 生成了、能画、却没入库 —— 换台机器就没了。

| 步 | 动作 | 判据 |
|---|---|---|
| 1 | 生成器放 `tools/mk_*.py`，**自带 `sys.path` 引导**（`-I` 下不自动加脚本目录）| `python -I tools/mk_x.py out.nds` 能跑 |
| 2 | 产物写进 `samples/` | 文件非空 |
| 3 | **`git add -f`** —— `.gitignore` 里有 `*.nds` | `git ls-files（error-unmatch 模式）` 成功 |
| 4 | 没有 EXE 命令的样例，登记到 `tools/regress.py` 的 `_extra_samples` | `samples-tracked` 计数 +1 |
| 5 | 加闸门（逐像素/哈希）+ 四口径文档各写一句 | 本轮闸门绿 + `doc-coverage` 绿 |

### 两条铁律
- **`_mapsa` 是「核 → ROM」，不是样例清单** —— 往那里加非核条目会让 `core-sample` 红。
- **没入库的样例等于不存在** —— `samples-tracked` 的报错文案就是「未入库（可能是运行时产物）」。
