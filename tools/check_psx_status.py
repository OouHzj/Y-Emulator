# -*- coding: utf-8 -*-
"""R1061: PSX_STATUS.md 的数字必须与考卷实跑结果一致。

校验：
  1) 文档里 "cpu N / gte N / gpu N / spu N / cd N / pad N" 六个数，
     逐个与该考卷实跑的 PASS 数比对；
  2) 文档里 "**M 条**" 的总数必须等于六者之和；
  3) 文档里引用的 T 编号不得超过该考卷实跑条数（防止引用不存在的断言）。
用法：python tools/check_psx_status.py [--exe build/hmds.exe]
"""
import io, os, re, subprocess, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "PSX_STATUS.md")
EXE = os.path.join(REPO, "build", "hmds.exe")

EXAMS = [
    ("cpu", "--psx-cpu-exam"),
    ("gte", "--psx-gte-exam"),
    ("gpu", "--psx-gpu-exam"),
    ("spu", "--psx-spu-exam"),
    ("cd", "--psx-cd-exam"),
    ("pad", "--psx-pad-exam"),
]


def run_exam(flag):
    """跑一个考卷，返回 (PASS 数, 出现过的最大 T 编号)。"""
    r = subprocess.run([EXE, flag], cwd=REPO, capture_output=True, timeout=180)
    text = (r.stdout or b"").decode("utf-8", "replace")
    # 考卷把日志写进 emu_log.txt，stdout 可能为空
    logp = os.path.join(REPO, "emu_log.txt")
    if os.path.exists(logp):
        text += io.open(logp, encoding="utf-8", errors="replace").read()
    m = re.search(r"PASS (\d+) / FAIL (\d+)", text)
    passed = int(m.group(1)) if m else -1
    tmax = 0
    for t in re.findall(r"\bT(\d+)\b", text):
        tmax = max(tmax, int(t))
    return passed, tmax, r.returncode


def main():
    if not os.path.exists(DOC):
        print("FAIL: 缺少 docs/PSX_STATUS.md")
        return 2
    text = io.open(DOC, encoding="utf-8").read()
    problems = []

    m = re.search(r"cpu (\d+) / gte (\d+) / gpu (\d+) / spu (\d+) / cd (\d+) / pad (\d+)", text)
    if not m:
        print("FAIL: 文档里找不到 'cpu N / gte N / ...' 这一行")
        return 2
    claimed = {
        "cpu": int(m.group(1)), "gte": int(m.group(2)), "gpu": int(m.group(3)),
        "spu": int(m.group(4)), "cd": int(m.group(5)), "pad": int(m.group(6)),
    }

    m2 = re.search(r"\*\*(\d+) 条\*\*", text)
    total_claimed = int(m2.group(1)) if m2 else -1

    actual = {}
    for name, flag in EXAMS:
        passed, tmax, rc = run_exam(flag)
        actual[name] = (passed, tmax)
        if passed < 0:
            problems.append(u"%s 考卷没打印 PASS 计数（exit=%d）" % (name, rc))
        elif passed != claimed[name]:
            problems.append(u"%s: 文档写 %d，实跑 %d" % (name, claimed[name], passed))

    s = sum(v[0] for v in actual.values() if v[0] > 0)
    if total_claimed != s:
        problems.append(u"总数: 文档写 %d，实跑合计 %d" % (total_claimed, s))

    # 引用的 T 编号不得超过该考卷实际条数
    for name, _ in EXAMS:
        for m3 in re.finditer(r"T(\d+)(?:–|-T?(\d+))?", text):
            pass  # 逐行判断在下面做，这里只做骨架

    for line in text.splitlines():
        if not line.startswith("|"):
            continue
        for name, _ in EXAMS:
            if ("--psx-%s-exam" % name) in line or ("%s T" % name) in line:
                for mm in re.finditer(r"T(\d+)(?:\s*[–-]\s*T?(\d+))?", line):
                    hi = int(mm.group(2) or mm.group(1))
                    if actual[name][0] > 0 and hi > actual[name][0]:
                        problems.append(u"%s 考卷只有 %d 条，但引用了 T%d" % (name, actual[name][0], hi))

    # R1062: --psx-status 命令里的计数表也必须与实跑一致
    try:
        _rs = subprocess.run([EXE, "--psx-status"], cwd=REPO, capture_output=True, timeout=120)
        _ts = (_rs.stdout or b"").decode("utf-8", "replace")
        _ms = re.search(r"cpu (\d+) / gte (\d+) / gpu (\d+) / spu (\d+) / cd (\d+) / pad (\d+)", _ts)
        if not _ms:
            problems.append(u"--psx-status 输出里找不到考卷计数行")
        else:
            _cmd = [int(_ms.group(i)) for i in range(1, 7)]
            for _i, (_n, _f) in enumerate(EXAMS):
                if actual[_n][0] > 0 and _cmd[_i] != actual[_n][0]:
                    problems.append(u"--psx-status 写 %s %d，实跑 %d" % (_n, _cmd[_i], actual[_n][0]))
    except Exception as _e:
        problems.append(u"--psx-status 调用失败: %s" % _e)

    # R1089: 「GTE 覆盖对照」必须覆盖 psx_gte.h 里的每个命令方法
    try:
        hdr = io.open(os.path.join(REPO, "src", "core", "psx_gte.h"), encoding="utf-8").read()
        methods = re.findall(r"void\s+([A-Z][A-Za-z0-9]+)\s*\(", hdr)
        wanted_m = [m for m in set(methods)
                    if m in ("Rtps", "RtptMatrix", "Nclip", "Avsz3", "Avsz4", "Sqr",
                             "Mvmva", "Gpf", "Gpl", "Op", "Proj")]
        if u"GTE 覆盖对照" not in text:
            problems.append(u"缺少「GTE 覆盖对照」一节")
        else:
            seg = text.split(u"GTE 覆盖对照", 1)[1]
            for m in sorted(wanted_m):
                if ("`%s" % m) not in seg:
                    problems.append(u"GTE 覆盖对照里没有登记 %s" % m)
    except Exception as _e3:
        problems.append(u"GTE 覆盖对照检查失败: %s" % _e3)

    # R1084: 「验证方法总览」必须存在，且点名四个工具
    if u"验证方法总览" not in text:
        problems.append(u"缺少「验证方法总览」一节")
    else:
        for _tool in ("check_psx_status.py", "check_status_rows.py",
                      "check_notes_tags.py", "check_gte_ref.py", "sync_counts.py"):
            if _tool not in text:
                problems.append(u"验证方法总览里没有点名 %s" % _tool)

    print(u"PSX_STATUS 复核：%s" % u"，".join(
        u"%s %d" % (n, actual[n][0]) for n, _ in EXAMS))
    print(u"文档总数 %d，实跑合计 %d" % (total_claimed, s))
    if problems:
        for p in problems:
            print(u"FAIL: " + p)
        return 1
    print(u"OK: 六项计数、总数与 T 编号引用全部与实跑一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
