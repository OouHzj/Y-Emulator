# -*- coding: utf-8 -*-
"""R1217: `tools/check_cheats_path.py` —— 金手指链路判据。

**这份检查器的存在理由**：本轮真的踩到过一次"守卫误判"——
Java 侧调用了 `nativeCheatCount()`，于是生成器里已存在该**字符串**，
守卫以为做过了，**JNI 导出根本没加**，编译能过、运行必 UnsatisfiedLinkError。

所以判据必须看**全名符号**，不看短名：
  1. `ycore_jni.cpp` 有 5 个 `Java_ou_zz_hsh_YActivity_nativeCheat*` 全名导出；
  2. JNI 里真的调用了 `yeng::CheatCount/CheatName/CheatDesc/CheatEnabled/SetCheatEnabled`；
  3. `engine.cpp` 有对应转发，且**越界下标被挡**（`idx >= CheatCount()`）；
  4. Java 侧声明与调用都在；
  5. 状态**按名称**持久化（不是按下标）；
  6. 装载后**回放**（`applyCheatsByName` 被 `load` 路径调用）。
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
ENG = os.path.join(REPO, "src", "core", "engine.cpp")

# 必须按**函数全名**（带左括号）匹配 —— 否则把 Count 改名成 CountX 时
# 原串仍是子串，子串匹配会误判为"存在"（本轮真实踩到）
JNI_SYMS = [
    u"Java_ou_zz_hsh_YActivity_nativeCheatCount(",
    u"Java_ou_zz_hsh_YActivity_nativeCheatName(",
    u"Java_ou_zz_hsh_YActivity_nativeCheatDesc(",
    u"Java_ou_zz_hsh_YActivity_nativeCheatEnabled(",
    u"Java_ou_zz_hsh_YActivity_nativeSetCheat(",
]
ENG_SYMS = [
    (u"CheatCount 转发", r"int CheatCount\(\)"),
    (u"CheatName 转发", r"const char\* CheatName\(int"),
    (u"SetCheatEnabled 转发", r"void SetCheatEnabled\(int"),
    (u"越界下标被挡", r"idx < 0 \|\| idx >= g_core->CheatCount\(\)"),
]
JAVA_MARKERS = [
    (u"声明 nativeCheatCount", r"static\s+native\s+int\s+nativeCheatCount"),
    (u"面板", r"private void showCheats"),
    (u"开关控件", r"(?:android\.widget\.CheckBox|UiStyle\.makeSwitchTile)"),
    (u"按名称持久化键", r'"cheat\.on"'),
    (u"回放函数", r"private void applyCheatsByName"),
    (u"回放在装载路径", r"applyCheatsByName\(\);\s*// R1217"),
    (u"开关调用", r"nativeSetCheat\(idx, on\)"),
    (u"设备不支持时说明", r"没有提供金手指列表"),
]


def scan():
    problems = []
    for p, name in ((JNI, "ycore_jni.cpp"), (JAVA, "YActivity.java"), (ENG, "engine.cpp")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % name)
    if problems:
        return problems

    tj = io.open(JNI, encoding="utf-8").read()
    tv = _read_java_bundle(JAVA, REPO)
    te = io.open(ENG, encoding="utf-8").read()

    for sym in JNI_SYMS:
        if sym not in tj:
            problems.append(u"JNI 缺少导出：%s" % sym)
    for fn in (u"yeng::CheatCount(", u"yeng::CheatName(", u"yeng::CheatDesc(",
               u"yeng::CheatEnabled(", u"yeng::SetCheatEnabled("):
        if fn not in tj:
            problems.append(u"JNI 没有调用 %s" % fn)
    for name, pat in ENG_SYMS:
        if not re.search(pat, te):
            problems.append(u"engine 缺少：%s" % name)
    for name, pat in JAVA_MARKERS:
        if not re.search(pat, tv):
            problems.append(u"Java 缺少：%s" % name)

    # 按名称而非下标
    if re.search(r'getInt\("cheat\.on"', tv):
        problems.append(u"金手指状态按**下标**持久化了（列表顺序会变，必须按名称）")
    return problems


def selftest():
    tj = io.open(JNI, encoding="utf-8").read()
    import tempfile
    bad = tj.replace("Java_ou_zz_hsh_YActivity_nativeCheatCount", "Java_ou_zz_hsh_YActivity_nativeCheatCountX", 1)
    if bad == tj:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".cpp")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JNI
    try:
        globals()["JNI"] = tmp
        ok = any(u"JNI 缺少导出" in p for p in scan())
    finally:
        globals()["JNI"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 缺一个 JNI 全名导出能被检出")
        return 0
    print(u"FAIL: 缺导出没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"金手指链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 5 个 JNI 全名导出 + 5 个转发 + 越界挡板 + 按名称持久化 + 装载后回放")
    return 0


if __name__ == "__main__":
    sys.exit(main())