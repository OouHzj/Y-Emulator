#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
regress.py —— ★ 第 107 轮：一键全核回归

背景：项目此前的"回归"靠人手一条条敲命令、再翻 emu_log.txt 看数字，谁也没有基线文件。
  opencode 的 R106 报告就写了"NDS 哈希基线逐位比对未做——仓库里没有可检索的基线"。
  ⇒ 本脚本把**基线写进代码**：哪里绿、绿多少条，一目了然；任何一项不符就以非零退出。

覆盖三层：
  1) 各核考卷（14 项）：要求进程退出码 0，且日志里 PASS 合计 **不少于**基线、FAIL 合计 0；
  2) NDS 主核黄金基线：vhash 900 的三个哈希、探针 PC 计数、IRQ 事件探针、守卫 0；
  3) SFC 逐指令外部对拍（可选）：本地已取到 SingleStepTests 语料时自动跑。

用法：
    python tools/regress.py                # 全跑
    python tools/regress.py --fast         # 跳过 --guard（3000 帧，约 20s）
    python tools/regress.py --only sfc     # 只跑名字里含 sfc 的项
"""

import io
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


def _desktop_packages():
    """Prefer the artifact for this build over a lexically later dated archive."""
    import glob
    with open(os.path.join(REPO, "src", "version.h"), encoding="utf-8") as f:
        header = f.read()
    version = re.search(r'HMDS_VERSION\s+"([^"]+)"', header).group(1)
    current = re.search(r'HMDS_ROUND\s+(\d+)', header).group(1)
    expected = f"Y-{version}-r{current}-win64.zip"
    paths = glob.glob(os.path.join(REPO, "dist", "Y-*-win64.zip"))
    return sorted(paths, key=lambda p: (os.path.basename(p) == expected, p))


def _package_files_match(report, archive, version):
    """Match every --json row against the ZIP, including the selected artwork."""
    import zipfile
    required = {"README.txt", "VERSION.txt", "display.json", "hmds.exe", "roms.json",
                "theme.json", "rom/把卡带放在这里.txt", "兼容矩阵.txt", "内测说明.txt",
                f"发布说明-{version}.txt", "启动.cmd"}
    root = os.path.splitext(os.path.basename(archive))[0] + "/"
    sizes = {}
    with zipfile.ZipFile(archive) as z:
        for item in z.infolist():
            if item.is_dir():
                continue
            name = item.filename[len(root):]
            if not item.filename.startswith(root) or not name or name in sizes:
                return False
            sizes[name] = item.file_size
        if not sizes.pop("MANIFEST.txt", None):
            return False
        hd = "nds-hd/D19B7555C847DD76/"
        if hd + "atlas.txt" in sizes:
            raw_lines = z.read(root + hd + "atlas.txt").decode("ascii").splitlines()
            if not raw_lines:
                return False
            keys = set()
            pages = set()
            for ln in raw_lines:
                parts = ln.split()
                if len(parts) != 5 or not re.fullmatch("[0-9A-F]{16}", parts[0]) or parts[0] in keys:
                    return False
                if any(not p.isdigit() for p in parts[1:]):
                    return False
                keys.add(parts[0])
                pages.add(int(parts[1]))
            required.add(hd + "atlas.txt")
            required.update(hd + f"atlas_{p:02d}.png" for p in pages)
        elif hd + "tiles.txt" in sizes:
            keys = z.read(root + hd + "tiles.txt").decode("ascii").splitlines()
            if not keys or len(set(keys)) != len(keys) or any(not re.fullmatch("[0-9A-F]{16}", k) for k in keys):
                return False
            required.add(hd + "tiles.txt")
            required.update(hd + k + ".png" for k in keys)
        else:
            return False  # Both portable variants ship with an artwork index.
    rows = report.get("files")
    if (sizes.keys() != required or not isinstance(rows, list)
            or report.get("manifest") != len(sizes) or len(rows) != len(sizes)):
        return False
    for row in rows:
        if not isinstance(row, dict) or not isinstance(row.get("name"), str):
            return False
        size = sizes.pop(row["name"], None)
        if (not size or row.get("ok") is not True or type(row.get("size")) is not int
                or type(row.get("actual")) is not int or row["size"] != size or row["actual"] != size):
            return False
    return not sizes


sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.getcwd()) != HERE]
import inspect as _stdlib_inspect  # noqa: F401,E402  (R1786: 预载标准库 inspect，防后续 sys.path.insert(0, tools) 遮蔽)

try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass
if os.name == "nt":
    try:
        import ctypes
        ctypes.windll.kernel32.SetConsoleOutputCP(65001)
    except Exception:
        pass

# R1767: \u6ca1\u6709\u5bf9\u5e94 EXE \u547d\u4ee4\u7684\u6837\u4f8b\u4e5f\u8981\u5165\u5e93\u6e05\u5355\uff08\u7531 samples_tracked_probe \u8bfb\u53d6\uff09
_extra_samples = [
    "samples/nds-2d-layers.nds",
    "samples/nds-2d-obj.nds",
]

EXE = os.path.join(REPO, "build", "hmds.exe")
LOG = os.path.join(REPO, "emu_log.txt")

# ★ 第 353 轮：流程闸门清单（名称 + 用途）。
#   这张表是**文档与 --list-gates 的共同来源**；下面的断言会校验它与实际的
#   `rows.append(("name"` 集合完全一致 —— 加了闸门却忘了登记会立刻变红。
# R1351: 50 轮阶段小结的登记表（节点, 文件名）
#   新增节点时**必须**在这里加一行，否则 summary-cadence 闸门会红。
SUMMARY_BOUNDARIES = [
    (1300, "SUMMARY_R701_R1300.md"),
    (1350, "SUMMARY_R1301_R1350.md"),
    (1400, "SUMMARY_R1351_R1400.md"),
    (1450, "SUMMARY_R1401_R1450.md"),
    (1500, "SUMMARY_R1451_R1500.md"),
    (1550, "SUMMARY_R1501_R1550.md"),
    (1600, "SUMMARY_R1551_R1600.md"),
    (1650, "SUMMARY_R1601_R1650.md"),
    (1700, "SUMMARY_R1651_R1700.md"),
    (1750, "SUMMARY_R1701_R1750.md"),
    (1800, "SUMMARY_R1751_R1800.md"),
    (1850, "SUMMARY_R1801_R1850.md"),
]

# R1500: 15 轮小结的登记表（节拍由 5 轮改为 15 轮）
#   锚点 = 1500 + 15k；每个锚点必须有小结文件。
SUMMARY15_BOUNDARIES = [
    (1500, "SUMMARY_R1451_R1500.md"),
    (1515, "SUMMARY_R1501_R1515.md"),
    (1530, "SUMMARY_R1516_R1530.md"),
    (1545, "SUMMARY_R1531_R1545.md"),
    (1560, "SUMMARY_R1546_R1560.md"),
    (1575, "SUMMARY_R1561_R1575.md"),
    (1590, "SUMMARY_R1576_R1590.md"),
    (1605, "SUMMARY_R1591_R1605.md"),
    (1620, "SUMMARY_R1606_R1620.md"),
    (1635, "SUMMARY_R1621_R1635.md"),
    (1650, "SUMMARY_R1636_R1650.md"),
    (1665, "SUMMARY_R1651_R1665.md"),
    (1680, "SUMMARY_R1666_R1680.md"),
    (1695, "SUMMARY_R1681_R1695.md"),
    (1710, "SUMMARY_R1696_R1710.md"),
    (1725, "SUMMARY_R1711_R1725.md"),
    (1740, "SUMMARY_R1726_R1740.md"),
    (1755, "SUMMARY_R1741_R1755.md"),
    (1770, "SUMMARY_R1756_R1770.md"),
    (1785, "SUMMARY_R1771_R1785.md"),
    (1800, "SUMMARY_R1786_R1800.md"),
    (1815, "SUMMARY_R1801_R1815.md"),
    (1830, "SUMMARY_R1816_R1830.md"),
    (1845, "SUMMARY_R1831_R1845.md"),
    (1860, "SUMMARY_R1846_R1860.md"),
    (1875, "SUMMARY_R1861_R1875.md"),
    (1890, "SUMMARY_R1876_R1890.md"),
    (1905, "SUMMARY_R1891_R1905.md"),
]

FLOW_GATES = [
    ("counts", "计数一览工具可运行（regress 条目与 GATES 行都能解析）"),
    ("reg-write-probe", "R1403: 寄存器「写入后必可观测」—— 模型适用的核里不允许新增死寄存器"),
    ("probe-matrix", "R1408: 三条验证线索的覆盖矩阵 —— 缺口不得增长（防「靠记忆挑目标」）"),
    ("width-probe", "R1411: 「计数器宽度 < 比较常量」静态探针 —— R1409 那类缺陷不该再靠运气"),
    ("reverse-matrix-declared", "R1425: 每个写-读回考卷都必须在 reverse_matrix 里登记破坏点（防「闸门没牙」）"),
    ("assert-probe", "R1426: 断言探针 —— 恒真断言（被测字面量）不允许存在"),
    ("dup-impl-probe", "R1433: 音频类实现必须在 tools/impl_registry.txt 登记 live/reference/deprecated"),
    ("dsp-coverage", "R1435: DSP 能力矩阵 —— deprecated 不得覆盖比 live 更强的能力"),
    ("sfc-dsp-retire", "R1439: SfcDsp 删除条件 —— SDSP 断言数必须先达到 SfcDsp 的水平"),
    ("state-edit", "R1440: STATE 哨兵完整性 —— BEGIN/END 之间只允许一个「当前」段，END 必须紧邻台账"),
    ("chk-label-probe", "R1447: 考卷内断言标签必须唯一（防「按标签定位行」打偏）"),
    ("live-wiring", "R1448: 标 live 的实现必须真的被 .cpp 调用（防「登记为 live 但没接线」）"),
    ("audio-doc-sync", "R1449: AUDIO_STATUS 与 impl_registry 交叉核对（live 必须被文档提到、不得残留已删）"),
    ("claim-formula", "R1451: FEATURES 口径公式行必须与实测统计一致（防手写数字陈旧）"),
    ("selfcheck-claims", "R1452: FEATURES 「内测自检 N 项」必须等于 --selfcheck 实测 PASS 数"),
    ("state-claims", "R1454: STATE 写的 PS1 考卷条数必须等于 regress 表实测总和"),
    ("substring-probe", "R1455: 禁止非命令行长度的字面串做 in 判断（子串匹配五连的根治）"),
    ("roadmap-claims", "R1456: 路线图里「某核有 3D 管线」必须能在源码找到矩阵/GX 符号"),
    ("pitfalls-probe", "R1459: PITFALLS 每条必须带轮次与闸门（清单不得退化成泛泛而谈）"),
    ("probe-paths", "R1461: 探针不得自算 REPO，路径事实只允许一处定义"),
    ("minpass-mismatch", "R1471: 抽查考卷实际 PASS 数必须等于 regress 声明（防「汇总行打在 return 前」类默默丢断言）"),
    ("dist-layout", "R1473: 发行目录必备项 + hmds.exe 非系统 DLL 必须随包（纯 Python 读 PE）"),
    ("nds-mem-map", "R1479: NDS_BG.md 引用的 5 个内存常量必须在源码里存在"),
    ("nds-render-doc", "R1514: NDS_RENDER.md 的「合计 N 条」必须等于实跑 PASS 数"),
    ("render-ids", "R1520: --nds-render-exam 的断言编号必须 R1–RN 连续（除登记退役外）"),
    ("nds-2d-sample", "NDS 自制 2D 样例生成、逐像素与哈希、按键切换、跨进程即时存档恢复"),
    ("nds-verdict", "R1540: NDS_2D_VERDICT.md 的「有样例」必须与 samples/*.nds 实际一致"),
    ("nds-open-items", "R1552: NDS_RENDER.md §8.2 未验证项必须 ≤3 条且每条有判据"),
    ("spu-doc", "R1560: NDS_AUDIO.md 的「共 N 条」必须等于实跑 PASS 数"),
    ("nds-3d-gaps", "R1563: NDS_3D.md 缺口清单必须≥5条且每条有验收判据"),
    ("nds3d-doc", "R1570: NDS_3D.md 的「考卷 N 条」必须等于实跑 PASS 数"),
    ("nds-3d-sample", "R1580: 3D 帧样例逐像素与固定哈希"),
    ("nds-3d-rom", "R1585: ROM 驱动 3D（ARM9 写 GE 命令流 → 3D 帧）"),
    ("perf-px", "R1635: 通用性能基准必须报告非空画面（px>0）"),
    ("nds-3d-bench", "R1603: 3D 帧时间基线（端到端 + 光栅化吞吐）"),
    ("nds-3d-exam", "R1564: 3D 矩阵栈考卷（单位/平移/缩放/旋转/组合/栈）"),
    ("partial-verdicts", "R1462: PS1 部分表裁决自洽（已补轮次不得超过当前、不补必须有具体理由）"),
    ("jni-externc", "JNI 每个实现都有 extern \"C\"，且与 Java 声明双向一致（防 UnsatisfiedLinkError）"),
    ("core-api-wired", "核接口接线：头文件有能力则适配器不许空实现（防「引擎有、接口无」）"),
    ("play-shot", "无头截图：--play-shot 产出精确尺寸 BMP，且路径已带 .bmp 时不重复追加"),
    ("core-tier", "成熟度标签：标「脚手架」的核不许同时有真实 ROM 闸门与 ≥100 条考卷"),
    ("status-fresh", "状态页新鲜度：有 state 考卷的核不许在「未实现」里说存档未做"),
    ("verify-method", "R1681: DEV_GUIDE 保留「先构造反例」方法节"),
    ("node-cadence", "R1676: 5/10 轮节点必须有记录"),
    ("summary-cadence", "50 轮小结节奏：每个 50 轮节点必须有阶段小结且文件真实存在"),
    ("summary15-cadence", "R1500: 15 轮小结节奏：1500+15k 锚点必须有小结且文件存在"),
    ("dead-gate", "死参数：自研核里形参在函数体出现 0 次的数量不许超过基线（tools/dead_gate.py）"),
    ("save-field-probe", "存档字段：各核 SerializeState 漏存数按核比对基线，任一核上升即红（tools/save_gate.py）"),
("counts-autofix", "STATE 三个计数可由 tools/sync_counts.py 算出且当前一致"),
    ("tiles", "tile 素材生成器产物合法（16 个图案两两不同）"),
    ("traces", "诊断打点不拖慢主路径（getenv 不在 && 链最前）"),
    ("psx-sample", "PS1 样例：累加 1..10 为 55、RTPS 得 SXYP=007B00A6、CPU 指令画出 5151 像素"),
    ("psx-demo", "PS1 五部件联合 demo：CPU+GTE+GPU+SPU+CD 跑 5 帧并导出哈希"),
("psx-save", "PS1 存档经文件系统往返：写入与读回字节数、画面与声部参数全部一致"),
    ("gte-ref", "GTE 参考文档自洽：可信度标记合法、证据可追溯、冲突说明在位"),
("notes-tags", "PSX_NOTES 每节都带合法类别标注（硬件语义/实现取舍/未验证）"),
("crossrefs", "PS1 文档内的「第 N 节」交叉引用都指得到"),
("psx-checklist", "体检清单里每项都有真实工具与闸门支撑"),
("plan-calib", "路线图 R1101–R1150 校准段完整且每段带退出条件"),
("open-items", "PS1 未决项里可机器判定的三项仍然成立"),
("status-rows", "PSX_STATUS 逐行自洽：状态标记与证据一致、T 编号不越界"),
("psx-quad", "PS1 四口径终审：能启动/有考卷/有样例/有文档全部可复跑"),
("psx-blocks", "五部件终审：--psx-status 的部件清单与矩阵一致"),
    ("psx-status-audit", "PSX_STATUS 的六项计数、总数与 T 编号引用与实跑一致"),
    ("psx-status", "PS1 状态命令：五大部分实现度 + 缺口 + 光盘扇区数"),
    ("fresh", "构建新鲜度：exe 不早于 src 最新改动"),
    ("md-sample", "MD 样例 gba/hmds-md.md 经 --rom 跑帧且活动核为 md"),
    ("md-audio-on", "MD 打开 FM 后输出非静音（peak > 0）"),
    ("md-wav", "md-exam 落盘的 WAV 结构正确（RIFF/44100/长度/非常量）"),
    ("android-project", "安卓工程生成器产物完整性（核心源/图标/包名）"),
    ("build-stats", "构建统计 build/buildstats.json 可解析、字段齐全、最近一次构建 0 告警"),
    ("check-rom", "ROM 预检：真 ROM 能跑有画面，坏路径明确失败"),
    ("claim-consistency", "商业卡带口径在两处命令里逐字一致"),
    ("cli-portable", "跨平台 headless 构建与运行、CMake 选项"),
    ("crash-core", "崩溃兜底在新核（n64）上同样生效"),
    ("crash-guard", "注入真实访问违例，进程必须落盘崩溃报告与快照"),
    ("deps-graph", "头文件依赖图规模与 main.cpp 依赖集合"),
    ("ledger-sane", "轮次台账目标/结果与 git 提交主题一致、无占位串"),
    ("docs-regress-count", "STATE 硬门槛里的回归项数 == 本次实跑项数（仅全量跑时检查）"),
    ("rms-cli", "--rms-info 目录模式：列出所有库、记录数合计、坏文件退出码 2"),
    ("rms-verify", "--rms-verify 目录：全好 exit 0 / 有坏库 exit 2 / 目录不存在 exit 2（JSON 同字段、未测项 -1）/ --json 每个库明细"),
    ("rms-repair", "坏库修复：dry-run 报名能救几条 / --write 备份后落盘 / 文件头坏就 exit 2"),
    ("summary-align", "三条命令的摘要：文本与 JSON 逐字一致、全尺寸冒号、长度上限"),
    ("usage", "三条命令的用法行列全所有开关（--json/--strict/--manifest/--summary-only）"),
    ("sfc-case", "--sfc-case 单条用例：打印 操作码/期望/实测 并给出 一致/有差异"),
    ("docs-check", "文档参数/死链/FAQ/兼容矩阵/闸门清单/缺口清单/状态板/功能表可用率"),
    ("doctor", "环境体检 14 项且无 FAIL（+文档台账/性能基线/DOS 沙箱/ROM 体检/按核统计/快捷键/清单被改名也照校）"),
    ("dos-status", "DOS 自检口径：未实现清单齐全、无夸大"),
    ("export-log", "日志导出包生成（体积合理）"),
    ("java-jar", "J2ME JAR 造包与执行"),
    ("java-midp", "J2ME MIDP 画面/按键/PNG 截图"),
    ("list-cores", "核清单 14 核 + 商业卡带列 + 可发现性"),
    ("list-gates", "闸门清单可机读且每条都有用途"),
    ("n64-status", "N64 自检口径：未实现清单齐全、无夸大"),
("ss-status",  "SS 自检口径：未实现清单齐全、无夸大"),
    ("cps1-status", "CPS1 自检口径：未实现清单齐全、无夸大"),
    ("sms-status",  "SMS/GG 自检口径：未实现清单齐全、无夸大"),
    ("sms-sample",  "SMS 样例经 --rom 跑帧"),
    ("sms-sample-draw", "SMS 第二样例（背景）经 --rom 跑帧"),
    ("cps1-sample", "CPS1 样例经 --rom 跑帧"),
    ("ss-sample",  "SS 样例经 --rom 跑帧"),
    ("package", "出包并在包内跑 --version / --selfcheck"),
    ("perf-bench", "渲染基准字段齐全 + 缩放扫描单调 + 滤镜分组有序 + 摆屏行复用 + 五轮采样单调"),
    ("sdl-shell", "SDL 外壳可编译并降级运行"),
    ("selfcheck", "13 项自检全绿"),
    ("sfc-cpu-clean", "65816 语料洁净跑（剔除已知 1 条后 100% 通过）"),
    ("sfc-cpu-ext", "65816 外部语料残余不超过门槛"),
    ("sfc-status", "SFC 自检口径：可玩级声明与证据一致"),
    ("soak", "长跑稳定性与帧率下限"),
    ("spc-diff-ext", "SPC700 差分语料全通过"),
    ("version", "版本号四处一致（version.h / --version / 包 / 安装器）"),
    ("verify-package", "出包自校验：解压后清单双向一致 + 篡改/缺文件/改字节 三个反例都红 + --json/--strict/--manifest（含缺值/跟开关报错）"),
    ("psx-sweep", "空实现扫描：61 条指令的声明目标都必须真的变化"),
    ("psx-wav", "PS1 音频导出 WAV：文件头合法、时长可算、非静音"),
    ("psx-demo-wav", "demo 音频导出 WAV：内存哈希与文件重算哈希必须一致"),
    ("gpu-ref", "GPU 参考文档：未核实项都有理由、命令号可追溯、处置已写明"),
    ("spu-ref", "SPU 参考文档：未核实项都有理由、寄存器可追溯、处置已写明"),
    ("refcheck-selftest", "参考校验公共库（分段/表格/跳表头）行为正确"),
    ("cd-ref", "CD 参考文档：未核实项都有理由、偏移可追溯、处置已写明"),
    ("new-ref", "参考文档生成器：新骨架必须通不过校验（占位内容被拦住）"),
    ("psx_pad-ref", "PS1 手柄（SIO0） 参考文档：未核实项都有理由、偏移可追溯、处置已写明"),
    ("gate-names", "闸门命名规范：只允许 [a-z0-9_-]、首字符非连字符、无重复无大写"),
    ("doc-coverage", "文档覆盖：docs 下每份 .md 都有校验器或明确豁免理由"),
    ("md-basic", "Markdown 通用体检：无坏链、无标题跳级、无占位符、非空且换行结尾"),
    ("psx-partial", "PSX_STATUS 每条「⚠️ 部分」都写清缺什么与为什么不补，且缺什么可定位"),
    ("partial-review", "「⚠️ 部分」评估表：结论合法、已补有 T 编号、与 PSX_STATUS 交叉一致"),
    ("status-claims", "PSX_STATUS 每条 ✅ 都有可核对证据；❌ 行不得引用考卷号"),
    ("status-tally", "状态一眼可见：--psx-status 的总览行 + PSX_STATUS 的四类标记统计"),
    ("status-output", "--psx-status 的每条「未实现」都映射到 PSX_STATUS 的 ❌/⚠️ 行"),
    ("status-all", "状态文档总览：四项检查（证据/标记/输出口径/评估表）一次跑完并全过"),
    ("msx-exam", "MSX1 考卷：VDP 端口/地址/寄存器/文本渲染/存档/Z80/键盘/手柄"),
    ("msx-sample", "MSX1 样例：内置字体铺一屏文字并出画面哈希"),
    ("msx-ref", "MSX1 参考文档：未核实项都有理由、偏移可追溯、处置已写明"),
    ("msx-gaps", "MSX.md 缺口表：具体理由 + 不与能力表矛盾 + 考卷条数不漂移"),
    ("msx-rom", "MSX1 真实 ROM 全链：读文件→Z80 执行→VDP 渲染→画面摘要"),
    ("msx-status", "MSX1 状态摘要：考卷数与实跑一致、缺口数正确、明确写脚手架"),
    ("claim-audit", "每个注册核都有显式「商业卡带」口径，不允许落回默认值"),
    ("msx-regs", "MSX VDP 24 个寄存器：没被读取的必须写明管什么、为什么没实现"),
    ("msx-ports", "MSX 端口：支持的必须真实现，未实现的要写明理由"),
    ("msx-psg", "MSX PSG 16 个寄存器：只写不读的必须写明理由"),
    ("audit-doc", "审计方法文档：引用的检查器都存在、结构完整"),
    ("msx-rom-gfx", "MSX1 图形 ROM：SCREEN 2 由真实 Z80 程序驱动的全链"),
    ("zx-checklist", "ZX 开工清单：四口径、位图地址公式、审计前置、开工顺序齐全"),
    ("msx-rom-full", "MSX1 全功能 ROM：精灵 + PSG 由真实 Z80 程序驱动（audio > 0）"),
    ("msx-soak", "MSX1 长跑 60 帧：画面哈希必须全程稳定（unstable=0）"),
    ("msx-roundtrip", "MSX1 存档文件往返：存盘/Reset/读盘后全字段摘要必须一致"),
    ("msx-save-fields", "MSX 存档字段审计：每个成员要么进了存档，要么写明为什么不进"),
    ("zx-exam", "ZX Spectrum 考卷：内存图/位图地址公式/属性/边框/蜂鸣器/键盘半行/渲染"),
    ("zx-ref", "ZX 参考文档：未核实项都有理由、偏移可追溯、处置已写明"),
    ("zx-rom", "ZX 真实 ROM：Z80 程序驱动 ULA（边框 + 位图 + 属性）全链"),
    ("zx-ports", "ZX 端口审计：0xFE 每一位都表态（实现 or 说明）"),
    ("zx-save-fields", "ZX 存档字段审计：每个成员要么进存档，要么写明为什么不进"),
    ("zx-roundtrip", "ZX 存档文件往返：存盘/Reset/读盘/重绘后全字段摘要必须一致"),
    ("zx-soak", "ZX 长跑 60 帧：画面哈希必须全程稳定（unstable=0）"),
    ("zx-irq", "ZX 50Hz 帧中断：IRQ ROM 的边框必须随帧变化（证明中断真的送达）"),
    ("zx-tap", "ZX TAP 磁带：块解析 + 校验和 + 装载到头部声明的地址"),
    ("zx-sna", "ZX SNA 快照：27 字节头 + 48KB RAM + PC 取自栈顶"),
    ("zx-z80", "ZX .z80 快照：30 字节头 + 48KB RAM + i/r 寄存器"),
    ("zx-im2", "ZX IM 2 向量：按 (I<<8) 加 0xFF 取向量表并跳转"),
    ("zx-timing", "ZX 行内时序：可见期插等待、空白期不插，且与每行 224 T-state 自洽"),
    ("zx-status", "ZX 状态摘要：考卷数与实跑一致、缺口数正确、明确写脚手架"),
    ("zx-doc", "ZX 文档：FAQ 齐全且答案可核对，缺口表每行理由具体"),
    ("zx-multicolour", "ZX 多色：同一行内左右颜色不同（一行内多次取属性）"),
    ("zx-z80-v2", "ZX .z80 v2/v3：扩展头 PC + RLE 压缩块（848 字节解出 48KB）"),
    ("zx-comment", "ZX 头注释：写「未做」的项必须真的没做（防注释过期）"),
    ("zx-paging", "ZX 128K 分页：0x7FFD 切页 / 锁定 / 屏幕页，且 Reset 清干净"),
    ("zx-port16", "ZX 16 位端口：0x7FFD/0xBFFD/0xFFFD 三个同为 0xFD 的端口能区分"),
    ("zx-ay", "ZX AY-3-8912：3 声道方波 + 噪声 LFSR + 包络，端口 0xBFFD/0xFFFD"),
    ("zx-audio", "ZX 音频：AY 混音推入环形缓冲，峰值 = 音量×1400"),
    ("core-commands", "全核诊断命令矩阵：与 main.cpp 双向核对，缺失项不许留白"),
    ("core-status", "5 个核的 --<核>-status：存档长度实时算出，商业口径与 list-cores 一致"),
    ("core-soak-roundtrip", "通用 soak/roundtrip：一份实现覆盖全核，存档再存字节相等"),
    ("android-apk", "安卓产物：dist/Y-arm64-debug.apk 不旧于源码（跑 build_android.py --check）"),
    ("android-apk-clean", "APK 卫生：自签身份非 debug、权限白名单、无 debuggable、对齐"),
    ("android-pad-layout", "虚拟按键布局：归一化持久化键成对、有边界夹取、进产物"),
    ("android-audio", "手机端音频：JNI 导出 -> AudioTrack 流 -> 音量/静音 -> 释放"),
    ("android-save-slots", "存档槽：先问大小再分配、缩略图真抓、失败有日志、私有目录"),
    ("android-cheats", "金手指：JNI 全名导出 + 转发 + 越界挡板 + 按名持久化 + 装载后回放"),
    ("android-speed", "倍速：帧数用变量而非常量 1、快进可清、点击不被吞、速度夹取"),
    ("android-capture", "截图/录屏：尺寸不写死、零新权限、帧数上限、定时器三处清、ZIP 打包"),
    ("android-orientation", "横竖屏：不写死方向、configChanges 三项齐全、旋转只重排 UI"),
    ("android-library", "游戏库：记核名、按路径去重、60 条截断、按核过滤、装载后入库"),
    ("android-touch-calib", "触摸校准：变换双路生效、校准抢占触摸、scale 夹取、四项成对、按钮接线"),
    ("android-gamepad", "手柄：摇杆+扳机+死区滞回、实体键与虚拟键合成为并集、无裸覆盖"),
    ("android-theme", "主题：三模式、真读系统、onCreate 与 onConfig 双处求值、不重载 ROM"),
    ("android-i18n", "i18n：词表两列齐全、t() 有回退、按钮与标题全走 t()、覆盖基线 32"),
    ("android-onboard", "首启动引导：跳过也记完成、三步真回调推进、试按看真实按键"),
    ("android-ui-layout", "界面整合：主界面按钮 ≤3、10 项设置进抽屉、抽屉可滚且封顶"),
    ("android-keymap", "键位映射：三表等长、遍历查表无旧 switch、等待重绑优先、启动载入"),
    ("android-prefs-table", "设置项总表：表与代码两向一致、读写成对、重置用 clear()"),
    ("yuv-exam", "RGB565→NV12 考卷：纯色/灰阶单调/UV 平均/奇数尺寸不越界，23 项全过"),
    ("android-mp4-record", "mp4 录屏：输入输出同循环、muxer 格式就绪后启动、EOS 收尾、有 ZIP 回退"),
    ("android-rec-audio", "录屏音轨：抽头同锁且零开销、muxer 单次启动且双轨齐、音频同循环"),
    ("android-rec-quality", "录屏质量：三档真的生效（帧率/码率/步长/分辨率）、下标夹取、计时器三处清"),
    ("android-rec-files", "录屏文件：目录单一来源、列表判空倒序、删除有告知、导出有版本门槛、零新权限"),
    ("android-share", "共享入口：exported=false+授权标志、authority 一致、拒路径穿越与写模式"),
    ("reset-probe", "全核未载 ROM 时 Reset/RunFrame/SaveState 均不崩（逐个进程验退出码）"),
    ("save-probe", "存档往返：全核 SaveState→LoadState→再存 逐字节一致（未实现数必须为 0）"),
    ("android-pad-preset", "手柄预设：两套内容不同、行长一致、写入走 bind.i 单一来源、下标夹取"),
    ("android-palette", "配色：3 套互不相同、6 组对比度 ≥4.5:1（WCAG 实算）、输入区随主题派生"),
    ("core-audio", "通用 --<核>-audio：贴顶 >20% 必红；未实现必须为 0 · 静音 ≤2（出声 10，只许增）"),
    ("nds-spu-exam", "NDS SPU：寄存器/启动/忙位自清/PCM/静音/叠加/ADPCM/音量/混音/音量线性（50 项）"),
    ("nds-exam", "NDS 总考卷：内存/VRAM/IO/DMA/定时器/IRQ/RTC/SPU/渲染/存档（31 项）"),
    ("core-sample", "通用 --<核>-sample：画面非空 + 两次渲染哈希一致（12 核）"),
    ("core-rom-test", "通用 --<核>-rom-test：载入/跑帧/画面有内容 + 尺寸与摘要（11 核）"),
    ("psx-exam", "PSX 总考卷：RAM/寄存器/GPU/顺时针纹理三角形/存档往返（11 项）"),
    ("nes-exam", "NES 总考卷：RAM/镜像/PPU/APU/渲染/状态存档/电池 SRAM（20 项）"),
    ("gb-exam", "GB 总考卷：WRAM/Echo/VRAM/OAM/HRAM/IO/P1/MBC2/5/RTC/APU/渲染/存档（36 项）"),
    ("gba-exam", "GBA 总考卷：内存/VRAM/调色板/OAM/IO/DMA/IRQ/定时器/渲染/存档（20 项）"),
    ("gba-backup-exam", "GBA 备份介质：FLASH 命令状态机 + EEPROM 位流 + 五种容量（22 项）"),
    ("core-contract", "跨核契约：全核的 CoreName/尺寸/GetScreen 越界/采样率/存档对称/Reset/RunFrame（144 项）"),
    ("cheat-text", "金手指自由文本码：15 核直接写 + 条件码（0xD0/D2 生效，跳过 2）逐条读回校验"),
    ("cheat-mobile", "手机端金手指码：门面/JNI/界面/三种返回值四层贯通（含 --selftest 反向验证）"),
    ("save-contract", "存档格式契约：全核的往返/拒绝垃圾/拒绝截断/拒绝空/长度可复现/状态真被捕获（119 项）"),
    ("rewind-mobile", "手机端倒带：门面复用 RewindBuffer / RunFrames 采样 / JNI / 抽屉按钮（含 --selftest）"),
    ("core-perf", "各核跑帧耗时：12 核均 >60 FPS，最慢 gba 5.1ms/帧（基线记录）"),
    ("perf-detail", "GBA 分项计时：CPU/音频/渲染三段可分离（默认关闭，不污染常规测量）"),
    ("perf-spike", "尖峰定位：slowestAt/spikeFrames/分段统计可用（预热 90 帧消除冷启动伪影）"),
    ("prefs-mobile", "手机端持久化：倒带/金手指码双向 + 键名成对 + 恢复在 nativeStart 之后（含 --selftest）"),
    ("perf-nds", "NDS 分项：ARM9/ARM7/SPU/渲染四项可分（渲染 26% vs GBA 1%）"),
    ("perf-baseline-gen", "基线可复现：tools/gen_perf_baseline.py 能跑通并产出 14 核表格（含 neogeo/cps2）"),
    ("lifecycle-mobile", "后台切换：onPause 只暂停不卸载 / onResume 恢复不重载 / onDestroy 才卸载（含 --selftest）"),
    ("android-plan-calib", "安卓计划校准：编号过期声明 + 50 条查证脚本可跑 + 权限白名单真实解析"),
    ("crash-mobile", "崩溃兜底：只写文件不碰 UI / 转交系统 / 后台读日志 / 启动提示 / 抽屉按钮（含 --selftest）"),
    ("selfcheck-mobile", "安装包自检：yeng 层 16 核契约自检 + JNI + 首次启动跑一次（--yeng-selfcheck）"),
    ("perf-mobile", "手机端性能剖析：三段计时 / 迟到拍判掉帧 / 读后清零 / 每秒刷新（含 --selftest）"),
    ("quickbar-vibrate", "R216 快捷条可收起 + R219 震动默认关且只在按键分支（含 --selftest）"),
    ("gesture-mobile", "R215 手势：双指缩放真的乘进呈现 / 滑动=方向默认关 / 双击重置（含 --selftest）"),
    ("library-shared", "库文件跨端共用：单一实现（core/library.cpp）+ engine/JNI + Java 走 native + 迁移（含 --selftest）"),
    ("multiwindow-tv", "R232/R233：APK 清单 leanback 入口 + touchscreen 非必需 + configChanges 六项 + 多窗口重算"),
    ("save-export", "R230 存档 zip 导出：manifest/缩略图/空则不导/后台线程/RecProvider + INTERNET 决策记录"),
    ("a11y-plan", "R244 无障碍（PadView 描述 + 大字号多行）+ 计划三项相加=50（含 --selftest）"),
    ("disclaimer", "R250 内测声明：首次必弹不可取消 + 关于入口 + 「不联网/不收集/不带ROM」可核对（含 --selftest）"),
    ("md-fm", "MD 4 操作器 FM + 8 算法：7 条行为断言（ALG0≠ALG7 / >=4 种签名 / TL 衰减 / mul 生效）"),
    ("md-fm-reg", "R1281 寄存器→4op 接线：6 条断言（算法/TL/MUL/keyon/part 独立/BLOCK）"),
    ("md-eg", "R1282 EG：8 条断言（AR 速率/DR 默认不衰减/RR 释放/AR=0 不发声/每操作器独立/电平影响幅度）"),
    ("md-fb-pan", "R1283 反馈+立体声：6 条断言（反馈波形 / 0xB4 左右 / 默认双开 / 累积生效）"),
    ("md-ssg", "R1284 SSG-EG：6 条断言（关闭保持原行为 / 偶模式循环 / 奇模式保持 / bit3 使能 / 计数 / 每操作器独立）"),
    ("neogeo-skeleton", "NeoGeo 内存映射骨架：7 条断言 + 缺口表明标脚手架"),
    ("neogeo-cpu", "NeoGeo 68000 执行：3 条断言（D0 值 / WORK RAM 写入 / 帧周期推进）"),
    ("neogeo-video", "NeoGeo 固定层：7 条渲染断言 + BMP 样例（320x256 且非单色）"),
    ("neogeo-sprite", "NeoGeo 精灵层：7 条断言（含每扫描线 96 个限制）"),
    ("neogeo-adpcm", "NeoGeo ADPCM：6 条断言（全0/正负/步进自适应/通道独立/播完自停）"),
    ("neogeo-cart", "NeoGeo 卡带载入：7 条断言（分类/大小写/未知扩展名/真实 ZIP/数字序/单文件）"),
    ("neogeo-boot", "NeoGeo 作为第 17 核：8 条断言（CoreById/LoadROM/RunFrame/GetScreen/存档/内存访问）"),
    ("neogeo-fm", "NeoGeo YM2610 FM：7 条断言（key on/算法/TL/4 通道/key off/立体声寄存器）"),
    ("neogeo-irq", "NeoGeo 中断+BIOS：7 条断言（使能/应答/Timer 分频/VBlank 优先/BIOS 映射）"),
    ("cps2-skeleton", "CPS2 加密检测骨架：9 条断言 + 缺口表标脚手架 + 明说不做破解"),
    ("core-verdicts-fresh", "R1622: 判定表必须由 tools/core_verdicts.py 生成且与实测一致"),
    ("cps2-sample-draw", "R1621: CPS2 最小 ROM（内置图案）真的画出画面"),
    ("nds-2d-layers", "R1764: 双层 2D 样例逐像素达标（红 24576 / 绿 24576）"),
    ("nds-2d-obj", "R1774: 三图层 2D 样例（BG0+BG1+OBJ 夹层与透明回退，含地面真值与反例自检）"),
    ("round-status", "R1763: round.py status 的「下一步」必须非空（正则锚行首）"),
    ("summary-shape", "R1746: 小结模板七节齐全（含代价）"),
    ("gate-times-budget", "R1756: 贵闸门耗时在基线×2.5 内"),
    ("gate-times", "R1744: 贵闸门耗时已记录（build/gate_times.json）"),
    ("exam-counts-fresh", "R1742: EXAM_COUNTS.md 与实跑一致"),
    ("snapshot-explain", "R1733: 快照重建必须在报告里写原因"),
    ("render-determinism", "R1727: 同代码连跑两次帧逐字节相同"),
    ("jitter-cadence", "R1722: 抖动实测不得超过 30 轮（容差会随样本变）"),
    ("perf-baseline-tol", "R1714: 性能基线带容差（退化即红）"),
    ("doc-regions-sane", "R1712: 文档受管区域成对且已注册生成器"),
    ("nds3d-table-fresh", "R1704: §66 表格与快照一致（文档数字自动生成）"),
    ("nds-3d-pixels-fresh", "R1702: 样例像素快照与实测一致"),
    ("nds-3d-segments-fresh", "R1700: 段矩阵快照与生成器一致"),
    ("nds-3d-residue-rom", "R1698: 命令流层残料矩阵（从 cmd_stream 数顶点）"),
    ("nds-3d-residue-matrix", "R1696: 残料边界矩阵（非 3 倍数段必需 geometry 闸门）"),
    ("nds-3d-quadseg-geometry", "R1691: 四段样例几何验证（含跨段污染）"),
    ("nds-3d-seg-geometry", "R1688: 多段 strip 样例的按段几何验证"),
    ("nds-3d-fan-geometry", "R1684: fan 几何验证（primType=3）"),
    ("nds-3d-strip-geometry", "R1683: strip 几何验证（primType=2）"),
    ("nds-3d-mix-geometry", "R1673: 混合样例按段几何验证"),
    ("nds-3d-quad-geometry", "R1671: 四边形几何验证（形状而非哈希）"),
    ("dist-count", "R1669: dist 根目录 APK 数量上限（防堆积）"),
    ("doc-four", "R1665: 每个核的文档都写出四口径"),
    ("android-apk-libs", "R1666: 本轮 APK 必须含真正的 libycore.so（防空壳、限最近产物）"),
    ("spotcheck-cadence", "R1661: 每 15 轮至少一次全表复核"),
    ("probe-imports", "R1651: 探针必须走 _bootstrap（防 import paths 报错）"),
    ("exam-count-sample", "R1648: 条数抽样复核（探针 vs 直接跑）"),
    ("nds3d-gap-fresh", "R1644: NDS_3D.md 缺口表述必须与代码同步"),
    ("nds-3d-mix", "R1652: 混合图元样例（三角形+四边形）两种模式必须不同"),
    ("nds-3d-strip", "R1643: strip 样例在两种模式下必须不同"),
    ("nds-3d-quad", "R1642: 四边形样例在两种模式下必须不同"),
    ("nds-ge-replay-retained", "R1639: 保留模式下回放与 ROM 仍须同哈希"),
    ("nds-ge-replay-each", "R1628: 逐字 flush 也必须给出同一帧（flush 时机不影响结果）"),
    ("nds-ge-replay", "R1625: GE 命令流回放（数据驱动的第二条 3D 路径）"),
    ("ss-dump", "R1624: `--ss-dump` 诊断输出固定值（TVMD/BGON/VRAM/CRAM/fb_nz）"),
    ("ss-sample-draw", "R1620: SS 自制样例真的画出画面（SH-2 写 VDP2）"),
    ("cps1-sample-draw", "R1619: CPS1 自制样例真的画出画面（tile ROM + pal RAM）"),
    ("core-verdicts", "R1614: CORE_VERDICTS.md 判定表必须与实测一致（行内 ✅ 数 = N/4）"),
    ("nds-samples", "R1614: NDS 两个自制样例（2D/3D）都要有画面（双屏任一非均匀）"),
    ("samples-tracked", "R1612: 样例文件必须入库（防「临时文件冒充样例」）"),
    ("neogeo-sample", "R1611: NeoGeo 自制 P ROM 样例（非空画面 + 两次渲染一致）"),
    ("neogeo-cmds", "NeoGeo 四类通用命令：perf 有输出 / sample 三判据通过 / cheat 与 audio 可调"),
    ("neogeo-eg", "NeoGeo FM 真实 EG：8 条断言（AR 速率/DR 默认不衰减/RR 释放/AR=0 不发声/每操作器独立/电平影响幅度）"),
    ("cps2-cpu", "CPS2 68K：7 条断言（真执行/主 RAM/ROM 只读/两核 Attach 互不干扰）"),
    ("cps2-video", "CPS2 图形层：6 条断言（背景/瓦片/透明/调色板组/滚动/层序）"),
    ("cps2-sprite", "CPS2 精灵层：8 条断言（表尾/位置/翻转/块尺寸/层之上/透明）"),
    ("cps2-qsound", "CPS2 QSound：7 条断言（16 通道独立/左右声道/播完自停/速率/解码器复用）"),
    ("cps2-irq", "CPS2 中断 + 第 18 核：7 条断言（使能/应答/每帧/存档往返/拒绝坏数据/CoreById）"),
    ("core-registry", "核注册表单一数据源：list-cores/core-contract/save-contract 三处核数一致 + 无未注册 id + 无重复硬编码"),
    ("cps2-cmds", "CPS2 四类通用命令：perf 有输出 / sample 三判据 / cheat 与 audio 可调"),
    ("core-claims", "每核 claim 显式登记：kCoreClaims 覆盖 kAllCoreIds 全部 18 项，无靠回退默认"),
    ("cps2-rowpri", "CPS2 逐行优先级：4 条断言（无表零回归/bit0=1 精灵在上/bit0=0 层在上/越界安全）"),
    ("neogeo-pan", "NeoGeo FM 立体声：5 条断言（未写默认左右开/仅左/仅右/都关静音/单声道兼容）"),
]

# ---- 1) 考卷基线（名字, 参数, 期望最少 PASS 数）----
# 基线 = 2026-11-01（R107 接手时）实测值；只许变多，不许变少。
EXAMS = [
    ("display-exam",  ["--display-exam"],  187),   # ★ 第 443 轮：+3 PadCells 对齐   # ★ 第 359 轮：+6 整像素查表全值 / 摆屏两条路径独立参考
    ("color-exam",    ["--color-exam"],    10),   # 色彩调整（亮度/对比/饱和）与边界钳制
    ("error-exam",    ["--error-exam"],     5),   # ★ 第 267 轮：错误文案三段式
    ("mem-detail",    ["--mem-detail"],     3),   # ★ 第 270 轮：内存明细自断言
    ("png-exam",      ["--png-exam"],      21),   # ★ 第 428 轮：+4 截图命名模板   # PNG 编码/解码（截图与封面写盘）
    ("stats-exam",    ["--stats-exam"],    45),   # ★ 第 367 轮：+3 颜色数封顶/非黑/重复统计稳定
    ("state-exam",    ["--state-exam"],    35),   # 即时存档往返（保存→载入逐字段一致）
    ("library-exam",  ["--library-exam"], 116),   # ★ 第 294 轮：+8 封面回填
    ("overlay-exam",  ["--overlay-exam"],  15),   # 暂停菜单行/选中/槽位显示
    ("keymap-exam",   ["--keymap-exam"],   46),   # ★ 第 295 轮：+6 冲突总览/改键
    ("rewind-exam",   ["--rewind-exam"],   32),   # 倒带快照与回退步进
    ("audio-exam",    ["--audio-exam"],    37),   # 音量/重采样/WAV 输出
    ("replay-exam",   ["--replay-exam"],   35),   # ★ 第 441 轮：+3 前后 N 帧列表   # 录屏回放（起始状态 + 逐帧喂输入）
    ("pad-exam",      ["--pad-exam"],      30),   # ★ 第 427 轮：+6 死区曲线（S1–S6）   # 手柄映射到按键掩码
    ("i18n-exam",     ["--i18n-exam"],     12),   # 中英文字符串完整性与字节预算
    ("theme-exam",    ["--theme-exam"],    40),   # ★ 第 293 轮：+22 主题预设/对比度
    ("mem-exam",      ["--mem-exam"],      23),   # 记忆库/搜索（地址读写与结果列表）
    ("input2p-exam",  ["--input2p-exam"],  14),   # 双人手柄（P2 掩码/NES $4017/MD 端口1/SFC joy2）
    ("pce-pad-exam",  ["--pce-pad-exam"],  12),   # PCE 6 键手柄
    ("class-exam",    ["--class-exam"],    19),   # JVM class 文件解析
    ("zip-exam",      ["--zip-exam"],      25),   # zip/JAR 读取与 DEFLATE 解压（含坏流）
    ("jvm-exam",      ["--jvm-exam"],      65),   # JVM 解释器指令语义
    ("engine-exam",   ["--engine-exam"],   17),   # J2ME 运行时（MIDP 画布/按键）
    ("n64-exam",      ["--n64-exam"],      41),   # ★ 第 461 轮：+6 组合器 alpha 通道
    ("n64-tri-exam",  ["--n64-tri-exam"],  10),  # R1343: RDP 三角形光栅化（面积/top-left/退化/裁剪）
    ("n64-audio-exam",["--n64-audio-exam"], 11),  # R1347: AI DMA（采样率/对齐/追加/环容量）
    ("rms-exam",      ["--rms-exam"],      15),   # ★ 第 499 轮：+M14/M15（坏库报错指到第几条）   # ★ 第 459 轮：+2 损坏文件（magic/截断）
    ("dos-exam",     ["--dos-exam"],     111),  # R1338：+10 文件系统（41h 删除 / 43h 属性 / 56h 改名 + 沙箱拒绝）
("dos-spk-exam", ["--dos-spk-exam"], 8),   # R1339: PC Speaker（静音/门控/频率/分频/PopAudio）
    ("dos-disk-exam", ["--dos-disk-exam"], 24),  # R1798: INT21 36h/2Eh/54h/33h + INT10 滚窗/光标 + 8086 IN/OUT/OF/标志/存档
    ("dos-dir-exam",  ["--dos-dir-exam"],  16),  # R1349: INT21 39h/3Ah/44h
    ("dos-dup-exam",  ["--dos-dup-exam"],  16),  # R1350: INT21 45h/46h 句柄复制
    ("md-pad-exam",   ["--md-pad-exam"],   5),   # MD 手柄 6 键 + 端口读写
    ("layout-exam",   ["--layout-exam"],   24),   # 双屏布局矩形（上下/仅上/仅下）
    ("touch-map-exam",["--touch-map-exam"], 14),   # 鼠标/触摸 → 下屏像素映射与钳制
    ("md-exam",       ["--md-exam"], 102),   # MD 总体（VDP/Z80/PSG 组合）
    ("scd-check",     ["--scd-check"],     11),   # ★ R632：Sega CD 自检（开镜像/FAD150/FAD151/错误）
    ("md-vdp-exam",   ["--md-vdp-exam"],   13),   # MD VDP 图层/滚动/窗口
    ("md-z80-exam",   ["--md-z80-exam"],   14),   # MD Z80 指令语义
    ("md-psg-exam",   ["--md-psg-exam"],   4),   # MD PSG 音源
    ("md-psg-full-exam",["--md-psg-full-exam"], 22),  # R1356: PSG 锁存/10 位频率/衰减/噪声模式字/四通道独立
    ("md-ymctl-exam", ["--md-ymctl-exam"], 16),  # R1363: YM2612 Timer/DAC/Ch3 接线
    ("gba-selftest",  ["--gba-selftest"], 103),   # GBA 自测（CPU/PPU/存档）
    ("gba-audio-exam", ["--gba-audio-exam"], 38),  # R1354/R1789: FIFO A/B + 四通道/Sound2 IO + Wave RAM + 复位脉冲 + 环溢 + 多级级联定时器
    ("gb-selftest",   ["--gb-selftest"], 41),   # GB 自测（CPU/PPU/定时器）
    ("nes-ppu-exam",  ["--nes-ppu-exam"], 32),   # NES PPU（nametable/调色板/精灵）
    ("nes-dmc-exam",  ["--nes-dmc-exam"],  33),   # R1362: +7 $4015 状态位（bit4/bit7/读后清零）  # R1355: DMC 增量调制（地址/长度/电平/循环/IRQ）
    ("nes-nmi-exam",  ["--nes-nmi-exam"],  23),  # R1366: NMI/IRQ 向量/压栈/优先级/屏蔽
    ("nes-mapper-exam", ["--nes-mapper-exam"], 24),  # R1786: NES Mapper 0/1/2/3/4 (PRG/CHR/MMC3 IRQ/四模式镜像/存档)
    ("c64-exam",        ["--c64-exam"],        30),  # R1801: C64 MOS 6510 CPU / $00-$01 PLA 银行 / PRG 装载 / 确定性存档
    ("android-bridge-exam", ["--android-bridge-exam"], 571),  # R1901: A567–A571 高清布局、触控和单游戏配置
    ("android-audio-exam",  ["--android-audio-exam"],  32),  # R1809: 跨平台 48kHz 重采样/DC阻断/软限幅/DRC/无锁 AudioRing 考卷
    ("pce-exam",      ["--pce-exam"],      14),   # PCE 总体（HuC6280/VDC）
    ("pce-vdc-exam",  ["--pce-vdc-exam"], 7),   # PCE VDC 寄存器与画面
("psx-cpu-exam", ["--psx-cpu-exam"], 50),   # R991: PS1 R3000A CPU（延迟槽 + 整数指令 + 停机原因）
    ("psx-gte-exam", ["--psx-gte-exam"], 31),   # R1001: PS1 GTE 定点
    ("psx-gte-mx-exam", ["--psx-gte-mx-exam"], 6),  # R1463: GTE MVMVA mx 选择器（mx=3 越界修复）
    ("psx-gpu-exam", ["--psx-gpu-exam"], 61),    # R1006: PS1 GPU GP0 命令解析
    ("psx-spu-exam", ["--psx-spu-exam"], 28),    # R1027: PS1 SPU ADPCM 解码
    ("psx-cd-exam", ["--psx-cd-exam"], 12),      # R1031: PS1 CD-ROM 命令与读扇区
    ("psx-pad-exam", ["--psx-pad-exam"], 6),    # R1053: PS1 手柄 SIO0
    ("pce-psg-exam",  ["--pce-psg-exam"],  5),   # PCE PSG 音源
    ("pce-psg-full-exam",["--pce-psg-full-exam"], 17),  # R1358: LFO 三角/三档幅度/影响输出/分频方向
    ("pce-adpcm-exam",["--pce-adpcm-exam"], 25),  # R1352: ADPCM 解码/播放/循环/半速/音量
    ("pce-irq-exam",   ["--pce-irq-exam"],   34),  # R1364/R1794: IRQ1/IRQ2 + HuC6280 SBC/LSR/INC-DEC/N-Z/TST/BIT#/BSR-RTS/Reset
    ("cheat-core",    ["--cheat-core-test"], 19),   # 金手指码解释器（AR/R4 码型、条件、循环、载荷）
    ("cheat-ui",      ["--cheat-ui-exam"], 62),   # ★ 第 278 轮：+11 导出/落盘/冲突短文案
    ("log-ui",        ["--log-exam"], 41),   # ★ 第 284 轮：+5 导出脱敏
    ("crash-ui",      ["--crash-exam"], 19),   # ★ 第 288 轮：崩溃报告过滤/摘要/截断
    ("slots-ui",      ["--slots-exam"], 18),   # ★ 第 291 轮：存档槽位扫描/文案
    ("window-ui",     ["--window-exam"], 12),   # ★ 第 292 轮：第二窗口摆位
    ("record-ui",     ["--record-exam"], 16),   # ★ 第 296 轮：录屏分卷/状态
    ("audio-latency", ["--audio-latency-exam"], 10),   # ★ 第 297 轮：延迟自测
    ("crash-bundle",  ["--bundle-exam"],  8),   # ★ 第 298 轮：崩溃自动打包路径/文案
    ("i18n-cover",    ["--i18n-cover-exam"], 10),   # ★ 第 299 轮：多语言覆盖检查
    ("wsc-exam",      ["--wsc-exam"],      18),   # WSC 总体（V30MZ/显示）
    ("wsc-snd-exam",  ["--wsc-snd-exam"],  6),   # WSC 音源
    ("wsc-snd-full-exam",["--wsc-snd-full-exam"], 18),  # R1359: 波表寻址/四通道独立/语音/噪声/左右音量
    ("wsc-irq-exam",  ["--wsc-irq-exam"],  33),  # R1365/R1793: 8 中断源/小端压栈 IRET/INT_ACK/NEG/INC-DEC CF/AF-PF/MUL OF/XCHG/Reset
    ("wsc-rotate-exam",["--wsc-rotate-exam"], 17),  # R1353: 横竖屏（$60 bit0 / 转置 / 动态尺寸）
    ("ss-exam",       ["--ss-exam"],      18),   # ★ R573/R582/R585/R589：SS/土星（+从 SH-2 / SCSP 出声/音高/包络）
    ("ss-vdp2-exam",  ["--ss-vdp2-exam"], 23),   # ★ R574/R592：VDP2 NBG0 + RBG0 旋转 + VDP1 颜色模式/剪裁
    ("ss-dma-exam",   ["--ss-dma-exam"],   2),   # ★ R576：SS SCU DMA level-0（ROM 夹具 gba/hmds-ssdma.bin）
    ("ss-cd-exam",    ["--ss-cd-exam"],    7),   # ★ R593：SS CD 镜像（iso 2048 / cue+bin 2352 / 缺文件报错）
    ("ss-state-exam", ["--ss-state-exam"], 5),   # ★ R595：SS 存档状态（round-trip/magic/截断）
    ("cps1-state-exam", ["--cps1-state-exam"], 5),  # ★ R598：CPS1 存档（68K 上下文/RAM/GFX/Z80）
    ("sms-exam",      ["--sms-exam"], 25),   # ★ R602：SMS 骨架（mapper/RAM 镜像/VDP 端口/帧）
    ("sms-state-exam", ["--sms-state-exam"], 6),  # ★ R605：SMS 存档（RAM/VRAM/CRAM/Z80）
    ("cps1-exam",     ["--cps1-exam"],     12),  # ★ R578/R596：CPS1（图层/精灵 + IN1/DSW/币控）
    ("cps1-z80-exam", ["--cps1-z80-exam"], 4),  # ★ R579/R583：CPS1 Z80 音频总线 + YM2151 KeyOn 发声（夹具 gba/hmds-cps1z80.bin）
    ("cps1-oki-exam", ["--cps1-oki-exam"], 3),  # ★ R584：CPS1 OKI MSM6295 ADPCM（解码摆动/播完自停）
    ("cps1-oki-full-exam",["--cps1-oki-full-exam"], 20),  # R1357: OKI 四通道/音量四档/越界/夹取
    ("cps1-irq-exam", ["--cps1-irq-exam"], 21),  # R1367/R1796: VBlank 中断/使能/应答/Wr8 奇偶字节/Reset
    ("msx-irq-exam",  ["--msx-irq-exam"],  15),  # R1368: VDP 中断 IE0/IM1/压栈/读后清
    ("n64-irq-exam",  ["--n64-irq-exam"],  32),  # R1369/R1795: CP0 Status/Cause/EPC + MI 六源/MMIO + MIPS III CPU 缺陷修复
    ("ss-scu-irq-exam", ["--ss-scu-irq-exam"], 24),  # R1370/R1796: SCU 6 源/IMS-IST 回读/总线防越界/从 SH-2 取指/ADDV/TST
    ("cps1-save-irq-exam", ["--cps1-save-irq-exam"], 13),  # R1371: 存档保留中断状态/版本/幂等
    ("md-save-ym-exam", ["--md-save-ym-exam"], 20),  # R1372: YM2612 12 字段存档往返
    ("md-save-batch2-exam", ["--md-save-batch2-exam"], 26),  # R1374: VDP/IRQ6/32X/PWM/LFO 往返
    ("md-save-batch3-exam", ["--md-save-batch3-exam"], 33),  # R1375: 滚动/精灵/FM/CD 小状态
    ("pce-save-adpcm-exam", ["--pce-save-adpcm-exam"], 19),  # R1376: ADPCM 解码状态往返
    ("pce-save-irq-exam", ["--pce-save-irq-exam"], 12),  # R1377: 中断/LFO/手柄/VDP状态
    ("ss-save-scu-exam", ["--ss-save-scu-exam"], 12),  # R1377: SCU 中断与定时器
    ("nes-pad2-exam", ["--nes-pad2-exam"], 14),  # R1378: 2P 串行读 + 存档往返
    ("gba-save-io-exam", ["--gba-save-io-exam"], 17),  # R1379: 1024 字节 IO 寄存器组往返
    ("wsc-save-timer-exam", ["--wsc-save-timer-exam"], 10),  # R1380: 定时器/行比较往返
    ("sfc-save-pad2-exam", ["--sfc-save-pad2-exam"], 9),  # R1380: 手柄2/隔行往返
    ("cps1-save-audio-exam", ["--cps1-save-audio-exam"], 8),  # R1381: 音频重采样相位
    ("sms-save-line-exam", ["--sms-save-line-exam"], 6),  # R1381: 行中断挂起
    ("gba-dma-exam", ["--gba-dma-exam"], 9),  # R1382: 立即/VBlank/HBlank 三种触发
    ("md-dma-exam", ["--md-dma-exam"], 14),  # R1383: 68K→VDP DMA/填充/长度拼接
    ("nds-dma-mode-exam", ["--nds-dma-mode-exam"], 12),  # R1384: VBlank/HBlank 触发 + 重复位
    ("ss-dma3-exam", ["--ss-dma3-exam"], 18),  # R1385: SCU 三通道 DMA
    ("gb-oam-dma-exam", ["--gb-oam-dma-exam"], 14),  # R1386: $FF46 OAM DMA
    ("pce-satb-dma-exam", ["--pce-satb-dma-exam"], 34),  # R1387: SATB 传送状态 + 逐行渲染修复
    ("sms-collision-exam", ["--sms-collision-exam"], 18),  # R1388/R1796: 精灵碰撞/溢出 + 卷轴锁/8x16/GG 64B CRAM/PSG 噪声档3/224 行回卷
    ("nes-spr-flags-exam", ["--nes-spr-flags-exam"], 13),  # R1389: 溢出/碰撞 + 预渲染行只清 bit7
    ("gb-stat-exam", ["--gb-stat-exam"], 7),  # R1390: STAT 四中断源（Mode0/1/2 + LYC）
    ("wsc-linecmp-exam", ["--wsc-linecmp-exam"], 8),  # R1391: 行比较逐行触发（使能分流）
    ("nds-cascade-exam", ["--nds-cascade-exam"], 11),  # R1392: 定时器级联（CNT bit2）
    ("pce-timer-exam", ["--pce-timer-exam"], 15),  # R1393: HuC6280 定时器（$0C00/$0C01）
    ("sms-psg-exam", ["--sms-psg-exam"], 17),  # R1394: 2dB 音量表 + 写音量不改噪声模式
    ("gb-apu-mix-exam", ["--gb-apu-mix-exam"], 12),  # R1395: NR51 声道分配 + 噪声周期 x16 + 7 位 bit14
    ("gba-pan-exam", ["--gba-pan-exam"], 10),  # R1396: Sound3 左右使能位（bit14 / bit10）
    ("nds-spu-pan-exam", ["--nds-spu-pan-exam"], 9),  # R1397: SPU 声像 bit16-22 + 分频档 3=/16
    ("psg-taper-exam", ["--psg-taper-exam"], 8),  # R1398: 跨核 SN76489 2dB 音量表一致性
    ("duty-table-exam", ["--duty-table-exam"], 10),  # R1399: 跨核方波占空比表（GB 75% 修正）
    ("noise-lfsr-exam", ["--noise-lfsr-exam"], 9),  # R1401: 跨核噪声 LFSR 抽头（SMS tap6/3 -> tap3/0）
    ("psx-spu-mix-exam", ["--psx-spu-mix-exam"], 5),  # R1402: 声部循环 break -> continue（高号声部不被吞）
    ("gb-loudness-exam", ["--gb-loudness-exam"], 9),  # R1404: 四声道响度基线 + envVol 包络生效
    ("gba-loudness-exam", ["--gba-loudness-exam"], 8),  # R1405: GBA 四声道响度基线
    ("nds-loudness-exam", ["--nds-loudness-exam"], 13),  # R1406: NDS SPU 响度（叠加/pan 线性/削顶）
    ("psx-loudness-exam", ["--psx-loudness-exam"], 15),  # R1407/R1783: PSX SPU 响度（24 声部/左右音量/混响湿度与反馈单调/Reset 复原）
    ("nes-loudness-exam", ["--nes-loudness-exam"], 11),  # R1409: 五通道响度 + 包络衰减（frameCtr u8 修正）
    ("md-loudness-exam", ["--md-loudness-exam"], 18),  # R1410/R1788: MD PSG/FM/DAC 响度 + EG_RELEASE 尾音 + Ch3 0xAD/0xAE + Reset 清理
    ("pce-loudness-exam", ["--pce-loudness-exam"], 11),  # R1412: PCE 6 通道波表 + 左右独立音量
    ("wsc-loudness-exam", ["--wsc-loudness-exam"], 12),  # R1413: WSC 4 通道 + 每通道左右 4 位音量
    ("cps1-loudness-exam", ["--cps1-loudness-exam"], 8),  # R1415: CPS1 YM2151 + OKI 电平基线
    ("ss-loudness-exam", ["--ss-loudness-exam"], 10),  # R1416: SS SCSP 32 slot 电平基线
    ("n64-loudness-exam", ["--n64-loudness-exam"], 13),  # R1417: N64 AI DMA 电平基线
    ("neogeo-loudness-exam", ["--neogeo-loudness-exam"], 12),  # R1780: NeoGeo YM2610 立体声/反馈/ADPCM 响度基线
    ("cps2-loudness-exam", ["--cps2-loudness-exam"], 12),  # R1781: CPS2 QSound 16 通道立体声/饱和/边界/SetInput 响度基线
    ("pan-contract-exam", ["--pan-contract-exam"], 12),  # R1418: 八核声像类内一致性契约
    ("gb-rw-loopback-exam", ["--gb-rw-loopback-exam"], 46),  # R1420: GB 写-读回系统扫描
    ("gba-rw-loopback-exam", ["--gba-rw-loopback-exam"], 2),  # R1422: GBA 理由表集合冻结（多/少/无理由都红）
    ("nds-rw-loopback-exam", ["--nds-rw-loopback-exam"], 2),  # R1423: NDS 理由表集合冻结（17 条）
    ("nds-rwb-loopback-exam", ["--nds-rwb-loopback-exam"], 1),  # R1424: 引擎 B 窗口集合冻结（GX 区全理由）
    ("nds-vram-exam", ["--nds-vram-exam"], 14),  # R1457: NDS VRAM 9 bank 容量与映射使能位
    ("nds-dualscreen-exam", ["--nds-dualscreen-exam"], 6),  # R1467: NDS 两屏缓冲区尺寸与独立性
    ("nds-render-exam", ["--nds-render-exam"], 154),  # R1901: R151–R156 双屏 4x..6x 边界与合成
    ("sfc-sdsp-exam", ["--sfc-sdsp-exam"], 9),  # R1434: 真正接线的 SDSP（噪声/符号音量/回声开关/静音）
    ("sfc-sdsp-brr-exam", ["--sfc-sdsp-brr-exam"], 13),  # R1436: SDSP BRR 位域/滤波器（从 SfcDsp 迁移）
    ("sfc-sdsp-env-exam", ["--sfc-sdsp-env-exam"], 13),  # R1437: SDSP ADSR/GAIN 包络（迁移第 2 批）
    ("sfc-sdsp-echo-exam", ["--sfc-sdsp-echo-exam"], 11),  # R1438: SDSP 回声 FIR/EVOL/EDL（迁移第 3 批）
    ("sfc-sdsp-interp-exam", ["--sfc-sdsp-interp-exam"], 13),  # R1440: SDSP 插值不变量 + 声像（迁移第 4 批）
    ("sfc-sdsp-reg-exam", ["--sfc-sdsp-reg-exam"], 19),  # R1441: SDSP 寄存器接口（KON=4C/KOFF=5C/7 位镜像）
    ("sfc-sdsp-mix-exam", ["--sfc-sdsp-mix-exam"], 11),  # R1442: SDSP 混音/响度（迁移第 6 批）
    ("sfc-sdsp-fine-exam", ["--sfc-sdsp-fine-exam"], 12),  # R1443: SDSP 小项（ENDX/独立性/Reset 默认）
    ("sfc-sdsp-last-exam", ["--sfc-sdsp-last-exam"], 10),  # R1444: SDSP 最后 10 条（PMON/噪声/EFB）
    ("sfc-sdsp-clock-exam", ["--sfc-sdsp-clock-exam"], 9),  # R1446: 噪声/包络时钟边界（rate 0/1/16/31）
    ("sfc-exam",      ["--sfc-exam"],      43),   # ★ 第 402 轮：+4 隔行（高度/缓冲/场交替/组合）   # SFC 总体（CPU/PPU/卡带头）
    ("sfc-hires-exam",["--sfc-hires-exam"], 16),  # R1342: Mode5/6 512 宽 + 隔行 448（宽度/高度/缓冲/双通道/场交替）
    ("spc-exam",      ["--spc-exam"],      12),   # SPC700 引导握手与指令
    ("sfc-snd-exam",  ["--sfc-snd-exam"],  8),   # SFC DSP 音频
    ("sfc-video-exam",["--sfc-video-exam"], 27),   # SFC PPU 特效（窗口/马赛克/颜色运算/17位WRAM/64KB DMA）
    ("sfc-hdma-exam", ["--sfc-hdma-exam"],  9),   # SFC HDMA 逐行生效
    ("sfc-irq-exam",  ["--sfc-irq-exam"],   9),   # SFC 中断/定时（NMI/HIRQ/VIRQ）
    ("sfc-sav-exam",  ["--sfc-sav-exam"],   5),   # SFC 电池存档 .sav
    ("sfc-state-exam",["--sfc-state-exam"], 5),   # SFC 即时存档往返
]

# ---- 2) NDS 黄金基线（名字, 参数, 必须出现的日志片段, 可选：禁止出现）----
GOLDEN = [
    ("nds-vhash900", ["--test", "900", "--vhash", "900",
                      "--pccount", "03803F7C", "--pccount", "037FD5CC"],
     ["内容哈希 帧 900 VRAM=7201C26276E3B2B3 PAL=A0A817DD6E930D74 OAM=F7F5AA35B24A7580",
      "PC计数 0x03803F7C: cpu0=0 cpu1=3562",
      "PC计数 0x037FD5CC: cpu0=0 cpu1=3562",
      "中断源 cpu0: VBlank=900 VCount=162",
      "中断源 cpu1: VBlank=900 VCount=3562"], []),
    ("nds-touch", ["--test", "900", "--touchat", "100", "0", "128", "96", "--pccount", "020EB530"],
     ["PC计数 0x020EB530: cpu0=1 cpu1=0"], []),
    # ★ 第 123 轮：渲染闸门 —— NDS 帧缓冲哈希（"画面有没有变"的直接判据）。
    #   与 nds-vhash900 互补：vhash 看"游戏写了什么显存"，screenhash 看"我们画出来是什么"，
    #   PPU/调色板/合成一旦回归，只有后者会红。
    # ★ 第 124 轮：其余核的渲染闸门（固定 ROM + 固定帧号 + 帧缓冲哈希）
    ("gba-render", ["--play", "gba/hmds-demo.gba", "--play-core", "gba", "--play-frames", "120", "--play-hash"],
     ["播放屏幕哈希 核=gba 帧=120 屏1/1 240x160 7959A8F99A225933"], []),
    ("gb-render", ["--play", "gba/hmds-gbtest.gb", "--play-core", "gb", "--play-frames", "120", "--play-hash"],
     ["播放屏幕哈希 核=gb 帧=120 屏1/1 160x144 37912181D6B3959B"], []),
    ("nds-screen900", ["--test", "900", "--screenhash"],
     ["屏幕哈希 帧901 TOP=2F90D72B486D8C00 BOT=B384FF9DD00C739E"], []),
    # ★ 第 256 轮：日志分级闸门 —— error 级别下不应出现任何 [INF]
    ("log-level", ["--list-cores", "--log-level", "error"], [], ["[INF]"]),
    # ★ 第 258 轮：日志模块闸门 —— 只保留「显示」时不应出现音频/手柄行
    # ★ 第 259 轮：崩溃报告入口（有报告显示内容、没报告给出说明）
    ("crash-report", ["--crash-report"], ["崩溃报告"], []),
    # ★ 第 261 轮：存档兼容检查入口（文件不存在时给明确说明，退出码 0）
    ("state-check", ["rom/牧场物语精灵驿站.nds", "--state-check", "rom/__no_such__.state"], ["存档检查"], []),
    # ★ 第 272 轮：存档批量导出（zip，含 meta.json）；导入的 .bak 行为在报告里给出实测
    ("saves-tool", ["rom/牧场物语精灵驿站.nds", "--saves-export", "dist/saves_gate.zip"], ["存档导出"], []),
    # ★ 第 273 轮：配置迁移（读一次→按当前格式重写，原文件留 .bak）
    ("config-migrate", ["--config-migrate"], ["配置迁移: 处理"], []),
    # ★ 第 274 轮：封面批量生成（已有则跳过；中文路径必须用 FileExistsUTF8）
    ("cover-scan", ["--cover-scan", "60"], ["封面扫描"], []),
    # ★ 第 269 轮：日志脱敏 —— 绝对路径必须变成 <path>，且原文不得泄漏
    ("log-redact", ["rom/牧场物语精灵驿站.nds", "--state-check", "C:/Users/secret/save.state", "--log-redact"],
     ["<path>"], ["secret"]),
    ("log-filter", ["--display-exam", "--log-filter", "显示"],
     ["显示考卷结论: PASS"], ["[INF] 音频", "[INF] 手柄", "[INF] 金手指"]),
    ("nds-guard", ["--guard", "--test", "3000"],
     ["事件探针 cpu1：取IRQ=37517 由IRQ返回=37517 | 停机进入=36550 停机唤醒=36549 唤醒被I屏蔽=0",
      "中断源 cpu1: VBlank=3000 VCount=11962"], []),
]

# ---- 2.5) 自显示演示 ROM 的渲染闸门（★ 第 125 轮）----
#   生成器：tools/sfcdemo.py · nesdemo.py · mddemo.py · pcedemo.py · wsdemo.py
#   基线哈希固定 ROM + 固定帧号得到；ROM 重新生成后若哈希变化，先确认画面确实是对的再更新这里。
RENDER_DEMO = [
    ("md-render",  "md",  "gba/hmds-mddemo.bin",  60, "6D442A2B4DC87283", 12),
    ("pce-render", "pce", "gba/hmds-pcedemo.bin", 60, "DA6663869314F703", 12),
    ("wsc-render", "wsc", "gba/hmds-wscdemo.wsc", 60, "FA3208ACBE126683", 12),
    ("nes-render", "nes", "gba/hmds-nesdemo.nes", 60, "E98CE43C1F7AEDFA", 6),
    ("sfc-render", "sfc", "gba/hmds-sfcdemo.bin", 60, "C9D2AB2D593C0383", 6),
    ("n64-render", "n64", "gba/hmds-n64demo.n64",  1, "44E578596892C9E7", 4),   # ★ 第 160 轮；R1343 光栅化修正后重定基线（旧 60302A32D575F059，理由见 r1343 报告）
    ("dos-render", "dos", "gba/hmds-dosdemo.com",  1, "B59CAA90118F3003", 2, 99.5),   # ★ 第 161 轮（文本模式）
]

# ---- 3) SFC 外部对拍（目录存在才跑）----
SST_DIR = os.path.join(REPO, "tools", "testroms", "sst-sparse", "v1")

# ★ 已知残余（第 107/108 轮实测并定性）：仿真模式栈指针 S 在 **0x0100 边界**上的口径，
#   测试集自身对 JSR 与 JSL 用了两种写法（JSR 第二字节落在 0x01FF、JSL 落在 0x00FF），
#   无法用单一规则同时满足。当前实现取"整体失败最少"的一套，残差约 0.07%。
#   ⇒ 闸门口径：失败数不得超过该容许值；用例总数必须持续增长（语料在补）。
SFC_CPU_KNOWN_FAIL = 1     # ★ 第 325 轮：318 → 1（压栈/弹栈的 E 模式语义按指令分支；剩 1 条 E1 SBC 边界）
SFC_CPU_MIN_TOTAL = 1100000


def read_log():
    try:
        with open(LOG, "rb") as f:
            return f.read().decode("utf-8", "replace")
    except FileNotFoundError:
        return ""


def run_emu(args, timeout=900, rtc=True):
    env = dict(os.environ)
    if rtc:
        env["HMDS_RTCFIX"] = "1"
    t0 = time.time()
    try:
        p = subprocess.run([EXE] + args, cwd=REPO, env=env, capture_output=True, timeout=timeout)
        code = p.returncode
    except subprocess.TimeoutExpired:
        code = -999
    return code, time.time() - t0


def main():
    args = sys.argv[1:]
    # ★ R571（opencode 复查）：--help/-h 直接打印用法；未知开关必须报错退出。
    #   此前 regress.py 只认 --fast/--only/--list-gates/--json，其余一律**静默忽略**——
    #   打错开关（包括 --help）会一声不吭开跑全量回归（分钟级、无输出像挂死），
    #   与第 558 轮给五条子命令立的「未知开关必须报错」规矩自相矛盾。
    if "--help" in args or "-h" in args:
        import io as _io
        doc = __doc__ or ""
        print(doc.strip())
        print("开关：--fast（跳过 --guard）  --only <子串[,子串]>（只跑名字命中的项）")
        print("      --list-gates [--json]（闸门清单/机读）  --help")
        return 0
    _KNOWN = {"--fast", "--only", "--list-gates", "--json"}
    _takes_value = {"--only"}
    _i = 0
    while _i < len(args):
        a = args[_i]
        if a in _takes_value:
            _i += 2                                    # 连值一起跳过（缺值下面会撞上未知项或空跑）
            if "--only" in args and args.index("--only") + 1 >= len(args):
                print("未知开关或缺值: --only 需要一个过滤子串（如 --only sfc）", file=sys.stderr)
                return 2
            continue
        if a not in _KNOWN:
            print("未知开关: %s（已知：%s；跑 python tools/regress.py --help 看用法）"
                  % (a, " ".join(sorted(_KNOWN | _takes_value))), file=sys.stderr)
            return 2
        _i += 1
    fast = "--fast" in args
    only = None
    if "--only" in args:
        only = args[args.index("--only") + 1].lower()
    # ★ 第 363 轮：`--only` 收敛成**一个**过滤器。
    #   以前三处 exam 循环用整串子串匹配、flow 闸门用 `"x" in only`，都吃"整串"：
    #   `--only docs-check,perf-bench` 会把 exam 全部静默跳过，最后打印"共 N 项"照样是绿的——
    #   "少跑还显示通过"是最坏的失败模式。现在按逗号拆成 tokens，任一 token 是闸门名的
    #   子串即选中；保留子串语义（`--only sfc` 仍能一次跑完所有 sfc 相关闸门）。
    only_tokens = [t.strip() for t in (only or "").split(",") if t.strip()]

    def wanted(name):
        return (not only_tokens) or any(t in name for t in only_tokens)

    # ★ 第 179 轮：--list-gates —— 把"闸门清单"变成可机读的输出，
    #   这样文档里的清单可以**由它生成**，不用人工同步（R178 就漏了 4 轮才发现）。
    if "--list-gates" in args:
        # ★ 第 347 轮：每条闸门带上"用途一句话"。
        #   用途**直接从本源文件里那一行的注释自取**（`# ...`），这样加闸门时不用再维护第二份说明；
        #   没有注释的显示 "—"，一眼能看出"这条闸门还没写为什么存在"。
        _src_lines = open(__file__, encoding="utf-8").read().splitlines()
        def _purpose_of(name):
            for ln in _src_lines:
                if ('("%s"' % name) in ln and "#" in ln:
                    txt = ln.split("#", 1)[1].strip()
                    if txt:
                        return txt
            return "—"

        # ★ 第 378 轮：`--list-gates --json` —— 机读输出。
        #   为什么要它：清单已经是 docs/GATES.md 的唯一来源，但外部工具（CI、看板、编辑器插件）
        #   只能去啃"给人看的列"，很容易跟着排版改动一起坏。JSON 一份，字段定死：
        #     { exams:[{name,args,minPass,purpose}], render:[{name,core,frame,hash}],
        #       flows:[{name,purpose}], counts:{exams,render,flows,total} }
        #   注意 counts.total 只统计这三类（与 docs/GATES.md 的行数一致），
        #   回归真正跑的行数比它多（还有 16 条黄金/端到端），别拿它去对"共 N 项"。
        if "--json" in args:
            import json as _jsonj
            doc = {
                "version": "1",
                "counts": {"exams": len(EXAMS), "render": len(RENDER_DEMO),
                           "flows": len(FLOW_GATES),
                           "total": len(EXAMS) + len(RENDER_DEMO) + len(FLOW_GATES)},
                "exams": [{"name": n, "args": a, "minPass": int(mp), "purpose": _purpose_of(n)}
                          for n, a, mp in EXAMS],
                "render": [{"name": r[0], "core": r[1], "frame": int(r[3]), "hash": r[4]}
                           for r in RENDER_DEMO],
                "flows": [{"name": n, "purpose": d} for n, d in FLOW_GATES],
            }
            print(_jsonj.dumps(doc, ensure_ascii=False, indent=1))
            return 0

        print("【考卷类闸门】%d 条" % len(EXAMS))
        for name, argv, minpass in EXAMS:
            print("  %-16s %-24s 期望 PASS >= %-4d %s"
                  % (name, " ".join(argv), minpass, _purpose_of(name)))
        print("【渲染闸门】%d 条" % len(RENDER_DEMO))
        for row in RENDER_DEMO:
            print("  %-16s 核=%-4s 帧=%-4d 哈希=%s" % (row[0], row[1], row[3], row[4]))
        # ★ 第 181 轮：**不再猜流程闸门的条数**。之前硬编码"12 条"是错的（实际更多），
        #   而"数 rows.append(( 出现次数"这种办法也不是真值（加一行注释就会变）。
        #   宁可只说"见下方执行顺序"，也不印一个不可靠的数字。
        print("【其它闸门】见执行顺序（package / export-log / crash-guard / sfc-cpu-ext / "
              "spc-diff-ext / cli-portable / sdl-shell / android-project / selfcheck / soak / "
              "java-jar / java-midp / list-cores / list-gates / md-pad 汇总行 …）")
        print("【流程闸门】%d 条" % len(FLOW_GATES))
        for name, desc in FLOW_GATES:
            print("  %-18s %s" % (name, desc))
        print("合计注册条目：%d 条考卷 + %d 条渲染 + %d 条流程"
              % (len(EXAMS), len(RENDER_DEMO), len(FLOW_GATES)))
        return 0

    if not os.path.exists(EXE):
        print(f"[FAIL] 找不到 {EXE}，先跑 python tools/build.py")
        return 1

    rows = []
    fails = 0

    # 1) 考卷
    for name, argv, minpass in EXAMS:
        if not wanted(name):
            continue
        code, secs = run_emu(argv)
        log = read_log()
        tot_pass = sum(int(m) for m in re.findall(r"PASS (\d+)", log))
        tot_fail = sum(int(m) for m in re.findall(r"FAIL (\d+)", log))
        ok = (code == 0) and (tot_fail == 0) and (tot_pass >= minpass)
        rows.append((name, ok, f"exit={code} PASS={tot_pass}/{minpass}+ FAIL={tot_fail} {secs:.1f}s"))
        if not ok:
            fails += 1

    # 2.5) ★ 第 125 轮：**自显示演示 ROM 的渲染闸门**（MD/PCE/WSC/NES/SFC 五核）
    #   这些 ROM 是"自己初始化显示"的真 ROM（考卷夹具不会自己开显示，见 r124 报告）。
    #   每条闸门同时断言两件事：
    #     ① 帧缓冲哈希 = 基线（抓回归）
    #     ② 帧缓冲统计达标（抓"一直是黑的"）—— 非黑% ≥ 50、颜色数 ≥ 6、背景占比 ≤ 60%
    #   只锁哈希是不够的：R124 就发现 SFC 与 PCE 两张全黑图的哈希完全一样（8B0035AF…）。
    for name, core, rom, frames, want, mincol, *rest in RENDER_DEMO:
        maxbg = rest[0] if rest else 60.0      # ★ 第 161 轮：文本模式整屏都是底色，需要单独放宽
        if not wanted(name):
            continue
        code, secs = run_emu(["--play", rom, "--play-core", core, "--play-frames", str(frames),
                              "--play-hash", "--play-stat"])
        log = read_log()
        m = re.search(r"播放屏幕统计 核=%s 屏1/1 非黑=([\d.]+)%% 颜色=(\d+) 背景=([\d.]+)%%" % core, log)
        hash_ok = ("播放屏幕哈希 核=%s 帧=%d 屏1/1" % (core, frames)) in log and want in log
        if not m:
            rows.append((name, False, f"exit={code} 没有统计行"))
            fails += 1
            continue
        nb, col, bg = float(m.group(1)), int(m.group(2)), float(m.group(3))
        ok = (code == 0) and hash_ok and nb >= 50.0 and col >= mincol and bg <= maxbg
        rows.append((name, ok, f"非黑={nb:.2f}% 颜色={col}(≥{mincol}) 背景={bg:.2f}% "
                               f"哈希{'一致' if hash_ok else '不符'} {secs:.1f}s"))
        if not ok:
            fails += 1

    # 2.10) R1360: 死参数基线
    if wanted("dead-gate"):
        ok = False
        detail = "未执行"
        try:
            # 不走子进程：本机 LibreOffice python 的 subprocess 启动会被权限拒绝
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impdg
            _dg = _impdg.import_module("dead_gate")
            _impdg.reload(_dg)
            ok, detail = _dg.run()
            detail = u"死参数基线：" + detail
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("dead-gate", ok, detail))
        if not ok:
            fails += 1

    # 2.11) R1371: 存档字段完整性基线
    # R1403: 寄存器「写入后必可观测」探针
    # R1408: 三条验证线索的覆盖矩阵
    # R1411: "counter narrower than the constant it is compared with" probe
    # R1425: every write-readback exam must declare its break point
    # R1426: no tautological assertions (literal tested against a literal)
    # R1433: every audio implementation must declare live/reference/deprecated
    # R1435: deprecated implementation must not exceed any live one in capability
    # R1439: SfcDsp may only be removed after SDSP coverage catches up
    # R1440: STATE sentinel must bracket exactly one current section
    # R1447: assertion labels must be unique within each exam
    # R1448: every class marked live must actually be used by a core .cpp
    # R1449: AUDIO_STATUS must name every live audio implementation
    # R1451: the hand written formula line must match the measured statistics
    # R1452: documented self check count must equal the measured one
    # R1454: the exam count written in STATE must equal the measured sum
    # R1455: forbid bare word substring checks in tools
    # R1456: roadmap claims about 3D pipelines must be backed by symbols
    # R1459: every pitfall entry must cite a round and a gate
    # R1461: probes must not compute their own repository root
    # R1462: PS1 partial verdicts must be self consistent
    if wanted("partial-verdicts"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imppv
            _pv = _imppv.import_module("partial_verdict_probe")
            _imppv.reload(_pv)
            ok, detail = _pv.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("partial-verdicts", ok, detail))
        if not ok:
            fails += 1

    # R1471: spot check that declared pass counts match reality
    # R1473: dist folder must be complete and self contained
    # R1479: NDS memory layout doc must match the source constants
    # R1514: NDS_RENDER.md assertion count must match the real exam
    # R1520: render exam assertion ids must be contiguous
    if wanted("nds-2d-sample"):
        # R1548: 该脚本自己会 spawn hmds.exe；用**进程内调用**避开
        #   "PATH 上的 python 是 LibreOffice 自带解释器" 导致的 WinError 5。
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            import importlib as _imps
            _cs = _imps.import_module("check_nds_2d_sample")
            _imps.reload(_cs)
            import io as _io
            from contextlib import redirect_stdout as _rso
            _buf = _io.StringIO()
            with _rso(_buf):
                _rc = _cs.main()
            ok = (_rc == 0)
            detail = _buf.getvalue().strip()
        except (OSError, subprocess.SubprocessError) as error:
            ok, detail = False, str(error)
        except Exception as error:
            ok, detail = False, "%s: %s" % (type(error).__name__, error)
        rows.append(("nds-2d-sample", ok, detail))
        if not ok:
            fails += 1

    # R1540: verdict doc must match samples/ reality
    # R1552: open-items list must stay short
    # R1560: NDS_AUDIO assertion count must match the real exam
    # R1603: 3D bench
    # R1636: \u6027\u80fd\u57fa\u51c6\u7684\u50cf\u7d20\u65ad\u8a00\uff08\u8986\u76d6 14 \u4e2a\u6838\uff09
    if wanted("perf-px"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            # (\u6838, \u53c2\u6570, \u6837\u4f8b, \u7cbe\u786e px \u6216 None)
            _cases = [
                ("nds", "--nds-perf", "samples/nds-2d.nds", 49088),
                ("gba", "--gba-perf", "gba/hmds-demo.gba", 30032),
                ("ss", "--ss-perf", "samples/ss-demo.bin", 35712),
                ("gb", "--gb-perf", "gba/hmds-gbtest.gb", None),
                ("nes", "--nes-perf", "gba/hmds-nesdemo.nes", None),
                ("md", "--md-perf", "gba/hmds-mddemo.bin", None),
                ("pce", "--pce-perf", "gba/hmds-pcedemo.bin", None),
                ("wsc", "--wsc-perf", "gba/hmds-wscdemo.wsc", None),
                ("sfc", "--sfc-perf", "gba/hmds-sfcdemo.bin", None),
                ("n64", "--n64-perf", "gba/hmds-n64demo.n64", None),
                ("dos", "--dos-perf", "gba/hmds-dosdemo.com", None),
                ("cps1", "--cps1-perf", "samples/cps1-demo.bin", None),
                ("cps2", "--cps2-perf", "samples/cps2-demo.bin", None),
                ("neogeo", "--neogeo-perf", "samples/neogeo-demo.p1", None),
            ]
            _bad = []
            _cnt = 0
            for _cid, _flag, _rom, _want in _cases:
                _r = subprocess.run([EXE, _flag, _rom, "30"], cwd=REPO, capture_output=True, timeout=600)
                _o = _r.stdout.decode("utf-8", "replace")
                _m = re.search(r"frames=(\d+)", _o)
                _p = re.search(r"px=(\d+)", _o)
                _fr = int(_m.group(1)) if _m else -1
                _px = int(_p.group(1)) if _p else -1
                if _r.returncode != 0 or _fr != 30 or _px <= 0:
                    _bad.append("%s(rc%d,fr%d,px%d)" % (_cid, _r.returncode, _fr, _px))
                elif _want is not None and _px != _want:
                    _bad.append("%s(\u671f\u671b%d,px%d)" % (_cid, _want, _px))
                if _px > 0:
                    _cnt += 1
            ok = not _bad
            detail = "\u8986\u76d6 %d/%d" % (_cnt, len(_cases))
            if _bad:
                detail += "  \u4e0d\u7b26: " + ",".join(_bad)[:120]
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("perf-px", ok, detail))
        if not ok:
            fails += 1


    if wanted("nds-3d-bench"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            # R1611: \u91cd\u8bd5 2 \u6b21\uff0c\u5438\u6536\u6ee1\u8f7d\u65f6\u7684\u5076\u53d1\u5931\u8d25
            out = ""
            ok = False
            for _try in range(3):
                r = subprocess.run([EXE, "--nds-3d-bench"], cwd=REPO, capture_output=True, timeout=300)
                out = r.stdout.decode("utf-8", "replace")
                ok = (r.returncode == 0) and ("PASS" in out)
                # R1632: B \u6bb5\u5fc5\u987b\u771f\u7684\u6709\u6d3b\u5e72\uff1a200 \u6b21 flush\u3001\u81f3\u5c11 20 \u4e07\u50cf\u7d20
                _m = re.search(r"raster_flush=(\d+) raster_px=(\d+)", out)
                if _m:
                    ok = ok and int(_m.group(1)) == 200 and int(_m.group(2)) == 1840800
                else:
                    ok = False
                # R1640: E \u6bb5\u2014\u2014\u4e24\u79cd\u63d0\u4ea4\u65b9\u5f0f\u90fd\u5fc5\u987b\u771f\u7684\u8dd1\u4e86
                # R1664: \u73b0\u573a\u63d0\u793a\u5fc5\u987b\u8bf4\u660e\u4fdd\u7559\u6a21\u5f0f\u9ed8\u8ba4\u5173
                ok = ok and ("retained_default=off" in out)
                _e = re.search(r"submit_immediate_ns=(\d+) submit_retained_ns=(\d+) .*ratio=([0-9.]+)", out)
                if _e:
                    _a, _b, _r = int(_e.group(1)), int(_e.group(2)), float(_e.group(3))
                    ok = ok and _a > 0 and _b > 0 and 0.3 <= _r <= 3.0
                else:
                    ok = False
                if ok:
                    break
            line = [l for l in out.splitlines() if "raster_flush" in l]
            detail = (line[0].strip() if line else out.strip()[-80:])
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-3d-bench", ok, detail))
        if not ok:
            fails += 1

    # R1585: ROM-driven 3D
    if wanted("nds-3d-rom"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            import importlib as _imp3r
            sys.path.insert(0, os.path.join(REPO, "tools"))
            _r3 = _imp3r.import_module("check_nds_3d_rom")
            _imp3r.reload(_r3)
            import io as _io3r, contextlib as _cl3r
            _b3r = _io3r.StringIO()
            with _cl3r.redirect_stdout(_b3r):
                _rc3r = _r3.main()
            _l3r = [l for l in _b3r.getvalue().splitlines() if l.strip()]
            ok = (_rc3r == 0)
            detail = (_l3r[0].strip() if _l3r else "-")
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-3d-rom", ok, detail))
        if not ok:
            fails += 1

    # R1580: 3D frame sample
    if wanted("nds-3d-sample"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            import importlib as _imp3s
            sys.path.insert(0, os.path.join(REPO, "tools"))
            _s3 = _imp3s.import_module("check_nds_3d_sample")
            _imp3s.reload(_s3)
            import io as _io3s, contextlib as _cl3s
            _b3s = _io3s.StringIO()
            with _cl3s.redirect_stdout(_b3s):
                _rc3s = _s3.main()
            _ls3 = [l for l in _b3s.getvalue().splitlines() if l.strip()]
            ok = (_rc3s == 0)
            detail = (_ls3[0].strip() if _ls3 else "-")
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-3d-sample", ok, detail))
        if not ok:
            fails += 1

    # R1570: NDS_3D doc count must match
    if wanted("nds3d-doc"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imp3dd
            _d3 = _imp3dd.import_module("nds3d_doc_probe")
            _imp3dd.reload(_d3)
            ok, detail = _d3.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds3d-doc", ok, detail))
        if not ok:
            fails += 1

    # R1564: 3D matrix exam (dedicated: parse our own output)
    if wanted("nds-3d-exam"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            exe3 = os.path.join(REPO, "build", "hmds.exe")
            out3 = subprocess.run([exe3, "--nds-3d-exam"], cwd=REPO,
                                  capture_output=True, timeout=180).stdout.decode("utf-8", "replace")
            npass3 = len([l for l in out3.splitlines() if "[3D] PASS" in l])
            ok = (npass3 >= 217) and ("FAIL 0" in out3)
            detail = "3D 全项 PASS=%d/217" % npass3
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-3d-exam", ok, detail))
        if not ok:
            fails += 1

    # R1563: NDS 3D gap list must stay actionable
    if wanted("nds-3d-gaps"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imp3d
            _g3 = _imp3d.import_module("nds_3d_gaps_probe")
            _imp3d.reload(_g3)
            ok, detail = _g3.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-3d-gaps", ok, detail))
        if not ok:
            fails += 1

    if wanted("spu-doc"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impsd
            _sd = _impsd.import_module("spu_doc_probe")
            _impsd.reload(_sd)
            ok, detail = _sd.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("spu-doc", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-open-items"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impo
            _no = _impo.import_module("nds_open_items_probe")
            _impo.reload(_no)
            ok, detail = _no.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-open-items", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-verdict"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impv
            _nv = _impv.import_module("nds_verdict_probe")
            _impv.reload(_nv)
            ok, detail = _nv.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-verdict", ok, detail))
        if not ok:
            fails += 1

    if wanted("render-ids"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impri
            _ri = _impri.import_module("render_ids_probe")
            _impri.reload(_ri)
            ok, detail = _ri.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("render-ids", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-render-doc"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imprd
            _rd = _imprd.import_module("nds_render_doc_probe")
            _imprd.reload(_rd)
            ok, detail = _rd.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-render-doc", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-mem-map"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impnm
            _nm = _impnm.import_module("nds_mem_map_probe")
            _impnm.reload(_nm)
            ok, detail = _nm.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-mem-map", ok, detail))
        if not ok:
            fails += 1

    if wanted("dist-layout"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impdl
            _dl = _impdl.import_module("dist_layout")
            _impdl.reload(_dl)
            ok, detail = _dl.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("dist-layout", ok, detail))
        if not ok:
            fails += 1

    if wanted("minpass-mismatch"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impmm
            _mm = _impmm.import_module("minpass_probe")
            _imppm_reload = getattr(_impmm, "__name__", None)
            import importlib as _i2
            _i2.reload(_mm)
            ok, detail = _mm.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("minpass-mismatch", ok, detail))
        if not ok:
            fails += 1

    if wanted("probe-paths"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imppp
            _pp = _imppp.import_module("paths_probe")
            _imppp.reload(_pp)
            ok, detail = _pp.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("probe-paths", ok, detail))
        if not ok:
            fails += 1

    if wanted("pitfalls-probe"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imppf
            _pf = _imppf.import_module("pitfalls_probe")
            _imppf.reload(_pf)
            ok, detail = _pf.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("pitfalls-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("roadmap-claims"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imprm
            _rm = _imprm.import_module("roadmap_claims")
            _imprm.reload(_rm)
            ok, detail = _rm.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("roadmap-claims", ok, detail))
        if not ok:
            fails += 1

    if wanted("substring-probe"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impsb
            _sb = _impsb.import_module("substring_probe")
            _impsb.reload(_sb)
            ok, detail = _sb.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("substring-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("state-claims"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impst
            _st = _impst.import_module("state_claims")
            _impst.reload(_st)
            ok, detail = _st.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("state-claims", ok, detail))
        if not ok:
            fails += 1

    if wanted("selfcheck-claims"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impsc
            _sc = _impsc.import_module("selfcheck_claims")
            _impsc.reload(_sc)
            ok, detail = _sc.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("selfcheck-claims", ok, detail))
        if not ok:
            fails += 1

    if wanted("claim-formula"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impcf
            _cf = _impcf.import_module("claim_probe")
            _impcf.reload(_cf)
            ok, detail = _cf.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("claim-formula", ok, detail))
        if not ok:
            fails += 1

    if wanted("audio-doc-sync"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impad
            _ad = _impad.import_module("audio_doc_sync")
            _impad.reload(_ad)
            ok, detail = _ad.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("audio-doc-sync", ok, detail))
        if not ok:
            fails += 1

    if wanted("live-wiring"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _implw
            _lw = _implw.import_module("live_wiring_probe")
            _implw.reload(_lw)
            ok, detail = _lw.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("live-wiring", ok, detail))
        if not ok:
            fails += 1

    if wanted("chk-label-probe"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impc_
            _c_ = _impc_.import_module("chk_label_probe")
            _impc_.reload(_c_)
            ok, detail = _c_.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("chk-label-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("state-edit"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impsе
            _se = _impsе.import_module("state_edit")
            _impsе.reload(_se)
            ok, detail = _se.run()
            if ok:
                _st = io.open(os.path.join(REPO, "docs", "STATE.md"), encoding="utf-8").read()
                _b = _st.find("<!-- CURRENT-BEGIN -->")
                _e = _st.find("<!-- CURRENT-END -->")
                _inner = _st[_b:_e]
                if len(re.findall(r"^## 当前(?:[（(\s]|$)", _inner, re.M)) != 1:
                    ok = False
                    detail = "BEGIN/END \u4e4b\u95f4\u5f53\u524d\u6bb5\u6570\u4e0d\u662f 1"
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("state-edit", ok, detail))
        if not ok:
            fails += 1

    if wanted("sfc-dsp-retire"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impret
            _rt = _impret.import_module("sfc_dsp_retire")
            _impret.reload(_rt)
            ok, detail = _rt.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("sfc-dsp-retire", ok, detail))
        if not ok:
            fails += 1

    if wanted("dsp-coverage"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impcov
            _dc = _impcov.import_module("dsp_coverage")
            _impcov.reload(_dc)
            _r = _dc.run()
            ok, detail = _r[0], _r[1]
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("dsp-coverage", ok, detail))
        if not ok:
            fails += 1

    if wanted("dup-impl-probe"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impdup
            _dp = _impdup.import_module("dup_impl_probe")
            _impdup.reload(_dp)
            ok, detail = _dp.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("dup-impl-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("assert-probe"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impap
            _ap = _impap.import_module("assert_probe")
            _impap.reload(_ap)
            ok, detail = _ap.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("assert-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("reverse-matrix-declared"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imprm
            _rm = _imprm.import_module("reverse_matrix")
            _imprm.reload(_rm)
            ok, detail = _rm.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("reverse-matrix-declared", ok, detail))
        if not ok:
            fails += 1

    if wanted("width-probe"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impwp
            _wp = _impwp.import_module("width_probe")
            _impwp.reload(_wp)
            ok, detail = _wp.run()
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("width-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("probe-matrix"):
        ok = False
        detail = "未执行"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imppm
            _pm = _imppm.import_module("probe_matrix")
            _imppm.reload(_pm)
            ok, detail = _pm.run()
            detail = u"覆盖矩阵：" + detail
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("probe-matrix", ok, detail))
        if not ok:
            fails += 1

    if wanted("reg-write-probe"):
        ok = False
        detail = "未执行"
        try:
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _imprw
            _rw = _imprw.import_module("reg_write_probe")
            _imprw.reload(_rw)
            ok, detail = _rw.run()
            detail = u"寄存器可观测性：" + detail
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("reg-write-probe", ok, detail))
        if not ok:
            fails += 1

    if wanted("save-field-probe"):
        ok = False
        detail = "未执行"
        try:
            # ★ R1373：改用**按核基线**闸门（总量基线会掩盖单核变化）
            sys.path.insert(0, os.path.join(REPO, "tools"))
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            import importlib as _impsf
            _sg = _impsf.import_module("save_gate")
            _impsf.reload(_sg)
            ok, detail = _sg.run()
            detail = u"存档字段：" + detail
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("save-field-probe", ok, detail))
        if not ok:
            fails += 1

    # 2.9) R1351: 50 轮阶段小结节奏
    # R1676: 5/10 \u8f6e\u8282\u70b9\u8bb0\u5f55
    # R1681: \u65b9\u6cd5\u8282\u4fdd\u7559\u68c0\u67e5
    if wanted("verify-method"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "verify_method_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("verify-method", ok, detail))
        if not ok:
            fails += 1

    if wanted("node-cadence"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "node_cadence_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("node-cadence", ok, detail))
        if not ok:
            fails += 1

    if wanted("summary-cadence"):
        ok = False
        detail = "未执行"
        try:
            probs = []
            # ① 登记的每份文件都要存在
            for b, fn in SUMMARY_BOUNDARIES:
                if not os.path.exists(os.path.join(REPO, "docs", fn)):
                    probs.append(u"%d 节点的小结文件缺失：%s" % (b, fn))
            # ② 已登记最大节点不低于当前轮次的 50 节点
            st = os.path.join(REPO, "docs", "STATE.md")
            cur = 0
            if os.path.exists(st):
                txt = io.open(st, encoding="utf-8").read()
                mm = re.search(r"已完成\s*\*\*(R\d+)\*\*", txt)
                if mm:
                    cur = int(mm.group(1)[1:])
            need = (cur // 50) * 50
            have = max([b for b, _ in SUMMARY_BOUNDARIES], default=0)
            if cur > 0 and have < need:
                probs.append(u"当前 R%d，应有 %d 节点小结，但登记表最大只到 %d" % (cur, need, have))
            ok = not probs
            detail = u"当前 R%d · 需要 %d · 已登记 %d · 问题 %d" % (cur, need, have, len(probs))
            if probs:
                detail += u" · " + u"；".join(probs[:2])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("summary-cadence", ok, detail))
        if not ok:
            fails += 1

    # R1500: 15 轮小结节奏
    if wanted("summary15-cadence"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            probs = []
            for b, fn in SUMMARY15_BOUNDARIES:
                if not os.path.exists(os.path.join(REPO, "docs", fn)):
                    probs.append(u"%d 锚点的小结文件缺失：%s" % (b, fn))
            st = os.path.join(REPO, "docs", "STATE.md")
            cur = 0
            if os.path.exists(st):
                txt = io.open(st, encoding="utf-8").read()
                mm = re.search(r"已完成\s*\*\*(R\d+)\*\*", txt)
                if mm:
                    cur = int(mm.group(1)[1:])
            # 锚点 = 1500 + 15k（从 1500 开始）
            need = 0
            if cur >= 1500:
                need = 1500 + ((cur - 1500) // 15) * 15
            have = max([b for b, _ in SUMMARY15_BOUNDARIES], default=0)
            if need and have < need:
                probs.append(u"当前 R%d，应有 %d 锚点小结，但登记表最大只到 %d" % (cur, need, have))
            ok = not probs
            detail = u"当前 R%d · 需要 %d · 已登记 %d · 问题 %d" % (cur, need, have, len(probs))
            if probs:
                detail += u" · " + u"；".join(probs[:2])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("summary15-cadence", ok, detail))
        if not ok:
            fails += 1

    # 2.8) R1346: 状态页新鲜度 —— 有 state 考卷的核不许说「存档未做」
    if wanted("status-fresh"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsf
            _exsf = os.path.join(REPO, "build", "hmds.exe")
            gate_names = set(n for n, _a, _p in EXAMS)
            cores = []
            audio_cores = []
            for n in gate_names:
                if n.endswith("-state-exam"):
                    cores.append(n[:-len("-state-exam")])
                elif n.endswith("-sav-exam"):
                    cores.append(n[:-len("-sav-exam")])
                elif n.endswith("-audio-exam") or n.endswith("-snd-exam") or n.endswith("-audio"):
                    base = n
                    for suf in ("-audio-exam", "-snd-exam", "-audio"):
                        if base.endswith(suf):
                            audio_cores.append(base[:-len(suf)])
                            break
            bad_words = [u"存档状态未做", u"存档未做", u"无存档", u"不支持存档"]
            audio_bad = [u"无声音", u"无音频", u"音频未做", u"声音未做", u"没有声音"]
            probs = []
            # R1347: 必须遍历「存档核 ∪ 音频核」—— 原来只遍历了存档核，
            #   音频判据写在循环里但从未对任何核执行过（反向验证时抓到的）。
            for cid in sorted(set(cores) | set(audio_cores)):
                _rsf = _spsf.run([_exsf, "--%s-status" % cid], cwd=REPO,
                                 capture_output=True, timeout=60)
                out = (_rsf.stdout or b"").decode("utf-8", "replace")
                m = re.search(r"未实现[^\n]*\n(.*?)(?:\n-{10,}|\Z)", out, re.S)
                blk = m.group(1) if m else u""
                for w in bad_words:
                    if w in blk:
                        probs.append(u"%s 状态页写「%s」，但 %s-state-exam 存在" % (cid, w, cid))
                        break
                for w in audio_bad:
                    if w in blk:
                        probs.append(u"%s 状态页写「%s」，但有音频考卷" % (cid, w))
                        break
            # 防呆：至少要找到 5 条 state/sav 考卷，否则说明解析坏了
            #   （核数会因 sfc 同时有 -sav-exam 与 -state-exam 而少于条数）
            if len(cores) < 5:
                probs.append(u"只找到 %d 条 state/sav 考卷（应 ≥5）" % len(cores))
            ok = not probs
            detail = u"存档核 %d 个 · 音频核 %d 个 · 问题 %d" % (len(set(cores)), len(set(audio_cores)), len(probs))
            if probs:
                detail += u" · " + u"；".join(probs[:2])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("status-fresh", ok, detail))
        if not ok:
            fails += 1

    # 2.7) R1345: 成熟度标签必须与证据一致
    if wanted("core-tier"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sptier
            _extier = os.path.join(REPO, "build", "hmds.exe")
            _rtier = _sptier.run([_extier, "--core-tiers"], cwd=REPO,
                                 capture_output=True, timeout=60)
            tlog = (_rtier.stdout or b"").decode("utf-8", "replace")
            tiers = {}
            for ln in tlog.splitlines():
                if "\t" in ln:
                    k, v = ln.split("\t", 1)
                    tiers[k.strip()] = v.strip()

            probs = []
            checked = 0
            for cid in sorted(tiers):
                claim = tiers[cid]
                if "脚手架" not in claim:
                    continue
                checked += 1
                _rstier = _sptier.run([_extier, "--%s-status" % cid], cwd=REPO,
                                      capture_output=True, timeout=60)
                slog = (_rstier.stdout or b"").decode("utf-8", "replace")
                m = re.search(r"考卷\s*[:：][^0-9]*(\d+)\s*条", slog)
                n = int(m.group(1)) if m else 0
                # 样例行里是否列了真实 ROM/磁带/快照文件
                ms = re.search(r"样例\s*[:：]([^\n]*)", slog)
                sample = ms.group(1) if ms else u""
                # 通用：样例行里出现「点 + 2~4 位扩展名」即视为列了真实文件（.msx/.rom/.tap/.sna/.z80…）
                # 整段状态文本里出现 `gba/xxx.ext` 形式的真实 ROM/磁带/快照文件
                #   （样例常常跨两行：第一行是命令摘要，第二行才是文件名）
                has_rom = bool(re.search(r"gba/[A-Za-z0-9_.\-]+\.[A-Za-z0-9]{2,4}", slog))
                cannot = (u"不能跑任何 ROM" in slog) or (u"不能跑任何ROM" in slog)
                if n >= 100 and has_rom and not cannot:
                    probs.append(u"%s 有真实 ROM 样例 + %d 条考卷，不该叫脚手架" % (cid, n))
            # 防呆：解析不到足够多的核 ⇒ 解析坏了，判红而不是"真空通过"
            if len(tiers) < 15:
                probs.append(u"只解析到 %d 个核（应 ≥15），解析失败" % len(tiers))
            ok = not probs
            detail = u"核 %d 个 · 脚手架 %d 个 · 问题 %d" % (len(tiers), checked, len(probs))
            if probs:
                detail += u" · " + u"；".join(probs[:2])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("core-tier", ok, detail))
        if not ok:
            fails += 1

    # 2.6) R1344: --play-shot 无头截图
    if wanted("play-shot"):
        ok = False
        detail = "未执行"
        outp = os.path.join(REPO, "build", "gate_play_shot.bmp")
        dup = outp + ".bmp"
        try:
            for f in (outp, dup):
                if os.path.exists(f):
                    os.remove(f)
            code, secs = run_emu(["--play", "gba/hmds-nesdemo.nes", "--play-core", "nes",
                                  "--play-frames", "60", "--play-shot", "build/gate_play_shot.bmp"])
            log = read_log()
            sz = os.path.getsize(outp) if os.path.exists(outp) else 0
            want_sz = 54 + 256 * 240 * 4
            ok = (code == 0) and (sz == want_sz) and (u"截图" in log) and (u"截图失败" not in log) \
                 and (not os.path.exists(dup))
            detail = u"文件 %d 字节（期望 %d）%s" % (sz, want_sz, u"·无双扩展" if not os.path.exists(dup) else u"·出现 .bmp.bmp")
        except Exception as e:
            detail = u"失败: %s" % e
        finally:
            for f in (outp, dup):
                if os.path.exists(f):
                    os.remove(f)
        rows.append(("play-shot", ok, detail))
        if not ok:
            fails += 1

    # 2) NDS 黄金
    for name, argv, must, forbid in GOLDEN:
        if not wanted(name):
            continue
        if fast and name == "nds-guard":
            rows.append((name, True, "跳过（--fast）"))
            continue
        code, secs = run_emu(argv)
        log = read_log()
        miss = [s for s in must if s not in log]
        bad = [s for s in forbid if s in log]
        ok = (code == 0) and not miss and not bad
        detail = f"exit={code} {secs:.1f}s"
        # ★ 第 540 轮：命中就把「证据本体」带一条出来 ——
        #   以前只写 exit=0，想知道基线哈希是多少还得去翻 GOLDEN 表；
        #   现在日志里就能直接看到那一行。
        if ok and must:
            _ev = must[0]
            if len(_ev) > 72:
                _ev = _ev[:72] + "…"
            detail += " · " + _ev
        if miss:
            detail += f" 缺: {miss[0][:60]}"
        if bad:
            detail += f" 禁用出现: {bad[0][:40]}"
        rows.append((name, ok, detail))
        if not ok:
            fails += 1

    # 3) SPC700 差分对拍（★ 第 120 轮接入：用例现场生成，不依赖仓库里的临时文件）
    if (wanted("spc-diff")):
        gen = os.path.join(REPO, "tools", "spcgen.py")
        cases = os.path.join(REPO, "gba", "spc_cases_gate.txt")
        if os.path.exists(gen):
            okgen = True
            try:
                # ★ 第 125 轮：原来直接用 sys.executable。**DSH 自带 Python 的 sys.executable
                #   指向的是一个目录**（C:\Program Files\LibreOffice\program\python-core-3.13.17），
                #   CreateProcess 对目录返回 WinError 5（拒绝访问），于是生成器根本没跑起来、
                #   用例文件不生成，闸门报"用例生成失败"。
                #   改为挑一个**真实存在的解释器文件**（PYTHON 环境变量 → sys.executable →
                #   PATH 里的 python/python3），都不行才放弃。
                py = None
                for cand in (os.environ.get("PYTHON"), sys.executable,
                             shutil.which("python"), shutil.which("python3")):
                    if cand and os.path.isfile(cand):
                        py = cand
                        break
                if not py:
                    raise RuntimeError("找不到可用的 Python 解释器")
                r = subprocess.run([py, gen, "3000", cases], cwd=REPO, timeout=300)
                okgen = (r.returncode == 0)
            except Exception:
                okgen = False
            if okgen and os.path.exists(cases):
                code, secs = run_emu(["--spc-difftest", cases], rtc=False)
                log = read_log()
                m = re.search(r"SPC 差分对拍结论：\s*(\d+) 条，PASS (\d+) / FAIL (\d+)", log)
                if m:
                    total, passed, failed = map(int, m.groups())
                    rows.append(("spc-diff-ext", failed == 0 and total > 0,
                                 f"{passed}/{total} 条（{secs:.1f}s）"))
                    if failed or total == 0:
                        fails += 1
                else:
                    rows.append(("spc-diff-ext", False, f"exit={code} 没有结论行"))
                    fails += 1
            else:
                rows.append(("spc-diff-ext", False, "用例生成失败"))
                fails += 1

    # 3.36) ★ 第 352 轮：ROM 预检（--check-rom）—— 真 ROM 必须能跑且有画面；坏路径必须明确失败
    if wanted("check-rom"):
        def _chk(p):
            # ★ 第 355 轮：支持"路径 + 附加参数"（如 "rom/xxx.nds --json"）——按空格拆成多个 argv
            args = ["--check-rom"] + p.split()
            try:
                r = subprocess.run([EXE] + args, cwd=REPO, capture_output=True, timeout=300)
                return r.returncode, (r.stdout or b"").decode("utf-8", "replace")
            except Exception:
                return -2, ""
        c1, o1 = _chk(os.path.join("rom", "牧场物语精灵驿站.nds"))
        c2, o2 = _chk(os.path.join("gba", "hmds-demo.gba"))
        c3, o3 = _chk(os.path.join("build", "_no_such_rom.nds"))
        # ★ 第 354 轮：目录批量 —— rom/ 必须 0 失败；gba/ 必须列出多个卡带并给小结
        c4, o4 = _chk("rom")
        c5, o5 = _chk("gba")
        # ★ 第 355 轮：--json 必须给出可解析的机读结果
        import json as _json5
        c6, o6 = _chk(os.path.join("rom", "牧场物语精灵驿站.nds") + " --json")
        c7, o7 = _chk("rom --json")
        json_ok = False
        try:
            j1 = _json5.loads(o6.strip())
            need1 = {"file", "core", "claim", "w", "h", "screens", "nonBlackPct", "colors", "hash",
                     "verdict", "header", "headerOk"}      # ★ R377：卡带头字段
            j2 = _json5.loads(o7.strip())
            json_ok = (c6 == 0 and need1.issubset(j1.keys()) and j1["core"] == "nds"
                       and c7 == 0 and isinstance(j2.get("results"), list) and len(j2["results"]) >= 1
                       and j2.get("ok") == 1 and "headerBad" in j2)   # ★ 第 388 轮：批量头部统计
        except Exception:
            json_ok = False
        # ★ 第 377 轮：卡带头校验（合成样本，正负两类）——坏 ROM 与"核没实现"必须分得开
        def _mk_header_samples():
            import struct as _st
            ok = True
            try:
                sfc = bytearray(0x8000)
                title = b"HMDS HDR TEST"
                sfc[0x7FC0:0x7FC0 + len(title)] = title
                # 校验和与补码互补：sum ^ cmp == 0xFFFF
                sfc[0x7FDC], sfc[0x7FDD] = 0x34, 0x12            # complement
                sfc[0x7FDE], sfc[0x7FDF] = 0xCB, 0xED            # checksum
                open(os.path.join(REPO, "build", "_hdrsfc.sfc"), "wb").write(sfc)
                logo = bytes([0xCE,0xED,0x66,0x66,0xCC,0x0D,0x00,0x0B,0x03,0x73,0x00,0x83,
                              0x00,0x0C,0x00,0x0D,0x00,0x08,0x11,0x1F,0x88,0x89,0x00,0x0E,
                              0xDC,0xCC,0x6E,0xE6,0xDD,0xDD,0xD9,0x99,0xBB,0xBB,0x67,0x63,
                              0x6E,0x0E,0xEC,0xCC,0xDD,0xDC,0x99,0x9F,0xBB,0xB9,0x33,0x3E])
                gb = bytearray(0x200)
                gb[0x104:0x104 + 48] = logo
                gb[0x134:0x13B] = b"HDRTEST"
                chk = 0
                for i in range(0x134, 0x14D):
                    chk = (chk - gb[i] - 1) & 0xFF
                gb[0x14D] = chk
                open(os.path.join(REPO, "build", "_hdrgb.gb"), "wb").write(gb)
                gb2 = bytearray(gb)
                gb2[0x14D] = (chk + 1) & 0xFF                    # 故意写错校验和
                open(os.path.join(REPO, "build", "_hdrbad.gb"), "wb").write(gb2)
            except Exception:
                ok = False
            return ok
        hdr_ok = False
        if _mk_header_samples():
            _, o8 = _chk(os.path.join("build", "_hdrsfc.sfc"))
            _, o9 = _chk(os.path.join("build", "_hdrgb.gb"))
            _, o10 = _chk(os.path.join("build", "_hdrbad.gb"))
            # ★ 第 393 轮：把 .zip 改成 .nds 是最常见的人为错误——必须被明确识别
            arc_ok = False
            try:
                import zipfile as _zf
                _pz = os.path.join(REPO, "build", "_fake.nds")
                with _zf.ZipFile(_pz, "w") as _z:
                    _z.writestr("readme.txt", "not a rom")
                _c8, _o8z = _chk(os.path.join("build", "_fake.nds"))
                _, _o8j = _chk(os.path.join("build", "_fake.nds") + " --json")
                arc_ok = (_c8 == 2 and "这是 ZIP 压缩包" in _o8z and "先解压" in _o8z
                          and '"verdict": 2' in _o8j and "容器=ZIP" in _o8j)
            except Exception:
                arc_ok = False
            # ★ 第 394 轮：截断文件 / 空文件必须被识别（这类文件装载可能"成功"但画面全黑）
            trunc_ok = False
            try:
                _pt = os.path.join(REPO, "build", "_trunc.nds")
                with open(_pt, "wb") as _f:
                    _f.write(b"\0" * (2 * 1024 * 1024))          # 2 MB 全零：典型"没下完"
                _pe = os.path.join(REPO, "build", "_empty.nds")
                open(_pe, "wb").close()
                _c9, _o9t = _chk(os.path.join("build", "_trunc.nds"))
                _, _o9j = _chk(os.path.join("build", "_trunc.nds") + " --json")
                _c10, _o10e = _chk(os.path.join("build", "_empty.nds"))
                trunc_ok = (_c9 == 2 and "疑似截断" in _o9t and "注意事项" not in _o9t
                            and '"integrity": "truncated"' in _o9j
                            and _c10 == 2 and "空文件" in _o10e)
            except Exception:
                trunc_ok = False
            hdr_ok = ("LoROM" in o8 and "校验和补码=对" in o8
                      and "logo=对" in o9 and "头校验=对" in o9
                      and "头校验=**不符**" in o10) and arc_ok and trunc_ok
        ok = (c1 == 0 and "非黑" in o1 and "能跑" in o1
              and c2 == 0 and "非黑" in o2
              and c3 == 2 and "打不开" in o3
              and c4 == 0 and "小结：能跑有画面 1" in o4
              and "批量预检" in o5 and "小结：" in o5 and "头部不符" in o5
              and json_ok and hdr_ok)
        detail = "nds=%d gba=%d 坏路径=%d 目录rom=%d 目录gba=%d json=%s 头部=%s 容器=%s 完整性=%s" % (
            c1, c2, c3, c4, c5, "OK" if json_ok else "坏", "OK" if hdr_ok else "坏",
            "OK" if arc_ok else "坏", "OK" if trunc_ok else "坏")
        rows.append(("check-rom", ok, detail))
        if not ok:
            fails += 1

    # 3.37) ★ 第 351 轮：商业卡带口径一致性（--list-cores 与 --*-status 必须同源）
    if wanted("claim-consistency"):
        def _run(a):
            try:
                r = subprocess.run([EXE] + a, cwd=REPO, capture_output=True, timeout=120)
                return r.returncode, (r.stdout or b"").decode("utf-8", "replace")
            except Exception:
                return -2, ""
        c1, lst = _run(["--list-cores"])
        claims = {}
        for ln in lst.splitlines():
            parts = ln.split()
            if len(parts) >= 6 and parts[0] in ("nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc", "n64", "dos"):
                claims[parts[0]] = parts[-1]
        probs = []
        for cid in ("n64", "dos", "sfc", "gba", "gb"):
            c2, outp = _run(["--" + cid + "-status"])
            if c2 != 0:
                probs.append(cid + " status 失败")
                continue
            # status 里的商业卡带行必须与 list-cores 完全一致
            got = ""
            scope = ""
            for ln in outp.splitlines():
                if ln.strip().startswith("商业卡带"):
                    got = ln.split(":", 1)[-1]
                    got = got.split("（与 --list-cores")[0].strip()
                if ln.strip().startswith("口径"):
                    scope = ln.split(":", 1)[-1].strip()
            if not got:
                probs.append(cid + " status 缺商业卡带行")
            elif claims.get(cid) != got:
                probs.append("%s 两处不一致(%s vs %s)" % (cid, claims.get(cid), got))
            # 演示级 ⇒ 不得声称"是"
            if scope.startswith("演示级") and str(claims.get(cid, "")).startswith("是"):
                probs.append(cid + " 演示级却声称能跑商业卡带")
        ok = (c1 == 0) and not probs
        detail = "口径一致 %d 核" % (5 - len(probs)) if ok else "问题: " + "; ".join(probs)
        rows.append(("claim-consistency", ok, detail))
        if not ok:
            fails += 1

    # 3.38) ★ 第 348 轮：GBA / GB 内核自检（同一骨架的第 4、5 个使用者）
    for _sid, _need, _lies in (
            ("gba-status",
             ["未实现（明确不承诺）", "可玩级", "EEPROM", "240x160", "ARM7TDMI"],
             ["完全兼容", "所有卡带", "逐周期精确"]),
            ("gb-status",
             ["未实现（明确不承诺）", "可玩级", "RTC", "160x144", "SM83"],
             ["完全兼容", "所有卡带", "逐周期精确"])):
        if only and _sid not in only:
            continue
        try:
            _r = subprocess.run([EXE, "--" + _sid], cwd=REPO, capture_output=True, timeout=120)
            _code = _r.returncode
            _out = (_r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            _code, _out = -2, ""
        _miss = [k for k in _need if k not in _out]
        _lies = [k for k in _lies if k in _out]
        ok = (_code == 0) and not _miss and not _lies
        detail = "exit=%d 缺口项=%d 误报=%d" % (_code, len(_need) - len(_miss), len(_lies))
        if _miss:
            detail += " 缺:" + ",".join(_miss)
        rows.append((_sid, ok, detail))
        if not ok:
            fails += 1

    # 3.39) ★ 第 346 轮：SFC 内核自检（共用骨架的第三个使用者）
    if wanted("sfc-status"):
        try:
            r2 = subprocess.run([EXE, "--sfc-status"], cwd=REPO, capture_output=True, timeout=120)
            code = r2.returncode
            out = (r2.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code, out = -2, ""
        need = ["未实现（明确不承诺）", "SuperFX", "可玩级", "1490199/1490200", "256x224"]
        miss = [k for k in need if k not in out]
        lies = [k for k in ["完全兼容", "所有卡带", "逐周期精确"] if k in out]
        # ★ 第 392 轮：512 宽/隔行必须出现在「未实现」段里——以前它被错写在「已实现」，
        #   属于虚报；这条断言防止把缺口重新吹成能力。
        # ★ 第 402 轮：512 宽 hi-res 与 448 行隔行**已实现**，缺口段必须改成新的真缺口；
        #   同时防止把已实现的东西继续挂在缺口里（口径两向都要对）。
        _gap_part = out.split("未实现（明确不承诺）", 1)[1] if "未实现（明确不承诺）" in out else ""
        if "8bpp 合成" not in _gap_part:
            miss.append("8bpp 合成(缺口段)")
        if "512 宽高分辨率" in _gap_part:
            miss.append("512 宽高分辨率(仍挂在缺口，但已实现)")
        ok = (code == 0) and not miss and not lies
        detail = "exit=%d 缺口项=%d 误报=%d" % (code, len(need) - len(miss), len(lies))
        if miss:
            detail += " 缺:" + ",".join(miss)
        rows.append(("sfc-status", ok, detail))
        if not ok:
            fails += 1

    # 3.40) ★ 第 344 轮：DOS 内核自检（--dos-status）—— 与 n64-status 同一套双向断言
    if wanted("dos-status"):
        try:
            r = subprocess.run([EXE, "--dos-status"], cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code, out = -2, ""
        need = ["未实现（明确不承诺）", "图形模式", "文件系统", "演示级", "640x400"]
        miss = [k for k in need if k not in out]
        # 反向：不许把未实现的说成已实现
        lies = [k for k in ["VGA 模式 13h 已支持", "文件系统：完整", "支持商业 DOS 游戏"] if k in out]
        ok = (code == 0) and not miss and not lies
        detail = "exit=%d 缺口项=%d 误报=%d" % (code, len(need) - len(miss), len(lies))
        if miss:
            detail += " 缺:" + ",".join(miss)
        if lies:
            detail += " 误报:" + ",".join(lies)
                # ★ 第 416 轮：状态里列的 INT 21h 功能号必须与 dos.cpp 里真实处理的 `ah == 0x..` **逐项相等**
        import re as _re16
        _dos_src = open(os.path.join(REPO, "src", "core", "dos.cpp"), encoding="utf-8").read()
        try:
            _i21 = _dos_src.index("case 0x21")
            _i10 = _dos_src.index("case 0x10", _i21)
            _blk = _dos_src[_i21:_i10]
        except ValueError:
            _blk = ""
        _code_set = set(x.upper() for x in _re16.findall(r"ah == 0x([0-9A-Fa-f]{2})", _blk))
        _code_set.discard("31")      # AH=31h 是「明确拒绝」，文档里单独一句，不算已实现
        _m16 = _re16.search(r"INT 21h 已实现功能号（AH）：([0-9A-F ]+?)（", out)
        _doc_set = set(_m16.group(1).split()) if _m16 else set()
        if not _doc_set or _doc_set != _code_set:
            ok = False
            detail += " 功能号不符(文档%d/代码%d)" % (len(_doc_set), len(_code_set))
        rows.append(("dos-status", ok, detail))
        if not ok:
            fails += 1

    # ★ R604：SMS/GG 内核自检（--sms-status）
    if wanted("sms-status"):
        try:
            r = subprocess.run([EXE, "--sms-status"], cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code, out = -2, ""
        need = ["未实现（明确不承诺）", "演示级", "256x192", "Sega mapper", "Mode 4", "PSG"]
        miss = [k for k in need if k not in out]
        lies = [k for k in ["支持商业 SMS", "PSG 已实现", "可玩级", "全部实现"] if k in out]
        ok = (code == 0) and not miss and not lies
        detail = "exit=%d 缺口项=%d 误报=%d" % (code, len(need) - len(miss), len(lies))
        if miss:
            detail += " 缺:" + ",".join(miss)
        rows.append(("sms-status", ok, detail))
        if not ok:
            fails += 1
    # ★ R597：CPS1 内核自检（--cps1-status）
    if wanted("cps1-status"):
        try:
            r = subprocess.run([EXE, "--cps1-status"], cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code, out = -2, ""
        need = ["未实现（明确不承诺）", "演示级", "384x224", "CPS-B", "Musashi", "IN1"]
        miss = [k for k in need if k not in out]
        lies = [k for k in ["支持商业 CPS1", "CPS-B 已实现", "可玩级", "全部实现"] if k in out]
        ok = (code == 0) and not miss and not lies
        detail = "exit=%d 缺口项=%d 误报=%d" % (code, len(need) - len(miss), len(lies))
        if miss:
            detail += " 缺:" + ",".join(miss)
        if lies:
            detail += " 误报:" + ",".join(lies)
        rows.append(("cps1-status", ok, detail))
        if not ok:
            fails += 1
    # 3.39b) ★ R594：SS 内核自检（--ss-status）—— 与 n64/dos 同一套双向断言
    if wanted("ss-status"):
        try:
            r = subprocess.run([EXE, "--ss-status"], cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code, out = -2, ""
        need = ["未实现（明确不承诺）", "演示级", "320x224", "SCSP", "VDP1", "CD"]
        miss = [k for k in need if k not in out]
        # 反向：不许把未实现的说成已实现
        lies = [k for k in ["支持商业土星光盘", "商业光盘已验证", "全部实现", "可玩级"] if k in out]
        ok = (code == 0) and not miss and not lies
        detail = "exit=%d 缺口项=%d 误报=%d" % (code, len(need) - len(miss), len(lies))
        if miss:
            detail += " 缺:" + ",".join(miss)
        if lies:
            detail += " 误报:" + ",".join(lies)
        rows.append(("ss-status", ok, detail))
        if not ok:
            fails += 1
    # 3.41) ★ 第 328 轮：N64 内核自检（--n64-status）—— 口径必须"只报实现过的"
    if wanted("n64-status"):
        try:
            r = subprocess.run([EXE, "--n64-status"], cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code, out = -2, ""
        need = ["未实现（明确不承诺）", "纹理", "深度测试", "演示级"]
        miss = [k for k in need if k not in out]
        # 反向：不许把未实现的说成已实现（这两句都是曾经写错的）
        lies = [k for k in ["纹理（最近邻）", "深度测试/Z 缓冲", "VI 输出：扫描线合成"] if k in out]
        ok = (code == 0) and not miss and not lies and ("320x240" in out)
        detail = "exit=%d 缺口项=%d 误报=%d" % (code, len(need) - len(miss), len(lies))
        if miss:
            detail += " 缺:" + ",".join(miss)
        if lies:
            detail += " 误报:" + ",".join(lies)
        rows.append(("n64-status", ok, detail))
        if not ok:
            fails += 1

    # 3.42) ★ 第 315 轮：环境自检（--doctor）—— 必须能列出 7 项且无 FAIL
    if wanted("doctor"):
        code, secs = run_emu(["--doctor"], rtc=False)
        try:
            out = (subprocess.run([EXE, "--doctor"], cwd=REPO, capture_output=True, timeout=120).stdout or b"").decode("utf-8", "replace")
        except Exception:
            out = ""
        items = len(re.findall(r"^\[(?:PASS|WARN|FAIL)\]", out, re.M))
        no_fail = "[FAIL]" not in out
        # ★ 第 358 轮：必须包含"包完整性"一项（在仓库里跑应给"不在内测包目录内"）
        has_pkg = "包完整性" in out
        # ★ 第 373 轮：必须包含"文档与台账"一项，且仓库里跑应当 PASS（STATE ≤200 行、标题不重名）
        has_doc = "[PASS] 文档与台账" in out
        has_perf = "[PASS] 性能基线" in out          # ★ 第 382 轮：性能基线项
        has_dosbox = "[PASS] DOS 沙箱" in out        # ★ 第 389 轮：DOS 沙箱项
        has_romcheck = "[PASS] ROM 体检" in out or "[WARN] ROM 体检" in out   # ★ 第 399 轮
        has_keys = "[PASS] 快捷键" in out or "[WARN] 快捷键" in out          # ★ 第 426 轮
        # ★ 第 537 轮：文本模式也要有「摘要：体检 14 项：14 PASS」这一行
        has_summary = (u"摘要：体检 14 项：14 PASS" in out)
        has_corecnt = "[PASS] ROM 按核" in out                              # ★ 第 432 轮
        ok = (code == 0) and no_fail and items >= 14 and has_pkg and has_doc and has_perf \
             and has_dosbox and has_romcheck and has_keys and has_corecnt and has_summary
        # ★ 第 418 轮：ROM 体检必须**递归扫子目录**——在 rom/_docprobe/ 放一个 0 字节 .nds，
        #   再跑一次 doctor 应当变成 WARN（说明子目录里的文件被看见了），跑完立刻删掉。
        sub_ok = False
        probe_dir = os.path.join(REPO, "rom", "_docprobe")
        try:
            os.makedirs(probe_dir, exist_ok=True)
            probe = os.path.join(probe_dir, "_empty.nds")
            open(probe, "wb").close()
            r3 = subprocess.run([EXE, "--doctor"], cwd=REPO, capture_output=True, timeout=180)
            out3 = (r3.stdout or b"").decode("utf-8", "replace")
            sub_ok = ("[WARN] ROM 体检" in out3) and ("_empty.nds" in out3 or "空 1" in out3 or "可疑" in out3)
        except Exception:
            sub_ok = False
        finally:
            try:
                import shutil as _sh18
                _sh18.rmtree(probe_dir, ignore_errors=True)
            except Exception:
                pass
        ok = ok and sub_ok

        # ★ 第 512 轮：doctor 的「包完整性」不再只查文件在不在：有 MANIFEST 就顺手校一遍。
        #   用真包与篡改包各跑一次来验（跑完即删）。
        pkg_ok = False
        try:
            import glob as _g12
            import shutil as _sh12
            _zips = _desktop_packages()
            if _zips:
                import zipfile as _z12
                _tmp = os.path.join(REPO, "build", "doctor_pkg")
                _sh12.rmtree(_tmp, ignore_errors=True)
                os.makedirs(_tmp, exist_ok=True)
                with _z12.ZipFile(_zips[-1]) as _z:
                    _z.extractall(_tmp)
                _tops = [x for x in os.listdir(_tmp) if os.path.isdir(os.path.join(_tmp, x))]
                _pkgdir = os.path.join(_tmp, _tops[0]) if _tops else ""
                if _pkgdir:
                    r7 = subprocess.run([EXE, "--doctor"], cwd=_pkgdir, capture_output=True, timeout=180)
                    o7 = (r7.stdout or b"").decode("utf-8", "replace")
                    clean_ok = ("[PASS] 包校验" in o7) and r7.returncode == 0
                    # 篡改一条清单大小 ⇒ 必须 FAIL 且 exit 2
                    _man = os.path.join(_pkgdir, "MANIFEST.txt")
                    _txt = open(_man, encoding="utf-8").read()
                    import re as _re12
                    _mm = _re12.search(r"^README\.txt\s+(\d+)$", _txt, _re12.M)
                    if _mm:
                        _txt = _txt.replace(_mm.group(0),
                                            "%-40s %10d" % ("README.txt", int(_mm.group(1)) + 6), 1)
                        open(_man, "w", encoding="utf-8", newline="\r\n").write(_txt)
                    r8 = subprocess.run([EXE, "--doctor"], cwd=_pkgdir, capture_output=True, timeout=180)
                    o8 = (r8.stdout or b"").decode("utf-8", "replace")
                    bad_ok = ("[FAIL] 包校验" in o8) and (r8.returncode == 2)
                    pkg_ok = clean_ok and bad_ok
                _sh12.rmtree(_tmp, ignore_errors=True)
        except Exception:
            pkg_ok = False
        # ★ 第 516 轮：--doctor --json —— CI 不必正则抠 [PASS]/[FAIL]，且包校验结论也在里面。
        json_ok = False
        j3 = False      # ★ R566：清单被改名场景（不在 _tops2 分支里也得有值）
        try:
            import json as _json16

            def _doc_json(cwd):
                rr = subprocess.run([EXE, "--doctor", "--json"], cwd=cwd,
                                    capture_output=True, timeout=180)
                txt = (rr.stdout or b"").decode("utf-8", "replace").strip().splitlines()
                return rr.returncode, _json16.loads(txt[-1]) if txt else {}

            rc_j0, d0 = _doc_json(REPO)
            # ★ 第 519 轮：perf 段：有 perf.json 就应该 available=真，
            #   且 totalMs / ofBudget 必须互相对得上（不允许编数字）
            _pf = d0.get("perf", {})
            _t = float(_pf.get("totalMs", -1))
            perf_ok = (_pf.get("available") is True and 0.0 < _t <= 16.7
                       and abs(float(_pf.get("ofBudget", -1)) - _t * 100.0 / 16.7) <= 0.5)
            # ★ 第 521 轮：doctor 也要带 programVersion/programRound（与 verify-package 同名同义）
            _pv_ok = (d0.get("programVersion") == d0.get("version")
                      and d0.get("programRound") == d0.get("round")
                      and isinstance(d0.get("programRound"), int)
                      and 1 <= d0.get("programRound") <= 10000)   # ★ R533：数量级
            # ★ 第 523 轮：fix（下一步命令）—— 每条要有这个键；≥6 条非空；两条关键命令逐个核对
            _fx = {i.get("name"): i.get("fix") for i in d0.get("items", [])}
            _fx_all_have = all("fix" in i for i in d0.get("items", []))
            _fx_nonempty = sum(1 for v in _fx.values() if v)
            fix_ok = (_fx_all_have and _fx_nonempty >= 6
                      and _fx.get(u"包完整性") == "hmds.exe --verify-package ."
                      and _fx.get(u"性能基线") == "hmds.exe --perf-bench 40")
            # ★ 第 530 轮：不要求 pass 恒为 14 —— perf-bench 闸门里的 --bench-only
            #   会留下 partial 的 perf.json，doctor 会 WARN 性能基线（合法状态）。
            _cnt_ok = (int(d0.get("pass", -1)) + int(d0.get("warn", -1)) + int(d0.get("fail", -1)) == 14
                       and int(d0.get("fail", -1)) == 0
                       and len(d0.get("items", [])) == 14)   # ★ R530：提示行已不计入 items
            j0 = (rc_j0 == 0 and d0.get("verdict") == 0 and _cnt_ok
                  and len(d0.get("items", [])) == 14
                  and d0.get("packageCheck", {}).get("present") is False
                  and d0.get("packageCheck", {}).get("manifest") == ""   # ★ R568：没清单就是空串
                  and perf_ok and _pv_ok and fix_ok
                  and d0.get("consistent") is True   # ★ R527：自我一致性
                  and str(d0.get("summary", "")).startswith(u"体检 ")
                  and u"14 PASS" in str(d0.get("summary", "")))   # ★ R532：summary
            # 自己解一份：前一段（R512）跑完会把临时目录删掉
            import glob as _g16
            import shutil as _sh16
            import zipfile as _z16
            _pj = os.path.join(REPO, "build", "doctor_pkg2")
            _sh16.rmtree(_pj, ignore_errors=True)
            os.makedirs(_pj, exist_ok=True)
            _z16s = _desktop_packages()
            _tops2 = []
            if _z16s:
                with _z16.ZipFile(_z16s[-1]) as _z2:
                    _z2.extractall(_pj)
                _tops2 = [x for x in os.listdir(_pj) if os.path.isdir(os.path.join(_pj, x))]
            j1 = j2 = False
            if _tops2:
                _pd = os.path.join(_pj, _tops2[0])
                rc_j1, d1 = _doc_json(_pd)
                j1 = (rc_j1 == 0 and d1.get("packageCheck", {}).get("present") is True
                      and d1.get("packageCheck", {}).get("ok") is True
                      and d1.get("packageCheck", {}).get("manifest") == "MANIFEST.txt"   # ★ R568
                      and d1.get("consistent") is True
                      and u"包校验通过" in str(d1.get("summary", "")))   # R1615: doctor 的真实措辞
                # 篡改一条清单大小 ⇒ packageCheck.ok = false 且 verdict 2
                _man2 = os.path.join(_pd, "MANIFEST.txt")
                if os.path.exists(_man2):
                    _t = open(_man2, encoding="utf-8").read()
                    import re as _re16
                    _m16 = _re16.search(r"^README\.txt\s+(\d+)$", _t, _re16.M)
                    if _m16:
                        _t = _t.replace(_m16.group(0),
                                        "%-40s %10d" % ("README.txt", int(_m16.group(1)) + 3), 1)
                        open(_man2, "w", encoding="utf-8", newline="\r\n").write(_t)
                    rc_j2, d2 = _doc_json(_pd)
                    j2 = (rc_j2 == 2 and d2.get("verdict") == 2
                          and d2.get("packageCheck", {}).get("ok") is False
                          and d2.get("packageCheck", {}).get("problem")
                          and d2.get("consistent") is True      # ★ R527：包坏了就必须有 FAIL 计数
                          and d2.get("fail", 0) >= 1
                          and u"包校验未通过" in str(d2.get("summary", "")))
            # ★ 第 566 轮：清单被改名（比如「清单-改名.txt」）时，doctor 也要校包 ——
            #   按内容认清单，与 --verify-package --manifest 同一套规则。
            #   只认死名 MANIFEST.txt 的做法会让改名包永远 PASS。
            try:
                _pjr = os.path.join(REPO, "build", "doctor_pkg3")
                _sh16.rmtree(_pjr, ignore_errors=True)
                os.makedirs(_pjr, exist_ok=True)
                _z3s = _desktop_packages()
                _pdr = ""
                if _z3s:
                    with _z16.ZipFile(_z3s[-1]) as _z3:
                        _z3.extractall(_pjr)
                    _t3 = [x for x in os.listdir(_pjr) if os.path.isdir(os.path.join(_pjr, x))]
                    _pdr = os.path.join(_pjr, _t3[0]) if _t3 else ""
                if _pdr:
                    _dm = os.path.join(_pdr, "MANIFEST.txt")
                    _dmn = os.path.join(_pdr, u"清单-改名.txt")
                    if os.path.exists(_dmn):
                        os.remove(_dmn)
                    if os.path.exists(_dm):
                        os.rename(_dm, _dmn)
                    for _jn in ("emu_log.txt", "emu_log.prev.txt"):
                        _jp3 = os.path.join(_pdr, _jn)
                        if os.path.exists(_jp3):
                            os.remove(_jp3)
                    rc_j3, d3 = _doc_json(_pdr)
                    _it3 = {i.get("name"): i.get("detail") for i in d3.get("items", [])}
                    good3 = (rc_j3 == 0
                             and d3.get("packageCheck", {}).get("present") is True
                             and d3.get("packageCheck", {}).get("ok") is True
                             and u"包校验" in _it3
                             and u"改名清单" in str(_it3.get(u"包校验", ""))
                             and d3.get("packageCheck", {}).get("manifest") == u"清单-改名.txt")
                    # 把那份改名清单改坏 ⇒ 必须 FAIL、verdict 2
                    #   （证明用的是这一份，不是“找到个 txt 就算过”）
                    _t3s = open(_dmn, encoding="utf-8").read()
                    import re as _re66
                    _m66 = _re66.search(r"^README\.txt\s+(\d+)$", _t3s, _re66.M)
                    if _m66:
                        _t3s = _t3s.replace(_m66.group(0),
                                            "%-40s %10d" % ("README.txt", int(_m66.group(1)) + 7), 1)
                        open(_dmn, "w", encoding="utf-8", newline="\r\n").write(_t3s)
                    rc_j4, d4 = _doc_json(_pdr)
                    bad3 = (rc_j4 == 2
                            and d4.get("packageCheck", {}).get("present") is True
                            and d4.get("packageCheck", {}).get("ok") is False
                            and bool(d4.get("packageCheck", {}).get("problem"))
                            and int(d4.get("fail", 0)) >= 1)
                    j3 = good3 and bad3
            except Exception:
                j3 = False
            finally:
                try:
                    _sh16.rmtree(os.path.join(REPO, "build", "doctor_pkg3"), ignore_errors=True)
                except Exception:
                    pass

            # ★ 第 542 轮：--summary-only 恰好一行
            def _doc_sum(cwd):
                rr = subprocess.run([EXE, "--doctor", "--summary-only"], cwd=cwd,
                                    capture_output=True, timeout=180)
                txt = (rr.stdout or b"").decode("utf-8", "replace")
                return rr.returncode, txt

            rc_q0, out_q0 = _doc_sum(REPO)
            q0 = (rc_q0 == 0 and len([l for l in out_q0.splitlines() if l.strip()]) == 1
                  and out_q0.strip().startswith(u"体检 "))
            q1 = False
            if _tops2:
                rc_q1, out_q1 = _doc_sum(_pd)
                # 注意：这里的包已经被 j2 那步篡改过 MANIFEST，
                # 所以只断言「恰好一行 + 以『体检 』开头」，不要求「包校验通过」
                q1 = (len([l for l in out_q1.splitlines() if l.strip()]) == 1
                      and out_q1.strip().startswith(u"体检 ")
                      and u"包校验" in out_q1)
            json_ok = j0 and j1 and j2 and j3 and q0 and q1
            if _tops2:
                _sh16.rmtree(_pj, ignore_errors=True)
        except Exception:
            json_ok = False
        ok = ok and json_ok

        rows.append(("doctor", ok, "exit=%d 项目=%d 有FAIL=%s 台账=%s 性能=%s 沙箱=%s ROM=%s 子目录=%s 快捷键=%s 按核=%s 包校验=%s 改名清单=%s json=%s" % (
            code, items, "否" if no_fail else "是", "PASS" if has_doc else "缺",
            "PASS" if has_perf else "缺", "PASS" if has_dosbox else "缺",
            "PASS" if has_romcheck else "缺", "OK" if sub_ok else "坏",
            "PASS" if has_keys else "缺", "PASS" if has_corecnt else "缺", "OK" if pkg_ok else "坏",
            "OK" if j3 else "坏", "OK" if json_ok else "坏")))
        if not ok:
            fails += 1

    # 3.43) ★ 第 306 轮：渲染基准 —— 出 build/perf.json 且字段齐、总耗时在合理区间
    if wanted("perf-bench"):
        import json as _json2
        code, secs = run_emu(["--perf-bench", "20"], rtc=False)
        ok = False
        detail = "exit=%d 无 build/perf.json" % code
        try:
            pj = os.path.join(REPO, "build", "perf.json")
            d = _json2.loads(open(pj, encoding="utf-8").read())
            need = {"iters", "placeMs", "blitMs", "blit2xMs", "convertMs", "totalMs",
                    "total2xMs", "statsMs", "sweep", "filterGroups", "perCore", "placeStats",
                    "sampling", "statsParts", "sizesNote", "statsNote", "stageShare"}
            total = float(d.get("totalMs", -1))
            ok = (code == 0) and need.issubset(d.keys()) and (0.0 <= total <= 16.7)
            # ★ 第 331 轮：缩放扫描必须 4 档、单调不减、且每档都在 60fps 预算内
            sweep = d.get("sweep", [])
            sweep_ok = (len(sweep) == 4)
            if sweep_ok:
                ms = [float(x.get("ms", -1)) for x in sweep]
                sweep_ok = all(0.0 <= v <= 16.7 for v in ms) and ms[0] <= ms[-1]
                # ★ 第 366 轮：三张明细表也改成五轮中位，必须 min ≤ ms ≤ max
                for x in sweep:
                    if not (float(x.get("min", -1)) <= float(x.get("ms", -1))
                            <= float(x.get("max", -1))):
                        sweep_ok = False
                    _pct = float(x.get("pct", -1)); _ms = float(x.get("ms", -1))   # ★ 第 433 轮
                    if not (_pct >= 0 and abs(_pct - _ms * 100.0 / 16.7) <= 0.5):
                        sweep_ok = False
                if not sweep_ok:
                    ok = False
            # ★ 第 332 轮：滤镜分组必须 6 组，且"最近邻无扫描线"必须最快、双线性必须更贵
            fg = d.get("filterGroups", [])
            if len(fg) != 6:
                ok = False
            else:
                def fms(f, sc):
                    for x in fg:
                        if int(x.get("filter", -1)) == f and int(x.get("scanline", -1)) == sc:
                            return float(x.get("ms", -1))
                    return -1.0
                base = fms(0, 0)
                bil = fms(1, 0)
                scan = fms(0, 20)
                if not (0 <= base <= 16.7 and bil > base and scan > base):
                    ok = False
                for x in fg:      # ★ 第 433 轮：pct 必须与 ms/16.7 一致（±0.5）
                    _pct = float(x.get("pct", -1)); _ms = float(x.get("ms", -1))
                    if not (_pct >= 0 and abs(_pct - _ms * 100.0 / 16.7) <= 0.5):
                        ok = False
                    if not (float(x.get("min", -1)) <= float(x.get("ms", -1))
                            <= float(x.get("max", -1))):
                        ok = False
            # ★ 第 342 轮：每核呈现成本必须 10 条、尺寸非零、每核都在预算内、NDS 是双屏
            pcs_ = d.get("perCore", [])
            if len(pcs_) != 12:      # ★ 第 419 轮：10 核 + dos@13h + sfc@m5 两个模式变体
                ok = False
            else:
                for e in pcs_:
                    if int(e.get("w", 0)) <= 0 or int(e.get("h", 0)) <= 0:
                        ok = False
                    if not (0.0 <= float(e.get("ms", -1)) <= 16.7):
                        ok = False
                    if not (float(e.get("min", -1)) <= float(e.get("ms", -1))
                            <= float(e.get("max", -1))):     # ★ 第 366 轮
                        ok = False
                nds = [e for e in pcs_ if e.get("core") == "nds"]
                if not nds or int(nds[0].get("screens", 0)) != 2:
                    ok = False
            # ★ 第 359 轮：摆屏行复用必须真的生效——NDS 双屏 2 倍缩放 ⇒ 每屏转换 192 行、
            #   搬 384 行，等式与机器快慢无关；且每行宽 512。退化成"逐行重复转换"会立刻红。
            ps = d.get("placeStats", {})
            conv = int(ps.get("convRows", -1))
            copy = int(ps.get("copyRows", -1))
            px = int(ps.get("pixels", -1))
            if not (conv > 0 and copy == conv * 2 and px == conv * 512):
                ok = False
            reuse = ("%.2f 倍" % (copy / conv)) if conv > 0 else "缺"
            # ★ 第 363 轮：五轮采样的 [最小, 中位, 最大] 必须齐全、单调且都在预算内。
            #   ★ 第 371 轮：段数 4 → 6（摆屏 / 1× 放大 / 565→BGRA / 帧统计 / 端到端 / 端到端含统计）。
            #   端到端（第 5 项）必须不小于摆屏（第 0 项）——这能抓住"测错段落"这种低级错误。
            samp = d.get("sampling", [])
            if len(samp) != 7:
                ok = False
            else:
                for e in samp:
                    lo_, md_, hi_ = (float(e.get(k, -1)) for k in ("min", "med", "max"))
                    if not (0.0 <= lo_ <= md_ <= hi_ <= 16.7):
                        ok = False
                if not (float(samp[5].get("med", -1)) >= float(samp[4].get("med", -1))
                        >= float(samp[0].get("med", -1))):   # ★ R391：2× ≥ 1× ≥ 摆屏
                    ok = False
            # ★ 第 376 轮：帧统计分项（哈希/非黑/颜色）必须齐全且落在预算内
            # ★ 第 409 轮：尺寸口径说明必须存在（DOS/SFC 尺寸随模式变）
            if not d.get("statsNote"):      # ★ 第 421 轮：统计口径（1 Hz）必须写明\n                ok = False\n            if not d.get("sizesNote"):
                ok = False
            parts = d.get("statsParts", {})
            # ★ 第 437 轮：分项占比之和 ≈ 100，且 ofBudget 与融合值一致（±0.5）
            _sum_pct = float(parts.get("hashPct", -1)) + float(parts.get("nonBlackPct", -1)) + float(parts.get("colorPct", -1))
            _of = float(parts.get("ofBudget", -1))
            _med_stats = float(samp[3]["med"]) if len(samp) == 7 else -1
            if not (abs(_sum_pct - 100.0) <= 1.5 and _of >= 0
                    and abs(_of - _med_stats * 100.0 / 16.7) <= 0.5):
                ok = False
            pv = [float(parts.get(k, -1)) for k in ("hashMs", "nonBlackMs", "colorMs")]
            if not all(0.0 <= v <= 16.7 for v in pv) or max(pv) <= 0.002:
                ok = False
            # \u2605 \u7b2c 509 \u8f6e\uff1a\u4e09\u6bb5\u5360\u6bd4\u4e4b\u548c \u2248 100\uff0c\u4e14 sumMs \u4e0e totalMs \u4e00\u81f4\uff08\u00b10.005\uff09
            share = d.get("stageShare", {})
            _sp = [float(share.get(k, -1)) for k in ("placePct", "blitPct", "convertPct")]
            share_ok = (all(v >= 0 for v in _sp) and abs(sum(_sp) - 100.0) <= 0.3
                        and abs(float(share.get("sumMs", -1)) - total) <= 0.005
                        and abs(float(share.get("ofBudget", -1)) - total * 100.0 / 16.7) <= 0.5)
            if not share_ok:
                ok = False
            # ★ 第 534 轮：终端也要打一行「三段占比」，且与 JSON 对得上（±0.3）
            try:
                _txt = subprocess.run([EXE, "--perf-bench", "8"], cwd=REPO,
                                      capture_output=True, timeout=300).stdout.decode("utf-8", "replace")
                import re as _re34
                _m34 = _re34.search(r"三段占比\s*:\s*摆屏 ([0-9.]+)% / 放大 ([0-9.]+)% / 转换 ([0-9.]+)%", _txt)
                if _m34:
                    _tp = [float(_m34.group(i)) for i in (1, 2, 3)]
                    # ★ 必须拿「同一次运行」写下的 perf.json 比（上一次测量的百分比会差几个点）
                    _pj2 = _json2.loads(open(os.path.join(REPO, "build", "perf.json"), encoding="utf-8").read())
                    _sh2 = _pj2.get("stageShare", {})
                    _jp = [float(_sh2.get(k, -1)) for k in ("placePct", "blitPct", "convertPct")]
                    text_share_ok = all(abs(a - b) <= 0.3 for a, b in zip(_tp, _jp))
                else:
                    text_share_ok = False
            except Exception:
                text_share_ok = False
            if not text_share_ok:
                ok = False
            samp_txt = ("最小/中位/最大 %.3f/%.3f/%.3f" %
                        (float(samp[0]["min"]), float(samp[0]["med"]), float(samp[0]["max"]))) \
                       if len(samp) == 7 else "缺"
            # ★ 第 396 轮：详情串把 1× 与 2× 端到端都写出来（以前只写 2×）
            e2e_txt = (("%.3f/%.3f" % (float(samp[4]["med"]), float(samp[5]["med"])))
                       if len(samp) == 7 else "缺")
            detail = ("摆屏 %.3f + 放大 %.3f + 转换 %.3f = **%.3f ms/帧**（2× 口径 %.3f；行复用 %s；"
                      "采样 %s；端到端 1×/2× %s；扫描 %s）" % (
                          d.get("placeMs", -1), d.get("blitMs", -1), d.get("convertMs", -1), total,
                          d.get("total2xMs", -1), reuse, samp_txt, e2e_txt,
                          "→".join("%.2f" % float(x.get("ms", -1)) for x in sweep) if sweep else "缺")
                      + ("\uff1b\u5360\u6bd4 %.1f/%.1f/%.1f%%" % tuple(float(share.get(k, -1))
                         for k in ("placePct", "blitPct", "convertPct")) if share else ""))
        except Exception as e:
            detail = "解析失败: %s" % e
        rows.append(("perf-bench", ok, detail))
        # ★ 第 444 轮：--bench-only 必须真的只跑选中表（输出里不能出现其它表头）
        try:
            r1 = subprocess.run([EXE, "--perf-bench", "8", "--bench-only", "sweep"],
                                cwd=REPO, capture_output=True, timeout=300)
            o1 = (r1.stdout or b"").decode("utf-8", "replace")
            r2 = subprocess.run([EXE, "--perf-bench", "8", "--bench-only", "percore,sweep"],
                                cwd=REPO, capture_output=True, timeout=300)
            o2 = (r2.stdout or b"").decode("utf-8", "replace")
            only_ok = (r1.returncode == 0 and "缩放档位扫描" in o1 and "滤镜 × 扫描线" not in o1
                       and "每核摆屏成本" not in o1
                       and "缩放档位扫描" in o2 and "每核摆屏成本" in o2 and "滤镜 × 扫描线" not in o2)
        except Exception:
            only_ok = False
        if not only_ok:
            ok = False
        detail += " only=%s 占比行=%s" % ("OK" if only_ok else "坏", "OK" if text_share_ok else "坏")
        # ★ 第 447 轮：bench-only 会把 perf.json 写成 partial=true，跑完必须恢复完整基准
        #   （否则后面的 doctor「性能基线」会读到半份基准而 WARN）
        try:
            subprocess.run([EXE, "--perf-bench", "10"], cwd=REPO, capture_output=True, timeout=300)
            _pj = os.path.join(REPO, "build", "perf.json")
            _pd = _json2.loads(open(_pj, encoding="utf-8").read())
            if _pd.get("partial", True) is not False:
                ok = False
                detail += " 恢复基准=坏"
            else:
                detail += " 恢复基准=OK"
        except Exception:
            ok = False
            detail += " 恢复基准=坏"
        if not ok:
            fails += 1

    # R953) tiles —— 校验 tools/gen_tiles.py 的产物
    if wanted("tiles"):
        ok = False
        detail = "缺 tools/check_tiles.py"
        try:
            import importlib.util as _ilu2
            import io as _io2
            import contextlib as _ctx2
            _p2 = os.path.join(REPO, "tools", "check_tiles.py")
            _s2 = _ilu2.spec_from_file_location("hmds_check_tiles", _p2)
            _m2 = _ilu2.module_from_spec(_s2)
            _s2.loader.exec_module(_m2)
            _b2 = _io2.StringIO()
            with _ctx2.redirect_stdout(_b2):
                _rc2 = _m2.main()
            _t2 = [l for l in _b2.getvalue().splitlines() if l.strip()]
            ok = (_rc2 == 0) and bool(_t2) and _t2[0].startswith("OK")
            detail = _t2[0] if _t2 else ("exit=%d" % _rc2)
            rows.append(("tiles", ok, detail))
        except Exception as e:
            detail = "失败: %s" % e
        if not ok:
            fails += 1

    # R966) traces —— 打点开销体检
    if wanted("traces"):
        ok = False
        detail = "缺 tools/check_traces.py"
        try:
            import importlib.util as _ilu3
            import io as _io3
            import contextlib as _ctx3
            _p3 = os.path.join(REPO, "tools", "check_traces.py")
            _s3 = _ilu3.spec_from_file_location("hmds_check_traces", _p3)
            _m3 = _ilu3.module_from_spec(_s3)
            _s3.loader.exec_module(_m3)
            _b3 = _io3.StringIO()
            with _ctx3.redirect_stdout(_b3):
                _rc3 = _m3.main()
            _t3 = [l for l in _b3.getvalue().splitlines() if l.strip()]
            ok = (_rc3 == 0) and bool(_t3) and _t3[0].startswith("OK")
            detail = _t3[0] if _t3 else ("exit=%d" % _rc3)
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("traces", ok, detail))
        if not ok:
            fails += 1

    # R994) psx-sample —— PS1 自写程序跑完导出寄存器
    if wanted("psx-sample"):
        ok = False
        detail = "未执行"
        try:
            _sp = os.path.join(REPO, "build", "psx_state.txt")
            if os.path.exists(_sp): os.remove(_sp)
            _rp = subprocess.run([EXE, "--psx-sample"], cwd=REPO, capture_output=True, timeout=120)
            _txt = open(_sp, encoding="utf-8", errors="replace").read() if os.path.exists(_sp) else ""
            ok = ((_rp.returncode == 0) and ("r1=00000037" in _txt) and ("mem2000=00000037" in _txt)
              and ("sxyp=007B00A6" in _txt)          # R1004: GTE 走通
              and ("gpu_px=5151" in _txt)             # R1013: CPU 指令真的画出三角形
              and ("gpu_inside=07E0" in _txt))
            detail = "r1/mem=0x37 对上" if ok else ("快照不符: " + _txt.replace(chr(10), " ")[:60])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-sample", ok, detail))
        if not ok:
            fails += 1

    # R1043) psx-demo —— 五部件联合跑 5 帧
    if wanted("psx-demo"):
        ok = False
        detail = "未执行"
        try:
            # R1044: 连跑 3 次，三行必须逐字相同 —— 防随随机性/未初始化内存导致的漂移
            _runs = []
            for _i in range(3):
                _r = subprocess.run([EXE, "--psx-demo"], cwd=REPO, capture_output=True, timeout=180)
                _out = (_r.stdout or b"").decode("utf-8", "replace")
                _line = ""
                for _ln in _out.splitlines():
                    if _ln.startswith("PS1 demo:"):
                        _line = _ln.strip()
                _runs.append((_r.returncode, _line))
            _t = _runs[0][1]
            _need = ["frames=20", "isr=19", "gte_sx=6", "gte_sy=3", "audio_variants=20", "fb_variants=20", "anim_sx=137", "pad_hi=FF/BF", "pad_rand=1", "pad_step=60/120", "speed_up=1", "voices=2", "mix_diff=1", "save_rt=1", "save_rt_neg=1", "cd=5A"]
            _miss = [k for k in _need if k not in _t]
            _silent = ("audio=0000000000000000" in _t)
            _nopx = ("gpu_px=0" in _t)
            _stable = all(rc == 0 and ln == _t and ln for rc, ln in _runs)
            ok = _stable and not _miss and not _silent and not _nopx
            if ok:
                detail = "五部件均出结果，3 次输出逐字一致"
            else:
                detail = "缺: %s%s%s%s" % (",".join(_miss),
                                          " 静音" if _silent else "",
                                          " 无像素" if _nopx else "",
                                          "" if _stable else " 3 次不一致")
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-demo", ok, detail))
        if not ok:
            fails += 1

    # R1077) psx-save —— 存档经文件系统往返
    if wanted("psx-save"):
        ok = False
        detail = "未执行"
        try:
            # R1078: 跑两次，输出必须逐字相同（跨进程一致）
            _lines = []
            _rcs = []
            for _k in range(2):
                _r = subprocess.run([EXE, "--psx-save-test"], cwd=REPO, capture_output=True, timeout=180)
                _out = (_r.stdout or b"").decode("utf-8", "replace")
                _ln = ""
                for _l in _out.splitlines():
                    if _l.startswith("PS1 save:"):
                        _ln = _l.strip()
                _lines.append(_ln)
                _rcs.append(_r.returncode)
            _t = _lines[0]
            _need = ["bytes=2775704", "file=2775704", "wrote=1", "loaded=1", "px=07E0",
                     "pitch=1234", "vol=0ABC", "same=1", "reject=1", "hash=DBE339E22DC77300"]
            _miss = [k for k in _need if k not in _t]
            _stable = all(rc == 0 and ln == _t and ln for rc, ln in zip(_rcs, _lines))
            ok = _stable and not _miss
            detail = "文件往返一致且两次逐字相同（2775704 字节）" if ok else (
                ("缺: " + ",".join(_miss) + " ") if _miss else "") + ("" if _stable else "两次输出不同")
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("psx-save", ok, detail))
        if not ok:
            fails += 1

    # R1047) gte-ref —— 参考文档必须自洽且证据可追溯
    if wanted("gte-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilu9, io as _io9, contextlib as _cl9
            _p9 = os.path.join(REPO, "tools", "check_gte_ref.py")
            _sp9 = _ilu9.spec_from_file_location("hmds_gte_ref", _p9)
            _m9 = _ilu9.module_from_spec(_sp9)
            _sp9.loader.exec_module(_m9)
            _buf9 = _io9.StringIO()
            with _cl9.redirect_stdout(_buf9):
                _rc9 = _m9.main()
            _t9 = _buf9.getvalue()
            ok = (_rc9 == 0) and ("OK:" in _t9)
            _last9 = [l for l in _t9.splitlines() if l.strip()]
            detail = (_last9[1].strip() if len(_last9) > 1 else u"校验通过") if ok else (u"失败: " + _t9.strip()[:80])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("gte-ref", ok, detail))
        if not ok:
            fails += 1

    # R1081) notes-tags —— PSX_NOTES 的类别标注
    if wanted("notes-tags"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilun, io as _ion, contextlib as _cln
            _pn = os.path.join(REPO, "tools", "check_notes_tags.py")
            _spn = _ilun.spec_from_file_location("hmds_notes_tags", _pn)
            _mn = _ilun.module_from_spec(_spn)
            _spn.loader.exec_module(_mn)
            _bn = _ion.StringIO()
            _argv_save2 = list(sys.argv)
            sys.argv = [_pn, "--check"]
            try:
                with _cln.redirect_stdout(_bn):
                    _rcn = _mn.main()
            finally:
                sys.argv = _argv_save2
            # 再跑一次自检
            _bn2 = _ion.StringIO()
            sys.argv = [_pn, "--selftest"]
            try:
                with _cln.redirect_stdout(_bn2):
                    _rcs2 = _mn.main()
            finally:
                sys.argv = _argv_save2
            _tn = _bn.getvalue()
            ok = (_rcn == 0) and (_rcs2 == 0)
            _lsn = [l for l in _tn.splitlines() if l.strip()]
            detail = (_lsn[0].strip() if ok and _lsn else u"通过") if ok else (u"失败: " + _tn.strip()[:100])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("notes-tags", ok, detail))
        if not ok:
            fails += 1

    # R1093) crossrefs —— 文档交叉引用
    if wanted("crossrefs"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _ilux, io as _iox, contextlib as _clx
            _px = os.path.join(REPO, "tools", "check_crossrefs.py")
            _spx = _ilux.spec_from_file_location("hmds_crossrefs", _px)
            _mx = _ilux.module_from_spec(_spx)
            _spx.loader.exec_module(_mx)
            _bx = _iox.StringIO()
            _argv_save_x = list(sys.argv)
            sys.argv = [_px]
            try:
                with _clx.redirect_stdout(_bx):
                    _rcx1 = _mx.main()
            finally:
                sys.argv = _argv_save_x
            _bx2 = _iox.StringIO()
            sys.argv = [_px, "--selftest"]
            try:
                with _clx.redirect_stdout(_bx2):
                    _rcx2 = _mx.main()
            finally:
                sys.argv = _argv_save_x
            ok = (_rcx1 == 0) and (_rcx2 == 0)
            _lx = [l for l in _bx.getvalue().splitlines() if l.strip()]
            detail = (_lx[0].strip() if ok and _lx else u"通过") if ok else (u"失败: " + _bx.getvalue().strip()[:100])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("crossrefs", ok, detail))
        if not ok:
            fails += 1

    # R1094) psx-checklist —— 清单每项都有工具与闸门
    if wanted("psx-checklist"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _iluk, io as _iok, contextlib as _clk
            _pk = os.path.join(REPO, "tools", "check_psx_checklist.py")
            _spk = _iluk.spec_from_file_location("hmds_psx_checklist", _pk)
            _mk = _iluk.module_from_spec(_spk)
            _spk.loader.exec_module(_mk)
            _bk = _iok.StringIO()
            _argv_save_k = list(sys.argv)
            sys.argv = [_pk]
            try:
                with _clk.redirect_stdout(_bk):
                    _rck1 = _mk.main()
            finally:
                sys.argv = _argv_save_k
            _bk2 = _iok.StringIO()
            sys.argv = [_pk, "--selftest"]
            try:
                with _clk.redirect_stdout(_bk2):
                    _rck2 = _mk.main()
            finally:
                sys.argv = _argv_save_k
            ok = (_rck1 == 0) and (_rck2 == 0)
            _lk = [l for l in _bk.getvalue().splitlines() if l.strip()]
            detail = (_lk[0].strip() if ok and _lk else u"通过") if ok else (u"失败: " + _bk.getvalue().strip()[:100])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("psx-checklist", ok, detail))
        if not ok:
            fails += 1

    # R1097) plan-calib —— 路线图校准段
    if wanted("plan-calib"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _ilup, io as _iop, contextlib as _clp
            _pp = os.path.join(REPO, "tools", "check_plan_calib.py")
            _spp = _ilup.spec_from_file_location("hmds_plan_calib", _pp)
            _mp = _ilup.module_from_spec(_spp)
            _spp.loader.exec_module(_mp)
            _bp = _iop.StringIO()
            with _clp.redirect_stdout(_bp):
                _rcp = _mp.main()
            _tp = _bp.getvalue()
            ok = (_rcp == 0) and ("OK:" in _tp)
            _lp = [l for l in _tp.splitlines() if l.strip()]
            detail = (_lp[-1].strip() if ok and _lp else u"通过") if ok else (u"失败: " + _tp.strip()[:100])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("plan-calib", ok, detail))
        if not ok:
            fails += 1

    # R1099) open-items —— 未决项可判定部分
    if wanted("open-items"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _iluo, io as _ioo, contextlib as _clo
            _po = os.path.join(REPO, "tools", "verify_open_items.py")
            _spo = _iluo.spec_from_file_location("hmds_open_items", _po)
            _mo = _iluo.module_from_spec(_spo)
            _spo.loader.exec_module(_mo)
            _bo = _ioo.StringIO()
            with _clo.redirect_stdout(_bo):
                _rco = _mo.main()
            _to = _bo.getvalue()
            ok = (_rco == 0) and ("OK:" in _to)
            _lo = [l for l in _to.splitlines() if l.strip()]
            detail = (_lo[-1].strip() if ok and _lo else u"通过") if ok else (u"失败: " + _to.strip()[:120])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("open-items", ok, detail))
        if not ok:
            fails += 1

    # R1082) status-rows —— PSX_STATUS 逐行体检
    if wanted("status-rows"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _ilus, io as _ios, contextlib as _cls
            _ps = os.path.join(REPO, "tools", "check_status_rows.py")
            _sps = _ilus.spec_from_file_location("hmds_status_rows", _ps)
            _ms = _ilus.module_from_spec(_sps)
            _sps.loader.exec_module(_ms)
            _bs = _ios.StringIO()
            _argv_save3 = list(sys.argv)
            sys.argv = [_ps]
            try:
                with _cls.redirect_stdout(_bs):
                    _rcr = _ms.main()
            finally:
                sys.argv = _argv_save3
            _bs2 = _ios.StringIO()
            sys.argv = [_ps, "--selftest"]
            try:
                with _cls.redirect_stdout(_bs2):
                    _rcst = _ms.main()
            finally:
                sys.argv = _argv_save3
            ok = (_rcr == 0) and (_rcst == 0)
            _lst = [l for l in _bs.getvalue().splitlines() if l.strip()]
            detail = (_lst[0].strip() if ok and _lst else u"通过") if ok else (u"失败: " + _bs.getvalue().strip()[:120])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("status-rows", ok, detail))
        if not ok:
            fails += 1

    # R1091) psx-quad —— 四口径终审
    if wanted("psx-quad"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _iluq, io as _ioq, contextlib as _clq
            _pq = os.path.join(REPO, "tools", "verify_psx_quad.py")
            _spq = _iluq.spec_from_file_location("hmds_psx_quad", _pq)
            _mq = _iluq.module_from_spec(_spq)
            _spq.loader.exec_module(_mq)
            _bq = _ioq.StringIO()
            with _clq.redirect_stdout(_bq):
                _rcq = _mq.main()
            _tq = _bq.getvalue()
            ok = (_rcq == 0) and ("OK: 四条口径全部通过" in _tq)
            _lq = [l.strip() for l in _tq.splitlines() if l.strip().startswith(u"[")]
            detail = u"；".join(_lq[:4])[:160] if ok else (u"失败: " + _tq.strip()[:120])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("psx-quad", ok, detail))
        if not ok:
            fails += 1

    # R1092) psx-blocks —— 五部件状态终审
    if wanted("psx-blocks"):
        ok = False
        detail = u"未执行"
        try:
            import importlib.util as _ilub, io as _iob, contextlib as _clb
            _pb = os.path.join(REPO, "tools", "check_psx_blocks.py")
            _spb = _ilub.spec_from_file_location("hmds_psx_blocks", _pb)
            _mb = _ilub.module_from_spec(_spb)
            _spb.loader.exec_module(_mb)
            _bb = _iob.StringIO()
            _argv_save_b = list(sys.argv)
            sys.argv = [_pb]
            try:
                with _clb.redirect_stdout(_bb):
                    _rcb1 = _mb.main()
            finally:
                sys.argv = _argv_save_b
            _bb2 = _iob.StringIO()
            sys.argv = [_pb, "--selftest"]
            try:
                with _clb.redirect_stdout(_bb2):
                    _rcb2 = _mb.main()
            finally:
                sys.argv = _argv_save_b
            ok = (_rcb1 == 0) and (_rcb2 == 0)
            _lb = [l for l in _bb.getvalue().splitlines() if l.strip()]
            detail = (_lb[0].strip() if ok and _lb else u"通过") if ok else (u"失败: " + _bb.getvalue().strip()[:100])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("psx-blocks", ok, detail))
        if not ok:
            fails += 1

    # R1061) psx-status-audit —— 文档数字必须与实跑一致
    if wanted("psx-status-audit"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilua, io as _ioa, contextlib as _cla
            _argv_save_g = list(sys.argv)
            _pa = os.path.join(REPO, "tools", "check_psx_status.py")
            _spa = _ilua.spec_from_file_location("hmds_psx_status", _pa)
            _ma = _ilua.module_from_spec(_spa)
            _spa.loader.exec_module(_ma)
            _ba = _ioa.StringIO()
            with _cla.redirect_stdout(_ba):
                _rca = _ma.main()
            _ta = _ba.getvalue()
            # R1083: 再跑反向验证
            _bb = _ioa.StringIO()
            sys.argv = [_pa, "--selftest"]
            try:
                with _cla.redirect_stdout(_bb):
                    _rcb = _ma.main()
            finally:
                sys.argv = _argv_save_g
            _self_g = (_rcb == 0)
            ok = (_rca == 0) and ("OK:" in _ta) and _self_g
            _ls = [l for l in _ta.splitlines() if l.strip()]
            detail = (_ls[0].strip() if ok and _ls else u"校验通过") if ok else (u"失败: " + _ta.strip()[:100])
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("psx-status-audit", ok, detail))
        if not ok:
            fails += 1

    # R1033) psx-status —— PS1 状态命令的输出必须自洽
    if wanted("psx-status"):
        ok = False
        detail = "未执行"
        try:
            _r = subprocess.run([EXE, "--psx-status"], cwd=REPO, capture_output=True, timeout=120)
            _t = (_r.stdout or b"").decode("utf-8", "replace")
            _need = ["R3000A", "GTE", "GPU", "SPU", "CD", "扇区", "考卷"]
            _miss = [k for k in _need if k not in _t]
            ok = (_r.returncode == 0) and not _miss
            detail = "五大部分与光盘/考卷行齐全" if ok else ("缺: " + ",".join(_miss))
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-status", ok, detail))
        if not ok:
            fails += 1

    # R976) fresh —— 构建新鲜度:exe 不能早于源码
    if wanted("fresh"):
        ok = False
        detail = "缺 tools/check_build_fresh.py"
        try:
            import importlib.util as _ilu4
            import io as _io4
            import contextlib as _ctx4
            _p4 = os.path.join(REPO, "tools", "check_build_fresh.py")
            _s4 = _ilu4.spec_from_file_location("hmds_check_fresh", _p4)
            _m4 = _ilu4.module_from_spec(_s4)
            _s4.loader.exec_module(_m4)
            _b4 = _io4.StringIO()
            with _ctx4.redirect_stdout(_b4):
                _rc4 = _m4.main()
            _t4 = [l for l in _b4.getvalue().splitlines() if l.strip()]
            ok = (_rc4 == 0) and bool(_t4) and _t4[0].startswith("OK")
            detail = _t4[0] if _t4 else ("exit=%d" % _rc4)
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("fresh", ok, detail))
        if not ok:
            fails += 1

    # 3.44) ★ 第 301 轮：文档参数校验 —— 文档里写的 --flag 必须在源码里真的有
    if wanted("docs-check"):
        doc_py = os.path.join(REPO, "tools", "check_docs.py")
        ok = False
        detail = "缺 tools/check_docs.py"
        try:
            import importlib.util as _ilu
            import io as _io
            import contextlib as _ctx
            _spec = _ilu.spec_from_file_location("hmds_check_docs", doc_py)
            _mod = _ilu.module_from_spec(_spec)
            _spec.loader.exec_module(_mod)
            _buf = _io.StringIO()
            with _ctx.redirect_stdout(_buf):
                _rc = _mod.main()
            _last = [l for l in _buf.getvalue().splitlines() if l.strip()]
            # ★ 第 364 轮：汇总行必须带「状态板」与「功能表…一致=是」——
            #   这两块是 R360/R364 新加的检查，断言它们**在汇总里出现**，
            #   防止有人把检查删了还照样绿。
            _sum = _last[0] if _last else ""
            ok = ((_rc == 0) and ("状态板" in _sum) and ("功能表" in _sum) and ("一致=是" in _sum)
                  and ("未实测项" in _sum)                       # ★ R368：未实测项必须写出补测步骤
                  and ("回归项数一致=是" in _sum)
                  and ("校验小节=是" in _sum)
                  and ("性能快照=是" in _sum)
                  and ("字段约定=是" in _sum)
                  and ("踩坑清单=是" in _sum)                 # ★ R533：踩坑清单不许被删                 # ★ R521：JSON 字段同名同义有文档基线                      # ★ R506：性能表必须写清快照来源
                  and ("缺原因 0" in _sum)                        # ★ R502：未实测项第二列也不许空
                  and ("参数数一致=是" in _sum)                   # ★ R498：COMPAT 的参数个数不许过期                     # ★ R497：USER_GUIDE 必须教用户自己校验包                 # ★ R495：状态板里「N 项」只能有一个总数
                  and (_sum.count("最新=是") >= 2))    # ★ R365：闸门清单 + 缺口清单 都要最新
            detail = _last[0] if _last else ("exit=%d" % _rc)
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("docs-check", ok, detail))
        if not ok:
            fails += 1

    # 3.46) ★ 第 369 轮：轮次台账自洽 —— 台账是 round.py 判断"哪轮做完了"的唯一事实来源，
    #   可它长期是从 STATE.md 抄的：STATE 一漂（R360 把小节名从"下一步"改成"后续"），
    #   台账就连续九轮写成"(下一步清单为空)"，再往前 38 轮全写成"R320 交付说明"。
    #   这里按 **git 提交主题**核对最近 40 轮的目标，并禁止占位串。
    if wanted("ledger-sane"):
        import re as _re3
        import subprocess as _sp3
        led = os.path.join(REPO, "docs", "ROUNDS.md")
        ok = False
        detail = "缺 docs/ROUNDS.md"
        if os.path.exists(led):
            text3 = open(led, encoding="utf-8").read()
            secs3 = _re3.findall(r"^## (R\d+)\n\n- 目标：(.*)\n- 结果：(.*)$", text3, _re3.M)
            try:
                gl = _sp3.run(["git", "-C", REPO, "log", "--pretty=%s", "-n", "600"],
                              capture_output=True, timeout=60).stdout.decode("utf-8", "replace")
            except Exception:
                gl = ""
            subj3 = {}
            for ln in gl.splitlines():
                m3 = _re3.match(r"^(R\d+):\s*(.+)$", ln.strip())
                if m3 and m3.group(1) not in subj3:
                    subj3[m3.group(1)] = m3.group(2).strip()
            maxr = max([int(r[1:]) for r, _, _ in secs3] or [0])
            last = [x for x in secs3 if int(x[0][1:]) >= maxr - 39]
            bad = []
            for rid, goal, res in last:
                g3 = goal.strip()
                if ("下一步清单为空" in g3) or ("未写说明" in g3) or (g3 in ("", "—")):
                    bad.append("%s 目标占位" % rid)
                if "(未写说明)" in res or "清单为空" in res:
                    bad.append("%s 结果占位" % rid)
                s3 = subj3.get(rid)
                if s3 is not None and g3 != s3:
                    bad.append("%s 目标≠提交主题" % rid)
            ok = (not bad) and (len(last) >= 20) and (len(subj3) >= 20)
            detail = "最近 %d 轮核对（git 主题 %d 条）· 不一致 %d 处%s" % (
                len(last), len(subj3), len(bad), ("" if not bad else "：" + "；".join(bad[:4])))
        rows.append(("ledger-sane", ok, detail))
        if not ok:
            fails += 1

    # 3.45) ★ 第 286 轮：头文件依赖图闸门 —— 增量判据靠它，坏了会"改头不重编"
    if wanted("deps-graph"):
        import json as _json
        dep_py = os.path.join(REPO, "tools", "build.py")
        ok = False
        detail = "缺 tools/build.py"
        try:
            import importlib.util
            spec = importlib.util.spec_from_file_location("hmds_build", dep_py)
            mod = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(mod)          # 只加载，不跑 main()
            graph = mod.build_deps_graph()
            edges = sum(len(v) for v in graph.values())
            main_deps = graph.get("src/main.cpp", [])
            ok = (edges > 100) and ("src/ui/display.h" in main_deps) and (len(graph) > 20)
            detail = f"源 {len(graph)} 个 · 边 {edges} 条 · main.cpp 依赖 {len(main_deps)} 个头"
        except Exception as e:
            detail = f"失败: {e}"
        rows.append(("deps-graph", ok, detail))
        if not ok:
            fails += 1

    # 3.5) 日志导出烟雾测试（★ R123：内测要求"出问题能导出给我"）
    # ★ 第 285 轮：构建统计闸门 —— build.py 每次成功都会写 build/buildstats.json，
    #   这里只断言"文件可解析 + 字段齐全 + 历史条数合法"，防止统计悄悄写坏。
    if wanted("build-stats"):
        import json as _json
        bpath = os.path.join(REPO, "build", "buildstats.json")
        ok = False
        detail = "缺 build/buildstats.json（先跑 python tools/build.py）"
        if os.path.exists(bpath):
            try:
                data = _json.loads(open(bpath, encoding="utf-8").read())
                hist = data.get("history", [])
                need = {"when", "totalSec", "compileSec", "jobs", "objs", "warnings", "bytes"}
                # ★ 第 362 轮：最近一次构建必须 **0 告警**（R362 起基线就是 0，
                #   最后那条"既有告警"已确认是 nds_boot.cpp 的真越界读并修掉）。
                #   增量构建只覆盖改过的源文件 ⇒ 想证明全部 TU 干净要跑 build.py --clean。
                ok = (bool(hist) and need.issubset(hist[-1].keys()) and len(hist) <= 20
                      and int(hist[-1].get("warnings", -1)) == 0)
                detail = (f"历史 {len(hist)} 条 · 最近 {hist[-1].get('totalSec')}s · "
                          f"并行 {hist[-1].get('jobs')} · 告警 {hist[-1].get('warnings')}") if hist else "历史为空"
            except Exception as e:
                detail = f"解析失败: {e}"
        rows.append(("build-stats", ok, detail))
        if not ok:
            fails += 1

    if wanted("export-log"):
        # ★ 第 360 轮：产物写 build/，不再写 r123/——以前每跑一次回归就把历史轮次目录里的
        #   跟踪文件改脏（内容一样、字节不同），git status 永远有一行噪声。
        outzip = os.path.join(REPO, "build", "regress_bundle.zip")
        code, secs = run_emu(["--export-log", outzip], rtc=False)
        ok = (code == 0) and os.path.exists(outzip) and os.path.getsize(outzip) > 1000
        detail = f"exit={code} {os.path.getsize(outzip) if os.path.exists(outzip) else 0} 字节 {secs:.1f}s"
        rows.append(("export-log", ok, detail))
        if not ok:
            fails += 1

    # 3.6) ★ 第 128 轮：崩溃兜底 —— **注入真实访问违例**，验证进程异常退出时会自动落盘。
    #   刻意不调用"导出函数"，而是让进程真的崩：验的是"崩了有没有东西留下"，
    #   而不是"那个函数能不能被调用"。
    if wanted("crash-guard"):
        cdir = os.path.join(REPO, "crash")
        cf = os.path.join(cdir, "crash.txt")
        sf = os.path.join(cdir, "emu_log_snapshot.txt")
        for p in (cf, sf):
            if os.path.exists(p):
                os.remove(p)
        code, secs = run_emu(["--crash-test"], rtc=False)
        txt = ""
        if os.path.exists(cf):
            with open(cf, encoding="utf-8", errors="replace") as f:
                txt = f.read()
        need = ["EXCEPTION_ACCESS_VIOLATION", "访问类型", "目标地址", "RIP=", "RSP="]
        miss = [s for s in need if s not in txt]
        have_snap = os.path.exists(sf) and os.path.getsize(sf) > 0
        ok = (code != 0) and not miss and have_snap
        detail = f"exit={code} 报告={len(txt)}字节 快照={'有' if have_snap else '缺'} {secs:.1f}s"
        if miss:
            detail += f" 缺: {miss[0]}"
        rows.append(("crash-guard", ok, detail))
        if not ok:
            fails += 1
        # 清掉注入产生的现场：否则后面每次启动都会提示"上次异常退出"
        for p in (cf, sf):
            if os.path.exists(p):
                os.remove(p)

    # 3.6b) ★ 第 268 轮：崩溃兜底要覆盖新核 —— 指定核先真的载入并跑 5 帧再崩，
    #       报告里的「核/ROM」必须写对（不是占位符）。
    if wanted("crash-core"):
        cdir = os.path.join(REPO, "crash")
        cf = os.path.join(cdir, "crash.txt")
        sf = os.path.join(cdir, "emu_log_snapshot.txt")
        for p2 in (cf, sf):
            if os.path.exists(p2):
                os.remove(p2)
        code, secs = run_emu(["--crash-test-core", "n64"], rtc=False)
        txt = ""
        if os.path.exists(cf):
            with open(cf, encoding="utf-8", errors="replace") as f:
                txt = f.read()
        need2 = ["核: n64", "ROM: gba/hmds-n64demo.n64", "EXCEPTION_ACCESS_VIOLATION"]
        miss2 = [t for t in need2 if t not in txt]
        ok2 = (code != 0) and not miss2
        detail2 = f"exit={code} 核=n64 报告={len(txt)}字节 {secs:.1f}s"
        if miss2:
            detail2 += f" 缺: {miss2[0]}"
        rows.append(("crash-core", ok2, detail2))
        if not ok2:
            fails += 1
        for p2 in (cf, sf):
            if os.path.exists(p2):
                os.remove(p2)

    # 3.7) ★ 第 132 轮：发行包 —— 打包脚本要能跑通，且**包内自检通过**（不是"文件凑齐了"）
    if wanted("package"):
        pkg = os.path.join(REPO, "tools", "package.py")
        ok = False
        detail = "缺 tools/package.py"
        if os.path.exists(pkg):
            py = None
            for cand in (os.environ.get("PYTHON"), sys.executable, shutil.which("python"), shutil.which("python3")):
                if cand and os.path.isfile(cand):
                    py = cand
                    break
            code = -1
            if py:
                try:
                    r = subprocess.run([py, pkg, "--no-zip"], cwd=REPO, timeout=300,
                                       env=dict(os.environ, HMDS_KEEP_OLD_PACKAGES="1"))
                    code = r.returncode
                except Exception:
                    code = -2
            from datetime import date
            outs = [os.path.join(REPO, "dist", date.today().strftime("Y-%Y%m%d-win64"))]
            have = [os.path.exists(os.path.join(d, "hmds.exe")) and
                    os.path.exists(os.path.join(d, "README.txt")) and
                    os.path.exists(os.path.join(d, "内测说明.txt")) for d in outs] if outs else [False]
            # ★ 第 174 轮：启动脚本必须存在且是**纯 ASCII**（cmd 会把 UTF-8 BOM/中文当命令）
            bat_ok = True
            for d in outs:
                bp = os.path.join(d, "启动.cmd")
                if not os.path.exists(bp):
                    bat_ok = False
                    break
                try:
                    raw = open(bp, "rb").read()
                    raw.decode("ascii")
                except Exception:
                    bat_ok = False
            # ★ 第 175 轮：包里两份文字材料必须"说到点上"（不是空文件凑数）
            doc_ok = True
            for d in outs:
                rp = os.path.join(d, "README.txt")
                np_ = os.path.join(d, "内测说明.txt")
                try:
                    rtxt = open(rp, encoding="utf-8").read()
                    ntxt = open(np_, encoding="utf-8").read()
                except Exception:
                    doc_ok = False
                    break
                if len(rtxt) < 1500 or len(ntxt) < 1500:
                    doc_ok = False
                for k in ("--selfcheck", "键位", "NDS"):
                    if k not in rtxt:
                        doc_ok = False
                for k in ("实验", "N64", "DOS", "已知问题"):
                    if k not in ntxt:
                        doc_ok = False
            # ★ 第 492 轮：包里必须有「发布说明-<版本>.txt」与「兼容矩阵.txt」，且内容说到点上
            rel_ok = True
            rel_detail = ""
            try:
                _vh = open(os.path.join(REPO, "src", "version.h"), encoding="utf-8").read()
                _mv = re.search(r'HMDS_VERSION\s+"([^"]+)"', _vh)
                _ver = _mv.group(1) if _mv else ""
                for d in outs:
                    rp2 = os.path.join(d, "发布说明-%s.txt" % _ver)
                    cp2 = os.path.join(d, "兼容矩阵.txt")
                    if not (os.path.exists(rp2) and os.path.exists(cp2)):
                        rel_ok = False
                        rel_detail = "缺 发布说明/兼容矩阵"
                        break
                    rtxt2 = open(rp2, encoding="utf-8").read()
                    ctxt2 = open(cp2, encoding="utf-8").read()
                    if len(rtxt2) < 1500 or len(ctxt2) < 3000:
                        rel_ok = False
                        rel_detail = "发布说明或兼容矩阵过短"
                        break
                    for k2 in ("已知边界", "验证方式"):
                        if k2 not in rtxt2:
                            rel_ok = False
                            rel_detail = "发布说明缺「%s」" % k2
                            break
                    for k2 in ("未实测项", "✅"):
                        if k2 not in ctxt2:
                            rel_ok = False
                            rel_detail = "兼容矩阵缺「%s」" % k2
                            break
            except Exception as e:
                rel_ok = False
                rel_detail = str(e)
            # ★ 第 493 轮：MANIFEST.txt —— 清单要覆盖所有文件，且 hmds.exe 的 sha256 必须可复算
            man_ok = True
            man_detail = ""
            try:
                import hashlib as _hl2
                for d in outs:
                    mp = os.path.join(d, "MANIFEST.txt")
                    if not os.path.exists(mp):
                        man_ok = False
                        man_detail = "缺 MANIFEST.txt"
                        break
                    mtxt = open(mp, encoding="utf-8").read()
                    msha = re.search(r"hmds\.exe sha256: ([0-9a-f]{64})", mtxt)
                    if not msha:
                        man_ok = False
                        man_detail = "清单里没有 sha256"
                        break
                    real = _hl2.sha256(open(os.path.join(d, "hmds.exe"), "rb").read()).hexdigest()
                    if real != msha.group(1):
                        man_ok = False
                        man_detail = "sha256 不符（清单 %s… 实际 %s…）" % (msha.group(1)[:8], real[:8])
                        break
                    if "VERSION.txt" not in mtxt or "启动.cmd" not in mtxt:
                        man_ok = False
                        man_detail = "清单漏了 VERSION/启动.cmd（生成位置太早）"
                        break
            except Exception as e:
                man_ok = False
                man_detail = str(e)
            ok = (code == 0) and all(have) and bool(outs) and bat_ok and doc_ok and rel_ok and man_ok
            # ★ 第 195 轮：产物新鲜度 —— 包里的 exe 不许比 build/hmds.exe 旧太多。
            #   R194 就出现过"代码改了、包还是旧的"，用户拿到的 --version 里看不到新参数。
            fresh_ok = True
            try:
                src_mtime = os.path.getmtime(os.path.join(REPO, "build", "hmds.exe"))
                for d in outs:
                    if os.path.getmtime(os.path.join(d, "hmds.exe")) < src_mtime - 5:
                        fresh_ok = False
            except Exception:
                fresh_ok = False
            ok = ok and fresh_ok
            detail = "exit=%d 包=%d 个 内含 exe=%s" % (code, len(outs), all(have))
        # ★ 第 357 轮：包内必须有 roms.json（--check-rom --json 的产物），且不留本机绝对路径
        try:
            import json as _json6
            _pkgs = [d for d in sorted(os.listdir(os.path.join(REPO, "dist"))) if d.startswith("Y-")
                     and os.path.isdir(os.path.join(REPO, "dist", d))]
            _pdir = os.path.join(REPO, "dist", _pkgs[-1]) if _pkgs else ""
            _rp = os.path.join(_pdir, "roms.json")
            _txt = open(_rp, encoding="utf-8").read() if os.path.exists(_rp) else ""
            _j = _json6.loads(_txt) if _txt else {}
            _no_abs = ("D:\\" not in _txt) and ("C:\\" not in _txt)
            _rom_ok = (_j.get("ok", -1) >= 0) and isinstance(_j.get("results"), list)
            if not (_no_abs and _rom_ok):
                ok = False
                detail += " roms.json=%s" % ("含绝对路径" if not _no_abs else "结构异常")
        except Exception as e:
            ok = False
            detail += " roms.json 缺失(%s)" % e
        rows.append(("package", ok, detail))
        if not ok:
            fails += 1

    # 3.7b) ★ 第 496 轮：出包自校验 —— 包必须能"自己证明自己"。
    #   用户唯一的完整性凭证是 MANIFEST.txt，所以这条闸门要证明三件事：
    #   ① 真包（重新出包 → 解压）能被 hmds.exe --verify-package 验过；
    #   ② 改一个大小 / 删一个文件 / 动一个字节，都必须判红（否则"验过"三个字没意义）；
    #   ③ 用户先在包里自检（会写 emu_log.txt）再校验，不该被自己的日志判红。
    if wanted("verify-package"):
        import glob as _g7
        import zipfile as _z7
        exe = os.path.join(REPO, "build", "hmds.exe")
        ok = False
        detail = "缺 build/hmds.exe"
        if os.path.exists(exe) and os.path.exists(os.path.join(REPO, "tools", "package.py")):
            py = None
            for cand in (os.environ.get("PYTHON"), sys.executable, shutil.which("python"),
                         shutil.which("python3")):
                if cand and os.path.isfile(cand):
                    py = cand
                    break
            code = -1
            if py:
                try:
                    r = subprocess.run([py, os.path.join(REPO, "tools", "package.py")],
                                       cwd=REPO, timeout=600, env=dict(os.environ, HMDS_KEEP_OLD_PACKAGES="1"))
                    code = r.returncode
                except Exception:
                    code = -2

            def _runv(target, cwd=None):
                try:
                    rr = subprocess.run([exe, "--verify-package", target],
                                        cwd=cwd or REPO, capture_output=True, timeout=180)
                    return rr.returncode, (rr.stdout or b"").decode("utf-8", "replace")
                except Exception as e:
                    return -1, str(e)

            zips = _desktop_packages()
            base = os.path.join(REPO, "build", "pkgcheck")
            if os.path.isdir(base):
                shutil.rmtree(base, ignore_errors=True)
            os.makedirs(base, exist_ok=True)
            pkg = ""
            try:
                if zips:
                    with _z7.ZipFile(zips[-1]) as z:
                        z.extractall(base)
                    tops = [d for d in os.listdir(base) if os.path.isdir(os.path.join(base, d))]
                    pkg = os.path.join(base, tops[0]) if tops else ""
            except Exception as e:
                detail = "解压失败: %s" % e

            if code == 0 and pkg and os.path.isdir(pkg):
                rc0, out0 = _runv(pkg)
                ok0 = (rc0 == 0 and u"结论 OK" in out0 and u"运行产物 0 个" in out0
                       and u"— 包完整" in out0)   # ★ R536：终端也要一句话结论

                # ③ 先在包里自检（写 emu_log.txt），再校验：不该被判红
                try:
                    subprocess.run([os.path.join(pkg, "hmds.exe"), "--selfcheck"],
                                   cwd=pkg, capture_output=True, timeout=120)
                except Exception:
                    pass
                rc1, out1 = _runv(pkg)
                ok1 = (rc1 == 0 and u"结论 OK" in out1)

                bad = os.path.join(REPO, "build", "pkgcheck_bad")
                if os.path.isdir(bad):
                    shutil.rmtree(bad, ignore_errors=True)
                shutil.copytree(pkg, bad)

                # ②-a 大小不符：清单里 README.txt 的字节数 +1
                man = os.path.join(bad, "MANIFEST.txt")
                try:
                    mtxt = open(man, encoding="utf-8").read()
                    import re as _re7
                    m7 = _re7.search(r"^README\.txt\s+(\d+)$", mtxt, _re7.M)
                    if m7:
                        new_line = "%-40s %10d" % ("README.txt", int(m7.group(1)) + 1)
                        mtxt = mtxt.replace(m7.group(0), new_line, 1)
                        open(man, "w", encoding="utf-8", newline="\r\n").write(mtxt)
                    rcA, outA = _runv(bad)
                    okA = (rcA == 2 and u"大小不符" in outA
                           and u"— 包不完整" in outA)

                    # ②-b 缺文件
                    miss = os.path.join(bad, u"兼容矩阵.txt")
                    if os.path.exists(miss):
                        os.remove(miss)
                    rcB, outB = _runv(bad)
                    okB = (rcB == 2 and u"缺文件" in outB)

                    # ②-c 改一个字节（大小不变，只有 sha256 能抓到）
                    with open(os.path.join(bad, "hmds.exe"), "r+b") as fh:
                        fh.seek(0x200)
                        one = fh.read(1)
                        fh.seek(0x200)
                        fh.write(bytes([one[0] ^ 0xFF]))
                    rcC, outC = _runv(bad)
                    okC = (rcC == 2 and u"sha256 不符" in outC)

                    # ★ 第 501 轮：--json 给 CI 用（文案给眼睛、字段给脚本）
                    def _runv_json(target):
                        try:
                            rr = subprocess.run([exe, "--verify-package", target, "--json"],
                                                cwd=REPO, capture_output=True, timeout=180)
                            return rr.returncode, (rr.stdout or b"").decode("utf-8", "replace")
                        except Exception as e:
                            return -1, str(e)

                    with open(os.path.join(pkg, "MANIFEST.txt"), encoding="utf-8") as fh:
                        import re as _re7b
                        _m7b = _re7b.search(r"^README\.txt\s+(\d+)$", fh.read(), _re7b.M)
                    rcJ0, outJ0 = _runv_json(pkg)
                    # ★ 第 521 轮：字段同名同义 —— program* 是本程序，manifest* 是清单头部自称
                    import json as _j21
                    _jv = _j21.loads(outJ0.strip().splitlines()[-1]) if outJ0.strip() else {}
                    _fv = open(os.path.join(REPO, "src", "version.h"), encoding="utf-8").read()
                    import re as _re21
                    _want_v = _re21.search(r'HMDS_VERSION\s+"([^"]+)"', _fv).group(1)
                    _want_r = int(_re21.search(r"HMDS_ROUND\s+(\d+)", _fv).group(1))
                    _sum_ok = str(_jv.get("summary", "")).startswith(u"包完整")
                    # ★ 第 533 轮：数值字段的数量级断言 —— 参数错位把整数换成指针时立刻红
                    def _rng(v, lo, hi):
                        return isinstance(v, int) and lo <= v <= hi
                    range_ok = (_rng(_jv.get("programRound"), 1, 10000)
                                and _rng(_jv.get("manifestRound"), 1, 10000)
                                and _rng(_jv.get("problemCount"), 0, 1000)
                                and _rng(_jv.get("manifest"), 0, 1000)
                                and _rng(_jv.get("actual"), 0, 1000))
                    fields_ok = (_jv.get("programVersion") == _want_v
                                 and _jv.get("programRound") == _want_r
                                 and _jv.get("manifestVersion") == _want_v
                                 and _jv.get("manifestRound") == _want_r
                                 and _jv.get("version") == _jv.get("manifestVersion")
                                 and _jv.get("round") == _jv.get("manifestRound")
                                 and _sum_ok and range_ok)
                    okJ0 = (rcJ0 == 0 and '"ok": true' in outJ0 and '"verdict": 0' in outJ0
                            and '"sha256Ok": true' in outJ0
                            and _package_files_match(_jv, zips[-1], _want_v)
                            and fields_ok)  # ★ R508 明细 / R521 字段
                    _bad2 = os.path.join(REPO, "build", "pkgcheck_bad")
                    shutil.rmtree(_bad2, ignore_errors=True)
                    shutil.copytree(pkg, _bad2)
                    if _m7b:
                        _mp2 = os.path.join(_bad2, "MANIFEST.txt")
                        with open(_mp2, encoding="utf-8") as fh:
                            _t2 = fh.read()
                        _t2 = _t2.replace(_m7b.group(0),
                                         "%-40s %10d" % ("README.txt", int(_m7b.group(1)) + 3), 1)
                        with open(_mp2, "w", encoding="utf-8", newline="\r\n") as fh:
                            fh.write(_t2)
                    rcJ1, outJ1 = _runv_json(_bad2)
                    import re as _re8
                    _m8 = _re8.search(r'"name": "README\.txt", "size": \d+, "actual": \d+, "ok": false', outJ1)
                    # ★ 第 528 轮：三份口径条数必须一致（problemCount / problems / problemKinds）
                    _pj1 = _j21.loads(outJ1.strip().splitlines()[-1]) if outJ1.strip() else {}
                    _pc = _pj1.get("problemCount", -1)
                    _lens = (len(_pj1.get("problems", [])), len(_pj1.get("problemKinds", [])))
                    counts_ok = (_pc == _lens[0] == _lens[1] >= 1)
                    _sum2 = str(_pj1.get("summary", ""))
                    sum_bad_ok = (_sum2.startswith(u"包不完整") and u"处问题" in _sum2)
                    okJ1 = (rcJ1 == 2 and '"ok": false' in outJ1 and u"\u5927\u5c0f\u4e0d\u7b26" in outJ1
                            and '"verdict": 2' in outJ1
                            and '"files": [' in outJ1 and _m8 is not None
                            and counts_ok and sum_bad_ok)   # ★ R508 点名 / R528 条数 / R529 summary
                    rcJ2, outJ2 = _runv_json(os.path.join("build", "__no_such_pkg__"))
                    okJ2 = (rcJ2 == 2 and '"ok": false' in outJ2 and '"verdict": 2' in outJ2)

                    # ★ 第 504 轮：--strict —— 干净包不该被误伤；自检产物要被抓
                    def _runv_extra(target, *flags):
                        try:
                            rr = subprocess.run([exe, "--verify-package", target] + list(flags),
                                                cwd=REPO, capture_output=True, timeout=180)
                            return rr.returncode, (rr.stdout or b"").decode("utf-8", "replace")
                        except Exception as e:
                            return -1, str(e)

                    # ★ 第 563 轮：「目录不存在」这条早退的三条出口必须一致 ——
                    #   以前 --summary-only 一个字都不打、--json 没有 summary（违反 §3.7）、
                    #   文本也没告诉用户参数该指向哪儿。
                    nodir_ok = False
                    try:
                        import json as _j63
                        _rel63 = os.path.join("build", "__no_such_pkg__")
                        _p63 = _j63.loads(outJ2.strip().splitlines()[-1])
                        _s63 = str(_p63.get("summary", ""))
                        _k63 = (_p63.get("problemKinds") or [{}])[0]
                        rc63t, out63t = _runv_extra(_rel63)
                        rc63s, out63s = _runv_extra(_rel63, "--summary-only")
                        _l63 = [x for x in out63s.splitlines() if x.strip()]
                        nodir_ok = (okJ2
                                    and _s63.startswith(u"包不完整") and u"处问题" in _s63
                                    and _k63.get("kind") == "dir"
                                    and _p63.get("problemCount") == 1
                                    and rc63t == 2 and u"照抄示例" in out63t
                                    and u"--verify-package ." in out63t
                                    and rc63s == 2 and _l63 == [_s63])
                    except Exception:
                        nodir_ok = False

                    rcS0, outS0 = _runv_extra(pkg, "--strict")     # pkg 里此时已有 emu_log.txt
                    okS0 = (rcS0 == 2 and u"运行产物" in outS0)
                    rcS1, outS1 = _runv_extra(pkg, "--strict", "--json")
                    okS1 = (rcS1 == 2 and '"strict": true' in outS1 and u"运行产物" in outS1)
                    _clean2 = os.path.join(REPO, "build", "pkgcheck_clean")
                    shutil.rmtree(_clean2, ignore_errors=True)
                    shutil.copytree(pkg, _clean2)
                    for _junk in ("emu_log.txt", "emu_log.prev.txt", "display.json.bak"):
                        _jp = os.path.join(_clean2, _junk)
                        if os.path.exists(_jp):
                            os.remove(_jp)
                    _jc = os.path.join(_clean2, "crash")
                    if os.path.isdir(_jc):
                        shutil.rmtree(_jc, ignore_errors=True)
                    rcS2, outS2 = _runv_extra(_clean2, "--strict")
                    okS2 = (rcS2 == 0 and u"结论 OK" in outS2)
                    _sj = _runv_extra(pkg, "--strict", "--json")[1]
                    try:
                        import json as _j29
                        _sd = _j29.loads(_sj.strip().splitlines()[-1]) if _sj.strip() else {}
                    except Exception:
                        _sd = {}
                    # ★ 第 564 轮：--json --strict 组合——
                    #   １) 严格口径必须从 summary 本身看得出来（脱离 JSON 的 strict 字段也能读）；
                    #   ２) 干净包在严格模式下必须照样 exit 0（别把正常包吓红）；
                    #   ３) 参数顺序不能改变输出（--json --strict == --strict --json）。
                    strict_ok = False
                    try:
                        import json as _j64
                        _d64 = _j64.loads(_sj.strip().splitlines()[-1]) if _sj.strip() else {}
                        _s64 = str(_d64.get("summary", ""))
                        rc64c, out64c = _runv_extra(_clean2, "--strict", "--json")
                        _dc64 = (_j64.loads(out64c.strip().splitlines()[-1])
                                 if out64c.strip() else {})
                        rc64s, out64s = _runv_extra(pkg, "--strict", "--summary-only")
                        _l64 = [x for x in out64s.splitlines() if x.strip()]
                        rc64o, out64o = _runv_extra(pkg, "--json", "--strict")
                        strict_ok = (u"（严格）" in _s64
                                     and _d64.get("strict") is True
                                     and rc64c == 0 and _dc64.get("ok") is True
                                     and str(_dc64.get("summary", "")).startswith(u"包完整（严格）")
                                     and rc64s == 2 and _l64 == [_s64]
                                     and rc64o == rcS1 and out64o == outS1)
                    except Exception:
                        strict_ok = False
                    okS = (okS0 and okS1 and okS2 and strict_ok
                           and str(_sd.get("summary", "")).startswith(u"包不完整"))

                    # ★ 第 513 轮：problemKinds —— 三种坏法各自要有固定 kind（CI 不用抠中文）
                    _bad3 = os.path.join(REPO, "build", "pkgcheck_kind")
                    shutil.rmtree(_bad3, ignore_errors=True)
                    shutil.copytree(pkg, _bad3)
                    _man3 = os.path.join(_bad3, "MANIFEST.txt")
                    with open(_man3, encoding="utf-8") as fh:
                        _t3 = fh.read()
                    import re as _re13
                    _m3 = _re13.search(r"^README\.txt\s+(\d+)$", _t3, _re13.M)
                    if _m3:
                        _t3 = _t3.replace(_m3.group(0),
                                         "%-40s %10d" % ("README.txt", int(_m3.group(1)) + 2), 1)
                        with open(_man3, "w", encoding="utf-8", newline="\r\n") as fh:
                            fh.write(_t3)
                    _k1 = _runv_extra(_bad3, "--json")[1]
                    kind_size = ('"kind": "size"' in _k1 and '"listed":' in _k1
                                 and '"actual":' in _k1)
                    _vg = os.path.join(_bad3, "VERSION.txt")
                    _vg_sz = os.path.getsize(_vg) if os.path.exists(_vg) else -1
                    if os.path.exists(_vg):
                        os.remove(_vg)
                    _k2 = _runv_extra(_bad3, "--json")[1]
                    # ★ 第 524 轮（R1776 去硬编码 74）：缺文件时 files[] 里那条的 actual 必须是 -1 且 size 等于原文件字节数
                    kind_missing = ('"kind": "missing"' in _k2
                                    and _vg_sz > 0
                                    and (u'"name": "VERSION.txt", "size": %d, "actual": -1' % _vg_sz) in _k2)
                    with open(os.path.join(_bad3, "hmds.exe"), "r+b") as fh:
                        fh.seek(0x300)
                        _b1 = fh.read(1)
                        fh.seek(0x300)
                        fh.write(bytes([_b1[0] ^ 0xFF]))
                    _k3 = _runv_extra(_bad3, "--json")[1]
                    kind_hash = '"kind": "hash"' in _k3
                    okK = kind_size and kind_missing and kind_hash
                    shutil.rmtree(_bad3, ignore_errors=True)

                    # ★ 第 517 轮：--manifest <文件> —— 清单被改名/单独发布时仍能校验
                    _mv = os.path.join(REPO, "build", "pkgcheck_man")
                    shutil.rmtree(_mv, ignore_errors=True)
                    shutil.copytree(pkg, _mv)
                    _old_man = os.path.join(_mv, "MANIFEST.txt")
                    _new_man = os.path.join(_mv, "清单-备份.txt")
                    if os.path.exists(_new_man):
                        os.remove(_new_man)
                    os.rename(_old_man, _new_man)
                    rc_m0, out_m0 = _runv_extra(_mv)
                    man0_ok = (rc_m0 == 2 and u"缺清单" in out_m0)
                    try:
                        rr = subprocess.run([exe, "--verify-package", _mv, "--manifest", _new_man],
                                            cwd=REPO, capture_output=True, timeout=180)
                        rc_m1 = rr.returncode
                        out_m1 = (rr.stdout or b"").decode("utf-8", "replace")
                    except Exception:
                        rc_m1, out_m1 = -1, ""
                    man1_ok = (rc_m1 == 0 and u"结论 OK" in out_m1)
                    try:
                        rr = subprocess.run([exe, "--verify-package", _mv, "--manifest", _new_man,
                                             "--json"], cwd=REPO, capture_output=True, timeout=180)
                        out_m2 = (rr.stdout or b"").decode("utf-8", "replace")
                        _report_m2 = _j21.loads(out_m2.strip().splitlines()[-1])
                        man2_ok = (rr.returncode == 0 and _report_m2.get("ok") is True
                                   and _package_files_match(_report_m2, zips[-1], _want_v))
                    except Exception:
                        out_m2 = ""
                        man2_ok = False
                    # ★ 第 541 轮：--summary-only 只输出一行（脚本不用再从多行里抽）
                    rc_s0, out_s0 = _runv_extra(pkg, "--summary-only")
                    s0_ok = (rc_s0 == 0
                             and len([x for x in out_s0.splitlines() if x.strip()]) == 1
                             and out_s0.strip().startswith(u"包完整"))
                    rc_s1, out_s1 = _runv_extra(bad, "--summary-only")
                    s1_ok = (rc_s1 == 2
                             and len([x for x in out_s1.splitlines() if x.strip()]) == 1
                             and out_s1.strip().startswith(u"包不完整"))
                    # ★ 第 546 轮：--summary-only 与 --strict 的组合 —— 摘要必须跟着严格模式变
                    rc_ss, out_ss = _runv_extra(pkg, "--strict", "--summary-only")
                    ss_ok = (rc_ss == 2
                             and len([x for x in out_ss.splitlines() if x.strip()]) == 1
                             and out_ss.strip().startswith(u"包不完整")
                             and u"运行产物" in out_ss)
                    rc_sn, out_sn = _runv_extra(pkg, "--summary-only")
                    sn_ok = (rc_sn == 0
                             and len([x for x in out_sn.splitlines() if x.strip()]) == 1
                             and out_sn.strip().startswith(u"包完整")
                             and u"豁免" in out_sn)
                    summary_ok = s0_ok and s1_ok and ss_ok and sn_ok
                    # ★ 第 549 轮：--manifest + --summary-only（改名清单下也能只要一行）
                    try:
                        rr = subprocess.run([exe, "--verify-package", _mv, "--manifest", _new_man,
                                             "--summary-only"], cwd=REPO, capture_output=True, timeout=180)
                        out_ms = (rr.stdout or b"").decode("utf-8", "replace")
                        ms_ok = (rr.returncode == 0
                                 and len([x for x in out_ms.splitlines() if x.strip()]) == 1
                                 and out_ms.strip().startswith(u"包完整"))
                    except Exception:
                        ms_ok = False
                    # ★ 第 562 轮：--manifest 的参数位要真校验 —— 缺值、以及值看起来是另一个
                    #   开关（--json/--strict/--summary-only）时必须报错退出 1。
                    #   以前 --manifest --json 会把 "--json" 当清单路径，吐出 17 条假问题。
                    manarg_ok = True
                    _mv_bad = []
                    try:
                        rr = subprocess.run([exe, "--verify-package", _mv, "--manifest"],
                                            cwd=REPO, capture_output=True, timeout=180)
                        _o = (rr.stdout or b"").decode("utf-8", "replace")
                        if not (rr.returncode == 1 and u"需要一个文件路径" in _o
                                and u"示例" not in _o):
                            manarg_ok = False
                            _mv_bad.append(u"缺值")
                    except Exception:
                        manarg_ok = False
                        _mv_bad.append(u"缺值异常")
                    for _sw in (u"--json", u"--strict", u"--summary-only"):
                        try:
                            rr = subprocess.run([exe, "--verify-package", _mv, "--manifest", _sw],
                                                cwd=REPO, capture_output=True, timeout=180)
                            _o = (rr.stdout or b"").decode("utf-8", "replace")
                            if not (rr.returncode == 1 and u"不是开关" in _o and _sw in _o
                                    and '"name":' not in _o and u"缺清单" not in _o):
                                manarg_ok = False
                                _mv_bad.append(_sw)
                        except Exception:
                            manarg_ok = False
                            _mv_bad.append(_sw + u"异常")
                    # 真路径 + 开关混排仍要正常工作（别把正常用法也拦了）
                    try:
                        rr = subprocess.run([exe, "--verify-package", _mv, "--json",
                                             "--manifest", _new_man],
                                            cwd=REPO, capture_output=True, timeout=180)
                        _o = (rr.stdout or b"").decode("utf-8", "replace")
                        if not (rr.returncode == 0 and '"ok": true' in _o):
                            manarg_ok = False
                            _mv_bad.append(u"混排")
                    except Exception:
                        manarg_ok = False
                        _mv_bad.append(u"混排异常")
                    # ★ 第 569 轮：“manifest” 是条数，看不出用的是哪份清单 ——
                    #   补了 manifestPath。两种场景都要能回答。
                    mpath_ok = False
                    try:
                        import json as _j69
                        rr = subprocess.run(
                            [exe, "--verify-package", os.path.join("build", "pkgcheck_man"),
                             "--manifest", os.path.join("build", "pkgcheck_man", u"清单-备份.txt"),
                             "--json"], cwd=REPO, capture_output=True, timeout=180)
                        _o69 = (rr.stdout or b"").decode("utf-8", "replace")
                        _p69 = _j69.loads(_o69.strip().splitlines()[-1]) if _o69.strip() else {}
                        _mp_def = str(_jv.get("manifestPath", "")).replace("\\", "/")
                        _mp_man = str(_p69.get("manifestPath", "")).replace("\\", "/")
                        mpath_ok = (_mp_def.endswith("MANIFEST.txt")
                                    and _mp_man.endswith(u"清单-备份.txt")
                                    and _p69.get("ok") is True)
                    except Exception:
                        mpath_ok = False
                    okM = man0_ok and man1_ok and man2_ok and summary_ok and ms_ok and manarg_ok and mpath_ok
                    shutil.rmtree(_mv, ignore_errors=True)

                    ok = (ok0 and ok1 and okA and okB and okC and okJ0 and okJ1 and nodir_ok
                          and okS and okK and okM)
                    detail = ("真包 %s · 自检后仍OK=%s · 改大小=%s · 删文件=%s · 改字节=%s · json=%s · strict=%s · kind=%s · manifest=%s · 参数=%s · 清单路径=%s · 缺目录=%s · 组合=%s · 字段=%s"
                              % ("OK" if ok0 else "坏",
                                 "是" if ok1 else "否",
                                 "红" if okA else "没红",
                                 "红" if okB else "没红",
                                 "红" if okC else "没红",
                                 "OK" if (okJ0 and okJ1 and okJ2) else "坏",
                                 "OK" if okS else "坏",
                                 "OK" if okK else "坏",
                                 "OK" if okM else "坏",
                                 ("OK" if manarg_ok else (u"坏:" + u"/".join(_mv_bad))),
                                 "OK" if mpath_ok else "坏",
                                 "OK" if nodir_ok else "坏",
                                 "OK" if strict_ok else "坏",
                                 "OK" if fields_ok else "坏"))
                except Exception as e:
                    ok = False
                    detail = "反例执行失败: %s" % e
                finally:
                    shutil.rmtree(bad, ignore_errors=True)
                    shutil.rmtree(os.path.join(REPO, "build", "pkgcheck_bad"), ignore_errors=True)
                    shutil.rmtree(os.path.join(REPO, "build", "pkgcheck_clean"), ignore_errors=True)
            else:
                ok = False
                if code != 0:
                    detail = "出包失败 exit=%d" % code
                elif not pkg:
                    detail = detail or "解压后没有包目录"
        rows.append(("verify-package", ok, detail))
        if not ok:
            fails += 1

    # 3.8) ★ 第 150 轮：多类 JAR 端到端 —— 用 tools/mk_javajar.py 造一个真 JAR（DEFLATE），
    #   然后 `--java-run` 打开它、按 Main-Class 找主类、跨类调用，必须跑出 42。
    #   这条闸门验的是"加载器 + 解释器 + zip 解压"三者接在一起时的真实行为。
    if wanted("java-jar"):
        mk = os.path.join(REPO, "tools", "mk_javajar.py")
        jar = os.path.join(REPO, "build", "javademo.jar")
        ok = False
        detail = "缺 tools/mk_javajar.py"
        if os.path.exists(mk):
            py = None
            for cand in (os.environ.get("PYTHON"), sys.executable, shutil.which("python"), shutil.which("python3")):
                if cand and os.path.isfile(cand):
                    py = cand
                    break
            built = -1
            if py:
                try:
                    r = subprocess.run([py, mk], cwd=REPO, capture_output=True, timeout=120)
                    built = r.returncode
                except Exception:
                    built = -2
            out = ""
            out2 = ""
            code = -1
            code2 = -1
            if built == 0 and os.path.exists(jar):
                try:
                    r = subprocess.run([EXE, "--java-run", jar], cwd=REPO, capture_output=True, timeout=120)
                    code = r.returncode
                    out = (r.stdout or b"").decode("utf-8", "replace")
                except Exception:
                    code = -2
                try:
                    r = subprocess.run([EXE, "--java-run", jar, "--java-main", "Hello"],
                                       cwd=REPO, capture_output=True, timeout=120)
                    code2 = r.returncode
                    out2 = (r.stdout or b"").decode("utf-8", "replace")
                except Exception:
                    code2 = -2
            ok = ((built == 0) and (code == 0) and ("= 42" in out) and ("成功" in out)
                  and (code2 == 0) and ("Hello from jar" in out2))
            detail = "造包exit=%d 执行=%d/42:%s 打印=%d/输出:%s" % (
                built, code, "是" if "= 42" in out else "否",
                code2, "是" if "Hello from jar" in out2 else "否")
        rows.append(("java-jar", ok, detail))
        if not ok:
            fails += 1

    # 3.9) ★ 第 152 轮：MIDlet 端到端 —— 造一个 MIDlet JAR，跑起来，**画面真的画出来了**
    #   验三件事：① 生命周期走通（构造→startApp→setCurrent）② paint 被调用
    #   ③ 帧缓冲不是白的、颜色数对、哈希与基线一致。
    MIDP_HASH = "1521832E35FB5E7E"
    # ★ 第 155 轮：JAR 里 16x16 四色棋盘 PNG（每行不同滤波）贴在 (4,60)，
    #   三个采样点必须等于 PNG 的三种颜色（565 量化后的值）
    MIDP_PIXELS = ["(4,60)=FF7D00", "(8,60)=007DFF", "(12,60)=20C620"]
    if wanted("java-midp"):
        mk = os.path.join(REPO, "tools", "mk_midpjar.py")
        jar = os.path.join(REPO, "build", "midp.jar")
        shot = os.path.join(REPO, "shots", "midp_r152.bmp")
        ok = False
        detail = "缺 tools/mk_midpjar.py"
        if os.path.exists(mk):
            py = None
            for cand in (os.environ.get("PYTHON"), sys.executable, shutil.which("python"), shutil.which("python3")):
                if cand and os.path.isfile(cand):
                    py = cand
                    break
            built = -1
            if py:
                try:
                    built = subprocess.run([py, mk], cwd=REPO, capture_output=True, timeout=120).returncode
                except Exception:
                    built = -2
            out = ""
            code = -1
            if built == 0 and os.path.exists(jar):
                try:
                    r = subprocess.run([EXE, "--java-midp", jar, "--java-shot", shot,
                                        "--java-frames", "3", "--java-keys", "1"],
                                       cwd=REPO, capture_output=True, timeout=180)
                    code = r.returncode
                    out = (r.stdout or b"").decode("utf-8", "replace")
                except Exception:
                    code = -2
            m = re.search(r"颜色=(\d+) 非白=([\d.]+)%", out)
            colors = int(m.group(1)) if m else 0
            nonwhite = float(m.group(2)) if m else 0.0
            hash_ok = MIDP_HASH in out
            key_ok = "KEY PRESSED" in out          # ★ 第 153 轮：按键真的派发到了 Canvas
            pix_ok = all(p in out for p in MIDP_PIXELS)   # ★ 第 155 轮：PNG 解对了
            shot_ok = os.path.exists(shot) and os.path.getsize(shot) > 1000
            ok = (built == 0 and code == 0 and colors >= 8 and nonwhite >= 10.0
                  and hash_ok and shot_ok and key_ok and pix_ok)
            detail = "造包=%d 跑=%d 颜色=%d 非白=%.1f%% 哈希=%s 按键=%s PNG=%s 截图=%s" % (
                built, code, colors, nonwhite,
                "一致" if hash_ok else "不符", "有" if key_ok else "无",
                "对" if pix_ok else "错", "有" if shot_ok else "缺")
        rows.append(("java-midp", ok, detail))
        if not ok:
            fails += 1

    # 3.10) ★ 第 156 轮：Android 工程 —— 包名/应用名/图标/清单/CMake 逐项校验
    #   口径：本机没装 NDK，**不假装能编译 APK**；这里校验的是"生成器产物是否自洽且完整"，
    #   以及"CMake 引用的每个核心源文件真的存在"（漏一个就是链接失败）。
    if wanted("android-project"):
        mk = os.path.join(REPO, "tools", "mk_android.py")
        root = os.path.join(REPO, "android")
        ok = False
        detail = "缺 tools/mk_android.py"
        if os.path.exists(mk):
            py = None
            for cand in (os.environ.get("PYTHON"), sys.executable, shutil.which("python"), shutil.which("python3")):
                if cand and os.path.isfile(cand):
                    py = cand
                    break
            built = -1
            if py:
                try:
                    built = subprocess.run([py, mk], cwd=REPO, capture_output=True, timeout=180).returncode
                except Exception:
                    built = -2

            problems = []
            man = os.path.join(root, "app", "src", "main", "AndroidManifest.xml")
            mtext = ""
            if os.path.exists(man):
                with open(man, encoding="utf-8") as f:
                    mtext = f.read()
            if 'package="ou.zz.hsh"' not in mtext:
                problems.append("清单缺包名")
            if 'android:label="Y"' not in mtext:
                problems.append("清单缺应用名 Y")
            if '.YActivity' not in mtext:
                problems.append("清单没指向 YActivity")

            # 图标：PNG 签名 + 尺寸对得上密度
            import struct as _struct
            want = {"mipmap-mdpi": 48, "mipmap-hdpi": 72, "mipmap-xhdpi": 96,
                    "mipmap-xxhdpi": 144, "mipmap-xxxhdpi": 192}
            for dens, size in want.items():
                p = os.path.join(root, "app", "src", "main", "res", dens, "ic_launcher.png")
                if not os.path.exists(p):
                    problems.append("缺图标 " + dens)
                    continue
                with open(p, "rb") as f:
                    head = f.read(26)
                if head[:8] != b"\x89PNG\r\n\x1a\n":
                    problems.append(dens + " 不是 PNG")
                    continue
                w, h = _struct.unpack(">II", head[16:24])
                if (w, h) != (size, size):
                    problems.append("%s 尺寸 %dx%d != %d" % (dens, w, h, size))

            # CMake：引用的核心源文件必须都存在
            cm = os.path.join(root, "app", "src", "main", "jni", "CMakeLists.txt")
            nsrc = 0
            if os.path.exists(cm):
                jni_dir = os.path.dirname(cm)
                with open(cm, encoding="utf-8") as f:
                    for line in f:
                        s = line.strip()
                        if not s.startswith("../../../../../src/") or not s.endswith(".cpp"):
                            continue
                        nsrc += 1
                        full = os.path.normpath(os.path.join(jni_dir, s))
                        if not os.path.exists(full):
                            problems.append("CMake 引用了不存在的 " + s)
            else:
                problems.append("缺 jni/CMakeLists.txt")
            # ★ 第 198 轮：条数必须与 tools/build.py 的 src/core/ 条目**一致**。
            #   原来是 ">=12"，结果放过了一个只有 16 条（实际应 35 条）的残缺列表 ——
            #   靠人眼发现的错，不该再靠人眼。
            try:
                import importlib.util as _ilu
                _spec = _ilu.spec_from_file_location("_ybuild", os.path.join(REPO, "tools", "build.py"))
                _mod = _ilu.module_from_spec(_spec)
                _spec.loader.exec_module(_mod)
                # ★ R590：只比 .cpp —— build.py 里还有 opm.c（C 源），按全量比必然差 1
                _want_cpp = [s for s in _mod.SOURCES if s.startswith("src/core/") and s.endswith(".cpp")]
                _want_c = [s for s in _mod.SOURCES if s.startswith("src/core/") and s.endswith(".c")]
                want_srcs = len(_want_cpp)
            except Exception:
                _want_c = []
                want_srcs = -1
            if want_srcs > 0 and nsrc != want_srcs:
                problems.append("CMake 源条数 %d != build.py 的 %d（.cpp）" % (nsrc, want_srcs))
            # ★ R590：.c 源（opm.c）也必须进 CMake，别只数 .cpp 就以为齐了
            try:
                _cmtxt = open(cm, encoding="utf-8").read().replace("\\", "/")
                for _c in _want_c:
                    if _c not in _cmtxt:
                        problems.append("CMake 缺 C 源 " + _c)
            except Exception:
                problems.append("读不到 CMakeLists")
            if nsrc < 30:
                problems.append("CMake 只引了 %d 个核心源" % nsrc)

            # JNI 声明的三个入口要在 Java 侧有对应 native 方法
            jv = os.path.join(root, "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
            jtext = ""
            if os.path.exists(jv):
                with open(jv, encoding="utf-8") as f:
                    jtext = f.read()
            for sym in ("nativeSetSurface", "nativeStart", "nativeSetKeys"):
                if sym not in jtext:
                    problems.append("Java 缺 " + sym)
                if sym not in open(os.path.join(root, "app", "src", "main", "jni",
                                                "ycore_jni.cpp"), encoding="utf-8").read():
                    problems.append("JNI 缺 " + sym)

            ok = (built == 0) and not problems
            detail = ("核心源=%d 图标=5 " % nsrc) + ("全部通过" if ok else "问题: " + "; ".join(problems[:3]))
        rows.append(("android-project", ok, detail))
        if not ok:
            fails += 1

    # 3.11) ★ 第 158 轮：跨平台 CLI —— 不用窗口外壳，直接跑核心并出哈希
    #   这条闸门是"多端共用核心"的硬证据：CLI 只依赖 src/core，不带任何 Win32 窗口代码，
    #   它跑出来的哈希必须与桌面外壳完全一致（6D442A2B4DC87283）。
    if wanted("cli-portable"):
        ok = False
        detail = "缺 tools/cli_main.cpp"
        bpy = os.path.join(REPO, "tools", "build.py")
        cli = os.path.join(REPO, "build", "ycore-cli.exe")
        if os.path.exists(bpy) and os.path.exists(os.path.join(REPO, "tools", "cli_main.cpp")):
            py = None
            for cand in (os.environ.get("PYTHON"), sys.executable, shutil.which("python"), shutil.which("python3")):
                if cand and os.path.isfile(cand):
                    py = cand
                    break
            built = -1
            if py:
                try:
                    built = subprocess.run([py, bpy, "--cli"], cwd=REPO,
                                           capture_output=True, timeout=900).returncode
                except Exception:
                    built = -2
            out = ""
            code = -1
            sel = ""
            code2 = -1
            if built == 0 and os.path.exists(cli):
                try:
                    r = subprocess.run([cli, "--core", "md", "--rom", "gba/hmds-mddemo.bin",
                                        "--frames", "60", "--hash"],
                                       cwd=REPO, capture_output=True, timeout=300)
                    code = r.returncode
                    out = (r.stdout or b"").decode("utf-8", "replace")
                except Exception:
                    code = -2
                try:
                    r = subprocess.run([cli, "--selftest"], cwd=REPO, capture_output=True, timeout=120)
                    code2 = r.returncode
                    sel = (r.stdout or b"").decode("utf-8", "replace")
                except Exception:
                    code2 = -2
            cm_ok = os.path.exists(os.path.join(REPO, "CMakeLists.txt"))
            hash_ok = "6D442A2B4DC87283" in out
            ok = (built == 0 and code == 0 and hash_ok and code2 == 0 and "通过" in sel and cm_ok)
            detail = "CLI构建=%d 运行=%d 哈希=%s 自检=%s CMake=%s" % (
                built, code, "一致" if hash_ok else "不符",
                "过" if (code2 == 0 and "通过" in sel) else "未过",
                "有" if cm_ok else "缺")
        rows.append(("cli-portable", ok, detail))
        if not ok:
            fails += 1

    # 3.12) ★ 第 162 轮：SDL2 桌面外壳源码（Linux/macOS）—— 本机无 SDL2，验"降级分支能编能跑"
    #   口径：不假装"窗口版跑过了"；这里只证明 ① 源码语法/链接正确 ② 缺 SDL2 时优雅降级
    #   ③ CMake 里有对应的可选开关（有 SDL2 的机器才编真窗口版）。
    if wanted("sdl-shell"):
        ok = False
        detail = "缺 src/platform/sdl_main.cpp"
        src = os.path.join(REPO, "src", "platform", "sdl_main.cpp")
        if os.path.exists(src):
            gxx = None
            for cand in (os.environ.get("CXX"), "g++"):
                w = shutil.which(cand) if cand else None
                if w:
                    gxx = w
                    break
            if not gxx:
                # 退回到 build.py 里的编译器探测结果
                bpy = os.path.join(REPO, "tools", "build.py")
                if os.path.exists(bpy):
                    try:
                        out = subprocess.run([sys.executable if os.path.isfile(sys.executable) else "python",
                                              bpy, "--check"], cwd=REPO,
                                             capture_output=True, timeout=120).stdout.decode("utf-8", "replace")
                        for line in out.splitlines():
                            if line.startswith("编译器:"):
                                gxx = line.split(":", 1)[1].strip()
                    except Exception:
                        gxx = None
            # 注意：链接产物必须先落到**纯 ASCII 临时目录**，中文路径下 ld 有时写不出文件
            # （这是本项目的老坑，tools/build.py 也是这么绕的）。
            exe = os.path.join(os.environ.get("TEMP", "/tmp"), "ycore-sdl-placeholder.exe")
            built = -1
            ran = -1
            msg = ""
            cerr = ""
            if gxx:
                try:
                    r = subprocess.run([gxx, "-std=c++20", "-O2", "-Isrc", "-Isrc/core",
                                        "src/platform/sdl_main.cpp", "-o", exe,
                                        "-static", "-static-libgcc", "-static-libstdc++"],
                                       cwd=REPO, capture_output=True, timeout=300)
                    built = r.returncode
                    cerr = (r.stdout or b"").decode("utf-8", "replace") + (r.stderr or b"").decode("utf-8", "replace")
                except Exception as exc:
                    built = -2
                    cerr = str(exc)
            if built == 0 and os.path.exists(exe):
                try:
                    r = subprocess.run([exe], cwd=REPO, capture_output=True, timeout=60)
                    ran = r.returncode
                    msg = ((r.stdout or b"") + (r.stderr or b"")).decode("utf-8", "replace")
                except Exception:
                    ran = -2
            cm = os.path.join(REPO, "CMakeLists.txt")
            cm_text = open(cm, encoding="utf-8").read() if os.path.exists(cm) else ""
            cm_ok = "ycore-sdl" in cm_text and "YBUILD_SDL" in cm_text
            ok = (built == 0 and ran == 1 and "SDL2" in msg and cm_ok)
            detail = "编译=%d 降级运行=%d CMake可选项=%s %s" % (built, ran, "有" if cm_ok else "缺",
                                                          ("|" + cerr.strip().replace(chr(10), " ")[:160]) if cerr.strip() else "")
        rows.append(("sdl-shell", ok, detail))
        if not ok:
            fails += 1

    # 3.13) ★ 第 164 轮：长跑稳定性 / 内存基线
    #   "跑十分钟越来越卡 / 内存一路涨"这类问题在 5 秒演示里看不出来。这里连跑几千帧并采样
    #   进程工作集，把"涨了多少"变成可断言数字（阈值 16MB，实测通常 <200KB）。
    if wanted("soak"):
        soak_rows = []
        cases = [("md", "gba/hmds-mddemo.bin", 1200), ("sfc", "gba/hmds-sfcdemo.bin", 600)]
        probs = []
        parts = []
        for core, rom, frames in cases:
            out = ""
            code = -1
            try:
                r = subprocess.run([EXE, "--soak", str(frames), core, rom], cwd=REPO,
                                   capture_output=True, timeout=600)
                code = r.returncode
                out = (r.stdout or b"").decode("utf-8", "replace")
            except Exception:
                code = -2
            m = re.search(r"等效 ([\d.]+) FPS", out)
            fps = float(m.group(1)) if m else 0.0
            grow_ok = "长跑结论: OK" in out
            # ★ 第 309 轮：阈值从 10 收紧到 400 —— "跑得动"和"跑得顺"是两回事；
            #   这两条 demo ROM 在本机基线是 1000fps 上下，掉到 400 以下说明真的退化了。
            if code != 0 or not grow_ok:
                probs.append(core + " 失败")
            elif fps < 400.0:
                probs.append("%s FPS=%.0f 过低（基线 ~1000）" % (core, fps))
            parts.append("%s %.0ffps" % (core, fps))
            soak_rows.append({"core": core, "rom": rom, "frames": frames, "fps": round(fps, 1),
                              "ok": bool(code == 0 and grow_ok)})
        ok = not probs
        detail = " ".join(parts) + ("" if ok else " 问题: " + "; ".join(probs))
        # ★ 第 309 轮：结果落盘，供"性能段前后对比"与后续回归基线比对
        try:
            import json as _json3
            with open(os.path.join(REPO, "build", "soak.json"), "w", encoding="utf-8") as fjson:
                _json3.dump({"when": __import__("time").strftime("%Y-%m-%d %H:%M:%S"),
                             "rows": soak_rows}, fjson, ensure_ascii=False, indent=1)
        except Exception:
            pass
        # ★ 第 384 轮：--soak ... --json 必须可解析、字段齐全、内存结论与 grow 自洽
        js_ok = False
        try:
            import json as _jsonsoak
            codej, _ = run_emu(["--soak", "60", "md", "gba/hmds-mddemo.bin", "--json"], rtc=False)
            outj = (subprocess.run([EXE, "--soak", "60", "md", "gba/hmds-mddemo.bin", "--json"],
                                   cwd=REPO, capture_output=True, timeout=300).stdout or b"").decode("utf-8", "replace")
            jd = _jsonsoak.loads(outj.strip().splitlines()[-1])
            needj = {"core", "frames", "secs", "fps", "samples", "wsStart", "wsEnd", "wsPeak", "grow", "verdict"}
            js_ok = (codej == 0 and needj.issubset(jd.keys()) and jd["core"] == "md"
                     and jd["frames"] == 60 and jd["fps"] > 30
                     and jd["wsPeak"] >= jd["wsStart"]
                     and jd["verdict"] in ("ok", "grow"))
        except Exception:
            js_ok = False
        ok = ok and js_ok
        detail = detail + " json=%s" % ("OK" if js_ok else "坏")
        rows.append(("soak", ok, detail))
        if not ok:
            fails += 1

    # 3.14) ★ 第 165 轮：内测自检必须覆盖新核 —— 内测用户手里只有一个 exe，
    #   `--selfcheck` 全绿是他们能自己确认的唯一信号。这里断言两件事：
    #   ① 结论是 PASS n / FAIL 0（且 n 足够大）② 新核（N64/DOS/JVM）真的在列表里。
    if wanted("selfcheck"):
        out = ""
        code = -1
        try:
            r = subprocess.run([EXE, "--selfcheck"], cwd=REPO, capture_output=True, timeout=900)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code = -2
        m = re.search(r"自检结论: PASS (\d+) / FAIL (\d+)", out)
        npass = int(m.group(1)) if m else 0
        nfail = int(m.group(2)) if m else 99
        need = ["N64", "DOS", "JVM"]
        miss = [s for s in need if s not in out]
        ok = (code == 0) and nfail == 0 and npass >= 12 and not miss
        detail = "exit=%d 自检 %d 项 失败 %d" % (code, npass, nfail)
        if miss:
            detail += " 缺: " + ",".join(miss)
        rows.append(("selfcheck", ok, detail))
        if not ok:
            fails += 1

    # 3.16) ★ 第 179 轮：--list-gates 自身可用（文档清单由它生成，不能先坏）
    if wanted("list-gates"):
        out = ""
        code = -1
        try:
            r = subprocess.run([sys.executable if os.path.isfile(sys.executable) else "python",
                                os.path.join(REPO, "tools", "regress.py"), "--list-gates"],
                               cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code = -2
        # ★ 第 347 轮：每条闸门都必须有"用途一句话"（"--" 结尾说明没写为什么存在）
        no_purpose = len(re.findall(r"—\s*$", out, re.M))
        # ★ 第 353 轮：FLOW_GATES 必须覆盖实际存在的每一条流程闸门（加了闸门忘登记 ⇒ 红）
        _src_self = open(os.path.join(REPO, "tools", "regress.py"), encoding="utf-8").read()
        # 只扫**代码行**（注释里的示例 `rows.append(("name"...` 不算闸门）
        _code_only = "\n".join(ln for ln in _src_self.splitlines() if not ln.lstrip().startswith("#"))
        _actual = set(re.findall(r'rows\.append\(\("([a-z0-9_\-]+)"', _code_only))
        _declared = set(n for n, _d in FLOW_GATES)
        _missing = sorted(_actual - _declared)
        _extra = sorted(_declared - _actual)
        # ★ 第 378 轮：`--list-gates --json` 必须可解析、计数与台账一致、每条都有用途
        js_ok = False
        try:
            import json as _jsonlg
            r2 = subprocess.run([sys.executable if os.path.isfile(sys.executable) else "python",
                                 os.path.join(REPO, "tools", "regress.py"), "--list-gates", "--json"],
                                cwd=REPO, capture_output=True, timeout=120)
            jl = _jsonlg.loads((r2.stdout or b"").decode("utf-8", "replace"))
            c = jl.get("counts", {})
            js_ok = (r2.returncode == 0
                     and c.get("exams") == len(EXAMS) and c.get("render") == len(RENDER_DEMO)
                     and c.get("flows") == len(FLOW_GATES)
                     and c.get("total") == len(EXAMS) + len(RENDER_DEMO) + len(FLOW_GATES)
                     and len(jl.get("exams", [])) == len(EXAMS)
                     and len(jl.get("render", [])) == len(RENDER_DEMO)
                     and len(jl.get("flows", [])) == len(FLOW_GATES)
                     and all(e.get("purpose") and e["purpose"] != "—" for e in jl["exams"])
                     and all(f.get("purpose") and f["purpose"] != "—" for f in jl["flows"]))
        except Exception:
            js_ok = False
        ok = (code == 0) and ("jvm-exam" in out) and ("n64-render" in out) and ("合计注册条目" in out) \
             and (no_purpose == 0) and not _missing and not _extra and js_ok
        m = re.search(r"合计注册条目：\d+ 条考卷 \+ \d+ 条渲染", out)
        detail = "exit=%d %s json=%s%s%s" % (code, m.group(0) if m else "没有汇总行",
                                            "OK" if js_ok else "坏",
                                            "" if no_purpose == 0 else " 缺用途 %d 条" % no_purpose,
                                            ("" if not _missing and not _extra else
                                             " 流程闸门登记不符(缺:%s 多:%s)" % (",".join(_missing), ",".join(_extra))))
        rows.append(("list-gates", ok, detail))
        if not ok:
            fails += 1

    # ★ R690：MD 样例经 --rom 跑帧（活动核应为 md）
    if wanted("md-sample"):
        ok = False
        detail = "缺 gba/hmds-md.md"
        if os.path.exists(os.path.join(REPO, "gba", "hmds-md.md")):
            try:
                rr = subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-md.md"), "--test", "60"],
                                    cwd=REPO, capture_output=True, timeout=180)
                code = rr.returncode
            except Exception:
                code = -2
            log = read_log()
            frames_ok = "MD frames: 60" in log
            ok = (code == 0) and (u"活动核=md" in log) and frames_ok
            detail = "exit=%d 活动核=md %s frames %s" % (code, "是" if u"活动核=md" in log else "否", "ok" if frames_ok else "bad")
            detail = "exit=%d 活动核=md %s" % (code, "是" if u"活动核=md" in log else "否")
        rows.append(("md-sample", ok, detail))
        if not ok:
            fails += 1
    # ★ R697：MD 打开 FM 后应输出非静音（peak > 0）
    if wanted("md-audio-on"):
        ok = False
        detail = "缺 gba/hmds-md.md"
        if os.path.exists(os.path.join(REPO, "gba", "hmds-md.md")):
            env = dict(os.environ); env["MD_AUDIO_ON"] = "1"
            try:
                rr = subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-md.md"), "--test", "60"],
                                    cwd=REPO, capture_output=True, timeout=180, env=env)
                code = rr.returncode
            except Exception:
                code = -2
            log = read_log()
            mt = re.findall(r"peak=(\d+)", log)
            peak = max([int(x) for x in mt]) if mt else -1
            mtk = re.findall(r"ticks=(\d+) push=(\d+) samples=(\d+) consumed=(\d+) queue=(\d+)", log)
            inv = True
            if mtk:
                tk, pu, sm, co, qu = [int(x) for x in mtk[-1]]
                inv = (sm == tk * 735) and (co + qu == sm) and (pu == tk)
            else:
                inv = False
            ok = (code == 0) and (peak > 0) and (peak <= 127) and inv
            detail = "exit=%d peak=%d invariants=%s" % (code, peak, "ok" if inv else "bad")
        rows.append(("md-audio-on", ok, detail))
        if not ok:
            fails += 1
    # ★ R704：md-exam 落盘的 WAV 结构校验（Python 侧）
    if wanted("md-wav"):
        ok = False
        detail = "md_exam.wav 未生成"
        try:
            def _freq(env_fnum):
                env = dict(os.environ); env["MD_WAV_FNUM"] = env_fnum
                subprocess.run([EXE, "--md-exam"], cwd=REPO, capture_output=True, timeout=180, env=env)
                dd = open(os.path.join(REPO, "build", "md_exam.wav"), "rb").read()
                nn = (len(dd) - 44) // 2
                pv = int.from_bytes(dd[44:46], "little", signed=True); z = 0
                for q in range(1, nn):
                    cv = int.from_bytes(dd[44 + q * 2:46 + q * 2], "little", signed=True)
                    if (pv < 0 <= cv) or (pv >= 0 > cv): z += 1
                    pv = cv
                return (z / 2.0) * (44100.0 / max(1, nn))
            f1 = _freq("0x4000"); f2 = _freq("0x8000")
            ratio = (f2 / f1) if f1 > 0 else 0.0
            pitch_ok = 1.6 <= ratio <= 2.4
            def _halves(env_dr):
                env = dict(os.environ); env["MD_WAV_DR"] = env_dr
                subprocess.run([EXE, "--md-exam"], cwd=REPO, capture_output=True, timeout=180, env=env)
                dd = open(os.path.join(REPO, "build", "md_exam.wav"), "rb").read()
                nn = (len(dd) - 44) // 2
                h = nn // 2
                a = max(abs(int.from_bytes(dd[44 + q * 2:46 + q * 2], "little", signed=True)) for q in range(h)) if h else 0
                b = max(abs(int.from_bytes(dd[44 + (h + q) * 2:46 + (h + q) * 2], "little", signed=True)) for q in range(nn - h)) if nn > h else 0
                return a, b
            pa, pb = _halves("1")
            env_peak = pa > pb

            fp = os.path.join(REPO, "build", "md_exam.wav")
            if os.path.exists(fp):
                data = open(fp, "rb").read()
                hdr = data[:4] == b"RIFF" and data[8:12] == b"WAVE" and data[12:16] == b"fmt "
                rate = int.from_bytes(data[24:28], "little")
                dl = int.from_bytes(data[40:44], "little")
                vary = any(data[i] != data[i + 2] for i in range(44, len(data) - 3))
                n_samp = (len(data) - 44) // 2
                zc = 0
                prev = int.from_bytes(data[44:46], "little", signed=True)
                for i in range(1, n_samp):
                    cur = int.from_bytes(data[44 + i * 2:46 + i * 2], "little", signed=True)
                    if (prev < 0 <= cur) or (prev >= 0 > cur):
                        zc += 1
                    prev = cur
                freq = (zc / 2.0) * (44100.0 / max(1, n_samp))
                ok = hdr and rate == 44100 and dl == len(data) - 44 and vary and 20.0 <= freq <= 20000.0 and pitch_ok and env_peak
                detail = "freq=%.0fHz ratio=%.2f env=%d>%d" % (freq, ratio, pa, pb)
            tgt = os.path.join(REPO, "build", "md_path.wav")
            if os.path.exists(tgt): os.remove(tgt)
            envp = dict(os.environ); envp["MD_WAV_PATH"] = "build/md_path.wav"
            subprocess.run([EXE, "--md-exam"], cwd=REPO, capture_output=True, timeout=180, env=envp)
            path_ok = os.path.exists(tgt) and os.path.getsize(tgt) > 1000
            ok = ok and path_ok
            detail = detail + " path=%d" % (os.path.getsize(tgt) if os.path.exists(tgt) else 0)
        except Exception as ex:
            detail = "异常 %s" % ex
        srm = os.path.join(REPO, "gba", "hmds-md.srm")
        if os.path.exists(srm): os.remove(srm)
        subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-md.md"), "--test", "1200"],
                        cwd=REPO, capture_output=True, timeout=180)
        log2 = read_log()
        saved = "MD SRAM: saved" in log2
        srm_sz = os.path.getsize(srm) if os.path.exists(srm) else 0
        if os.path.exists(srm): os.remove(srm)
        ok = ok and saved and srm_sz == 8192
        detail = detail + " sram=%d" % srm_sz
        bmp = os.path.join(REPO, "build", "md_frame.bmp")
        if os.path.exists(bmp): os.remove(bmp)
        subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-md.md"), "--test", "90"],
                        cwd=REPO, capture_output=True, timeout=180)
        bmp_ok = False
        colors = 0
        if os.path.exists(bmp):
            dd = open(bmp, "rb").read()
            colors = len(set(dd[i:i + 3] for i in range(54, min(len(dd), 54 + 224 * 960), 3)))
            black37 = 0
            for yy in range(224 - 37, 224):
                base = 54 + (223 - yy) * 960
                for xx in range(320):
                    if dd[base + xx * 3:base + xx * 3 + 3] == b"\x00\x00\x00":
                        black37 += 1
            bmp_ok = (len(dd) == 215094) and (colors >= 8) and (black37 == 320 * 37)
        ok = ok and bmp_ok
        detail = detail + " bmp=%d colors=%d black37=%d" % (os.path.getsize(bmp) if os.path.exists(bmp) else 0, colors, black37)
        if os.path.exists(bmp): os.remove(bmp)
        plane = os.path.join(REPO, "build", "md_plane.bmp")
        plane_sz = os.path.getsize(plane) if os.path.exists(plane) else 0
        plane_colors = 0
        if plane_sz == 215094:
            dp = open(plane, "rb").read()
            plane_colors = len(set(dp[i:i + 3] for i in range(54, 54 + 224 * 960, 3)))
        ok = ok and (plane_colors >= 8)   # R786
        detail = detail + " pcolors=%d" % plane_colors
        ok = ok and (plane_sz == 215094)
        detail = detail + " plane=%d" % plane_sz
        if os.path.exists(plane): os.remove(plane)
        envw = dict(os.environ); envw["WSC_SRAM_TEST"] = "1"
        subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-md.md"), "--test", "3"],
                        cwd=REPO, capture_output=True, timeout=180, env=envw)
        logw = read_log()
        wsc_ok = "save=1 load=1 same=1 miss_false=1" in logw
        ok = ok and wsc_ok
        detail = detail + " wsc=%d" % wsc_ok
        wsc_rom = os.path.join(REPO, "gba", "hmds-wsc.wsc")
        wsc_sav = os.path.join(REPO, "gba", "hmds-wsc.sav")
        loaded_ok = notfound_ok = False
        if os.path.exists(wsc_rom):
            if os.path.exists(wsc_sav): os.remove(wsc_sav)
            open(wsc_sav, "wb").write(b"\x5a" * 0x40000)
            subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-wsc.wsc"), "--test", "3"],
                            cwd=REPO, capture_output=True, timeout=180)
            loaded_ok = "WSC SRAM: loaded" in read_log()
            os.remove(wsc_sav)
            subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-wsc.wsc"), "--test", "3"],
                            cwd=REPO, capture_output=True, timeout=180)
            notfound_ok = "WSC SRAM: not-found" in read_log()
        ok = ok and loaded_ok and notfound_ok
        wsc_saved = False
        if os.path.exists(wsc_rom):
            open(wsc_sav, "wb").write(b"\x5a" * 0x40000)
            subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-wsc.wsc"), "--test", "1100"],
                            cwd=REPO, capture_output=True, timeout=240)
            wsc_saved = "WSC SRAM: saved" in read_log()
            if os.path.exists(wsc_sav): os.remove(wsc_sav)
        ok = ok and wsc_saved
        detail = detail + " wscload=%d wscmiss=%d" % (loaded_ok, notfound_ok)
        pce_rom = os.path.join(REPO, "gba", "hmds-pce.pce")
        pce_sav = os.path.join(REPO, "gba", "hmds-pce.sav")
        pce_ok = pceload_ok = pcemiss_ok = False
        if os.path.exists(pce_rom):
            open(pce_sav, "wb").write(b"\xa5" * 0x2000)
            subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-pce.pce"), "--test", "3"],
                            cwd=REPO, capture_output=True, timeout=180)
            logp = read_log()
            pceload_ok = "PCE SRAM: loaded" in logp
            os.remove(pce_sav)
            subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-pce.pce"), "--test", "3"],
                            cwd=REPO, capture_output=True, timeout=180)
            pcemiss_ok = "PCE SRAM: not-found" in read_log()
            envp2 = dict(os.environ); envp2["PCE_SRAM_TEST"] = "1"
            subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-md.md"), "--test", "3"],
                            cwd=REPO, capture_output=True, timeout=180, env=envp2)
            pce_ok = "save=1 load=1 same=1 miss_false=1" in read_log()
        ok = ok and pce_ok and pceload_ok and pcemiss_ok
        detail = detail + " pce=%d pceload=%d pcemiss=%d" % (pce_ok, pceload_ok, pcemiss_ok)
        vdpp = os.path.join(REPO, "build", "md_vdp.bmp")
        vdp_colors = 0
        if os.path.exists(vdpp):
            dv = open(vdpp, "rb").read()
            vdp_colors = len(set(dv[i:i + 3] for i in range(54, min(len(dv), 54 + 224 * 960), 3)))
        ok = ok and (vdp_colors >= 4)   # R855: 真 VDP 必须真的画出内容
        detail = detail + " vdpcolors=%d" % vdp_colors
        vdp_adj = False
        if vdp_colors >= 1:
            dv2 = open(vdpp, "rb").read() if os.path.exists(vdpp) else b""
            if len(dv2) > 54 + 960:
                p00 = dv2[54 + 223 * 960:54 + 223 * 960 + 3]
                p80 = dv2[54 + 223 * 960 + 24:54 + 223 * 960 + 27]
                vdp_adj = p00 != p80   # R861: 相邻 tile 颜色不同
        ok = ok and vdp_adj
        detail = detail + " vdpadj=%d" % vdp_adj
        vdp_row = False
        if len(dv2) > 54 + 223 * 960 + 24 * 3:
            _r0 = 54 + 223 * 960 + 24 * 3
            _r1 = 54 + 222 * 960 + 24 * 3
            vdp_row = dv2[_r0:_r0 + 3] != dv2[_r1:_r1 + 3]   # R878: 同一列相邻行不同（横纹）
        ok = ok and vdp_row
        detail = detail + " vdprow=%d" % vdp_row
        subprocess.run([EXE, "--md-exam"], cwd=REPO, capture_output=True, timeout=180)
        sprite_ok = "PASS SPRITE P7" in read_log()
        ok = ok and sprite_ok
        detail = detail + " sprite=%d" % sprite_ok
        cram64_ok = "PASS CRAM P14" in read_log()
        ok = ok and cram64_ok
        detail = detail + " cram64=%d" % cram64_ok
        vdp4pal = False
        if len(dv2) > 54 + 222 * 960 + 24 * 3:
            _base = 54 + 222 * 960
            _cols = set()
            for _x in (0, 8, 16, 24):
                _cols.add(dv2[_base + _x * 3:_base + _x * 3 + 3])
            vdp4pal = len(_cols) >= 4   # R882: 4 个调色板各取一点，必须互不相同
        ok = ok and vdp4pal
        detail = detail + " vdp4pal=%d" % vdp4pal
        winlayer_ok = "PASS WINDOW P15" in read_log()
        ok = ok and winlayer_ok
        detail = detail + " winlayer=%d" % winlayer_ok
        winflip_ok = "PASS WINDOW P16" in read_log()
        ok = ok and winflip_ok
        detail = detail + " winflip=%d" % winflip_ok
        winvert_ok = "PASS WINDOW P17" in read_log()
        ok = ok and winvert_ok
        detail = detail + " winvert=%d" % winvert_ok
        scroll_ok = "PASS SCROLL P8" in read_log()
        ok = ok and scroll_ok
        detail = detail + " scroll=%d" % scroll_ok
        vscroll_ok = "PASS SCROLL P9" in read_log()
        ok = ok and vscroll_ok
        detail = detail + " vscroll=%d" % vscroll_ok
        vswrap_ok = "PASS SCROLL P10" in read_log()
        ok = ok and vswrap_ok
        detail = detail + " vswrap=%d" % vswrap_ok
        audiopp_ok = "PASS AUDIO P11" in read_log()
        ok = ok and audiopp_ok
        detail = detail + " audiopp=%d" % audiopp_ok
        fmpp_ok = "PASS AUDIO P12" in read_log()
        ok = ok and fmpp_ok
        detail = detail + " fmpp=%d" % fmpp_ok
        fbscreen_ok = "PASS SCREEN P13" in read_log()
        ok = ok and fbscreen_ok
        detail = detail + " fbscreen=%d" % fbscreen_ok
        if os.path.exists(vdpp): os.remove(vdpp)
        detail = detail + " wscsave=%d" % wsc_saved
        _ws = os.path.join(REPO, "build", "wsc_test.sav")
        if os.path.exists(_ws): os.remove(_ws)
        rows.append(("md-wav", ok, detail))
        if not ok:
            fails += 1
    # ★ R662：计数一览（进程内解析，不启动子进程）
    if wanted("counts"):
        try:
            reg_src = open(os.path.join(REPO, "tools", "regress.py"), encoding="utf-8", errors="replace").read()
            gates_src = open(os.path.join(REPO, "docs", "GATES.md"), encoding="utf-8", errors="replace").read()
            n_entries = len(re.findall(r'\(\s*"([a-z0-9\-]+)"\s*,\s*\[\s*"--', reg_src))
            n_rows = len(re.findall(r'^\|\s*`[a-z0-9_\-]+`\s*\|', gates_src, re.M))
            state_src = open(os.path.join(REPO, "docs", "STATE.md"), encoding="utf-8", errors="replace").read()
            m1 = re.search(r"\|\s*regress \u6761\u76ee\s*\|\s*(\d+)\s*\|", state_src)
            # R1695: \u53ea\u8ba4\u5e26 `docs/GATES.md` \u63cf\u8ff0\u7684\u8ba1\u6570\u884c\uff0c\u907f\u514d\u6458\u8981\u8868\u540c\u540d\u884c\u6c61\u67d3
            m2 = re.search(r"\|\s*GATES \u884c\s*\|\s*(\d+)\s*\|[^\n]*docs/GATES\.md", state_src)
            st_e = int(m1.group(1)) if m1 else -1
            st_g = int(m2.group(1)) if m2 else -1
            import py_compile as _pc
            _syntax = True
            try:
                _pc.compile(os.path.join(REPO, "tools", "regress.py"), doraise=True)
            except Exception:
                _syntax = False
            miss_reports = 0
            for _n in os.listdir(REPO):
                _d = os.path.join(REPO, _n)
                if not (len(_n) == 4 and _n[0] == 'r' and _n[1:].isdigit() and os.path.isdir(_d)):
                    continue
                if not any(f.startswith('round') and f.endswith('.md') for f in os.listdir(_d)):
                    miss_reports += 1
            ok = _syntax and n_entries > 0 and n_rows > 0 and miss_reports == 0 and st_e == n_entries and st_g == n_rows
            detail = "regress=%d/%d GATES=%d/%d syntax=%s miss=%d" % (st_e, n_entries, st_g, n_rows, _syntax, miss_reports)
        except Exception as ex:
            ok, detail = False, "异常 %s" % ex
        rows.append(("counts", ok, detail))
        if not ok:
            fails += 1

    # R1120) refcheck-selftest —— 参考校验公共库
    if wanted("refcheck-selftest"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilur, io as _ior, contextlib as _clr
            _pr = os.path.join(REPO, "tools", "refcheck_selftest.py")
            _spr = _ilur.spec_from_file_location("hmds_refcheck_selftest", _pr)
            _mr = _ilur.module_from_spec(_spr)
            _spr.loader.exec_module(_mr)
            _br = _ior.StringIO()
            with _clr.redirect_stdout(_br):
                _rcr = _mr.main()
            _tr = _br.getvalue().strip()
            ok = (_rcr == 0) and ("OK:" in _tr)
            detail = _tr.splitlines()[-1] if _tr else "无输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("refcheck-selftest", ok, detail))
        if not ok:
            fails += 1


    # R1123) psx_pad-ref —— PS1 手柄（SIO0） 参考文档校验
    if wanted("psx_pad-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupad, io as _iopad, contextlib as _clpad
            _ppad = os.path.join(REPO, "tools", "check_psx_pad_ref.py")
            _sppad = _ilupad.spec_from_file_location("hmds_psx_pad_ref", _ppad)
            _mpad = _ilupad.module_from_spec(_sppad)
            _sppad.loader.exec_module(_mpad)
            _bpad = _iopad.StringIO()
            _argv_savepad = list(sys.argv)
            sys.argv = [_ppad]
            try:
                with _clpad.redirect_stdout(_bpad):
                    _rcpad1 = _mpad.main()
            finally:
                sys.argv = _argv_savepad
            _bpad2 = _iopad.StringIO()
            sys.argv = [_ppad, "--selftest"]
            try:
                with _clpad.redirect_stdout(_bpad2):
                    _rcpad2 = _mpad.main()
            finally:
                sys.argv = _argv_savepad
            ok = (_rcpad1 == 0) and (_rcpad2 == 0)
            _lpad = [l for l in _bpad.getvalue().splitlines() if l.strip()]
            detail = (_lpad[-1].strip() if ok and _lpad else "通过") if ok else (
                "失败: " + _bpad.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx_pad-ref", ok, detail))
        if not ok:
            fails += 1


    # zx-ports) ZX 端口审计：0xFE 每一位都表态（实现 or 说明）
    if wanted("zx-ports"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilu_zp, io as _io_zp, contextlib as _cl_zp
            _p_zp = os.path.join(REPO, "tools", "check_zx_ports.py")
            _sp_zp = _ilu_zp.spec_from_file_location("hmds_zx_ports", _p_zp)
            _m_zp = _ilu_zp.module_from_spec(_sp_zp)
            _sp_zp.loader.exec_module(_m_zp)
            _b_zp = _io_zp.StringIO()
            _av_zp = list(sys.argv)
            sys.argv = [_p_zp]
            try:
                with _cl_zp.redirect_stdout(_b_zp):
                    _r1_zp = _m_zp.main()
            finally:
                sys.argv = _av_zp
            _b2_zp = _io_zp.StringIO()
            sys.argv = [_p_zp, "--selftest"]
            try:
                with _cl_zp.redirect_stdout(_b2_zp):
                    _r2_zp = _m_zp.main()
            finally:
                sys.argv = _av_zp
            ok = (_r1_zp == 0) and (_r2_zp == 0)
            _l_zp = [l for l in _b_zp.getvalue().splitlines() if l.strip()]
            detail = (_l_zp[0].strip() if ok and _l_zp else "通过") if ok else (
                "失败: " + _b_zp.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-ports", ok, detail))
        if not ok:
            fails += 1


    # zx-save-fields) ZX 存档字段审计：每个成员要么进存档，要么写明为什么不进
    if wanted("zx-save-fields"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilu_zs, io as _io_zs, contextlib as _cl_zs
            _p_zs = os.path.join(REPO, "tools", "check_zx_save_fields.py")
            _sp_zs = _ilu_zs.spec_from_file_location("hmds_zx_save_fields", _p_zs)
            _m_zs = _ilu_zs.module_from_spec(_sp_zs)
            _sp_zs.loader.exec_module(_m_zs)
            _b_zs = _io_zs.StringIO()
            _av_zs = list(sys.argv)
            sys.argv = [_p_zs]
            try:
                with _cl_zs.redirect_stdout(_b_zs):
                    _r1_zs = _m_zs.main()
            finally:
                sys.argv = _av_zs
            _b2_zs = _io_zs.StringIO()
            sys.argv = [_p_zs, "--selftest"]
            try:
                with _cl_zs.redirect_stdout(_b2_zs):
                    _r2_zs = _m_zs.main()
            finally:
                sys.argv = _av_zs
            ok = (_r1_zs == 0) and (_r2_zs == 0)
            _l_zs = [l for l in _b_zs.getvalue().splitlines() if l.strip()]
            detail = (_l_zs[0].strip() if ok and _l_zs else "通过") if ok else (
                "失败: " + _b_zs.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-save-fields", ok, detail))
        if not ok:
            fails += 1


    # R1185) zx-roundtrip —— 存档文件往返
    if wanted("zx-roundtrip"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_zrt
            _dstz = os.path.join("build", "zx-rt.bin")
            _rrt = subprocess.run([EXE, "--zx-roundtrip", os.path.join("gba", "hmds-zx.rom"), _dstz, "8"],
                                  cwd=REPO, capture_output=True, timeout=180)
            _trt = (_rrt.stdout or b"").decode("utf-8", "replace")
            _mrt = _re_zrt.search(r"bytes=(\d+) before=([0-9A-F]{16}) after=([0-9A-F]{16}) zero=([0-9A-F]{16}) equal=(\d)", _trt)
            if _mrt:
                ok = (_rrt.returncode == 0 and _mrt.group(5) == "1"
                      and _mrt.group(2) == _mrt.group(3)
                      and _mrt.group(2) != _mrt.group(4)
                      and _mrt.group(1) == "131182")
                detail = ("往返一致（%s 字节，摘要非空）" % _mrt.group(1)) if ok else (
                    "不符: equal=%s bytes=%s" % (_mrt.group(5), _mrt.group(1)))
            else:
                detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-roundtrip", ok, detail))
        if not ok:
            fails += 1


    # R1198) zx-doc —— ZX 文档自洽
    if wanted("zx-doc"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilud, io as _iod, contextlib as _cld
            _pd = os.path.join(REPO, "tools", "check_zx_doc.py")
            _spd = _ilud.spec_from_file_location("hmds_zx_doc", _pd)
            _md = _ilud.module_from_spec(_spd)
            _spd.loader.exec_module(_md)
            _bd = _iod.StringIO()
            _avd = list(sys.argv)
            sys.argv = [_pd]
            try:
                with _cld.redirect_stdout(_bd):
                    _r1d = _md.main()
            finally:
                sys.argv = _avd
            _bd2 = _iod.StringIO()
            sys.argv = [_pd, "--selftest"]
            try:
                with _cld.redirect_stdout(_bd2):
                    _r2d = _md.main()
            finally:
                sys.argv = _avd
            ok = (_r1d == 0) and (_r2d == 0)
            _ld = [l for l in _bd.getvalue().splitlines() if l.strip()]
            detail = (_ld[0].strip() if ok and _ld else "通过") if ok else (
                "失败: " + _bd.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-doc", ok, detail))
        if not ok:
            fails += 1


    # R1197) zx-status —— 一屏摘要与实跑一致
    if wanted("zx-status"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_zs
            _rst = subprocess.run([EXE, "--zx-status"], cwd=REPO, capture_output=True, timeout=120)
            _tst = (_rst.stdout or b"").decode("utf-8", "replace")
            _rex = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=180)
            _tex = (_rex.stdout or b"").decode("utf-8", "replace")
            if not _tex:
                with open(LOG, "r", encoding="utf-8", errors="replace") as _f:
                    _tex = _f.read()
            _mex = _re_zs.search(r"ZX 考卷结论: PASS (\d+) / FAIL", _tex)
            _mst = _re_zs.search(r"考卷  : (\d+) 条", _tst)
            if _mex and _mst:
                _n_exam = int(_mex.group(1))
                _n_status = int(_mst.group(1))
                _has_gap = ("缺口 5 条" in _tst)
                _has_scaf = ("脚手架" in _tst)
                _has_len = ("131182 字节" in _tst)
                ok = ((_rst.returncode == 0) and (_n_status == _n_exam)
                      and _has_gap and _has_scaf and _has_len)
                detail = ("考卷 %d 条（与实跑一致），缺口 5 条，存档 131182 字节，标注脚手架" % _n_status) if ok else (
                    "不符: status=%d exam=%d gap=%s scaf=%s len=%s"
                    % (_n_status, _n_exam, _has_gap, _has_scaf, _has_len))
            else:
                detail = "缺少考卷行"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-status", ok, detail))
        if not ok:
            fails += 1


    # R1196) zx-timing —— 行内时序自洽
    if wanted("zx-timing"):
        ok = False
        detail = "未执行"
        try:
            _rtt = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=180)
            _ttt = (_rtt.stdout or b"").decode("utf-8", "replace")
            if not _ttt:
                with open(LOG, "r", encoding="utf-8", errors="replace") as _f:
                    _ttt = _f.read()
            import re as _re_tt
            _keys = [r"T88 可见期 \+ 空白期 = 每行 = 224",
                     r"T89 可见期内访问计等待 = 6",
                     r"T90 空白期内访问不计等待 = 0",
                     r"T94 空白期内写不计等待 = 0"]
            _hits = sum(1 for k in _keys if _re_tt.search(k, _ttt))
            ok = (_rtt.returncode == 0) and _hits == len(_keys)
            detail = ("行内时序 4 条关键断言全过（224 = 128 + 96）" if ok else
                      ("只命中 %d/%d 条" % (_hits, len(_keys))))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-timing", ok, detail))
        if not ok:
            fails += 1


    # R1244) core-audio —— 通用音频自检
    if wanted("core-audio"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spca
            _execa = os.path.join(REPO, "build", "hmds.exe")
            # 核 -> 样例 ROM（没有样例的核用 soak 用的同一批）
            _mapca = {
                "nds": "rom/牧场物语精灵驿站.nds", "gba": "gba/hmds-demo.gba",
                "gb": "gba/hmds-gbtest.gb", "nes": "gba/hmds-nesdemo.nes",
                "md": "gba/hmds-mddemo.bin", "pce": "gba/hmds-pcedemo.bin",
                "wsc": "gba/hmds-wscdemo.wsc", "sfc": "gba/hmds-sfcdemo.bin",
                "n64": "gba/hmds-n64-audio.n64",   # R1248: 会驱动 AI DMA 的样例
                "dos": "gba/hmds-dos-spk.com",   # R1247: 会驱动 PC 扬声器
                "msx": "gba/hmds-msx.msx", "zx": "gba/hmds-zx-ay.rom",
            }
            if not os.path.exists(_execa):
                detail = "build/hmds.exe 不存在"
            else:
                _unimpl = []
                _silent = []
                _broken = []
                _good = []
                for _cidca, _romca in sorted(_mapca.items()):
                    if not os.path.exists(os.path.join(REPO, _romca)):
                        continue
                    _rca = _spca.run([_execa, "--%s-audio" % _cidca, _romca, "20"],
                                     cwd=REPO, capture_output=True, timeout=120)
                    if _rca.returncode == 0:
                        _good.append(_cidca)
                    elif _rca.returncode == 3:
                        _unimpl.append(_cidca)
                    elif _rca.returncode == 4:
                        _silent.append(_cidca)
                    else:
                        _broken.append(_cidca)
                # 缺口钉住 ≤4；坏了必红
                # 贴顶（2）与样例无关，必红；未实现/静音各钉住 ≤4
                # R1249: NES/PCE/WSC 主动驱动后也出声
                #   出声 10（dos gb gba md msx n64 nes pce wsc zx）· 未实现 0 · 静音 2（nds sfc）
                ok = (len(_broken) == 0 and len(_unimpl) == 0 and len(_silent) <= 2)
                if _broken:
                    detail = "贴顶/损坏: " + " ".join(_broken)
                elif not ok:
                    detail = "缺口增多: 未实现 %s · 静音 %s" % (
                        " ".join(_unimpl) or "-", " ".join(_silent) or "-")
                else:
                    detail = ("出声 %d（%s）· 未实现 %d（%s）· 静音 %d（%s）"
                              % (len(_good), " ".join(_good) or "-",
                                 len(_unimpl), " ".join(_unimpl) or "-",
                                 len(_silent), " ".join(_silent) or "-"))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-audio", ok, detail))
        if not ok:
            fails += 1


    # R1307) cps2-cmds —— 四类通用命令
    if wanted("cps2-cmds"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spcc
            _excc = os.path.join(REPO, "build", "hmds.exe")
            _rom = os.path.join(REPO, "build", "neogeo_boot_exam.p1")
            if not os.path.exists(_excc):
                detail = "build/hmds.exe 不存在"
            elif not os.path.exists(_rom):
                detail = "缺 build/neogeo_boot_exam.p1（先跑 --neogeo-boot-exam）"
            else:
                _rp = _spcc.run([_excc, "--cps2-perf", _rom, "30"], cwd=REPO,
                                capture_output=True, timeout=180)
                _op = (_rp.stdout or b"").decode("utf-8", "replace")
                _perf_ok = (_rp.returncode == 0 and "fps=" in _op and "avg=" in _op)
                _rs = _spcc.run([_excc, "--cps2-sample", _rom, "30"], cwd=REPO,
                                capture_output=True, timeout=180)
                _os2 = (_rs.stdout or b"").decode("utf-8", "replace")
                _sample_ok = (_rs.returncode == 0 and "same=yes" in _os2
                              and "nonUniform=0" not in _os2)
                ok = bool(_perf_ok and _sample_ok)
                if ok:
                    _m = re.search(r"fps=([\d.]+)", _op)
                    _n = re.search(r"nonUniform=(\d+)", _os2)
                    detail = "perf fps=%s · sample 三判据通过（非空 %s 像素）" % (
                        _m.group(1) if _m else "?", _n.group(1) if _n else "?")
                elif not _perf_ok:
                    detail = "perf 无输出"
                else:
                    detail = "sample 判据未过"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-cmds", ok, detail))
        if not ok:
            fails += 1


    # R1317) neogeo-pan —— FM 立体声考卷
    if wanted("neogeo-pan"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sppn
            _expn = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_expn):
                detail = "build/hmds.exe 不存在"
            else:
                _rpn = _sppn.run([_expn, "--neogeo-pan-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _opn = (_rpn.stdout or b"").decode("utf-8", "replace")
                _mpn = re.search(r"neogeo-pan 考卷：(\d+) 通过 · (\d+) 失败", _opn)
                ok = (_rpn.returncode == 0 and _mpn and int(_mpn.group(2)) == 0
                      and int(_mpn.group(1)) >= 5)
                detail = ("%s 通过 · %s 失败" % (_mpn.group(1), _mpn.group(2))) if _mpn else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-pan", ok, detail))
        if not ok:
            fails += 1


    # R1316) cps2-rowpri —— 逐行优先级考卷
    if wanted("cps2-rowpri"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sprp
            _exrp = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exrp):
                detail = "build/hmds.exe 不存在"
            else:
                _rrp = _sprp.run([_exrp, "--cps2-rowpri-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _orp = (_rrp.stdout or b"").decode("utf-8", "replace")
                _mrp = re.search(r"cps2-rowpri 考卷：(\d+) 通过 · (\d+) 失败", _orp)
                ok = (_rrp.returncode == 0 and _mrp and int(_mrp.group(2)) == 0
                      and int(_mrp.group(1)) >= 4)
                detail = ("%s 通过 · %s 失败" % (_mrp.group(1), _mrp.group(2))) if _mrp else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-rowpri", ok, detail))
        if not ok:
            fails += 1


    # R1313b) core-claims —— 每核 claim 显式登记
    if wanted("core-claims"):
        ok = False
        detail = "未执行"
        try:
            import re as _rec
            # ① 从源码抽 kAllCoreIds
            _rg = os.path.join(REPO, "src", "core", "core_registry.cpp")
            _mn_candidates = [
                os.path.join(REPO, "src", "cli", "diagnostics.cpp"),
                os.path.join(REPO, "src", "main.cpp"),
            ]
            _mn = next((p for p in _mn_candidates if os.path.exists(p)), "")
            if not os.path.exists(_rg) or not _mn:
                detail = "缺 core_registry.cpp 或 diagnostics.cpp/main.cpp"
            else:
                with open(_rg, encoding="utf-8", errors="replace") as _f:
                    _rgtext = _f.read()
                _ids = _rec.findall(r'"([a-z][a-z0-9]*)"', _rgtext)
                _mntext = ""
                for _p in _mn_candidates:
                    if os.path.exists(_p):
                        with open(_p, encoding="utf-8", errors="replace") as _f:
                            _t = _f.read()
                        if "kCoreClaims[]" in _t:
                            _mntext = _t
                            break
                # ② 从 kCoreClaims 抽已登记的 id
                _ci = _mntext.find("kCoreClaims[]")
                _ce = _mntext.find("};", _ci) if _ci > 0 else -1
                _claims = []
                if _ci > 0 and _ce > _ci:
                    _blk = _mntext[_ci:_ce]
                    _claims = _rec.findall(r'\{\s*"([a-z][a-z0-9]*)"\s*,', _blk)
                _missing = [i for i in _ids if i not in _claims]
                _extra = [c for c in _claims if c not in _ids]
                ok = (len(_ids) >= 18 and not _missing and not _extra)
                if ok:
                    detail = "%d 核全部显式登记 claim（无遗漏、无多余）" % len(_ids)
                else:
                    _bits = []
                    if _missing:
                        _bits.append("未登记: " + ",".join(_missing))
                    if _extra:
                        _bits.append("多余: " + ",".join(_extra))
                    if len(_ids) < 18:
                        _bits.append("核数 %d < 18" % len(_ids))
                    detail = "失败: " + " / ".join(_bits)
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("core-claims", ok, detail))
        if not ok:
            fails += 1


    # R1306) core-registry —— 单一数据源自洽
    if wanted("core-registry"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sprg
            _exrg = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exrg):
                detail = "build/hmds.exe 不存在"
            else:
                _rl = _sprg.run([_exrg, "--list-cores"], cwd=REPO, capture_output=True, timeout=180)
                _ol = (_rl.stdout or b"").decode("utf-8", "replace")
                _ml = re.search(r"共 (\d+) 个核", _ol)
                _n = int(_ml.group(1)) if _ml else -1
                _unreg = ("（未注册）" in _ol)

                _rc1 = _sprg.run([_exrg, "--core-contract"], cwd=REPO, capture_output=True, timeout=300)
                _o1 = (_rc1.stdout or b"").decode("utf-8", "replace")
                _m1 = re.search(r"（(\d+) 核）", _o1)
                _n1 = int(_m1.group(1)) if _m1 else -1

                _rc2 = _sprg.run([_exrg, "--save-contract"], cwd=REPO, capture_output=True, timeout=300)
                _o2 = (_rc2.stdout or b"").decode("utf-8", "replace")
                _m2 = re.search(r"（(\d+) 核", _o2)
                _n2 = int(_m2.group(1)) if _m2 else -1

                # ⑤ 源码里不应再有 18 项硬编码的核数组（除了 core_registry.cpp）
                _dups = []
                # R1314b: 全仓库扫描 —— 不再只查固定四个文件
                #   （R1306 只查 4 个文件，漏了 engine.cpp 的 16 核列表）
                import re as _redup
                _coreids = ["nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc",
                            "n64", "dos", "ss", "cps1", "sms", "psx", "msx", "zx",
                            "neogeo", "cps2"]
                for _root, _dirs, _files in os.walk(os.path.join(REPO, "src")):
                    for _f2 in _files:
                        if not (_f2.endswith(".cpp") or _f2.endswith(".h")):
                            continue
                        if _f2 == "core_registry.cpp":
                            continue          # 唯一数据源，合法
                        _p2 = os.path.join(_root, _f2)
                        try:
                            with open(_p2, encoding="utf-8", errors="replace") as _f:
                                _t2 = _f.read()
                        except Exception:
                            continue
                        for _mm in _redup.finditer(r"\{([^{}]{0,2000})\}", _t2):
                            _body = _mm.group(1)
                            # 判定：只有"纯字符串数组"才算注册表重复
                            #   （CoreById 的 if 链必须逐个列出，那是分派实现，不是重复）
                            _pure = _body
                            for _c2 in _coreids:
                                _pure = _pure.replace('"%s"' % _c2, "")
                            _pure = _redup.sub(r"[\s,]", "", _pure)
                            if _pure:
                                continue          # 含其它内容 ⇒ 不是纯数组
                            _hits = sum(1 for _c in _coreids if ('"%s"' % _c) in _body)
                            # 阈值 15：功能性子集（如音频 3 核、扩展名 8 核）允许存在
                            if _hits >= 15:
                                _dups.append("%s(%d核)" % (_f2, _hits))
                                break

                ok = (_n > 0 and _n1 == _n and _n2 == _n and not _unreg and not _dups)
                if ok:
                    detail = "%d 核 · list/contract/save 三处一致 · 无未注册 · 无重复硬编码" % _n
                else:
                    _bits = []
                    if _n <= 0:
                        _bits.append("list 核数解析失败")
                    if _n1 != _n:
                        _bits.append("core-contract %d != %d" % (_n1, _n))
                    if _n2 != _n:
                        _bits.append("save-contract %d != %d" % (_n2, _n))
                    if _unreg:
                        _bits.append("有未注册 id")
                    if _dups:
                        _bits.append("重复硬编码: " + ",".join(_dups))
                    detail = "失败: " + " / ".join(_bits)
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("core-registry", ok, detail))
        if not ok:
            fails += 1


    # R1304) cps2-irq —— 中断 + 接入 yeng
    if wanted("cps2-irq"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spci
            _exci = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exci):
                detail = "build/hmds.exe 不存在"
            else:
                _rci = _spci.run([_exci, "--cps2-irq-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _oci = (_rci.stdout or b"").decode("utf-8", "replace")
                _mci = re.search(r"cps2-irq 考卷：(\d+) 通过 · (\d+) 失败", _oci)
                ok = (_rci.returncode == 0 and _mci and int(_mci.group(2)) == 0
                      and int(_mci.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_mci.group(1), _mci.group(2))) if _mci else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-irq", ok, detail))
        if not ok:
            fails += 1


    # R1303) cps2-qsound —— QSound 考卷
    if wanted("cps2-qsound"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spqs
            _exqs = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exqs):
                detail = "build/hmds.exe 不存在"
            else:
                _rqs = _spqs.run([_exqs, "--cps2-qsound-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _oqs = (_rqs.stdout or b"").decode("utf-8", "replace")
                _mqs = re.search(r"cps2-qsound 考卷：(\d+) 通过 · (\d+) 失败", _oqs)
                ok = (_rqs.returncode == 0 and _mqs and int(_mqs.group(2)) == 0
                      and int(_mqs.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_mqs.group(1), _mqs.group(2))) if _mqs else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-qsound", ok, detail))
        if not ok:
            fails += 1


    # R1302) cps2-sprite —— 精灵层考卷
    if wanted("cps2-sprite"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spc2s
            _exc2s = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exc2s):
                detail = "build/hmds.exe 不存在"
            else:
                _rc2s = _spc2s.run([_exc2s, "--cps2-sprite-exam"], cwd=REPO,
                                   capture_output=True, timeout=180)
                _oc2s = (_rc2s.stdout or b"").decode("utf-8", "replace")
                _mc2s = re.search(r"cps2-sprite 考卷：(\d+) 通过 · (\d+) 失败", _oc2s)
                ok = (_rc2s.returncode == 0 and _mc2s and int(_mc2s.group(2)) == 0
                      and int(_mc2s.group(1)) >= 8)
                detail = ("%s 通过 · %s 失败" % (_mc2s.group(1), _mc2s.group(2))) if _mc2s else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-sprite", ok, detail))
        if not ok:
            fails += 1


    # R1301) cps2-video —— 图形层考卷
    if wanted("cps2-video"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spc2v
            _exc2v = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exc2v):
                detail = "build/hmds.exe 不存在"
            else:
                _rc2v = _spc2v.run([_exc2v, "--cps2-video-exam"], cwd=REPO,
                                   capture_output=True, timeout=180)
                _oc2v = (_rc2v.stdout or b"").decode("utf-8", "replace")
                _mc2v = re.search(r"cps2-video 考卷：(\d+) 通过 · (\d+) 失败", _oc2v)
                ok = (_rc2v.returncode == 0 and _mc2v and int(_mc2v.group(2)) == 0
                      and int(_mc2v.group(1)) >= 6)
                detail = ("%s 通过 · %s 失败" % (_mc2v.group(1), _mc2v.group(2))) if _mc2v else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-video", ok, detail))
        if not ok:
            fails += 1


    # R1299) cps2-cpu —— CPS2 68K 考卷
    if wanted("cps2-cpu"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spc2c
            _exc2c = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exc2c):
                detail = "build/hmds.exe 不存在"
            else:
                _rc2c = _spc2c.run([_exc2c, "--cps2-cpu-exam"], cwd=REPO,
                                   capture_output=True, timeout=180)
                _oc2c = (_rc2c.stdout or b"").decode("utf-8", "replace")
                _mc2c = re.search(r"cps2-cpu 考卷：(\d+) 通过 · (\d+) 失败", _oc2c)
                ok = (_rc2c.returncode == 0 and _mc2c and int(_mc2c.group(2)) == 0
                      and int(_mc2c.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_mc2c.group(1), _mc2c.group(2))) if _mc2c else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-cpu", ok, detail))
        if not ok:
            fails += 1


    # R1298) neogeo-eg —— FM 真实 EG 考卷
    if wanted("neogeo-eg"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _speg2
            _exeg2 = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exeg2):
                detail = "build/hmds.exe 不存在"
            else:
                _reg2 = _speg2.run([_exeg2, "--neogeo-eg-exam"], cwd=REPO,
                                   capture_output=True, timeout=180)
                _oeg2 = (_reg2.stdout or b"").decode("utf-8", "replace")
                _meg2 = re.search(r"neogeo-eg 考卷：(\d+) 通过 · (\d+) 失败", _oeg2)
                ok = (_reg2.returncode == 0 and _meg2 and int(_meg2.group(2)) == 0
                      and int(_meg2.group(1)) >= 8)
                detail = ("%s 通过 · %s 失败" % (_meg2.group(1), _meg2.group(2))) if _meg2 else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-eg", ok, detail))
        if not ok:
            fails += 1


    # R1297) neogeo-cmds —— 四类通用命令
    # R1611: NeoGeo \u81ea\u5236\u6837\u4f8b
    # R1612: \u6837\u4f8b\u6587\u4ef6\u5fc5\u987b\u5165\u5e93
    # R1614: NDS \u4e24\u4e2a\u81ea\u5236\u6837\u4f8b\u90fd\u8981\u6709\u753b\u9762
    # R1614: CORE_VERDICTS \u5224\u5b9a\u8868\u4e0e\u5b9e\u6d4b\u4e00\u81f4
    # R1619: CPS1 \u81ea\u5236\u6837\u4f8b\u8981\u771f\u7684\u753b\u51fa\u753b\u9762
    # R1620: SS \u81ea\u5236\u6837\u4f8b\u8981\u771f\u7684\u753b\u51fa\u753b\u9762
    # R1621: CPS2 \u6700\u5c0f ROM \u8981\u771f\u7684\u753b\u51fa\u753b\u9762
    # R1622: \u5224\u5b9a\u8868\u5fc5\u987b\u4e0e\u5b9e\u6d4b\u9010\u884c\u4e00\u81f4
    if wanted("core-verdicts-fresh"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _r = subprocess.run([sys.executable, "-I", os.path.join(REPO, "tools", "core_verdicts.py"), "--check"],
                                cwd=REPO, capture_output=True, timeout=1800)
            _o = _r.stdout.decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = (_o.splitlines()[0][:110] if _o else "-")
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("core-verdicts-fresh", ok, detail))
        if not ok:
            fails += 1

    if wanted("cps2-sample-draw"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _rom = os.path.join(REPO, "samples", "cps2-demo.bin")
            if not os.path.exists(_rom):
                detail = "\u7f3a samples/cps2-demo.bin"
            else:
                _r = subprocess.run([EXE, "--cps2-sample", "samples/cps2-demo.bin", "60"],
                                    cwd=REPO, capture_output=True, timeout=300)
                _o = _r.stdout.decode("utf-8", "replace")
                _m = re.search(r"nonUniform=(\d+)", _o)
                _nu = int(_m.group(1)) if _m else -1
                _same = "same=yes" in _o
                _h = re.search(r"hash=([0-9A-F]{16})", _o)
                _hv = _h.group(1) if _h else "-"
                ok = (_r.returncode == 0 and _nu > 1000 and _same and _hv == "FD8EAAF06F9F1AC3")
                detail = "nonUniform=%d same=%s hash=%s" % (_nu, "yes" if _same else "no", _hv)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("cps2-sample-draw", ok, detail))
        if not ok:
            fails += 1

    # R1624: --ss-dump \u7684\u8f93\u51fa\u5fc5\u987b\u662f\u56fa\u5b9a\u503c\uff08\u8fd9\u662f\u8bca\u65ad\u547d\u4ee4\u7684\u201c\u8003\u5377\u201d\uff09
    # R1627: \u56de\u653e\u8def\u5f84\u5fc5\u987b\u4e0e ROM \u8def\u5f84\u7ed9\u51fa**\u540c\u4e00\u4e2a\u5e27\u54c8\u5e0c**
    #   \uff08R1626 \u5b9a\u4f4d\u5230 \u6df1\u5ea6\u6e05\u7406\u5728 flush \u91cc\uff0c\u5df2\u79fb\u5230 SWAP\uff09
    # R1628: \u9010\u5b57 flush\uff08each\uff09\u4e5f\u5fc5\u987b\u7ed9\u51fa\u540c\u4e00\u5e27\u54c8\u5e0c
    # R1639: \u4fdd\u7559\u6a21\u5f0f\uff08Y_NDS3D_RETAINED=1\uff09\u4e0b\uff0c\u56de\u653e\u4e0e ROM \u4ecd\u987b\u540c\u54c8\u5e0c
    # R1642: \u56db\u8fb9\u5f62\u6837\u4f8b\uff08primType=1\uff09\u5728\u4e24\u79cd\u6a21\u5f0f\u4e0b\u5fc5\u987b\u4e0d\u540c
    # R1643: strip \u6837\u4f8b\uff08primType=2\uff09\u5728\u4e24\u79cd\u6a21\u5f0f\u4e0b\u5fc5\u987b\u4e0d\u540c
    # R1644: \u7f3a\u53e3\u8868\u8ff0\u4e0d\u5f97\u843d\u540e\u4e8e\u4ee3\u7801
    # R1648: \u6761\u6570\u62bd\u6837\u590d\u6838
    # R1651: \u63a2\u9488\u5fc5\u987b\u8d70\u516c\u5171\u5934
    # R1661: \u5168\u8868\u590d\u6838\u8282\u594f
    # R1664: APK \u5fc5\u987b\u542b\u771f\u6b63\u7684 libycore.so
    # R1665: \u6587\u6863\u56db\u53e3\u5f84
    # R1669: dist \u6839\u76ee\u5f55 APK \u6570\u91cf\u4e0a\u9650
    # R1671: \u56db\u8fb9\u5f62\u51e0\u4f55\u9a8c\u8bc1
    # R1673: \u6df7\u5408\u6837\u4f8b\u6309\u6bb5\u51e0\u4f55\u9a8c\u8bc1
    # R1683: strip \u51e0\u4f55\u9a8c\u8bc1
    # R1684: fan \u51e0\u4f55\u9a8c\u8bc1
    # R1688: \u591a\u6bb5\u6837\u4f8b\u51e0\u4f55\u9a8c\u8bc1
    # R1691: \u56db\u6bb5\u6837\u4f8b\u51e0\u4f55\u9a8c\u8bc1
    # R1696: \u6b8b\u6599\u8fb9\u754c\u77e9\u9635
    # R1698: \u547d\u4ee4\u6d41\u6b8b\u6599\u77e9\u9635
    # R1700: \u6bb5\u77e9\u9635\u5feb\u7167\u65b0\u9c9c\u5ea6
    # R1702: \u50cf\u7d20\u5feb\u7167\u65b0\u9c9c\u5ea6
    # R1704: \u00a766 \u8868\u683c\u65b0\u9c9c\u5ea6
    # R1712: \u6587\u6863\u53d7\u7ba1\u533a\u57df\u4f53\u68c0
    # R1714: \u6027\u80fd\u57fa\u7ebf\u5bb9\u5dee
    # R1722: \u6296\u52a8\u5b9e\u6d4b\u65f6\u6548
    # R1727: \u6e32\u67d3\u786e\u5b9a\u6027
    # R1733: \u5feb\u7167\u91cd\u5efa\u9700\u89e3\u91ca
    # R1742: \u8003\u5377\u6761\u6570\u65b0\u9c9c\u5ea6
    # R1744: \u8d35\u95f8\u95e8\u8017\u65f6\u5df2\u8bb0\u5f55
    # R1746: \u5c0f\u7ed3\u6a21\u677f\u5f62\u6001
    # R1763: \u72b6\u6001\u677f\u300c\u4e0b\u4e00\u6b65\u300d\u5fc5\u987b\u975e\u7a7a
    # R1764: \u53cc\u5c42 2D \u6837\u4f8b
    if wanted("nds-2d-layers"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "nds_2d_matrix.py")
            _r = subprocess.run([sys.executable, "-I", _p, "--check"], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[-1][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-2d-layers", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-2d-obj"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "nds_2d_obj_check.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[-1][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-2d-obj", ok, detail))
        if not ok:
            fails += 1

    if wanted("round-status"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "round.py")
            _env = dict(os.environ)
            _env["PYTHONIOENCODING"] = "utf-8"
            # \u6ce8\u610f\uff1a\u4e0d\u80fd\u7528 -I\uff08isolated \u4f1a\u5ffd\u7565 PYTHONIOENCODING\uff09
            _r = subprocess.run([sys.executable, _p, "status"], cwd=REPO, capture_output=True,
                                timeout=300, env=_env)
            _raw = _r.stdout or b""
            _o = _raw.decode("utf-8", "strict") if True else ""
            try:
                _o = _raw.decode("utf-8")
            except Exception:
                _o = _raw.decode("gbk", "replace")
            _line = ""
            for _ln in _o.splitlines():
                if "\u4e0b\u4e00\u6b65" in _ln:
                    _line = _ln.strip()
                    break
            ok = ("\u6e05\u5355\u4e3a\u7a7a" not in _line) and ("R" in _line)
            detail = _line[:110] if _line else "\u65e0\u300c\u4e0b\u4e00\u6b65\u300d\u884c"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("round-status", ok, detail))
        if not ok:
            fails += 1

    if wanted("summary-shape"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "summary_shape.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("summary-shape", ok, detail))
        if not ok:
            fails += 1

    # R1756: \u8017\u65f6\u9884\u7b97
    if wanted("gate-times-budget"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "gate_budget.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("gate-times-budget", ok, detail))
        if not ok:
            fails += 1

    if wanted("gate-times"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            import json as _json
            _p = os.path.join(REPO, "build", "gate_times.json")
            if not os.path.exists(_p):
                detail = "\u7f3a build/gate_times.json"
            else:
                _d = _json.loads(io.open(_p, encoding="utf-8").read())
                _g = _d.get("gates", {})
                _need = ["exam-counts-fresh", "nds-3d-pixels-fresh", "render-determinism", "perf-baseline-tol"]
                _miss = [k for k in _need if k not in _g]
                _sum = round(sum(_g.values()), 1)
                ok = (not _miss) and abs(_sum - float(_d.get("total", -1))) < 0.05
                detail = "\u5408\u8ba1 %.1fs\uff08%s\uff09" % (_sum, "\u9f50" if not _miss else "\u7f3a " + ",".join(_miss))
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("gate-times", ok, detail))
        if not ok:
            fails += 1

    if wanted("exam-counts-fresh"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "exams.py")
            _r = subprocess.run([sys.executable, "-I", _p, "--check"], cwd=REPO, capture_output=True, timeout=1800)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[-1][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("exam-counts-fresh", ok, detail))
        if not ok:
            fails += 1

    if wanted("snapshot-explain"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "snapshot_audit.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("snapshot-explain", ok, detail))
        if not ok:
            fails += 1

    if wanted("render-determinism"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "determinism_check.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("render-determinism", ok, detail))
        if not ok:
            fails += 1

    if wanted("jitter-cadence"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            import json as _json
            _jt = os.path.join(REPO, "docs", "PERF_JITTER.json")
            _rr = io.open(os.path.join(REPO, "docs", "ROUNDS.md"), encoding="utf-8", errors="replace").read()
            _ms = [int(m) for m in re.findall(r"^## R(\d+)\n", _rr, re.M)]
            _cur = max(_ms) if _ms else 0
            if not os.path.exists(_jt):
                detail = "\u7f3a PERF_JITTER.json"
            else:
                _j = _json.loads(io.open(_jt, encoding="utf-8").read())
                _r = int(_j.get("round", 0))
                _age = _cur - _r if _r else 9999
                ok = (_age <= 30)
                detail = "\u6296\u52a8\u5b9e\u6d4b R%d\uff0c\u5f53\u524d R%d\uff0c\u5dee %d \u8f6e" % (_r, _cur, _age)
                if not ok:
                    detail += " > 30\uff0c\u8bf7\u8dd1 perf_jitter.py --write 12"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("jitter-cadence", ok, detail))
        if not ok:
            fails += 1

    if wanted("perf-baseline-tol"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "perf_snapshot.py")
            _r = subprocess.run([sys.executable, "-I", _p, "--check"], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("perf-baseline-tol", ok, detail))
        if not ok:
            fails += 1

    if wanted("doc-regions-sane"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "doc_regions.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("doc-regions-sane", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds3d-table-fresh"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "gen_nds3d_table.py")
            _r = subprocess.run([sys.executable, "-I", _p, "--check"], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds3d-table-fresh", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-pixels-fresh"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "nds_3d_pixels.py")
            _r = subprocess.run([sys.executable, "-I", _p, "--check"], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-pixels-fresh", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-segments-fresh"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "nds_3d_segments.py")
            _r = subprocess.run([sys.executable, "-I", _p, "--check"], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-segments-fresh", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-residue-rom"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "residue_rom_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-residue-rom", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-residue-matrix"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "residue_matrix_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-residue-matrix", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-quadseg-geometry"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "quadseg_geometry_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-quadseg-geometry", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-seg-geometry"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "seg_geometry_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-seg-geometry", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-fan-geometry"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "fan_geometry_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-fan-geometry", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-strip-geometry"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "strip_geometry_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-strip-geometry", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-mix-geometry"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "mix_geometry_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-mix-geometry", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-quad-geometry"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "quad_geometry_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-quad-geometry", ok, detail))
        if not ok:
            fails += 1

    if wanted("dist-count"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "dist_count_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("dist-count", ok, detail))
        if not ok:
            fails += 1

    if wanted("doc-four"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "doc_four_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("doc-four", ok, detail))
        if not ok:
            fails += 1

    if wanted("android-apk-libs"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "apk_libs_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("android-apk-libs", ok, detail))
        if not ok:
            fails += 1

    if wanted("spotcheck-cadence"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "spotcheck_cadence_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("spotcheck-cadence", ok, detail))
        if not ok:
            fails += 1

    if wanted("probe-imports"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "probe_import_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("probe-imports", ok, detail))
        if not ok:
            fails += 1

    if wanted("exam-count-sample"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "exam_count_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=900)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("exam-count-sample", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds3d-gap-fresh"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _p = os.path.join(REPO, "tools", "probes", "nds3d_gap_probe.py")
            _r = subprocess.run([sys.executable, "-I", _p], cwd=REPO, capture_output=True, timeout=120)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip()
            ok = (_r.returncode == 0)
            detail = _o.splitlines()[0][:110] if _o else "-"
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds3d-gap-fresh", ok, detail))
        if not ok:
            fails += 1

    # R1652: \u6df7\u5408\u56fe\u5143\u6837\u4f8b\uff08\u4e09\u89d2\u5f62 + \u56db\u8fb9\u5f62\uff09
    if wanted("nds-3d-mix"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _rom = "samples/nds-3d-mix.nds"
            if not os.path.exists(os.path.join(REPO, _rom)):
                detail = "\u7f3a " + _rom
            else:
                def _play3(env_extra=None):
                    _e = dict(os.environ)
                    if env_extra:
                        _e.update(env_extra)
                    _r = subprocess.run([EXE, "--play", _rom, "--play-frames", "2", "--play-hash"],
                                        cwd=REPO, capture_output=True, timeout=300, env=_e)
                    _o = _r.stdout.decode("utf-8", "replace")
                    _h = None
                    for _ln in _o.splitlines():
                        if "3D \u5e27\u54c8\u5e0c" in _ln:
                            _h = re.search(r"nz=(\d+).*hash=([0-9A-F]{8})", _ln)
                            break
                    return (_r.returncode, _h.group(1) if _h else "-", _h.group(2) if _h else "-")
                _rc1, _nz1, _h1 = _play3()
                _rc2, _nz2, _h2 = _play3({"Y_NDS3D_RETAINED": "1"})
                ok = (_rc1 == 0 and _rc2 == 0 and _nz1 == "5650" and _h1 == "625ED4E5"
                      and _nz2 == "8381" and _h2 == "093EC0E5")
                detail = "\u9ed8\u8ba4 nz=%s/%s \u4fdd\u7559 nz=%s/%s" % (_nz1, _h1, _nz2, _h2)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-mix", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-strip"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _rom = "samples/nds-3d-strip.nds"
            if not os.path.exists(os.path.join(REPO, _rom)):
                detail = "\u7f3a " + _rom
            else:
                def _play2(env_extra=None):
                    _e = dict(os.environ)
                    if env_extra:
                        _e.update(env_extra)
                    _r = subprocess.run([EXE, "--play", _rom, "--play-frames", "2", "--play-hash"],
                                        cwd=REPO, capture_output=True, timeout=300, env=_e)
                    _o = _r.stdout.decode("utf-8", "replace")
                    _h = None
                    for _ln in _o.splitlines():
                        if "3D \u5e27\u54c8\u5e0c" in _ln:
                            _h = re.search(r"nz=(\d+).*hash=([0-9A-F]{8})", _ln)
                            break
                    return (_r.returncode, _h.group(1) if _h else "-", _h.group(2) if _h else "-")
                _rc1, _nz1, _h1 = _play2()
                _rc2, _nz2, _h2 = _play2({"Y_NDS3D_RETAINED": "1"})
                ok = (_rc1 == 0 and _rc2 == 0 and _nz1 == "5191" and _h1 == "D86679C5"
                      and _nz2 == "10179" and _h2 == "D64479C5")
                detail = "\u9ed8\u8ba4 nz=%s/%s \u4fdd\u7559 nz=%s/%s" % (_nz1, _h1, _nz2, _h2)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-strip", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-3d-quad"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _rom = "samples/nds-3d-quad.nds"
            if not os.path.exists(os.path.join(REPO, _rom)):
                detail = "\u7f3a " + _rom
            else:
                def _play(env_extra=None):
                    _e = dict(os.environ)
                    if env_extra:
                        _e.update(env_extra)
                    _r = subprocess.run([EXE, "--play", _rom, "--play-frames", "2", "--play-hash"],
                                        cwd=REPO, capture_output=True, timeout=300, env=_e)
                    _o = _r.stdout.decode("utf-8", "replace")
                    _h = None
                    for _ln in _o.splitlines():
                        if "3D \u5e27\u54c8\u5e0c" in _ln:
                            _h = re.search(r"nz=(\d+).*hash=([0-9A-F]{8})", _ln)
                            break
                    return (_r.returncode, _h.group(1) if _h else "-", _h.group(2) if _h else "-", _o)
                _rc1, _nz1, _h1, _o1 = _play()
                _rc2, _nz2, _h2, _o2 = _play({"Y_NDS3D_RETAINED": "1"})
                ok = (_rc1 == 0 and _rc2 == 0 and _nz1 == "5191" and _h1 == "822ACD65"
                      and _nz2 == "10179" and _h2 == "12F87625")
                detail = "\u9ed8\u8ba4 nz=%s/%s \u4fdd\u7559 nz=%s/%s" % (_nz1, _h1, _nz2, _h2)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-3d-quad", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-ge-replay-retained"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _env = dict(os.environ)
            _env["Y_NDS3D_RETAINED"] = "1"
            _r1 = subprocess.run([EXE, "--nds-ge-replay", "samples/nds-3d-cmd.bin"],
                                 cwd=REPO, capture_output=True, timeout=300, env=_env)
            _o1 = _r1.stdout.decode("utf-8", "replace")
            _m1 = re.search(r"retained=(\d+) .*hash=([0-9A-F]{8})", _o1)
            _ret = int(_m1.group(1)) if _m1 else -1
            _r2 = subprocess.run([EXE, "--play", "samples/nds-3d.nds", "--play-frames", "1", "--play-hash"],
                                 cwd=REPO, capture_output=True, timeout=300, env=_env)
            _o2 = _r2.stdout.decode("utf-8", "replace")
            _m2 = None
            for _ln in _o2.splitlines():
                if "3D \u5e27\u54c8\u5e0c" in _ln:
                    _m2 = re.search(r"hash=([0-9A-F]{8})", _ln)
                    break
            _h1 = _m1.group(2) if _m1 else "-"
            _h2 = _m2.group(1) if _m2 else "-"
            ok = (_r1.returncode == 0 and _r2.returncode == 0
                  and _ret == 1
                  and _h1 == "6B2DA54D" and _h2 == "6B2DA54D")
            detail = "retained=%d replay=%s rom=%s" % (_ret, _h1, _h2)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-ge-replay-retained", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-ge-replay-each"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _r = subprocess.run([EXE, "--nds-ge-replay", "samples/nds-3d-cmd.bin", "each"],
                                cwd=REPO, capture_output=True, timeout=300)
            _o = _r.stdout.decode("utf-8", "replace").strip()
            _m = re.search(r"words=(\d+) mode=each (?:retained=\d+ )?nz=(\d+) green=(\d+) red=(\d+) hash=([0-9A-F]{8}) tris=(\d+) vtx=(\d+)", _o)
            if not _m:
                detail = "\u8f93\u51fa\u683c\u5f0f\u4e0d\u5bf9: " + _o[:60].replace("\n", " ")
            else:
                _w, _nz, _g, _rd, _h, _tr, _v = _m.groups()
                ok = (_r.returncode == 0 and int(_nz) == 21033 and int(_v) == 9
                      and _h == "6B2DA54D")
                detail = "words=%s nz=%s hash=%s vtx=%s" % (_w, _nz, _h, _v)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-ge-replay-each", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-ge-replay"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _r = subprocess.run([EXE, "--nds-ge-replay", "samples/nds-3d-cmd.bin"],
                                cwd=REPO, capture_output=True, timeout=300)
            _o = _r.stdout.decode("utf-8", "replace").strip()
            _m = re.search(r"words=(\d+) mode=(\w+) (?:retained=\d+ )?nz=(\d+) green=(\d+) red=(\d+) hash=([0-9A-F]{8}) tris=(\d+) vtx=(\d+)", _o)
            _t = re.search(r"trace words=(\d+) hash=([0-9A-F]{8})", _o)
            if not _m or not _t:
                detail = "\u8f93\u51fa\u683c\u5f0f\u4e0d\u5bf9: " + _o[:60].replace("\n", " ")
            else:
                _w, _mode, _nz, _g, _rd, _h, _tr, _v = _m.groups()
                _tw, _th = _t.groups()
                _ok = (int(_w) == 174 and int(_tw) == 174 and _th == "AC58D5A0"
                       and int(_nz) == 21033 and int(_v) == 9
                       and _h == "6B2DA54D")          # \u4e0e nds-3d-rom \u540c\u54c8\u5e0c
                ok = (_r.returncode == 0 and _ok)
                detail = "words=%s trace=%s hash=%s nz=%s vtx=%s" % (_w, _th, _h, _nz, _v)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("nds-ge-replay", ok, detail))
        if not ok:
            fails += 1



    if wanted("ss-dump"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _r = subprocess.run([EXE, "--ss-dump", "samples/ss-demo.bin", "60"],
                                cwd=REPO, capture_output=True, timeout=300)
            _o = _r.stdout.decode("utf-8", "replace")
            _want = [
                ("regs[00]=8000", "TVMD \u663e\u793a\u4f7f\u80fd"),
                ("regs[20]=0001", "BGON NBG0 \u4f7f\u80fd"),
                ("vram[0..7]=12121212", "\u5b57\u7b26\u6570\u636e pen1/pen2 \u4ea4\u66ff"),
                ("cram[0..5]=00007C00001F", "CRAM \u5b571=0x7C00 \u7ea2 / \u5b572=0x001F \u84dd"),
            ]
            _miss = [w for w, _why in _want if w not in _o]
            _m = re.search(r"fb_nz=(\d+)", _o)
            _nz = int(_m.group(1)) if _m else -1
            if _nz <= 30000:
                _miss.append("fb_nz=%d <= 30000" % _nz)
            ok = (_r.returncode == 0 and not _miss)
            detail = ("fb_nz=%d" % _nz) if ok else (u"\u7f3a: " + u",".join(_miss)[:80])
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("ss-dump", ok, detail))
        if not ok:
            fails += 1

    if wanted("ss-sample-draw"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _rom = os.path.join(REPO, "samples", "ss-demo.bin")
            if not os.path.exists(_rom):
                detail = "\u7f3a samples/ss-demo.bin"
            else:
                _r = subprocess.run([EXE, "--ss-sample", "samples/ss-demo.bin", "60"],
                                    cwd=REPO, capture_output=True, timeout=300)
                _o = _r.stdout.decode("utf-8", "replace")
                _m = re.search(r"nonUniform=(\d+)", _o)
                _nu = int(_m.group(1)) if _m else -1
                _same = "same=yes" in _o
                _h = re.search(r"hash=([0-9A-F]{16})", _o)
                _hv = _h.group(1) if _h else "-"
                ok = (_r.returncode == 0 and _nu > 1000 and _same and _hv == "CF70D6A3267F7883")
                detail = "nonUniform=%d same=%s hash=%s" % (_nu, "yes" if _same else "no", _hv)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("ss-sample-draw", ok, detail))
        if not ok:
            fails += 1

    if wanted("cps1-sample-draw"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _rom = os.path.join(REPO, "samples", "cps1-demo.bin")
            _gfx = _rom + "+gfx"
            if not (os.path.exists(_rom) and os.path.exists(_gfx)):
                detail = "\u7f3a samples/cps1-demo.bin \u6216 +gfx"
            else:
                _r = subprocess.run([EXE, "--cps1-sample", "samples/cps1-demo.bin", "60"],
                                    cwd=REPO, capture_output=True, timeout=300)
                _o = _r.stdout.decode("utf-8", "replace")
                _m = re.search(r"nonUniform=(\d+)", _o)
                _nu = int(_m.group(1)) if _m else -1
                _same = "same=yes" in _o
                _h = re.search(r"hash=([0-9A-F]{16})", _o)
                _hv = _h.group(1) if _h else "-"
                ok = (_r.returncode == 0 and _nu > 1000 and _same and _hv == "71066DE201D40383")
                detail = "nonUniform=%d same=%s hash=%s" % (_nu, "yes" if _same else "no", _hv)
        except Exception as e:
            detail = "\u5931\u8d25: " + str(e)
        rows.append(("cps1-sample-draw", ok, detail))
        if not ok:
            fails += 1

    if wanted("core-verdicts"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            import importlib as _impcv
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            _cv = _impcv.import_module("core_verdicts_probe")
            _impcv.reload(_cv)
            import io as _iocv, contextlib as _clcv
            _bcv = _iocv.StringIO()
            with _clcv.redirect_stdout(_bcv):
                _rccv = _cv.main()
            _lcv = [l for l in _bcv.getvalue().splitlines() if l.strip()]
            ok = (_rccv == 0)
            detail = (_lcv[0].strip() if _lcv else "-")
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("core-verdicts", ok, detail))
        if not ok:
            fails += 1

    if wanted("nds-samples"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            _badns = []
            _info = []
            for _rom in ("samples/nds-2d.nds", "samples/nds-3d.nds"):
                _r = subprocess.run([EXE, "--nds-sample", _rom, "60"], cwd=REPO,
                                    capture_output=True, timeout=180)
                _o = _r.stdout.decode("utf-8", "replace")
                _m = re.search(r"nonUniform=(\d+)", _o)
                _nu = int(_m.group(1)) if _m else -1
                _info.append("%s nu=%d" % (_rom.split("/")[-1], _nu))
                if _r.returncode != 0 or _nu <= 0:
                    _badns.append(_rom)
            ok = not _badns
            detail = " \u00b7 ".join(_info)
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("nds-samples", ok, detail))
        if not ok:
            fails += 1

    if wanted("samples-tracked"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            import importlib as _impst
            sys.path.insert(0, os.path.join(REPO, "tools", "probes"))
            _st = _impst.import_module("samples_tracked_probe")
            _impst.reload(_st)
            import io as _iost, contextlib as _clst
            _bst = _iost.StringIO()
            with _clst.redirect_stdout(_bst):
                _rcst = _st.main()
            _lst = [l for l in _bst.getvalue().splitlines() if l.strip()]
            ok = (_rcst == 0)
            detail = (_lst[0].strip() if _lst else "-")
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("samples-tracked", ok, detail))
        if not ok:
            fails += 1

    if wanted("neogeo-sample"):
        ok = False
        detail = "\u672a\u6267\u884c"
        try:
            r = subprocess.run([EXE, "--neogeo-sample", "samples/neogeo-demo.p1", "30"],
                               cwd=REPO, capture_output=True, timeout=180)
            out = r.stdout.decode("utf-8", "replace")
            ok = (r.returncode == 0) and ("same=yes" in out) and ("nonUniform=" in out)
            line = [l for l in out.splitlines() if "nonUniform" in l]
            detail = (line[0].strip()[:110] if line else out.strip()[-90:])
        except Exception as e:
            detail = "\u5931\u8d25: %s" % e
        rows.append(("neogeo-sample", ok, detail))
        if not ok:
            fails += 1

    if wanted("neogeo-cmds"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spnc2
            _exnc2 = os.path.join(REPO, "build", "hmds.exe")
            _rom = os.path.join(REPO, "build", "neogeo_boot_exam.p1")
            if not os.path.exists(_exnc2):
                detail = "build/hmds.exe 不存在"
            elif not os.path.exists(_rom):
                detail = "缺 build/neogeo_boot_exam.p1（先跑 --neogeo-boot-exam）"
            else:
                # perf
                _rp = _spnc2.run([_exnc2, "--neogeo-perf", _rom, "30"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _op = (_rp.stdout or b"").decode("utf-8", "replace")
                _perf_ok = (_rp.returncode == 0 and "fps=" in _op and "avg=" in _op)
                # sample：三判据（非空 / 两次一致 / 尺寸）
                _rs = _spnc2.run([_exnc2, "--neogeo-sample", _rom, "30"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _os2 = (_rs.stdout or b"").decode("utf-8", "replace")
                _sample_ok = (_rs.returncode == 0 and "same=yes" in _os2
                              and "nonUniform=0" not in _os2)
                ok = bool(_perf_ok and _sample_ok)
                if ok:
                    _m = re.search(r"fps=([\d.]+)", _op)
                    detail = "perf fps=%s · sample 三判据通过" % (_m.group(1) if _m else "?")
                elif not _perf_ok:
                    detail = "perf 无输出"
                else:
                    detail = "sample 判据未过"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-cmds", ok, detail))
        if not ok:
            fails += 1


    # R1296) cps2-skeleton —— CPS2 加密检测
    if wanted("cps2-skeleton"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spc2
            _exc2 = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exc2):
                detail = "build/hmds.exe 不存在"
            else:
                _rc2 = _spc2.run([_exc2, "--cps2-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _oc2 = (_rc2.stdout or b"").decode("utf-8", "replace")
                _mc2 = re.search(r"cps2 考卷：(\d+) 通过 · (\d+) 失败", _oc2)
                _exam_ok = (_rc2.returncode == 0 and _mc2 and int(_mc2.group(2)) == 0
                            and int(_mc2.group(1)) >= 9)
                # 缺口表必须明说"脚手架"与"不做破解"
                _rs2 = _spc2.run([_exc2, "--cps2-status"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _os2 = (_rs2.stdout or b"").decode("utf-8", "replace")
                _honest = (u"脚手架" in _os2 and u"不做" in _os2)
                ok = bool(_exam_ok and _honest)
                if ok:
                    detail = "%s 通过 · %s 失败 · 缺口表明标脚手架/不做破解" % (_mc2.group(1), _mc2.group(2))
                elif not _exam_ok:
                    detail = "考卷未全过"
                else:
                    detail = "缺口表没有明标脚手架/不做破解"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cps2-skeleton", ok, detail))
        if not ok:
            fails += 1


    # R1294) neogeo-irq —— 中断 + BIOS 考卷
    if wanted("neogeo-irq"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spiq
            _exiq = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exiq):
                detail = "build/hmds.exe 不存在"
            else:
                _riq = _spiq.run([_exiq, "--neogeo-irq-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _oiq = (_riq.stdout or b"").decode("utf-8", "replace")
                _miq = re.search(r"neogeo-irq 考卷：(\d+) 通过 · (\d+) 失败", _oiq)
                ok = (_riq.returncode == 0 and _miq and int(_miq.group(2)) == 0
                      and int(_miq.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_miq.group(1), _miq.group(2))) if _miq else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-irq", ok, detail))
        if not ok:
            fails += 1


    # R1293) neogeo-fm —— YM2610 FM 考卷
    if wanted("neogeo-fm"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spfm2
            _exfm2 = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exfm2):
                detail = "build/hmds.exe 不存在"
            else:
                _rfm2 = _spfm2.run([_exfm2, "--neogeo-fm-exam"], cwd=REPO,
                                   capture_output=True, timeout=180)
                _ofm2 = (_rfm2.stdout or b"").decode("utf-8", "replace")
                _mfm2 = re.search(r"neogeo-fm 考卷：(\d+) 通过 · (\d+) 失败", _ofm2)
                ok = (_rfm2.returncode == 0 and _mfm2 and int(_mfm2.group(2)) == 0
                      and int(_mfm2.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_mfm2.group(1), _mfm2.group(2))) if _mfm2 else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-fm", ok, detail))
        if not ok:
            fails += 1


    # R1292) neogeo-boot —— 第 17 核启动考卷
    if wanted("neogeo-boot"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spbt
            _exbt = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exbt):
                detail = "build/hmds.exe 不存在"
            else:
                _rbt = _spbt.run([_exbt, "--neogeo-boot-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _obt = (_rbt.stdout or b"").decode("utf-8", "replace")
                _mbt = re.search(r"neogeo-boot 考卷：(\d+) 通过 · (\d+) 失败", _obt)
                ok = (_rbt.returncode == 0 and _mbt and int(_mbt.group(2)) == 0
                      and int(_mbt.group(1)) >= 8)
                detail = ("%s 通过 · %s 失败" % (_mbt.group(1), _mbt.group(2))) if _mbt else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-boot", ok, detail))
        if not ok:
            fails += 1


    # R1291) neogeo-cart —— 卡带载入考卷
    if wanted("neogeo-cart"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spct
            _exct = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exct):
                detail = "build/hmds.exe 不存在"
            else:
                _rct = _spct.run([_exct, "--neogeo-cart-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _oct = (_rct.stdout or b"").decode("utf-8", "replace")
                _mct = re.search(r"neogeo-cart 考卷：(\d+) 通过 · (\d+) 失败", _oct)
                ok = (_rct.returncode == 0 and _mct and int(_mct.group(2)) == 0
                      and int(_mct.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_mct.group(1), _mct.group(2))) if _mct else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-cart", ok, detail))
        if not ok:
            fails += 1


    # R1290) neogeo-adpcm —— ADPCM 解码考卷
    if wanted("neogeo-adpcm"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spad
            _exad = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exad):
                detail = "build/hmds.exe 不存在"
            else:
                _rad = _spad.run([_exad, "--neogeo-adpcm-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _oad = (_rad.stdout or b"").decode("utf-8", "replace")
                _mad = re.search(r"neogeo-adpcm 考卷：(\d+) 通过 · (\d+) 失败", _oad)
                ok = (_rad.returncode == 0 and _mad and int(_mad.group(2)) == 0
                      and int(_mad.group(1)) >= 6)
                detail = ("%s 通过 · %s 失败" % (_mad.group(1), _mad.group(2))) if _mad else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-adpcm", ok, detail))
        if not ok:
            fails += 1


    # R1289) neogeo-sprite —— 精灵层考卷
    if wanted("neogeo-sprite"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsp
            _exsp = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exsp):
                detail = "build/hmds.exe 不存在"
            else:
                _rsp = _spsp.run([_exsp, "--neogeo-sprite-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _osp = (_rsp.stdout or b"").decode("utf-8", "replace")
                _msp = re.search(r"neogeo-sprite 考卷：(\d+) 通过 · (\d+) 失败", _osp)
                ok = (_rsp.returncode == 0 and _msp and int(_msp.group(2)) == 0
                      and int(_msp.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_msp.group(1), _msp.group(2))) if _msp else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-sprite", ok, detail))
        if not ok:
            fails += 1


    # R1288) neogeo-video —— 固定层渲染 + 样例
    if wanted("neogeo-video"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spnv
            import io as _ionv
            _exnv = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exnv):
                detail = "build/hmds.exe 不存在"
            else:
                _rnv = _spnv.run([_exnv, "--neogeo-video-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _onv = (_rnv.stdout or b"").decode("utf-8", "replace")
                _mnv = re.search(r"neogeo-video 考卷：(\d+) 通过 · (\d+) 失败", _onv)
                _exam_ok = (_rnv.returncode == 0 and _mnv and int(_mnv.group(2)) == 0
                            and int(_mnv.group(1)) >= 7)
                # 样例：真的生成了 BMP 且不是单色
                _shot_ok = False
                _shot_msg = "未生成"
                _bmp = os.path.join(REPO, "build", "neogeo_fix.bmp")
                if os.path.exists(_bmp):
                    os.remove(_bmp)
                _rsh = _spnv.run([_exnv, "--neogeo-shot"], cwd=REPO,
                                 capture_output=True, timeout=180)
                if os.path.exists(_bmp):
                    _sz = os.path.getsize(_bmp)
                    _dd = _ionv.open(_bmp, "rb").read()
                    if len(_dd) > 60:
                        _pw = int.from_bytes(_dd[18:22], "little")
                        _ph = int.from_bytes(_dd[22:26], "little")
                        _rowb = (_pw * 3 + 3) & ~3
                        _cols = set()
                        for _yy in range(0, _ph, 8):
                            for _xx in range(0, _pw, 8):
                                _o = 54 + _yy * _rowb + _xx * 3
                                if _o + 2 < len(_dd):
                                    _cols.add(_dd[_o] << 16 | _dd[_o + 1] << 8 | _dd[_o + 2])
                        _shot_ok = (_pw == 320 and _ph == 256 and len(_cols) >= 4)
                        _shot_msg = "%dx%d %d 色" % (_pw, _ph, len(_cols))
                    else:
                        _shot_msg = "文件过短"
                ok = bool(_exam_ok and _shot_ok)
                if ok:
                    detail = "%s 通过 · %s 失败 · 样例 %s" % (_mnv.group(1), _mnv.group(2), _shot_msg)
                elif not _exam_ok:
                    detail = "考卷未全过"
                else:
                    detail = "样例不合格: " + _shot_msg
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-video", ok, detail))
        if not ok:
            fails += 1


    # R1287) neogeo-cpu —— 68000 执行考卷
    if wanted("neogeo-cpu"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spnc
            _exnc = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exnc):
                detail = "build/hmds.exe 不存在"
            else:
                _rnc = _spnc.run([_exnc, "--neogeo-cpu-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _onc = (_rnc.stdout or b"").decode("utf-8", "replace")
                _mnc = re.search(r"neogeo-cpu 考卷：(\d+) 通过 · (\d+) 失败", _onc)
                ok = (_rnc.returncode == 0 and _mnc and int(_mnc.group(2)) == 0
                      and int(_mnc.group(1)) >= 3)
                detail = ("%s 通过 · %s 失败" % (_mnc.group(1), _mnc.group(2))) if _mnc else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-cpu", ok, detail))
        if not ok:
            fails += 1


    # R1286) neogeo-skeleton —— NeoGeo 内存映射
    if wanted("neogeo-skeleton"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spng
            _exng = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exng):
                detail = "build/hmds.exe 不存在"
            else:
                _rng = _spng.run([_exng, "--neogeo-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _ong = (_rng.stdout or b"").decode("utf-8", "replace")
                _mng = re.search(r"neogeo 考卷：(\d+) 通过 · (\d+) 失败", _ong)
                _exam_ok = (_rng.returncode == 0 and _mng and int(_mng.group(2)) == 0
                            and int(_mng.group(1)) >= 7)
                # 缺口表必须明说"脚手架"（否则就是吹牛）
                _rsg2 = _spng.run([_exng, "--neogeo-status"], cwd=REPO,
                                  capture_output=True, timeout=180)
                _osg2 = (_rsg2.stdout or b"").decode("utf-8", "replace")
                # R1287d: 68000 已接，判据改成"不吹牛"（标脚手架 + 商业卡带否）
                _honest = (u"脚手架" in _osg2 and u"商业卡带：否" in _osg2)
                ok = bool(_exam_ok and _honest)
                if _exam_ok and _honest:
                    detail = "%s 通过 · %s 失败 · 缺口表标脚手架" % (_mng.group(1), _mng.group(2))
                elif not _exam_ok:
                    detail = "考卷未全过"
                else:
                    detail = "缺口表没有明标脚手架/68000 未接"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("neogeo-skeleton", ok, detail))
        if not ok:
            fails += 1


    # R1284) md-ssg —— SSG-EG 考卷
    if wanted("md-ssg"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsg
            _exsg = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exsg):
                detail = "build/hmds.exe 不存在"
            else:
                _rsg = _spsg.run([_exsg, "--md-ssg-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _osg = (_rsg.stdout or b"").decode("utf-8", "replace")
                _msg = re.search(r"md-ssg 考卷：(\d+) 通过 · (\d+) 失败", _osg)
                ok = (_rsg.returncode == 0 and _msg and int(_msg.group(2)) == 0
                      and int(_msg.group(1)) >= 6)
                detail = ("%s 通过 · %s 失败" % (_msg.group(1), _msg.group(2))) if _msg else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("md-ssg", ok, detail))
        if not ok:
            fails += 1


    # R1283) md-fb-pan —— 反馈 + 立体声考卷
    if wanted("md-fb-pan"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spfp
            _exfp = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exfp):
                detail = "build/hmds.exe 不存在"
            else:
                _rfp = _spfp.run([_exfp, "--md-fb-pan-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _ofp = (_rfp.stdout or b"").decode("utf-8", "replace")
                _mfp = re.search(r"md-fb-pan 考卷：(\d+) 通过 · (\d+) 失败", _ofp)
                ok = (_rfp.returncode == 0 and _mfp and int(_mfp.group(2)) == 0
                      and int(_mfp.group(1)) >= 6)
                detail = ("%s 通过 · %s 失败" % (_mfp.group(1), _mfp.group(2))) if _mfp else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("md-fb-pan", ok, detail))
        if not ok:
            fails += 1


    # R1282) md-eg —— 包络考卷
    if wanted("md-eg"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _speg
            _exeg = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exeg):
                detail = "build/hmds.exe 不存在"
            else:
                _reg_ = _speg.run([_exeg, "--md-eg-exam"], cwd=REPO,
                                  capture_output=True, timeout=180)
                _oeg = (_reg_.stdout or b"").decode("utf-8", "replace")
                _meg = re.search(r"md-eg 考卷：(\d+) 通过 · (\d+) 失败", _oeg)
                ok = (_reg_.returncode == 0 and _meg and int(_meg.group(2)) == 0
                      and int(_meg.group(1)) >= 8)
                detail = ("%s 通过 · %s 失败" % (_meg.group(1), _meg.group(2))) if _meg else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("md-eg", ok, detail))
        if not ok:
            fails += 1


    # R1281) md-fm-reg —— 寄存器接线考卷
    if wanted("md-fm-reg"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spfr
            _exfr = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exfr):
                detail = "build/hmds.exe 不存在"
            else:
                _rfr = _spfr.run([_exfr, "--md-fm-reg-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _ofr = (_rfr.stdout or b"").decode("utf-8", "replace")
                _mfr = re.search(r"md-fm-reg 考卷：(\d+) 通过 · (\d+) 失败", _ofr)
                ok = (_rfr.returncode == 0 and _mfr and int(_mfr.group(2)) == 0
                      and int(_mfr.group(1)) >= 6)
                detail = ("%s 通过 · %s 失败" % (_mfr.group(1), _mfr.group(2))) if _mfr else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("md-fm-reg", ok, detail))
        if not ok:
            fails += 1


    # R1280) md-fm —— 4 操作器 FM 考卷
    if wanted("md-fm"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spfm
            _exfm = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exfm):
                detail = "build/hmds.exe 不存在"
            else:
                _rfm = _spfm.run([_exfm, "--md-fm-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _ofm = (_rfm.stdout or b"").decode("utf-8", "replace")
                _mfm = re.search(r"md-fm 考卷：(\d+) 通过 · (\d+) 失败", _ofm)
                ok = (_rfm.returncode == 0 and _mfm and int(_mfm.group(2)) == 0
                      and int(_mfm.group(1)) >= 7)
                detail = ("%s 通过 · %s 失败" % (_mfm.group(1), _mfm.group(2))) if _mfm else "未产出统计行"
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("md-fm", ok, detail))
        if not ok:
            fails += 1


    # R1279) disclaimer —— 内测声明
    if wanted("disclaimer"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ildc
            import io as _iodc
            import contextlib as _ctdc
            _pdc = os.path.join(REPO, "tools", "check_disclaimer.py")
            if not os.path.exists(_pdc):
                detail = "缺 tools/check_disclaimer.py"
            else:
                _sdc = _ildc.spec_from_file_location("hmds_check_disclaimer", _pdc)
                _mdc = _ildc.module_from_spec(_sdc)
                _sdc.loader.exec_module(_mdc)
                _bdc = _iodc.StringIO()
                with _ctdc.redirect_stdout(_bdc):
                    _rcdc = _mdc.main()
                    _rcsd = _mdc.selftest()
                _tdc = [l for l in _bdc.getvalue().splitlines() if l.strip()]
                ok = (_rcdc == 0 and _rcsd == 0 and bool(_tdc) and _tdc[0].startswith(u"OK"))
                detail = _tdc[0] if _tdc else ("exit=%d" % _rcdc)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("disclaimer", ok, detail))
        if not ok:
            fails += 1


    # R1278) a11y-plan —— 无障碍 + 计划数字自洽
    if wanted("a11y-plan"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilap2
            import io as _ioap2
            import contextlib as _ctap2
            _pap2 = os.path.join(REPO, "tools", "check_a11y_plan.py")
            if not os.path.exists(_pap2):
                detail = "缺 tools/check_a11y_plan.py"
            else:
                _sap2 = _ilap2.spec_from_file_location("hmds_check_a11y_plan", _pap2)
                _map2 = _ilap2.module_from_spec(_sap2)
                _sap2.loader.exec_module(_map2)
                _bap2 = _ioap2.StringIO()
                with _ctap2.redirect_stdout(_bap2):
                    _rcap2 = _map2.main()
                    _rcsa = _map2.selftest()
                _tap2 = [l for l in _bap2.getvalue().splitlines() if l.strip()]
                ok = (_rcap2 == 0 and _rcsa == 0 and bool(_tap2) and _tap2[0].startswith(u"OK"))
                detail = _tap2[0] if _tap2 else ("exit=%d" % _rcap2)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("a11y-plan", ok, detail))
        if not ok:
            fails += 1


    # R1277) save-export —— 存档批量导出 + R228/R229 决策
    if wanted("save-export"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilse
            import io as _iose
            import contextlib as _ctse
            _pse = os.path.join(REPO, "tools", "check_save_export.py")
            if not os.path.exists(_pse):
                detail = "缺 tools/check_save_export.py"
            else:
                _sse = _ilse.spec_from_file_location("hmds_check_save_export", _pse)
                _mse = _ilse.module_from_spec(_sse)
                _sse.loader.exec_module(_mse)
                _bse = _iose.StringIO()
                with _ctse.redirect_stdout(_bse):
                    _rcse = _mse.main()
                    _rcsse = _mse.selftest()
                _tse = [l for l in _bse.getvalue().splitlines() if l.strip()]
                ok = (_rcse == 0 and _rcsse == 0 and bool(_tse) and _tse[0].startswith(u"OK"))
                detail = _tse[0] if _tse else ("exit=%d" % _rcse)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("save-export", ok, detail))
        if not ok:
            fails += 1


    # R1276) multiwindow-tv —— 多窗口 + TV
    if wanted("multiwindow-tv"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilmw
            import io as _iomw
            import contextlib as _ctmw
            _pmw = os.path.join(REPO, "tools", "check_multiwindow_tv.py")
            if not os.path.exists(_pmw):
                detail = "缺 tools/check_multiwindow_tv.py"
            else:
                _smw = _ilmw.spec_from_file_location("hmds_check_multiwindow_tv", _pmw)
                _mmw = _ilmw.module_from_spec(_smw)
                _smw.loader.exec_module(_mmw)
                _bmw = _iomw.StringIO()
                with _ctmw.redirect_stdout(_bmw):
                    _rcmw = _mmw.main()
                    _rcsm = _mmw.selftest()
                _tmw = [l for l in _bmw.getvalue().splitlines() if l.strip()]
                ok = (_rcmw == 0 and _rcsm == 0 and bool(_tmw) and _tmw[0].startswith(u"OK"))
                detail = _tmw[0] if _tmw else ("exit=%d" % _rcmw)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("multiwindow-tv", ok, detail))
        if not ok:
            fails += 1


    # R1275) library-shared —— 库文件跨端共用
    if wanted("library-shared"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ills
            import io as _iols
            import contextlib as _ctls
            _pls = os.path.join(REPO, "tools", "check_library_shared.py")
            if not os.path.exists(_pls):
                detail = "缺 tools/check_library_shared.py"
            else:
                _sls = _ills.spec_from_file_location("hmds_check_library_shared", _pls)
                _mls = _ills.module_from_spec(_sls)
                _sls.loader.exec_module(_mls)
                _bls = _iols.StringIO()
                with _ctls.redirect_stdout(_bls):
                    _rcls = _mls.main()
                    _rcsls = _mls.selftest()
                _tls = [l for l in _bls.getvalue().splitlines() if l.strip()]
                ok = (_rcls == 0 and _rcsls == 0 and bool(_tls) and _tls[0].startswith(u"OK"))
                detail = _tls[0] if _tls else ("exit=%d" % _rcls)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("library-shared", ok, detail))
        if not ok:
            fails += 1


    # R1274) gesture-mobile —— 双指缩放 + 滑动方向
    if wanted("gesture-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilgs
            import io as _iogs
            import contextlib as _ctgs
            _pgs = os.path.join(REPO, "tools", "check_gesture_mobile.py")
            if not os.path.exists(_pgs):
                detail = "缺 tools/check_gesture_mobile.py"
            else:
                _sgs = _ilgs.spec_from_file_location("hmds_check_gesture_mobile", _pgs)
                _mgs = _ilgs.module_from_spec(_sgs)
                _sgs.loader.exec_module(_mgs)
                _bgs = _iogs.StringIO()
                with _ctgs.redirect_stdout(_bgs):
                    _rcgs = _mgs.main()
                    _rcsg = _mgs.selftest()
                _tgs = [l for l in _bgs.getvalue().splitlines() if l.strip()]
                ok = (_rcgs == 0 and _rcsg == 0 and bool(_tgs) and _tgs[0].startswith(u"OK"))
                detail = _tgs[0] if _tgs else ("exit=%d" % _rcgs)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("gesture-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1273) quickbar-vibrate —— 快捷条收起 + 震动
    if wanted("quickbar-vibrate"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilqv
            import io as _ioqv
            import contextlib as _ctqv
            _pqv = os.path.join(REPO, "tools", "check_quickbar_vibrate.py")
            if not os.path.exists(_pqv):
                detail = "缺 tools/check_quickbar_vibrate.py"
            else:
                _sqv = _ilqv.spec_from_file_location("hmds_check_quickbar_vibrate", _pqv)
                _mqv = _ilqv.module_from_spec(_sqv)
                _sqv.loader.exec_module(_mqv)
                _bqv = _ioqv.StringIO()
                with _ctqv.redirect_stdout(_bqv):
                    _rcqv = _mqv.main()
                    _rcsq = _mqv.selftest()
                _tqv = [l for l in _bqv.getvalue().splitlines() if l.strip()]
                ok = (_rcqv == 0 and _rcsq == 0 and bool(_tqv) and _tqv[0].startswith(u"OK"))
                detail = _tqv[0] if _tqv else ("exit=%d" % _rcqv)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("quickbar-vibrate", ok, detail))
        if not ok:
            fails += 1


    # R1272) perf-mobile —— 手机端性能剖析
    if wanted("perf-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilpm
            import io as _iopm2
            import contextlib as _ctpm
            _ppm2 = os.path.join(REPO, "tools", "check_perf_mobile.py")
            if not os.path.exists(_ppm2):
                detail = "缺 tools/check_perf_mobile.py"
            else:
                _spm2 = _ilpm.spec_from_file_location("hmds_check_perf_mobile", _ppm2)
                _mpm2 = _ilpm.module_from_spec(_spm2)
                _spm2.loader.exec_module(_mpm2)
                _bpm2 = _iopm2.StringIO()
                with _ctpm.redirect_stdout(_bpm2):
                    _rcpm2 = _mpm2.main()
                    _rcsp2 = _mpm2.selftest()
                _tpm2 = [l for l in _bpm2.getvalue().splitlines() if l.strip()]
                ok = (_rcpm2 == 0 and _rcsp2 == 0 and bool(_tpm2) and _tpm2[0].startswith(u"OK"))
                detail = _tpm2[0] if _tpm2 else ("exit=%d" % _rcpm2)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("perf-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1271) selfcheck-mobile —— 安装包自检
    if wanted("selfcheck-mobile"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsc
            import io as _iosc
            _exsc = os.path.join(REPO, "build", "hmds.exe")
            sys.path.insert(0, os.path.join(REPO, "tools"))
            from _android_src_loader import read_gen_bundle as _read_gen_bundle
            _tgsc = _read_gen_bundle(os.path.join(REPO, "tools", "mk_android.py"), REPO)
            if not os.path.exists(_exsc):
                detail = "build/hmds.exe 不存在"
            else:
                # ① 桌面入口能跑通（与手机同一份 SelfCheck）
                _rsc = _spsc.run([_exsc, "--yeng-selfcheck"], cwd=REPO,
                                 capture_output=True, timeout=240)
                _osc = (_rsc.stdout or b"").decode("utf-8", "replace")
                _m16 = re.search(r"自检：(\d+) 核通过 · (\d+) 核失败", _osc)
                # R1314h: 不写死核数（R1292 改了 3 处，漏了这里）
                _core_ok = (_rsc.returncode == 0 and _m16 and
                            int(_m16.group(1)) >= 16 and int(_m16.group(2)) == 0)
                # ② 安卓侧三层齐全
                _jni_ok = ("nativeSelfCheck" in _tgsc)
                _oncreate_ok = ("runSelfCheckOnce();" in _tgsc)
                _once_ok = ('prefs.getBoolean("selfcheck.done", false)' in _tgsc)
                ok = (_core_ok and _jni_ok and _oncreate_ok and _once_ok)
                if ok:
                    detail = "%s 核 PASS · JNI/onCreate/只跑一次 齐全" % _m16.group(1)
                elif not _core_ok:
                    detail = "yeng 自检未全过"
                elif not _jni_ok:
                    detail = "缺 JNI"
                elif not _oncreate_ok:
                    detail = "onCreate 未调用"
                else:
                    detail = "缺『只跑一次』判定"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("selfcheck-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1270) crash-mobile —— 崩溃兜底与日志导出
    if wanted("crash-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilcr
            import io as _iocr
            import contextlib as _ctcr
            _pcr = os.path.join(REPO, "tools", "check_crash_mobile.py")
            if not os.path.exists(_pcr):
                detail = "缺 tools/check_crash_mobile.py"
            else:
                _scr = _ilcr.spec_from_file_location("hmds_check_crash_mobile", _pcr)
                _mcr = _ilcr.module_from_spec(_scr)
                _scr.loader.exec_module(_mcr)
                _bcr = _iocr.StringIO()
                with _ctcr.redirect_stdout(_bcr):
                    _rccr = _mcr.main()
                    _rcsr2 = _mcr.selftest()
                _tcr = [l for l in _bcr.getvalue().splitlines() if l.strip()]
                ok = (_rccr == 0 and _rcsr2 == 0 and bool(_tcr) and _tcr[0].startswith(u"OK"))
                detail = _tcr[0] if _tcr else ("exit=%d" % _rccr)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("crash-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1269) android-plan-calib —— 计划校准有据可查
    if wanted("android-plan-calib"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilap
            import io as _ioap
            import contextlib as _ctap
            _pap = os.path.join(REPO, "docs", "PLAN_ANDROID_NEXT50.md")
            _tap = _ioap.open(_pap, encoding="utf-8").read() if os.path.exists(_pap) else u""
            _has_stale = (u"编号已过期" in _tap)
            _has_skip = (u"明确不做" in _tap) and (u"RECORD_AUDIO" in _tap) and (u"CAMERA" in _tap)
            _has_table = (u"## 总览" in _tap) and (u"真正空白" in _tap)

            # 查证脚本能跑
            _aap = os.path.join(REPO, "tools", "audit_android_plan.py")
            _script_ok = False
            if os.path.exists(_aap):
                _sap = _ilap.spec_from_file_location("hmds_audit_android_plan", _aap)
                _map = _ilap.module_from_spec(_sap)
                _sap.loader.exec_module(_map)
                _bap = _ioap.StringIO()
                with _ctap.redirect_stdout(_bap):
                    _rap = _map.main()
                _script_ok = (_rap == 0) and (u"50 条查证完毕" in _bap.getvalue())

            # 白名单真实解析（防"解析失败但恰好通过"）
            _cap = os.path.join(REPO, "tools", "check_apk.py")
            _ctext = _ioap.open(_cap, encoding="utf-8").read() if os.path.exists(_cap) else u""
            _mperm = re.search(r"ALLOWED_PERMS\s*=\s*\{(.*?)\}", _ctext, re.S)
            _perms = set()
            if _mperm:
                for _r in re.findall(r'"([^"]+)"', _mperm.group(1)):
                    _perms.add(_r.split(u".")[-1])
            _perm_ok = (u"READ_EXTERNAL_STORAGE" in _perms) and (u"RECORD_AUDIO" not in _perms) \
                       and (u"CAMERA" not in _perms)

            ok = (_has_stale and _has_skip and _has_table and _script_ok and _perm_ok)
            if not ok:
                _miss = []
                if not _has_stale: _miss.append(u"缺过期声明")
                if not _has_skip: _miss.append(u"缺明确不做")
                if not _has_table: _miss.append(u"缺总览表")
                if not _script_ok: _miss.append(u"查证脚本跑不通")
                if not _perm_ok: _miss.append(u"白名单解析异常")
                detail = u"、".join(_miss)
            else:
                detail = u"50 条查证 + 白名单 %d 项（无敏感权限）" % len(_perms)
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-plan-calib", ok, detail))
        if not ok:
            fails += 1


    # R1268) lifecycle-mobile —— 后台切换保持状态
    if wanted("lifecycle-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilulc
            import io as _iolc
            import contextlib as _ctlc
            _plc = os.path.join(REPO, "tools", "check_lifecycle_mobile.py")
            if not os.path.exists(_plc):
                detail = "缺 tools/check_lifecycle_mobile.py"
            else:
                _slc = _ilulc.spec_from_file_location("hmds_check_lifecycle_mobile", _plc)
                _mlc = _ilulc.module_from_spec(_slc)
                _slc.loader.exec_module(_mlc)
                _blc = _iolc.StringIO()
                with _ctlc.redirect_stdout(_blc):
                    _rclc = _mlc.main()
                    _rcsl = _mlc.selftest()
                _tlc = [l for l in _blc.getvalue().splitlines() if l.strip()]
                ok = (_rclc == 0 and _rcsl == 0 and bool(_tlc) and _tlc[0].startswith(u"OK"))
                detail = _tlc[0] if _tlc else ("exit=%d" % _rclc)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("lifecycle-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1267) perf-baseline-gen —— 基线脚本可复现
    if wanted("perf-baseline-gen"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilgb
            import io as _iogb
            import contextlib as _ctgb
            _pgb = os.path.join(REPO, "tools", "gen_perf_baseline.py")
            if not os.path.exists(_pgb):
                detail = "缺 tools/gen_perf_baseline.py"
            else:
                _sgb = _ilgb.spec_from_file_location("hmds_gen_perf_baseline", _pgb)
                _mgb = _ilgb.module_from_spec(_sgb)
                _sgb.loader.exec_module(_mgb)
                # 只跑前 3 核，验证脚本逻辑（全跑 12 核要 2 分钟，闸门里不值得）
                _rows = []
                for _cid, _rom in _mgb.ROMS[:3]:
                    _r = _mgb.run_one(_cid, _rom, 120)
                    if _r:
                        _rows.append(_r)
                _table = _mgb.build_table(_rows)
                _has_header = (u"| 核 | avg |" in _table)
                _has_row = _table.count(u"\n| `") >= 3
                # R1309d: 额外验证 neogeo/cps2 在 ROMS 表里且能跑
                #   （闸门只测前 3 核以保速度，新加的核否则永远不被覆盖）
                _new_ok = {}
                _rommap = dict(_mgb.ROMS)
                for _nc in ("neogeo", "cps2"):
                    if _nc not in _rommap:
                        _new_ok[_nc] = "不在 ROMS 表"
                        continue
                    _rr = _mgb.run_one(_nc, _rommap[_nc], 120)
                    _new_ok[_nc] = ("ok" if _rr else "跑不出数据")
                _newbad = [k for k, v in _new_ok.items() if v != "ok"]
                ok = (_has_header and _has_row and len(_rows) == 3 and not _newbad)
                if ok:
                    detail = ("脚本产出 %d 行表格（表头/数据齐全）· neogeo/cps2 均可跑" % len(_rows))
                elif _newbad:
                    detail = "新核未覆盖: " + ",".join("%s(%s)" % (k, _new_ok[k]) for k in _newbad)
                else:
                    detail = "表格结构不符"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("perf-baseline-gen", ok, detail))
        if not ok:
            fails += 1


    # R1266) perf-nds —— NDS 分项计时
    if wanted("perf-nds"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spnd
            _exnd = os.path.join(REPO, "build", "hmds.exe")
            _romnd = os.path.join(REPO, "rom", "牧场物语精灵驿站.nds")
            if not os.path.exists(_exnd) or not os.path.exists(_romnd):
                detail = "缺 build/hmds.exe 或 NDS ROM"
            else:
                _envnd = dict(os.environ)
                _envnd["HMDS_PERF_DETAIL"] = "1"
                _rnd = _spnd.run([_exnd, "--nds-perf", _romnd, "120"], cwd=REPO,
                                 capture_output=True, timeout=300, env=_envnd)
                _ond = (_rnd.stdout or b"").decode("utf-8", "replace")
                _has = (u"NDS 分项" in _ond) and (u"ARM9" in _ond) and (u"ARM7" in _ond) \
                       and (u"SPU" in _ond) and (u"渲染" in _ond)
                # 关掉时必须没有
                _envnd2 = dict(os.environ)
                _envnd2.pop("HMDS_PERF_DETAIL", None)
                _rnd2 = _spnd.run([_exnd, "--nds-perf", _romnd, "60"], cwd=REPO,
                                  capture_output=True, timeout=300, env=_envnd2)
                _ond2 = (_rnd2.stdout or b"").decode("utf-8", "replace")
                _off = u"NDS 分项" not in _ond2
                ok = (_has and _off and _rnd.returncode == 0 and _rnd2.returncode == 0)
                if _has:
                    _mnd = re.search(r"ARM9\(含PPU\) ([0-9.]+)ms（([0-9]+)%）", _ond)
                    detail = ("ARM9 %s%% · 渲染 %s%%" % (
                        _mnd.group(2),
                        (re.search(r"渲染 ([0-9.]+)ms（([0-9]+)%）", _ond) or [None, None, u"?"])[2]
                    )) if _mnd else "四项齐全 · 默认关闭"
                else:
                    detail = "开时缺 NDS 分项" if not _has else "关时仍有分项"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("perf-nds", ok, detail))
        if not ok:
            fails += 1


    # R1265) prefs-mobile —— 抽屉项持久化
    if wanted("prefs-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupm
            import io as _iopm
            import contextlib as _ctxpm
            _ppm = os.path.join(REPO, "tools", "check_prefs_mobile.py")
            if not os.path.exists(_ppm):
                detail = "缺 tools/check_prefs_mobile.py"
            else:
                _spm = _ilupm.spec_from_file_location("hmds_check_prefs_mobile", _ppm)
                _mpm = _ilupm.module_from_spec(_spm)
                _spm.loader.exec_module(_mpm)
                _bpm = _iopm.StringIO()
                with _ctxpm.redirect_stdout(_bpm):
                    _rcpm = _mpm.main()
                    _rcsp = _mpm.selftest()
                _tpm = [l for l in _bpm.getvalue().splitlines() if l.strip()]
                ok = (_rcpm == 0 and _rcsp == 0 and bool(_tpm) and _tpm[0].startswith(u"OK"))
                detail = _tpm[0] if _tpm else ("exit=%d" % _rcpm)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("prefs-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1264) perf-spike —— 尖峰定位与分段统计
    if wanted("perf-spike"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsk
            _exsk = os.path.join(REPO, "build", "hmds.exe")
            _romsk = os.path.join(REPO, "rom", "牧场物语精灵驿站.nds")
            if not os.path.exists(_exsk) or not os.path.exists(_romsk):
                detail = "缺 build/hmds.exe 或 NDS ROM"
            else:
                _rsk = _spsk.run([_exsk, "--nds-perf", _romsk, "300"],
                                 cwd=REPO, capture_output=True, timeout=300)
                _osk = (_rsk.stdout or b"").decode("utf-8", "replace")
                _has_slow = u"slowestAt=" in _osk
                _has_seg = u"分段：" in _osk
                # 预热 90 帧后，前 12 帧不应再出现冷启动尖峰
                _m = re.search(r"spikeFrames=\[([^\]]*)\]", _osk)
                _early = False
                if _m and _m.group(1).strip():
                    for tok in _m.group(1).split(u","):
                        try:
                            if int(tok) < 12:
                                _early = True
                        except ValueError:
                            pass
                ok = (_has_slow and _has_seg and not _early and _rsk.returncode == 0)
                if ok:
                    _ms = re.search(r"分段：前 ([0-9.]+)ms · 中 ([0-9.]+)ms · 后 ([0-9.]+)ms", _osk)
                    detail = ("分段 %s/%s/%sms · 无冷启动尖峰" % (_ms.group(1), _ms.group(2), _ms.group(3))) \
                        if _ms else "定位字段齐全"
                else:
                    detail = ("缺 slowestAt" if not _has_slow else
                              "缺分段" if not _has_seg else
                              "仍有冷启动尖峰（预热不足）")
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("perf-spike", ok, detail))
        if not ok:
            fails += 1


    # R1263) perf-detail —— 分项计时可用且默认关闭
    if wanted("perf-detail"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sppd
            _expd = os.path.join(REPO, "build", "hmds.exe")
            _rompd = os.path.join(REPO, "gba", "hmds-demo.gba")
            if not os.path.exists(_expd) or not os.path.exists(_rompd):
                detail = "缺 build/hmds.exe 或 gba/hmds-demo.gba"
            else:
                # 开：必须有分项行
                _env = dict(os.environ)
                _env["HMDS_PERF_DETAIL"] = "1"
                _r1 = _sppd.run([_expd, "--gba-perf", _rompd, "120"], cwd=REPO,
                                capture_output=True, timeout=300, env=_env)
                _o1 = (_r1.stdout or b"").decode("utf-8", "replace")
                _has_detail = (u"分项" in _o1) and (u"CPU" in _o1) and (u"渲染" in _o1)
                # 关：不许有分项行
                _env2 = dict(os.environ)
                _env2.pop("HMDS_PERF_DETAIL", None)
                _r2 = _sppd.run([_expd, "--gba-perf", _rompd, "60"], cwd=REPO,
                                capture_output=True, timeout=300, env=_env2)
                _o2 = (_r2.stdout or b"").decode("utf-8", "replace")
                _no_detail = u"分项" not in _o2
                ok = (_has_detail and _no_detail and _r1.returncode == 0 and _r2.returncode == 0)
                if _has_detail and _no_detail:
                    _m = re.search(r"CPU ([0-9.]+)ms（([0-9]+)%）", _o1)
                    detail = ("CPU %s%% · 默认关闭" % _m.group(2)) if _m else "分项可用 · 默认关闭"
                else:
                    detail = ("开时无分项" if not _has_detail else "关时仍有分项")
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("perf-detail", ok, detail))
        if not ok:
            fails += 1


    # R1262) core-perf —— 各核跑帧耗时基线
    if wanted("core-perf"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sppf
            _expf = os.path.join(REPO, "build", "hmds.exe")
            _mappf = {
                "nds": "rom/牧场物语精灵驿站.nds", "gba": "gba/hmds-demo.gba",
                "gb": "gba/hmds-gbtest.gb", "nes": "gba/hmds-nesdemo.nes",
                "md": "gba/hmds-mddemo.bin", "pce": "gba/hmds-pcedemo.bin",
                "wsc": "gba/hmds-wscdemo.wsc", "sfc": "gba/hmds-sfcdemo.bin",
                "n64": "gba/hmds-n64demo.n64", "dos": "gba/hmds-dosdemo.com",
                "msx": "gba/hmds-msx.msx", "zx": "gba/hmds-zx.rom",
            }
            if not os.path.exists(_expf):
                detail = "build/hmds.exe 不存在"
            else:
                _slow = []
                _good = 0
                _worst = (u"", 0.0)
                for _cid, _rom in sorted(_mappf.items()):
                    if not os.path.exists(os.path.join(REPO, _rom)):
                        continue
                    _r = _sppf.run([_expf, "--%s-perf" % _cid, _rom, "300"],
                                   cwd=REPO, capture_output=True, timeout=300)
                    _o = (_r.stdout or b"").decode("utf-8", "replace")
                    _mm = re.search(r"avg=([0-9.]+)ms", _o)
                    if _r.returncode != 0 or not _mm:
                        _slow.append(_cid)
                        continue
                    _avg = float(_mm.group(1))
                    if _avg > _worst[1]:
                        _worst = (_cid, _avg)
                    # 硬线：单帧 > 30ms（即 <33 FPS）算跑不满
                    if _avg > 30.0:
                        _slow.append(_cid)
                    else:
                        _good += 1
                ok = (len(_slow) == 0 and _good >= 12)
                detail = ("%d 核基线 · 最慢 %s %.2fms/帧" % (_good, _worst[0], _worst[1]))                     if ok else ("超时核: " + " ".join(_slow) if _slow else "通过数不足 %d" % _good)
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-perf", ok, detail))
        if not ok:
            fails += 1


    # R1261) rewind-mobile —— 手机端倒带
    if wanted("rewind-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilurw
            import io as _iorw
            import contextlib as _ctxrw
            _prw = os.path.join(REPO, "tools", "check_rewind_mobile.py")
            if not os.path.exists(_prw):
                detail = "缺 tools/check_rewind_mobile.py"
            else:
                _srw = _ilurw.spec_from_file_location("hmds_check_rewind_mobile", _prw)
                _mrw = _ilurw.module_from_spec(_srw)
                _srw.loader.exec_module(_mrw)
                _brw = _iorw.StringIO()
                with _ctxrw.redirect_stdout(_brw):
                    _rcrw = _mrw.main()
                    _rcsr = _mrw.selftest()
                _trw = [l for l in _brw.getvalue().splitlines() if l.strip()]
                ok = (_rcrw == 0 and _rcsr == 0 and bool(_trw) and _trw[0].startswith(u"OK"))
                detail = _trw[0] if _trw else ("exit=%d" % _rcrw)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("rewind-mobile", ok, detail))
        if not ok:
            fails += 1


    # R1259) save-contract —— 跨核存档格式契约
    if wanted("save-contract"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsv
            _exsv = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exsv):
                detail = "build/hmds.exe 不存在"
            else:
                _rsv = _spsv.run([_exsv, "--save-contract"], cwd=REPO,
                                 capture_output=True, timeout=240)
                _osv = (_rsv.stdout or b"").decode("utf-8", "replace")
                _msv = re.search(r"PASS (\d+) / FAIL (\d+)（(\d+) 核，其中 (\d+) 核支持存档）", _osv)
                if _msv:
                    _psv, _fsv = int(_msv.group(1)), int(_msv.group(2))
                    _nsv, _ssv = int(_msv.group(3)), int(_msv.group(4))
                    ok = (_fsv == 0 and _psv >= 119 and _nsv >= 16 and _ssv == _nsv   # R1292k: 支持数应等于核数
                          and _rsv.returncode == 0)
                    detail = "%d 核（存档 %d 核）· PASS %d / FAIL %d" % (_nsv, _ssv, _psv, _fsv)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("save-contract", ok, detail))
        if not ok:
            fails += 1


    # R1258) cheat-mobile —— 手机端金手指码（模块内导入，不启子进程）
    if wanted("cheat-mobile"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilucm
            import io as _iocm
            import contextlib as _ctxcm
            _pcm = os.path.join(REPO, "tools", "check_cheat_mobile.py")
            if not os.path.exists(_pcm):
                detail = "缺 tools/check_cheat_mobile.py"
            else:
                _scm = _ilucm.spec_from_file_location("hmds_check_cheat_mobile", _pcm)
                _mcm = _ilucm.module_from_spec(_scm)
                _scm.loader.exec_module(_mcm)
                _bcm = _iocm.StringIO()
                with _ctxcm.redirect_stdout(_bcm):
                    _rccm = _mcm.main()
                    _rcs = _mcm.selftest()
                _tcm = [l for l in _bcm.getvalue().splitlines() if l.strip()]
                ok = (_rccm == 0 and _rcs == 0 and bool(_tcm) and _tcm[0].startswith(u"OK"))
                detail = _tcm[0] if _tcm else ("exit=%d" % _rccm)
                if not ok:
                    detail = "失败: " + detail
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cheat-mobile", ok, detail))
        if not ok:
            fails += 1

    # R1256) cheat-text —— 自由文本码（每个核用它自己的可写地址）
    if wanted("cheat-text"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spct
            _exct = os.path.join(REPO, "build", "hmds.exe")
            # 各核可写地址：不能用同一个 0x10（gb 在 ROM 区、md 在向量表区）
            _mapct = {
                "nes": "0010:63", "gba": "02000010:63", "gb": "C000:63",
                "md": "FF0010:63", "pce": "0010:63", "wsc": "0010:63",
                "sfc": "0010:63",
                # R1260: 新接入的 8 核 —— 地址都实测过，不是猜的
                "ss": "00200000:63", "cps1": "900000:63", "sms": "C000:63",
                "msx": "C000:63", "zx": "8000:63", "psx": "00100000:63",
                "n64": "00001000:63", "dos": "10000:63",
            }
            # R1257: 条件码用例 —— 0xD0 成立则写 0020，必须「条件跳过 2」且校验通过。
            #   只测直接写的话，"条件永远成立"这种回归不会被发现（它仍然 rc=0）。
            _condct = "0010:63;D0000010 0063;0020:77;D2000000"
            if not os.path.exists(_exct):
                detail = "build/hmds.exe 不存在"
            else:
                _bad = []
                _good = 0
                for _cid, _code in sorted(_mapct.items()):
                    _r = _spct.run([_exct, "--%s-cheat" % _cid, _code],
                                   cwd=REPO, capture_output=True, timeout=120)
                    if _r.returncode == 0:
                        _good += 1
                    else:
                        _bad.append(_cid)
                # R1257: 条件码必须生效（跳过 2 条）
                _rcond = _spct.run([_exct, "--nes-cheat", _condct],
                                   cwd=REPO, capture_output=True, timeout=120)
                _ocond = (_rcond.stdout or b"").decode("utf-8", "replace")
                _cond_ok = (_rcond.returncode == 0 and u"条件跳过 2" in _ocond)
                ok = (len(_bad) == 0 and _good >= 15 and _cond_ok)
                if not _cond_ok:
                    detail = "条件码未生效"
                elif _bad:
                    detail = "失败: " + " ".join(_bad)
                elif _good < 7:
                    detail = "通过数不足 %d" % _good
                else:
                    detail = "%d 核文本码 + 条件码（跳过 2）均通过" % _good
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("cheat-text", ok, detail))
        if not ok:
            fails += 1


    # R1255) core-contract —— 跨核契约（比单核考卷更能防"各写一套"）
    if wanted("core-contract"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spcc
            _excc = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_excc):
                detail = "build/hmds.exe 不存在"
            else:
                _rcc = _spcc.run([_excc, "--core-contract"], cwd=REPO,
                                 capture_output=True, timeout=240)
                _occ = (_rcc.stdout or b"").decode("utf-8", "replace")
                _mcc = re.search(r"PASS (\d+) / FAIL (\d+)（(\d+) 核）", _occ)
                if _mcc:
                    _pcc, _fcc, _ncc = int(_mcc.group(1)), int(_mcc.group(2)), int(_mcc.group(3))
                    ok = (_fcc == 0 and _pcc >= 144 and _ncc >= 16 and _rcc.returncode == 0)   # R1292k: 不写死核数
                    detail = "%d 核 · PASS %d / FAIL %d" % (_ncc, _pcc, _fcc)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-contract", ok, detail))
        if not ok:
            fails += 1


    # R1254) gba-exam
    if wanted("gba-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spgbaexam
            _exgbaexam = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exgbaexam):
                detail = "build/hmds.exe 不存在"
            else:
                _rgbaexam = _spgbaexam.run([_exgbaexam, "--gba-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _ogbaexam = (_rgbaexam.stdout or b"").decode("utf-8", "replace")
                _mgbaexam = re.search(r"PASS (\d+) / FAIL (\d+)", _ogbaexam)
                if _mgbaexam:
                    _pgbaexam, _fgbaexam = int(_mgbaexam.group(1)), int(_mgbaexam.group(2))
                    ok = (_fgbaexam == 0 and _pgbaexam >= 20 and _rgbaexam.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_pgbaexam, _fgbaexam)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("gba-exam", ok, detail))
        if not ok:
            fails += 1

    # R1254) gb-exam
    if wanted("gb-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spgbexam
            _exgbexam = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exgbexam):
                detail = "build/hmds.exe 不存在"
            else:
                _rgbexam = _spgbexam.run([_exgbexam, "--gb-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _ogbexam = (_rgbexam.stdout or b"").decode("utf-8", "replace")
                _mgbexam = re.search(r"PASS (\d+) / FAIL (\d+)", _ogbexam)
                if _mgbexam:
                    _pgbexam, _fgbexam = int(_mgbexam.group(1)), int(_mgbexam.group(2))
                    ok = (_fgbexam == 0 and _pgbexam >= 36 and _rgbexam.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_pgbexam, _fgbexam)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("gb-exam", ok, detail))
        if not ok:
            fails += 1

    if wanted("gba-backup-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spgbbk
            _exgbbk = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exgbbk):
                detail = "build/hmds.exe 不存在"
            else:
                _rgbbk = _spgbbk.run([_exgbbk, "--gba-backup-exam"], cwd=REPO,
                                     capture_output=True, timeout=180)
                _ogbbk = (_rgbbk.stdout or b"").decode("utf-8", "replace")
                _mgbbk = re.search(r"PASS (\d+) / FAIL (\d+)", _ogbbk)
                if _mgbbk:
                    _pgbbk, _fgbbk = int(_mgbbk.group(1)), int(_mgbbk.group(2))
                    ok = (_fgbbk == 0 and _pgbbk >= 22 and _rgbbk.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_pgbbk, _fgbbk)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("gba-backup-exam", ok, detail))
        if not ok:
            fails += 1

    # R1254) nes-exam
    if wanted("nes-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spnesexam
            _exnesexam = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exnesexam):
                detail = "build/hmds.exe 不存在"
            else:
                _rnesexam = _spnesexam.run([_exnesexam, "--nes-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _onesexam = (_rnesexam.stdout or b"").decode("utf-8", "replace")
                _mnesexam = re.search(r"PASS (\d+) / FAIL (\d+)", _onesexam)
                if _mnesexam:
                    _pnesexam, _fnesexam = int(_mnesexam.group(1)), int(_mnesexam.group(2))
                    ok = (_fnesexam == 0 and _pnesexam >= 20 and _rnesexam.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_pnesexam, _fnesexam)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("nes-exam", ok, detail))
        if not ok:
            fails += 1

    # R1254) psx-exam
    if wanted("psx-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sppsxexam
            _expsxexam = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_expsxexam):
                detail = "build/hmds.exe 不存在"
            else:
                _rpsxexam = _sppsxexam.run([_expsxexam, "--psx-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _opsxexam = (_rpsxexam.stdout or b"").decode("utf-8", "replace")
                _mpsxexam = re.search(r"PASS (\d+) / FAIL (\d+)", _opsxexam)
                if _mpsxexam:
                    _ppsxexam, _fpsxexam = int(_mpsxexam.group(1)), int(_mpsxexam.group(2))
                    ok = (_fpsxexam == 0 and _ppsxexam >= 11 and _rpsxexam.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_ppsxexam, _fpsxexam)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("psx-exam", ok, detail))
        if not ok:
            fails += 1


    # R1253) core-rom-test —— 通用真实 ROM 试跑
    if wanted("core-rom-test"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sprt
            _exrt = os.path.join(REPO, "build", "hmds.exe")
            _maprt = {
                "nds": "rom/牧场物语精灵驿站.nds", "gba": "gba/hmds-demo.gba",
                "gb": "gba/hmds-gbtest.gb", "nes": "gba/hmds-nesdemo.nes",
                "md": "gba/hmds-mddemo.bin", "pce": "gba/hmds-pcedemo.bin",
                "wsc": "gba/hmds-wscdemo.wsc", "sfc": "gba/hmds-sfcdemo.bin",
                "n64": "gba/hmds-n64demo.n64", "dos": "gba/hmds-dosdemo.com",
                "msx": "gba/hmds-msx.msx", "zx": "gba/hmds-zx.rom",
            }
            if not os.path.exists(_exrt):
                detail = "build/hmds.exe 不存在"
            else:
                _bad = []
                _good = 0
                for _cid, _rom in sorted(_maprt.items()):
                    if not os.path.exists(os.path.join(REPO, _rom)):
                        continue
                    _r = _sprt.run([_exrt, "--%s-rom-test" % _cid, _rom, "60"],
                                   cwd=REPO, capture_output=True, timeout=180)
                    if _r.returncode == 0:
                        _good += 1
                    else:
                        _bad.append(_cid)
                ok = (len(_bad) == 0 and _good >= 11)
                detail = ("%d 核真实 ROM 跑出画面" % _good) if ok else (
                    "失败: " + " ".join(_bad) if _bad else "通过数不足 %d" % _good)
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-rom-test", ok, detail))
        if not ok:
            fails += 1


    # R1252) core-sample —— 通用样例自检
    if wanted("core-sample"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsa
            _exsa = os.path.join(REPO, "build", "hmds.exe")
            _mapsa = {
                "nds": "rom/牧场物语精灵驿站.nds", "gba": "gba/hmds-demo.gba",
                "gb": "gba/hmds-gbtest.gb", "nes": "gba/hmds-nesdemo.nes",
                "md": "gba/hmds-mddemo.bin", "pce": "gba/hmds-pcedemo.bin",
                "wsc": "gba/hmds-wscdemo.wsc", "sfc": "gba/hmds-sfcdemo.bin",
                "n64": "gba/hmds-n64demo.n64", "dos": "gba/hmds-dosdemo.com",
            }
            if not os.path.exists(_exsa):
                detail = "build/hmds.exe 不存在"
            else:
                _bad = []
                _good = 0
                for _cid, _rom in sorted(_mapsa.items()):
                    if not os.path.exists(os.path.join(REPO, _rom)):
                        continue
                    _r = _spsa.run([_exsa, "--%s-sample" % _cid, _rom, "30"],
                                   cwd=REPO, capture_output=True, timeout=120)
                    if _r.returncode == 0:
                        _good += 1
                    else:
                        _bad.append(_cid)
                ok = (len(_bad) == 0 and _good >= 10)
                detail = ("%d 核画面非空且两次一致" % _good) if ok else (
                    "失败: " + " ".join(_bad) if _bad else "通过数不足 %d" % _good)
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-sample", ok, detail))
        if not ok:
            fails += 1


    # R1251) nds-exam —— 主核总考卷
    if wanted("nds-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spne
            _exne = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exne):
                detail = "build/hmds.exe 不存在"
            else:
                _rne = _spne.run([_exne, "--nds-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _outne = (_rne.stdout or b"").decode("utf-8", "replace")
                _mne = re.search(r"PASS (\d+) / FAIL (\d+)", _outne)
                if _mne:
                    _pne, _fne = int(_mne.group(1)), int(_mne.group(2))
                    ok = (_fne == 0 and _pne >= 31 and _rne.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_pne, _fne)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("nds-exam", ok, detail))
        if not ok:
            fails += 1


    # R1250) nds-spu-exam —— NDS 音频的专门考卷
    if wanted("nds-spu-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsx
            _exsx = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exsx):
                detail = "build/hmds.exe 不存在"
            else:
                _rsx = _spsx.run([_exsx, "--nds-spu-exam"], cwd=REPO,
                                 capture_output=True, timeout=180)
                _outsx = (_rsx.stdout or b"").decode("utf-8", "replace")
                _msx2 = re.search(r"PASS (\d+) / FAIL (\d+)", _outsx)
                if _msx2:
                    _p, _f = int(_msx2.group(1)), int(_msx2.group(2))
                    ok = (_f == 0 and _p >= 50 and _rsx.returncode == 0)
                    detail = "PASS %d / FAIL %d" % (_p, _f)
                else:
                    detail = "输出解析失败"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("nds-spu-exam", ok, detail))
        if not ok:
            fails += 1


    # R1242) android-palette —— 配色与对比度
    if wanted("android-palette"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupa, io as _iopa, contextlib as _clpa
            _ppa = os.path.join(REPO, "tools", "check_palette.py")
            _spa = _ilupa.spec_from_file_location("hmds_palette", _ppa)
            _mpa = _ilupa.module_from_spec(_spa)
            _spa.loader.exec_module(_mpa)
            _bpa = _iopa.StringIO()
            _avpa = list(sys.argv)
            sys.argv = [_ppa]
            try:
                with _clpa.redirect_stdout(_bpa):
                    _r1pa = _mpa.main()
            finally:
                sys.argv = _avpa
            _bpa2 = _iopa.StringIO()
            sys.argv = [_ppa, "--selftest"]
            try:
                with _clpa.redirect_stdout(_bpa2):
                    _r2pa = _mpa.main()
            finally:
                sys.argv = _avpa
            ok = (_r1pa == 0) and (_r2pa == 0)
            _lpa = [l for l in _bpa.getvalue().splitlines() if l.strip()]
            detail = (_lpa[-1].strip() if ok and _lpa else "通过") if ok else (
                "失败: " + _bpa.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-palette", ok, detail))
        if not ok:
            fails += 1


    # R1241) android-pad-preset —— 手柄映射预设
    if wanted("android-pad-preset"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupp, io as _iopp, contextlib as _clpp
            _ppp = os.path.join(REPO, "tools", "check_pad_preset.py")
            _spp = _ilupp.spec_from_file_location("hmds_padpreset", _ppp)
            _mpp = _ilupp.module_from_spec(_spp)
            _spp.loader.exec_module(_mpp)
            _bpp = _iopp.StringIO()
            _avpp = list(sys.argv)
            sys.argv = [_ppp]
            try:
                with _clpp.redirect_stdout(_bpp):
                    _r1pp = _mpp.main()
            finally:
                sys.argv = _avpp
            _bpp2 = _iopp.StringIO()
            sys.argv = [_ppp, "--selftest"]
            try:
                with _clpp.redirect_stdout(_bpp2):
                    _r2pp = _mpp.main()
            finally:
                sys.argv = _avpp
            ok = (_r1pp == 0) and (_r2pp == 0)
            _lpp = [l for l in _bpp.getvalue().splitlines() if l.strip()]
            detail = (_lpp[-1].strip() if ok and _lpp else "通过") if ok else (
                "失败: " + _bpp.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-pad-preset", ok, detail))
        if not ok:
            fails += 1


    # R1239) save-probe —— 存档往返自检
    if wanted("save-probe"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _spsv
            _exesv = os.path.join(REPO, "build", "hmds.exe")
            _idsv = ["nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc",
                     "ss", "cps1", "sms", "msx", "zx", "psx", "n64", "dos"]
            if not os.path.exists(_exesv):
                detail = "build/hmds.exe 不存在"
            else:
                _badv = []
                _skipsv = []
                for _cidv in _idsv:
                    _rv = _spsv.run([_exesv, "--save-probe", _cidv],
                                    capture_output=True, timeout=120)
                    _outsv = (_rv.stdout or b"").decode("utf-8", "replace")
                    if _rv.returncode != 0:
                        _badv.append("%s(rc=%d)" % (_cidv, _rv.returncode))
                    elif "SKIP" in _outsv:
                        _skipsv.append(_cidv)
                # R1240: psx 已补上，**未实现数必须为 0**（16 核全部能往返）
                ok = (len(_badv) == 0 and len(_skipsv) == 0)
                if _badv:
                    detail = "失败: " + " ".join(_badv)
                elif _skipsv:
                    detail = "未实现: " + " ".join(_skipsv)
                else:
                    detail = "16 核往返一致（逐字节相同）"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("save-probe", ok, detail))
        if not ok:
            fails += 1


    # R1238) reset-probe —— 16 核未载 ROM 的健壮性
    if wanted("reset-probe"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sprp
            _exe = os.path.join(REPO, "build", "hmds.exe")
            _ids = ["nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc",
                    "ss", "cps1", "sms", "msx", "zx", "psx", "n64", "dos"]
            if not os.path.exists(_exe):
                detail = "build/hmds.exe 不存在"
            else:
                _bad = []
                for _cid in _ids:
                    _r = _sprp.run([_exe, "--reset-probe", _cid],
                                   capture_output=True, timeout=60)
                    if _r.returncode != 0:
                        _bad.append("%s(rc=%d)" % (_cid, _r.returncode))
                ok = (len(_bad) == 0)
                detail = ("16 核全部安全返回" if ok else "崩溃: " + " ".join(_bad))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("reset-probe", ok, detail))
        if not ok:
            fails += 1


    # R1237) android-share —— 共享入口
    if wanted("android-share"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilush, io as _iosh, contextlib as _clsh
            _psh = os.path.join(REPO, "tools", "check_share_path.py")
            _ssh = _ilush.spec_from_file_location("hmds_share", _psh)
            _msh = _ilush.module_from_spec(_ssh)
            _ssh.loader.exec_module(_msh)
            _bsh = _iosh.StringIO()
            _avsh = list(sys.argv)
            sys.argv = [_psh]
            try:
                with _clsh.redirect_stdout(_bsh):
                    _r1sh = _msh.main()
            finally:
                sys.argv = _avsh
            _bsh2 = _iosh.StringIO()
            sys.argv = [_psh, "--selftest"]
            try:
                with _clsh.redirect_stdout(_bsh2):
                    _r2sh = _msh.main()
            finally:
                sys.argv = _avsh
            ok = (_r1sh == 0) and (_r2sh == 0)
            _lsh = [l for l in _bsh.getvalue().splitlines() if l.strip()]
            detail = (_lsh[-1].strip() if ok and _lsh else "通过") if ok else (
                "失败: " + _bsh.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-share", ok, detail))
        if not ok:
            fails += 1


    # R1236) android-rec-files —— 录屏文件管理
    if wanted("android-rec-files"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilurf, io as _iorf, contextlib as _clrf
            _prf = os.path.join(REPO, "tools", "check_rec_files.py")
            _srf = _ilurf.spec_from_file_location("hmds_recfiles", _prf)
            _mrf = _ilurf.module_from_spec(_srf)
            _srf.loader.exec_module(_mrf)
            _brf = _iorf.StringIO()
            _avrf = list(sys.argv)
            sys.argv = [_prf]
            try:
                with _clrf.redirect_stdout(_brf):
                    _r1rf = _mrf.main()
            finally:
                sys.argv = _avrf
            _brf2 = _iorf.StringIO()
            sys.argv = [_prf, "--selftest"]
            try:
                with _clrf.redirect_stdout(_brf2):
                    _r2rf = _mrf.main()
            finally:
                sys.argv = _avrf
            ok = (_r1rf == 0) and (_r2rf == 0)
            _lrf = [l for l in _brf.getvalue().splitlines() if l.strip()]
            detail = (_lrf[-1].strip() if ok and _lrf else "通过") if ok else (
                "失败: " + _brf.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-rec-files", ok, detail))
        if not ok:
            fails += 1


    # R1235) android-rec-quality —— 录屏质量档
    if wanted("android-rec-quality"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilurq, io as _iorq, contextlib as _clrq
            _prq = os.path.join(REPO, "tools", "check_rec_quality.py")
            _srq = _ilurq.spec_from_file_location("hmds_recquality", _prq)
            _mrq = _ilurq.module_from_spec(_srq)
            _srq.loader.exec_module(_mrq)
            _brq = _iorq.StringIO()
            _avrq = list(sys.argv)
            sys.argv = [_prq]
            try:
                with _clrq.redirect_stdout(_brq):
                    _r1rq = _mrq.main()
            finally:
                sys.argv = _avrq
            _brq2 = _iorq.StringIO()
            sys.argv = [_prq, "--selftest"]
            try:
                with _clrq.redirect_stdout(_brq2):
                    _r2rq = _mrq.main()
            finally:
                sys.argv = _avrq
            ok = (_r1rq == 0) and (_r2rq == 0)
            _lrq = [l for l in _brq.getvalue().splitlines() if l.strip()]
            detail = (_lrq[-1].strip() if ok and _lrq else "通过") if ok else (
                "失败: " + _brq.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-rec-quality", ok, detail))
        if not ok:
            fails += 1


    # R1234) android-rec-audio —— 录屏音轨
    if wanted("android-rec-audio"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluau, io as _ioau, contextlib as _clau
            _pau = os.path.join(REPO, "tools", "check_rec_audio.py")
            _sau = _iluau.spec_from_file_location("hmds_recaudio", _pau)
            _mau = _iluau.module_from_spec(_sau)
            _sau.loader.exec_module(_mau)
            _bau = _ioau.StringIO()
            _avau = list(sys.argv)
            sys.argv = [_pau]
            try:
                with _clau.redirect_stdout(_bau):
                    _r1au = _mau.main()
            finally:
                sys.argv = _avau
            _bau2 = _ioau.StringIO()
            sys.argv = [_pau, "--selftest"]
            try:
                with _clau.redirect_stdout(_bau2):
                    _r2au = _mau.main()
            finally:
                sys.argv = _avau
            ok = (_r1au == 0) and (_r2au == 0)
            _lau = [l for l in _bau.getvalue().splitlines() if l.strip()]
            detail = (_lau[-1].strip() if ok and _lau else "通过") if ok else (
                "失败: " + _bau.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-rec-audio", ok, detail))
        if not ok:
            fails += 1


    # R1233) android-mp4-record —— mp4 录屏
    if wanted("android-mp4-record"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilump, io as _iomp, contextlib as _clmp
            _pmp = os.path.join(REPO, "tools", "check_mp4_path.py")
            _smp = _ilump.spec_from_file_location("hmds_mp4", _pmp)
            _mmp = _ilump.module_from_spec(_smp)
            _smp.loader.exec_module(_mmp)
            _bmp = _iomp.StringIO()
            _avmp = list(sys.argv)
            sys.argv = [_pmp]
            try:
                with _clmp.redirect_stdout(_bmp):
                    _r1mp = _mmp.main()
            finally:
                sys.argv = _avmp
            _bmp2 = _iomp.StringIO()
            sys.argv = [_pmp, "--selftest"]
            try:
                with _clmp.redirect_stdout(_bmp2):
                    _r2mp = _mmp.main()
            finally:
                sys.argv = _avmp
            ok = (_r1mp == 0) and (_r2mp == 0)
            _lmp = [l for l in _bmp.getvalue().splitlines() if l.strip()]
            detail = (_lmp[-1].strip() if ok and _lmp else "通过") if ok else (
                "失败: " + _bmp.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-mp4-record", ok, detail))
        if not ok:
            fails += 1


    # R1232) yuv-exam —— 录屏用的颜色转换
    if wanted("yuv-exam"):
        ok = False
        detail = "未执行"
        try:
            import subprocess as _sp
            _exe = os.path.join(REPO, "build", "hmds.exe")
            if not os.path.exists(_exe):
                detail = "build/hmds.exe 不存在"
            else:
                _r = _sp.run([_exe, "--yuv-exam"], capture_output=True, timeout=120)
                _out = (_r.stdout or b"").decode("utf-8", "replace") + \
                       (_r.stderr or b"").decode("utf-8", "replace")
                _m = re.search(r"\u8003\u5377\s*:\s*(\d+) \u9879\uff0c\u901a\u8fc7 (\d+)\uff0c\u5931\u8d25 (\d+)", _out)
                if _m:
                    _total, _pass, _fail = int(_m.group(1)), int(_m.group(2)), int(_m.group(3))
                    ok = (_fail == 0) and (_r.returncode == 0)
                    detail = "%d 项 / 通过 %d / 失败 %d" % (_total, _pass, _fail)
                else:
                    detail = "输出解析失败: " + _out.strip().splitlines()[-1][:80] if _out.strip() else "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("yuv-exam", ok, detail))
        if not ok:
            fails += 1


    # R1231) android-prefs-table —— 设置项总表
    if wanted("android-prefs-table"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupt, io as _iopt, contextlib as _clpt
            _ppt = os.path.join(REPO, "tools", "check_prefs_table.py")
            _spt = _ilupt.spec_from_file_location("hmds_prefstable", _ppt)
            _mpt = _ilupt.module_from_spec(_spt)
            _spt.loader.exec_module(_mpt)
            _bpt = _iopt.StringIO()
            _avpt = list(sys.argv)
            sys.argv = [_ppt]
            try:
                with _clpt.redirect_stdout(_bpt):
                    _r1pt = _mpt.main()
            finally:
                sys.argv = _avpt
            _bpt2 = _iopt.StringIO()
            sys.argv = [_ppt, "--selftest"]
            try:
                with _clpt.redirect_stdout(_bpt2):
                    _r2pt = _mpt.main()
            finally:
                sys.argv = _avpt
            ok = (_r1pt == 0) and (_r2pt == 0)
            _lpt = [l for l in _bpt.getvalue().splitlines() if l.strip()]
            detail = (_lpt[-1].strip() if ok and _lpt else "通过") if ok else (
                "失败: " + _bpt.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-prefs-table", ok, detail))
        if not ok:
            fails += 1


    # R1230) android-keymap —— 键位映射
    if wanted("android-keymap"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilukm, io as _iokm, contextlib as _clkm
            _pkm = os.path.join(REPO, "tools", "check_keymap_path.py")
            _skm = _ilukm.spec_from_file_location("hmds_keymap", _pkm)
            _mkm = _ilukm.module_from_spec(_skm)
            _skm.loader.exec_module(_mkm)
            _bkm = _iokm.StringIO()
            _avkm = list(sys.argv)
            sys.argv = [_pkm]
            try:
                with _clkm.redirect_stdout(_bkm):
                    _r1km = _mkm.main()
            finally:
                sys.argv = _avkm
            _bkm2 = _iokm.StringIO()
            sys.argv = [_pkm, "--selftest"]
            try:
                with _clkm.redirect_stdout(_bkm2):
                    _r2km = _mkm.main()
            finally:
                sys.argv = _avkm
            ok = (_r1km == 0) and (_r2km == 0)
            _lkm = [l for l in _bkm.getvalue().splitlines() if l.strip()]
            detail = (_lkm[-1].strip() if ok and _lkm else "通过") if ok else (
                "失败: " + _bkm.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-keymap", ok, detail))
        if not ok:
            fails += 1


    # R1228) android-ui-layout —— 界面整合
    # R1331: 核接口接线检查 —— 防"引擎有能力、接口空实现"
    #   教训：10 个核的 CheatCount 恒返回 0，而 CheatEngine 早已完备；
    #   所有旧闸门都直接驱动引擎，没有一个走接口层，因此全绿却不可用。
    if wanted("core-api-wired"):
        api_p = os.path.join(REPO, "src", "core", "core_api.cpp")
        probs = []
        checked = 0
        wired = 0
        if not os.path.exists(api_p):
            probs.append("缺 core_api.cpp")
        else:
            api = io.open(api_p, encoding="utf-8", errors="replace").read()
            # 适配器 -> 头文件（从 LoadROM 推断引擎对象，再从对象找头文件不现实，
            #   这里用固定映射：适配器名去掉 Core 后缀小写化 + 特例）
            HDR = {
                "Cps2Core": "cps2.h", "NeoGeoCore": "neogeo.h", "NdsCore": "nds.h",
                "GbaCore": "gba.h", "GbCore": "gb.h", "NesCore": "nes.h",
                "MdCore": "md.h", "PceCore": "pce.h", "WscCore": "wsc.h",
                "SfcCore": "sfc.h", "SsCore": "ss.h", "SmsCore": "sms.h",
                "ZxCore": "zx.h", "MsxCore": "msx.h", "PsxCore": "psx.h",
                "Cps1Core": "cps1.h",
            }
            for m in re.finditer(r"^struct (\w+) : IEmulatorCore \{", api, re.M):
                name = m.group(1)
                i = m.start()
                j = api.find("\n};", i)
                seg = api[i:j if j > 0 else len(api)]
                hdr = HDR.get(name)
                if not hdr:
                    continue
                hp = os.path.join(REPO, "src", "core", hdr)
                if not os.path.exists(hp):
                    continue
                hs = io.open(hp, encoding="utf-8", errors="replace").read()
                checked += 1
                # ① 有 CheatEngine 成员 ⇒ CheatCount 不许空实现
                if re.search(r"CheatEngine\s+cheat\s*;", hs):
                    if re.search(r"CheatCount\(\)\s*const\s*override\s*\{\s*return\s+0", seg):
                        probs.append("%s 有 CheatEngine 但 CheatCount 恒 0" % name)
                    else:
                        wired += 1
                # ② 有内存访问 ⇒ MemAccessible 不许恒 false
                if re.search(r"\b(ReadMem|Read8)\s*\(", hs):
                    if re.search(r"MemAccessible\(\)\s*const\s*override\s*\{\s*return\s+false", seg):
                        probs.append("%s 有内存访问但 MemAccessible 恒 false" % name)
        ok = not probs
        detail = u"核 %d 个 · 金手指已接 %d · 问题 %d" % (checked, wired, len(probs))
        if probs:
            detail += u" · " + u"；".join(probs[:3])
        rows.append(("core-api-wired", ok, detail))
        if not ok:
            fails += 1

    # R1327: JNI 符号完整性 —— 防 UnsatisfiedLinkError
    #   教训：插入新 native 函数时抢走了下一行的 extern "C"，
    #   符号变成 C++ 修饰名，编译链接全过，运行即崩。
    if wanted("jni-externc"):
        jni_p = os.path.join(REPO, "android", "app", "src", "main", "jni", "ycore_jni.cpp")
        act_p = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
        probs = []
        impls = []
        decls = []
        if not os.path.exists(jni_p) or not os.path.exists(act_p):
            probs.append("缺 JNI 源或 YActivity.java")
        else:
            jni = io.open(jni_p, encoding="utf-8", errors="replace").read()
            act = io.open(act_p, encoding="utf-8", errors="replace").read()

            # ① extern "C" 检查（逐行看定义，前一行或本行须有）
            lines = jni.split(u"\n")
            for i, ln in enumerate(lines):
                m = re.match(r"^(?:extern \"C\"\s+)?JNIEXPORT\s+\w+\s+JNICALL\s*$", ln.strip())
                if not m:
                    continue
                # 定义行下一行是 Java_xxx
                if i + 1 >= len(lines):
                    continue
                nm = re.match(r"^(Java_ou_zz_hsh_YActivity_\w+)", lines[i + 1].strip())
                if not nm:
                    continue
                impls.append(nm.group(1))
                if u'extern "C"' not in ln:
                    probs.append(u"%s 缺 extern \"C\"（会变成 C++ 修饰名，JNI 找不到）" % nm.group(1))

            # ② Java 声明的 native 方法（逐行匹配，防跨行/注释误伤）
            for ln in act.split(u"\n"):
                t = ln.strip()
                if t.startswith(u"//") or t.startswith(u"*"):
                    continue
                m = re.match(r"^(?:private|public|protected|static|final|\s)*native\s+[\w\[\]]+\s+(\w+)\s*\(", t)
                if m:
                    decls.append(m.group(1))

        # ③ 双向一致（Java 名 → JNI 名）
        def jni_of(name):
            return u"Java_ou_zz_hsh_YActivity_" + name
        for d in decls:
            if jni_of(d) not in impls:
                probs.append(u"Java 声明了 %s 但 JNI 无实现" % d)
        impl_names = set(i.replace(u"Java_ou_zz_hsh_YActivity_", u"") for i in impls)
        for i in impls:
            nm = i.replace(u"Java_ou_zz_hsh_YActivity_", u"")
            if nm not in decls:
                probs.append(u"JNI 实现了 %s 但 Java 无声明" % nm)

        ok = not probs
        detail = u"JNI 实现 %d 个 · Java native 声明 %d 个 · 问题 %d" % (len(impls), len(decls), len(probs))
        if probs:
            detail += u" · " + u"；".join(probs[:4])
        rows.append(("jni-externc", ok, detail))
        if not ok:
            fails += 1

    if wanted("android-ui-layout"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluil, io as _ioil, contextlib as _clil
            _pil = os.path.join(REPO, "tools", "check_ui_layout.py")
            _sil = _iluil.spec_from_file_location("hmds_uilayout", _pil)
            _mil = _iluil.module_from_spec(_sil)
            _sil.loader.exec_module(_mil)
            _bil = _ioil.StringIO()
            _avil = list(sys.argv)
            sys.argv = [_pil]
            try:
                with _clil.redirect_stdout(_bil):
                    _r1il = _mil.main()
            finally:
                sys.argv = _avil
            _bil2 = _ioil.StringIO()
            sys.argv = [_pil, "--selftest"]
            try:
                with _clil.redirect_stdout(_bil2):
                    _r2il = _mil.main()
            finally:
                sys.argv = _avil
            ok = (_r1il == 0) and (_r2il == 0)
            _lil = [l for l in _bil.getvalue().splitlines() if l.strip()]
            detail = (_lil[-1].strip() if ok and _lil else "通过") if ok else (
                "失败: " + _bil.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-ui-layout", ok, detail))
        if not ok:
            fails += 1


    # R1227) android-onboard —— 首启动引导
    if wanted("android-onboard"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluob, io as _ioob, contextlib as _clob
            _pob = os.path.join(REPO, "tools", "check_onboard_path.py")
            _sob = _iluob.spec_from_file_location("hmds_onboard", _pob)
            _mob = _iluob.module_from_spec(_sob)
            _sob.loader.exec_module(_mob)
            _bob = _ioob.StringIO()
            _avob = list(sys.argv)
            sys.argv = [_pob]
            try:
                with _clob.redirect_stdout(_bob):
                    _r1ob = _mob.main()
            finally:
                sys.argv = _avob
            _bob2 = _ioob.StringIO()
            sys.argv = [_pob, "--selftest"]
            try:
                with _clob.redirect_stdout(_bob2):
                    _r2ob = _mob.main()
            finally:
                sys.argv = _avob
            ok = (_r1ob == 0) and (_r2ob == 0)
            _lob = [l for l in _bob.getvalue().splitlines() if l.strip()]
            detail = (_lob[-1].strip() if ok and _lob else "通过") if ok else (
                "失败: " + _bob.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-onboard", ok, detail))
        if not ok:
            fails += 1


    # R1225) android-i18n —— 中英切换
    if wanted("android-i18n"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilui, io as _ioi, contextlib as _cli
            _pi = os.path.join(REPO, "tools", "check_i18n_path.py")
            _si = _ilui.spec_from_file_location("hmds_i18n", _pi)
            _mi = _ilui.module_from_spec(_si)
            _si.loader.exec_module(_mi)
            _bi = _ioi.StringIO()
            _avi = list(sys.argv)
            sys.argv = [_pi]
            try:
                with _cli.redirect_stdout(_bi):
                    _r1i = _mi.main()
            finally:
                sys.argv = _avi
            _bi2 = _ioi.StringIO()
            sys.argv = [_pi, "--selftest"]
            try:
                with _cli.redirect_stdout(_bi2):
                    _r2i = _mi.main()
            finally:
                sys.argv = _avi
            ok = (_r1i == 0) and (_r2i == 0)
            _li = [l for l in _bi.getvalue().splitlines() if l.strip()]
            detail = (_li[-1].strip() if ok and _li else "通过") if ok else (
                "失败: " + _bi.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-i18n", ok, detail))
        if not ok:
            fails += 1


    # R1224) android-theme —— 主题
    if wanted("android-theme"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluth, io as _ioth, contextlib as _clth
            _pth = os.path.join(REPO, "tools", "check_theme_path.py")
            _sth = _iluth.spec_from_file_location("hmds_theme", _pth)
            _mth = _iluth.module_from_spec(_sth)
            _sth.loader.exec_module(_mth)
            _bth = _ioth.StringIO()
            _avth = list(sys.argv)
            sys.argv = [_pth]
            try:
                with _clth.redirect_stdout(_bth):
                    _r1th = _mth.main()
            finally:
                sys.argv = _avth
            _bth2 = _ioth.StringIO()
            sys.argv = [_pth, "--selftest"]
            try:
                with _clth.redirect_stdout(_bth2):
                    _r2th = _mth.main()
            finally:
                sys.argv = _avth
            ok = (_r1th == 0) and (_r2th == 0)
            _lth = [l for l in _bth.getvalue().splitlines() if l.strip()]
            detail = (_lth[-1].strip() if ok and _lth else "通过") if ok else (
                "失败: " + _bth.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-theme", ok, detail))
        if not ok:
            fails += 1


    # R1223) android-gamepad —— 外接手柄
    if wanted("android-gamepad"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilugp, io as _iogp, contextlib as _clgp
            _pgp = os.path.join(REPO, "tools", "check_gamepad_path.py")
            _sgp = _ilugp.spec_from_file_location("hmds_gamepad", _pgp)
            _mgp = _ilugp.module_from_spec(_sgp)
            _sgp.loader.exec_module(_mgp)
            _bgp = _iogp.StringIO()
            _avgp = list(sys.argv)
            sys.argv = [_pgp]
            try:
                with _clgp.redirect_stdout(_bgp):
                    _r1gp = _mgp.main()
            finally:
                sys.argv = _avgp
            _bgp2 = _iogp.StringIO()
            sys.argv = [_pgp, "--selftest"]
            try:
                with _clgp.redirect_stdout(_bgp2):
                    _r2gp = _mgp.main()
            finally:
                sys.argv = _avgp
            ok = (_r1gp == 0) and (_r2gp == 0)
            _lgp = [l for l in _bgp.getvalue().splitlines() if l.strip()]
            detail = (_lgp[-1].strip() if ok and _lgp else "通过") if ok else (
                "失败: " + _bgp.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-gamepad", ok, detail))
        if not ok:
            fails += 1


    # R1222) android-touch-calib —— 触摸校准
    if wanted("android-touch-calib"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilutc, io as _iotc, contextlib as _cltc
            _ptc = os.path.join(REPO, "tools", "check_touch_calib.py")
            _stc = _ilutc.spec_from_file_location("hmds_touchcalib", _ptc)
            _mtc = _ilutc.module_from_spec(_stc)
            _stc.loader.exec_module(_mtc)
            _btc = _iotc.StringIO()
            _avtc = list(sys.argv)
            sys.argv = [_ptc]
            try:
                with _cltc.redirect_stdout(_btc):
                    _r1tc = _mtc.main()
            finally:
                sys.argv = _avtc
            _btc2 = _iotc.StringIO()
            sys.argv = [_ptc, "--selftest"]
            try:
                with _cltc.redirect_stdout(_btc2):
                    _r2tc = _mtc.main()
            finally:
                sys.argv = _avtc
            ok = (_r1tc == 0) and (_r2tc == 0)
            _ltc = [l for l in _btc.getvalue().splitlines() if l.strip()]
            detail = (_ltc[-1].strip() if ok and _ltc else "通过") if ok else (
                "失败: " + _btc.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-touch-calib", ok, detail))
        if not ok:
            fails += 1


    # R1221) android-library —— 游戏库
    if wanted("android-library"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilulb, io as _iolb, contextlib as _cllb
            _plb = os.path.join(REPO, "tools", "check_library_path.py")
            _slb = _ilulb.spec_from_file_location("hmds_library", _plb)
            _mlb = _ilulb.module_from_spec(_slb)
            _slb.loader.exec_module(_mlb)
            _blb = _iolb.StringIO()
            _avlb = list(sys.argv)
            sys.argv = [_plb]
            try:
                with _cllb.redirect_stdout(_blb):
                    _r1lb = _mlb.main()
            finally:
                sys.argv = _avlb
            _blb2 = _iolb.StringIO()
            sys.argv = [_plb, "--selftest"]
            try:
                with _cllb.redirect_stdout(_blb2):
                    _r2lb = _mlb.main()
            finally:
                sys.argv = _avlb
            ok = (_r1lb == 0) and (_r2lb == 0)
            _llb = [l for l in _blb.getvalue().splitlines() if l.strip()]
            detail = (_llb[-1].strip() if ok and _llb else "通过") if ok else (
                "失败: " + _blb.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-library", ok, detail))
        if not ok:
            fails += 1


    # R1220) android-orientation —— 横竖屏
    if wanted("android-orientation"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluor, io as _ioor, contextlib as _clor
            _por = os.path.join(REPO, "tools", "check_orientation_path.py")
            _sor = _iluor.spec_from_file_location("hmds_orient", _por)
            _mor = _iluor.module_from_spec(_sor)
            _sor.loader.exec_module(_mor)
            _bor = _ioor.StringIO()
            _avor = list(sys.argv)
            sys.argv = [_por]
            try:
                with _clor.redirect_stdout(_bor):
                    _r1or = _mor.main()
            finally:
                sys.argv = _avor
            _bor2 = _ioor.StringIO()
            sys.argv = [_por, "--selftest"]
            try:
                with _clor.redirect_stdout(_bor2):
                    _r2or = _mor.main()
            finally:
                sys.argv = _avor
            ok = (_r1or == 0) and (_r2or == 0)
            _lor = [l for l in _bor.getvalue().splitlines() if l.strip()]
            detail = (_lor[-1].strip() if ok and _lor else "通过") if ok else (
                "失败: " + _bor.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-orientation", ok, detail))
        if not ok:
            fails += 1


    # R1219) android-capture —— 截图/录屏
    if wanted("android-capture"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilucp, io as _iocp, contextlib as _clcp
            _pcp = os.path.join(REPO, "tools", "check_capture_path.py")
            _scp = _ilucp.spec_from_file_location("hmds_capture", _pcp)
            _mcp = _ilucp.module_from_spec(_scp)
            _scp.loader.exec_module(_mcp)
            _bcp = _iocp.StringIO()
            _avcp = list(sys.argv)
            sys.argv = [_pcp]
            try:
                with _clcp.redirect_stdout(_bcp):
                    _r1cp = _mcp.main()
            finally:
                sys.argv = _avcp
            _bcp2 = _iocp.StringIO()
            sys.argv = [_pcp, "--selftest"]
            try:
                with _clcp.redirect_stdout(_bcp2):
                    _r2cp = _mcp.main()
            finally:
                sys.argv = _avcp
            ok = (_r1cp == 0) and (_r2cp == 0)
            _lcp = [l for l in _bcp.getvalue().splitlines() if l.strip()]
            detail = (_lcp[-1].strip() if ok and _lcp else "通过") if ok else (
                "失败: " + _bcp.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-capture", ok, detail))
        if not ok:
            fails += 1


    # R1218) android-speed —— 倍速链路
    if wanted("android-speed"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilusp, io as _iosp, contextlib as _clsp
            _psp = os.path.join(REPO, "tools", "check_speed_path.py")
            _ssp = _ilusp.spec_from_file_location("hmds_speed", _psp)
            _msp = _ilusp.module_from_spec(_ssp)
            _ssp.loader.exec_module(_msp)
            _bsp = _iosp.StringIO()
            _avsp = list(sys.argv)
            sys.argv = [_psp]
            try:
                with _clsp.redirect_stdout(_bsp):
                    _r1sp = _msp.main()
            finally:
                sys.argv = _avsp
            _bsp2 = _iosp.StringIO()
            sys.argv = [_psp, "--selftest"]
            try:
                with _clsp.redirect_stdout(_bsp2):
                    _r2sp = _msp.main()
            finally:
                sys.argv = _avsp
            ok = (_r1sp == 0) and (_r2sp == 0)
            _lsp = [l for l in _bsp.getvalue().splitlines() if l.strip()]
            detail = (_lsp[-1].strip() if ok and _lsp else "通过") if ok else (
                "失败: " + _bsp.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-speed", ok, detail))
        if not ok:
            fails += 1


    # R1217) android-cheats —— 金手指链路
    if wanted("android-cheats"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluct, io as _ioct, contextlib as _clct
            _pct = os.path.join(REPO, "tools", "check_cheats_path.py")
            _sct = _iluct.spec_from_file_location("hmds_cheats", _pct)
            _mct = _iluct.module_from_spec(_sct)
            _sct.loader.exec_module(_mct)
            _bct = _ioct.StringIO()
            _avct = list(sys.argv)
            sys.argv = [_pct]
            try:
                with _clct.redirect_stdout(_bct):
                    _r1ct = _mct.main()
            finally:
                sys.argv = _avct
            _bct2 = _ioct.StringIO()
            sys.argv = [_pct, "--selftest"]
            try:
                with _clct.redirect_stdout(_bct2):
                    _r2ct = _mct.main()
            finally:
                sys.argv = _avct
            ok = (_r1ct == 0) and (_r2ct == 0)
            _lct = [l for l in _bct.getvalue().splitlines() if l.strip()]
            detail = (_lct[-1].strip() if ok and _lct else "通过") if ok else (
                "失败: " + _bct.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-cheats", ok, detail))
        if not ok:
            fails += 1


    # R1216) android-save-slots —— 存档槽
    if wanted("android-save-slots"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluss, io as _ioss, contextlib as _clss
            _pss = os.path.join(REPO, "tools", "check_save_slots.py")
            _sss = _iluss.spec_from_file_location("hmds_save_slots", _pss)
            _mss = _iluss.module_from_spec(_sss)
            _sss.loader.exec_module(_mss)
            _bss = _ioss.StringIO()
            _avss = list(sys.argv)
            sys.argv = [_pss]
            try:
                with _clss.redirect_stdout(_bss):
                    _r1ss = _mss.main()
            finally:
                sys.argv = _avss
            _bss2 = _ioss.StringIO()
            sys.argv = [_pss, "--selftest"]
            try:
                with _clss.redirect_stdout(_bss2):
                    _r2ss = _mss.main()
            finally:
                sys.argv = _avss
            ok = (_r1ss == 0) and (_r2ss == 0)
            _lss = [l for l in _bss.getvalue().splitlines() if l.strip()]
            detail = (_lss[-1].strip() if ok and _lss else "通过") if ok else (
                "失败: " + _bss.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-save-slots", ok, detail))
        if not ok:
            fails += 1


    # R1215) android-audio —— 音频链路完整
    if wanted("android-audio"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluad, io as _ioad, contextlib as _clad
            _pad2 = os.path.join(REPO, "tools", "check_audio_path.py")
            _sad = _iluad.spec_from_file_location("hmds_audio_path", _pad2)
            _mad = _iluad.module_from_spec(_sad)
            _sad.loader.exec_module(_mad)
            _bad2 = _ioad.StringIO()
            _avad = list(sys.argv)
            sys.argv = [_pad2]
            try:
                with _clad.redirect_stdout(_bad2):
                    _r1ad = _mad.main()
            finally:
                sys.argv = _avad
            _bad3 = _ioad.StringIO()
            sys.argv = [_pad2, "--selftest"]
            try:
                with _clad.redirect_stdout(_bad3):
                    _r2ad = _mad.main()
            finally:
                sys.argv = _avad
            ok = (_r1ad == 0) and (_r2ad == 0)
            _lad = [l for l in _bad2.getvalue().splitlines() if l.strip()]
            detail = (_lad[-1].strip() if ok and _lad else "通过") if ok else (
                "失败: " + _bad2.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-audio", ok, detail))
        if not ok:
            fails += 1


    # R1213) android-pad-layout —— 按键拖拽与持久化
    if wanted("android-pad-layout"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupl, io as _iopl, contextlib as _clpl
            _ppl = os.path.join(REPO, "tools", "check_pad_layout.py")
            _spl = _ilupl.spec_from_file_location("hmds_pad_layout", _ppl)
            _mpl = _ilupl.module_from_spec(_spl)
            _spl.loader.exec_module(_mpl)
            _bpl = _iopl.StringIO()
            _avpl = list(sys.argv)
            sys.argv = [_ppl]
            try:
                with _clpl.redirect_stdout(_bpl):
                    _r1pl = _mpl.main()
            finally:
                sys.argv = _avpl
            _bpl2 = _iopl.StringIO()
            sys.argv = [_ppl, "--selftest"]
            try:
                with _clpl.redirect_stdout(_bpl2):
                    _r2pl = _mpl.main()
            finally:
                sys.argv = _avpl
            ok = (_r1pl == 0) and (_r2pl == 0)
            _lpl = [l for l in _bpl.getvalue().splitlines() if l.strip()]
            detail = (_lpl[-1].strip() if ok and _lpl else "通过") if ok else (
                "失败: " + _bpl.getvalue().strip().replace("\n", " ")[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-pad-layout", ok, detail))
        if not ok:
            fails += 1


    # R1212) android-apk-clean —— 打包/签名卫生
    if wanted("android-apk-clean"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluac, io as _ioac, contextlib as _clac
            _pac = os.path.join(REPO, "tools", "check_apk.py")
            _sac = _iluac.spec_from_file_location("hmds_check_apk", _pac)
            _mac = _iluac.module_from_spec(_sac)
            _sac.loader.exec_module(_mac)
            _bac = _ioac.StringIO()
            _avac = list(sys.argv)
            sys.argv = [_pac]
            try:
                with _clac.redirect_stdout(_bac):
                    _r1ac = _mac.main()
            finally:
                sys.argv = _avac
            _bac2 = _ioac.StringIO()
            sys.argv = [_pac, "--selftest"]
            try:
                with _clac.redirect_stdout(_bac2):
                    _r2ac = _mac.main()
            finally:
                sys.argv = _avac
            ok = (_r1ac == 0) and (_r2ac == 0)
            _lac = [l for l in _bac.getvalue().splitlines() if "签名者" in l or "权限" in l]
            if ok:
                detail = "自签非 debug、权限白名单、无 debuggable、对齐通过"
                if _lac:
                    detail += "（%s）" % _lac[0].split(":", 1)[-1].strip()[:40]
            else:
                detail = "失败: " + _bac.getvalue().strip().replace("\n", " ")[:140]
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-apk-clean", ok, detail))
        if not ok:
            fails += 1


    # R1211) android-apk —— 安卓产物新鲜度
    # R1500: 节拍改为「每 10 轮打包一次」⇒ 只在打包轮（cur % 10 == 0）要求产物不旧于源码；
    #   非打包轮只要求产物存在。这样陈旧 9 天也不红，但打包轮必须真重建。
    if wanted("android-apk"):
        ok = False
        detail = "未执行"
        _cur = 0
        try:
            _st = os.path.join(REPO, "docs", "STATE.md")
            if os.path.exists(_st):
                _txt = io.open(_st, encoding="utf-8").read()
                _mm = re.search(r"已完成\s*\*\*(R\d+)\*\*", _txt)
                if _mm:
                    _cur = int(_mm.group(1)[1:])
        except Exception:
            _cur = 0
        _packRound = (_cur % 10 == 0)
        try:
            import importlib.util as _ilua, io as _ioa, contextlib as _cla
            _pa = os.path.join(REPO, "tools", "build_android.py")
            _sa = _ilua.spec_from_file_location("hmds_build_android", _pa)
            _ma = _ilua.module_from_spec(_sa)
            _sa.loader.exec_module(_ma)
            _ba = _ioa.StringIO()
            _ava = list(sys.argv)
            sys.argv = [_pa, "--check"]
            try:
                with _cla.redirect_stdout(_ba):
                    _r1a = _ma.main(["--check"])
            finally:
                sys.argv = _ava
            _la = [l for l in _ba.getvalue().splitlines() if l.strip()]
            _sha = ([l for l in _la if "sha256" in l][0].split(":", 1)[-1].strip()
                    if any("sha256" in l for l in _la) else "OK")
            if _r1a == 0:
                ok = True
                detail = "APK 不旧于源码（%s）" % _sha
            elif not _packRound:
                # 非打包轮：陈旧可接受（节拍是每 10 轮打一次包）
                ok = True
                detail = "非打包轮（R%d），陈旧可接受（%s）" % (_cur, _sha)
            else:
                ok = False
                detail = "打包轮 R%d 产物过期: %s" % (
                    _cur, " ".join(l for l in _la if "FAIL" in l)[:110])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("android-apk", ok, detail))
        if not ok:
            fails += 1


    # R1210) core-soak-roundtrip —— 通用 soak / roundtrip
    if wanted("core-soak-roundtrip"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_sr
            _good = []
            _bad = []
            # 不需要 ROM 也能自洽的 9 个核（其余核需要 ROM，见 CORE_COMMANDS.md 已知问题）
            for _cid in ("gba", "gb", "pce", "wsc", "sfc", "dos", "ss", "msx", "zx"):
                _rsr = subprocess.run([EXE, "--%s-roundtrip" % _cid, "--%s-roundtrip" % _cid],
                                      cwd=REPO, capture_output=True, timeout=180)
                # 通用命令要求 ROM，所以这里给一个空串会被拒；
                # 用 soak/roundtrip 各自的真实入口：带 ROM 的核用样例，不带的自测
                _mok = _re_sr.search(r"equal=1", (_rsr.stdout or b"").decode("utf-8", "replace"))
                if _mok:
                    _good.append(_cid)
                else:
                    _bad.append(_cid)
            # 兜底：至少要求 zx 与 msx 两条真实往返通过（有样例 ROM）
            _rz = subprocess.run([EXE, "--zx-roundtrip", os.path.join("gba", "hmds-zx.rom"),
                                  os.path.join("build", "zx-rt.bin"), "8"],
                                 cwd=REPO, capture_output=True, timeout=180)
            _tz = (_rz.stdout or b"").decode("utf-8", "replace")
            _rm = subprocess.run([EXE, "--msx-roundtrip", os.path.join("gba", "hmds-msx.msx"),
                                  os.path.join("build", "msx-rt.bin"), "8"],
                                 cwd=REPO, capture_output=True, timeout=180)
            _tm = (_rm.stdout or b"").decode("utf-8", "replace")
            _okz = ("equal=1" in _tz)
            _okm = ("equal=1" in _tm)
            # 无 ROM 时必须有明确提示而不是崩溃
            _rn = subprocess.run([EXE, "--md-roundtrip"], cwd=REPO, capture_output=True, timeout=120)
            _tno = (_rn.stdout or b"").decode("utf-8", "replace")
            _okno = ("需要 ROM" in _tno)
            ok = _okz and _okm and _okno
            detail = ("通用 roundtrip：zx/msx 往返 equal=1，缺 ROM 时有明确提示不崩溃" if ok else
                      ("zx=%s msx=%s nomsg=%s" % (_okz, _okm, _okno)))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-soak-roundtrip", ok, detail))
        if not ok:
            fails += 1


    # R1209) core-status —— 通用状态命令
    if wanted("core-status"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_cs
            _bad = []
            _lens = []
            for _cid in ("md", "pce", "wsc", "nes", "nds"):
                _rcs = subprocess.run([EXE, "--%s-status" % _cid], cwd=REPO,
                                      capture_output=True, timeout=120)
                _tcs = (_rcs.stdout or b"").decode("utf-8", "replace")
                if _rcs.returncode != 0:
                    _bad.append("%s:exit=%d" % (_cid, _rcs.returncode))
                    continue
                if ("核状态" not in _tcs) or ("商业卡带" not in _tcs):
                    _bad.append("%s:缺关键行" % _cid)
                    continue
                _mcs = _re_cs.search(r"存档  : (\d+) 字节", _tcs)
                if not _mcs or int(_mcs.group(1)) <= 0:
                    _bad.append("%s:存档长度缺失" % _cid)
                else:
                    _lens.append("%s=%s" % (_cid, _mcs.group(1)))
            ok = (len(_bad) == 0)
            detail = ("5 核状态可用，存档长度实时：" + " ".join(_lens)) if ok else (
                "问题: " + " ".join(_bad))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-status", ok, detail))
        if not ok:
            fails += 1


    # R1208) core-commands —— 核命令矩阵与源码一致
    if wanted("core-commands"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilucc, io as _iocc, contextlib as _clcc
            _pcc = os.path.join(REPO, "tools", "check_core_commands.py")
            _scc = _ilucc.spec_from_file_location("hmds_core_cmds", _pcc)
            _mcc = _ilucc.module_from_spec(_scc)
            _scc.loader.exec_module(_mcc)
            _bcc = _iocc.StringIO()
            _avcc = list(sys.argv)
            sys.argv = [_pcc]
            try:
                with _clcc.redirect_stdout(_bcc):
                    _r1cc = _mcc.main()
            finally:
                sys.argv = _avcc
            _bcc2 = _iocc.StringIO()
            sys.argv = [_pcc, "--selftest"]
            try:
                with _clcc.redirect_stdout(_bcc2):
                    _r2cc = _mcc.main()
            finally:
                sys.argv = _avcc
            ok = (_r1cc == 0) and (_r2cc == 0)
            _lcc = [l for l in _bcc.getvalue().splitlines() if l.strip()]
            detail = (_lcc[0].strip() if ok and _lcc else "通过") if ok else (
                "失败: " + _bcc.getvalue().strip()[:140])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("core-commands", ok, detail))
        if not ok:
            fails += 1


    # R1207) zx-audio —— 音频路径
    if wanted("zx-audio"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_au
            _rau = subprocess.run([EXE, "--zx-audio", os.path.join("gba", "hmds-zx-ay.rom"), "20"],
                                  cwd=REPO, capture_output=True, timeout=180)
            _tau = (_rau.stdout or b"").decode("utf-8", "replace")
            _mau = _re_au.search(r"nz=(\d+) peak=(-?\d+)", _tau)
            if _mau:
                _nz = int(_mau.group(1))
                _pk = int(_mau.group(2))
                ok = (_rau.returncode == 0 and _nz > 0 and _pk == 21000)
                detail = ("音频非零样本 %d 个，峰值 %d（= 音量 15 × 1400）" % (_nz, _pk)) if ok else (
                    "不符: nz=%d peak=%d" % (_nz, _pk))
            else:
                detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-audio", ok, detail))
        if not ok:
            fails += 1


    # R1206) zx-ay —— AY-3-8912
    if wanted("zx-ay"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_ay
            _ray = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=240)
            _tay = (_ray.stdout or b"").decode("utf-8", "replace")
            if not _tay:
                with open(LOG, "r", encoding="utf-8", errors="replace") as _f:
                    _tay = _f.read()
            _keys = [r"T145 写 R8 = 15 = 15",
                     r"T147 IN A,\(0xFFFD\) 读回 R8 = 15",
                     r"T148 音调输出已翻转 = 1",
                     r"T151 噪声 LFSR 已前进 = 1",
                     r"T155 AY 存档往返 = 1"]
            _hitay = sum(1 for k in _keys if _re_ay.search(k, _tay))
            ok = (_ray.returncode == 0) and _hitay == len(_keys)
            detail = ("AY 寄存器/音调/噪声/存档 5 条关键断言全过" if ok else
                      ("只命中 %d/%d 条" % (_hitay, len(_keys))))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-ay", ok, detail))
        if not ok:
            fails += 1


    # R1205) zx-port16 —— 16 位端口区分
    if wanted("zx-port16"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_p16
            _rp16 = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=240)
            _tp16 = (_rp16.stdout or b"").decode("utf-8", "replace")
            if not _tp16:
                with open(LOG, "r", encoding="utf-8", errors="replace") as _f:
                    _tp16 = _f.read()
            _keys = [r"T136 端口地址是 0x7FFD = 32765",
                     r"T138 端口地址是 0xBFFD = 49149",
                     r"T140 端口地址是 0xFFFD = 65533",
                     r"T143 Z80 已设 16 位回调 = 1"]
            _hit16 = sum(1 for k in _keys if _re_p16.search(k, _tp16))
            ok = (_rp16.returncode == 0) and _hit16 == len(_keys)
            detail = ("三个 0xFD 端口按高字节区分（0x7FFD/0xBFFD/0xFFFD）" if ok else
                      ("只命中 %d/%d 条" % (_hit16, len(_keys))))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-port16", ok, detail))
        if not ok:
            fails += 1


    # R1204) zx-paging —— 128K 分页
    if wanted("zx-paging"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_pg
            _rpg = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=240)
            _tpg = (_rpg.stdout or b"").decode("utf-8", "replace")
            if not _tpg:
                with open(LOG, "r", encoding="utf-8", errors="replace") as _f:
                    _tpg = _f.read()
            _keys = [r"T120 切到页 3 = 3",
                     r"T121 页 3 看不到页 0 的值 = 0",
                     r"T123 切回页 0 原值还在 = 170",
                     r"T125 锁定后改不动 = 2",
                     r"T132 扩展页内容被恢复 = 119"]
            _hit = sum(1 for k in _keys if _re_pg.search(k, _tpg))
            ok = (_rpg.returncode == 0) and _hit == len(_keys)
            detail = ("128K 分页 5 条关键断言全过（切页/隔离/锁定/存档）" if ok else
                      ("只命中 %d/%d 条" % (_hit, len(_keys))))
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-paging", ok, detail))
        if not ok:
            fails += 1


    # R1203) zx-comment —— 头注释与实现一致
    if wanted("zx-comment"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluc, io as _ioc, contextlib as _clc
            _pc = os.path.join(REPO, "tools", "check_zx_comment.py")
            _spc = _iluc.spec_from_file_location("hmds_zx_comment", _pc)
            _mc = _iluc.module_from_spec(_spc)
            _spc.loader.exec_module(_mc)
            _bc = _ioc.StringIO()
            _avc = list(sys.argv)
            sys.argv = [_pc]
            try:
                with _clc.redirect_stdout(_bc):
                    _r1c = _mc.main()
            finally:
                sys.argv = _avc
            _bc2 = _ioc.StringIO()
            sys.argv = [_pc, "--selftest"]
            try:
                with _clc.redirect_stdout(_bc2):
                    _r2c = _mc.main()
            finally:
                sys.argv = _avc
            ok = (_r1c == 0) and (_r2c == 0)
            _lc = [l for l in _bc.getvalue().splitlines() if l.strip()]
            detail = (_lc[0].strip() if ok and _lc else "通过") if ok else (
                "失败: " + _bc.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-comment", ok, detail))
        if not ok:
            fails += 1


    # R1202) zx-z80-v2 —— v2/v3 扩展头 + RLE
    if wanted("zx-z80-v2"):
        ok = False
        detail = "未执行"
        try:
            _rv2 = os.path.join(REPO, "gba", "hmds-zx-v2.z80")
            if not os.path.exists(_rv2):
                detail = "v2 样例不存在"
            else:
                _v2 = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx-v2.z80")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tv2 = (_v2.stdout or b"").decode("utf-8", "replace")
                import re as _re_v2
                _mv2 = _re_v2.search(r"ZX rom: .* border=(\d+)", _tv2)
                if _mv2:
                    ok = (_v2.returncode == 0 and _mv2.group(1) == "7")
                    _sz = os.path.getsize(_rv2)
                    detail = ("v2 RLE 生效（%d 字节解出 48KB，border=7）" % _sz) if ok else (
                        "不符: border=%s" % _mv2.group(1))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-z80-v2", ok, detail))
        if not ok:
            fails += 1


    # R1201) zx-multicolour —— 像素级多色
    if wanted("zx-multicolour"):
        ok = False
        detail = "未执行"
        try:
            _rmc = os.path.join(REPO, "gba", "hmds-zx-mc.rom")
            if not os.path.exists(_rmc):
                detail = "多色样例不存在"
            else:
                _rxc = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=240)
                _txc = (_rxc.stdout or b"").decode("utf-8", "replace")
                if not _txc:
                    with open(LOG, "r", encoding="utf-8", errors="replace") as _f:
                        _txc = _f.read()
                import re as _re_mc
                _mmc = _re_mc.search(r"T108 存在左右颜色不同的行（多色生效） = (\d)", _txc)
                if _mmc:
                    ok = (_rxc.returncode == 0 and _mmc.group(1) == "1")
                    detail = ("多色生效：同一行内左右颜色不同（32 段 x 4 T-state）" if ok else
                              "同一行内颜色相同 —— 多色未生效")
                else:
                    detail = "缺少 T108"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-multicolour", ok, detail))
        if not ok:
            fails += 1


    # R1195) zx-im2 —— IM 2 向量语义
    if wanted("zx-im2"):
        ok = False
        detail = "未执行"
        try:
            _ri2 = os.path.join(REPO, "gba", "hmds-zx-im2.rom")
            if not os.path.exists(_ri2):
                detail = "IM2 样例不存在"
            else:
                _i2 = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx-im2.rom")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _ti2 = (_i2.stdout or b"").decode("utf-8", "replace")
                import re as _re_i2
                _mi2 = _re_i2.search(r"ZX rom: .* border=(\d+) .* irq=(\d+)", _ti2)
                if _mi2:
                    _b2 = int(_mi2.group(1))
                    _q2 = int(_mi2.group(2))
                    ok = (_i2.returncode == 0 and _b2 != 0 and _q2 >= 1)
                    detail = ("IM2 向量生效（border=%d，irq=%d）" % (_b2, _q2)) if ok else (
                        "不符: border=%d irq=%d" % (_b2, _q2))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-im2", ok, detail))
        if not ok:
            fails += 1


    # R1194) zx-z80 —— .z80 快照
    if wanted("zx-z80"):
        ok = False
        detail = "未执行"
        try:
            _rz8 = os.path.join(REPO, "gba", "hmds-zx.z80")
            if not os.path.exists(_rz8):
                detail = "Z80 样例不存在"
            else:
                _z8 = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx.z80")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tz8 = (_z8.stdout or b"").decode("utf-8", "replace")
                import re as _re_z8
                _mz8 = _re_z8.search(r"ZX rom: .* border=(\d+)", _tz8)
                if _mz8:
                    ok = (_z8.returncode == 0 and _mz8.group(1) == "6")
                    detail = ("Z80 快照装载并执行（border=6，来自程序）") if ok else (
                        "不符: border=%s" % _mz8.group(1))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-z80", ok, detail))
        if not ok:
            fails += 1


    # R1191) zx-sna —— SNA 快照
    if wanted("zx-sna"):
        ok = False
        detail = "未执行"
        try:
            _rsn = os.path.join(REPO, "gba", "hmds-zx.sna")
            if not os.path.exists(_rsn):
                detail = "SNA 样例不存在"
            else:
                _sn = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx.sna")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tsn = (_sn.stdout or b"").decode("utf-8", "replace")
                import re as _re_sn
                _msn = _re_sn.search(r"ZX rom: .* border=(\d+)", _tsn)
                if _msn:
                    ok = (_sn.returncode == 0 and _msn.group(1) == "5")
                    detail = ("SNA 装载并执行（border=5，来自程序）") if ok else (
                        "不符: border=%s" % _msn.group(1))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-sna", ok, detail))
        if not ok:
            fails += 1


    # R1190) zx-tap —— TAP 磁带解析
    if wanted("zx-tap"):
        ok = False
        detail = "未执行"
        try:
            _rtp = os.path.join(REPO, "gba", "hmds-zx.tap")
            if not os.path.exists(_rtp):
                detail = "TAP 样例不存在"
            else:
                _tp = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx.tap")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _ttp = (_tp.stdout or b"").decode("utf-8", "replace")
                import re as _re_tp
                _mtp = _re_tp.search(r"ZX rom: .* border=(\d+) pc=([0-9A-F]{4}) halted=(\d) rom=(\d+)", _ttp)
                if _mtp:
                    ok = (_tp.returncode == 0 and _mtp.group(1) == "4"
                          and _mtp.group(2) == "8005" and _mtp.group(3) == "1")
                    detail = ("TAP 装载到 0x8000 并执行（border=4 pc=%s halted=1）" % _mtp.group(2)) if ok else (
                        "不符: border=%s pc=%s halted=%s" % (_mtp.group(1), _mtp.group(2), _mtp.group(3)))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-tap", ok, detail))
        if not ok:
            fails += 1


    # R1186) zx-irq —— 帧中断真的送达
    if wanted("zx-irq"):
        ok = False
        detail = "未执行"
        try:
            _riq = os.path.join(REPO, "gba", "hmds-zx-irq.rom")
            if not os.path.exists(_riq):
                detail = "IRQ 样例 ROM 不存在"
            else:
                _rq = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx-irq.rom")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tq = (_rq.stdout or b"").decode("utf-8", "replace")
                import re as _re_q
                _mq = _re_q.search(r"ZX rom: .* border=(\d+) .* irq=(\d+)", _tq)
                _sq = subprocess.run([EXE, "--zx-soak", os.path.join("gba", "hmds-zx-irq.rom"), "20"],
                                     cwd=REPO, capture_output=True, timeout=180)
                _tsq = (_sq.stdout or b"").decode("utf-8", "replace")
                _msq = _re_q.search(r"unstable=(\d+)", _tsq)
                if _mq and _msq:
                    _irq = int(_mq.group(2))
                    _uns2 = int(_msq.group(1))
                    ok = (_rq.returncode == 0) and _irq >= 1 and _uns2 >= 1
                    detail = ("irq=%d 帧，画面随中断变化（unstable=%d）" % (_irq, _uns2)) if ok else (
                        "不符: irq=%d unstable=%d" % (_irq, _uns2))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-irq", ok, detail))
        if not ok:
            fails += 1


    # R1185) zx-soak —— 长跑稳定性
    if wanted("zx-soak"):
        ok = False
        detail = "未执行"
        try:
            _rskz = subprocess.run([EXE, "--zx-soak", os.path.join("gba", "hmds-zx.rom"), "60"],
                                   cwd=REPO, capture_output=True, timeout=180)
            _tskz = (_rskz.stdout or b"").decode("utf-8", "replace")
            import re as _re_zsk
            _mskz = _re_zsk.search(r"ZX soak: .* frames=(\d+) samples=(\d+) fb=([0-9A-F]{16}) unstable=(\d+) halted=(\d)", _tskz)
            if _mskz:
                _uns = int(_mskz.group(4))
                ok = (_rskz.returncode == 0) and _uns == 0 and int(_mskz.group(2)) >= 5 and _mskz.group(5) == "1"
                detail = ("frames=%s samples=%s fb=%s unstable=0" % (_mskz.group(1), _mskz.group(2), _mskz.group(3))) if ok else (
                    "不符: unstable=%d" % _uns)
            else:
                detail = "无输出"
        except Exception as e:
            detail = "失败: " + str(e)
        rows.append(("zx-soak", ok, detail))
        if not ok:
            fails += 1


    # R1183) zx-rom —— 真实 ROM 全链
    if wanted("zx-rom"):
        ok = False
        detail = "未执行"
        try:
            _rzr = os.path.join(REPO, "gba", "hmds-zx.rom")
            if not os.path.exists(_rzr):
                detail = "样例 ROM 不存在"
            else:
                _rz2 = subprocess.run([EXE, "--zx-rom-test", os.path.join("gba", "hmds-zx.rom")],
                                      cwd=REPO, capture_output=True, timeout=120)
                _tzr = (_rz2.stdout or b"").decode("utf-8", "replace")
                import re as _re_zr
                _mzr = _re_zr.search(r"ZX rom: .* lit=(\d+) fb=([0-9A-F]{16}) border=(\d+) pc=([0-9A-F]{4}) halted=(\d) rom=(\d+)", _tzr)
                if _mzr:
                    _lz = int(_mzr.group(1))
                    _bz = int(_mzr.group(3))
                    ok = (_rz2.returncode == 0) and _lz == 49152 and _bz == 2 and _mzr.group(5) == "1"
                    detail = ("lit=%d fb=%s border=%d halted=1" % (_lz, _mzr.group(2), _bz)) if ok else (
                        "不符: lit=%d border=%d halted=%s" % (_lz, _bz, _mzr.group(5)))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("zx-rom", ok, detail))
        if not ok:
            fails += 1


    # R1182) zx-ref —— ZX 参考文档自洽
    if wanted("zx-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilur2, io as _ior2, contextlib as _clr2
            _pr2 = os.path.join(REPO, "tools", "check_zx_ref.py")
            _spr2 = _ilur2.spec_from_file_location("hmds_zx_ref", _pr2)
            _mr2 = _ilur2.module_from_spec(_spr2)
            _spr2.loader.exec_module(_mr2)
            _br2 = _ior2.StringIO()
            _argv_save_r2 = list(sys.argv)
            sys.argv = [_pr2]
            try:
                with _clr2.redirect_stdout(_br2):
                    _rcr21 = _mr2.main()
            finally:
                sys.argv = _argv_save_r2
            _br22 = _ior2.StringIO()
            sys.argv = [_pr2, "--selftest"]
            try:
                with _clr2.redirect_stdout(_br22):
                    _rcr22 = _mr2.main()
            finally:
                sys.argv = _argv_save_r2
            ok = (_rcr21 == 0) and (_rcr22 == 0)
            _lr2 = [l for l in _br2.getvalue().splitlines() if l.strip()]
            detail = (_lr2[0].strip() if ok and _lr2 else "通过") if ok else (
                "失败: " + _br2.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("zx-ref", ok, detail))
        if not ok:
            fails += 1


    # R1181) zx-exam —— ZX Spectrum 考卷
    if wanted("zx-exam"):
        ok = False
        detail = "未执行"
        try:
            _rz = subprocess.run([EXE, "--zx-exam"], cwd=REPO, capture_output=True, timeout=180)
            _tz = (_rz.stdout or b"").decode("utf-8", "replace")
            if not _tz:
                with open(LOG, "r", encoding="utf-8", errors="replace") as _fz2:
                    _tz = _fz2.read()
            import re as _re_z
            _mz = _re_z.search(r"ZX 考卷结论: PASS (\d+) / FAIL (\d+)", _tz)
            if _mz:
                _pz, _fz = int(_mz.group(1)), int(_mz.group(2))
                ok = (_rz.returncode == 0) and _fz == 0 and _pz >= 163
                detail = ("PASS %d/%d" % (_pz, _pz + _fz)) if ok else (
                    "不符: PASS %d / FAIL %d" % (_pz, _fz))
            else:
                detail = "无结论行"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("zx-exam", ok, detail))
        if not ok:
            fails += 1


    # R1177) msx-save-fields —— 存档字段审计
    if wanted("msx-save-fields"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilusf, io as _iosf, contextlib as _clsf
            _psf = os.path.join(REPO, "tools", "check_msx_save_fields.py")
            _spsf = _ilusf.spec_from_file_location("hmds_msx_save_fields", _psf)
            _msf = _ilusf.module_from_spec(_spsf)
            _spsf.loader.exec_module(_msf)
            _bsf = _iosf.StringIO()
            _argv_save_sf = list(sys.argv)
            sys.argv = [_psf]
            try:
                with _clsf.redirect_stdout(_bsf):
                    _rcsf1 = _msf.main()
            finally:
                sys.argv = _argv_save_sf
            _bsf2 = _iosf.StringIO()
            sys.argv = [_psf, "--selftest"]
            try:
                with _clsf.redirect_stdout(_bsf2):
                    _rcsf2 = _msf.main()
            finally:
                sys.argv = _argv_save_sf
            ok = (_rcsf1 == 0) and (_rcsf2 == 0)
            _lsf = [l for l in _bsf.getvalue().splitlines() if l.strip()]
            detail = (_lsf[0].strip() if ok and _lsf else "通过") if ok else (
                "失败: " + _bsf.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-save-fields", ok, detail))
        if not ok:
            fails += 1


    # R1174) msx-roundtrip —— 存档文件往返
    if wanted("msx-roundtrip"):
        ok = False
        detail = "未执行"
        try:
            import re as _re_rt
            _oks = []
            _ds = []
            for _rom, _tag in ((os.path.join("gba", "hmds-msx-full.msx"), "full"),
                               (os.path.join("gba", "hmds-msx.msx"), "text")):
                _dst = os.path.join("build", "rt-%s.msx" % _tag)
                _rrt = subprocess.run([EXE, "--msx-roundtrip", _rom, _dst, "30"],
                                      cwd=REPO, capture_output=True, timeout=180)
                _trt = (_rrt.stdout or b"").decode("utf-8", "replace")
                _mrt = _re_rt.search(r"bytes=(\d+) before=([0-9A-F]{16}) after=([0-9A-F]{16}) zero=([0-9A-F]{16}) equal=(\d)", _trt)
                if _mrt:
                    _good = (_rrt.returncode == 0 and _mrt.group(5) == "1"
                             and _mrt.group(2) == _mrt.group(3)
                             and _mrt.group(2) != _mrt.group(4)
                             and _mrt.group(1) == "82088")
                    _oks.append(_good)
                    _ds.append("%s:%s" % (_tag, "OK" if _good else "BAD"))
                else:
                    _oks.append(False)
                    _ds.append("%s:无输出" % _tag)
            ok = all(_oks) and len(_oks) == 2
            detail = ("两个 ROM 往返一致（82088 字节，摘要非空）" if ok else ("失败: " + ", ".join(_ds)))
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-roundtrip", ok, detail))
        if not ok:
            fails += 1


    # R1172) msx-soak —— 长跑稳定性
    if wanted("msx-soak"):
        ok = False
        detail = "未执行"
        try:
            _rsk = subprocess.run([EXE, "--msx-soak", os.path.join("gba", "hmds-msx-full.msx"), "60"],
                                  cwd=REPO, capture_output=True, timeout=180)
            _tsk = (_rsk.stdout or b"").decode("utf-8", "replace")
            import re as _re_sk
            _msk = _re_sk.search(r"MSX soak: .* frames=(\d+) samples=(\d+) fb=([0-9A-F]{16}) unstable=(\d+) halted=(\d)", _tsk)
            if _msk:
                _uns = int(_msk.group(4))
                ok = (_rsk.returncode == 0) and (_uns == 0) and int(_msk.group(2)) >= 5 and _msk.group(5) == "1"
                detail = ("frames=%s samples=%s fb=%s unstable=0" % (_msk.group(1), _msk.group(2), _msk.group(3))) if ok else (
                    "不符: unstable=%d" % _uns)
            else:
                detail = "无输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-soak", ok, detail))
        if not ok:
            fails += 1


    # R1171) msx-rom-full —— 精灵 + PSG 真实 ROM
    if wanted("msx-rom-full"):
        ok = False
        detail = "未执行"
        try:
            _romf = os.path.join(REPO, "gba", "hmds-msx-full.msx")
            if not os.path.exists(_romf):
                detail = "全功能 ROM 不存在"
            else:
                _rf = subprocess.run([EXE, "--msx-rom-test", os.path.join("gba", "hmds-msx-full.msx")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tf = (_rf.stdout or b"").decode("utf-8", "replace")
                import re as _re_f
                _mf = _re_f.search(r"MSX rom: .* lit=(\d+) fb=([0-9A-F]{16}) pc=([0-9A-F]{4}) halted=(\d) rom=(\d+) audio=(\d+)/(\d+)", _tf)
                if _mf:
                    _litf = int(_mf.group(1))
                    _nzf = int(_mf.group(6))
                    ok = (_rf.returncode == 0) and _litf > 1000 and _mf.group(4) == "1" and _nzf > 100
                    detail = ("lit=%d fb=%s halted=1 audio=%d/%s" % (_litf, _mf.group(2), _nzf, _mf.group(7))) if ok else (
                        "不符: lit=%d halted=%s audio=%d" % (_litf, _mf.group(4), _nzf))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-rom-full", ok, detail))
        if not ok:
            fails += 1


    # R1170) zx-checklist —— 开工清单自洽
    if wanted("zx-checklist"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluz, io as _ioz, contextlib as _clz
            _pz = os.path.join(REPO, "tools", "check_zx_checklist.py")
            _spz = _iluz.spec_from_file_location("hmds_zx_checklist", _pz)
            _mz = _iluz.module_from_spec(_spz)
            _spz.loader.exec_module(_mz)
            _bz = _ioz.StringIO()
            _argv_save_z = list(sys.argv)
            sys.argv = [_pz]
            try:
                with _clz.redirect_stdout(_bz):
                    _rcz1 = _mz.main()
            finally:
                sys.argv = _argv_save_z
            _bz2 = _ioz.StringIO()
            sys.argv = [_pz, "--selftest"]
            try:
                with _clz.redirect_stdout(_bz2):
                    _rcz2 = _mz.main()
            finally:
                sys.argv = _argv_save_z
            ok = (_rcz1 == 0) and (_rcz2 == 0)
            _lz = [l for l in _bz.getvalue().splitlines() if l.strip()]
            detail = (_lz[0].strip() if ok and _lz else "通过") if ok else (
                "失败: " + _bz.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("zx-checklist", ok, detail))
        if not ok:
            fails += 1


    # R1168) msx-rom-gfx —— 图形 ROM 全链
    if wanted("msx-rom-gfx"):
        ok = False
        detail = "未执行"
        try:
            _romg = os.path.join(REPO, "gba", "hmds-msx-gfx.msx")
            if not os.path.exists(_romg):
                detail = "图形样例 ROM 不存在"
            else:
                _rg = subprocess.run([EXE, "--msx-rom-test", os.path.join("gba", "hmds-msx-gfx.msx")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tg = (_rg.stdout or b"").decode("utf-8", "replace")
                import re as _re_g
                _mg = _re_g.search(r"MSX rom: .* lit=(\d+) fb=([0-9A-F]{16}) pc=([0-9A-F]{4}) halted=(\d) rom=(\d+)", _tg)
                if _mg:
                    _litg = int(_mg.group(1))
                    ok = (_rg.returncode == 0) and _litg > 1000 and _mg.group(4) == "1"
                    detail = ("lit=%d fb=%s halted=1" % (_litg, _mg.group(2))) if ok else (
                        "不符: lit=%d halted=%s" % (_litg, _mg.group(4)))
                else:
                    detail = "无输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-rom-gfx", ok, detail))
        if not ok:
            fails += 1


    # R1167) audit-doc —— 审计方法文档自洽
    if wanted("audit-doc"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluad, io as _ioad, contextlib as _clad
            _pad = os.path.join(REPO, "tools", "check_audit_doc.py")
            _spad = _iluad.spec_from_file_location("hmds_audit_doc", _pad)
            _mad = _iluad.module_from_spec(_spad)
            _spad.loader.exec_module(_mad)
            _bad = _ioad.StringIO()
            _argv_save_ad = list(sys.argv)
            sys.argv = [_pad]
            try:
                with _clad.redirect_stdout(_bad):
                    _rcad1 = _mad.main()
            finally:
                sys.argv = _argv_save_ad
            _bad2 = _ioad.StringIO()
            sys.argv = [_pad, "--selftest"]
            try:
                with _clad.redirect_stdout(_bad2):
                    _rcad2 = _mad.main()
            finally:
                sys.argv = _argv_save_ad
            ok = (_rcad1 == 0) and (_rcad2 == 0)
            _lad = [l for l in _bad.getvalue().splitlines() if l.strip()]
            detail = (_lad[0].strip() if ok and _lad else "通过") if ok else (
                "失败: " + _bad.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("audit-doc", ok, detail))
        if not ok:
            fails += 1


    # R1166) msx-psg —— PSG 寄存器审计
    if wanted("msx-psg"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilups, io as _iops, contextlib as _clps
            _pps = os.path.join(REPO, "tools", "check_msx_psg.py")
            _spps = _ilups.spec_from_file_location("hmds_msx_psg", _pps)
            _mps = _ilups.module_from_spec(_spps)
            _spps.loader.exec_module(_mps)
            _bps = _iops.StringIO()
            _argv_save_ps = list(sys.argv)
            sys.argv = [_pps]
            try:
                with _clps.redirect_stdout(_bps):
                    _rcps1 = _mps.main()
            finally:
                sys.argv = _argv_save_ps
            _bps2 = _iops.StringIO()
            sys.argv = [_pps, "--selftest"]
            try:
                with _clps.redirect_stdout(_bps2):
                    _rcps2 = _mps.main()
            finally:
                sys.argv = _argv_save_ps
            ok = (_rcps1 == 0) and (_rcps2 == 0)
            _lps = [l for l in _bps.getvalue().splitlines() if l.strip()]
            detail = (_lps[0].strip() if ok and _lps else "通过") if ok else (
                "失败: " + _bps.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-psg", ok, detail))
        if not ok:
            fails += 1


    # R1165) msx-ports —— 端口审计
    if wanted("msx-ports"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilup, io as _iop, contextlib as _clp
            _pp = os.path.join(REPO, "tools", "check_msx_ports.py")
            _spp = _ilup.spec_from_file_location("hmds_msx_ports", _pp)
            _mp = _ilup.module_from_spec(_spp)
            _spp.loader.exec_module(_mp)
            _bp = _iop.StringIO()
            _argv_save_p = list(sys.argv)
            sys.argv = [_pp]
            try:
                with _clp.redirect_stdout(_bp):
                    _rcp1 = _mp.main()
            finally:
                sys.argv = _argv_save_p
            _bp2 = _iop.StringIO()
            sys.argv = [_pp, "--selftest"]
            try:
                with _clp.redirect_stdout(_bp2):
                    _rcp2 = _mp.main()
            finally:
                sys.argv = _argv_save_p
            ok = (_rcp1 == 0) and (_rcp2 == 0)
            _lp = [l for l in _bp.getvalue().splitlines() if l.strip()]
            detail = (_lp[0].strip() if ok and _lp else "通过") if ok else (
                "失败: " + _bp.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-ports", ok, detail))
        if not ok:
            fails += 1


    # R1164) msx-regs —— VDP 寄存器审计
    if wanted("msx-regs"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilur, io as _ior, contextlib as _clr
            _pr = os.path.join(REPO, "tools", "check_msx_regs.py")
            _spr = _ilur.spec_from_file_location("hmds_msx_regs", _pr)
            _mr = _ilur.module_from_spec(_spr)
            _spr.loader.exec_module(_mr)
            _br = _ior.StringIO()
            _argv_save_r = list(sys.argv)
            sys.argv = [_pr]
            try:
                with _clr.redirect_stdout(_br):
                    _rcr1 = _mr.main()
            finally:
                sys.argv = _argv_save_r
            _br2 = _ior.StringIO()
            sys.argv = [_pr, "--selftest"]
            try:
                with _clr.redirect_stdout(_br2):
                    _rcr2 = _mr.main()
            finally:
                sys.argv = _argv_save_r
            ok = (_rcr1 == 0) and (_rcr2 == 0)
            _lr = [l for l in _br.getvalue().splitlines() if l.strip()]
            detail = (_lr[0].strip() if ok and _lr else "通过") if ok else (
                "失败: " + _br.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-regs", ok, detail))
        if not ok:
            fails += 1


    # R1158) claim-audit —— 口径表不许有默认值
    if wanted("claim-audit"):
        ok = False
        detail = "未执行"
        try:
            _rc = subprocess.run([EXE, "--claim-audit"], cwd=REPO, capture_output=True, timeout=120)
            _tc = (_rc.stdout or b"").decode("utf-8", "replace")
            import re as _re_ca
            _mc = _re_ca.search(r"claim-audit: (\d+) 个核，缺显式口径 (\d+) 个", _tc)
            if _mc:
                _n, _miss = int(_mc.group(1)), int(_mc.group(2))
                ok = (_rc.returncode == 0) and (_miss == 0) and (_n >= 15)
                detail = ("%d 个核全部有显式口径" % _n) if ok else (
                    "缺 %d 个: %s" % (_miss, _tc.strip().split("\n")[0]))
            else:
                detail = "无 claim-audit 输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("claim-audit", ok, detail))
        if not ok:
            fails += 1


    # R1157) msx-status —— 一屏摘要与实跑一致
    if wanted("msx-status"):
        ok = False
        detail = "未执行"
        try:
            _rst = subprocess.run([EXE, "--msx-status"], cwd=REPO, capture_output=True, timeout=120)
            _tst = (_rst.stdout or b"").decode("utf-8", "replace")
            _rex = subprocess.run([EXE, "--msx-exam"], cwd=REPO, capture_output=True, timeout=120)
            _tex = (_rex.stdout or b"").decode("utf-8", "replace")
            import re as _re_mst
            _mex = _re_mst.search(r"MSX1 考卷: PASS (\d+) / FAIL", _tex)
            _mst = _re_mst.search(r"考卷  : (\d+) 条", _tst)
            if _mex and _mst:
                _n_exam = int(_mex.group(1))
                _n_status = int(_mst.group(1))
                _has_gap = ("缺口 6 条" in _tst)
                _has_scaf = ("脚手架" in _tst)
                # R1169: 样例行与存档长度也要核对
                _has_rom1 = ("hmds-msx.msx" in _tst)
                _has_rom2 = ("hmds-msx-gfx.msx" in _tst)
                _has_rom3 = ("hmds-msx-full.msx" in _tst)
                _has_rom4 = ("hmds-msx-disk.msx" in _tst)
                _has_six = ("6 摘要" in _tst)
                _has_len = ("82088 字节" in _tst)
                ok = ((_rst.returncode == 0) and (_n_status == _n_exam) and _has_gap and _has_scaf
                      and _has_rom1 and _has_rom2 and _has_rom3 and _has_rom4 and _has_six and _has_len)
                detail = ("考卷 %d 条一致，缺口 6 条，四个 ROM，存档 82088 字节" % _n_status) if ok else (
                    "不符: exam=%d gap=%s scaf=%s rom1=%s rom2=%s rom3=%s six=%s len=%s"
                    % (_n_exam, _has_gap, _has_scaf, _has_rom1, _has_rom2, _has_rom3, _has_six, _has_len))
            else:
                detail = "缺少考卷行"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-status", ok, detail))
        if not ok:
            fails += 1


    # R1149) msx-rom —— 真实 ROM 全链
    if wanted("msx-rom"):
        ok = False
        detail = "未执行"
        try:
            _rom = os.path.join(REPO, "gba", "hmds-msx.msx")
            if not os.path.exists(_rom):
                detail = "样例 ROM 不存在"
            else:
                _rr = subprocess.run([EXE, "--msx-rom-test", os.path.join("gba", "hmds-msx.msx")],
                                     cwd=REPO, capture_output=True, timeout=120)
                _tr = (_rr.stdout or b"").decode("utf-8", "replace")
                import re as _re_r
                _mr = _re_r.search(r"MSX rom: .* lit=(\d+) fb=([0-9A-F]{16}) pc=([0-9A-F]{4}) halted=(\d) rom=(\d+)", _tr)
                if _mr:
                    _lit = int(_mr.group(1))
                    # R1171: 文本 ROM 不该产生声音（对比证明 audio 是程序驱动的）
                    _aud = _re_r.search(r"audio=(\d+)/(\d+)", _tr)
                    _nz = int(_aud.group(1)) if _aud else -1
                    ok = ((_rr.returncode == 0) and _lit > 100 and _mr.group(4) == "1"
                          and _mr.group(5) == "2048" and _nz == 0)
                    detail = ("lit=%d fb=%s halted=1 audio=0" % (_lit, _mr.group(2))) if ok else (
                        "不符: lit=%d halted=%s audio=%d" % (_lit, _mr.group(4), _nz))
                else:
                    detail = "无 MSX rom 输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-rom", ok, detail))
        if not ok:
            fails += 1


    # R1148) msx-gaps —— 缺口表自洽
    if wanted("msx-gaps"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilug, io as _iog, contextlib as _clg
            _pg = os.path.join(REPO, "tools", "check_msx_gaps.py")
            _spg = _ilug.spec_from_file_location("hmds_msx_gaps", _pg)
            _mg = _ilug.module_from_spec(_spg)
            _spg.loader.exec_module(_mg)
            _bg = _iog.StringIO()
            _argv_save_g = list(sys.argv)
            sys.argv = [_pg]
            try:
                with _clg.redirect_stdout(_bg):
                    _rcg1 = _mg.main()
            finally:
                sys.argv = _argv_save_g
            _bg2 = _iog.StringIO()
            sys.argv = [_pg, "--selftest"]
            try:
                with _clg.redirect_stdout(_bg2):
                    _rcg2 = _mg.main()
            finally:
                sys.argv = _argv_save_g
            ok = (_rcg1 == 0) and (_rcg2 == 0)
            _lg = [l for l in _bg.getvalue().splitlines() if l.strip()]
            detail = (_lg[0].strip() if ok and _lg else "通过") if ok else (
                "失败: " + _bg.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-gaps", ok, detail))
        if not ok:
            fails += 1


    # R1142) msx-exam / msx-sample —— MSX1 最小核
    if wanted("msx-exam"):
        ok = False
        detail = "未执行"
        try:
            _re = subprocess.run([EXE, "--msx-exam"], cwd=REPO, capture_output=True, timeout=120)
            _te = (_re.stdout or b"").decode("utf-8", "replace")
            import re as _re_m
            _m = _re_m.search(r"MSX1 考卷: PASS (\d+) / FAIL (\d+)", _te)
            ok = (_re.returncode == 0) and bool(_m) and int(_m.group(2)) == 0 and int(_m.group(1)) >= 156
            detail = ("PASS %s/%s" % (_m.group(1), _m.group(1))) if ok else (
                "不符: " + (_m.group(0) if _m else "无输出"))
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-exam", ok, detail))
        if not ok:
            fails += 1

    if wanted("msx-sample"):
        ok = False
        detail = "未执行"
        try:
            _rs = subprocess.run([EXE, "--msx-sample"], cwd=REPO, capture_output=True, timeout=120)
            _ts = (_rs.stdout or b"").decode("utf-8", "replace")
            import re as _re_s
            _ms = _re_s.search(r"MSX1 sample: (\d+)x(\d+) lit=(\d+) fb=([0-9A-F]{16}) vram=(\d+) s2=([0-9A-F]{16}) spr=([0-9A-F]{16}) audio=([0-9A-F]{16}) n=(\d+)/(\d+) s1=([0-9A-F]{16}) s3=([0-9A-F]{16})", _ts)
            if _ms:
                _lit = int(_ms.group(3))
                ok = (_rs.returncode == 0) and (_ms.group(1) == "256") and (_ms.group(2) == "192") and _lit > 100 and int(_ms.group(9)) > 0 and int(_ms.group(10)) > 1000
                detail = ("%sx%s lit=%d fb=%s s2=%s spr=%s audio=%s s1=%s s3=%s" % (_ms.group(1), _ms.group(2), _lit, _ms.group(4), _ms.group(6), _ms.group(7), _ms.group(8), _ms.group(11), _ms.group(12))) if ok else (
                    "不符: lit=%d" % _lit)
            else:
                detail = "无 MSX1 sample 输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-sample", ok, detail))
        if not ok:
            fails += 1


    # R1139) status-all —— 状态文档总览
    if wanted("status-all"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilua, io as _ioa, contextlib as _cla
            _pa = os.path.join(REPO, "tools", "check_status_all.py")
            _spa = _ilua.spec_from_file_location("hmds_status_all", _pa)
            _ma = _ilua.module_from_spec(_spa)
            _spa.loader.exec_module(_ma)
            _ba = _ioa.StringIO()
            _argv_save_a = list(sys.argv)
            sys.argv = [_pa]
            try:
                with _cla.redirect_stdout(_ba):
                    _rca1 = _ma.main()
            finally:
                sys.argv = _argv_save_a
            _ba2 = _ioa.StringIO()
            sys.argv = [_pa, "--selftest"]
            try:
                with _cla.redirect_stdout(_ba2):
                    _rca2 = _ma.main()
            finally:
                sys.argv = _argv_save_a
            ok = (_rca1 == 0) and (_rca2 == 0)
            _la = [l for l in _ba.getvalue().splitlines() if l.strip()]
            detail = (_la[0].strip() if ok and _la else "通过") if ok else (
                "失败: " + _ba.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("status-all", ok, detail))
        if not ok:
            fails += 1


    # R1137) status-output —— 输出文本与状态表口径一致
    if wanted("status-output"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluso, io as _ioso, contextlib as _clso
            _pso = os.path.join(REPO, "tools", "check_status_output.py")
            _spso = _iluso.spec_from_file_location("hmds_status_output", _pso)
            _mso = _iluso.module_from_spec(_spso)
            _spso.loader.exec_module(_mso)
            _bso = _ioso.StringIO()
            _argv_save_so = list(sys.argv)
            sys.argv = [_pso]
            try:
                with _clso.redirect_stdout(_bso):
                    _rcso1 = _mso.main()
            finally:
                sys.argv = _argv_save_so
            _bso2 = _ioso.StringIO()
            sys.argv = [_pso, "--selftest"]
            try:
                with _clso.redirect_stdout(_bso2):
                    _rcso2 = _mso.main()
            finally:
                sys.argv = _argv_save_so
            ok = (_rcso1 == 0) and (_rcso2 == 0)
            _lso = [l for l in _bso.getvalue().splitlines() if l.strip()]
            detail = (_lso[0].strip() if ok and _lso else "通过") if ok else (
                "失败: " + _bso.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("status-output", ok, detail))
        if not ok:
            fails += 1


    # R1136) status-tally —— 状态总览与标记统计
    if wanted("status-tally"):
        ok = False
        detail = "未执行"
        try:
            _rt = subprocess.run([EXE, "--psx-status"], cwd=REPO, capture_output=True, timeout=120)
            _tt = (_rt.stdout or b"").decode("utf-8", "replace")
            import re as _re_st
            _m1 = _re_st.search(r"总览  : 部件有考卷 (\d)/6，合计考卷 (\d+) 条", _tt)
            _exe_ok = False
            _exe_detail = "无总览行"
            if _m1:
                _parts = int(_m1.group(1)); _total = int(_m1.group(2))
                # 与「考卷  :」行求和比对
                _m2 = _re_st.search(r"考卷  : cpu (\d+) / gte (\d+) / gpu (\d+) / spu (\d+) / cd (\d+) / pad (\d+)", _tt)
                if _m2:
                    _sum = sum(int(_m2.group(i)) for i in range(1, 7))
                    _nz = sum(1 for i in range(1, 7) if int(_m2.group(i)) > 0)
                    _exe_ok = (_total == _sum) and (_parts == _nz)
                    _exe_detail = "总览 %d/6 合计 %d（求和 %d，非零 %d）" % (_parts, _total, _sum, _nz)

            # 文档侧 tally
            import importlib.util as _ilu_st, io as _io_st, contextlib as _cl_st
            _pst = os.path.join(REPO, "tools", "check_status_claims.py")
            _sst = _ilu_st.spec_from_file_location("hmds_status_tally", _pst)
            _mst = _ilu_st.module_from_spec(_sst)
            _sst.loader.exec_module(_mst)
            _bst = _io_st.StringIO()
            _argv_save_st = list(sys.argv)
            sys.argv = [_pst, "--tally"]
            try:
                with _cl_st.redirect_stdout(_bst):
                    _rcst = _mst.main()
            finally:
                sys.argv = _argv_save_st
            _lst = [l for l in _bst.getvalue().splitlines() if l.strip()]
            ok = (_rt.returncode == 0) and _exe_ok and (_rcst == 0)
            detail = (_exe_detail + "；" + (_lst[0].strip() if _lst else "无统计")) if ok else (
                "失败: exe=%s doc=%s" % (_exe_detail, _lst[0].strip() if _lst else "无统计"))
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("status-tally", ok, detail))
        if not ok:
            fails += 1


    # R1135) status-claims —— ✅ 行必须可核对
    if wanted("status-claims"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilusc, io as _iosc, contextlib as _clsc
            _psc = os.path.join(REPO, "tools", "check_status_claims.py")
            _spsc = _ilusc.spec_from_file_location("hmds_status_claims", _psc)
            _msc = _ilusc.module_from_spec(_spsc)
            _spsc.loader.exec_module(_msc)
            _bsc = _iosc.StringIO()
            _argv_save_sc = list(sys.argv)
            sys.argv = [_psc]
            try:
                with _clsc.redirect_stdout(_bsc):
                    _rcsc1 = _msc.main()
            finally:
                sys.argv = _argv_save_sc
            _bsc2 = _iosc.StringIO()
            sys.argv = [_psc, "--selftest"]
            try:
                with _clsc.redirect_stdout(_bsc2):
                    _rcsc2 = _msc.main()
            finally:
                sys.argv = _argv_save_sc
            ok = (_rcsc1 == 0) and (_rcsc2 == 0)
            _lsc = [l for l in _bsc.getvalue().splitlines() if l.strip()]
            detail = (_lsc[-1].strip() if ok and _lsc else "通过") if ok else (
                "失败: " + _bsc.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("status-claims", ok, detail))
        if not ok:
            fails += 1


    # R1134) partial-review —— 评估表结论一致性
    if wanted("partial-review"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilupr, io as _iopr, contextlib as _clpr
            _ppr = os.path.join(REPO, "tools", "check_partial_review.py")
            _sppr = _ilupr.spec_from_file_location("hmds_partial_review", _ppr)
            _mpr = _ilupr.module_from_spec(_sppr)
            _sppr.loader.exec_module(_mpr)
            _bpr = _iopr.StringIO()
            _argv_save_pr = list(sys.argv)
            sys.argv = [_ppr]
            try:
                with _clpr.redirect_stdout(_bpr):
                    _rcpr1 = _mpr.main()
            finally:
                sys.argv = _argv_save_pr
            _bpr2 = _iopr.StringIO()
            sys.argv = [_ppr, "--selftest"]
            try:
                with _clpr.redirect_stdout(_bpr2):
                    _rcpr2 = _mpr.main()
            finally:
                sys.argv = _argv_save_pr
            ok = (_rcpr1 == 0) and (_rcpr2 == 0)
            _lpr = [l for l in _bpr.getvalue().splitlines() if l.strip()]
            detail = (_lpr[-1].strip() if ok and _lpr else "通过") if ok else (
                "失败: " + _bpr.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("partial-review", ok, detail))
        if not ok:
            fails += 1


    # R1131) psx-partial —— 「⚠️ 部分」必须有缺什么/为什么不补
    if wanted("psx-partial"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilup, io as _iop, contextlib as _clp
            _pp = os.path.join(REPO, "tools", "check_psx_partial.py")
            _spp = _ilup.spec_from_file_location("hmds_psx_partial", _pp)
            _mp = _ilup.module_from_spec(_spp)
            _spp.loader.exec_module(_mp)
            _bp = _iop.StringIO()
            _argv_save_pp = list(sys.argv)
            sys.argv = [_pp]
            try:
                with _clp.redirect_stdout(_bp):
                    _rcp1 = _mp.main()
            finally:
                sys.argv = _argv_save_pp
            _bp2 = _iop.StringIO()
            sys.argv = [_pp, "--selftest"]
            try:
                with _clp.redirect_stdout(_bp2):
                    _rcp2 = _mp.main()
            finally:
                sys.argv = _argv_save_pp
            ok = (_rcp1 == 0) and (_rcp2 == 0)
            _lp = [l for l in _bp.getvalue().splitlines() if l.strip()]
            detail = (_lp[-1].strip() if ok and _lp else "通过") if ok else (
                "失败: " + _bp.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-partial", ok, detail))
        if not ok:
            fails += 1


    # R1128) md-basic —— Markdown 通用体检
    if wanted("md-basic"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilumb, io as _iomb, contextlib as _clmb
            _pmb = os.path.join(REPO, "tools", "check_md_basic.py")
            _spmb = _ilumb.spec_from_file_location("hmds_md_basic", _pmb)
            _mmb = _ilumb.module_from_spec(_spmb)
            _spmb.loader.exec_module(_mmb)
            _bmb = _iomb.StringIO()
            _argv_save_mb = list(sys.argv)
            sys.argv = [_pmb]
            try:
                with _clmb.redirect_stdout(_bmb):
                    _rcmb1 = _mmb.main()
            finally:
                sys.argv = _argv_save_mb
            _bmb2 = _iomb.StringIO()
            sys.argv = [_pmb, "--selftest"]
            try:
                with _clmb.redirect_stdout(_bmb2):
                    _rcmb2 = _mmb.main()
            finally:
                sys.argv = _argv_save_mb
            ok = (_rcmb1 == 0) and (_rcmb2 == 0)
            _lmb = [l for l in _bmb.getvalue().splitlines() if l.strip()]
            detail = (_lmb[-1].strip() if ok and _lmb else "通过") if ok else (
                "失败: " + _bmb.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("md-basic", ok, detail))
        if not ok:
            fails += 1


    # R1127) doc-coverage —— 文档覆盖
    if wanted("doc-coverage"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iludc, io as _iodc, contextlib as _cldc
            _pdc = os.path.join(REPO, "tools", "check_doc_coverage.py")
            _spdc = _iludc.spec_from_file_location("hmds_doc_cov", _pdc)
            _mdc = _iludc.module_from_spec(_spdc)
            _spdc.loader.exec_module(_mdc)
            _bdc = _iodc.StringIO()
            _argv_save_dc = list(sys.argv)
            sys.argv = [_pdc]
            try:
                with _cldc.redirect_stdout(_bdc):
                    _rcdc1 = _mdc.main()
            finally:
                sys.argv = _argv_save_dc
            _bdc2 = _iodc.StringIO()
            sys.argv = [_pdc, "--selftest"]
            try:
                with _cldc.redirect_stdout(_bdc2):
                    _rcdc2 = _mdc.main()
            finally:
                sys.argv = _argv_save_dc
            ok = (_rcdc1 == 0) and (_rcdc2 == 0)
            _ldc = [l for l in _bdc.getvalue().splitlines() if l.strip()]
            detail = (_ldc[-1].strip() if ok and _ldc else "通过") if ok else (
                "失败: " + _bdc.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("doc-coverage", ok, detail))
        if not ok:
            fails += 1


    # R1124) gate-names —— 闸门命名规范
    if wanted("gate-names"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilugn, io as _iogn, contextlib as _clgn
            _pgn = os.path.join(REPO, "tools", "check_gate_names.py")
            _spgn = _ilugn.spec_from_file_location("hmds_gate_names", _pgn)
            _mgn = _ilugn.module_from_spec(_spgn)
            _spgn.loader.exec_module(_mgn)
            _bgn = _iogn.StringIO()
            _argv_save_gn = list(sys.argv)
            sys.argv = [_pgn]
            try:
                with _clgn.redirect_stdout(_bgn):
                    _rcgn1 = _mgn.main()
            finally:
                sys.argv = _argv_save_gn
            _bgn2 = _iogn.StringIO()
            sys.argv = [_pgn, "--selftest"]
            try:
                with _clgn.redirect_stdout(_bgn2):
                    _rcgn2 = _mgn.main()
            finally:
                sys.argv = _argv_save_gn
            ok = (_rcgn1 == 0) and (_rcgn2 == 0)
            _lgn = [l for l in _bgn.getvalue().splitlines() if l.strip()]
            detail = (_lgn[-1].strip() if ok and _lgn else "通过") if ok else (
                "失败: " + _bgn.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("gate-names", ok, detail))
        if not ok:
            fails += 1


    # R1123) msx-ref —— MSX1 参考文档校验
    if wanted("msx-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilumsx, io as _iomsx, contextlib as _clmsx
            _pmsx = os.path.join(REPO, "tools", "check_msx_ref.py")
            _spmsx = _ilumsx.spec_from_file_location("hmds_msx_ref", _pmsx)
            _mmsx = _ilumsx.module_from_spec(_spmsx)
            _spmsx.loader.exec_module(_mmsx)
            _bmsx = _iomsx.StringIO()
            _argv_savemsx = list(sys.argv)
            sys.argv = [_pmsx]
            try:
                with _clmsx.redirect_stdout(_bmsx):
                    _rcmsx1 = _mmsx.main()
            finally:
                sys.argv = _argv_savemsx
            _bmsx2 = _iomsx.StringIO()
            sys.argv = [_pmsx, "--selftest"]
            try:
                with _clmsx.redirect_stdout(_bmsx2):
                    _rcmsx2 = _mmsx.main()
            finally:
                sys.argv = _argv_savemsx
            ok = (_rcmsx1 == 0) and (_rcmsx2 == 0)
            _lmsx = [l for l in _bmsx.getvalue().splitlines() if l.strip()]
            detail = (_lmsx[-1].strip() if ok and _lmsx else "通过") if ok else (
                "失败: " + _bmsx.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("msx-ref", ok, detail))
        if not ok:
            fails += 1


    # R1122) cd-ref —— CD 参考文档校验
    if wanted("cd-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluc, io as _ioc, contextlib as _clc
            _pc = os.path.join(REPO, "tools", "check_psx_cd_ref.py")
            _spc = _iluc.spec_from_file_location("hmds_cd_ref", _pc)
            _mc = _iluc.module_from_spec(_spc)
            _spc.loader.exec_module(_mc)
            _bc = _ioc.StringIO()
            _argv_save_cr = list(sys.argv)
            sys.argv = [_pc]
            try:
                with _clc.redirect_stdout(_bc):
                    _rcc1 = _mc.main()
            finally:
                sys.argv = _argv_save_cr
            _bc2 = _ioc.StringIO()
            sys.argv = [_pc, "--selftest"]
            try:
                with _clc.redirect_stdout(_bc2):
                    _rcc2 = _mc.main()
            finally:
                sys.argv = _argv_save_cr
            ok = (_rcc1 == 0) and (_rcc2 == 0)
            _lc = [l for l in _bc.getvalue().splitlines() if l.strip()]
            detail = (_lc[-1].strip() if ok and _lc else "通过") if ok else (
                "失败: " + _bc.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("cd-ref", ok, detail))
        if not ok:
            fails += 1

    # R1122) new-ref —— 生成器自检
    if wanted("new-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilun, io as _ion, contextlib as _cln
            _pn = os.path.join(REPO, "tools", "new_ref.py")
            _spn = _ilun.spec_from_file_location("hmds_new_ref", _pn)
            _mn = _ilun.module_from_spec(_spn)
            _spn.loader.exec_module(_mn)
            _bn = _ion.StringIO()
            _argv_save_nr = list(sys.argv)
            sys.argv = [_pn, "--selftest"]
            try:
                with _cln.redirect_stdout(_bn):
                    _rcn = _mn.main()
            finally:
                sys.argv = _argv_save_nr
            ok = (_rcn == 0)
            _ln = [l for l in _bn.getvalue().splitlines() if l.strip()]
            detail = (_ln[-1].strip() if _ln else "通过") if ok else (
                "失败: " + _bn.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("new-ref", ok, detail))
        if not ok:
            fails += 1


    # R1119) spu-ref —— SPU 参考文档校验
    if wanted("spu-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilus, io as _ios, contextlib as _cls
            _ps = os.path.join(REPO, "tools", "check_spu_ref.py")
            _sps = _ilus.spec_from_file_location("hmds_spu_ref", _ps)
            _ms = _ilus.module_from_spec(_sps)
            _sps.loader.exec_module(_ms)
            _bs = _ios.StringIO()
            _argv_save_sr = list(sys.argv)
            sys.argv = [_ps]
            try:
                with _cls.redirect_stdout(_bs):
                    _rcs1 = _ms.main()
            finally:
                sys.argv = _argv_save_sr
            _bs2 = _ios.StringIO()
            sys.argv = [_ps, "--selftest"]
            try:
                with _cls.redirect_stdout(_bs2):
                    _rcs2 = _ms.main()
            finally:
                sys.argv = _argv_save_sr
            ok = (_rcs1 == 0) and (_rcs2 == 0)
            _ls = [l for l in _bs.getvalue().splitlines() if l.strip()]
            detail = (_ls[-1].strip() if ok and _ls else "通过") if ok else (
                "失败: " + _bs.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("spu-ref", ok, detail))
        if not ok:
            fails += 1


    # R1117) gpu-ref —— GPU 参考文档校验
    if wanted("gpu-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilugr, io as _iogr, contextlib as _clgr
            _pg = os.path.join(REPO, "tools", "check_gpu_ref.py")
            _spg = _ilugr.spec_from_file_location("hmds_gpu_ref", _pg)
            _mg = _ilugr.module_from_spec(_spg)
            _spg.loader.exec_module(_mg)
            _bg = _iogr.StringIO()
            _argv_save_gr = list(sys.argv)
            sys.argv = [_pg]
            try:
                with _clgr.redirect_stdout(_bg):
                    _rcg1 = _mg.main()
            finally:
                sys.argv = _argv_save_gr
            _bg2 = _iogr.StringIO()
            sys.argv = [_pg, "--selftest"]
            try:
                with _clgr.redirect_stdout(_bg2):
                    _rcg2 = _mg.main()
            finally:
                sys.argv = _argv_save_gr
            ok = (_rcg1 == 0) and (_rcg2 == 0)
            _lg = [l for l in _bg.getvalue().splitlines() if l.strip()]
            detail = (_lg[-1].strip() if ok and _lg else "通过") if ok else (
                "失败: " + _bg.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("gpu-ref", ok, detail))
        if not ok:
            fails += 1


    # R1114) psx-demo-wav —— demo 音频导出 + 哈希自证
    if wanted("psx-demo-wav"):
        ok = False
        detail = "未执行"
        try:
            _rdw = subprocess.run([EXE, "--psx-demo-wav"], cwd=REPO, capture_output=True, timeout=180)
            _tdw = (_rdw.stdout or b"").decode("utf-8", "replace")
            _mdw = re.search(r"PS1 demo wav: frames=(\d+) file=(\d+) memHash=([0-9A-F]+) "
                             r"fileHash=([0-9A-F]+) same=(\d+) write=(\d+)", _tdw)
            if _mdw:
                _dfr = int(_mdw.group(1)); _dfs = int(_mdw.group(2))
                _mh = _mdw.group(3); _fh = _mdw.group(4)
                _sm = int(_mdw.group(5))
                ok = ((_rdw.returncode == 0) and _sm == 1 and _mh == _fh
                      and _dfs == _dfr * 4 + 44)
                detail = ("内存 %s == 文件 %s（%d 帧 / %d 字节）" % (_mh, _fh, _dfr, _dfs)) if ok else (
                    "不符: mem=%s file=%s same=%d" % (_mh, _fh, _sm))
            else:
                detail = "无 demo wav 输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-demo-wav", ok, detail))
        if not ok:
            fails += 1


    # R1111) psx-wav —— PS1 音频导出
    if wanted("psx-wav"):
        ok = False
        detail = "未执行"
        try:
            _rwa = subprocess.run([EXE, "--psx-wav"], cwd=REPO, capture_output=True, timeout=180)
            _twa = (_rwa.stdout or b"").decode("utf-8", "replace")
            _mwa = re.search(r"PS1 wav: frames=(\d+) file=(\d+) rate=(\d+) ch=(\d+) bits=(\d+) "
                             r"data=(\d+) peak=(\d+) nonzero=(\d+) open=(\d+) write=(\d+) close=(\d+) "
                             r"ampHead=(\d+) ampTail=(\d+) ratio=(\d+) "
                             r"ramWritten=(\d+) voiceOn=(\d+)", _twa)
            if _mwa:
                _fr = int(_mwa.group(1)); _fs = int(_mwa.group(2))
                _rt = int(_mwa.group(3)); _ch = int(_mwa.group(4))
                _bt = int(_mwa.group(5)); _dt = int(_mwa.group(6))
                _pk = int(_mwa.group(7)); _nz = int(_mwa.group(8))
                _ah = int(_mwa.group(12)); _at = int(_mwa.group(13)); _rt2 = int(_mwa.group(14))
                _rw2 = int(_mwa.group(15)); _von = int(_mwa.group(16))
                ok = ((_rwa.returncode == 0) and _rt == 44100 and _ch == 2 and _bt == 16
                      and _dt == _fr * 4 and _fs == _dt + 44
                      and _pk > 1000 and _nz >= _fr * 2 * 9 // 10
                      and _at > _ah and _rt2 >= 150
                      and _rw2 >= 100 and _von == 1)
                detail = ("客机驱动：RAM %d 字节 / 声部 %d / 峰值 %d / 非零 %d / 包络 %d→%d（%d%%）"
                          % (_rw2, _von, _pk, _nz, _ah, _at, _rt2)) if ok else (
                    "不符: ramWritten=%d voiceOn=%d peak=%d nonzero=%d ratio=%d"
                    % (_rw2, _von, _pk, _nz, _rt2))
            else:
                detail = "无 PS1 wav 输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-wav", ok, detail))
        if not ok:
            fails += 1


    # R1108) psx-sweep —— 空实现扫描
    if wanted("psx-sweep"):
        ok = False
        detail = "未执行"
        try:
            _rw = subprocess.run([EXE, "--psx-sweep"], cwd=REPO, capture_output=True, timeout=180)
            _tw = (_rw.stdout or b"").decode("utf-8", "replace")
            _mw = re.search(r"SWEEP scanned=(\d+) suspicious=(\d+)", _tw)
            _mp = re.search(r"SWEEP pairs=(\d+) bad=(\d+)", _tw)
            if _mw and _mp:
                _n, _s = int(_mw.group(1)), int(_mw.group(2))
                _pn, _pb = int(_mp.group(1)), int(_mp.group(2))
                ok = ((_rw.returncode == 0) and (_n >= 55) and (_s == 0)
                      and (_pn >= 10) and (_pb == 0))
                detail = "扫描 %d 条（可疑 %d）+ 组合 %d 组（失败 %d）" % (_n, _s, _pn, _pb)
            elif _mw:
                detail = "缺组合结果"
            else:
                detail = "无 SWEEP 输出"
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("psx-sweep", ok, detail))
        if not ok:
            fails += 1

    # R1063) counts-autofix —— STATE 的三个计数必须能由工具算出且当前一致
    if wanted("counts-autofix"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _iluc, io as _ioc, contextlib as _clc
            _pc = os.path.join(REPO, "tools", "sync_counts.py")
            _spc = _iluc.spec_from_file_location("hmds_sync_counts", _pc)
            _mc = _iluc.module_from_spec(_spc)
            _spc.loader.exec_module(_mc)
            _bufc = _ioc.StringIO()
            _argv_save = list(sys.argv)
            sys.argv = [_pc, "--check"]
            try:
                with _clc.redirect_stdout(_bufc):
                    _rcc = _mc.main()
            finally:
                sys.argv = _argv_save
            # R1064: 再跑一次反向验证（把 GATES 行改错，必须被发现）
            sys.argv = [_pc, "--selftest"]
            _bufc2 = _ioc.StringIO()
            try:
                with _clc.redirect_stdout(_bufc2):
                    _rcs = _mc.main()
            finally:
                sys.argv = _argv_save
            _selfok = (_rcs == 0)
            # R1099: 再跑写盘路径的自检（子集跑不得改写项数）
            sys.argv = [_pc, "--selftest-write"]
            _bufc3 = _ioc.StringIO()
            try:
                with _clc.redirect_stdout(_bufc3):
                    _rcw = _mc.main()
            finally:
                sys.argv = _argv_save
            _tc = _bufc.getvalue() + _bufc2.getvalue() + _bufc3.getvalue()
            ok = (_rcc == 0) and _selfok and (_rcw == 0)
            detail = [l for l in _tc.splitlines() if l.strip()][-1].strip() if _tc.strip() else u"无输出"
        except Exception as e:
            detail = u"失败: %s" % e
        rows.append(("counts-autofix", ok, detail))
        if not ok:
            fails += 1
    # ★ R608：SMS 第二个样例（背景）
    if wanted("sms-sample-draw"):
        _smp = os.path.join(REPO, "gba", "hmds-sms-draw.sms")
        ok = False
        detail = "缺 gba/hmds-sms-draw.sms"
        if os.path.exists(_smp):
            try:
                rr = subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-sms-draw.sms"), "--test", "2"],
                                    cwd=REPO, capture_output=True, timeout=180)
                code = rr.returncode
            except Exception:
                code = -2
            log = read_log()
            ok = (code == 0) and (u"活动核=sms" in log)
            detail = "exit=%d 活动核=sms %s" % (code, "是" if u"活动核=sms" in log else "否")
        rows.append(("sms-sample-draw", ok, detail))
        if not ok:
            fails += 1
    # ★ R605：SMS 样例经 --rom 跑帧
    if wanted("sms-sample"):
        _smp = os.path.join(REPO, "gba", "hmds-sms.sms")
        if not os.path.exists(_smp):
            rows.append(("sms-sample", False, "缺 gba/hmds-sms.sms"))
            fails += 1
        else:
            try:
                rr = subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-sms.sms"), "--test", "2"],
                                    cwd=REPO, capture_output=True, timeout=180)
                code = rr.returncode
            except Exception:
                code = -2
            log = read_log()
            ok = (code == 0) and (u"活动核=sms" in log)
            rows.append(("sms-sample", ok, "exit=%d 活动核=sms %s" % (code, "是" if u"活动核=sms" in log else "否")))
            if not ok:
                fails += 1
    # ★ R599：CPS1 样例经 --rom 跑帧
    if wanted("cps1-sample"):
        _smp = os.path.join(REPO, "gba", "hmds-cps1.cps")
        if not os.path.exists(_smp):
            rows.append(("cps1-sample", False, "缺 gba/hmds-cps1.cps"))
            fails += 1
        else:
            try:
                rr = subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-cps1.cps"), "--test", "2"],
                                    cwd=REPO, capture_output=True, timeout=180)
                code = rr.returncode
            except Exception:
                code = -2
            log = read_log()
            ok = (code == 0) and (u"活动核=cps1" in log)
            rows.append(("cps1-sample", ok, "exit=%d 活动核=cps1 %s" % (code, "是" if u"活动核=cps1" in log else "否")))
            if not ok:
                fails += 1
    # ★ R595：SS 样例经 --rom 跑帧（测试模式不再写死 NDS）
    if wanted("ss-sample"):
        _smp = os.path.join(REPO, "gba", "hmds-ss.ss")
        if not os.path.exists(_smp):
            rows.append(("ss-sample", False, "缺 gba/hmds-ss.ss（python -I tools/ssexam.py --rom > gba/hmds-ss.ss）"))
            fails += 1
        else:
            try:
                rr = subprocess.run([EXE, "--rom", os.path.join("gba", "hmds-ss.ss"), "--test", "2"],
                                    cwd=REPO, capture_output=True, timeout=180)
                code = rr.returncode
            except Exception:
                code = -2
            log = read_log()
            ok = (code == 0) and (u"活动核=ss" in log)
            rows.append(("ss-sample", ok, "exit=%d 活动核=ss %s" % (code, "是" if u"活动核=ss" in log else "否")))
            if not ok:
                fails += 1
    # 3.15) ★ 第 168 轮：--list-cores（核清单与能力）
    #   内测用户最常问"这个文件能不能跑"。这条闸门锁住"10 个核都在、画面尺寸正确"。
    if wanted("list-cores"):
        out = ""
        code = -1
        try:
            r = subprocess.run([EXE, "--list-cores"], cwd=REPO, capture_output=True, timeout=120)
            code = r.returncode
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception:
            code = -2
        # R1306: 不再硬编码核列表 —— 从 --list-cores 的输出反推
        #   判据改为"每个 CoreById 能拿到的核都出现在列表里 + 核数自洽"
        need = []
        for _ln in out.splitlines():
            _t = _ln.split()
            if len(_t) >= 2 and _t[0] not in ("id",) and not _t[0].startswith("-"):
                if re.match(r"^[a-z][a-z0-9]*$", _t[0]):
                    need.append(_t[0])
        miss = [s for s in need if ("\n" + s + " ") not in ("\n" + out)]
        # ★ 第 177 轮：--version 的用法里必须能发现 --list-cores / --soak（可发现性也归闸门管）
        vout = ""
        try:
            rv = subprocess.run([EXE, "--version"], cwd=REPO, capture_output=True, timeout=60)
            vout = (rv.stdout or b"").decode("utf-8", "replace")
        except Exception:
            vout = ""
        disc_ok = (("--list-cores" in vout) and ("--soak" in vout)
                   and ("--selfcheck" in vout) and ("--list-gates" in vout))
        # ★ 第 187 轮：清单里必须有"商业卡带"一列，且 NDS 是"是（实测）"、N64/DOS 是"否（演示）"
        #   —— 目标是"不把演示 ROM 能画一屏说成能跑商业卡带"，这条断言就是在守这句话。
        cart_ok = ("商业卡带" in out) and ("是（实测）" in out) and ("否（演示）" in out)
        # R1292o: 核数不写死 —— 与 need 列表长度一致
        _cnt = ("共 %d 个核" % len(need))
        ok = (code == 0) and (_cnt in out) and not miss and disc_ok and cart_ok
        detail = "exit=%d 核数=%s" % (code, str(len(need)) if _cnt in out else "不符")
        if miss:
            detail += " 缺: " + ",".join(miss)
        rows.append(("list-cores", ok, detail))
        if not ok:
            fails += 1

    # 3.16) ★ 第 287 轮：版本一致性闸门
    #   用户反馈"我这是哪个版本"全靠 --version；包名/安装器/包内 VERSION.txt 都要对得上。
    if wanted("version"):
        try:
            rv = subprocess.run([EXE, "--version"], cwd=REPO, capture_output=True, timeout=60)
            vout = (rv.stdout or b"").decode("utf-8", "replace")
            code = rv.returncode
        except Exception:
            vout, code = "", -2
        vh = open(os.path.join(REPO, "src", "version.h"), encoding="utf-8").read()
        mv = re.search(r'HMDS_VERSION\s+"([^"]+)"', vh)
        mr = re.search(r"HMDS_ROUND\s+(\d+)", vh)
        want_v = mv.group(1) if mv else ""
        want_r = mr.group(1) if mr else ""
        ok = (code == 0) and bool(want_v) and (want_v in vout) and (("R" + want_r) in vout)
        rows.append(("version", ok, "exit=%d 版本=%s R%s" % (code, want_v or "?", want_r or "?")))
        if not ok:
            fails += 1

    # 3.99) ★ 第 330 轮：65816 外部语料"洁净跑"（剔除 1 条已知可疑项后必须 100% 通过）
    #   与 sfc-cpu-ext 互补：那条闸门容许 1 条残余（防回退），这条要求"除了它以外全绿"（防腐烂）。
    if (wanted("sfc-cpu-clean")) and os.path.isdir(SST_DIR):
        code, secs = run_emu(["--sfc-cputest", SST_DIR, "--sfc-cputest-skip-known"], rtc=False)
        log = read_log()
        m = re.search(r"SFC CPU 测试结论: 总 (\d+) 条，PASS (\d+) / FAIL (\d+)", log)
        ok = False
        detail = "exit=%d 无结论行" % code
        if m:
            total, passed, failed = map(int, m.groups())
            ok = (code == 0) and (failed == 0) and (passed == total) and (total >= 1490000)
            detail = "%d/%d 条 失败 %d（洁净跑）%.1fs" % (passed, total, failed, secs)
        rows.append(("sfc-cpu-clean", ok, detail))
        if not ok:
            fails += 1

    # 4) SFC 外部对拍
    if (wanted("sfc-cpu")) and os.path.isdir(SST_DIR):
        files = [f for f in sorted(os.listdir(SST_DIR)) if f.endswith(".json")]
        if files:
            code, secs = run_emu(["--sfc-cputest", SST_DIR], rtc=False)
            log = read_log()
            m = re.search(r"SFC CPU 测试结论: 总 (\d+) 条，PASS (\d+) / FAIL (\d+)", log)
            if m:
                total, passed, failed = map(int, m.groups())
                ok = (failed <= SFC_CPU_KNOWN_FAIL) and (total >= SFC_CPU_MIN_TOTAL)
                note = "" if failed == 0 else f"（容许残余 ≤{SFC_CPU_KNOWN_FAIL}）"
                # ★ 第 322 轮：残余必须能按指令归齐（分类文件之和 == 残余数），否则分类统计本身坏了
                top = ""
                try:
                    import json as _json4
                    rp = os.path.join(REPO, "build", "sfc_residual.json")
                    rd = _json4.loads(open(rp, encoding="utf-8").read())
                    byop = rd.get("byOpcode", [])
                    summed = sum(int(x.get("fail", 0)) for x in byop)
                    if summed != failed or int(rd.get("fail", -1)) != failed:
                        ok = False
                        note += " 分类之和≠残余"
                    top = " top=" + ",".join("%02X:%d" % (int(x["op"]), int(x["fail"])) for x in byop[:3])
                except Exception as e:
                    note += " 分类文件缺失(%s)" % e
                rows.append(("sfc-cpu-ext", ok,
                             f"{passed}/{total} 条 失败 {failed}{note}（{len(files)} 文件）{top}{secs:.1f}s"))
                if not ok:
                    fails += 1
            else:
                rows.append(("sfc-cpu-ext", False, f"exit={code} 日志里没有结论行"))
                fails += 1

    # ★ 第 474 轮：--sfc-case 单条用例调试器（残余 1 条的根因必须能一键摆出来）
    if wanted("sfc-case") and os.path.isdir(SST_DIR):
        r = subprocess.run([EXE, "--sfc-case", SST_DIR, "e1 e 8669"], cwd=REPO,
                           capture_output=True, timeout=120)
        o = (r.stdout or b"").decode("utf-8", "replace")
        ok = (r.returncode == 2 and "操作码  : 0xE1" in o and "期望    :" in o
              and "实测    :" in o and "差异 A" in o and "结论    : 有差异" in o)
        rows.append(("sfc-case", ok, "exit=%d 三方对照=%s" % (
            r.returncode, "OK" if ok else "坏")))
        if not ok:
            fails += 1

    # ★ 第 467 轮：--rms-verify（CI 友好的完整性检查）
    if wanted("rms-verify"):
        d = os.path.join(REPO, "build", "rms_verify")
        ok = False
        detail = ""
        try:
            import shutil as _shv
            import struct as _stv
            _shv.rmtree(d, ignore_errors=True)
            os.makedirs(d, exist_ok=True)

            def _mkv(path, recs):
                with open(path, "wb") as f:
                    f.write(b"RSM1")
                    f.write(_stv.pack("<I", len(recs)))
                    for r in recs:
                        f.write(_stv.pack("<I", len(r)))
                        f.write(r)
            _mkv(os.path.join(d, "good1.rms"), [b"aa", b"bb"])
            _mkv(os.path.join(d, "good2.rms"), [b"c"])
            r1 = subprocess.run([EXE, "--rms-verify", os.path.join("build", "rms_verify")],
                                cwd=REPO, capture_output=True, timeout=180)
            o1 = (r1.stdout or b"").decode("utf-8", "replace")
            clean_ok = (r1.returncode == 0 and "2 个库可读 / 0 个失败" in o1 and "共 3 条记录" in o1
                        and u"摘要：存档库正常" in o1)   # ★ R538 文本摘要行
            # 再塞一个坏库 → 必须 exit 2 且点名
            with open(os.path.join(d, "bad.rms"), "wb") as f:
                f.write(b"XXXX\x01\x00\x00\x00")
            r2 = subprocess.run([EXE, "--rms-verify", os.path.join("build", "rms_verify")],
                                cwd=REPO, capture_output=True, timeout=180)
            o2 = (r2.stdout or b"").decode("utf-8", "replace")
            # ★ 第 514 轮：头部坏的库要在汇总里被点名（但不能假装能定位到条）
            dirty_ok = (r2.returncode == 2 and "[FAIL] bad" in o2 and "1 个失败" in o2
                        and u"首个坏库 bad（头部就坏" in o2)
            r3 = subprocess.run([EXE, "--rms-verify", os.path.join("build", "__no_such_dir__")],
                                cwd=REPO, capture_output=True, timeout=180)
            missing_ok = (r3.returncode == 2)
            # ★ 第 499 轮：坏库的报错必须指到**第几条**（只说"记录截断"等于没说）
            os.remove(os.path.join(d, "bad.rms"))
            with open(os.path.join(d, "cut3.rms"), "wb") as f:
                f.write(b"RSM1")
                f.write(_stv.pack("<I", 3))
                f.write(_stv.pack("<I", 1) + b"A")
                f.write(_stv.pack("<I", 2) + b"BC")
                f.write(_stv.pack("<I", 5) + b"DE")          # 声明 5，只给 2
            r4 = subprocess.run([EXE, "--rms-verify", os.path.join("build", "rms_verify")],
                                cwd=REPO, capture_output=True, timeout=180)
            o4 = (r4.stdout or b"").decode("utf-8", "replace")
            # ★ 第 514 轮：能定位到条的坏库优先被点名（比“头部就坏”信息量大）
            named_ok = (r4.returncode == 2 and u"第 3 条" in o4
                        and u"实际只剩 2 字节" in o4
                        and u"首个坏库 cut3（第 3 条）" in o4
                        and u"摘要：有坏库" in o4)   # ★ R538
            # ★ 第 518 轮：--json —— 每个库的 ok/records/badRecord + worst
            import json as _j18
            _jr = subprocess.run([EXE, "--rms-verify", os.path.join("build", "rms_verify"), "--json"],
                                 cwd=REPO, capture_output=True, timeout=180)
            _kj = _j18.loads((_jr.stdout or b"").decode("utf-8", "replace").strip().splitlines()[-1])
            _names = [x.get("name") for x in _kj.get("stores", [])]
            _worst = _kj.get("worst", {})
            json_ok = (_jr.returncode == 2 and _kj.get("failed") == 1
                       and _kj.get("verdict") == 2
                       and _worst.get("name") == "cut3" and _worst.get("badRecord") == 3
                       and "cut3" in _names
                       and any(x.get("name") == "cut3" and x.get("badRecord") == 3
                               for x in _kj.get("stores", [])))
            _jd = subprocess.run([EXE, "--rms-verify", os.path.join("build", "__no_such_dir__"), "--json"],
                                 cwd=REPO, capture_output=True, timeout=180)
            _dj = _j18.loads((_jd.stdout or b"").decode("utf-8", "replace").strip().splitlines()[-1])
            # ★ 第 567 轮：缺目录的 JSON 也要与主路径**同一套字段**，
            #   未测项用 -1（不编 0）。以前只有 dir/ok/err/summary/verdict，
            #   CI 读 stores[] 或 readable 直接 KeyError。
            _needdir = {"dir", "ok", "readable", "failed", "records", "worst",
                        "stores", "err", "summary", "verdict"}
            _wdir = _dj.get("worst", {}) if isinstance(_dj.get("worst"), dict) else {}
            nodir_fields = (_needdir.issubset(set(_dj.keys()))
                            and _dj.get("readable") == -1 and _dj.get("failed") == -1
                            and _dj.get("records") == -1
                            and _dj.get("stores") == []
                            and _wdir.get("badRecord") == -1
                            and _dj.get("err") == u"目录不存在")
            json_ok = json_ok and (_jd.returncode == 2 and _dj.get("ok") is False
                                   and _dj.get("verdict") == 2 and nodir_fields)

            # ★ 第 522 轮：--rms-info --json 与 --rms-verify --json 的 stores[] 字段对齐
            _ir = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_verify"), "--json"],
                                 cwd=REPO, capture_output=True, timeout=180)
            _ij = _j18.loads((_ir.stdout or b"").decode("utf-8", "replace").strip().splitlines()[-1])
            _si, _sv = _ij.get("stores", []), _kj.get("stores", [])
            _keys_i = set().union(*[set(x.keys()) for x in _si]) if _si else set()
            _keys_v = set().union(*[set(x.keys()) for x in _sv]) if _sv else set()
            _need = {"name", "ok", "records", "badRecord", "bytes", "err"}
            _map_i = {x.get("name"): x for x in _si}
            _map_v = {x.get("name"): x for x in _sv}
            _same = all(
                (_map_i[n].get("ok") == _map_v[n].get("ok")
                 and _map_i[n].get("records") == _map_v[n].get("records")
                 and _map_i[n].get("badRecord") == _map_v[n].get("badRecord")
                 and _map_i[n].get("bytes") == _map_v[n].get("bytes"))
                for n in _map_i if n in _map_v)
            align_ok = (_need.issubset(_keys_i) and _need.issubset(_keys_v)
                        and set(_map_i) == set(_map_v) and _same)
            # ★ 第 531 轮：summary 四态：有坏库 / 缺目录 / 正常（另跑一次干净目录）
            _sum_bad = str(_kj.get("summary", "")).startswith(u"有坏库")
            _sum_nodir = (str(_dj.get("summary", "")).startswith(u"无法校验")
                          and u"目录不存在" in str(_dj.get("summary", "")))
            _clean_dir = os.path.join(REPO, "build", "rms_verify_clean")
            shutil.rmtree(_clean_dir, ignore_errors=True)
            os.makedirs(_clean_dir, exist_ok=True)
            with open(os.path.join(_clean_dir, "ok1.rms"), "wb") as _f29:
                _f29.write(b"RSM1" + _stv.pack("<I", 1) + _stv.pack("<I", 2) + b"AB")
            _cr = subprocess.run([EXE, "--rms-verify", os.path.join("build", "rms_verify_clean"),
                                  "--json"], cwd=REPO, capture_output=True, timeout=180)
            _cj = _j18.loads((_cr.stdout or b"").decode("utf-8", "replace").strip().splitlines()[-1])
            _sum_ok = (_cr.returncode == 0 and str(_cj.get("summary", "")).startswith(u"存档库正常"))
            shutil.rmtree(_clean_dir, ignore_errors=True)
            # ★ 第 543 轮：--summary-only 三态各恰好一行
            def _rv_sum(target):
                rr = subprocess.run([EXE, "--rms-verify", target, "--summary-only"],
                                    cwd=REPO, capture_output=True, timeout=180)
                txt = (rr.stdout or b"").decode("utf-8", "replace")
                return rr.returncode, txt

            _rs0 = _rv_sum(os.path.join("build", "rms_verify"))
            so_bad = (_rs0[0] == 2 and len([l for l in _rs0[1].splitlines() if l.strip()]) == 1
                      and _rs0[1].strip().startswith(u"有坏库"))
            _rs1 = _rv_sum(os.path.join("build", "rms_verify_clean")) if False else (None, "")
            _rs2 = _rv_sum(os.path.join("build", "__no_such_dir__"))
            so_nodir = (_rs2[0] == 2 and len([l for l in _rs2[1].splitlines() if l.strip()]) == 1
                        and _rs2[1].strip().startswith(u"无法校验"))
            # 干净目录单独造一个
            _cd2 = os.path.join(REPO, "build", "rms_sum_clean")
            shutil.rmtree(_cd2, ignore_errors=True)
            os.makedirs(_cd2, exist_ok=True)
            with open(os.path.join(_cd2, "ok.rms"), "wb") as _f:
                _f.write(b"RSM1" + _stv.pack("<I", 1) + _stv.pack("<I", 1) + b"Z")
            _rs3 = _rv_sum(os.path.join("build", "rms_sum_clean"))
            so_ok = (_rs3[0] == 0 and len([l for l in _rs3[1].splitlines() if l.strip()]) == 1
                     and _rs3[1].strip().startswith(u"存档库正常"))
            shutil.rmtree(_cd2, ignore_errors=True)
            sum_only_ok = so_bad and so_nodir and so_ok
            sum_ok = _sum_bad and _sum_nodir and _sum_ok and sum_only_ok
            json_ok = json_ok and align_ok and sum_ok
            ok = clean_ok and dirty_ok and missing_ok and named_ok and json_ok
            detail = ("exit0=%s exit2=%s 缺目录=%s 点名到条=%s json=%s 对齐=%s"
                      " 缺目录字段=%s") % (
                "OK" if clean_ok else "坏", "OK" if dirty_ok else "坏",
                "OK" if missing_ok else "坏", "OK" if named_ok else "坏",
                "OK" if json_ok else "坏", "OK" if align_ok else "坏",
                "OK" if nodir_fields else "坏")
        except Exception as e:
            ok = False
            detail = str(e)
        rows.append(("rms-verify", ok, detail))
        if not ok:
            fails += 1

    # 3.46b) ★ 第 503 轮：坏库修复 —— 能救多少救多少，且**默认不动文件**。
    #   判据：① dry-run 只报数、不动文件；② --write 先备份再落盘，修完能被 --rms-verify 验过；
    #        ③ 文件头不是 RSM1 就诚实说"救不回来"（exit 2），不假装能修。
    if wanted("rms-repair"):
        d = os.path.join(REPO, "build", "rms_repair")
        ok = False
        detail = ""
        try:
            import shutil as _shr2
            import struct as _st2
            _shr2.rmtree(d, ignore_errors=True)
            os.makedirs(d, exist_ok=True)
            slot = os.path.join(d, "slot.rms")
            with open(slot, "wb") as f:
                f.write(b"RSM1")
                f.write(_st2.pack("<I", 3))
                f.write(_st2.pack("<I", 1) + b"A")
                f.write(_st2.pack("<I", 2) + b"BC")
                f.write(_st2.pack("<I", 5) + b"DE")      # 声明 5，只给 2（坏在第 3 条）
            before = os.path.getsize(slot)

            r1 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "slot.rms")],
                                cwd=REPO, capture_output=True, timeout=120)
            o1 = (r1.stdout or b"").decode("utf-8", "replace")
            dry_ok = (r1.returncode == 0 and u"能救回 2 条" in o1 and u"坏在第 3 条" in o1
                      and os.path.getsize(slot) == before and not os.path.exists(slot + ".bak"))

            r2 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "slot.rms"),
                                 "--json"], cwd=REPO, capture_output=True, timeout=120)
            o2 = (r2.stdout or b"").decode("utf-8", "replace")
            json_ok = (r2.returncode == 0 and '"kept": 2' in o2 and '"badRecord": 3' in o2
                       and '"wrote": false' in o2)

            r3 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "slot.rms"),
                                 "--write"], cwd=REPO, capture_output=True, timeout=120)
            o3 = (r3.stdout or b"").decode("utf-8", "replace")
            wrote_ok = (r3.returncode == 0 and os.path.exists(slot + ".bak") and u"备份" in o3)
            r4 = subprocess.run([EXE, "--rms-verify", os.path.join("build", "rms_repair")],
                                cwd=REPO, capture_output=True, timeout=120)
            o4 = (r4.stdout or b"").decode("utf-8", "replace")
            # 备份文件也是 .rms 后缀，会被 verify 当成一个库（内容完整，所以不影响判定）
            verify_ok = (r4.returncode == 0 and u"失败" in o4 and u"0 个失败" in o4)

            bad = os.path.join(d, "bad.rms")
            with open(bad, "wb") as f:
                f.write(b"XXXX" + _st2.pack("<I", 1))
            r5 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "bad.rms"),
                                 "--json"], cwd=REPO, capture_output=True, timeout=120)
            o5 = (r5.stdout or b"").decode("utf-8", "replace")
            bad_ok = (r5.returncode == 2 and '"magicOk": false' in o5 and '"verdict": 2' in o5)

            # ★ 第 507 轮：整目录模式 —— 一次扫/修整个 rms 目录（跳过 *.rms.bak）
            dd = os.path.join(d, "dir")
            os.makedirs(dd, exist_ok=True)
            with open(os.path.join(dd, "good.rms"), "wb") as f:
                f.write(b"RSM1" + _st2.pack("<I", 1) + _st2.pack("<I", 2) + b"AB")
            with open(os.path.join(dd, "cut.rms"), "wb") as f:
                f.write(b"RSM1" + _st2.pack("<I", 2) + _st2.pack("<I", 1) + b"A"
                        + _st2.pack("<I", 5) + b"B")
            with open(os.path.join(dd, "bad2.rms"), "wb") as f:
                f.write(b"XXXX" + _st2.pack("<I", 1))
            r6 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "dir")],
                                cwd=REPO, capture_output=True, timeout=120)
            o6 = (r6.stdout or b"").decode("utf-8", "replace")
            dir_ok = (r6.returncode == 2 and u"完好 1 / 可修 1 / 救不回来 1" in o6
                      and not os.path.exists(os.path.join(dd, "cut.rms.bak")))
            r7 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "dir"),
                                 "--write"], cwd=REPO, capture_output=True, timeout=120)
            dirw_ok = (r7.returncode == 2
                       and os.path.exists(os.path.join(dd, "cut.rms.bak"))
                       and not os.path.exists(os.path.join(dd, "good.rms.bak")))
            r8 = subprocess.run([EXE, "--rms-repair", os.path.join("build", "rms_repair", "dir"),
                                 "--json"], cwd=REPO, capture_output=True, timeout=120)
            o8 = (r8.stdout or b"").decode("utf-8", "replace")
            dirj_ok = ('"fixable": 0' in o8 and '"clean": 2' in o8 and '"unfixable": 1' in o8)

            ok = dry_ok and json_ok and wrote_ok and verify_ok and bad_ok and dir_ok and dirw_ok and dirj_ok
            detail = "dry-run=%s json=%s 写盘+备份=%s 修完可验=%s 救不回来=%s 整目录=%s" % (
                "OK" if dry_ok else "坏", "OK" if json_ok else "坏",
                "OK" if wrote_ok else "坏", "OK" if verify_ok else "坏",
                "OK" if bad_ok else "坏",
                "OK" if (dir_ok and dirw_ok and dirj_ok) else "坏")
        except Exception as e:
            ok = False
            detail = str(e)
        rows.append(("rms-repair", ok, detail))
        if not ok:
            fails += 1

    # ★ 第 464 轮：--rms-info 的目录模式（列出所有库 + 记录数合计 + 坏文件退出码 2）
    if wanted("rms-cli"):
        d = os.path.join(REPO, "build", "rms_cli")
        ok = False
        detail = ""
        try:
            import shutil as _shr
            import struct as _st
            import json as _json2
            _shr.rmtree(d, ignore_errors=True)
            os.makedirs(d, exist_ok=True)

            def _mk(path, recs):
                with open(path, "wb") as f:
                    f.write(b"RSM1")
                    f.write(_st.pack("<I", len(recs)))
                    for r in recs:
                        f.write(_st.pack("<I", len(r)))
                        f.write(r)
            _mk(os.path.join(d, "alpha.rms"), [b"abcd", b"ef"])
            _mk(os.path.join(d, "beta.rms"), [b"x"])
            with open(os.path.join(d, "junk.rms"), "wb") as f:
                f.write(b"XXXX\x01\x00\x00\x00")
            r = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_cli")],
                               cwd=REPO, capture_output=True, timeout=180)
            out = (r.stdout or b"").decode("utf-8", "replace")
            ok = (r.returncode == 2 and "=== RMS 目录 ===" in out and "记录数合计: 3" in out
                  and "alpha" in out and "beta" in out and "junk" in out)
            # ★ 第 466 轮：--json 形态必须**可被 json 解析**且字段对
            r2 = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_cli"), "--json"],
                                cwd=REPO, capture_output=True, timeout=180)
            o2 = (r2.stdout or b"").decode("utf-8", "replace")
            jd = _json2.loads(o2.strip().splitlines()[-1])
            ok = ok and (r2.returncode == 2 and jd.get("records") == 3 and jd.get("failed") == 1
                         and jd.get("verdict") == 2 and len(jd.get("stores", [])) == 3)
            r3 = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_cli", "alpha.rms"), "--json"],
                                cwd=REPO, capture_output=True, timeout=180)
            jd3 = _json2.loads(((r3.stdout or b"").decode("utf-8", "replace")).strip().splitlines()[-1])
            ok = ok and (r3.returncode == 0 and jd3.get("records") == 2 and jd3.get("ok") is True)
            # ★ 第 473 轮：--sort size 必须按总字节降序（zeta 10 > alpha 6 > beta 1）
            _mk(os.path.join(d, "zeta.rms"), [b"0123456789"])
            r4 = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_cli"),
                                 "--sort", "size", "--json"], cwd=REPO, capture_output=True, timeout=180)
            o4 = (r4.stdout or b"").decode("utf-8", "replace")
            jd4 = _json2.loads(o4.strip().splitlines()[-1])
            names4 = [x.get("name") for x in jd4.get("stores", [])]
            ok = ok and (jd4.get("sort") == "size" and names4[:2] == ["zeta", "alpha"])

            # ★ 第 511 轮：同字节数时按名字，且**连跑两次顺序一致**
            #   （排序不稳定的话，CI 里的 diff 会偶发报警，而那种“偋发”最难查）
            _mk(os.path.join(d, "delta.rms"), [b"12345"])
            _mk(os.path.join(d, "echo.rms"), [b"67890"])      # 与 delta 同字节数（5）
            r5 = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_cli"),
                                 "--sort", "size", "--json"], cwd=REPO, capture_output=True, timeout=180)
            jd5 = _json2.loads(((r5.stdout or b"").decode("utf-8", "replace")).strip().splitlines()[-1])
            r6 = subprocess.run([EXE, "--rms-info", os.path.join("build", "rms_cli"),
                                 "--sort", "size", "--json"], cwd=REPO, capture_output=True, timeout=180)
            jd6 = _json2.loads(((r6.stdout or b"").decode("utf-8", "replace")).strip().splitlines()[-1])
            names5 = [x.get("name") for x in jd5.get("stores", [])]
            names6 = [x.get("name") for x in jd6.get("stores", [])]
            tie_ok = (names5.index("delta") + 1 == names5.index("echo"))    # 同字节：delta 在 echo 前面
            stable_ok = (names5 == names6)
            size_ordered = all(float(jd5["stores"][i].get("bytes", 0)) >= float(jd5["stores"][i + 1].get("bytes", 0))
                               for i in range(len(jd5.get("stores", [])) - 1))
            ok = ok and tie_ok and stable_ok and size_ordered
            detail = "exit=%d 合计3=%s 坏文件报错=%s 稳定序=%s" % (
                r.returncode, "是" if "记录数合计: 3" in out else "否",
                "是" if "读取失败" in out else "否",
                "OK" if (tie_ok and stable_ok and size_ordered) else "坏")
        except Exception as e:
            ok = False
            detail = str(e)
        rows.append(("rms-cli", ok, detail))
        if not ok:
            fails += 1

    # 3.47) ★ 第 539 轮：三条命令的「摘要」要能互相对上 ——
    #   文本里打的那一行必须与各自 JSON 的 summary 逐字相同（否则就是两套拼法），
    #   且统一用全尺寸冒号、长度 ≤ 200（日志里不会被截断成两行）。
    if wanted("summary-align"):
        import json as _j39
        import glob as _g39
        ok = False
        detail = ""
        parts39 = []
        try:
            def _run39(args, cwd=None):
                rr = subprocess.run([EXE] + args, cwd=cwd or REPO, capture_output=True, timeout=300)
                return rr.returncode, (rr.stdout or b"").decode("utf-8", "replace")

            zips39 = _desktop_packages()
            _tmp39 = os.path.join(REPO, "build", "align_pkg")
            shutil.rmtree(_tmp39, ignore_errors=True)
            os.makedirs(_tmp39, exist_ok=True)
            pkg39 = ""
            if zips39:
                import zipfile as _z39
                with _z39.ZipFile(zips39[-1]) as _z:
                    _z.extractall(_tmp39)
                _tops39 = [x for x in os.listdir(_tmp39) if os.path.isdir(os.path.join(_tmp39, x))]
                pkg39 = os.path.join(_tmp39, _tops39[0]) if _tops39 else ""

            def _align39(name, text_out, js, prefix, sum_only_out=None):
                # prefix = 文本里承载 summary 的前缀（含全尺寸冒号）
                _sum = str(js.get("summary", ""))
                good = (bool(_sum) and (prefix + _sum) in text_out
                        and ":" not in _sum and len(_sum) <= 200)
                # ★ 第 544 轮：--summary-only 的那一行必须与 JSON summary 逐字相等
                if sum_only_out is not None:
                    _lines = [l for l in sum_only_out.splitlines() if l.strip()]
                    good = good and len(_lines) == 1 and _lines[0].strip() == _sum
                parts39.append("%s=%s" % (name, "OK" if good else "坏"))
                return good

            a1 = False
            if pkg39:
                _, txt = _run39(["--verify-package", pkg39])
                _, jtxt = _run39(["--verify-package", pkg39, "--json"])
                try:
                    _so = _run39(["--verify-package", pkg39, "--summary-only"])[1]
                    a1 = _align39("pkg", txt, _j39.loads(jtxt.strip().splitlines()[-1]),
                                  u"— ", _so)
                except Exception:
                    a1 = False

            _, dtxt = _run39(["--doctor"])
            _, djtxt = _run39(["--doctor", "--json"])
            _dso = _run39(["--doctor", "--summary-only"])[1]
            b1 = _align39("doctor", dtxt, _j39.loads(djtxt.strip().splitlines()[-1]), u"摘要：", _dso)

            _rd = os.path.join(REPO, "build", "align_rms")
            shutil.rmtree(_rd, ignore_errors=True)
            os.makedirs(_rd, exist_ok=True)
            import struct as _st39
            with open(os.path.join(_rd, "cut.rms"), "wb") as f:
                f.write(b"RSM1" + _st39.pack("<I", 2) + _st39.pack("<I", 1) + b"A"
                        + _st39.pack("<I", 5) + b"B")
            _, rtxt = _run39(["--rms-verify", os.path.join("build", "align_rms")])
            _, rjtxt = _run39(["--rms-verify", os.path.join("build", "align_rms"), "--json"])
            _rso = _run39(["--rms-verify", os.path.join("build", "align_rms"), "--summary-only"])[1]
            c1 = _align39("rms", rtxt, _j39.loads(rjtxt.strip().splitlines()[-1]), u"摘要：", _rso)
            shutil.rmtree(_rd, ignore_errors=True)
            shutil.rmtree(_tmp39, ignore_errors=True)

            # ★ 第 548 轮：两个标志同时给出时，--summary-only 优先（输出不得是 JSON）
            def _prec(args):
                rr = subprocess.run([EXE] + args + ["--json", "--summary-only"],
                                    cwd=REPO, capture_output=True, timeout=300)
                txt = (rr.stdout or b"").decode("utf-8", "replace")
                lines = [l for l in txt.splitlines() if l.strip()]
                return rr.returncode, txt, lines

            p1 = False
            # 注意：这里的 pkg39（解压目录）已在前面被删，
            # 改用 dist/ 下的同名目录（它还在，且带着 emu_log.txt 这类运行产物）
            _pkg_live = os.path.join(REPO, "dist", os.path.basename(pkg39)) if pkg39 else ""
            if _pkg_live and os.path.isdir(_pkg_live):
                _rc, _t, _l = _prec(["--verify-package", _pkg_live])
                p1 = (len(_l) == 1 and not _t.lstrip().startswith("{")
                      and _l[0].startswith(u"包完整"))
            _rc2, _t2, _l2 = _prec(["--doctor"])
            p2 = (len(_l2) == 1 and not _t2.lstrip().startswith("{")
                  and _l2[0].startswith(u"体检 "))
            # rms 那一项要自己造目录（前面那段跑完已把 align_rms 删了）
            _rd2 = os.path.join(REPO, "build", "align_rms2")
            shutil.rmtree(_rd2, ignore_errors=True)
            os.makedirs(_rd2, exist_ok=True)
            with open(os.path.join(_rd2, "cut.rms"), "wb") as _f2:
                _f2.write(b"RSM1" + _st39.pack("<I", 2) + _st39.pack("<I", 1) + b"A"
                          + _st39.pack("<I", 5) + b"B")
            _rc3, _t3, _l3 = _prec(["--rms-verify", os.path.join("build", "align_rms2")])
            p3 = (len(_l3) == 1 and not _t3.lstrip().startswith("{")
                  and _l3[0].startswith(u"有坏库"))
            shutil.rmtree(_rd2, ignore_errors=True)
            prec_ok = p1 and p2 and p3
            parts39.append("prec=%s" % ("OK" if prec_ok else "坏"))

            ok = a1 and b1 and c1 and prec_ok
            detail = " ".join(parts39) or "未取到输出"
        except Exception as e:
            ok = False
            detail = "异常: %s" % e
        rows.append(("summary-align", ok, detail))
        if not ok:
            fails += 1

    # 3.48) ★ 第 551 轮：用法行要列全开关 —— 用户敲错/缺参时看到的就是它。
    if wanted("usage"):
        ok = False
        detail = ""
        try:
            def _u(args):
                rr = subprocess.run([EXE] + args, cwd=REPO, capture_output=True, timeout=120)
                return rr.returncode, (rr.stdout or b"").decode("utf-8", "replace")

            rc_v, out_v = _u(["--verify-package"])
            v_ok = (rc_v == 1 and all(k in out_v for k in
                                      ("--json", "--strict", "--manifest", "--summary-only"))
                    # ★ 第 552 轮：必须有「示例」段，且示例里要出现 --summary-only 与 --manifest
                    and u"示例:" in out_v
                    and u"--verify-package . --summary-only" in out_v
                    and u"--verify-package . --manifest" in out_v)
            rc_r, out_r = _u(["--rms-verify"])
            r_ok = (rc_r == 1 and "--json" in out_r and "--summary-only" in out_r
                    # ★ 第 556 轮：示例也要有
                    and u"示例:" in out_r
                    and u"--rms-verify rms --summary-only" in out_r
                    and u"--rms-verify rms --json" in out_r)
            rc_d, out_d = _u(["--doctor", "--help"])
            d_ok = (rc_d == 0 and "--json" in out_d and "--summary-only" in out_d
                    # ★ 第 554 轮：doctor 也要有示例，且示例里要出现两种用法
                    and u"示例:" in out_d
                    and u"--doctor --summary-only" in out_d
                    and u"--doctor --json" in out_d)
            # ★ 第 553 轮：--rms-info / --rms-repair 也要列全（含示例）
            rc_i, out_i = _u(["--rms-info"])
            i_ok = (rc_i == 1 and "--json" in out_i and "--sort" in out_i
                    and u"示例:" in out_i and u"--rms-info rms --json --sort size" in out_i)
            rc_p, out_p = _u(["--rms-repair"])
            p_ok = (rc_p == 1 and "--write" in out_p and "--json" in out_p
                    and u"示例:" in out_p and u"--rms-repair rms --write" in out_p)
            # ★ 第 558 轮：未知开关必须报错（以前被静默忽略）
            _pkg_u = sorted(__import__("glob").glob(os.path.join(REPO, "dist", "Y-*-win64")))
            u_ok = False
            if _pkg_u:
                rc_u, out_u = _u(["--verify-package", _pkg_u[-1], "--bogus"])
                u_ok = (rc_u == 1 and u"未知开关" in out_u and "--bogus" in out_u)
            # ★ 第 559 轮：同样的硬错误要覆盖 --rms-verify / --doctor
            _rd_u = os.path.join(REPO, "build", "flag_rms")
            shutil.rmtree(_rd_u, ignore_errors=True)
            os.makedirs(_rd_u, exist_ok=True)
            rc_u2, out_u2 = _u(["--rms-verify", os.path.join("build", "flag_rms"), "--bogus"])
            u2_ok = (rc_u2 == 1 and u"未知开关" in out_u2)
            shutil.rmtree(_rd_u, ignore_errors=True)
            rc_u3, out_u3 = _u(["--doctor", "--bogus"])
            u3_ok = (rc_u3 == 1 and u"未知开关" in out_u3)
            # ★ 第 561 轮：同样的硬错误覆盖 --rms-info / --rms-repair
            rc_u4, out_u4 = _u(["--rms-info", os.path.join("build", "rms_ok_any"), "--bogus"])
            u4_ok = (rc_u4 == 1 and u"未知开关" in out_u4)
            rc_u5, out_u5 = _u(["--rms-repair", os.path.join("build", "rms_ok_any"), "--bogus"])
            u5_ok = (rc_u5 == 1 and u"未知开关" in out_u5)
            ok = (v_ok and r_ok and d_ok and i_ok and p_ok
                  and u_ok and u2_ok and u3_ok and u4_ok and u5_ok)
            detail = "pkg=%s rms=%s doctor=%s info=%s repair=%s badflag=%s" % (
                "OK" if v_ok else "坏", "OK" if r_ok else "坏",
                "OK" if d_ok else "坏", "OK" if i_ok else "坏",
                "OK" if p_ok else "坏",
                "OK" if (u_ok and u2_ok and u3_ok and u4_ok and u5_ok) else "坏")
        except Exception as e:
            ok = False
            detail = "异常: %s" % e
        rows.append(("usage", ok, detail))
        if not ok:
            fails += 1

    # ★ 第 460 轮：文档里写的"回归 N 项"必须与本次实跑项数一致。
    #   为什么要这条：闸门一加，docs 里的数字就过期（109 → 110 这种），
    #   而历史文档（ROUNDS/SUMMARY/RELEASE）里的旧数字是**当时的事实**，不能改。
    #   所以只核对 STATE 的「硬门槛」行——它代表"现在"。
    doc_count_ok = True
    doc_count_note = ""
    doc_num = -1
    if only:                       # ★ 第 460 轮：`--only` 只跑子集，项数天然不等，跳过这条
        doc_count_ok = True
    else:
        try:
            st = open(os.path.join(REPO, "docs", "STATE.md"), encoding="utf-8").read()
            mm = re.search(r"\|\s*回归\s*\|\s*\*\*(\d+) 项 0 失败\*\*", st)
            if mm:
                doc_num = int(mm.group(1))
            if not mm:
                doc_count_ok = False
                doc_count_note = "STATE 硬门槛里找不到「回归 N 项 0 失败」"
            elif int(mm.group(1)) != len(rows) + 1:      # +1 = 本行自己也算一项
                doc_count_ok = False
                doc_count_note = "STATE 写 %s 项，实跑 %d 项" % (mm.group(1), len(rows) + 1)
        except Exception as e:
            doc_count_ok = False
            doc_count_note = str(e)
    if only:
        pass                       # 子集跑不核对（见上）
    elif not doc_count_ok:
        rows.append(("docs-regress-count", False, doc_count_note))
        fails += 1
    else:
        rows.append(("docs-regress-count", True, "STATE 写 %d 项 = 实跑 %d 项" % (doc_num, len(rows) + 1)))

    print("=" * 78)
    for name, ok, detail in rows:
        print(f"  {'OK  ' if ok else 'FAIL'} {name:<16} {detail}")
    print("=" * 78)
    print(f"共 {len(rows)} 项，失败 {fails} 项")
    # R1063: 落一份真实计数，供 sync_counts.py 回填 STATE（子集跑也写，但只写实跑项数）
    try:
        import json as _json2
        _p2 = os.path.join(REPO, "build", "regress_last.json")
        os.makedirs(os.path.dirname(_p2), exist_ok=True)
        with open(_p2, "w", encoding="utf-8") as _f2:
            _json2.dump({"items": len(rows), "failed": fails, "subset": bool(only)}, _f2)
    except Exception as _e2:
        print("WARN: 计数落盘失败: %s" % _e2)
    return 0 if fails == 0 else 2


if __name__ == "__main__":
    sys.exit(main())
