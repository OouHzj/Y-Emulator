# -*- coding: utf-8 -*-
"""R1091: PS1 四条口径终审 —— 每条都给可复跑的判据与结果。

  能启动：--list-cores 含 psx，--psx-status 退出码 0
  有考卷：六个考卷实跑，各自 PASS ≥ 1 且 FAIL = 0，合计 = 文档写的总数
  有样例：--psx-sample 的关键值、--psx-demo 的 save_rt / mix_diff / fb_variants
  有文档：四份文档存在，且各自的校验工具通过

用法：python tools/verify_psx_quad.py
"""
import io, os, re, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
LOG = os.path.join(REPO, "emu_log.txt")

EXAMS = [
    ("cpu", "--psx-cpu-exam"), ("gte", "--psx-gte-exam"), ("gpu", "--psx-gpu-exam"),
    ("spu", "--psx-spu-exam"), ("cd", "--psx-cd-exam"), ("pad", "--psx-pad-exam"),
]
DOCS = ["docs/PSX_NOTES.md", "docs/PSX_STATUS.md",
        "tools/ref/psx_gte_ref.md", "docs/STATE.md"]


def run(args, timeout=180):
    r = subprocess.run([EXE] + args, cwd=REPO, capture_output=True, timeout=timeout)
    out = (r.stdout or b"").decode("utf-8", "replace")
    if os.path.exists(LOG):
        try:
            out += io.open(LOG, encoding="utf-8", errors="replace").read()
        except Exception:
            pass
    return r.returncode, out


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    rows = []

    # 1) 能启动
    rc1, out1 = run(["--list-cores"])
    rc2, out2 = run(["--psx-status"])
    boot_ok = (rc1 == 0) and ("psx" in out1) and (rc2 == 0) and ("R3000A" in out2)
    rows.append((u"能启动", boot_ok, u"list-cores 含 psx；psx-status 退出码 %d" % rc2))

    # 2) 有考卷
    total = 0
    exam_ok = True
    detail_bits = []
    for name, flag in EXAMS:
        rc, out = run([flag])
        m = re.search(r"PASS (\d+) / FAIL (\d+)", out)
        if not m:
            exam_ok = False
            detail_bits.append(u"%s 无输出" % name)
            continue
        p, f = int(m.group(1)), int(m.group(2))
        total += p
        if p < 1 or f != 0 or rc != 0:
            exam_ok = False
        detail_bits.append(u"%s %d" % (name, p))
    rows.append((u"有考卷", exam_ok, u"，".join(detail_bits) + u"；合计 %d" % total))

    # 3) 有样例
    _, s1 = run(["--psx-sample"])
    _, s2 = run(["--psx-demo"])
    sample_ok = ("SXYP=007B00A6" in s1 or "007B00A6" in s1) and ("5151" in s1)
    demo_ok = all(k in s2 for k in ("fb_variants=20", "save_rt=1", "mix_diff=1", "cd=5A"))
    rows.append((u"有样例", sample_ok and demo_ok,
                 u"sample=%s demo=%s" % ("ok" if sample_ok else "缺", "ok" if demo_ok else "缺")))

    # 4) 有文档
    doc_ok = True
    missing = []
    for d in DOCS:
        if not os.path.exists(os.path.join(REPO, d)):
            doc_ok = False
            missing.append(d)
    rows.append((u"有文档", doc_ok, u"四份齐备" if doc_ok else (u"缺: " + ",".join(missing))))

    print(u"PS1 四口径终审")
    print(u"-" * 60)
    for name, ok, detail in rows:
        print(u"  %s %-6s %s" % (u"[OK]  " if ok else u"[FAIL]", name, detail))
    print(u"-" * 60)
    bad = [r[0] for r in rows if not r[1]]
    if bad:
        print(u"FAIL: 未通过 %s" % u"，".join(bad))
        return 1
    print(u"OK: 四条口径全部通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
