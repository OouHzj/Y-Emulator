# -*- coding: utf-8 -*-
r"""状态板「N 项」一致性检查的负向自测（R495 起随仓库保留）。

用法：python tools/selftest/statecnt_negative.py

分支 A：同一个状态板出现两种总数（真实发生过：114 与 110 并存）
分支 B：状态板根本没写总数（"N 项"一个都没有）
每次改完立刻还原原文，最后断言文件字节与备份完全一致。

为什么不 subprocess：本机 DSH 终端禁止子进程 piped stdio（CreateProcess 直接
WinError 5），所以**进程内 import** check_docs 并重定向 stdout ——
regress.py 的 docs-check 闸门也是这么调的。
"""
import contextlib
import importlib.util
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
P = os.path.join(REPO, "docs", "STATE.md")
BAK = os.path.join(REPO, "build", "state_statecnt_bak.md")


def load_mod():
    spec = importlib.util.spec_from_file_location("hmds_check_docs_neq",
                                                  os.path.join(REPO, "tools", "check_docs.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def run(mod):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        rc = mod.main()
    return rc, buf.getvalue()


def check(tag, rc, out, want_rc, want_txt, fails):
    got = want_txt in out
    ok = (rc == want_rc) and got
    print("  %-4s %-22s exit=%d 期望 %d  %s"
          % ("OK" if ok else "BAD", tag, rc, want_rc,
             ("含「%s」" % want_txt) if got else ("缺「%s」 实际: %s" % (want_txt, out.strip()[:160]))))
    if not ok:
        fails.append(tag)


def main():
    orig = io.open(P, encoding="utf-8", newline="").read()
    io.open(BAK, "w", encoding="utf-8", newline="").write(orig)
    fails = []
    try:
        mod = load_mod()
        rc, out = run(mod)
        check("基线（总数一致）", rc, out, 0, u"回归项数一致=是", fails)

        # 分支 A：把检查表里那行的总数改小
        import re as _re
        _m = _re.search(r"(\d+) 项 0 失败", orig)
        assert _m, u"STATE 里找不到「N 项 0 失败」"
        _n = int(_m.group(1))
        s = orig.replace(u"%d 项 0 失败" % _n, u"%d 项 0 失败" % (_n - 4), 1)
        assert s != orig and s.count(u"%d 项 0 失败" % (_n - 4)) == 1
        io.open(P, "w", encoding="utf-8", newline="").write(s)
        rc, out = run(mod)
        check("分支A 两种总数", rc, out, 2, u"不一致", fails)

        # 分支 B：把总数那几处改写成别的说法，等于状态板不写"N 项 0 失败"
        s = orig.replace(u"%d 项 0 失败" % _n, u"%d 项全通过" % _n)
        assert s != orig and (u"%d 项 0 失败" % _n) not in s
        io.open(P, "w", encoding="utf-8", newline="").write(s)
        rc, out = run(mod)
        check("分支B 没写总数", rc, out, 2, u"没写全量回归总项数", fails)
    finally:
        io.open(P, "w", encoding="utf-8", newline="").write(orig)
        if os.path.exists(BAK):
            os.remove(BAK)

    same = (io.open(P, encoding="utf-8", newline="").read() == orig)
    print("  还原字节一致：%s" % ("是" if same else "否"))
    if not same:
        fails.append("还原")
    rc, out = run(load_mod())
    check("还原后复跑", rc, out, 0, u"回归项数一致=是", fails)
    print("结论：%s" % (u"两条分支都能红，且随时可还原" if not fails else u"有问题 %s" % fails))
    return 0 if not fails else 2


if __name__ == "__main__":
    sys.exit(main())
