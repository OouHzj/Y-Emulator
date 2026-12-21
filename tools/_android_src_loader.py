# -*- coding: utf-8 -*-
"""R1806: 读取 Android 生成器 + android_src/ 全部真实源文件的统一辅助函数。

当 R1804 将 tools/mk_android.py 内联字符串拆出到 android_src/ 后，既有手机端静态闸门
若仍以默认 GEN = tools/mk_android.py 读源码，统一拼接 android_src/ 下全部源码文件；
若处于 --selftest 反向验证（传入临时篡改文件路径），则只读该临时文件以保证反例必检出。
"""
import io
import os


def read_gen_bundle(path, repo):
    norm_default = os.path.normcase(os.path.abspath(os.path.join(repo, "tools", "mk_android.py")))
    norm_path = os.path.normcase(os.path.abspath(path))
    base = io.open(path, encoding="utf-8").read()
    if norm_path != norm_default:
        return base
    parts = [base]
    src_root = os.path.join(repo, "android_src")
    if os.path.isdir(src_root):
        for r, _ds, fs in os.walk(src_root):
            for fn in sorted(fs):
                fp = os.path.join(r, fn)
                try:
                    parts.append(io.open(fp, encoding="utf-8", errors="replace").read())
                except OSError:
                    pass
    return u"\n".join(parts)


def read_java_bundle(path, repo):
    """R1823: 读取 YActivity.java + 同包全部模块化 .java 文件。
    若 path 为 --selftest 传入的临时篡改文件，则仅读该临时文件以保证反例必检出。
    """
    norm_default = os.path.normcase(os.path.abspath(os.path.join(
        repo, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")))
    norm_path = os.path.normcase(os.path.abspath(path))
    base = io.open(path, encoding="utf-8").read()
    if norm_path != norm_default:
        return base
    parts = [base]
    java_dir = os.path.dirname(norm_default)
    if os.path.isdir(java_dir):
        for fn in sorted(os.listdir(java_dir)):
            if not fn.endswith(".java") or fn == "YActivity.java":
                continue
            fp = os.path.join(java_dir, fn)
            try:
                parts.append(io.open(fp, encoding="utf-8", errors="replace").read())
            except OSError:
                pass
    return u"\n".join(parts)
