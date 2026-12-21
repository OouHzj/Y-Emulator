# -*- coding: utf-8 -*-
"""R1277: `tools/check_save_export.py` —— R230 存档导出判据 + R228/R229 决策记录。

**R230 要防的假实现**：
  · 导出空 zip（一条存档都没有却给个文件）；
  · zip 里只有 `.sav` 没有 `manifest.txt` —— 用户拿到一堆 `slot3.sav` 不知道是哪个游戏；
  · **导出在主线程** —— 存档可能几 MB，主线程会 ANR；
  · 分享不走 `RecProvider`（用 `file://` 在 Android 7+ 会崩）。

**R228/R229 的决策也必须可查**：它们需要 `INTERNET`，而该权限在 `FORBIDDEN` 里。
这个冲突必须写进计划校准文档，否则下一个人会以为是"忘了做"。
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
CHK = os.path.join(REPO, "tools", "check_apk.py")
PLAN = os.path.join(REPO, "docs", "PLAN_ANDROID_NEXT50.md")


def _strip(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def _body(text, sig):
    i = text.find(sig)
    if i < 0:
        return u""
    j = text.find(u"{", i)
    if j < 0:
        return u""
    d = 0
    k = j
    while k < len(text):
        if text[k] == u"{":
            d += 1
        elif text[k] == u"}":
            d -= 1
            if d == 0:
                return text[j:k + 1]
        k += 1
    return text[j:]


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py"),
                  (CHK, "check_apk.py"), (PLAN, "PLAN_ANDROID_NEXT50.md")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _strip(_read_java_bundle(JAVA, REPO))
    tg = _strip(_read_gen_bundle(GEN, REPO))
    tc = io.open(CHK, encoding="utf-8").read()
    tp = io.open(PLAN, encoding="utf-8").read()

    # ① zip 结构
    bz = _body(tv, u"private java.io.File buildSaveZip()")
    if not bz:
        problems.append(u"找不到 buildSaveZip")
    else:
        if "ZipOutputStream" not in bz:
            problems.append(u"没有用 ZipOutputStream")
        if "manifest.txt" not in bz:
            problems.append(u"zip 里没有 manifest.txt（用户不知道槽属于哪个游戏）")
        if "slotThumb" not in bz:
            problems.append(u"没有带上缩略图")
        if "n == 0" not in bz or "delete()" not in bz:
            problems.append(u'没有处理「没有存档」的情况（会导出空 zip）')
        if "nativeCoreName" not in bz:
            problems.append(u"manifest 里没有核名")

    # ② 后台线程
    eb = _body(tv, u"private void exportAllSaves()")
    if not eb:
        problems.append(u"找不到 exportAllSaves")
    else:
        if "new Thread(" not in eb:
            problems.append(u"导出没有开后台线程（几 MB 的 zip 会 ANR）")
        if "recUri(" not in eb:
            problems.append(u"分享没走 RecProvider（file:// 在 Android 7+ 会崩）")

    # ③ 抽屉按钮
    if not re.search(u'drawerBtn\\(t\\("导出存档（zip）"\\)', tg):
        problems.append(u"抽屉里没有导出存档按钮")

    # ④ 权限策略：INTERNET 必须在 FORBIDDEN 里（这是 R228/R229 不做的依据）
    m = re.search(r"FORBIDDEN\s*=\s*\[(.*?)\]", tc, re.S)
    if not m:
        problems.append(u"check_apk.py 找不到 FORBIDDEN 列表")
    elif u"android.permission.INTERNET" not in m.group(1):
        problems.append(u"INTERNET 不在 FORBIDDEN 里 —— R228/R229 的决策依据不成立")

    # ⑤ 计划里必须写明这两条的决策
    if u"R228" not in tp or u"INTERNET" not in tp:
        problems.append(u"计划校准没写明 R228/R229 因 INTERNET 权限不做")

    return problems


def selftest():
    """反向样本：把导出改成主线程调用"""
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    i = tv.find(u"private void exportAllSaves()")
    j = tv.find(u"\n    }", i)
    seg = tv[i:j]
    bad_seg = seg.replace(u"new Thread(new Runnable() {", u"if (true) {", 1)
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
        ok = any(u"没有开后台线程" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 导出在主线程能被检出")
        return 0
    print(u"FAIL: 导出在主线程没被检出")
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
        print(u"FAIL: 存档导出检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: zip 含 manifest/缩略图 / 空则不导出 / 后台线程 / 走 RecProvider / INTERNET 仍在禁止表且计划已记决策")
    return 0


if __name__ == "__main__":
    sys.exit(main())