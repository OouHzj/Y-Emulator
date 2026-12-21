# -*- coding: utf-8 -*-
"""R1261: `tools/check_rewind_mobile.py` —— 手机端倒带判据。

**从 R1258 学到的教训**：上一个 checker 用 `"showXxxDialog()" not in tv` 判"有没有入口"，
而**方法声明本身** `private void showXxxDialog() {` 就满足了这个字符串 ——
结果抽屉里根本没有按钮，检查却全绿。**判据必须绑定到抽屉控件**：
必须存在 `drawerBtn(t("..."), ... showRewindDialog()` 这样的**控件调用**。

四层判据：
  ① `yeng` 门面有 `RewindConfigure/RewindPop/RewindCount`，且**复用 `RewindBuffer`**；
  ② `RunFrames` 里真的调了 `RewindTick()`（否则永远没有快照）；
  ③ JNI 三个函数齐全，且 Java 声明与之一致；
  ④ **抽屉里真的有按钮**（`drawerBtn(...showRewindDialog`）且按钮回调调了 native。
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


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py"),
                  (ENG_H, "engine.h"), (ENG_C, "engine.cpp")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _read_java_bundle(JAVA, REPO)
    tg = _read_gen_bundle(GEN, REPO)
    eh = io.open(ENG_H, encoding="utf-8").read()
    ec = io.open(ENG_C, encoding="utf-8").read()

    # ① 门面
    for fn in ("RewindConfigure", "RewindPop", "RewindCount"):
        if fn not in eh:
            problems.append(u"engine.h 缺 " + fn)
    if "RewindBuffer" not in ec:
        problems.append(u"engine.cpp 没有复用 RewindBuffer（会变成第二套倒带实现）")

    # ② RunFrames 里真的采样
    i = ec.find(u"void RunFrames(int n)")
    j = ec.find(u"\n}", i)
    body = ec[i:j] if i > 0 else u""
    if "RewindTick()" not in body:
        problems.append(u"RunFrames 里没有调 RewindTick()（永远不会有快照）")

    # ③ JNI
    for fn in ("nativeRewindConfig", "nativeRewindPop", "nativeRewindCount"):
        if fn not in tg:
            problems.append(u"生成器缺 " + fn)
    if not re.search(r'private static native boolean nativeRewindPop\(\);', tv):
        problems.append(u"Java 的 nativeRewindPop 声明签名不对")

    # ④ **抽屉控件**（关键：不能只查方法名）
    if not re.search(u'drawerBtn\\(t\\("倒带"\\), new View\\.OnClickListener\\(\\) \\{\\s*\\n\\s*@Override public void onClick\\(View v\\) \\{ showRewindDialog\\(\\); \\}', tg):
        problems.append(u"抽屉里没有「倒带」按钮（只有方法声明不算）")

    # 按钮回调里真的调了 native
    if "nativeRewindPop()" not in tv:
        problems.append(u"界面没有调用 nativeRewindPop")
    if "nativeRewindConfig(" not in tv:
        problems.append(u"界面没有调用 nativeRewindConfig")

    # 三种状态都被处理
    if u't("倒带未开启")' not in tv:
        problems.append(u"没处理「倒带未开启」")
    if u't("没有可回退的快照")' not in tv:
        problems.append(u"没处理「没有快照」")

    # ---- 顺带补 R1258 的漏判：金手指码入口也必须是真的抽屉按钮 ----
    if not re.search(u'drawerBtn\\(t\\("金手指码"\\), new View\\.OnClickListener\\(\\) \\{\\s*\\n\\s*@Override public void onClick\\(View v\\) \\{ showCheatTextDialog\\(\\); \\}', tg):
        problems.append(u"抽屉里没有「金手指码」按钮（R1258 漏掉的入口）")

    return problems


def selftest():
    tg = _read_gen_bundle(GEN, REPO)
    import tempfile
    # 把抽屉按钮删掉 —— 必须被抓到
    # R1334e / R1873: 用正则精准移除「倒带」按钮构造反向样本（兼容分页控制中心磁贴布局）
    bad = re.sub(
        r'drawerBtn\(t\("倒带"\), new View\.OnClickListener\(\) \{\s*\n\s*@Override public void onClick\(View v\) \{ showRewindDialog\(\); \}\s*\n\s*\}\)',
        u'null', tg, count=1)
    if bad == tg:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".py")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = GEN
    try:
        globals()["GEN"] = tmp
        ok = any(u"抽屉里没有「倒带」按钮" in p for p in scan())
    finally:
        globals()["GEN"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 抽屉按钮被删能被检出")
        return 0
    print(u"FAIL: 抽屉按钮被删没被检出")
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
        print(u"FAIL: 手机端倒带检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 门面复用 RewindBuffer / RunFrames 采样 / JNI 三件套 / 抽屉按钮 + 两种失败态，全部就位")
    return 0


if __name__ == "__main__":
    sys.exit(main())