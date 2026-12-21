#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""check_mobile_save.py —— R1329: 真机跨进程存档验证。

用法：
    python tools/check_mobile_save.py [--rom PATH] [--keep]

判据（四条，缺一不可）：
    1. 存档写入 > 0 字节
    2. pidof 为空（进程确实被杀）
    3. 读档 > 0 字节
    4. 右半屏画面哈希一致（左半屏可能被抽屉遮挡，不参与比较）

为什么要这四条：只验"写入成功"不够 —— 存档的价值全在"重启后能接上"。
本工具用日志（`存档：槽 N 写入 M 字节` / `读档：槽 N 成功（M 字节）`）做判据，
不靠猜、不靠肉眼。
"""
import argparse
import hashlib
import io
import os
import re
import subprocess
import sys
import time

ADB = os.environ.get("ADB", r"D:\android-env\sdk\platform-tools\adb.exe")
PKG = "ou.zz.hsh"
ACT = "ou.zz.hsh/.YActivity"
DEFAULT_ROM = "/sdcard/Android/data/ou.zz.hsh/files/mm.nds"
OUT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                   "out", "mobile-save")
UIX = os.path.join(OUT, "_u.xml")


def sh(*a, t=90):
    return subprocess.run([ADB] + list(a), capture_output=True, timeout=t)


def dump():
    sh("shell", "uiautomator", "dump", "/sdcard/_u.xml")
    sh("pull", "/sdcard/_u.xml", UIX)
    try:
        return io.open(UIX, encoding="utf-8", errors="replace").read()
    except OSError:
        return u""


def find(xml, txt):
    m = re.search(r'text="%s"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"' % re.escape(txt), xml)
    if not m:
        return None
    return ((int(m.group(1)) + int(m.group(3))) // 2,
            (int(m.group(2)) + int(m.group(4))) // 2)


def find_nth(xml, txt, n):
    pat = r'text="%s"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"' % re.escape(txt)
    hits = re.findall(pat, xml)
    if n >= len(hits):
        return None
    g = hits[n]
    return ((int(g[0]) + int(g[2])) // 2, (int(g[1]) + int(g[3])) // 2)


def tap(x, y, w=2.0):
    sh("shell", "input", "tap", str(x), str(y))
    time.sleep(w)


def logs():
    return (sh("logcat", "-d", "-s", "YCore").stdout or b"").decode("utf-8", "replace")


def right_hash(name):
    """右半屏哈希 —— 抽屉在左侧，够不到右边。"""
    p = os.path.join(OUT, name)
    sh("shell", "screencap", "-p", "/sdcard/_s.png")
    sh("pull", "/sdcard/_s.png", p)
    try:
        from PIL import Image
    except ImportError:
        return None
    img = Image.open(p).convert("RGB")
    w, h = img.size
    crop = img.crop((int(w * 0.55), 0, w, int(h * 0.60)))
    return hashlib.md5(crop.tobytes()).hexdigest()


def close_drawer():
    for _ in range(3):
        xml = dump()
        p = find(xml, u"\u5173\u95ed")
        if not p:
            return True
        tap(p[0], p[1], 1.5)
    return False


def open_slot_panel():
    xml = dump()
    p = find(xml, u"\u2630")
    if not p:
        return False
    tap(p[0], p[1], 2.0)
    if u"\u5173\u95ed" not in dump():
        return False
    for _ in range(5):
        xml = dump()
        if u"\u5b58\u6863" in xml:
            break
        m = re.search(r'class="android.widget.ScrollView"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"', xml)
        if not m:
            return False
        cx = (int(m.group(1)) + int(m.group(3))) // 2
        sh("shell", "input", "swipe", str(cx), str(int(m.group(4)) - 60),
           str(cx), str(int(m.group(2)) + 60), "400")
        time.sleep(1.2)
    xml = dump()
    p = find(xml, u"\u5b58\u6863")
    if not p:
        return False
    tap(p[0], p[1], 2.5)
    return u"\u69fd 1" in dump()


def launch(rom):
    sh("shell", "am", "force-stop", PKG)
    time.sleep(1.0)
    sh("shell", "am", "start", "-a", "android.intent.action.VIEW",
       "-d", "file://" + rom, "-t", "application/octet-stream", "-n", ACT)
    time.sleep(12)
    xml = dump()
    if u"\u4e0a\u6b21\u5f02\u5e38\u9000\u51fa" in xml:
        p = find(xml, u"\u5173\u95ed")
        if p:
            tap(p[0], p[1], 1.5)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--rom", default=DEFAULT_ROM)
    ap.add_argument("--keep", action="store_true", help="保留截图")
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)

    print("[1/4] 启动 + 推进到取名界面")
    launch(a.rom)
    tap(1325, 1017, 3.0)
    for _ in range(3):
        tap(2286, 886, 2.0)
    close_drawer()
    hA = right_hash("A_right.png")
    print("      右半屏哈希:", hA)

    print("[2/4] 存档到槽 1")
    sh("logcat", "-c")
    if not open_slot_panel():
        print("      FAIL: 存档面板打不开")
        return 1
    xml = dump()
    p = find_nth(xml, u"\u5b58", 0)
    tap(p[0], p[1], 4.0)
    saved = [ln for ln in logs().splitlines() if u"\u5b58\u6863\uff1a\u69fd" in ln]
    saved_n = 0
    if saved:
        m = re.search(r"(\d+)\s*\u5b57\u8282", saved[-1])
        saved_n = int(m.group(1)) if m else 0
    print("      写入", saved_n, "字节")

    print("[3/4] 杀进程")
    sh("shell", "am", "force-stop", PKG)
    time.sleep(2)
    pid = (sh("shell", "pidof", PKG).stdout or b"").decode().strip()
    print("      PID:", pid if pid else "(已退出)")

    print("[4/4] 重启 + 读档")
    launch(a.rom)
    sh("logcat", "-c")
    if not open_slot_panel():
        print("      FAIL: 存档面板打不开")
        return 1
    xml = dump()
    p = find_nth(xml, u"\u8bfb", 0)
    tap(p[0], p[1], 5.0)
    loaded = [ln for ln in logs().splitlines() if u"\u8bfb\u6863\uff1a\u69fd" in ln]
    loaded_n = 0
    if loaded:
        m = re.search(r"(\d+)\s*\u5b57\u8282", loaded[-1])
        loaded_n = int(m.group(1)) if m else 0
    print("      读回", loaded_n, "字节")
    close_drawer()
    hB = right_hash("B_right.png")

    c1 = saved_n > 0
    c2 = not pid
    c3 = loaded_n > 0
    c4 = (hA is not None and hA == hB)
    print()
    print("=== 判定 ===")
    print("  1 存档写入 > 0 :", "PASS" if c1 else "FAIL", "(%d)" % saved_n)
    print("  2 进程被杀掉   :", "PASS" if c2 else "FAIL")
    print("  3 读档 > 0     :", "PASS" if c3 else "FAIL", "(%d)" % loaded_n)
    print("  4 右半屏一致   :", "PASS" if c4 else "FAIL")
    ok = all([c1, c2, c3, c4])
    print()
    print("OK: 跨进程存档恢复成功" if ok else "FAIL: 跨进程存档恢复未通过")
    if not a.keep:
        for f in ("A_right.png", "B_right.png"):
            p2 = os.path.join(OUT, f)
            if os.path.exists(p2):
                pass   # 保留，便于失败时排查
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
