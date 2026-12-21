# -*- coding: utf-8 -*-
# -*- coding: utf-8 -*-
r"""JSON 字段约定的负向自测（R521 起随仓库保留）。

用法：python tools/selftest/jsonfield_negative.py

判据来自 tools/check_docs.py：DEV_GUIDE 必须有「JSON 字段约定」小节，且含
programVersion / manifestVersion / problemKinds / verdict 四个名字。
把其中一个改坏，docs-check 应判红（exit 2），随后逐字节还原并复跑。"""
import contextlib
import importlib.util
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DG = os.path.join(REPO, "docs", "DEV_GUIDE.md")


def load_mod():
    spec = importlib.util.spec_from_file_location("hmds_check_docs_521",
                                                  os.path.join(REPO, "tools", "check_docs.py"))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def run(mod):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = mod.main()
    return rc, buf.getvalue()


orig = io.open(DG, encoding="utf-8", newline="").read()
fails = []
try:
    mod = load_mod()
    rc, out = run(mod)
    ok = (rc == 0 and u"字段约定=是" in out)
    print("  %-4s 基线 exit=%d 含「字段约定=是」" % ("OK" if ok else "BAD", rc))
    if not ok:
        fails.append("基线")
    # ★ 第 526 轮：必含清单扩到 6 个名字，逐个拿掉都必须红
    for kw, why in ((u"manifestVersion", u"清单版本字段"),
                    (u"stageShare", u"三段占比字段"),
                    (u"ofBudget", u"占预算字段")):
        assert kw in orig, kw
        s = orig.replace(kw, u"X_" + kw[:3])
        io.open(DG, "w", encoding="utf-8", newline="").write(s)
        rc, out = run(mod)
        ok = (rc == 2 and u"字段约定缺" in out)
        print("  %-4s 拿掉%s exit=%d 报「字段约定缺」" % ("OK" if ok else "BAD", why, rc))
        if not ok:
            fails.append(why)
        io.open(DG, "w", encoding="utf-8", newline="").write(orig)
finally:
    io.open(DG, "w", encoding="utf-8", newline="").write(orig)

same = io.open(DG, encoding="utf-8", newline="").read() == orig
print("  还原字节一致：%s" % ("是" if same else "否"))
if not same:
    fails.append("还原")
rc, out = run(load_mod())
print("  %-4s 还原后复跑 exit=%d" % ("OK" if rc == 0 else "BAD", rc))
if rc != 0:
    fails.append("复跑")
print("结论：%s" % (u"字段说明缺一项就红" if not fails else u"有问题 %s" % fails))
sys.exit(0 if not fails else 2)
