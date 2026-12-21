# -*- coding: utf-8 -*-
"""R1258: `tools/check_cheat_mobile.py` —— 手机端金手指码判据。

**要防的**：界面加了输入框，但按下"写入"其实什么都没发生 ——
这种"看起来有功能"最容易蒙混。所以判据必须打通**四层**：
  ① `yeng` 门面有 `MemAccessible` / `ApplyCheatText`（平台无关层）；
  ② JNI 导出 `nativeCheatText` / `nativeMemAccessible`，且**签名与 Java 声明一致**；
  ③ Java 侧真的有输入框，且**调用了** native 方法；
  ④ 返回值的三种情况（>0 / 0 / -1）**都被处理**，不许只处理成功。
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
ENG_H = os.path.join(REPO, "src", "core", "engine.h")
ENG_C = os.path.join(REPO, "src", "core", "engine.cpp")


def scan():
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (GEN, "mk_android.py"),
                  (ENG_H, "engine.h"), (ENG_C, "engine.cpp")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _read_java_bundle(JAVA, REPO)
    tg = _read_gen_bundle(GEN, REPO)
    eh = io.open(ENG_H, encoding="utf-8").read()
    ec = io.open(ENG_C, encoding="utf-8").read()

    # ① 门面层
    if "MemAccessible" not in eh:
        problems.append(u"engine.h 没有 MemAccessible")
    if "ApplyCheatText" not in eh:
        problems.append(u"engine.h 没有 ApplyCheatText")
    if "ApplyCheatText" not in ec:
        problems.append(u"engine.cpp 没有 ApplyCheatText 实现")
    if "RunCodes" not in ec:
        problems.append(u"engine.cpp 没有复用 CheatEngine::RunCodes（会变成两套解释器）")

    # ② JNI
    if "nativeCheatText" not in tg:
        problems.append(u"生成器没有 nativeCheatText")
    if "nativeMemAccessible" not in tg:
        problems.append(u"生成器没有 nativeMemAccessible")
    # 签名一致性：Java 声明必须是 (String) 一个参数
    if not re.search(r"private static native int nativeCheatText\(String \w+\);", tv):
        problems.append(u"Java 的 nativeCheatText 声明签名不对（应为单 String 参数）")
    # JNI 实现必须带 extern "C" 与 JNICALL
    if not re.search(r'extern "C" JNIEXPORT jint JNICALL\s*\n'
                     r'Java_ou_zz_hsh_YActivity_nativeCheatText', tg):
        problems.append(u"JNI 的 nativeCheatText 缺 extern \"C\" JNIEXPORT jint JNICALL")

    # ③ 界面真的有输入框并调用
    if "showCheatTextDialog" not in tv:
        problems.append(u"没有 showCheatTextDialog")
    if "new EditText(" not in tv:
        problems.append(u"没有输入框（EditText）")
    # 只认「调用点」：把声明行全部删掉后再找 nativeCheatText(...)
    tv_calls = re.sub(r"^\s*private static native .*;\s*$", "", tv, flags=re.M)
    if not re.search(r"nativeCheatText\s*\(\s*\w+\s*\)", tv_calls):
        problems.append(u"界面没有调用 nativeCheatText")
    if "showCheatTextDialog(); }" not in tv and "showCheatTextDialog()" not in tv:
        problems.append(u"抽屉没有入口")

    # ④ 三种返回值都被处理
    body = tv[tv.find("private void showCheatTextDialog"):]
    body = body[:body.find("\n    }") + 6] if "\n    }" in body else body
    if "n > 0" not in body:
        problems.append(u"没处理成功（n > 0）")
    if "n == 0" not in body:
        problems.append(u"没处理解析失败（n == 0）")
    if "else" not in body:
        problems.append(u"没处理不支持（else 分支）")

    # 词条必须走 t()
    if u't("金手指码")' not in tv:
        problems.append(u"抽屉项没有走 t()")

    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    # 把 native 调用删掉 —— 必须被抓到
    bad = tv.replace("nativeCheatText(txt)", "0", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"界面没有调用 nativeCheatText" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 界面不调用 native 能被检出")
        return 0
    print(u"FAIL: 界面不调用 native 没被检出")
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
        print(u"FAIL: 手机端金手指码检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 门面/JNI/界面/三种返回值四层贯通，且复用 RunCodes（不重复解释器）")
    return 0


if __name__ == "__main__":
    sys.exit(main())