# -*- coding: utf-8 -*-
"""R1212: `tools/check_apk.py` —— 把「不像流氓软件」写成可执行的判据。

**为什么需要**：审计一次说明不了问题，下一次改生成器就可能把
`MANAGE_EXTERNAL_STORAGE` 或 debug 签名带回来。所以做成闸门。

**判据**（对着**release** APK 逐条验）：
  1. `apksigner verify` 通过；
  2. 签名者 DN **必须是我们的**（`CN=ou.zz.hsh`），且**不得**是
     `CN=Android Debug`（debug keystore 密码公开、全机通用，等于没有身份）；
  3. 二进制清单里**不得**出现 `debuggable`；
  4. 权限**白名单**：`READ_EXTERNAL_STORAGE`（**须** `maxSdkVersion=32`）与
   `VIBRATE`（normal 级、安装无提示，**不需要** maxSdkVersion）；
     黑名单一条都不许有：`MANAGE_EXTERNAL_STORAGE`（所有文件访问）、`INTERNET`、
     `REQUEST_INSTALL_PACKAGES`、`SYSTEM_ALERT_WINDOW`、`READ_SMS`、`READ_PHONE_STATE`、
     `READ_CONTACTS`、`CALL_PHONE`、`RECORD_AUDIO`、`CAMERA`、`GET_ACCOUNTS`、
     `QUERY_ALL_PACKAGES`、`BIND_ACCESSIBILITY_SERVICE`；
  5. `versionCode` 不得还是 1，正式版使用 src/version.h 中的 HMDS_ROUND；
  6. `zipalign -c -v 4` 通过。
"""
import io
import os
import shutil
import subprocess
import sys
import zipfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENV = r"D:\android-env"


def _detect_sdk():
    for var in ("ANDROID_HOME", "ANDROID_SDK_ROOT"):
        val = os.environ.get(var, "").strip()
        if val and os.path.isdir(val):
            return val
    win_sdk = os.path.join(ENV, "sdk")
    if os.path.isdir(win_sdk):
        return win_sdk
    return ""


def _detect_build_tools(sdk_root):
    bt_dir = os.path.join(sdk_root, "build-tools") if sdk_root else ""
    if bt_dir and os.path.isdir(bt_dir):
        preferred = os.path.join(bt_dir, "34.0.0")
        if os.path.isdir(preferred):
            return preferred
        vers = sorted(
            d for d in os.listdir(bt_dir)
            if os.path.isdir(os.path.join(bt_dir, d))
        )
        if vers:
            return os.path.join(bt_dir, vers[-1])
    return ""


def _tool_path(bt_dir, name):
    if bt_dir:
        exts = (".bat", ".exe", "") if os.name == "nt" else ("",)
        for ext in exts:
            cand = os.path.join(bt_dir, name + ext)
            if os.path.isfile(cand):
                return cand
    return shutil.which(name) or name


SDK = _detect_sdk()
JDK = os.environ.get("JAVA_HOME", "") or (os.path.join(ENV, "jdk-17.0.2") if os.path.isdir(os.path.join(ENV, "jdk-17.0.2")) else "")
BT = _detect_build_tools(SDK)
APKSIGNER = _tool_path(BT, "apksigner")
AAPT2 = _tool_path(BT, "aapt2")
ZIPALIGN = _tool_path(BT, "zipalign")

REQUIRED_ABIS = ("arm64-v8a", "armeabi-v7a", "x86_64")

APK_DIR = os.path.join(REPO, "dist")
EXPECT_DN = "CN=ou.zz.hsh"

# R1273: 白名单从 1 项变 2 项 —— 加 `VIBRATE` 的理由必须写在这里，
#   否则以后有人会以为"既然能加 VIBRATE，那也能加 CAMERA"。
#   `VIBRATE` 是 **normal 级**：安装时不显示任何提示，不读用户数据，只控制马达；
#   而 `RECORD_AUDIO` / `CAMERA` 会让安装界面出现"录音/拍照"字样 —— 那才是 R1212 要避免的。
# R1273c: **只有存储类权限**需要 maxSdkVersion=32（Android 13+ 改用新媒体权限）。
#   功能类权限（如 VIBRATE）从 API 1 就有、无替代品，限制 SDK 版本没有意义。
NEEDS_MAXSDK = {"android.permission.READ_EXTERNAL_STORAGE"}

ALLOWED_PERMS = {"android.permission.READ_EXTERNAL_STORAGE",
                 "android.permission.VIBRATE"}
FORBIDDEN = [
    "android.permission.MANAGE_EXTERNAL_STORAGE",
    "android.permission.INTERNET",
    "android.permission.REQUEST_INSTALL_PACKAGES",
    "android.permission.SYSTEM_ALERT_WINDOW",
    "android.permission.READ_SMS",
    "android.permission.READ_PHONE_STATE",
    "android.permission.READ_CONTACTS",
    "android.permission.CALL_PHONE",
    "android.permission.RECORD_AUDIO",
    "android.permission.CAMERA",
    "android.permission.GET_ACCOUNTS",
    "android.permission.QUERY_ALL_PACKAGES",
    "android.permission.BIND_ACCESSIBILITY_SERVICE",
]


def _run(cmd, env_extra=None):
    env = dict(os.environ)
    if JDK and os.path.isdir(JDK):
        env["JAVA_HOME"] = JDK
        env["PATH"] = os.path.join(JDK, "bin") + os.pathsep + env.get("PATH", "")
    if env_extra:
        env.update(env_extra)
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=180, env=env)
        out = (p.stdout or b"").decode("utf-8", "replace") + \
              (p.stderr or b"").decode("utf-8", "replace")
        return p.returncode, out
    except Exception as e:
        return 1, "执行失败: %s" % e


