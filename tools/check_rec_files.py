# -*- coding: utf-8 -*-
"""R1236: `tools/check_rec_files.py` —— 录屏文件管理判据。

**要防的是"看起来管起来了"**：
  ① **目录有两个来源** —— 一处改了另一处没改，列表就看不见新录的文件；
  ② **`listFiles()` 返回 null 没判** —— 目录权限/未挂载时直接 NPE；
  ③ **导出的 API 版本门槛没判** —— `RELATIVE_PATH` 在 API 29 以下不存在，会抛异常；
  ④ **导出到 `MediaStore.Video` 却写成 `Images`** —— 文件会出现在图片区且类型不符。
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
MANIFEST = os.path.join(REPO, "android", "app", "src", "main", "AndroidManifest.xml")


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


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv_act = io.open(JAVA, encoding="utf-8").read()
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    # ① 目录单一来源（排除独立 ContentProvider 类 RecProvider.java）
    n_dir = tv_act.count('getExternalFilesDir(Environment.DIRECTORY_MOVIES)')
    if n_dir != 1:
        problems.append(u"录制目录有 %d 处来源（应只有 recDir() 一处）" % n_dir)
    if "_recDir()" in tv or "new File(recDir()" not in tv:
        problems.append(u"录制路径没有用 recDir()")

    # ② listFiles 判空
    body = _method_body(tv, "private File[] recFiles()")
    if body is None:
        problems.append(u"找不到 recFiles()")
    else:
        if "listFiles()" not in body:
            problems.append(u"recFiles 没有 listFiles()")
        if "== null" not in body:
            problems.append(u"listFiles() 没有判空（会 NPE）")
        if "lastModified()" not in body:
            problems.append(u"没有按时间排序（最近录的会沉底）")

    # ③④ 导出
    ex = _method_body(tv, "private void exportToGallery(File f)")
    if ex is None:
        problems.append(u"找不到 exportToGallery")
    else:
        if "Build.VERSION.SDK_INT < 29" not in ex:
            problems.append(u"导出没有 API 29 门槛（RELATIVE_PATH 在低版本会抛）")
        if "MediaStore.Video.Media" not in ex:
            problems.append(u"没有用 MediaStore.Video")
        if "MediaStore.Images" in ex:
            problems.append(u"导出误用了 MediaStore.Images")
        if "RELATIVE_PATH" not in ex:
            problems.append(u"没有设置 RELATIVE_PATH")

    # 删除与清空
    if "ff.delete()" not in tv:
        problems.append(u"没有单条删除")
    if u'清空全部' not in tv:
        problems.append(u"没有清空全部")
    if "toast(t(\"删除失败\"))" not in tv:
        problems.append(u"删除失败没有告知（会静默）")

    # 抽屉入口
    if "showRecordings(); }" not in tv and "showRecordings();" not in tv:
        problems.append(u"没有入口调用 showRecordings")

    # ⑤ 不许加新权限
    if os.path.exists(MANIFEST):
        tm = io.open(MANIFEST, encoding="utf-8").read()
        tm_nc = re.sub(r"<!--.*?-->", "", tm, flags=re.S)
        for p in ("WRITE_EXTERNAL_STORAGE", "READ_MEDIA_VIDEO", "MANAGE_EXTERNAL_STORAGE"):
            if p in tm_nc:
                problems.append(u"清单里出现了 %s（本功能应零新权限）" % p)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    bad = tv.replace("if (Build.VERSION.SDK_INT < 29) {", "if (false) {", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"API 29 门槛" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 去掉版本门槛能被检出")
        return 0
    print(u"FAIL: 版本门槛缺失没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"录屏文件管理检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 目录单一来源、列表判空并倒序、删除有告知、导出有版本门槛且用 Video、零新权限")
    return 0


if __name__ == "__main__":
    sys.exit(main())