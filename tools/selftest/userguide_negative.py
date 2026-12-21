# -*- coding: utf-8 -*-
r"""USER_GUIDE「收到包先校验」三要素的负向自测（R497 起随仓库保留）。

用法：python tools/selftest/userguide_negative.py

判据来自 `tools/check_docs.py`：USER_GUIDE 里必须同时出现
`--verify-package` / `MANIFEST.txt` / `sha256` —— 少一个，那一节就退化成"有问题来找我"的空话。
本脚本逐个拿掉，确认 docs-check 每次都红（exit 2），最后逐字节还原并复跑。
"""
import contextlib
import importlib.util
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UG = os.path.join(REPO, "docs", "USER_GUIDE.md")


def load_mod():
    spec = importlib.util.spec_from_file_location("hmds_check_docs_ug",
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
    orig = io.open(UG, encoding="utf-8", newline="").read()
    fails = []
    try:
        mod = load_mod()
        rc, out = run(mod)
        ok = (rc == 0 and u"校验小节=是" in out)
        print("  %-4s 基线 exit=%d 含「校验小节=是」" % ("OK" if ok else "BAD", rc))
        if not ok:
            fails.append("基线")

        for kw, why in ((u"--verify-package", u"校验命令"),
                        (u"MANIFEST.txt", u"清单文件"),
                        (u"sha256", u"哈希解释")):
            s = orig.replace(kw, u"（删掉）")
            assert s != orig, kw
            io.open(UG, "w", encoding="utf-8", newline="").write(s)
            rc, out = run(mod)
            ok = (rc == 2 and u"校验小节缺" in out)
            print("  %-4s 去掉%s exit=%d 报「校验小节缺」" % ("OK" if ok else "BAD", why, rc))
            if not ok:
                fails.append(why)
            io.open(UG, "w", encoding="utf-8", newline="").write(orig)
    finally:
        io.open(UG, "w", encoding="utf-8", newline="").write(orig)

    same = io.open(UG, encoding="utf-8", newline="").read() == orig
    print("  还原字节一致：%s" % ("是" if same else "否"))
    if not same:
        fails.append("还原")
    rc, out = run(load_mod())
    ok = (rc == 0 and u"校验小节=是" in out)
    print("  %-4s 还原后复跑 exit=%d" % ("OK" if ok else "BAD", rc))
    if not ok:
        fails.append("复跑")
    print("结论：%s" % (u"三要素缺任意一个都红" if not fails else u"有问题 %s" % fails))
    return 0 if not fails else 2


if __name__ == "__main__":
    sys.exit(main())
