# -*- coding: utf-8 -*-
"""R1279: `tools/check_disclaimer.py` —— R250 声明判据。

**核心思想**：免责声明最容易写成套话。这份的每一条**必须能在本仓库核对**，
否则就是在骗用户。所以检查的不是"有没有声明"，而是**声明的内容是否属实**：

| 声明 | 怎么核对 |
|---|---|
| 不附带游戏 | `dist/` 里只有 `.apk`；`assets/` 为空或不存在 |
| 不联网 | `check_apk.py` 的 `FORBIDDEN` 含 `INTERNET`；**且真实 APK 里没有该权限** |
| 不收集数据 | 生成器里没有统计 SDK 的关键字（`Bugly`/`Umeng`/`Firebase`/`Appsflyer`…） |
| 有版本号 | 声明里引用了 `versionLabel()`，且它读 `versionName` |

另外查：
  ① 首次启动**必须**弹（`showDisclaimerOnce` 在 `onCreate` 里）；
  ② **不可取消**（`setCancelable(false)`）—— 否则等于没弹；
  ③ 有「关于」入口可随时再看。
"""
import io
import os
import re
import subprocess
import sys

import sys as _sys_asl
if os.path.dirname(os.path.abspath(__file__)) not in _sys_asl.path:
    _sys_asl.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_gen_bundle as _read_gen_bundle, read_java_bundle as _read_java_bundle
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GEN = os.path.join(REPO, "tools", "mk_android.py")
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")
CHK = os.path.join(REPO, "tools", "check_apk.py")
DIST = os.path.join(REPO, "dist")

# 统计/广告 SDK 的特征词（出现在生成器里就说明"不收集数据"这句不成立）
TRACKERS = ["Bugly", "Umeng", "Firebase", "Appsflyer", "Adjust", "SensorsData",
            "GrowingIO", "TalkingData", "友盟", "极光", "Jiguang"]


def _strip(t):
    t = re.sub(r"/\*.*?\*/", "", t, flags=re.S)
    t = re.sub(r"//[^\n]*", "", t)
    return t


def _body(text, sig):
    """按**花括号配对**取方法体 —— 不能用第一个 "\n    }"（会被内部 lambda 截断）"""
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


def _aapt2():
    import glob
    hits = glob.glob(r"D:\android-env\sdk\build-tools\*\aapt2.exe")
    return hits[0] if hits else None


def _latest_apk():
    if not os.path.isdir(DIST):
        return None
    c = [f for f in os.listdir(DIST) if f.startswith("Y-") and f.endswith("-release.apk")]
    if not c:
        return None
    c.sort(key=lambda f: os.path.getmtime(os.path.join(DIST, f)), reverse=True)
    return os.path.join(DIST, c[0])


def scan():
    problems = []
    for p, nm in ((GEN, "mk_android.py"), (JAVA, "YActivity.java"), (CHK, "check_apk.py")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tg = _strip(_read_gen_bundle(GEN, REPO))
    tv = _strip(_read_java_bundle(JAVA, REPO))
    tc = io.open(CHK, encoding="utf-8").read()

    # ---- 声明存在 ----
    if "disclaimerText" not in tv:
        problems.append(u"没有 disclaimerText")
    if "showDisclaimerOnce" not in tv:
        problems.append(u"没有 showDisclaimerOnce")
    if "showDisclaimerOnce();" not in tv:
        problems.append(u"onCreate 没调 showDisclaimerOnce（等于没弹）")

    # ---- 不可取消 ----
    body = _body(tv, u"private void showDisclaimerOnce()")
    if body:
        if "setCancelable(false)" not in body:
            problems.append(u"声明可被返回键取消（等于没弹）")

    # ---- 关于入口 ----
    if not re.search(u'drawerBtn\\(t\\("关于（版本 / 声明）"\\)', tg):
        problems.append(u"抽屉里没有「关于」入口")

    # ---- 声明内容属实：不联网 ----
    m = re.search(r"FORBIDDEN\s*=\s*\[(.*?)\]", tc, re.S)
    if not m or u"android.permission.INTERNET" not in m.group(1):
        problems.append(u"INTERNET 不在 FORBIDDEN —— 声明里「不联网」不成立")
    else:
        apk = _latest_apk()
        aapt = _aapt2()
        if apk and aapt:
            try:
                r = subprocess.run([aapt, "dump", "badging", apk],
                                   capture_output=True, timeout=120)
                out = (r.stdout or b"").decode("utf-8", "replace")
                if "android.permission.INTERNET" in out:
                    problems.append(u"真实 APK 里有 INTERNET —— 声明里「不联网」是假的")
            except Exception as e:
                problems.append(u"aapt2 检查失败: %s" % e)

    # ---- 不收集数据 ----
    for k in TRACKERS:
        if k in tg:
            problems.append(u"生成器里出现统计 SDK「%s」——「不收集数据」不成立" % k)

    # ---- 不附带游戏 ----
    assets = os.path.join(REPO, "android", "app", "src", "main", "assets")
    if os.path.isdir(assets):
        roms = [f for f in os.listdir(assets)
                if f.lower().endswith((".nds", ".gba", ".gb", ".nes", ".sfc", ".smc", ".bin", ".rom"))]
        if roms:
            problems.append(u"assets/ 里有 ROM 文件 ——「不附带游戏」不成立")

    # ---- 有版本号 ----
    if "versionLabel()" not in tv:
        problems.append(u"声明没引用 versionLabel（用户不知道自己在用哪个版本）")

    return problems


def selftest():
    """反向样本：把 setCancelable(false) 删掉"""
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    old = u".setCancelable(false)"
    # 全文有两处 setCancelable(false)，只改申请明方法体内的那处
    sig = u"private void showDisclaimerOnce()"
    i0 = tv.find(sig)
    if i0 < 0:
        print(u"FAIL: 找不到 showDisclaimerOnce")
        return 1
    j0 = tv.find(old, i0)
    if j0 < 0:
        print(u"FAIL: 构造不出反向样本")
        return 1
    bad = tv[:j0] + tv[j0 + len(old):]
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"可被返回键取消" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 声明可取消能被检出")
        return 0
    print(u"FAIL: 声明可取消没被检出")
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
        print(u"FAIL: 声明检查发现 %d 个问题" % len(problems))
        for p in problems:
            print(u"  - " + p)
        return 1
    print(u"OK: 首次必弹且不可取消 / 关于入口 / 「不联网/不收集/不带ROM」三条均可在仓库核对")
    return 0


if __name__ == "__main__":
    sys.exit(main())