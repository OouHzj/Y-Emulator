# -*- coding: utf-8 -*-
"""R1218: `tools/check_speed_path.py` —— 倍速链路判据。

**关键判据不是"有没有按钮"，而是"节拍有没有被改坏"**：
倍速必须靠**每拍跑几帧**实现，若有人把 `RunFrames(n)` 改回 `RunFrames(1)`，
画面会永远 1×，而按钮还在正常显示 —— 这种"看起来能用"的失效最难发现。

判据：
  1. JNI 有 `g_speedMilli` / `g_fastHold` / `g_speedAcc` 三个状态量；
  2. 循环里用**累加器**决定帧数，且**上限存在**（防低端机卡顿）；
  3. `RunFrames(n)` 用的是变量，不是常量 1；
  4. 快进是 `spd *= 4.0`（乘在当前倍速上），不是覆盖；
  5. 速度**夹在 250..4000**；
  6. Java 侧有 `SPEEDS` 表，含两端 250 与 4000；
  7. 持久化 `emu.speed` 读写成对；
  8. 快进按住：按下延迟启动、**抬手与 CANCEL 都要清**（否则永久卡 4×）；
  9. `OnTouch` 返回 `false`（否则点击事件收不到，循环功能失效）。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JNI = os.path.join(REPO, "android", "app", "src", "main", "jni", "ycore_jni.cpp")
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")

JNI_MARKERS = [
    (u"倍速状态量", r"std::atomic<int>\s+g_speedMilli"),
    (u"快进状态量", r"std::atomic<bool>\s+g_fastHold"),
    (u"累加器", r"static double g_speedAcc"),
    (u"累加器参与", r"g_speedAcc \+= spd"),
    (u"帧数上限", r"if \(n > 8\) n = 8"),
    (u"快进相乘", r"spd \*= 4\.0"),
    (u"导出 nativeSetSpeed", r"Java_ou_zz_hsh_YActivity_nativeSetSpeed\("),
    (u"导出 nativeSetFastHold", r"Java_ou_zz_hsh_YActivity_nativeSetFastHold\("),
    (u"速度下限夹取", r"if \(milli < 250\) milli = 250"),
    (u"速度上限夹取", r"if \(milli > 4000\) milli = 4000"),
]

JAVA_MARKERS = [
    (u"倍速表", r"SPEEDS = \{ 250, 500, 1000, 2000, 4000 \}"),
    (u"循环切换", r"private void cycleSpeed"),
    (u"按下延迟启动", r"postDelayed\(fastStart, 500\)"),
    (u"抬手清快进", r"fastHolding = false;"),
    (u"按钮", r'speedBtn\.setText\(speedLabel'),
    (u"装载后恢复", r'setSpeed\(prefs\.getInt\("emu\.speed"'),
]


def scan(jni=None, java=None):
    pj, pv = jni or JNI, java or JAVA
    problems = []
    for p, nm in ((pj, "ycore_jni.cpp"), (pv, "YActivity.java")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tj = io.open(pj, encoding="utf-8").read()
    tv = io.open(pv, encoding="utf-8").read()

    for name, pat in JNI_MARKERS:
        if not re.search(pat, tj):
            problems.append(u"JNI 缺少：%s" % name)
    for name, pat in JAVA_MARKERS:
        if not re.search(pat, tv):
            problems.append(u"Java 缺少：%s" % name)

    # 必须用变量帧数，不能退回常量 1
    # 必须带**分号**才算代码 —— 文件头注释里也写了 `RunFrames(1)`（无分号）
    code_lines = [ln for ln in tj.split("\n") if not ln.lstrip().startswith("//")]
    code = "\n".join(code_lines)
    if re.search(r"yeng::RunFrames\(1\)\s*;", code):
        problems.append(u"循环仍是 RunFrames(1); —— 倍速不会生效")
    elif not re.search(r"yeng::RunFrames\(n\)\s*;", code):
        problems.append(u"找不到 RunFrames(n);")

    # 持久化成对
    g = re.search(r'getInt\("emu\.speed"', tv) is not None
    p = re.search(r'putInt\("emu\.speed"', tv) is not None
    if g != p:
        problems.append(u"emu.speed 持久化不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"emu.speed 完全没有持久化")

    # CANCEL 必须清快进
    m = re.search(r"ACTION_CANCEL:(.{0,600}?)\n\s*default:", tv, re.S)
    if not m:
        problems.append(u"OnTouch 里找不到 ACTION_CANCEL 分支")
    elif "nativeSetFastHold(false)" not in m.group(1):
        problems.append(u"ACTION_CANCEL 没有清快进（会永久卡 4×）")

    # OnTouch 必须返回 false
    if not re.search(r"return false;\s*//\s*让点击继续传给 OnClickListener", tv):
        problems.append(u"OnTouch 没有返回 false（点击会被吞掉）")
    return problems


def selftest():
    tj = io.open(JNI, encoding="utf-8").read()
    import tempfile
    bad = tj.replace("yeng::RunFrames(n);", "yeng::RunFrames(1);", 1)
    if bad == tj:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".cpp")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        ok = any(u"RunFrames(1)" in p for p in scan(jni=tmp))
    finally:
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 退回常量 1 帧能被检出")
        return 0
    print(u"FAIL: 退化没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"倍速链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 10 项 JNI + 6 项 Java + 帧数用变量 + 快进可清 + 点击不被吞")
    return 0


if __name__ == "__main__":
    sys.exit(main())