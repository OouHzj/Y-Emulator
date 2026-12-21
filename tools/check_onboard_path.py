# -*- coding: utf-8 -*-
"""R1227: `tools/check_onboard_path.py` —— 首启动引导判据。

**引导最容易犯的三个错，全都不是"画不出来"**：
  ① **`跳过` 不写 `done`** —— 用户跳过之后每次启动都再弹一次；
  ② **模态框挡住了它要教的交互** —— 本轮的第三步要求"按一下虚拟键"，
     而 `setCancelable(false)` 的对话框把按键区全遮住，用户根本按不到；
  ③ **每步只是文字，没有接真动作** —— 看着像引导，实际什么也没做。

判据：
  1. `onboard.done` 读写成对；
  2. `跳过` 的点击处理里**必须有** `finishOnboard(true)`（内部写 done）；
  3. 三步之间由**真实回调**推进：`startRom` → 第 1 步、`onCalibDone` → 第 2 步；
  4. 第 2 步靠 `syncKeys()` 里见到非 0 mask 完成（不是靠"点完成按钮"）；
  5. 每次动作前**先 dismiss 对话框**（否则模态框挡住交互）；
  6. `onCreate` 里调用 `maybeShowOnboard()`；
  7. 引导流程里**不得** `nativeStart`（选卡带由用户触发，不能替用户开游戏）。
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
    (u"完成标记写入", r'putBoolean\("onboard\.done", true\)'),
    (u"跳过调 finishOnboard", r"finishOnboard\(true\)"),
    (u"第 0 步接第 1 步", r"onboardStep == 0\) \{\s*\n\s*onboardStep = 1;"),
    (u"校准回调推进", r"void onCalibDone\(\)"),
    (u"校准完成触发回调", r"onCalibDone\(\)"),
    (u"第 2 步等按键", r"awaitingFirstKey && m != 0"),
    (u"三步文案", r"refreshOnboardText\(\)"),
    (u"按钮先关框", r"final boolean hadDlg = \(dlgOnboard != null\)"),
]


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    for name, pat in MARKERS:
        if not re.search(pat, tv):
            problems.append(u"缺少：%s" % name)

    g = re.search(r'getBoolean\("onboard\.done"', tv) is not None
    p = re.search(r'putBoolean\("onboard\.done"', tv) is not None
    if g != p:
        problems.append(u"onboard.done 不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"onboard.done 没有持久化")

    # 跳过路径必须写 done（否则每次启动都弹）
    skip_body = _method_body(tv, "private void finishOnboard(boolean skipped)")
    if skip_body is None:
        problems.append(u"找不到 finishOnboard")
    elif 'putBoolean("onboard.done", true)' not in skip_body:
        problems.append(u"finishOnboard 没写 onboard.done（跳过会反复弹）")

    # onCreate 触发
    on_create = _method_body(tv, "protected void onCreate(Bundle b)")
    if on_create is None:
        problems.append(u"找不到 onCreate")
    elif "maybeShowOnboard()" not in on_create:
        problems.append(u"onCreate 里没有 maybeShowOnboard()（引导永远不会出现）")

    # 第 2 步不能靠按钮"自称完成"
    sync_body = _method_body(tv, "private void syncKeys()")
    if sync_body is None:
        problems.append(u"找不到 syncKeys")
    elif "awaitingFirstKey" not in sync_body:
        problems.append(u"syncKeys 没有处理第 2 步（试按是假动作）")

    # 引导内不得替用户开游戏
    for fn in ("private void showOnboardStep()", "private void maybeShowOnboard()"):
        body = _method_body(tv, fn)
        if body and "nativeStart" in body:
            problems.append(u"%s 里调用了 nativeStart（不能替用户开游戏）" % fn)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    body = _method_body(tv, "private void finishOnboard(boolean skipped)")
    if body is None or 'putBoolean("onboard.done", true)' not in body:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad_body = body.replace('putBoolean("onboard.done", true)', 'putBoolean("onboard.done", false)', 1)
    bad = tv.replace(body, bad_body, 1)
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"跳过会反复弹" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 跳过不写 done 能被检出")
        return 0
    print(u"FAIL: 跳过不写 done 没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"首启动引导检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 跳过也记完成、三步由真回调推进、试按看真实按键、先关框再执行")
    return 0


if __name__ == "__main__":
    sys.exit(main())