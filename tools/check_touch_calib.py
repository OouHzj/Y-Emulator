# -*- coding: utf-8 -*-
"""R1222: `tools/check_touch_calib.py` —— 触摸校准链路判据。

**校准最容易看起来做了而实际没生效**：
  ① `scale` 传下去但**没人用它做变换**（只调 offset 就是这种半成品）；
  ② 变换只用在**上报**，没用在**按键命中** —— 于是按键区域与实际触点错位；
  ③ 校准态没**抢占触摸**，靶心点击被按键吞掉，用户永远点不到第二点；
  ④ 极端误触算出 `scale=0.001` 或 `50`，画面直接不可用 —— 必须夹取。

判据：
  1. 有 `tx()/ty()` 变换，且 **`hit()` 与 `nativeSetTouch` 都用它**；
  2. 校准态在 `onTouchEvent` **最前面**分流（早于布局编辑与按键命中）；
  3. 两点解算存在（`calSx = dxE / dxA`），且 **scale 被夹在 0.2..5**；
  4. 四个值 `cal.sx/sy/ox/oy` **读写成对**，构造时 `loadCalib()`；
  5. 有 `startCalib` / `resetCalib` 且**按钮真的调用**（只定义不接线的功能等于没有）。
"""
import io
import os
import re
import sys

if os.path.dirname(os.path.abspath(__file__)) not in sys.path:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_java_bundle as _read_java_bundle

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")

PAIRS = [
    (u"cal.sx", r'getFloat\("cal\.sx"', r'putFloat\("cal\.sx"'),
    (u"cal.sy", r'getFloat\("cal\.sy"', r'putFloat\("cal\.sy"'),
    (u"cal.ox", r'getFloat\("cal\.ox"', r'putFloat\("cal\.ox"'),
    (u"cal.oy", r'getFloat\("cal\.oy"', r'putFloat\("cal\.oy"'),
]

MARKERS = [
    (u"变换函数 tx", r"private float tx\(float x\)"),
    (u"变换函数 ty", r"private float ty\(float y\)"),
    (u"两点解算", r"calSx = dxE / dxA"),
    (u"scale 下限夹取", r"if \(calSx < 0\.2f\) calSx = 0\.2f"),
    (u"scale 上限夹取", r"if \(calSx > 5f\) calSx = 5f"),
    (u"开始校准", r"void startCalib\(\)"),
    (u"恢复默认", r"void resetCalib\(\)"),
    (u"靶心绘制", r"R1222: 校准靶标"),
    (u"按钮接 startCalib", r"pad\.startCalib\(\)"),
    (u"长按接 resetCalib", r"pad\.resetCalib\(\)"),
    (u"构造时载入", r"loadCalib\(\);"),
]


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    for name, pat in MARKERS:
        if not re.search(pat, tv):
            problems.append(u"缺少：%s" % name)

    # 变换必须真的被用（否则 scale 白算）
    if not re.search(r"hit\(tx\(x\), ty\(y\)\)", tv):
        problems.append(u"按键命中没有过校准变换（按键区域会与触点错位）")
    if not re.search(r"nativeSetTouch\(\(int\) tx\(x\), \(int\) ty\(y\)", tv):
        problems.append(u"触摸上报没有过校准变换（scale 白算）")

    # 校准态必须抢占触摸，且在布局编辑之前
    i_calib = tv.find("if (calibStep != 0) {")
    i_edit = tv.find("// ===== R1213: 布局编辑态 =====")
    if i_calib < 0:
        problems.append(u"onTouchEvent 里没有校准态分流")
    elif i_edit >= 0 and i_calib > i_edit:
        problems.append(u"校准分流排在布局编辑之后（靶心点击会被吞）")

    for name, g, p in PAIRS:
        hg = re.search(g, tv) is not None
        hp = re.search(p, tv) is not None
        if hg != hp:
            problems.append(u"%s 不成对（读=%s 写=%s）" % (name, hg, hp))
        if not hg and not hp:
            problems.append(u"%s 完全没有持久化" % name)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    bad = tv.replace("hit(tx(x), ty(y))", "hit(x, y)", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"按键命中没有过校准" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 按键命中绕过校准能被检出")
        return 0
    print(u"FAIL: 按键命中绕过校准没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"触摸校准检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 变换双路生效 + 校准抢占触摸 + scale 夹取 + 四项成对 + 按钮接线")
    return 0


if __name__ == "__main__":
    sys.exit(main())