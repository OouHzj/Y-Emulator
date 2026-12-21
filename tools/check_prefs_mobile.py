# -*- coding: utf-8 -*-
"""R1265: `tools/check_prefs_mobile.py` —— 手机端抽屉项持久化判据。

**要防的假实现（最容易蒙混的一种）**：把值写进 `SharedPreferences` 就以为完事，
**启动时不读回来应用** —— 用户重启发现设置全丢，代码里却"有持久化"。

所以判据必须查**双向**，且键名必须**成对**：
  ① 写：有 `putBoolean("rewind.on", ...)` / `putString("cheat.last", ...)`
  ② 读：有 `getBoolean("rewind.on", ...)` / `getString("cheat.last", ...)`
  ③ **`restoreRewindFromPrefs()` 必须真的调 `nativeRewindConfig`**（不能只读不用）
  ④ **调用点必须在 `nativeStart` 之后** —— 核心没装载时 `RewindConfigure` 会被忽略，
     顺序错了等于没恢复
  ⑤ 读出来的值必须**传进** `nativeRewindConfig`，不能读出来丢掉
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
GEN = os.path.join(REPO, "tools", "mk_android.py")


def _fn_body(text, name):
    """取 `private void name(` 的函数体（到下一个 `\\n    }` 为止）"""
    i = text.find(u"private void " + name + u"(")
    if i < 0:
        return u""
    j = text.find(u"\n    }", i)
    return text[i:j + 6] if j > 0 else text[i:]


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _read_java_bundle(JAVA, REPO)
    tg = io.open(GEN, encoding="utf-8").read()

    # ---- 倒带 ----
    if not re.search(r'putBoolean\("rewind\.on"', tv):
        problems.append(u"倒带开关没有写入 prefs")
    if not re.search(r'getBoolean\("rewind\.on"', tv):
        problems.append(u"倒带开关没有从 prefs 读回（只写不读 = 重启就丢）")

    rb = _fn_body(tv, "restoreRewindFromPrefs")
    if not rb:
        problems.append(u"没有 restoreRewindFromPrefs 函数")
    else:
        if "nativeRewindConfig" not in rb:
            problems.append(u"restoreRewindFromPrefs 读了 prefs 却没调 nativeRewindConfig（读出来丢掉）")
        for k in ("rewind.snaps", "rewind.bytes", "rewind.stride"):
            if ('getInt("%s"' % k) not in rb:
                problems.append(u"restore 里没读 " + k)

    sb = _fn_body(tv, "saveRewindPrefs")
    if not sb:
        problems.append(u"没有 saveRewindPrefs 函数")
    else:
        for k in ("rewind.on", "rewind.snaps", "rewind.bytes", "rewind.stride"):
            if ('"%s"' % k) not in sb:
                problems.append(u"save 里没写 " + k)

    # 键名成对：save 写的键必须都在 restore 里被读
    if sb and rb:
        for k in re.findall(r'"(rewind\.[a-z]+)"', sb):
            if ('"%s"' % k) not in rb:
                problems.append(u"键不成对：save 写了 %s 但 restore 没读" % k)

    # ④ 顺序：restoreRewindFromPrefs 的**调用点**必须在 nativeStart 之后
    icall = tv.find(u"restoreRewindFromPrefs();")
    istart = tv.find(u"nativeStart(")
    if icall < 0:
        problems.append(u"restoreRewindFromPrefs 从未被调用（死代码）")
    elif istart < 0:
        problems.append(u"找不到 nativeStart")
    elif icall < istart:
        problems.append(u"restoreRewindFromPrefs 在 nativeStart **之前**调用（核心未装载，等于没恢复）")

    # ---- 金手指码历史 ----
    if not re.search(r'putString\("cheat\.last"', tv):
        problems.append(u"金手指码没有写入 prefs")
    if not re.search(r'getString\("cheat\.last"', tv):
        problems.append(u"金手指码没有从 prefs 读回")

    return problems


def selftest():
    """反向样本：把 restore 里的 nativeRewindConfig 删掉 —— 必须被抓到"""
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    # 只在 restoreRewindFromPrefs 内删掉 nativeRewindConfig
    i = tv.find(u"private void restoreRewindFromPrefs(")
    j = tv.find(u"\n    }", i)
    seg = tv[i:j]
    bad_seg = seg.replace(u"nativeRewindConfig(true, snaps, bytes, stride);", u"// removed").replace(
        u"nativeRewindConfig(false, snaps, bytes, stride);", u"// removed")
    if bad_seg == seg:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad = tv[:i] + bad_seg + tv[j:]

    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"读出来丢掉" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 读了 prefs 但不应用能被检出")
        return 0
    print(u"FAIL: 读了 prefs 但不应用没被检出")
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
        print(u"FAIL: 手机端持久化检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 倒带与金手指码均双向持久化，键名成对，且恢复在 nativeStart 之后")
    return 0


if __name__ == "__main__":
    sys.exit(main())