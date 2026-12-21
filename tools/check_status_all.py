# -*- coding: utf-8 -*-
"""R1139: 「状态文档自洽」总览 —— 一次跑完四个检查。

  status-claims   每条 ✅ 都有可核对证据
  status-tally    ✅/⚠️/❌/🔧 四类标记统计与图例
  status-output   --psx-status 的「未实现」与状态表口径一致（双向）
  partial-review  评估表结论合法且与 PSX_STATUS 交叉一致

用法：`python tools/check_status_all.py`（总览）/ `--selftest`（反向验证）
"""
import importlib.util
import io
import os
import sys
import contextlib

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(REPO, "tools")

CHECKS = [
    (u"status-claims", u"check_status_claims.py", [], u"✅ 行证据"),
    (u"status-tally", u"check_status_claims.py", ["--tally"], u"四类标记统计"),
    (u"status-output", u"check_status_output.py", [], u"输出口径"),
    (u"partial-review", u"check_partial_review.py", [], u"评估表一致性"),
]


def _run(script, argv):
    path = os.path.join(TOOLS, script)
    name = "hmds_all_" + script.replace(".py", "").replace("-", "_")
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    buf = io.StringIO()
    save = list(sys.argv)
    sys.argv = [path] + list(argv)
    try:
        with contextlib.redirect_stdout(buf):
            rc = mod.main()
    finally:
        sys.argv = save
    lines = [l for l in buf.getvalue().splitlines() if l.strip()]
    return rc, (lines[-1].strip() if lines else u"（无输出）")


def run_all():
    results = []
    for gate, script, argv, label in CHECKS:
        try:
            rc, msg = _run(script, argv)
        except Exception as e:
            rc, msg = 2, u"异常: %s" % e
        results.append((gate, label, rc == 0, msg))
    return results


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    if "--selftest" in sys.argv:
        # 反向验证：临时把一条 ✅ 改成无证据，总览必须整体变红
        import tempfile
        src = os.path.join(REPO, "docs", "PSX_STATUS.md")
        text = io.open(src, encoding="utf-8").read()
        lines = text.split("\n")
        for i, ln in enumerate(lines):
            if ln.startswith("|"):
                c = [x.strip() for x in ln.strip().strip("|").split("|")]
                if len(c) >= 4 and u"✅" in c[1]:
                    lines[i] = u"| %s | %s | %s | — |" % (c[0], c[1], c[2])
                    break
        fd, tmp = tempfile.mkstemp(suffix=".md")
        os.close(fd)
        io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
        # 让 check_status_claims 指向临时文件
        mod_path = os.path.join(TOOLS, "check_status_claims.py")
        spec = importlib.util.spec_from_file_location("hmds_all_sc", mod_path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        saved = mod.P
        try:
            mod.P = tmp
            problems = mod.collect(tmp)   # 默认参数已固定，必须显式传
            detected = len(problems) > 0
        finally:
            mod.P = saved
            os.remove(tmp)
        if detected:
            print(u"OK: 反向验证通过 —— 抽掉证据时总览所依赖的检查会红")
            return 0
        print(u"FAIL: 未检出")
        return 1

    results = run_all()
    npass = sum(1 for r in results if r[2])
    print(u"状态文档总览：%d/%d 通过" % (npass, len(results)))
    for gate, label, ok, msg in results:
        print(u"  %s %-16s %-10s %s" % (u"OK  " if ok else u"FAIL", gate, label, msg[:70]))
    if npass != len(results):
        print(u"FAIL: 状态文档不自洽（上面标 FAIL 的项）")
        return 1
    print(u"OK: 四份检查全过 —— 状态表、命令输出、评估表三者自洽")
    return 0


if __name__ == "__main__":
    sys.exit(main())