def find_release_apk():
    if not os.path.isdir(APK_DIR):
        return ""
    cand = [f for f in os.listdir(APK_DIR)
            if f.endswith(("-release.apk", "-android.apk")) and f.startswith("Y-")]
    if not cand:
        return ""
    cand.sort(key=lambda f: os.path.getmtime(os.path.join(APK_DIR, f)))
    return os.path.join(APK_DIR, cand[-1])


def scan(apk=None, debug_mode=False):
    apk = apk or find_release_apk()
    if not apk or not os.path.exists(apk):
        return [u"找不到 APK 文件（%s）" % (apk or "请先构建 Android APK")], {}

    problems = []
    facts = {"apk": os.path.basename(apk), "size": os.path.getsize(apk)}

    # 0) 校验 ZIP 结构与三架构原生库
    try:
        with zipfile.ZipFile(apk, "r") as zf:
            names = set(zf.namelist())
        found_abis = [abi for abi in REQUIRED_ABIS if f"lib/{abi}/libycore.so" in names]
        facts["abis"] = found_abis
        for abi in REQUIRED_ABIS:
            if abi not in found_abis:
                problems.append(u"缺少原生库 lib/%s/libycore.so" % abi)
    except Exception as e:
        problems.append(u"APK ZIP 结构无效：%s" % e)

    # 1) 签名验证（debug 模式允许 Android Debug 签名，release 模式强制自签身份）
    signer_cmd = (["cmd.exe", "/c", APKSIGNER] if os.name == "nt" and APKSIGNER.lower().endswith(".bat") else [APKSIGNER]) + ["verify", "--print-certs", apk]
    rc, out = _run(signer_cmd)
    if rc != 0:
        problems.append(u"apksigner 验证失败（rc=%d）" % rc)
    dn = ""
    for ln in out.split("\n"):
        if "certificate DN" in ln:
            dn = ln.split(":", 1)[-1].strip()
            break
    facts["dn"] = dn
    if not dn:
        problems.append(u"读不到签名者 DN")
    elif not debug_mode:
        if EXPECT_DN not in dn:
            problems.append(u"签名者不是我们的：%s（期望含 %s）" % (dn, EXPECT_DN))
        if "Android Debug" in dn:
            problems.append(u"这是 debug 签名（debug keystore 密码公开，等于没有身份）")

    # 2) 清单与权限白名单
    rc2, out2 = _run([AAPT2, "dump", "badging", apk])
    if rc2 != 0:
        problems.append(u"aapt2 dump badging 失败")
    lines = out2.split("\n")
    perms = []
    ver_code = 0
    for ln in lines:
        if ln.startswith("package:"):
            for part in ln.split():
                if part.startswith("versionCode="):
                    try:
                        ver_code = int(part.split("=")[1].strip("'"))
                    except ValueError:
                        pass
        if ln.startswith("uses-permission:"):
            name = ln.split("name=")[1].strip().strip("'").split("'")[0]
            perms.append((name, ln))
        if not debug_mode and "debuggable" in ln:
            problems.append(u"清单里出现 debuggable（可调试包不该分发）")
    facts["versionCode"] = ver_code
    facts["permissions"] = [p[0] for p in perms]

    if ver_code <= 1:
        problems.append(u"versionCode 还是 %d（请核对 src/version.h 中的 HMDS_ROUND）" % ver_code)

    for name, ln in perms:
        if name in FORBIDDEN:
            problems.append(u"出现高危权限：%s" % name)
        elif name not in ALLOWED_PERMS:
            problems.append(u"权限不在白名单：%s" % name)
        elif name in NEEDS_MAXSDK and "maxSdkVersion='32'" not in ln:
            problems.append(u"%s 必须带 maxSdkVersion=32（可审核）" % name)

    # 3) 对齐（release 强制）
    if not debug_mode:
        rc3, out3 = _run([ZIPALIGN, "-c", "-v", "4", apk])
        if rc3 != 0:
            problems.append(u"zipalign 校验失败（未按 4 字节对齐）")

    return problems, facts


def selftest():
    """把 DN 期望改成一个不存在的值，必须报错。"""
    global EXPECT_DN
    orig = EXPECT_DN
    try:
        EXPECT_DN = "CN=definitely-not-our-key"
        problems, _ = scan()
        ok = any(u"签名者不是我们的" in p for p in problems)
    finally:
        EXPECT_DN = orig
    if ok:
        print(u"OK: 反向验证通过 —— 签名者不对能被检出")
        return 0
    print(u"FAIL: 签名者不对没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    debug_mode = "--debug" in sys.argv
    apk_arg = None
    for arg in sys.argv[1:]:
        if not arg.startswith("--"):
            apk_arg = arg
            break
    problems, facts = scan(apk_arg, debug_mode=debug_mode)
    print(u"APK 卫生检查（%s）：问题 %d" % (u"debug-CI" if debug_mode else u"release", len(problems)))
    if facts:
        print(u"  APK        : %s（%d 字节）" % (facts.get("apk"), facts.get("size", 0)))
        print(u"  ABIs       : %s" % (u", ".join(facts.get("abis") or []) or u"（无）"))
        print(u"  签名者     : %s" % facts.get("dn"))
        print(u"  versionCode: %s" % facts.get("versionCode"))
        print(u"  权限       : %s" % (u", ".join(facts.get("permissions") or []) or u"（无）"))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    if debug_mode:
        print(u"OK: Debug CI APK 通过（3 ABI 原生库齐全、权限最小、versionCode 正常）")
    else:
        print(u"OK: 自签身份、非 debug、权限最小、无 debuggable、对齐通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
