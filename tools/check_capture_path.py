# -*- coding: utf-8 -*-
"""R1219: `tools/check_capture_path.py` —— 截图/录屏链路判据。

**判据重点不是"有按钮"，而是三件会让功能悄悄失效的事**：
  ① **尺寸从哪来** —— 写死尺寸就会在不同核上截出花屏（各核分辨率不同）；
  ② **权限有没有偷偷变多** —— MediaStore 路线本应**零新权限**，一旦有人退回
     `WRITE_EXTERNAL_STORAGE`，`android-apk-clean` 会红，但这里先自查一遍；
  ③ **定时器有没有清** —— 录屏 Handler 不清的话退出后还在取帧、还在写盘。

判据：
  1. JNI 有 `nativeScreenSize` / `nativeGrabPixels`，且尺寸**打包返回**；
  2. Java **按 `nativeScreenSize` 结果分配**，不写死宽高；
  3. API≥29 走 `MediaStore`，<29 走 `getExternalFilesDir`（**两条都不需权限**）；
  4. 录屏有**帧数上限**且达到上限**自动结束并打包**；
  5. 打包成 ZIP（`ZipOutputStream` + `putNextEntry`）；
  6. `Handler` 定时器在**结束 / 上限 / onDestroy 三处都清**（`removeCallbacks`）；
  7. 用到的权限**不含**任何写外部存储权限。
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
MANIFEST = os.path.join(REPO, "android", "app", "src", "main", "AndroidManifest.xml")

JNI_MARKERS = [
    (u"导出 nativeScreenSize", r"Java_ou_zz_hsh_YActivity_nativeScreenSize\("),
    (u"导出 nativeGrabPixels", r"Java_ou_zz_hsh_YActivity_nativeGrabPixels\("),
    (u"尺寸打包返回", r"\(\(jint\)w << 16\) \| \(jint\)h"),
    (u"容量检查", r"GetArrayLength\(dst\) < tw \* th"),
]

JAVA_MARKERS = [
    (u"按核尺寸分配", r"nativeScreenSize\(0\)"),
    (u"高位取宽", r">>> 16\) & 0xFFFF"),
    (u"MediaStore 路线", r"MediaStore\.Images\.Media\.EXTERNAL_CONTENT_URI"),
    (u"低版本路线", r"getExternalFilesDir\(Environment\.DIRECTORY_PICTURES\)"),
    (u"帧数上限", r"REC_MAX = 600"),
    (u"达上限自动结束", r"REC_MAX.*\u5e27\u4e0a\u9650"),
    (u"ZIP 打包", r"ZipOutputStream"),
    (u"写 ZIP 条目", r"putNextEntry"),
    (u"定时取帧", r"recHandler\.postDelayed\(recTick"),
    (u"截图按钮", r'shotBtn\.setText\((?:t\()?"截图"\)?\)'),
]

FORBIDDEN_PERMS = [
    "WRITE_EXTERNAL_STORAGE",
    "MANAGE_EXTERNAL_STORAGE",
    "READ_MEDIA_IMAGES",
    "READ_MEDIA_VIDEO",
]


def scan():
    problems = []
    for p, nm in ((JNI, "ycore_jni.cpp"), (JAVA, "YActivity.java"), (MANIFEST, "AndroidManifest.xml")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tj = io.open(JNI, encoding="utf-8").read()
    tv = _read_java_bundle(JAVA, REPO)
    tm = io.open(MANIFEST, encoding="utf-8").read()

    for name, pat in JNI_MARKERS:
        if not re.search(pat, tj):
            problems.append(u"JNI 缺少：%s" % name)
    for name, pat in JAVA_MARKERS:
        if not re.search(pat, tv):
            problems.append(u"Java 缺少：%s" % name)

    # 不许写死宽高
    if re.search(r"grabBitmap\(0,\s*\d{2,4},\s*\d{2,4}\)", tv):
        problems.append(u"截图尺寸写死了（各核分辨率不同，会花屏）")

    # 定时器必须在三处清
    n_remove = len(re.findall(r"recHandler\.removeCallbacks\(recTick\)", tv))
    if n_remove < 3:
        problems.append(u"recHandler 只清了 %d 处（结束/上限/退出三处都要清）" % n_remove)

    # 权限不得变多
    # 先剥掉 XML 注释 —— 清单里写着「删掉 MANAGE_EXTERNAL_STORAGE」的说明文字，
    # 不剥注释会把说明当成真的权限声明
    tm_nc = re.sub(r"<!--.*?-->", "", tm, flags=re.S)
    for p in FORBIDDEN_PERMS:
        if p in tm_nc:
            problems.append(u"清单里出现了 %s（本功能应零新权限）" % p)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    bad = tv.replace("recHandler.removeCallbacks(recTick);", "", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"只清了" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 漏清一处定时器能被检出")
        return 0
    print(u"FAIL: 漏清定时器没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"截图/录屏链路检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 尺寸不写死 + 两条零权限路线 + 帧数上限 + 定时器三处清")
    return 0


if __name__ == "__main__":
    sys.exit(main())