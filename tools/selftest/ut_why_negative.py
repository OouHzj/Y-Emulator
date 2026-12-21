# -*- coding: utf-8 -*-
r"""未实测项「为什么本机测不了」列的负向自测（R502 起随仓库保留）。

用法：python tools/selftest/ut_why_negative.py

判据来自 `tools/check_docs.py`：`COMPAT.md` 的「未实测项」表里，
第 2 列（为什么本机测不了）与第 3 列（怎么补测）都不许空。
本脚本把某一行的第 2 列改成「—」，确认 docs-check 判红，再逐字节还原。
"""
import contextlib
import importlib.util
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CP = os.path.join(REPO, "docs", "COMPAT.md")


def load_mod():
    spec = importlib.util.spec_from_file_location("hmds_check_docs_ut",
                                                  os.path.join(REPO, "tools", "check_docs.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def run(mod):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = mod.main()
    return rc, buf.getvalue()


def main():
    orig = io.open(CP, encoding="utf-8", newline="").read()
    fails = []
    try:
        mod = load_mod()
        rc, out = run(mod)
        ok = (rc == 0 and u"缺原因 0" in out)
        print("  %-4s 基线 exit=%d 含「缺原因 0」" % ("OK" if ok else "BAD", rc))
        if not ok:
            fails.append("基线")

        # 找未实测项小节里第一条数据行，把第 2 列换成「—」
        msec = re.search(r"(##\s*未实测项.*?)(?=\n##\s|\Z)", orig, re.S)
        assert msec, u"找不到未实测项小节"
        sec = msec.group(1)
        rows = [l for l in sec.splitlines() if l.strip().startswith("|")]
        assert len(rows) >= 4, rows[:3]
        target = rows[2]                       # 0=表头 1=分隔 2=第一条数据
        cells = [c.strip() for c in target.strip().strip("|").split("|")]
        assert len(cells) >= 4
        new_row = "| " + " | ".join([cells[0], u"—"] + cells[2:]) + " |"
        s = orig.replace(target, new_row, 1)
        assert s != orig
        io.open(CP, "w", encoding="utf-8", newline="").write(s)
        rc, out = run(mod)
        ok = (rc == 2 and u"缺原因 1 行" in out)
        print("  %-4s 第二列写「—」 exit=%d 报「缺原因 1 行」" % ("OK" if ok else "BAD", rc))
        if not ok:
            fails.append("缺原因")
    finally:
        io.open(CP, "w", encoding="utf-8", newline="").write(orig)

    same = io.open(CP, encoding="utf-8", newline="").read() == orig
    print("  还原字节一致：%s" % ("是" if same else "否"))
    if not same:
        fails.append("还原")
    rc, out = run(load_mod())
    print("  %-4s 还原后复跑 exit=%d" % ("OK" if rc == 0 else "BAD", rc))
    if rc != 0:
        fails.append("复跑")
    print("结论：%s" % (u"「为什么测不了」写不写会被抓" if not fails else u"有问题 %s" % fails))
    return 0 if not fails else 2


if __name__ == "__main__":
    sys.exit(main())
