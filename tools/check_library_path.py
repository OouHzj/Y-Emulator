# -*- coding: utf-8 -*-
"""R1221: `tools/check_library_path.py` —— 游戏库链路判据。

**游戏库最容易出的三个问题，都不是"列不出表"**：
  ① **不记核名** —— `.bin` 可能是 md/pce/psx，不记录就难以复现，重装后选核会错；
  ② **没有上限** —— 无界增长，列表越滚越长且永远滚不到底；
  ③ **路径去重缺失** —— 同一个 ROM 每玩一次就多一条，"最近游玩"变成一堆重复。

判据：
  1. JNI 导出 `nativeCoreName` 并调用 `yeng::CoreName`；
  2. Java 有 `libUpsert`（**按路径去重**）、`libLoad` / `libSave`、`libRemove`；
  3. 有**条数上限** `LIB_MAX`，且保存时**真的截断**；
  4. 入库字段含**核名**（`f[1] = core`）；
  5. 有**按核过滤**（`lib.onlyCur` 读写成对）；
  6. 装载成功后**自动入库**（`libUpsert` 在 `nativeStart` 之后）。
"""
import io
import os
import re
import sys

if os.path.dirname(os.path.abspath(__file__)) not in sys.path:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_java_bundle as _read_java_bundle

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JNI = os.path.join(REPO, "android", "app", "src", "main", "jni", "ycore_jni.cpp")
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")

JNI_MARKERS = [
    (u"导出 nativeCoreName", r"Java_ou_zz_hsh_YActivity_nativeCoreName\("),
    (u"调用 yeng::CoreName", r"yeng::CoreName\(\)"),
]

JAVA_MARKERS = [
    (u"库上限", r"LIB_MAX = 60"),
    (u"读取", r"private java\.util\.List<String\[\]> libLoad"),
    (u"保存", r"private void libSave"),
    (u"入库（去重）", r"private void libUpsert"),
    (u"移除", r"private void libRemove"),
    (u"列表 UI", r"private void showLibrary"),
    (u"记录核名", r"f\[1\] = core"),
    (u"路径去重", r"if \(f\[0\]\.equals\(path\)\)"),
    (u"按钮", r'libBtn\.setText\((?:t\()?"游戏库"\)?\)'),
]


def scan():
    problems = []
    for p, nm in ((JNI, "ycore_jni.cpp"), (JAVA, "YActivity.java")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tj = io.open(JNI, encoding="utf-8").read()
    tv = _read_java_bundle(JAVA, REPO)

    for name, pat in JNI_MARKERS:
        if not re.search(pat, tj):
            problems.append(u"JNI 缺少：%s" % name)
    for name, pat in JAVA_MARKERS:
        if not re.search(pat, tv):
            problems.append(u"Java 缺少：%s" % name)

    # 上限必须真的生效
    if not re.search(r"i < list\.size\(\) && i < LIB_MAX", tv):
        problems.append(u"LIB_MAX 只在常量里，保存时没有截断")

    # 过滤键成对
    g = re.search(r'getBoolean\("lib\.onlyCur"', tv) is not None
    p2 = re.search(r'putBoolean\("lib\.onlyCur"', tv) is not None
    if g != p2:
        problems.append(u"lib.onlyCur 不成对（读=%s 写=%s）" % (g, p2))
    if not g and not p2:
        problems.append(u"没有按核过滤")

    # 自动入库必须在 nativeStart 之后
    i_start = tv.find("nativeStart(path);")
    i_up = tv.find("libUpsert(path, display);")
    if i_start < 0:
        problems.append(u"找不到 nativeStart")
    elif i_up < 0:
        problems.append(u"装载后没有自动入库")
    elif i_up < i_start:
        problems.append(u"libUpsert 在 nativeStart 之前（会记入未成功的装载）")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    bad = tv.replace('f[1] = core == null ? "" : core;', 'f[1] = "";', 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"记录核名" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 不记核名能被检出")
        return 0
    print(u"FAIL: 不记核名没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"游戏库检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 记核名 + 路径去重 + 60 条截断 + 按核过滤成对 + 装载后自动入库")
    return 0


if __name__ == "__main__":
    sys.exit(main())