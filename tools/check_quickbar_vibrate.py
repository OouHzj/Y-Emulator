# -*- coding: utf-8 -*-
"""R1273: `tools/check_quickbar_vibrate.py` —— R216/R219 判据。

**R216 要防的假实现**：开关写进 prefs 但**启动时不应用** —— 重启后按钮全回来。
所以必须查：写入 + 读取 + **启动时 `applyQuickBarVisible`**。

**R219 要防的假实现**：
  · 在 `ACTION_DOWN` 的**任意位置**都震（包括触摸屏区域）—— 那会"点哪都震"；
    必须只在 `k != 0`（真按到键）时震；
  · 默认开启 —— 用户没同意就耗电，违背"功能可以关但必须有"里的"默认克制"；
  · 权限没进白名单 —— 会被 `android-apk-clean` 拦，但这里也查一次确保配对。

判据：
  ① 有 `vibrateKey()` 且**默认关闭**（`getBoolean("pad.vibrate", false)`）；
  ② 震动**只在 `k != 0` 分支**里调用（不在触摸屏分支）；
  ③ 抽屉里有「按键震动」开关且写入 `pad.vibrate`；
  ④ 有 `applyQuickBarVisible` 且在 `onCreate` 里被调用（重启后恢复）；
  ⑤ 抽屉里有「快捷条」开关；
  ⑥ Manifest 有 `VIBRATE`，且 `check_apk.py` 白名单含它。
"""
import io
import os
import re
import sys

import sys as _sys_asl
if os.path.dirname(os.path.abspath(__file__)) not in _sys_asl.path:
    _sys_asl.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_gen_bundle as _read_gen_bundle, read_java_bundle as _read_java_bundle
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
GEN = os.path.join(REPO, "tools", "mk_android.py")
CHK = os.path.join(REPO, "tools", "check_apk.py")


def _strip(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py"), (CHK, "check_apk.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _strip(_read_java_bundle(JAVA, REPO))
    tg = _strip(_read_gen_bundle(GEN, REPO))
    tc = _strip(io.open(CHK, encoding="utf-8").read())

    # ① 默认关闭
    if "vibrateKey()" not in tv:
        problems.append(u"没有 vibrateKey()")
    elif u'getBoolean("pad.vibrate", false)' not in tv:
        problems.append(u"震动不是默认关闭（应为 getBoolean(..., false)）")

    # ② 只在 k != 0 分支（**PadView 的那个**，用 mask |= k 定位 —— 物理键盘也有同名分支）
    anchor = tv.find(u"mask |= k;")
    if anchor < 0:
        problems.append(u"找不到触摸按键分支（mask |= k）")
    else:
        i = tv.rfind(u"if (k != 0) {", 0, anchor)
        if i < 0:
            problems.append(u"mask |= k 不在 k != 0 分支里")
        else:
            j = tv.find(u"} else {", anchor)
            seg = tv[i:j] if j > 0 else tv[i:i + 400]
            if "vibrateKey()" not in seg:
                problems.append(u"震动不在 k != 0 分支里（会点哪都震）")

    # ③ 抽屉开关（兼容传统按钮与 R1873 控制中心 3.0 拨动开关磁贴）
    has_vib_btn = bool(re.search(u'drawerBtn\\(t\\("按键震动：开 / 关"\\)', tg))
    has_vib_tile = bool(re.search(u'makeBoundSwitch\\("按键震动".*?putBoolean\\("pad\\.vibrate"', tg, re.S))
    if not (has_vib_btn or has_vib_tile):
        problems.append(u"抽屉里没有按键震动开关")

    # ④ 快捷条恢复
    if "applyQuickBarVisible" not in tv:
        problems.append(u"没有 applyQuickBarVisible")
    elif "applyQuickBarVisible(prefs.getBoolean" not in tv:
        problems.append(u"onCreate 没有恢复快捷条（重启后会全部回来）")

    # ⑤ 快捷条开关（兼容传统按钮与 R1873 控制中心 3.0 拨动开关磁贴）
    has_qb_btn = bool(re.search(u'drawerBtn\\(t\\("快捷条：显示 / 收起"\\)', tg))
    has_qb_tile = bool(re.search(u'makeBoundSwitch\\("底部快捷条".*?toggleQuickBar\\(\\)', tg, re.S))
    if not (has_qb_btn or has_qb_tile):
        problems.append(u"抽屉里没有快捷条开关")

    # ⑥ 权限
    if u'android.permission.VIBRATE' not in tg:
        problems.append(u"Manifest 没有 VIBRATE")
    if u"android.permission.VIBRATE" not in tc:
        problems.append(u"check_apk.py 白名单没有 VIBRATE")

    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    # 反向样本：把震动从 k!=0 分支挪到触摸屏分支
    anch = tv.find(u"mask |= k;")
    i = tv.rfind(u"if (k != 0) {", 0, anch)
    j = tv.find(u"} else {", anch)
    seg = tv[i:j]
    bad_seg = seg.replace(u"vibrateKey();", u"", 1)
    if bad_seg == seg:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad = tv[:i] + bad_seg + tv[j:]
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"震动不在 k != 0 分支里" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 震动挪出按键分支能被检出")
        return 0
    print(u"FAIL: 震动挪出按键分支没被检出")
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
        print(u"FAIL: 快捷条/震动检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 震动默认关且只在按键分支 / 快捷条可收起且重启恢复 / 权限已登记")
    return 0


if __name__ == "__main__":
    sys.exit(main())