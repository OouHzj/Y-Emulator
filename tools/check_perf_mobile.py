# -*- coding: utf-8 -*-
"""R1272: `tools/check_perf_mobile.py` —— 手机端性能剖析判据。

**要防的假实现**：
  · 面板显示"FPS 60"但**从未真正统计**（写死或估算）；
  · 统计了但**不区分模拟与呈现** —— 那样用户报告"卡"时还是不知道该优化哪一段；
  · "掉帧"按"帧数少于 60"算 —— **那是错的**：掉帧是**该画的那一拍没按时画出来**。

判据：
  ① 原生侧有三段计时器（模拟/呈现/总拍）**且都在 RenderLoop 里累加**；
  ② **掉帧按 `now > next` 判定**（迟到拍），不是按帧数推算；
  ③ `nativePerfStats` **读后清零**（否则面板显示的是开机以来的累计值，看不出实时变化）；
  ④ 面板**每秒刷新**且 `onDismiss` 里**移除回调**（否则关了还跑，白耗电）；
  ⑤ 抽屉里有「性能」按钮（绑定控件）。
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


def _strip(text):
    t = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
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
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _strip(io.open(JAVA, encoding="utf-8").read())
    tg = _strip(_read_gen_bundle(GEN, REPO))

    # ① 三段计时器
    for v in ("g_perfSimUs", "g_perfBlitUs", "g_perfTotalUs"):
        if (u"std::atomic<long long> " + v) not in tg:
            problems.append(u"缺计时器 %s 的声明" % v)
    lr = _body(tg, u"void RenderLoop()")
    if not lr:
        problems.append(u"找不到 RenderLoop")
    else:
        for v in ("g_perfSimUs", "g_perfBlitUs", "g_perfTotalUs"):
            if v not in lr:
                problems.append(u"RenderLoop 没有累加 %s（有声明没使用）" % v)

    # ② 掉帧按 now > next（支持 R1803 抽离至 android_bridge.cpp::FramePacer::Advance）
    bridge_p = os.path.join(REPO, "src", "core", "android_bridge.cpp")
    tb = _strip(io.open(bridge_p, encoding="utf-8").read()) if os.path.exists(bridge_p) else u""
    if "g_perfLate" not in lr:
        problems.append(u"RenderLoop 没有统计迟到拍")
    else:
        has_legacy = bool(re.search(r"clock::now\(\)\s*>\s*next", lr))
        has_pacer = (u"pacer.Advance(" in lr and u"ps.late" in lr and
                     u"nowUs <= nextUs" in tb and u"step.late = true" in tb)
        if not (has_legacy or has_pacer):
            problems.append(u"掉帧不是按 now > next 判定（按帧数推算不算掉帧）")

    # ③ 读后清零
    jni = _body(tg, u'Java_ou_zz_hsh_YActivity_nativePerfStats')
    if not jni:
        problems.append(u"找不到 nativePerfStats")
    else:
        for v in ("g_perfSimUs", "g_perfBlitUs", "g_perfTotalUs", "g_perfLate"):
            if (v + ".exchange(0)") not in jni:
                problems.append(u"%s 没有读后清零（面板会显示累计值）" % v)

    # ④ 每秒刷新 + 关闭时移除回调
    pb = _body(tv, u"private void showPerfPanel()")
    if not pb:
        problems.append(u"找不到 showPerfPanel")
    else:
        if "postDelayed(this, 1000)" not in pb:
            problems.append(u"面板没有每秒刷新")
        if "removeCallbacksAndMessages" not in pb:
            problems.append(u"关闭面板时没移除回调（关了还跑，白耗电）")
        if "nativePerfStats" not in pb:
            problems.append(u"面板没有读统计")

    # ⑤ 抽屉按钮
    if not re.search(u'drawerBtn\\(t\\("性能"\\), new View\\.OnClickListener\\(\\) \\{\\s*\\n\\s*@Override public void onClick\\(View v\\) \\{ showPerfPanel\\(\\); \\}', tg):
        problems.append(u"抽屉里没有「性能」按钮（只有方法不算）")

    return problems


def selftest():
    tv = io.open(JAVA, encoding="utf-8").read()
    import tempfile
    i = tv.find(u"private void showPerfPanel()")
    j = tv.find(u"\n    }", i)
    seg = tv[i:j]
    bad_seg = seg.replace(u"perfHandler.removeCallbacksAndMessages(null);", u"", 1)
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
        ok = any(u"关闭面板时没移除回调" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 不移除回调能被检出")
        return 0
    print(u"FAIL: 不移除回调没被检出")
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
        print(u"FAIL: 手机端性能剖析检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 三段计时 / 迟到拍判掉帧 / 读后清零 / 每秒刷新且关闭清理 / 抽屉按钮齐全")
    return 0


if __name__ == "__main__":
    sys.exit(main())