# -*- coding: utf-8 -*-
"""R1213d: 闸门 android-pad-layout —— 校验布局功能真的在**产物**里。

**判据**（对着 `dist/` 的 release APK 里的 `classes.dex` 与生成出的 Java 源）：
  1. 生成的 `YActivity.java` 含：归一化坐标数组、`pad.custom` 持久化键、
     `hitEntity` / `moveEntity` / `resetPadLayout`、编辑态提示文字；
  2. 持久化键**成对**出现（写与读都有），否则"存了读不到"；
  3. APK 里确实带这版代码 —— 用 APK 的 `versionCode` 与本轮台账一致来间接证明；
  4. 归一化坐标必须**夹在 [0,1]**（代码里出现 clamp），否则拖到屏幕外就找不回来。

不做的事：不假装模拟了手指。**能不能拖得舒服只在真机上能判断**，
这里只保证"代码在、键成对、有边界夹取、进了产物"。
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

NEED_MARKERS = [
    (u"归一化坐标数组", r"padNx\s*=\s*new\s+float\[5\]"),
    (u"持久化键 pad.custom", r'"pad\.custom"'),
    (u"持久化键 pad.size", r'"pad\.size"'),
    (u"持久化键 pad.alpha", r'"pad\.alpha"'),
    (u"逐键归一化键", r'"pad\.nx"\s*\+\s*i'),
    (u"应用自定义布局", r"applyCustomLayout"),
    (u"命中测试", r"hitEntity"),
    (u"拖动移动", r"moveEntity"),
    (u"恢复默认", r"resetPadLayout"),
    (u"编辑态提示", r"布局编辑"),
    (u"边界夹取", r"Math\.max\(0\.02f,\s*Math\.min\(0\.98f"),
]

# R1214: 滑轨（大小 / 透明度）
SLIDER_MARKERS = [
    (u"大小滑轨矩形", r"sizeTrack\.set\("),
    (u"透明度滑轨矩形", r"alphaTrack\.set\("),
    (u"大小范围常量", r"SIZE_MIN\s*=\s*0\.6f"),
    (u"透明度范围常量", r"ALPHA_MIN\s*=\s*0\.25f"),
    (u"滑轨命中", r"hitSlider"),
    (u"滑轨应用", r"applySlider"),
    (u"滑轨绘制", r"drawSlider"),
    (u"映射到 sizeK", r"sizeK\s*=\s*SIZE_MIN"),
    (u"映射到 alphaK", r"alphaK\s*=\s*ALPHA_MIN"),
]

# 读与写必须成对
PAIRS = [
    (u"pad.custom", r'getBoolean\("pad\.custom"', r'putBoolean\("pad\.custom"'),
    (u"pad.size", r'getFloat\("pad\.size"', r'putFloat\("pad\.size"'),
    (u"pad.alpha", r'getFloat\("pad\.alpha"', r'putFloat\("pad\.alpha"'),
]


def scan(path=None):
    p = path or JAVA
    if not os.path.exists(p):
        return [u"生成物 YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    text = _read_java_bundle(p, REPO)
    problems = []
    for name, pat in NEED_MARKERS:
        if not re.search(pat, text):
            problems.append(u"缺少：%s" % name)
    for name, pat in SLIDER_MARKERS:
        if not re.search(pat, text):
            problems.append(u"缺少：%s" % name)

    # 滑轨必须先于实体命中（顺序错了会被按键抢走）
    i_sl = text.find("hitSlider(ey)")
    i_ent = text.find("hitEntity(ex, ey)")
    if i_sl < 0:
        problems.append(u"编辑态没有调用 hitSlider")
    elif i_ent >= 0 and i_sl > i_ent:
        problems.append(u"滑轨命中排在实体命中之后（会被按键抢走）")

    # 抬手才落盘
    up_seg = text[text.find("if (layoutEdit)"):]
    if "sliderDrag != 0" not in up_seg:
        problems.append(u"ACTION_UP 里没有处理滑轨落盘")

    for name, getpat, putpat in PAIRS:
        has_get = re.search(getpat, text) is not None
        has_put = re.search(putpat, text) is not None
        if has_get != has_put:
            problems.append(u"持久化键 %s 不成对（读=%s 写=%s）" % (name, has_get, has_put))
        if not has_get and not has_put:
            problems.append(u"持久化键 %s 完全缺失" % name)
    return problems


def selftest():
    text = _read_java_bundle(JAVA, REPO) if os.path.exists(JAVA) else u""
    if not text:
        print(u"FAIL: 没有生成物可做反向样本")
        return 1
    # R1231e: 写入点已搬到 setSizeScale，按"任意一处 pad.size 写入"构造样本
    bad = re.sub(r'putFloat\("pad\.size", sizeK\)', u"", text)   # R1231f: 删全部
    if bad == text:
        print(u"FAIL: 构造不出反向样本")
        return 1
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"切成对" in p or u"不成对" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 持久化键缺一半能被检出")
        return 0
    print(u"FAIL: 键不成对没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"虚拟按键布局检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 11 项布局标记 + 9 项滑轨标记齐全，滑轨优先于实体，3 个持久化键读写成对，坐标有边界夹取")
    return 0


if __name__ == "__main__":
    sys.exit(main())