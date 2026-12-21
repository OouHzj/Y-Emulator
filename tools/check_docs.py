#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""tools/check_docs.py —— ★ 第 301 轮：文档里的命令行参数必须真的存在

为什么需要它：R194 出现过"文档/包还是旧的"（用户按文档操作却找不到参数）。
文档是**唯一会被用户当真的那份东西**，所以它的每个 `--xxx` 都要能被程序认出来。

用法：
    python tools/check_docs.py            # 检查（缺失即退出码 2）
    python tools/check_docs.py --list     # 只列出文档里出现的全部参数
"""
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
DOCS = ["docs/USER_GUIDE.md", "docs/INSTALL.md", "docs/DEV_GUIDE.md",
        "docs/BETA_NOTES.md", "docs/HANOVER.md", "docs/HANDOVER.md", "docs/FAQ.md", "README.md"]

# ★ 第 303 轮：FAQ 至少 10 条（"有 FAQ"和"FAQ 有用"是两回事，条数是最低门槛）
FAQ_MIN = 20          # ★ 第 497 轮：10 → 20（补了 Q20「怎么校验下载的包」；阈值只许涨）
# ★ 第 304 轮：兼容性矩阵至少 20 行结论，且必须保留"未实测"小节（不许只写好听的）
COMPAT_MIN_ROWS = 36   # ★ 第 498 轮：35 → 36（新增「包完整性」一行；阈值只许涨）   # ★ 第 462 轮：真实 36 行（J2ME RMS 一行），门槛 34→35
# ★ 第 314 轮：文档内相对链接必须指向真实文件（索引页最容易写出一堆死链）
LINK_CHECK_DIRS = ["docs"]
# ★ 第 360 轮：状态板必须"短且不重复"——它是每轮都要读的文件，
#   一旦长成 600 行 + 上百个重复标题，就等于没人看。两条硬指标：
#     · 全文 ≤ 200 行；· 二级标题不许重名（每段只留一份）
STATE_MAX_LINES = 200

# 文档里允许出现、但程序不该有对应开关的"非程序参数"（例如别的工具的用法）
IGNORE = {
    "--no-zip", "--single-shot", "--compiler", "--only", "--jobs",   # 这些是 tools/*.py 的参数
    "--build", "--list", "--clean", "--cli", "--deps-report",
    "--fast", "--check", "--out", "--expect-out", "--help",   # tools/*.py 的参数与散文里的 --help
    "--flag", "--xxx", "--参数",                              # 文档里举例用的占位写法
    "--write-gates", "--write-coregaps", "--write-features",    # 本脚本自己的生成开关（R356/R364）
}


def flags_in(path):
    try:
        text = open(path, encoding="utf-8").read()
    except OSError:
        return set()
    return set(re.findall(r"(?<![\w-])--[a-z][a-z0-9-]{1,30}", text))


def render_gates_doc():
    """★ 第 361 轮：把生成逻辑拆成"渲染"与"写盘"两步。

    为什么要拆：`docs/GATES.md` 是**自动生成**的清单，但以前只有"写了没有"（行数 ≥ 50）
    的检查——改了 `regress.py` 里的闸门描述却忘了跑 `--write-gates`，文档就会一直停在旧文案
    且闸门照绿。拆出 `render_gates_doc()` 之后，`main()` 可以拿"当前台账渲染出来的文本"
    与磁盘上的文件逐字节比，不一致就红（这正是本函数存在的唯一理由）。
    """
    exe = os.path.join(REPO, "build", "hmds.exe")
    cores_out = "（未生成：缺 build/hmds.exe）\n"
    try:
        r = subprocess.run([exe, "--list-cores"], cwd=REPO, capture_output=True, timeout=120)
        cores_out = (r.stdout or b"").decode("utf-8", "replace")
    except Exception as e:
        cores_out = "（运行失败：%s）\n" % e

    import importlib.util
    reg_path = os.path.join(REPO, "tools", "regress.py")
    spec = importlib.util.spec_from_file_location("hmds_regress_for_doc", reg_path)
    reg = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(reg)

    src_lines = open(reg_path, encoding="utf-8").read().splitlines()

    def purpose_of(name):
        for ln in src_lines:
            if ('("%s"' % name) in ln and "#" in ln:
                txt = ln.split("#", 1)[1].strip()
                if txt:
                    return txt
        return "—"

    body = "# 闸门清单（自动生成，勿手改）\n\n"
    body += "> 由 `tools/check_docs.py --write-gates` 生成：核清单来自 `hmds.exe --list-cores`，\n"
    body += "> 闸门清单来自 `tools/regress.py` 的 `EXAMS`/`RENDER_DEMO`（进程内读取），**用途列直接取该行注释**。\n"
    body += "> 手改无效——下次生成会覆盖；要加闸门请改代码/regress.py。\n"
    body += "> **新鲜度**：`docs-check` 会把本文件与「当前台账渲染结果」逐字节比对，不一致即失败。\n"
    body += "> **机读版**：`python tools/regress.py --list-gates --json`（`counts/exams/render/flows`，每条带 `purpose`）。\n"
    body += "> **命名规范**：闸门名只能用 `[a-z0-9_-]`、且首字符为小写字母或数字（闸门 `gate-names` 守着）。\n\n"
    body += "> **\u8ba1\u6570\u4ece\u54ea\u6765\uff08R1655\uff09**\uff1a`docs/STATE.md` \u7684 `regress \u6761\u76ee` = `tools/regress.py` \u6761\u76ee\u6570\uff0c"
    body += "`GATES \u884c` = \u672c\u6587\u4ef6\u8868\u683c\u884c\u6570\uff1b\u4e24\u8005\u7531 `python tools/round.py done` \u5728\u6bcf\u8f6e\u843d\u8d26\u65f6\u81ea\u52a8\u540c\u6b65\uff08R1653\uff09\u3002\n"
    body += "## A. 核清单（`hmds.exe --list-cores`）\n\n```\n" + cores_out.rstrip() + "\n```\n\n"
    body += "## B. 考卷闸门（%d 条）\n\n| 闸门 | 参数 | 期望 PASS | 用途 |\n|---|---|---|---|\n" % len(reg.EXAMS)
    for name, argv, minpass in reg.EXAMS:
        _pp = purpose_of(name).replace("|", "\\|")
        body += "| `%s` | `%s` | %d | %s |\n" % (name, " ".join(argv), minpass, _pp)
    body += "\n## D. 流程闸门（%d 条）\n\n| 闸门 | 用途 |\n|---|---|\n" % len(reg.FLOW_GATES)
    for name, desc in reg.FLOW_GATES:
        body += "| `%s` | %s |\n" % (name, desc)
    body += "\n## C. 渲染闸门（%d 条）\n\n| 闸门 | 核 | 帧号 | 哈希 |\n|---|---|---|---|\n" % len(reg.RENDER_DEMO)
    for row in reg.RENDER_DEMO:
        body += "| `%s` | %s | %d | `%s` |\n" % (row[0], row[1], row[3], row[4])
    return body


def features_stat():
    """★ 第 364 轮：把 docs/FEATURES.md 的功能行**重数一遍**。

    为什么要重数：这张表声称"可用率 9x%"，但 358 轮下来它自己先烂了——
    抬头写"76 项功能"，结尾写"总项 111 / OK 85 / 部分 17 / 缺 9"，两处还各给了一个
    不同的可用率（90.8% 与 84.2%），中间还有一行把 89/90 两条挤成了一行。
    数字不能手写：这里按表格行第 3 格首词判 OK/部分/缺，重算后再和文档里那张
    「当前统计」表比对，不一致就红。
    """
    p = os.path.join(REPO, "docs", "FEATURES.md")
    ids = re.compile(r"^[A-Z]?\d+[a-z]?$")
    ok = part = miss = 0
    seen = []
    for ln in open(p, encoding="utf-8").read().splitlines():
        s = ln.strip()
        if not s.startswith("|"):
            continue
        cells = [c.strip() for c in s.lstrip("|").split("|")]
        if len(cells) < 3 or not ids.match(cells[0]):
            continue
        st = cells[2]
        if st.startswith("OK"):
            ok += 1
        elif st.startswith("部分"):
            part += 1
        elif st.startswith("缺"):
            miss += 1
        else:
            continue
        seen.append(cells[0])
    tot = ok + part + miss
    rate = round((ok + 0.5 * part) / tot * 100, 1) if tot else 0.0
    return {"tot": tot, "ok": ok, "part": part, "miss": miss, "rate": rate, "ids": seen}


def features_claimed():
    """读「当前统计」表里手写的 5 个数字（读不到返回 None）。"""
    p = os.path.join(REPO, "docs", "FEATURES.md")
    text = open(p, encoding="utf-8").read()
    out = {}
    for key, pat in (("tot", r"\|\s*总项\s*\|\s*(\d+)\s*\|"),
                     ("ok", r"\|\s*OK\s*\|\s*(\d+)\s*\|"),
                     ("part", r"\|\s*部分\s*\|\s*(\d+)\s*\|"),
                     ("miss", r"\|\s*缺\s*\|\s*(\d+)\s*\|"),
                     ("rate", r"\|\s*可用率\s*\|\s*([\d.]+)%\s*\|")):
        m = re.search(pat, text)
        if not m:
            return None
        out[key] = float(m.group(1)) if key == "rate" else int(m.group(1))
    return out


def write_features_stat():
    """把重算结果写回「当前统计」表（只改那 5 行，其余一字不动）。"""
    st = features_stat()
    p = os.path.join(REPO, "docs", "FEATURES.md")
    text = open(p, encoding="utf-8").read()
    subs = [("总项", st["tot"]), ("OK", st["ok"]), ("部分", st["part"]), ("缺", st["miss"])]
    for key, val in subs:
        text, n = re.subn(r"(\|\s*%s\s*\|\s*)\d+(\s*\|)" % re.escape(key),
                          lambda m, v=val: m.group(1) + str(v) + m.group(2), text, count=1)
        assert n == 1, "改写 %s 行失败" % key
    text, n = re.subn(r"(\|\s*可用率\s*\|\s*)[\d.]+(%\s*\|)",
                      lambda m: m.group(1) + ("%.1f" % st["rate"]) + m.group(2), text, count=1)
    assert n == 1, "改写可用率行失败"
    open(p, "w", encoding="utf-8", newline="\n").write(text)
    return p


def write_gates_doc():
    """把 `render_gates_doc()` 的结果写到 docs/GATES.md（回归里也走这条路，避免两份实现）。"""
    out = os.path.join(REPO, "docs", "GATES.md")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(render_gates_doc())
    return out


def render_core_gaps():
    """★ 第 365 轮：拆成"只渲染"，让 `main()` 能拿它与磁盘上的 CORE_GAPS.md 逐字节比。

    为什么要拆：`GATES.md` 在 R361 已经做到"改台账不重生成就红"，而 `CORE_GAPS.md`
    还停在"核数 ≥5、每核 ≥2 条"的弱检查——改了 `--n64-status` 的缺口文案、
    忘了跑 `--write-coregaps`，文档会一直停在旧文案且闸门照绿。这里补上同一道保险。
    """
    exe = os.path.join(REPO, "build", "hmds.exe")
    cores = ["n64", "dos", "sfc", "gba", "gb"]
    body = "# 各核已知缺口（自动生成，勿手改）\n\n"
    body += "> 由 `tools/check_docs.py --write-coregaps` 生成：内容**逐条取自** `hmds.exe --<核>-status` 的\n"
    body += "> 「未实现（明确不承诺）」段与「口径」行。手改无效——下次生成会覆盖。\n"
    body += "> **新鲜度**：`docs-check` 会把本文件与「当前命令输出渲染结果」逐字节比对，不一致即失败。\n"
    body += "> **反向引用**：`docs/COMPAT.md` 的能力行在「未做」处会链接到本文件对应小节（R417）。\n\n"
    body += "| 核 | 口径 | 已知缺口 |\n|---|---|---|\n"
    details = []
    for cid in cores:
        try:
            r = subprocess.run([exe, "--%s-status" % cid], cwd=REPO, capture_output=True, timeout=120)
            out = (r.stdout or b"").decode("utf-8", "replace")
        except Exception as e:
            out = "（运行失败：%s）" % e
        gaps, scope, in_gap = [], "?", False
        for ln in out.splitlines():
            t = ln.strip()
            if t.startswith("未实现（明确不承诺）"):
                in_gap = True
                continue
            if in_gap and t.startswith("证据闸门"):
                in_gap = False
            elif in_gap and t.startswith("·"):
                gaps.append(t.lstrip("· ").strip())
            if t.startswith("口径"):
                scope = t.split(":", 1)[-1].strip()
        body += "| `%s` | %s | %s |\n" % (cid, scope, "<br>".join(gaps) if gaps else "（未列出）")
        details.append((cid, gaps, scope))
    body += "\n## 明细\n\n"
    for cid, gaps, scope in details:
        body += "### %s（%s）\n\n" % (cid, scope)
        if not gaps:
            body += "- （未列出缺口——若确实没有，请在 `--" + cid + "-status` 里写明「无」）\n\n"
        for g in gaps:
            body += "- %s\n" % g
        body += "\n"
    out_path = os.path.join(REPO, "docs", "CORE_GAPS.md")
    return body


def write_core_gaps():
    """把 `render_core_gaps()` 的结果写到 docs/CORE_GAPS.md（写盘与比对同一份渲染）。"""
    out_path = os.path.join(REPO, "docs", "CORE_GAPS.md")
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write(render_core_gaps())
    return out_path


def main():
    # 已知参数以**源码**为准：`w == L"--xxx"` 就是程序真正认的东西。
    # （只靠 --version 不够——它只列"给人看"的一部分。）
    known = set()
    src = os.path.join(REPO, "src", "main.cpp")
    try:
        code = open(src, encoding="utf-8", errors="replace").read()
        known |= set(re.findall(r'L"(--[a-z][a-z0-9-]{1,30})"', code))
    except OSError as e:
        print("无法读取 src/main.cpp: %s" % e)
        return 3
    try:
        out = subprocess.run([EXE, "--version"], cwd=REPO, capture_output=True, timeout=60)
        known |= set(re.findall(r"--[a-z][a-z0-9-]{1,30}", (out.stdout or b"").decode("utf-8", "replace")))
    except Exception:
        pass                                  # 没有 exe 也还能用源码这一份判断

    doc_flags = {}
    for d in DOCS:
        p = os.path.join(REPO, d)
        if os.path.exists(p):
            doc_flags[d] = flags_in(p)

    if "--write-coregaps" in sys.argv:
        out = write_core_gaps()
        print("已生成已知缺口清单：%s" % out)
        return 0

    if "--write-gates" in sys.argv:
        out = write_gates_doc()
        print("已生成闸门清单：%s" % out)
        return 0

    if "--write-features" in sys.argv:
        out = write_features_stat()
        st = features_stat()
        print("已刷新功能表统计：%s -> 总项 %d / OK %d / 部分 %d / 缺 %d / 可用率 %.1f%%"
              % (out, st["tot"], st["ok"], st["part"], st["miss"], st["rate"]))
        return 0

    if "--list" in sys.argv:
        allflags = sorted({f for v in doc_flags.values() for f in v})
        print("文档中的参数（%d 个）：" % len(allflags))
        for f in allflags:
            print("  %-28s %s" % (f, "已实现" if f in known else "?? 未在 --version 里出现"))
        return 0

    missing = []
    for d, flags in doc_flags.items():
        for f in sorted(flags):
            if f in IGNORE:
                continue
            if f not in known:
                missing.append((d, f))

    # FAQ 条目数
    faq_path = os.path.join(REPO, "docs", "FAQ.md")
    faq_n = 0
    faq_bad_ref = 0
    if os.path.exists(faq_path):
        faq_text = open(faq_path, encoding="utf-8").read()
        faq_n = len(re.findall(r"^##\s*Q", faq_text, re.M))
        # ★ 第 372 轮：其它文档里写「FAQ Q13」这种交叉引用时，Q13 必须真的存在。
        #   R372 给 USER_GUIDE 的故障表加了三行"详见 FAQ Q13/Q14/Q15"，
        #   一旦 FAQ 将来被重排或删条，用户点过去就是空的——这类悬空引用没人查得出来。
        maxq = max([int(x) for x in re.findall(r"^##\s*Q(\d+)", faq_text, re.M)] or [0])
        for d in DOCS + ["docs/USER_GUIDE.md", "docs/COMPAT.md", "docs/STATE.md"]:
            p2 = os.path.join(REPO, d)
            if not os.path.exists(p2):
                continue
            _txt = open(p2, encoding="utf-8").read()
            # 反引号里的是"举例/字面量"（例如状态板里写 `FAQ Q99` 说明反向测试），不算引用
            _txt = re.sub(r"`[^`]*`", "", _txt)
            for q in re.findall(r"FAQ\s*Q(\d+)", _txt):
                if int(q) > maxq:
                    faq_bad_ref += 1

    # 已知缺口清单（第 350 轮）
    gaps_path = os.path.join(REPO, "docs", "CORE_GAPS.md")
    gap_cores = 0
    gap_short = 0
    gaps_fresh = None             # None = 文件不存在
    if os.path.exists(gaps_path):
        g2 = open(gaps_path, encoding="utf-8").read()
        gap_cores = len(re.findall(r"^\| `(?:n64|dos|sfc|gba|gb)`", g2, re.M))
        for cid in ["n64", "dos", "sfc", "gba", "gb"]:
            m2 = re.search(r"^\| `%s` \|.*$" % cid, g2, re.M)
            if not m2:
                gap_short += 1
                continue
            if m2.group(0).count("<br>") < 1:
                gap_short += 1
        # ★ 第 365 轮：与「当前 --*-status 输出渲染结果」逐字节比（换行统一后再比）
        try:
            want2 = render_core_gaps().replace("\r\n", "\n")
            gaps_fresh = (want2 == g2.replace("\r\n", "\n"))
        except Exception as e:
            gaps_fresh = False
            print("  缺口清单渲染失败：%s" % e)

    # 闸门清单（第 349 轮）
    gates_path = os.path.join(REPO, "docs", "GATES.md")
    gate_rows = 0
    gate_no_purpose = 0
    gates_fresh = None            # None = 文件不存在（不参与新鲜度判定）
    if os.path.exists(gates_path):
        gtext = open(gates_path, encoding="utf-8").read()
        gate_rows = len(re.findall(r"^\| `", gtext, re.M))
        gate_no_purpose = len(re.findall(r"\| — \|", gtext))
        # ★ 第 361 轮：与「当前台账渲染结果」逐字节比（换行统一后再比，免得吃 CRLF 的亏）
        try:
            want = render_gates_doc().replace("\r\n", "\n")
            gates_fresh = (want == gtext.replace("\r\n", "\n"))
        except Exception as e:
            gates_fresh = False
            print("  闸门清单渲染失败：%s" % e)

    # 文档内相对链接（第 314 轮）
    broken_links = []
    for d in LINK_CHECK_DIRS:
        dirpath = os.path.join(REPO, d)
        if not os.path.isdir(dirpath):
            continue
        for name in sorted(os.listdir(dirpath)):
            if not name.lower().endswith(".md"):
                continue
            src = os.path.join(dirpath, name)
            try:
                text = open(src, encoding="utf-8").read()
            except OSError:
                continue
            for m in re.finditer(r"\[[^\]]*\]\(([^)]+)\)", text):
                target = m.group(1).strip()
                if not target or target.startswith(("http://", "https://", "mailto:", "#")):
                    continue
                target = target.split("#")[0]
                if not target:
                    continue
                resolved = os.path.normpath(os.path.join(dirpath, target))
                if not os.path.exists(resolved):
                    broken_links.append("%s → %s" % (os.path.join(d, name), target))

    # 兼容性矩阵
    compat_path = os.path.join(REPO, "docs", "COMPAT.md")
    compat_rows = 0
    compat_has_unknown = False
    ut_rows = 0
    ut_nostep = 0
    ut_nowhy = 0     # ★ 第 502 轮：第二列「为什么本机测不了」也不许空
    if os.path.exists(compat_path):
        ctext = open(compat_path, encoding="utf-8").read()
        # ★ 第 397 轮：第一列里带 `--参数` 的行以前**完全不计入**（`[^|\-]+` 排除了连字符），
        #   于是"卡带头校验（`--check-rom`）"这类行一直没被算进兼容矩阵行数。改成"不是分隔行即可"。
        compat_rows = len(re.findall(r"^\|\s*(?!-)[^|]+\|\s*(?:✅|⚠️|未实测)", ctext, re.M))
        compat_has_unknown = ("未实测项" in ctext)
        # ★ 第 368 轮：未实测项必须写清"怎么补测（需要什么）"
        #   以前这一节是一串 `- Windows 10 22H2 …` 的裸列表，等于把问题留给下一个人。
        #   现在要求它是一张表，且**每行的"怎么补测"列都不许空**。
        msec = re.search(r"##\s*未实测项.*?(?=\n##\s|\Z)", ctext, re.S)
        if msec and "怎么补测" not in msec.group(0):
            ut_nostep = 99                       # 连这一列都没有
        elif msec:
            for ln in msec.group(0).splitlines():
                s2 = ln.strip()
                if not s2.startswith("|"):
                    continue
                cells = [c.strip() for c in s2.strip("|").split("|")]
                if len(cells) < 4 or set(cells[0]) <= set("-: "):
                    continue
                if cells[0] == "未实测项":
                    continue
                ut_rows += 1
                if not cells[2] or cells[2] in ("—", "-"):
                    ut_nostep += 1
                # ★ 第 502 轮：第二列「为什么本机测不了」也要写清 ——
                #   以前只查第三列，于是这一列可以写「同上」甚至空着，"为什么测不了"就糊过去了。
                if not cells[1] or cells[1] in ("—", "-"):
                    ut_nowhy += 1

    # ★ 第 360 轮：状态板结构（行数上限 / 重复标题 0）
    state_path = os.path.join(REPO, "docs", "STATE.md")
    state_lines = 0
    state_dups = []
    state_cnts = {}
    state_cnt_bad = []
    if os.path.exists(state_path):
        stext = open(state_path, encoding="utf-8").read()
        state_lines = len(stext.splitlines())
        heads = re.findall(r"^##\s+(.+?)\s*$", stext, re.M)
        uniq, dup = [], []
        for h in heads:
            if h in uniq:
                if h not in dup:
                    dup.append(h)
            else:
                uniq.append(h)
        state_dups = dup

        # ★ 第 449 轮：收尾检查表**每一项都要指向命令或闸门**（不许只有形容词）
        #   关键词缺一个就报"检查表缺项"，防止以后有人把它改回"记得跑测试"这种空话。
        # ★ 第 489 轮：两段结构校验（C 阶段末加的）
        #   ① 「后续」里带轮次的条目必须 **R###** 且严格递增，且第一条 == 已完成+1
        #      （防止"后续"写着上一轮已经做完的事，或顺序乱掉）
        #   ② 「未决问题」每条都要能**被验证**（含命令 / 闸门名 / 文档路径），
        #      否则就会退化成一堆形容词，永远没人能判断它是否还成立。
        state_next_bad = []
        state_open_bad = []
        try:
            _sec = re.split(r"^##\s+", stext, flags=re.M)
            _cur = None
            for _blk in _sec:
                _head = _blk.splitlines()[0] if _blk.splitlines() else ""
                if _head.startswith("后续"):
                    _nums = [int(x) for x in re.findall(r"\*\*R(\d+)\*\*", _blk)]
                    if not _nums:
                        state_next_bad.append("后续段没有 **RNNN** 条目")
                    else:
                        if _nums != sorted(_nums):
                            state_next_bad.append("后续段轮次不递增")
                        _m = re.search(r"已完成 R(\d+)", stext)
                        if _m and _nums[0] != int(_m.group(1)) + 1:
                            state_next_bad.append("后续第一条应为 R%d" % (int(_m.group(1)) + 1))
                elif _head.startswith("未决"):
                    for _ln in _blk.splitlines()[1:]:
                        _t = _ln.strip()
                        if not _t.startswith("- "):
                            continue
                        if not re.search(r"(--[a-z0-9-]+|\b[a-z0-9-]*-?guard\b|`[^`]+\.md`|闸门)", _t):
                            state_open_bad.append(_t[:40])
        except Exception as _e:
            state_next_bad.append(str(_e))

        state_missing = []
        for _kw in ("python tools/build.py", "python tools/regress.py", "nds-guard",
                    "check_docs.py", "ledger-sane", "roundNN_report.md", "git commit"):
            if _kw not in stext:
                state_missing.append(_kw)

        # ★ 第 495 轮：状态板里的「N 项 0 失败」（= 回归总项数）**必须互相一致**。
        #   起因：R490 全量回归从 110 涨到 114，收尾检查表那行仍写 110 —— 同一份状态板上
        #   两个不同的总数，而闸门照样是绿的（docs-regress-count 只 grep 硬门槛那一行）。
        #   状态板是"当前事实"，历史快照（ROUNDS/SUMMARY/RELEASE）写当时的数字是对的，故只查 STATE.md。
        #   判据刻意只认「N 项 0 失败」：这才是"回归总数"的写法，散文里提旧数字不算（否则自己写复盘都会误报）。
        for _m in re.finditer(r"(\d{2,})\s*项\s*0\s*失败", stext):
            _n = int(_m.group(1))
            if _n >= 50:
                state_cnts[_n] = state_cnts.get(_n, 0) + 1
        if len(state_cnts) > 1:
            state_cnt_bad = sorted(state_cnts)
        elif not state_cnts:
            state_cnt_bad = [0]          # 0 = 根本没写总项数（状态板必须说清"全量回归多少项 0 失败"）

    # ★ 第 498 轮：COMPAT 里写的「N 个参数」必须等于实测已知参数数。
    #   起因：那句「229 个参数、缺 0」在源码涨到 236 之后还留在原地，多年没人核 ——
    #   和状态板「114 / 110 并存」同一类病：文档自说自话，闸门不比对。
    compat_param_bad = []
    try:
        _ct = open(os.path.join(REPO, "docs", "COMPAT.md"), encoding="utf-8").read()
        for _m in re.finditer(r"(\d+)\s*个参数", _ct):
            if int(_m.group(1)) != len(known):
                compat_param_bad.append(int(_m.group(1)))
    except Exception as _e:
        compat_param_bad.append(-1)

    # ★ 第 533 轮：踩坑清单也要有（printf 参数 / JSON 顺序 / 临时目录）。
    pit_bad = []
    try:
        _dg2 = open(os.path.join(REPO, "docs", "DEV_GUIDE.md"), encoding="utf-8").read()
        for _kw, _why in (("printf", "没写 printf 参数踩坑"),
                          ("格式串", "没写格式串顺序规矩"),
                          ("临时目录", "没写临时目录寿命规矩"),
                          ("CRLF", "没写 CRLF 锚点的坑")):
            if _kw not in _dg2:
                pit_bad.append(_why)
    except Exception as _e:
        pit_bad.append("读不到 DEV_GUIDE（%s）" % _e)

    # ★ 第 521 轮：DEV_GUIDE 必须有「JSON 字段约定」小节（同名同义的文档基线）。
    json_bad = []
    try:
        _dg = open(os.path.join(REPO, "docs", "DEV_GUIDE.md"), encoding="utf-8").read()
        if u"JSON 字段约定" not in _dg:
            json_bad.append("没有「JSON 字段约定」小节")
        for _k in ("用法行", "programVersion", "manifestVersion", "problemKinds", "verdict",
                   "stageShare", "ofBudget"):
            if _k not in _dg:
                json_bad.append("缺字段说明 %s" % _k)
    except Exception as _e:
        json_bad.append("读不到 DEV_GUIDE（%s）" % _e)

    # ★ 第 506 轮：呈现性能段必须写清「这次快照是哪来的」。
    #   起因：F0 里 2× 端到端还写着 0.42 ms，而实测已经 0.556 —— 表头写「R363 后实测」，
    #   数字却没跟着跑。性能表一旦没有日期/命令/原始文件，就会变成「看着有实测、其实早过期」。
    perf_bad = []
    try:
        _cp = open(os.path.join(REPO, "docs", "COMPAT.md"), encoding="utf-8").read()
        _sec = re.search(r"##\s*F\.\s*呈现性能.*?(?=\n##\s|\Z)", _cp, re.S)
        _body = _sec.group(0) if _sec else ""
        if not _body:
            perf_bad.append("没有 F. 呈现性能段")
        else:
            if "--perf-bench" not in _body:
                perf_bad.append("没写测量命令 --perf-bench")
            if "perf.json" not in _body:
                perf_bad.append("没指明原始数据 build/perf.json")
            if u"快照" not in _body:
                perf_bad.append("没写清这是「快照」（谁的、哪一次）")
            if not re.search(r"R\d{3}\s*快照", _body):
                perf_bad.append("快照没有轮次标记（R### 快照）")
    except Exception as _e:
        perf_bad.append("读不到 COMPAT（%s）" % _e)

    # ★ 第 497 轮：USER_GUIDE 必须教用户**自己校验包**。
    #   判据：出现 `--verify-package`、`MANIFEST.txt`、`sha256` 三样 ——
    #   少任意一个，那一节就会退化成"有问题来找我"的空话，用户手里仍然没有尺子。
    ug_bad = []
    try:
        _ug = open(os.path.join(REPO, "docs", "USER_GUIDE.md"), encoding="utf-8").read()
        for _kw, _why in (("--verify-package", "没写校验命令"),
                          ("MANIFEST.txt", "没提清单文件"),
                          ("sha256", "没解释哈希的用处")):
            if _kw not in _ug:
                ug_bad.append(_why)
    except Exception as _e:
        ug_bad.append("读不到 USER_GUIDE（%s）" % _e)

    # ★ 第 494 轮：COMPAT 里提到的**闸门名**必须真的存在（阶段末重测时发现这条没人管）。
    #   判据：反引号里、含连字符或以常见闸门后缀结尾的 token，必须在 docs/GATES.md 的清单里。
    #   为什么值得查：兼容矩阵的每一项都靠"闸门名"当证据，名字写错就等于**证据链断了**，
    #   而 docs-check 原来的死链检查只查 `.md` 链接，查不出这种。
    compat_bad_gates = []
    try:
        _gp = os.path.join(REPO, "docs", "GATES.md")
        if os.path.exists(_gp):
            _gtxt = open(_gp, encoding="utf-8").read()
            _gnames = set(re.findall(r"^\|\s*`?([a-z0-9][a-z0-9-]+)`?\s*\|", _gtxt, re.M))
            _ctxt = open(os.path.join(REPO, "docs", "COMPAT.md"), encoding="utf-8").read()
            _toks = set(re.findall(r"`([a-z][a-z0-9-]{2,})`", _ctxt))
            for _t in _toks:
                if ("-" in _t or _t.endswith(("exam", "render", "guard", "check", "gate"))) and _t not in _gnames:
                    compat_bad_gates.append(_t)
    except Exception as _e:
        compat_bad_gates.append("检查失败: %s" % _e)

    # ★ 第 386 轮：docs/README.md 是索引页，**SUMMARY_*.md 与 RELEASE_*.md 必须都列进去**。
    #   为什么要查：R321–R385 的总结写完如果没进索引，等于没人找得到；
    #   而索引页最容易在"又写了一份新文档"时忘记更新（R314 的死链检查只查链接能不能打开，
    #   查不出"文档存在但没被索引"）。
    index_missing = []
    idx_path = os.path.join(REPO, "docs", "README.md")
    if os.path.exists(idx_path):
        idx_text = open(idx_path, encoding="utf-8").read()
        for name in sorted(os.listdir(os.path.join(REPO, "docs"))):
            if not name.endswith(".md"):
                continue
            if not (name.startswith("SUMMARY_") or name.startswith("RELEASE_")):
                continue
            # 必须是**链接**（`](NAME)`），光出现文件名不算——否则"提了一嘴"就能过
            if ("](%s)" % name) not in idx_text:
                index_missing.append(name)

    # ★ 第 364 轮：功能表可用率必须能被重算，且与文档里那张表一致
    feat = features_stat()
    feat_claim = features_claimed()
    feat_ok = (feat_claim is not None and
               feat_claim["tot"] == feat["tot"] and feat_claim["ok"] == feat["ok"] and
               feat_claim["part"] == feat["part"] and feat_claim["miss"] == feat["miss"] and
               abs(feat_claim["rate"] - feat["rate"]) < 0.05)
    # 编号不许重复（R364 之前 89/90 两行被挤成一行，重数时才发现）
    feat_dup_ids = len(feat["ids"]) - len(set(feat["ids"]))

    # ★ 第 374 轮：内测说明里手写的可用率必须等于机器重算值（BETA_NOTES 是给用户看的那份）
    beta_path = os.path.join(REPO, "docs", "BETA_NOTES.md")
    beta_rate_ok = True
    if os.path.exists(beta_path):
        btext = open(beta_path, encoding="utf-8").read()
        beta_rate_ok = (("%.1f%%" % feat["rate"]) in btext)

    print("文档参数校验：文档 %d 份，已知参数 %d 个，缺失 %d 个，FAQ %d 条，兼容矩阵 %d 行，死链 %d 条，"
          "闸门清单 %d 行（缺用途 %d，最新=%s），缺口清单 %d 核（过少 %d，最新=%s），"
          "状态板 %d 行（重复标题 %d，检查表缺项 %d，回归项数一致=%s），校验小节=%s，性能快照=%s，字段约定=%s，踩坑清单=%s，参数数一致=%s，功能表 %d 项（OK %d / 部分 %d / 缺 %d，可用率 %.1f%%，一致=%s），"
          "未实测项 %d 项（缺补测步骤 %d，缺原因 %d），FAQ 交叉引用悬空 %d 处，索引漏项 %d"
          % (len(doc_flags), len(known), len(missing), faq_n, compat_rows, len(broken_links),
             gate_rows, gate_no_purpose,
             "是" if gates_fresh in (True, None) else "否", gap_cores, gap_short,
             "是" if gaps_fresh in (True, None) else "否",
             state_lines, len(state_dups), len(state_missing),
             "是" if not state_cnt_bad else "否",
             "是" if not ug_bad else "否",
             "是" if not perf_bad else "否",
             "是" if not json_bad else "否",
             "是" if not pit_bad else "否",
             "是" if not compat_param_bad else "否",
             feat["tot"], feat["ok"], feat["part"], feat["miss"], feat["rate"],
             "是" if feat_ok else "否", ut_rows, ut_nostep, ut_nowhy, faq_bad_ref, len(index_missing)))
    if compat_bad_gates:
        for _t in compat_bad_gates:
            print("  COMPAT 提到的闸门不存在: %s" % _t)
        missing.append(("docs/COMPAT.md", "%d 处闸门名对不上" % len(compat_bad_gates)))
    if state_next_bad or state_open_bad:
        for _b in state_next_bad:
            print("  状态板「后续」段问题: %s" % _b)
        for _b in state_open_bad:
            print("  状态板「未决」条目无法验证: %s" % _b)
        missing.append(("docs/STATE.md", "后续/未决 段 %d 处问题" % (len(state_next_bad) + len(state_open_bad))))
    if state_missing:
        for _kw in state_missing:
            print("  状态板收尾检查表缺关键词: %s" % _kw)
        missing.append(("docs/STATE.md", "收尾检查表缺 %d 项" % len(state_missing)))
    if compat_param_bad:
        print("  兼容矩阵里的参数个数与实测不一致：写的是 %s，实测 %d 个"
              % ("、".join(str(x) for x in compat_param_bad), len(known)))
        missing.append(("docs/COMPAT.md", "参数个数过期"))
    if pit_bad:
        for _b in pit_bad:
            print("  DEV_GUIDE 的踩坑清单缺东西: %s" % _b)
        missing.append(("docs/DEV_GUIDE.md", "踩坑清单缺 %d 样" % len(pit_bad)))
    if json_bad:
        for _b in json_bad:
            print("  DEV_GUIDE 的 JSON 字段约定缺东西: %s" % _b)
        missing.append(("docs/DEV_GUIDE.md", "JSON 字段约定缺 %d 样" % len(json_bad)))
    if perf_bad:
        for _b in perf_bad:
            print("  COMPAT 的性能段缺东西: %s" % _b)
        missing.append(("docs/COMPAT.md", "性能快照缺 %d 样" % len(perf_bad)))
    if ug_bad:
        for _b in ug_bad:
            print("  USER_GUIDE 的「收到包先校验」缺东西: %s" % _b)
        missing.append(("docs/USER_GUIDE.md", "校验小节缺 %d 样" % len(ug_bad)))
    if state_cnt_bad == [0]:
        print("  状态板没写全量回归总项数（要写成「N 项 0 失败」才能被机检对上）")
        missing.append(("docs/STATE.md", "缺回归总项数"))
    elif state_cnt_bad:
        print("  状态板里「N 项 0 失败」不一致：%s（当前事实只能有一个总数，陈旧的那处要改）"
              % "、".join("%d 项×%d" % (n, state_cnts[n]) for n in state_cnt_bad))
        missing.append(("docs/STATE.md", "回归项数不一致（%d 种数字）" % len(state_cnt_bad)))
    if feat_claim is None:
        print("  功能表缺少「当前统计」表（总项/OK/部分/缺/可用率 五行）")
        missing.append(("docs/FEATURES.md", "缺统计表"))
    elif not feat_ok:
        print("  功能表统计与表格不一致：文档写 %s，重算得 总项%d OK%d 部分%d 缺%d 可用率%.1f%%"
              "（跑 python tools/check_docs.py --write-features）"
              % (feat_claim, feat["tot"], feat["ok"], feat["part"], feat["miss"], feat["rate"]))
        missing.append(("docs/FEATURES.md", "统计与表格不一致"))
    if feat_dup_ids > 0:
        print("  功能表有 %d 个重复编号" % feat_dup_ids)
        missing.append(("docs/FEATURES.md", "重复编号 %d 个" % feat_dup_ids))
    if not beta_rate_ok:
        print("  BETA_NOTES 的可用率与机器重算值不一致（应为 %.1f%%）" % feat["rate"])
        missing.append(("docs/BETA_NOTES.md", "可用率过期"))
    if gates_fresh is False:
        print("  闸门清单已过期：先跑 python tools/check_docs.py --write-gates")
        missing.append(("docs/GATES.md", "与台账不一致（跑 --write-gates）"))
    if gaps_fresh is False:
        print("  缺口清单已过期：先跑 python tools/check_docs.py --write-coregaps")
        missing.append(("docs/CORE_GAPS.md", "与 --*-status 输出不一致（跑 --write-coregaps）"))
    if state_lines > STATE_MAX_LINES:
        print("  状态板过长：%d 行 > %d 行（改写「当前」段，不要往上追加）" % (state_lines, STATE_MAX_LINES))
        missing.append(("docs/STATE.md", "行数> %d" % STATE_MAX_LINES))
    for h in state_dups:
        print("  状态板标题重复：「%s」" % h)
        missing.append(("docs/STATE.md", "重复标题 %s" % h))
    if faq_n < FAQ_MIN:
        print("  FAQ 条目不足：%d < %d" % (faq_n, FAQ_MIN))
        missing.append(("docs/FAQ.md", "FAQ条目< %d" % FAQ_MIN))
    if faq_bad_ref > 0:
        print("  有 %d 处「FAQ Qn」引用了不存在的条目" % faq_bad_ref)
        missing.append(("docs/FAQ.md", "悬空引用 %d 处" % faq_bad_ref))
    for name in index_missing:
        print("  索引漏项：docs/%s 没有出现在 docs/README.md" % name)
        missing.append(("docs/README.md", "索引漏 %s" % name))
    if compat_rows < COMPAT_MIN_ROWS:
        print("  兼容矩阵结论不足：%d < %d" % (compat_rows, COMPAT_MIN_ROWS))
        missing.append(("docs/COMPAT.md", "结论行< %d" % COMPAT_MIN_ROWS))
    if gap_cores < 5:
        print("  已知缺口清单核数不足：%d < 5（跑 python tools/check_docs.py --write-coregaps）" % gap_cores)
        missing.append(("docs/CORE_GAPS.md", "核数< 5"))
    if gap_short > 0:
        print("  有 %d 个核的缺口少于 2 条" % gap_short)
        missing.append(("docs/CORE_GAPS.md", "缺口过少 %d 核" % gap_short))
    if gate_rows < 50:
        print("  闸门清单行数不足：%d < 50（先跑 python tools/check_docs.py --write-gates）" % gate_rows)
        missing.append(("docs/GATES.md", "行数< 50"))
    if gate_no_purpose > 0:
        print("  闸门清单有 %d 行没写用途" % gate_no_purpose)
        missing.append(("docs/GATES.md", "缺用途 %d 行" % gate_no_purpose))
    for bl in broken_links:
        print("  死链: %s" % bl)
        missing.append(("docs 链接", bl))
    if not compat_has_unknown:
        print("  兼容矩阵缺少「未实测项」小节")
        missing.append(("docs/COMPAT.md", "未实测项小节"))
    if ut_rows < 8:
        print("  未实测项表少于 8 行（现有 %d 行）" % ut_rows)
        missing.append(("docs/COMPAT.md", "未实测项< 8 行"))
    if ut_nostep > 0:
        print("  有 %d 行没写「怎么补测」" % ut_nostep)
        missing.append(("docs/COMPAT.md", "缺补测步骤 %d 行" % ut_nostep))
    if ut_nowhy > 0:
        print("  有 %d 行没写「为什么本机测不了」" % ut_nowhy)
        missing.append(("docs/COMPAT.md", "缺原因 %d 行" % ut_nowhy))
    for d, f in missing:
        print("  缺: %-28s （出现在 %s）" % (f, d))
    return 0 if not missing else 2


if __name__ == "__main__":
    sys.exit(main())
