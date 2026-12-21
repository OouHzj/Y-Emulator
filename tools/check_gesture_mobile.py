# -*- coding: utf-8 -*-
"""R1274: `tools/check_gesture_mobile.py` —— R215 手势判据。

**要防的假实现**：
  · 缩放改了 `g_zoom` 但 `BlitFrame` **没用它** —— 手指捏合毫无变化；
  · 单指滑动=方向**默认开启** —— 触摸屏直接不可用（NDS 游戏没法玩），
    必须默认关且**在 UI 上明示代价**；
  · 双指时**同时**触发按键/触摸 —— 会乱跳；
  · 缩放**没有上下限** —— 能捏到 0 倍或 50 倍。

判据：
  ① `g_zoom` 有声明，且 `BlitFrame` 里 `sc` **真的乘了它**；
  ② 有 0.5–3.0 的夹紧（JNI 与 PadView 两处都夹）；
  ③ `pad.swipeDir` **默认 false**；
  ④ 双指时 `return true` **在**按键处理之前；
  ⑤ 松开时清除滑动产生的方向键；
  ⑥ 双击重置缩放存在；
  ⑦ 抽屉里有这两个入口。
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


def _strip(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _strip(_read_java_bundle(JAVA, REPO))
    tg = _strip(_read_gen_bundle(GEN, REPO))

    # ① g_zoom 被 BlitFrame 使用（支持 R1803/R1805 抽离至 android_bridge.cpp::ComputeLayout）
    if u"std::atomic<float> g_zoom" not in tg:
        problems.append(u"缺 g_zoom 声明")
    bridge_p = os.path.join(REPO, "src", "core", "android_bridge.cpp")
    tb = _strip(io.open(bridge_p, encoding="utf-8").read()) if os.path.exists(bridge_p) else u""
    m_bf = re.search(r"void BlitFrame\([^)]*\)", tg)
    i = m_bf.start() if m_bf else -1
    j = tg.find(u"\n}", i) if i >= 0 else -1
    bf = tg[i:j] if i >= 0 and j > i else u""
    if "g_zoom" not in bf:
        problems.append(u"BlitFrame 没有使用 g_zoom（捏合不会有任何变化）")
    else:
        uses_layout = (u"ComputeLayout(" in bf or u"ComputeLayoutEx(" in bf)
        has_mul = bool(re.search(r"sc\s*\*=\s*z", bf)) or (
            uses_layout and bool(re.search(r"sc\s*\*=\s*zoom", tb)))
        if not has_mul:
            problems.append(u"BlitFrame 里没有把缩放乘进 sc")

    # ② 夹紧（在 BlitFrame 或其委托的 ComputeLayout/ComputeLayoutEx 中）
    uses_layout_z = (u"ComputeLayout(" in bf or u"ComputeLayoutEx(" in bf)
    zoom_scope = bf + u"\n" + (tb if uses_layout_z else u"")
    if "0.5f" not in zoom_scope or "3.0f" not in zoom_scope:
        problems.append(u"BlitFrame 没有缩放上下限")
    jni_i = tg.find(u"Java_ou_zz_hsh_YActivity_nativeSetZoom")
    jni_b = tg[jni_i:jni_i + 500] if jni_i > 0 else u""
    if "0.5f" not in jni_b or "3.0f" not in jni_b:
        problems.append(u"nativeSetZoom 没有夹紧 0.5–3.0")

    # ③ swipeDir 默认 false
    if u'getBoolean("pad.swipeDir", false)' not in tv:
        problems.append(u"pad.swipeDir 不是默认关闭（会直接废掉触摸屏）")

    # ④ 双指提前返回
    k = tv.find(u"scaleDet.onTouchEvent(e);")
    if k < 0:
        problems.append(u"没有把事件喂给 ScaleGestureDetector")
    else:
        seg = tv[k:k + 220]
        if "getPointerCount() >= 2" not in seg or "return true" not in seg:
            problems.append(u"双指时没有提前返回（会同时触发按键/触摸）")

    # ⑤ 抬手清方向
    if u"mask &= ~swipeMask" not in tv:
        problems.append(u"抬手没有清除滑动产生的方向键（会一直朝一个方向走）")

    # ⑥ 双击重置
    if "onDoubleTap" not in tv:
        problems.append(u"没有双击重置缩放")

    # ⑦ 抽屉入口（兼容传统按钮与 R1873 控制中心 3.0 拨动开关磁贴）
    has_swipe_btn = bool(re.search(u'drawerBtn\\(t\\("滑动=方向：开 / 关"\\)', tg))
    has_swipe_tile = bool(re.search(u'makeBoundSwitch\\("单指滑动=方向".*?putBoolean\\("pad\\.swipeDir"', tg, re.S))
    if not (has_swipe_btn or has_swipe_tile):
        problems.append(u"抽屉里没有滑动方向开关")
    has_reset_old = bool(re.search(u'drawerBtn\\(t\\("重置缩放（双击画面）"\\)', tg))
    has_reset_v3 = bool(re.search(u'gridBtn\\(t\\("重置缩放"\\).*?nativeSetZoom\\(1\\.0f\\)', tg, re.S))
    if not (has_reset_old or has_reset_v3):
        problems.append(u"抽屉里没有重置缩放")

    return problems


def selftest():
    tg = _read_gen_bundle(GEN, REPO)
    import tempfile
    # 反向样本：把 BlitFrame 里使用 g_zoom / ComputeLayout 的缩放传入删掉
    if u"    sc *= z;" in tg:
        bad = tg.replace(u"    sc *= z;", u"    // removed", 1)
        expect = u"没有把缩放乘进 sc"
    elif u"g_zoom.load()" in tg:
        bad = tg.replace(u"g_zoom.load()", u"1.0f")
        expect = u"BlitFrame 没有使用 g_zoom"
    else:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".py")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = GEN
    try:
        globals()["GEN"] = tmp
        ok = any(expect in p for p in scan())
    finally:
        globals()["GEN"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— BlitFrame 不乘缩放能被检出")
        return 0
    print(u"FAIL: BlitFrame 不乘缩放没被检出")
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
        print(u"FAIL: 手势检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 缩放真的乘进呈现 / 双指提前返回 / 滑动默认关且抬手清除 / 双击重置 / 抽屉入口齐全")
    return 0


if __name__ == "__main__":
    sys.exit(main())