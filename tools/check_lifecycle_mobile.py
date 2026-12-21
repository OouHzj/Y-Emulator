# -*- coding: utf-8 -*-
"""R1268: `tools/check_lifecycle_mobile.py` —— 手机端后台切换的判据。

**要防的两个极端**：
  · `onPause` 里 `nativeStop()` —— 卸载核心，回来黑屏（**这就是修之前的 bug**）
  · `onResume` 里 `nativeStart()` —— 重新装载，**存档/进度全丢**，且会重复建线程

**正确形态**：暂停用 `nativeSetPaused(true/false)`，只有 `onDestroy` 才 `nativeStop()`。

判据：
  ① `onPause` 里**不许**有 `nativeStop()`
  ② `onPause` 必须调 `nativeSetPaused(true)`
  ③ `onResume` 必须调 `nativeSetPaused(false)`
  ④ `onResume` **不许**有 `nativeStart(`（会重新装载）
  ⑤ `onDestroy` 里**必须**有 `nativeStop()`（该卸载时得卸载）
  ⑥ 原生层：`g_paused` **有声明**且 `RenderLoop` 真的检查它
"""
import io
import os
import re
import sys

import sys as _sys_asl
if os.path.dirname(os.path.abspath(__file__)) not in _sys_asl.path:
    _sys_asl.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_gen_bundle as _read_gen_bundle
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
GEN = os.path.join(REPO, "tools", "mk_android.py")



def _strip_comments(text):
    """剥掉 // 行注释与 /* */ 块注释（正则版，非贪婪）

    **为什么不用手写状态机**：真实 Java 文件里字符串字面量可能含 `/*`，
    手写版会一路找到下一个 `*/`，吞掉大段代码（实测剥掉 3 万字符，连 onPause 都没了）。
    """
    t = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def _method_body(text, sig):
    """取以 sig 开头的方法体（到大括号配平）"""
    i = text.find(sig)
    if i < 0:
        return u""
    j = text.find(u"{", i)
    if j < 0:
        return u""
    depth = 0
    k = j
    while k < len(text):
        if text[k] == u"{":
            depth += 1
        elif text[k] == u"}":
            depth -= 1
            if depth == 0:
                return text[j:k + 1]
        k += 1
    return text[j:]


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv_raw = io.open(JAVA, encoding="utf-8").read()
    tg_raw = _read_gen_bundle(GEN, REPO)
    # 先剥注释 —— 否则注释里的 "nativeStop()" 会被当成真实调用
    tv = _strip_comments(tv_raw)
    tg = _strip_comments(tg_raw)

    op = _method_body(tv, u"protected void onPause()")
    orr = _method_body(tv, u"protected void onResume()")
    od = _method_body(tv, u"protected void onDestroy()")

    if not op:
        problems.append(u"找不到 onPause")
    else:
        if "nativeStop()" in op:
            problems.append(u"onPause 里调了 nativeStop()（会卸载核心，回来黑屏）")
        if "nativeSetPaused(true)" not in op:
            problems.append(u"onPause 没有 nativeSetPaused(true)")

    if not orr:
        problems.append(u"找不到 onResume")
    else:
        if "nativeSetPaused(false)" not in orr:
            problems.append(u"onResume 没有 nativeSetPaused(false)（回来后不会恢复）")
        if "nativeStart(" in orr:
            problems.append(u"onResume 里调了 nativeStart()（会重新装载，进度全丢）")

    if not od:
        problems.append(u"找不到 onDestroy")
    elif "nativeStop()" not in od:
        problems.append(u"onDestroy 没有 nativeStop()（该卸载时没卸载）")

    # 原生层
    if u"std::atomic<bool> g_paused{false};" not in tg:
        problems.append(u"原生层没有 g_paused 的**声明**（只有使用不算）")
    lr = _method_body(tg, u"void RenderLoop()")
    if not lr:
        problems.append(u"找不到 RenderLoop")
    elif "g_paused.load()" not in lr:
        problems.append(u"RenderLoop 没有检查 g_paused（暂停不会生效）")

    return problems


def selftest():
    tv = io.open(JAVA, encoding="utf-8").read()
    import tempfile
    # 反向样本：把 onPause 改回 nativeStop()
    i = tv.find(u"protected void onPause()")
    j = tv.find(u"\n    }", i)
    seg = tv[i:j]
    bad_seg = seg.replace(u"nativeSetPaused(true);", u"nativeStop();")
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
        ok = any(u"onPause 里调了 nativeStop()" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— onPause 用 nativeStop 能被检出")
        return 0
    print(u"FAIL: onPause 用 nativeStop 没被检出")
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
        print(u"FAIL: 手机端生命周期检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: onPause 只暂停不卸载 / onResume 恢复不重载 / onDestroy 才卸载 / 原生 g_paused 生效")
    return 0


if __name__ == "__main__":
    sys.exit(main())