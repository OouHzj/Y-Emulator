# -*- coding: utf-8 -*-
"""R1223: `tools/check_gamepad_path.py` —— 外接手柄链路判据。

**两种"手柄能用但其实坏了"的情况**：
  ① **摇杆没做死区/滞回** —— 临界值附近疯狂抖动，人物原地抽搐；
  ② **两套输入互相覆盖** —— 实体键 `nativeSetKeys(hwMask)` 会冲掉屏幕上正按着的虚拟键，
     反之虚拟键释放也会冲掉手柄按着的键。表现为"按着手柄再点屏幕，手柄就失效"。

判据：
  1. 覆写了 `onGenericMotionEvent`，且**检查了 source**（手柄/摇杆才处理）；
  2. 读了 `AXIS_HAT_X/Y`、`AXIS_X/Y`、`AXIS_Z/RZ`、`AXIS_LTRIGGER/RTRIGGER`；
  3. **死区与滞回**都在，且 `STICK_OFF < STICK_ON`（滞回才算数）；
  4. 存在 `syncKeys()` 合成 `hwMask | pad.maskNow()`；
  5. **不再有裸的** `nativeSetKeys(hwMask)` / `nativeSetKeys(mask)`（覆盖缺陷已修）；
  6. `PadView` 暴露 `maskNow()` 且在释放路径调用合成。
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

MARKERS = [
    (u"覆写 onGenericMotionEvent", r"public boolean onGenericMotionEvent\(android\.view\.MotionEvent e\)"),
    (u"检查 source", r"SOURCE_JOYSTICK"),
    (u"检查 GAMEPAD", r"SOURCE_GAMEPAD"),
    (u"读 HAT 轴", r"MotionEvent\.AXIS_HAT_X"),
    (u"读左摇杆", r"MotionEvent\.AXIS_X\)"),
    (u"读右摇杆", r"MotionEvent\.AXIS_Z\)"),
    (u"读扳机", r"MotionEvent\.AXIS_RTRIGGER"),
    (u"合成函数", r"private void syncKeys\(\)"),
    (u"合成为并集", r"hwMask \| \(pad != null \? pad\.maskNow\(\) : 0\)"),
    (u"暴露 maskNow", r"int maskNow\(\) \{ return mask; \}"),
    (u"释放走合成", r"finishKeys\(\)"),
]


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    for name, pat in MARKERS:
        if not re.search(pat, tv):
            problems.append(u"缺少：%s" % name)

    # 死区/滞回
    m_on = re.search(r"STICK_ON = ([0-9.]+)f", tv)
    m_off = re.search(r"STICK_OFF = ([0-9.]+)f", tv)
    if not m_on or not m_off:
        problems.append(u"没有死区/滞回常量")
    else:
        if float(m_off.group(1)) >= float(m_on.group(1)):
            problems.append(u"STICK_OFF(%s) 不小于 STICK_ON(%s)，滞回无效" %
                            (m_off.group(1), m_on.group(1)))

    # 不许存在裸调用（覆盖缺陷）
    for bad, why in ((r"nativeSetKeys\(hwMask\)", u"实体键仍直接写 hwMask（会覆盖虚拟键）"),
                     (r"nativeSetKeys\(mask\)", u"虚拟键仍直接写 mask（会覆盖实体键）"),
                     (r"nativeSetKeys\(0\)", u"释放时直接写 0（会冲掉另一方按住的键）")):
        if re.search(bad, tv):
            problems.append(why)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    bad = tv.replace("        nativeSetKeys(m);\n", "        nativeSetKeys(hwMask);\n", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"覆盖虚拟键" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 退回裸 hwMask 能被检出")
        return 0
    print(u"FAIL: 覆盖缺陷没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"手柄链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 摇杆+扳机+死区滞回齐全，实体键与虚拟键合成为并集，无裸覆盖调用")
    return 0


if __name__ == "__main__":
    sys.exit(main())