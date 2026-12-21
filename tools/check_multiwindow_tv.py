# -*- coding: utf-8 -*-
"""R1276: `tools/check_multiwindow_tv.py` —— R232/R233 判据。

**要防的假实现**：
  · 只在源码里写了 feature，但**编译产物**里没有 —— 必须查 **APK 清单**（aapt2）；
  · `touchscreen` 仍 required=true —— TV 装不上（这是最隐蔽的一条）；
  · `configChanges` 缺项 —— 分屏拖拽时 Activity 重建、游戏状态全丢；
  · 只有 `LEANBACK_LAUNCHER` 而没有 `LAUNCHER` —— 手机上没图标了。

判据：
  ① APK 清单有 `leanback-launchable-activity`；
  ② APK 清单 `uses-feature-not-required: android.hardware.touchscreen`；
  ③ APK 清单 `uses-feature-not-required: android.software.leanback`；
  ④ `configChanges` 含 6 项（orientation/keyboardHidden/screenSize/screenLayout/smallestScreenSize/density）；
  ⑤ `resizeableActivity="true"`；
  ⑥ 有 `onMultiWindowModeChanged` 且**重算抽屉高度**；
  ⑦ **两个 category 都在**（LAUNCHER 与 LEANBACK_LAUNCHER）。
"""
import io
import os
import re
import subprocess
import sys

import sys as _sys_asl
if os.path.dirname(os.path.abspath(__file__)) not in _sys_asl.path:
    _sys_asl.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_gen_bundle as _read_gen_bundle
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(REPO, "tools", "mk_android.py")
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
DIST = os.path.join(REPO, "dist")


def _latest_apk():
    if not os.path.isdir(DIST):
        return None
    cands = [f for f in os.listdir(DIST) if f.startswith("Y-") and f.endswith("-release.apk")]
    if not cands:
        return None
    cands.sort(key=lambda f: os.path.getmtime(os.path.join(DIST, f)), reverse=True)
    return os.path.join(DIST, cands[0])


def _aapt2():
    import glob
    hits = glob.glob(r"D:\android-env\sdk\build-tools\*\aapt2.exe")
    return hits[0] if hits else None


def scan():
    problems = []
    for p, nm in ((GEN, "mk_android.py"), (JAVA, "YActivity.java")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tg = _read_gen_bundle(GEN, REPO)
    tv = io.open(JAVA, encoding="utf-8").read()

    # ①②③ 查编译产物（源码写了不等于 APK 里有）
    apk = _latest_apk()
    aapt = _aapt2()
    if not apk:
        problems.append(u"dist 下没有 release APK")
    elif not aapt:
        problems.append(u"找不到 aapt2，无法验证 APK 清单")
    else:
        try:
            r = subprocess.run([aapt, "dump", "badging", apk],
                               capture_output=True, timeout=120)
            out = (r.stdout or b"").decode("utf-8", "replace")
            if "leanback-launchable-activity" not in out:
                problems.append(u"APK 清单没有 leanback-launchable-activity（TV 桌面看不到）")
            if "uses-feature-not-required: name='android.hardware.touchscreen'" not in out:
                problems.append(u"APK 清单 touchscreen 仍为必需（TV 装不上）")
            if "uses-feature-not-required: name='android.software.leanback'" not in out:
                problems.append(u"APK 清单没有 leanback feature")
        except Exception as e:
            problems.append(u"aapt2 检查失败: %s" % e)

    # ③b 源码层：touchscreen 必须 required=false（APK 检查查不到"源码被改坏但没重编"）
    if u'<uses-feature android:name="android.hardware.touchscreen" android:required="false" />' not in tg:
        problems.append(u"源码 touchscreen 不是 required=false（TV 装不上）")
    if u'<uses-feature android:name="android.software.leanback" android:required="false" />' not in tg:
        problems.append(u"源码 leanback 声明缺失或不是 required=false")

    # ④ configChanges
    m = re.search(r'android:configChanges="([^"]+)"', tg)
    if not m:
        problems.append(u"没有 configChanges")
    else:
        need = ("orientation", "keyboardHidden", "screenSize",
                "screenLayout", "smallestScreenSize", "density")
        miss = [k for k in need if k not in m.group(1)]
        if miss:
            problems.append(u"configChanges 缺: " + ",".join(miss))

    # ⑤ resizeableActivity
    if u'android:resizeableActivity="true"' not in tg:
        problems.append(u"没有 resizeableActivity=true")

    # ⑥ 多窗口回调
    if "onMultiWindowModeChanged" not in tv:
        problems.append(u"没有 onMultiWindowModeChanged")
    else:
        i = tv.find(u"public void onMultiWindowModeChanged(")
        j = tv.find(u"\n    }", i)
        body = tv[i:j]
        if "drawerScroll" not in body:
            problems.append(u"多窗口回调没有重算抽屉高度")

    # ⑦ 两个 category
    if u"android.intent.category.LAUNCHER" not in tg:
        problems.append(u"缺 LAUNCHER category（手机桌面看不到）")
    if u"android.intent.category.LEANBACK_LAUNCHER" not in tg:
        problems.append(u"缺 LEANBACK_LAUNCHER category")

    return problems


def selftest():
    """反向样本：把 touchscreen 改成 required=true（TV 装不上）"""
    tg = _read_gen_bundle(GEN, REPO)
    import tempfile
    old = u'<uses-feature android:name="android.hardware.touchscreen" android:required="false" />'
    if old not in tg:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad = tg.replace(old, u'<uses-feature android:name="android.hardware.touchscreen" android:required="true" />', 1)
    fd, tmp = tempfile.mkstemp(suffix=".py")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = GEN
    try:
        globals()["GEN"] = tmp
        ps = scan()
        # 源码里变成 required=true 后，APK 仍是旧的（false）—— 但源码检查会看出不一致
        ok = any(u"touchscreen" in p for p in ps)
    finally:
        globals()["GEN"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— touchscreen 改成必需能被检出")
        return 0
    print(u"FAIL: touchscreen 改成必需没被检出")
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
        print(u"FAIL: 多窗口/TV 检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: APK 清单有 leanback 入口且 touchscreen 非必需 / configChanges 六项 / 多窗口重算布局")
    return 0


if __name__ == "__main__":
    sys.exit(main())