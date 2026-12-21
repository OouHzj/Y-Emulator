# -*- coding: utf-8 -*-
"""R1092: 五部件状态终审 —— --psx-status 的部件清单必须与矩阵一致。

规则：
  1) --psx-status 输出里出现的每个部件标签（CPU/GTE/GPU/SPU/CD），
     矩阵里必须有以对应前缀开头的行；
  2) 反过来，矩阵里出现的前缀，状态输出里也必须提。
"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "PSX_STATUS.md")
EXE = os.path.join(REPO, "build", "hmds.exe")

# 状态输出里的标签 → 矩阵里的行首前缀
LABEL_TO_PREFIX = {
    "CPU": u"R3000A",
    "GTE": u"GTE",
    "GPU": u"GPU",
    "SPU": u"SPU",
    "CD": u"CD",
}


def doc_path():
    for i, a in enumerate(sys.argv):
        if a == "--doc" and i + 1 < len(sys.argv):
            return sys.argv[i + 1]
    return DOC


def selftest():
    """把矩阵里 SPU 的行首改掉，必须被检出。"""
    import tempfile
    text = io.open(DOC, encoding="utf-8").read()
    bad = text.replace(u"| SPU ", u"| XSPU ")   # 全部替换，否则还有其他行匹配
    if "| SPU " in bad:
        print(u"FAIL: 篡改后仍有 SPU 行，自检无效")
        return 1
    if bad == text:
        print(u"FAIL: 找不到可篡改的 SPU 行，无法自检")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    argv = list(sys.argv)
    sys.argv = [argv[0], "--doc", tmp]
    try:
        import contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = main()
        detected = (rc != 0)
    finally:
        sys.argv = argv
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— 矩阵缺行时确实报错")
        return 0
    print(u"FAIL: 矩阵缺行却未被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    text = io.open(doc_path(), encoding="utf-8").read()
    import subprocess
    r = subprocess.run([EXE, "--psx-status"], cwd=REPO, capture_output=True, timeout=120)
    out = (r.stdout or b"").decode("utf-8", "replace")
    problems = []

    # 1) 状态里有的标签，矩阵必须有对应行
    for label, prefix in LABEL_TO_PREFIX.items():
        if re.search(r"^%s\s*:" % label, out, re.M):
            if not re.search(r"^\|\s*%s" % prefix, text, re.M):
                problems.append(u"状态输出有 %s，但矩阵没有以 %s 开头的行" % (label, prefix))
    # 2) 矩阵里有的前缀，状态必须提
    for label, prefix in LABEL_TO_PREFIX.items():
        if re.search(r"^\|\s*%s" % prefix, text, re.M):
            if not re.search(r"^%s\s*:" % label, out, re.M):
                problems.append(u"矩阵有 %s 行，但状态输出没提 %s" % (prefix, label))

    n = len(LABEL_TO_PREFIX)
    print(u"五部件终审：比对 %d 个部件，问题 %d" % (n, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 状态输出的部件清单与矩阵一致")
    return 0


if __name__ == "__main__":
    if "--selftest" in sys.argv:
        sys.exit(selftest())
    sys.exit(main())
