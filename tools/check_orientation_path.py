# -*- coding: utf-8 -*-
"""R1220: `tools/check_orientation_path.py` —— 横竖屏链路判据。

**这里最容易犯的错是"旋转一下游戏从头开始"**：
只要 `configChanges` 少了 `orientation` 或 `screenSize`，系统就会**销毁并重建 Activity**，
ROM 被重新装载，玩家进度丢失 —— 而且看起来像"偶尔会重启"，很难归因。

判据：
  1. 清单**不再写死** `screenOrientation`（否则运行时切换无效）；
  2. `configChanges` **三项齐全**：`orientation`、`keyboardHidden`、`screenSize`；
  3. 用的是 `setRequestedOrientation` + 两个方向常量（横/竖）；
  4. `emu.orient` 持久化**成对**，并在启动时应用；
  5. `onConfigurationChanged` **只重排 UI**，绝不调用 `nativeStart` / `Unload`；
  6. 按键位置仍是**归一化坐标**（`padNx`）—— 否则旋转后按键跑到屏幕外。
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
MANIFEST = os.path.join(REPO, "android", "app", "src", "main", "AndroidManifest.xml")

REQUIRED_CFG = ["orientation", "keyboardHidden", "screenSize"]


def _method_body(text, header):
    i = text.find(header)
    if i < 0:
        return None
    j = text.find("{", i)
    if j < 0:
        return None
    depth = 0
    for k in range(j, len(text)):
        c = text[k]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[j + 1:k]
    return None


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (MANIFEST, "AndroidManifest.xml")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _read_java_bundle(JAVA, REPO)
    tm = io.open(MANIFEST, encoding="utf-8").read()

    # 剥注释后再看清单
    tm_nc = re.sub(r"<!--.*?-->", "", tm, flags=re.S)

    if re.search(r"screenOrientation\s*=", tm_nc):
        problems.append(u"清单仍写死 screenOrientation（运行时切换会失效）")

    m = re.search(r'configChanges="([^"]+)"', tm_nc)
    if not m:
        problems.append(u"清单没有 configChanges")
    else:
        got = [x.strip() for x in m.group(1).split("|")]
        for need in REQUIRED_CFG:
            if need not in got:
                problems.append(u"configChanges 缺 %s（旋转会重建 Activity、ROM 被重载）" % need)

    if u"setRequestedOrientation" not in tv:
        problems.append(u"没有 setRequestedOrientation")
    for c in (u"SCREEN_ORIENTATION_LANDSCAPE", u"SCREEN_ORIENTATION_PORTRAIT"):
        if c not in tv:
            problems.append(u"缺少方向常量 %s" % c)

    g = re.search(r'getInt\("emu\.orient"', tv) is not None
    p = re.search(r'putInt\("emu\.orient"', tv) is not None
    if g != p:
        problems.append(u"emu.orient 持久化不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"emu.orient 没有持久化")

    body = _method_body(tv, "public void onConfigurationChanged(android.content.res.Configuration cfg)")
    if body is None:
        problems.append(u"没有覆写 onConfigurationChanged")
    else:
        for bad in (u"nativeStart", u"nativeStop", u"Unload"):
            if bad in body:
                problems.append(u"onConfigurationChanged 里调用了 %s（旋转会重载/停核）" % bad)

    # R1224: 必须在 onCreate **体内**应用 —— 只检查字符串存在会漏掉"从来没调用"
    on_create = _method_body(tv, "protected void onCreate(Bundle b)")
    if on_create is None:
        problems.append(u"找不到 onCreate")
    elif 'applyOrientation(prefs.getInt("emu.orient", 0))' not in on_create:
        problems.append(u"onCreate 里没有 applyOrientation（重启后方向不恢复）")

    if u"padNx" not in tv:
        problems.append(u"按键位置不是归一化坐标（旋转后会跑偏）")
    return problems


def selftest():
    tm = io.open(MANIFEST, encoding="utf-8").read()
    import tempfile
    bad = tm.replace("orientation|keyboardHidden|screenSize", "orientation|keyboardHidden", 1)
    if bad == tm:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".xml")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = MANIFEST
    try:
        globals()["MANIFEST"] = tmp
        ok = any(u"缺 screenSize" in p for p in scan())
    finally:
        globals()["MANIFEST"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— configChanges 少 screenSize 能被检出")
        return 0
    print(u"FAIL: 少 screenSize 没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"横竖屏链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 清单不写死方向、configChanges 三项齐全、旋转只重排 UI、按键仍是归一化")
    return 0


if __name__ == "__main__":
    sys.exit(main())