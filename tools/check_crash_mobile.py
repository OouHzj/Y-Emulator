# -*- coding: utf-8 -*-
"""R1270: `tools/check_crash_mobile.py` —— 崩溃兜底与日志导出判据。

**要防的假实现**：`setDefaultUncaughtExceptionHandler` 里弹 `Toast`/`AlertDialog` ——
崩溃瞬间 UI 线程已经不可靠，弹框可能不显示甚至再崩一次，**看起来有兜底其实什么都没有**。

判据：
  ① 真的装了 `Thread.setDefaultUncaughtExceptionHandler`
  ② 处理器里**必须写文件**（`FileOutputStream` + `crash.log`）
  ③ 处理器里**不许**出现 `Toast`/`AlertDialog`/`show(`（崩溃时 UI 不可靠）
  ④ 必须**转交上一个 handler**（`prev.uncaughtException`）—— 否则系统收不到崩溃，ANR/重启行为会异常
  ⑤ 日志导出必须在**后台线程**（`new Thread(...)`）里读取，不能在主线程做 IO
  ⑥ 启动时检查 `crash.log` 并提示
  ⑦ 抽屉里有「导出日志」按钮（绑定控件，不是只查方法名）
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


def _strip_comments(text):
    t = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def _method_body(text, sig):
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

    tv_raw = _read_java_bundle(JAVA, REPO)
    tg_raw = _read_gen_bundle(GEN, REPO)
    tv = _strip_comments(tv_raw)
    tg = _strip_comments(tg_raw)

    # ① 安装
    if "Thread.setDefaultUncaughtExceptionHandler" not in tv:
        problems.append(u"没有安装 setDefaultUncaughtExceptionHandler")

    # ②③④ 处理器体
    hb = _method_body(tv, u"private void installCrashHandler()")
    if not hb:
        problems.append(u"找不到 installCrashHandler")
    else:
        if "FileOutputStream" not in hb or "crash.log" not in hb and "crashFile" not in hb:
            problems.append(u"处理器没有写文件（崩溃时只可靠的是文件）")
        for bad in ("Toast", "AlertDialog", ".show("):
            if bad in hb:
                problems.append(u"处理器里出现 %s（崩溃时 UI 不可靠）" % bad)
        if "prev.uncaughtException" not in hb:
            problems.append(u"没有转交上一个 handler（系统收不到崩溃）")

    # ⑤ 导出在后台线程
    eb = _method_body(tv, u"private void exportLogs()")
    if not eb:
        problems.append(u"找不到 exportLogs")
    else:
        if "new Thread(" not in eb:
            problems.append(u"exportLogs 没有开后台线程（主线程做 IO 会 ANR）")
        if "readAllLogs" not in eb:
            problems.append(u"exportLogs 没有调 readAllLogs")

    # ⑥ 启动检查
    if "checkCrashOnStart()" not in tv:
        problems.append(u"启动时没有 checkCrashOnStart()（崩溃了也不会提示）")

    # ⑦ 抽屉按钮（控件，不是方法名）
    if not re.search(u'drawerBtn\\(t\\("导出日志"\\), new View\\.OnClickListener\\(\\) \\{\\s*\\n\\s*@Override public void onClick\\(View v\\) \\{ exportLogs\\(\\); \\}', tg):
        problems.append(u"抽屉里没有「导出日志」按钮（只有方法不算）")

    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    # 反向样本：在 crash handler 里塞一个 Toast
    i = tv.find(u"private void installCrashHandler()")
    j = tv.find(u"\n    }", i)
    seg = tv[i:j]
    bad_seg = seg.replace(u"if (prev != null) prev.uncaughtException(th, ex);",
                          u"Toast.makeText(YActivity.this, \"crash\", Toast.LENGTH_SHORT).show();", 1)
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
        ps = scan()
        ok = any(u"崩溃时 UI 不可靠" in p for p in ps) and any(u"没有转交" in p for p in ps)
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 处理器里用 Toast 能被检出")
        return 0
    print(u"FAIL: 处理器里用 Toast 没被检出")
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
        print(u"FAIL: 手机端崩溃兜底检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 崩溃只写文件不碰 UI / 转交系统 / 后台读日志 / 启动提示 / 抽屉按钮齐全")
    return 0


if __name__ == "__main__":
    sys.exit(main())