# -*- coding: utf-8 -*-
"""R1224: `tools/check_theme_path.py` —— 主题链路判据。

**这轮的真实教训直接变成判据**：R1220 的检查器只要求 `getInt("emu.orient"` **字符串存在**，
而 `rotateBtn.setText(prefs.getInt(...))` 那行就满足它 —— "字符串存在" ≠ "启动时会应用"，
于是方向恢复**缺失了两轮没被发现**。

所以本检查器的核心不是"有没有配色"，而是**在哪个方法里被调用**：
  · `applyTheme()` 必须出现在 **`onCreate`** 体内（否则重启后不生效）；
  · 也必须出现在 **`onConfigurationChanged`** 体内（否则"跟随系统"永远不响应）。

其余判据：
  1. `ui.theme` 读写成对；
  2. 三种模式常量（`THEME_AUTO/LIGHT/DARK`）与 `UI_MODE_NIGHT_MASK`（跟随系统要真读系统）；
  3. PadView 有 `setThemeColors`，且**提示条/靶标/滑轨用变量色**（不再写死）；
  4. `applyTheme` 内**不得**调用 `nativeStart`（改主题不能重载 ROM）。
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


MARKERS = [
    (u"自动模式常量", r"THEME_AUTO = 0"),
    (u"浅色常量", r"THEME_LIGHT = 1"),
    (u"深色常量", r"THEME_DARK = 2"),
    (u"真读系统深色", r"UI_MODE_NIGHT_MASK"),
    (u"PadView 主题入口", r"void setThemeColors\(int fg, int barBg\)"),
    (u"提示条用变量色", r"p\.setColor\(uiBarBg\)"),
    (u"靶标用变量色", r"cp\.setColor\(uiFg\)"),
    (u"主题按钮", r'cycleTheme\(\)'),
]


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    for name, pat in MARKERS:
        if not re.search(pat, tv):
            problems.append(u"缺少：%s" % name)

    for name, g, p in [(u"ui.theme", r'getInt\("ui\.theme"', r'putInt\("ui\.theme"')]:
        hg = re.search(g, tv) is not None
        hp = re.search(p, tv) is not None
        if hg != hp:
            problems.append(u"%s 不成对（读=%s 写=%s）" % (name, hg, hp))
        if not hg and not hp:
            problems.append(u"%s 完全没有持久化" % name)

    # 关键：必须在对的方法体里被调用
    on_create = _method_body(tv, "protected void onCreate(Bundle b)")
    if on_create is None:
        problems.append(u"找不到 onCreate")
    elif "applyTheme()" not in on_create:
        problems.append(u"onCreate 里没有 applyTheme()（重启后主题不生效）")

    on_cfg = _method_body(tv, "public void onConfigurationChanged(android.content.res.Configuration cfg)")
    if on_cfg is None:
        problems.append(u"找不到 onConfigurationChanged")
    elif "applyTheme()" not in on_cfg:
        problems.append(u"onConfigurationChanged 里没有 applyTheme()（跟随系统不响应）")

    theme_body = _method_body(tv, "private void applyTheme()")
    if theme_body is None:
        problems.append(u"找不到 applyTheme")
    else:
        for bad in (u"nativeStart", u"nativeStop", u"Unload"):
            if bad in theme_body:
                problems.append(u"applyTheme 里调用了 %s（改主题会重载 ROM）" % bad)
    return problems


def selftest():
    tv = io.open(JAVA, encoding="utf-8").read()
    import tempfile
    # 从 onConfigurationChanged 里拿掉 applyTheme，必须被检出
    on_cfg = _method_body(tv, "public void onConfigurationChanged(android.content.res.Configuration cfg)")
    if on_cfg is None or "applyTheme()" not in on_cfg:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad_body = on_cfg.replace("applyTheme();", "", 1)
    bad = tv.replace(on_cfg, bad_body, 1)
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"跟随系统不响应" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— onConfig 缺 applyTheme 能被检出")
        return 0
    print(u"FAIL: 缺 onConfig 求值没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"主题链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 三模式 + 真读系统 + onCreate 与 onConfig 双处求值 + 改主题不重载")
    return 0


if __name__ == "__main__":
    sys.exit(main())