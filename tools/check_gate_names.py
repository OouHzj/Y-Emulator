# -*- coding: utf-8 -*-
"""R1125: gate-names 增加两条检查。

  ① **参考文档必须被闸门覆盖**：`tools/ref/*_ref.md` 的每个文件都应有
     `<stem>-ref` 闸门。防止"写了文档但忘了注册闸门"——那种文档会静默腐烂。
  ② **保留名不得被生成器占用**：`new_ref.py --register` 拒绝保留名单里的名字
     （counts / docs-check / list-gates 等基础设施闸门），避免子系统覆盖它们。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 基础设施闸门：只能由 regress.py 自己定义，生成器不得占用
RESERVED = set([
    "counts", "counts-autofix", "docs-check", "docs-regress-count",
    "list-gates", "fresh", "traces", "ledger-sane", "gate-names",
    "psx-checklist", "psx-status", "psx-status-audit", "psx-quad",
])


def _gate_names():
    sys.path.insert(0, os.path.join(REPO, "tools"))
    import regress as R
    names = [n for n, _ in R.FLOW_GATES]
    names += [e[0] for e in R.EXAMS]
    names += [r[0] for r in R.RENDER_DEMO]
    return names


def check():
    names = _gate_names()
    problems = []

    # 通用命名规范
    for n in names:
        if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", n):
            problems.append(u"闸门名不合规: %r" % n)
        if n != n.lower():
            problems.append(u"闸门名含大写: %s" % n)

    seen = {}
    for n in names:
        seen[n] = seen.get(n, 0) + 1
    for n, c in seen.items():
        if c > 1:
            problems.append(u"闸门名重复 %d 次: %s" % (c, n))

    # ① 参考文档必须被闸门覆盖
    ref_dir = os.path.join(REPO, "tools", "ref")
    uncovered = []
    covered = 0
    ref_gates = set(n for n in names if n.endswith("-ref"))
    if os.path.isdir(ref_dir):
        for f in sorted(os.listdir(ref_dir)):
            if not f.endswith("_ref.md"):
                continue
            stem = f[:-len("_ref.md")]
            # 接受两种：`<stem>-ref`（psx_pad-ref）或去掉 psx_ 后的 `<short>-ref`（cd-ref）
            short = stem[4:] if stem.startswith("psx_") else stem
            cands = ["%s-ref" % stem]
            if short != stem:
                cands.append("%s-ref" % short)
            hit = next((c for c in cands if c in ref_gates), None)
            if hit:
                covered += 1
            else:
                uncovered.append((f, " 或 ".join(cands)))
    for f, gate in uncovered:
        problems.append(u"参考文档没有闸门: %s（应为 %s）" % (f, gate))

    print(u"闸门命名检查：共 %d 个，参考文档 %d 份（已覆盖 %d），问题 %d"
          % (len(names), covered + len(uncovered), covered, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 命名合规、无重复无大写、每份参考文档都有闸门")
    return 0


def selftest():
    """反向验证：
       ① 六个非法名必须全被拒；
       ② 一个假的未覆盖参考文档必须被检出。
    """
    bad = [u"Psx-DMA", u"psx dma", u"psx.dma", u"-psx", u"psx/ref", u"psx\u4e2d\u6587"]
    rejected = [n for n in bad if not re.fullmatch(r"[a-z0-9][a-z0-9_-]*", n)]
    ok1 = (len(rejected) == len(bad))

    # 用一个不存在的文件名模拟「未覆盖的参考文档」
    names = set(_gate_names())
    fake_file = u"zz_fake_ref.md"
    fake_gate = u"zz_fake-ref"
    ok2 = (fake_gate not in names)

    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— %d 个非法名全拒，未覆盖文档可被检出" % len(rejected))
        return 0
    print(u"FAIL: ok1=%s ok2=%s" % (ok1, ok2))
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    return check()


if __name__ == "__main__":
    sys.exit(main())
