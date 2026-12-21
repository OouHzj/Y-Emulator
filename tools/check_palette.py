# -*- coding: utf-8 -*-
"""R1242: `tools/check_palette.py` —— 配色与输入区对比度判据（**真算术**）。

**为什么值得算**：配色最容易"看着差不多"就通过 —— 深色主题里放一个中灰字，
截图上看不出问题，实际在强光下完全读不了。对比度是纯算术，可以在这里算死。

判据：
  1. `PALETTES` ≥3 行，每行 4 个 `0xFFRRGGBB`；
  2. **每行深浅两态的前景/背景对比度都 ≥ 4.5:1**（WCAG AA 普通文本）；
  3. 各行颜色**互不相同**（否则"换配色"没效果）；
  4. `applyTheme` 必须真的从表里取值，不许再写死颜色；
  5. 虚拟键底色必须**由主题底色派生**（RGB 相同 + `0xCC` 透明度），
     不许再出现独立的 `0xCC0A0A0A` / `0xCCFFFFFF`；
  6. `ui.palette` 读写成对、下标夹取、进总表、抽屉有入口。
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


def _body(text, header):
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


def _lin(c):
    """sRGB 分量 -> 线性（WCAG 2.1 定义）"""
    c = c / 255.0
    return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4


def _lum(rgb):
    r = (rgb >> 16) & 0xFF
    g = (rgb >> 8) & 0xFF
    b = rgb & 0xFF
    return 0.2126 * _lin(r) + 0.7152 * _lin(g) + 0.0722 * _lin(b)


def contrast(a, b):
    la, lb = _lum(a), _lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return (hi + 0.05) / (lo + 0.05)


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    m = re.search(r"PALETTES = \{(.*?)\n    \};", tv, re.S)
    if not m:
        problems.append(u"找不到 PALETTES")
        rows = []
    else:
        rows = [[int(x, 16) for x in re.findall(r"0xFF([0-9A-Fa-f]{6})", r)]
                for r in re.findall(r"\{([^}]*)\}", m.group(1))]
        if len(rows) < 3:
            problems.append(u"配色只有 %d 套（至少 3 套）" % len(rows))
        for k, r in enumerate(rows):
            if len(r) != 4:
                problems.append(u"第 %d 套配色 %d 个值（应 4 个）" % (k + 1, len(r)))
                continue
            c_dark = contrast(r[0], r[1])
            c_light = contrast(r[2], r[3])
            if c_dark < 4.5:
                problems.append(u"第 %d 套深色对比度 %.2f:1 < 4.5" % (k + 1, c_dark))
            if c_light < 4.5:
                problems.append(u"第 %d 套浅色对比度 %.2f:1 < 4.5" % (k + 1, c_light))
        for a in range(len(rows)):
            for b in range(a + 1, len(rows)):
                if rows[a] and rows[a] == rows[b]:
                    problems.append(u"第 %d 与第 %d 套配色完全相同" % (a + 1, b + 1))

    # ④ 必须从表里取
    if "PALETTES[paletteIdx()]" not in tv:
        problems.append(u"applyTheme 没有从 PALETTES 取值")
    # 旧的写死颜色不能再出现
    for hard in ("0xFF121212", "0xFFECECEC", "0xFFF5F5F5", "0xFF1A1A1A"):
        # 允许出现在 PALETTES 表里（即第 0 套），但不允许出现在 applyTheme 体内
        body = _body(tv, "private void applyTheme()")
        if body and hard in body:
            problems.append(u"applyTheme 里仍写死颜色 %s" % hard)

    # ⑤ 虚拟键底色派生
    body = _body(tv, "private void applyTheme()")
    if body is None:
        problems.append(u"找不到 applyTheme")
    else:
        if "(bg & 0x00FFFFFF) | 0xCC000000" not in body:
            problems.append(u"虚拟键底色没有由主题底色派生")
        for hard in ("0xCC0A0A0A", "0xCCFFFFFF"):
            if hard in body:
                problems.append(u"虚拟键仍用固定色 %s（与主题脱钩）" % hard)

    # ⑥ pref 与入口
    g = re.search(r'getInt\("ui\.palette"', tv) is not None
    p = re.search(r'putInt\("ui\.palette"', tv) is not None
    if g != p:
        problems.append(u"ui.palette 不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"ui.palette 没有持久化")
    pi = _body(tv, "private int paletteIdx()")
    if pi is None:
        problems.append(u"找不到 paletteIdx()")
    elif "Math.max(0, Math.min(" not in pi:
        problems.append(u"paletteIdx() 下标没有夹取")
    tb0 = tv.find("PREF_TABLE = {")
    tb1 = tv.find("\n    };", tb0)
    if tb0 > 0 and tb1 > tb0 and '"ui.palette"' not in tv[tb0:tb1]:
        problems.append(u"ui.palette 不在配置总表里")
    if "cyclePalette()" not in tv:
        problems.append(u"没有抽屉入口调用 cyclePalette")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    # 把第 1 套的深色前景改成接近背景的灰 → 对比度必然跌破 4.5
    bad = tv.replace("{ 0xFF121212, 0xFFECECEC, 0xFFF5F5F5, 0xFF1A1A1A }",
                     "{ 0xFF121212, 0xFF2A2A2A, 0xFFF5F5F5, 0xFF1A1A1A }", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"深色对比度" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 深色对比度不足能被检出")
        return 0
    print(u"FAIL: 对比度不足没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"配色检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 3 套配色互不相同、6 组对比度均 ≥4.5:1、输入区底色随主题派生、下标夹取")
    return 0


if __name__ == "__main__":
    sys.exit(main())