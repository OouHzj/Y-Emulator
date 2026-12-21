# -*- coding: utf-8 -*-
r"""「踩坑清单」机检的负向自测（R547 起随仓库保留）。

用法：python tools/selftest/pitfall_negative.py

判据来自 tools/check_docs.py：DEV_GUIDE §3.8 必须含 printf / 格式串 / 临时目录 / CRLF 四个关键词。
逐个拿掉都必须让 docs-check 报「踩坑清单缺」，最后逐字节还原并复跑。
"""
import contextlib
import importlib.util
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DG = os.path.join(REPO, "docs", "DEV_GUIDE.md")


def load_mod():
    spec = importlib.util.spec_from_file_location("hmds_check_docs_pit",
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
    orig = io.open(DG, encoding="utf-8", newline="").read()
    fails = []
    try:
        mod = load_mod()
        rc, out = run(mod)
        ok = (rc == 0 and u"踩坑清单=是" in out)
        print("  %-4s 基线 exit=%d 含「踩坑清单=是」" % ("OK" if ok else "BAD", rc))
        if not ok:
            fails.append("基线")

        for kw, why in ((u"CRLF", u"CRLF 锚点"), (u"临时目录", u"临时目录寿命"),
                        (u"格式串", u"格式串规矩")):
            assert kw in orig, kw
            s = orig.replace(kw, u"X_" + kw[:2])
            io.open(DG, "w", encoding="utf-8", newline="").write(s)
            rc, out = run(mod)
            ok = (rc == 2 and u"踩坑清单缺" in out)
            print("  %-4s 拿掉%s exit=%d 报「踩坑清单缺」" % ("OK" if ok else "BAD", why, rc))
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
    print("结论：%s" % (u"四个关键词缺一个都红" if not fails else u"有问题 %s" % fails))
    return 0 if not fails else 2


if __name__ == "__main__":
    sys.exit(main())
