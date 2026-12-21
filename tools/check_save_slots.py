# -*- coding: utf-8 -*-
"""R1216: `tools/check_save_slots.py` —— 存档槽链路的静态判据。

**为什么不能只说"有存档"**：存档最怕三件事 ——
  ① **大小猜错**（存档从 25KB 到 5MB 不等，写越界）；
  ② **只存不缩略图**（存档列表无法辨认，等于没有列表）；
  ③ **写盘失败静默**（用户以为存了，实际没有）。

判据：
  1. JNI 导出 `nativeSaveSize` / `nativeSaveState` / `nativeLoadState` / `nativeGrabThumb`；
  2. `nativeSaveState` **先比对容量再写**（拒绝越界）；
  3. Java **先问大小再分配**（`nativeSaveSize()` 出现在 `new byte[` 之前）；
  4. 缩略图**真的抓帧**（`nativeGrabThumb` 被调用）并落 PNG；
  5. 读写失败**都有日志**，不静默；
  6. 目录是 **App 私有** `getFilesDir()`（不申请存储权限）；
  7. 槽数常量 = 10，且列表同时提供读（点）与存（长按）。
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

JNI_MARKERS = [
    (u"导出 nativeSaveSize", r"Java_ou_zz_hsh_YActivity_nativeSaveSize"),
    (u"导出 nativeSaveState", r"Java_ou_zz_hsh_YActivity_nativeSaveState"),
    (u"导出 nativeLoadState", r"Java_ou_zz_hsh_YActivity_nativeLoadState"),
    (u"导出 nativeGrabThumb", r"Java_ou_zz_hsh_YActivity_nativeGrabThumb"),
    (u"容量不足拒绝写", r"out\.size\(\)\s*>\s*cap"),
    (u"调用 yeng::SaveState", r"yeng::SaveState\("),
    (u"调用 yeng::LoadState", r"yeng::LoadState\("),
    (u"抓上屏", r"yeng::Screen\(0,"),
]

JAVA_MARKERS = [
    (u"槽数 10", r"SLOT_COUNT\s*=\s*10"),
    (u"私有目录", r"getFilesDir\(\),\s*\"saves\""),
    (u"先问大小", r"nativeSaveSize\(\)"),
    (u"缩略图抓帧", r"nativeGrabThumb\("),
    (u"PNG 落盘", r"CompressFormat\.PNG"),
    (u"读档入口", r"private boolean loadFromSlot"),
    (u"存档入口", r"private boolean saveToSlot"),
    (u"列表浮层", r"private void showSlots"),
    (u"点=读档", r"setOnClickListener\(new View\.OnClickListener"),
    (u"长按=存档", r"setOnLongClickListener\(new View\.OnLongClickListener"),
    (u"存档按钮", r'saveBtn\.setText\((?:t\()?"存档"\)?\)'),
]


def _method_body(text, header):
    """按大括号配平取方法体 —— 判据必须在**方法内**成立，不能靠全文搜索。"""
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


def scan(jni=None, java=None):
    pj, pv = jni or JNI, java or JAVA
    problems = []
    if not os.path.exists(pj):
        return [u"ycore_jni.cpp 不存在"]
    if not os.path.exists(pv):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tj = io.open(pj, encoding="utf-8").read()
    tv = _read_java_bundle(pv, REPO)

    for name, pat in JNI_MARKERS:
        if not re.search(pat, tj):
            problems.append(u"JNI 缺少：%s" % name)
    for name, pat in JAVA_MARKERS:
        if not re.search(pat, tv):
            problems.append(u"Java 缺少：%s" % name)

    # 顺序：必须先 nativeSaveSize 拿到大小，再分配数组（**只看 saveToSlot 体内**）
    body = _method_body(tv, "private boolean saveToSlot(int i)")
    if body is None:
        problems.append(u"找不到 saveToSlot")
        i_size = i_alloc = -1
    else:
        i_size = body.find("nativeSaveSize()")
        i_alloc = body.find("new byte[need]")
    if i_size < 0:
        problems.append(u"saveToSlot 没先调 nativeSaveSize")
    elif i_alloc < 0:
        problems.append(u"没有按 need 分配数组（可能写死大小）")
    elif i_size > i_alloc:
        problems.append(u"先分配后问大小（顺序反了）")

    # 静默失败检查：读写路径里必须有 Log
    for fn in (u"private boolean saveToSlot", u"private boolean loadFromSlot"):
        seg_start = tv.find(fn)
        if seg_start < 0:
            continue
        seg = tv[seg_start:seg_start + 1200]
        if "Log.i(" not in seg:
            problems.append(u"%s 里没有日志（失败会静默）" % fn)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    # 把「先问大小」改回固定大小，必须被检出
    bad = tv.replace("byte[] buf = new byte[need];", "byte[] buf = new byte[6 * 1024 * 1024];", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        ok = any(u"按 need 分配" in p for p in scan(java=tmp))
    finally:
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 写死存档大小能被检出")
        return 0
    print(u"FAIL: 写死大小没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"存档槽检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: JNI 8 项 + Java 11 项 + 先问大小 + 缩略图真抓 + 失败有日志")
    return 0


if __name__ == "__main__":
    sys.exit(main())