# -*- coding: utf-8 -*-
r"""性能快照段的负向自测（R506 起随仓库保留）。

用法：python tools/selftest/perf_snapshot_negative.py

判据来自 `tools/check_docs.py`：`COMPAT.md` 的「F. 呈现性能」段必须同时出现
`--perf-bench`（测量命令）、`build/perf.json`（原始数据）、`快照` 与 `R### 快照`（谁的、哪一次）。
本脚本**只在 F 段内部**逐个拿掉，确认每次都红，最后逐字节还原。

（第一版在整篇文档里替换，结果命中的是别处的同名串，F 段没被改动 → 假绿。教训同上：
负向测试的替换必须限定在被测的那一段里。）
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
    spec = importlib.util.spec_from_file_location("hmds_check_docs_perf",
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
    m = re.search(r"##\s*F\.\s*呈现性能.*?(?=\n##\s|\Z)", orig, re.S)
    assert m, u"找不到 F. 呈现性能段"
    sec = m.group(0)
    fails = []

    def swap_in_section(kw, repl):
        """只替换 F 段里的 kw，返回整篇新文本。"""
        assert kw in sec, kw
        new_sec = sec.replace(kw, repl)
        assert new_sec != sec
        return orig[:m.start()] + new_sec + orig[m.end():]

    try:
        mod = load_mod()
        rc, out = run(mod)
        ok = (rc == 0 and u"性能快照=是" in out)
        print("  %-4s 基线 exit=%d 含「性能快照=是」" % ("OK" if ok else "BAD", rc))
        if not ok:
            fails.append("基线")

        for kw, repl, why in ((u"--perf-bench", u"X", u"测量命令"),
                              (u"build/perf.json", u"X", u"原始数据"),
                              (u"R505 快照", u"X", u"轮次标记")):
            s = swap_in_section(kw, repl)
            io.open(CP, "w", encoding="utf-8", newline="").write(s)
            rc, out = run(mod)
            ok = (rc == 2 and u"性能快照缺" in out)
            print("  %-4s 去掉%s exit=%d 报「性能快照缺」" % ("OK" if ok else "BAD", why, rc))
            if not ok:
                fails.append(why)
            io.open(CP, "w", encoding="utf-8", newline="").write(orig)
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
    print("结论：%s" % (u"性能段四样缺一都红" if not fails else u"有问题 %s" % fails))
    return 0 if not fails else 2


if __name__ == "__main__":
    sys.exit(main())
