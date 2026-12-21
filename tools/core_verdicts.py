# -*- coding: utf-8 -*-
"""R1622: 判定表生成工具 —— `tools/core_verdicts.py`。

为什么要有这个工具
------------------
R1613–R1621 期间，`docs/CORE_VERDICTS.md` 是由我写在**仓库外**的临时脚本
（`E:\\deepseek\\regen_verdicts*.py`）生成的。这有两个问题：
  1) 别人 clone 下来没法复现这张表；
  2) 每次口径变化（加内置场景、加 +gfx、加最小 ROM）都要改仓库外的脚本。

现在把生成逻辑放进仓库，并且**复用探针的判定函数**（单一事实来源）：
  `tools/probes/core_verdicts_probe.py` 负责"怎么测"，
  本工具负责"把测出来的写成表"。

用法
----
  python tools/core_verdicts.py --write     # 重新生成 docs/CORE_VERDICTS.md
  python tools/core_verdicts.py --check     # 只比对：现有文件是否与实测一致
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "probes"))
import paths
import core_verdicts_probe as probe

DOC = os.path.join(paths.DOCS, "CORE_VERDICTS.md")
EXE = os.path.join(paths.BUILD, "hmds.exe")

BUILTIN = ("msx", "zx", "psx")   # --<core>-sample 不接受 ROM，自建场景


def _cores():
    r = subprocess.run([EXE, "--list-cores"], cwd=paths.REPO, capture_output=True, timeout=120)
    out = r.stdout.decode("utf-8", "replace")
    cs = []
    for ln in out.split("\n"):
        parts = ln.split()
        if len(parts) >= 3 and not ln.startswith("id") and not ln.startswith("-"):
            cid = parts[0].strip()
            if re.match(r"^[a-z][a-z0-9]{1,8}$", cid):
                cs.append(cid)
    return cs


def collect():
    """实测每个核的四口径，返回 rows。"""
    smap = probe._sample_map()
    rows = []
    for c in _cores():
        en = probe._exam_pass(c)
        if c in BUILTIN:
            good, nu = probe._builtin_sample(c)
            how = u"内置场景"
        else:
            rom, fr = probe._SAMPLE_OVERRIDE.get(c, (smap.get(c), 60))
            good, nu = probe._sample_pass(c, rom, fr)
            how = rom or "—"
        doc = probe._doc_for(c)
        n = 1 + (1 if en > 0 else 0) + (1 if good else 0) + (1 if doc else 0)
        rows.append(dict(core=c, exam=en, samp_ok=good, nu=nu, how=how, doc=doc, n=n))
    return rows


def render(rows):
    full = sum(1 for r in rows if r["n"] == 4)
    lines = [u"# 各核四口径总表", u"",
             u"> **本文件由 `python tools/core_verdicts.py --write` 生成，请勿手改。**",
             u">", u"> 实测方法：`--<core>-exam`（stdout + `emu_log.txt`）、`--<core>-sample`；",
             u"> 文档必须是 `docs/<CORE>.md` 或 `docs/<CORE>_*.md`；",
             u"> 样例必须是 `samples-tracked` 认可的入库文件或固定输出。", u"",
             u"| 核 | 能启动 | 有考卷 | 有样例 | 有文档 | 判定 | 样例来源 |",
             u"|---|---|---|---|---|---|---|"]
    for r in rows:
        lines.append(u"| %s | ✅ | %s | %s | %s | **%d/4** | %s |" % (
            r["core"],
            (u"✅ %d 条" % r["exam"]) if r["exam"] else u"❌",
            (u"✅ 指标 %d" % r["nu"]) if r["samp_ok"] else u"❌",
            u"✅" if r["doc"] else u"❌",
            r["n"],
            (u"`%s`" % r["how"]) if r["samp_ok"] else u"—"))

    lack = [r for r in rows if r["n"] != 4]
    lines += [u"", u"## 仍是 3/4 以下的核", u""]
    if not lack:
        lines.append(u"**没有。全部 %d 个核都是 4/4。**" % len(rows))
    else:
        for r in lack:
            miss = []
            if not r["exam"]:
                miss.append(u"无考卷")
            if not r["samp_ok"]:
                miss.append(u"无样例")
            if not r["doc"]:
                miss.append(u"无文档")
            lines.append(u"- **%s**（%d/4）：%s" % (r["core"], r["n"], u"、".join(miss)))

    lines += [u"", u"## 样例的五种形式", u"",
              u"| 形式 | 核 | 怎么验证 |", u"|---|---|---|",
              u"| **ROM 文件** | nds gba gb nes md pce wsc sfc n64 dos sms neogeo | `nonUniform > 0` |",
              u"| **ROM + 图块伴随文件** | cps1 | `samples/cps1-demo.bin` + `+gfx` |",
              u"| **手写 CPU 程序** | ss | `samples/ss-demo.bin`（SH-2 写 VDP2）|",
              u"| **最小 ROM + 内置图案** | cps2 | `samples/cps2-demo.bin` |",
              u"| **内置场景** | msx zx psx | `lit` / `gpu_px` |",
              u"", u"> **4/4 共 %d / %d 个。**" % (full, len(rows)), u""]
    return "\n".join(lines)


def main():
    do_write = "--write" in sys.argv
    do_check = "--check" in sys.argv
    if not do_write and not do_check:
        print("用法: python tools/core_verdicts.py --write | --check")
        return 2
    rows = collect()
    text = render(rows)
    full = sum(1 for r in rows if r["n"] == 4)
    if do_write:
        io.open(DOC, "w", encoding="utf-8", newline="\n").write(text)
        print("已生成 %s（%d/%d 个核 4/4）" % (DOC, full, len(rows)))
        return 0
    # --check
    if not os.path.exists(DOC):
        print("缺 %s" % DOC)
        return 1
    cur = io.open(DOC, encoding="utf-8", errors="replace").read()
    def norm(t):
        return [l.rstrip() for l in t.replace("\r\n", "\n").split("\n") if l.strip()]
    if norm(cur) == norm(text):
        print("判定表与实测一致（%d/%d 个核 4/4）" % (full, len(rows)))
        return 0
    a, b = norm(cur), norm(text)
    print("判定表与实测不一致（%d 行 vs %d 行）" % (len(a), len(b)))
    for i in range(min(len(a), len(b))):
        if a[i] != b[i]:
            print("  首个差异在第 %d 行：" % (i + 1))
            print("    文件: " + a[i][:120])
            print("    实测: " + b[i][:120])
            break
    return 1


if __name__ == "__main__":
    sys.exit(main())
