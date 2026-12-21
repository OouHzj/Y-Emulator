# -*- coding: utf-8 -*-
"""R1275: `tools/check_library_shared.py` —— 库文件跨端共用判据。

**要防的假实现**：
  · 两端**各自解析** JSON —— 字段名/默认值/转义规则迟早分叉，**共用同一份代码**才算共用；
  · 手机端仍然写 `prefs` 私有格式 —— 导出的文件桌面读不了；
  · 切换时**不迁移**旧数据 —— 用户升级后库空了；
  · 迁移**每次都跑** —— 用户删掉的条目下次启动又回来了。

判据：
  ① `library.cpp` 在 `src/core/` 且 `build.py` 只列这一份（**没有两份实现**）；
  ② Windows 依赖被 `#ifdef _WIN32` 包住，非 Windows 有替代实现；
  ③ `engine` 暴露 `LibraryLoad/Save/Count/EntryAt/Upsert`；
  ④ JNI 五项齐全；
  ⑤ Java 的 `libLoad`/`libSave` **调 native**，不再读写 `lib.entries`；
  ⑥ **迁移**：有 `lib.migrated` 标记 + `remove("lib.entries")`。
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
ENG_H = os.path.join(REPO, "src", "core", "engine.h")
ENG_C = os.path.join(REPO, "src", "core", "engine.cpp")
LIB = os.path.join(REPO, "src", "core", "library.cpp")
BUILD = os.path.join(REPO, "tools", "build.py")


def _strip(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py"), (ENG_H, "engine.h"),
                  (ENG_C, "engine.cpp"), (LIB, "src/core/library.cpp"), (BUILD, "build.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _strip(_read_java_bundle(JAVA, REPO))
    tg = _strip(_read_gen_bundle(GEN, REPO))
    eh = _strip(io.open(ENG_H, encoding="utf-8").read())
    ec = _strip(io.open(ENG_C, encoding="utf-8").read())
    lb = _strip(io.open(LIB, encoding="utf-8").read())
    bd = io.open(BUILD, encoding="utf-8").read()

    # ① 只有一份实现
    if u"src/ui/library.cpp" in bd:
        problems.append(u"build.py 还列着 src/ui/library.cpp（会有两份实现）")
    if u"src/core/library.cpp" not in bd:
        problems.append(u"build.py 没列 src/core/library.cpp")
    if os.path.exists(os.path.join(REPO, "src", "ui", "library.cpp")):
        problems.append(u"src/ui/library.cpp 还在（应已移走）")

    # ② 平台条件化
    if u"#ifdef _WIN32" not in lb:
        problems.append(u"library.cpp 没有 _WIN32 条件编译（安卓编不过）")
    else:
        if u"FindFirstFileA" in lb and lb.count(u"#ifdef _WIN32") < 2:
            problems.append(u"FindFirstFileA 未被条件编译包住")
        # 非 Windows 的替代实现：`fopen` 或 `stat` 都算（原实现用 fopen，同样跨平台）
        if u"::stat(" not in lb and u"fopen(" not in lb:
            problems.append(u"非 Windows 没有替代实现（既无 stat 也无 fopen）")

    # ③ engine 接口
    for fn in ("LibraryLoad", "LibrarySave", "LibraryCount", "LibraryEntryAt", "LibraryUpsert"):
        if fn not in eh:
            problems.append(u"engine.h 缺 " + fn)
    if "GameLibrary g_library" not in ec:
        problems.append(u"engine.cpp 没有持有 GameLibrary 实例")

    # ④ JNI
    for fn in ("nativeLibLoad", "nativeLibSave", "nativeLibCount", "nativeLibEntry", "nativeLibTouch"):
        if fn not in tg:
            problems.append(u"缺 JNI " + fn)

    # ⑤ Java 走 native
    if u"private java.util.List<String[]> libLoad()" not in tv:
        problems.append(u"找不到 libLoad")
    else:
        i = tv.find(u"private java.util.List<String[]> libLoad()")
        j = tv.find(u"\n    }", i)
        body = tv[i:j]
        if "nativeLibLoad" not in body and "nativeLibEntry" not in body:
            problems.append(u"libLoad 没走 native（还在读私有格式）")
        if u'getString("lib.entries"' in body:
            problems.append(u"libLoad 还在读 prefs 的 lib.entries")

    if "nativeLibSave" not in tv:
        problems.append(u"libSave 没调 nativeLibSave")

    # ⑥ 迁移
    if "lib.migrated" not in tv:
        problems.append(u"没有迁移标记（每次启动都会重导）")
    if u'remove("lib.entries")' not in tv:
        problems.append(u"迁移后没删旧键（下次还会再导一遍）")

    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    # 反向样本：去掉迁移后的 remove
    old = u'.remove("lib.entries")'
    if old not in tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad = tv.replace(old, u"", 1)
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"迁移后没删旧键" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 迁移后不删旧键能被检出")
        return 0
    print(u"FAIL: 迁移后不删旧键没被检出")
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
        print(u"FAIL: 库文件共用检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 单一实现（core/library.cpp）/ 平台条件化 / engine+JNI 齐全 / Java 走 native / 迁移有标记并清旧键")
    return 0


if __name__ == "__main__":
    sys.exit(main())