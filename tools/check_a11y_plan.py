# -*- coding: utf-8 -*-
"""R1278: `tools/check_a11y_plan.py` —— R244 无障碍 + 计划数字自洽。

**R244 要防的假实现**：
  · 只给 Button 加描述，**自绘的 `PadView` 仍读不到** —— 那才是无障碍的真正空白；
  · 设了 `contentDescription` 但没 `setImportantForAccessibility` —— 某些情况下仍被忽略；
  · 大字号下抽屉按钮文字被截断（`setSingleLine(true)` 是默认）。

**数字自洽**：校准文档里的"已实现 / 不做 / 空白"三项必须**加起来等于 50**。
这条防的是"改了数字忘了改另一处" —— 本轮已经犯过（标题写 8 条、表里 10 条）。
"""
import io
import os
import re
import sys

import sys as _sys_asl
if os.path.dirname(os.path.abspath(__file__)) not in _sys_asl.path:
    _sys_asl.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_gen_bundle as _read_gen_bundle
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(REPO, "tools", "mk_android.py")
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
PLAN = os.path.join(REPO, "docs", "PLAN_ANDROID_NEXT50.md")


def _strip(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def scan():
    problems = []
    for p, nm in ((GEN, "mk_android.py"), (JAVA, "YActivity.java"), (PLAN, "PLAN_ANDROID_NEXT50.md")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tg = _strip(_read_gen_bundle(GEN, REPO))
    tp = io.open(PLAN, encoding="utf-8").read()

    # ① PadView 有描述（自绘控件才是真正的空白）
    i = tg.find(u"class PadView extends View {")
    j = tg.find(u"private final Paint p", i)
    seg = tg[i:j] if i > 0 and j > i else u""
    if "setContentDescription" not in seg:
        problems.append(u"PadView 没有 contentDescription（读屏读不到自绘控件）")
    if "setImportantForAccessibility" not in seg:
        problems.append(u"PadView 没有 setImportantForAccessibility")

    # ② 抽屉按钮多行（大字号不截断）
    k = tg.find(u"private Button drawerBtn(")
    if k < 0:
        problems.append(u"找不到 drawerBtn")
    else:
        e = tg.find(u"return b;", k)
        body = tg[k:e]
        if "setSingleLine(false)" not in body:
            problems.append(u"drawerBtn 没有 setSingleLine(false)（大字号会截断）")

    # ③ 无障碍说明入口
    if not re.search(u'drawerBtn\\(t\\("无障碍说明"\\)', tg):
        problems.append(u"抽屉里没有「无障碍说明」入口")

    # ④ 数字自洽：44 + 4 + 2 = 50
    m1 = re.search(u"\\| \\*\\*已实现\\*\\*（有代码/产物证据） \\| \\*\\*(\\d+)\\*\\*", tp)
    m2 = re.search(u"\\| \\*\\*明确不做\\*\\*（权限策略） \\| \\*\\*(\\d+)\\*\\*", tp)
    m3 = re.search(u"\\| \\*\\*真正空白\\*\\* \\| \\*\\*(\\d+)\\*\\*", tp)
    if not (m1 and m2 and m3):
        problems.append(u"校准总览表三项找不全")
    else:
        a, b, c = int(m1.group(1)), int(m2.group(1)), int(m3.group(1))
        if a + b + c != 50:
            problems.append(u"数字不自洽：%d + %d + %d = %d（应为 50）" % (a, b, c, a + b + c))

    return problems


def selftest():
    """反向样本：把 PadView 的 contentDescription 删掉"""
    tg = _read_gen_bundle(GEN, REPO)
    import tempfile
    old = u'setContentDescription(t("虚拟按键区：方向键、ABXY、L/R、Start/Select"));'
    if old not in tg:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad = tg.replace(old, u"", 1)
    fd, tmp = tempfile.mkstemp(suffix=".py")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = GEN
    try:
        globals()["GEN"] = tmp
        ok = any(u"PadView 没有 contentDescription" in p for p in scan())
    finally:
        globals()["GEN"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— PadView 去掉描述能被检出")
        return 0
    print(u"FAIL: PadView 去掉描述没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    if problems:
        print(u"FAIL: 无障碍/计划检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: PadView 有描述且重要 / drawerBtn 多行 / 无障碍入口 / 计划三项相加=50")
    return 0


if __name__ == "__main__":
    sys.exit(main())