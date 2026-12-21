# -*- coding: utf-8 -*-
"""R498 负向自测：把 COMPAT 的参数个数改回旧值，docs-check 必须红（这就是它当年悄悄过期的样子）。"""
import contextlib
import importlib.util
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CP = os.path.join(REPO, "docs", "COMPAT.md")


def load_mod():
    spec = importlib.util.spec_from_file_location("hmds_check_docs_498",
                                                  os.path.join(REPO, "tools", "check_docs.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def run(mod):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = mod.main()
    return rc, buf.getvalue()


orig = io.open(CP, encoding="utf-8", newline="").read()
fails = []
try:
    mod = load_mod()
    rc, out = run(mod)
    ok = (rc == 0 and u"参数数一致=是" in out)
    print("  %-4s 基线 exit=%d 含「参数数一致=是」" % ("OK" if ok else "BAD", rc))
    if not ok:
        fails.append("基线")

    assert u"236 个参数" in orig
    io.open(CP, "w", encoding="utf-8", newline="").write(orig.replace(u"236 个参数", u"229 个参数"))
    rc, out = run(mod)
    ok = (rc == 2 and u"参数个数过期" in out)
    print("  %-4s 写回 229 exit=%d 报「参数个数过期」" % ("OK" if ok else "BAD", rc))
    if not ok:
        fails.append("229")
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
print("结论：%s" % (u"过期的数字会被抓出来" if not fails else u"有问题 %s" % fails))
sys.exit(0 if not fails else 2)
