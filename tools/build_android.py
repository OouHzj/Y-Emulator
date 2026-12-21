# -*- coding: utf-8 -*-
"""R1211: `tools/build_android.py` —— 让安卓构建**可复现**。

**现状问题**（本轮实测）：
  · `dist/Y-arm64-debug.apk` 是 11/2 的，源码是 11/19 —— **产物落后 17 天**；
  · 构建过程全靠手工：`mk_android.py` 生成工程 → 手工拷到 `D:\\ybuild` → 手工跑 gradle → 手工拷回；
  · `D:\\ybuild\\android` 里**没有 gradlew**，只能靠外部 gradle；
  · 没有任何东西检查"APK 是不是比源码旧"。

**本脚本**把上面四步固定下来，并提供 `--check` 供闸门使用。

用法：
    python tools/build_android.py --sync          只同步（快，可验证）
    python tools/build_android.py --build         同步 + 跑 gradle
    python tools/build_android.py --check         只校验产物新鲜度
"""
import hashlib
import random
import string
import io
import os
import shutil
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = r"D:\ybuild"
ENV = r"D:\android-env"
GRADLE = os.path.join(ENV, "gradle-8.7", "bin", "gradle.bat")
JDK = os.path.join(ENV, "jdk-17.0.2")
SDK = os.path.join(ENV, "sdk")
APK = os.path.join(REPO, "dist", "Y-arm64-debug.apk")
# R1212f: release 签名材料 —— **都在仓库之外**
KEYDIR = os.path.join(ENV, "keystore")
KEYSTORE = os.path.join(KEYDIR, "y-release.jks")
KEYPASS_FILE = os.path.join(KEYDIR, "password.txt")
KEY_ALIAS = "ou.zz.hsh"
def version_from_ledger():
    """与 mk_android.py 同一规则：台账「结果」行最大轮次 + 1。"""
    import re as _re
    p = os.path.join(REPO, "docs", "ROUNDS.md")
    try:
        text = io.open(p, encoding="utf-8").read()
    except OSError:
        return 1
    nums = [int(m) for m in _re.findall(r"^- \u7ed3\u679c\uff1aR(\d+)", text, _re.M)]
    return (max(nums) + 1) if nums else 1


def release_apk_path():
    return os.path.join(REPO, "dist", "Y-1.%d-arm64-release.apk" % version_from_ledger())

# 与 APK 内容相关的源码前缀（任一改动都应触发重编）
# R1211h: 精确白名单 —— 只列**手写的输入**。
# android/app/src/main/res/**（图标）与 jni/CMakeLists.txt 都是 mk_android.py 的生成物，
# 每次生成都会重写，不能作为新鲜度基准。
# R1211i: android/ 下**全部**是 mk_android.py 的生成物（含 YActivity.java 与 CMakeLists.txt），
# 它们的时间戳永远晚于 APK，所以真实输入只有：核心源 + 公共头 + 生成器。
WATCH_FILES = [
    "src/common.h",
    "tools/mk_android.py",
]
WATCH_DIRS = ["src/core", "android_src"]
TOLERANCE_SEC = 2.0


def newest_source_mtime():
    newest = 0.0
    newest_path = ""
    for w in WATCH_FILES:
        p = os.path.join(REPO, w)
        if os.path.isfile(p):
            m = os.path.getmtime(p)
            if m > newest:
                newest, newest_path = m, w
    for w in WATCH_DIRS:
        root_dir = os.path.join(REPO, w)
        if not os.path.isdir(root_dir):
            continue
        for root, _dirs, files in os.walk(root_dir):
            for f in files:
                fp = os.path.join(root, f)
                try:
                    m = os.path.getmtime(fp)
                except OSError:
                    continue
                if m > newest:
                    newest, newest_path = m, os.path.relpath(fp, REPO)
    return newest, newest_path

def ensure_keystore():
    """首次运行时生成 release 密钥库（RSA 2048 / 有效期 ~27 年）。"""
    if not os.path.isdir(KEYDIR):
        os.makedirs(KEYDIR)
    if os.path.exists(KEYSTORE):
        return io.open(KEYPASS_FILE, encoding="utf-8").read().strip()
    # 首次：随机密码（大小写+数字，32 位），只写在本机非仓库路径
    rnd = random.Random()
    pw = "".join(rnd.choice(string.ascii_letters + string.digits) for _ in range(32))
    keytool = os.path.join(JDK, "bin", "keytool.exe")
    cmd = [keytool, "-genkeypair", "-v",
           "-keystore", KEYSTORE, "-alias", KEY_ALIAS,
           "-keyalg", "RSA", "-keysize", "2048", "-validity", "10000",
           "-storepass", pw, "-keypass", pw,
           "-dname", "CN=ou.zz.hsh, OU=Y, O=Y, L=, ST=, C=CN"]
    print("  生成 release 密钥库: %s" % KEYSTORE)
    rc = subprocess.call(cmd)
    if rc != 0:
        print("FAIL: keytool 生成密钥库失败（rc=%d）" % rc)
        return ""
    io.open(KEYPASS_FILE, "w", encoding="utf-8").write(pw + "\n")
    print("  密码已写入 %s（**不在仓库内**）" % KEYPASS_FILE)
    return pw


def write_keystore_props(pw):
    """把 keystore.properties 写进 ASCII 构建目录（gradle 读它）。"""
    dst = os.path.join(BUILD, "android", "keystore.properties")
    io.open(dst, "w", encoding="utf-8").write(
        "storeFile=%s\nstorePassword=%s\nkeyAlias=%s\nkeyPassword=%s\n"
        % (KEYSTORE.replace("\\", "/"), pw, KEY_ALIAS, pw))
    print("  keystore.properties -> %s" % dst)


def pick_artifact():
    """分发产物优先 release；两者都有时取**较新**的那个。"""
    cands = [p for p in (release_apk_path(), APK) if os.path.exists(p)]
    if not cands:
        return ""
    return max(cands, key=os.path.getmtime)


def apk_sha(path=None):
    path = path or pick_artifact()
    if not path or not os.path.exists(path):
        return ""
    h = hashlib.sha256()
    with io.open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()[:16]


def check():
    art = pick_artifact()
    if not art:
        print("FAIL: dist/ 下既没有 debug 也没有 release 包")
        return 1
    apk_m = os.path.getmtime(art)
    src_m, src_path = newest_source_mtime()
    size = os.path.getsize(art)
    # R1211h: 同秒竞态留 2 秒容差
    fresh = apk_m + TOLERANCE_SEC >= src_m
    print("安卓产物校验：")
    print("  产物     : %s，%d 字节，%s" % (os.path.basename(art), size,
                                         time.strftime("%Y-%m-%d %H:%M", time.localtime(apk_m))))
    print("  最新源码 : %s，%s" % (src_path, time.strftime("%Y-%m-%d %H:%M", time.localtime(src_m))))
    print("  sha256   : %s" % apk_sha(art))
    if not fresh:
        lag = (src_m - apk_m) / 86400.0
        print("FAIL: 产物比源码旧 %.1f 天（跑 --build / --release 重建）" % lag)
        return 1
    print("OK: 产物不旧于源码")
    return 0


def sync():
    """重新生成工程并镜像到 ASCII 路径（原路径含中文，NDK/Gradle 不稳）。"""
    # R1211b: 进程内调用 —— 本机 sys.executable 是受控 python-core，不能派生子进程
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "mk_android", os.path.join(REPO, "tools", "mk_android.py"))
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    cwd = os.getcwd()
    try:
        os.chdir(REPO)
        rc = mod.main([])
    finally:
        os.chdir(cwd)
    if rc != 0:
        print("FAIL: mk_android.main() 返回 %d" % rc)
        return rc

    def _mirror_tree(src_root, dst_root, preserve_dirs=()):
        """R1804: 增量镜像 —— 仅复制内容/时间戳有变化的文件，保留 Gradle/CMake 构建缓存提速 5-10x。"""
        copied = 0
        removed = 0
        os.makedirs(dst_root, exist_ok=True)
        src_rel_files = set()
        for r, dirs, files in os.walk(src_root):
            rel_dir = os.path.relpath(r, src_root)
            if rel_dir == ".":
                rel_dir = ""
            # 跳过输出/构建缓存目录
            dirs[:] = [d for d in dirs if d not in (".gradle", ".cxx", "build", "__pycache__")]
            dst_dir = os.path.join(dst_root, rel_dir) if rel_dir else dst_root
            os.makedirs(dst_dir, exist_ok=True)
            for fn in files:
                rel_f = os.path.join(rel_dir, fn) if rel_dir else fn
                src_rel_files.add(rel_f)
                sf = os.path.join(r, fn)
                df = os.path.join(dst_dir, fn)
                need = True
                if os.path.exists(df):
                    try:
                        if os.path.getsize(sf) == os.path.getsize(df):
                            with io.open(sf, "rb") as f1, io.open(df, "rb") as f2:
                                if f1.read() == f2.read():
                                    need = False
                    except OSError:
                        need = True
                if need:
                    shutil.copy2(sf, df)
                    copied += 1
        # 清理 dst 中已删除的源码文件（绝不触碰 preserve_dirs 与本地生成的 properties）
        keep_root_files = {"local.properties", "keystore.properties"}
        for r, dirs, files in os.walk(dst_root):
            rel_dir = os.path.relpath(r, dst_root)
            if rel_dir == ".":
                rel_dir = ""
            # 保护构建缓存目录（相对 dst_root 的前缀匹配）
            next_dirs = []
            for d in dirs:
                rd = (rel_dir + "/" + d).lstrip("/").replace("\\", "/")
                if any(rd == p or rd.startswith(p + "/") for p in preserve_dirs):
                    continue
                next_dirs.append(d)
            dirs[:] = next_dirs
            for fn in files:
                rel_f = os.path.join(rel_dir, fn) if rel_dir else fn
                if not rel_dir and fn in keep_root_files:
                    continue
                if rel_f not in src_rel_files:
                    try:
                        os.remove(os.path.join(r, fn))
                        removed += 1
                    except OSError:
                        pass
        return copied, removed

    dst_android = os.path.join(BUILD, "android")
    dst_src = os.path.join(BUILD, "src")
    c1, r1 = _mirror_tree(os.path.join(REPO, "android"), dst_android,
                          preserve_dirs=(".gradle", "build", "app/build", "app/.cxx"))
    print("  增量镜像 android -> %s（更新 %d，清理 %d，保留 .gradle/.cxx 缓存）" % (dst_android, c1, r1))
    c2, r2 = _mirror_tree(os.path.join(REPO, "src"), dst_src)
    print("  增量镜像 src -> %s（更新 %d，清理 %d）" % (dst_src, c2, r2))

    # local.properties 必须指向 ASCII 路径的 SDK
    lp = os.path.join(dst_android, "local.properties")
    io.open(lp, "w", encoding="utf-8").write(
        "sdk.dir=%s\n" % SDK.replace("\\", "/"))

    # gradle.properties：给 NDK 构建足够堆（支持 HMDS_GRADLE_JVMARGS 适配低提交内存环境）
    gp = os.path.join(dst_android, "gradle.properties")
    base = io.open(gp, encoding="utf-8").read() if os.path.exists(gp) else ""
    ovr = os.environ.get("HMDS_GRADLE_JVMARGS", "").strip()
    if ovr:
        lines = [ln for ln in base.splitlines() if not ln.strip().startswith("org.gradle.jvmargs=")]
        lines.append("org.gradle.jvmargs=" + ovr)
        io.open(gp, "w", encoding="utf-8").write("\n".join(lines) + "\n")
    elif "org.gradle.jvmargs" not in base:
        base += "\norg.gradle.jvmargs=-Xmx2048m\n"
        io.open(gp, "w", encoding="utf-8").write(base)
    pw = ensure_keystore()
    if pw:
        write_keystore_props(pw)
    print("OK: 已同步到 %s（local.properties -> %s）" % (BUILD, SDK))
    return 0


def build():
    rc = sync()
    if rc != 0:
        return rc
    env = dict(os.environ)
    env["JAVA_HOME"] = JDK
    env["ANDROID_HOME"] = SDK
    env["ANDROID_SDK_ROOT"] = SDK
    env["PATH"] = os.path.join(JDK, "bin") + os.pathsep + env.get("PATH", "")
    # gradle.bat 必须经 cmd.exe /c
    cmd = ["cmd.exe", "/c", GRADLE, "--no-daemon", "assembleDebug"]
    print("  跑: %s（在 %s）" % (" ".join(cmd), os.path.join(BUILD, "android")))
    t0 = time.time()
    rc = subprocess.call(cmd, cwd=os.path.join(BUILD, "android"), env=env)
    dt = time.time() - t0
    print("  gradle 退出码 %d，耗时 %.1f 秒" % (rc, dt))
    if rc != 0:
        print("FAIL: gradle 构建失败")
        return rc
    out = os.path.join(BUILD, "android", "app", "build", "outputs", "apk", "debug", "app-debug.apk")
    if not os.path.exists(out):
        print("FAIL: 找不到 %s" % out)
        return 1
    if not os.path.exists(os.path.join(REPO, "dist")):
        os.makedirs(os.path.join(REPO, "dist"))
    shutil.copy2(out, APK)
    _ss, _ds = os.path.getsize(out), os.path.getsize(APK)
    if _ss != _ds:
        print("FAIL: \u590d\u5236\u540e\u5927\u5c0f\u4e0d\u4e00\u81f4 src=%d dst=%d" % (_ss, _ds))
        return 1
    print("OK: \u5df2\u590d\u5236\u5230 %s\uff08src=%d dst=%d \u5b57\u8282\uff0csha256 %s\uff09" % (APK, _ss, _ds, apk_sha()))
    return 0


def build_release():
    """assembleRelease —— 用**我们自己的**密钥库签名，不是 debug 密钥。"""
    rc = sync()
    if rc != 0:
        return rc
    env = dict(os.environ)
    env["JAVA_HOME"] = JDK
    env["ANDROID_HOME"] = SDK
    env["ANDROID_SDK_ROOT"] = SDK
    env["PATH"] = os.path.join(JDK, "bin") + os.pathsep + env.get("PATH", "")
    cmd = ["cmd.exe", "/c", GRADLE, "--no-daemon", "assembleRelease"]
    print("  跑: %s" % " ".join(cmd))
    t0 = time.time()
    rc = subprocess.call(cmd, cwd=os.path.join(BUILD, "android"), env=env)
    print("  gradle 退出码 %d，耗时 %.1f 秒" % (rc, time.time() - t0))
    if rc != 0:
        print("FAIL: release 构建失败")
        return rc
    outs = os.path.join(BUILD, "android", "app", "build", "outputs", "apk", "release")
    cand = [f for f in os.listdir(outs) if f.endswith(".apk")] if os.path.isdir(outs) else []
    if not cand:
        print("FAIL: 找不到 release APK")
        return 1
    src = os.path.join(outs, sorted(cand)[0])
    dst = release_apk_path()
    shutil.copy2(src, dst)
    _ss, _ds = os.path.getsize(src), os.path.getsize(dst)
    if _ss != _ds:
        print("FAIL: \u590d\u5236\u540e\u5927\u5c0f\u4e0d\u4e00\u81f4 src=%d dst=%d" % (_ss, _ds))
        return 1
    print("OK: \u5df2\u590d\u5236\u5230 %s\uff08src=%d dst=%d \u5b57\u8282\uff09" % (dst, _ss, _ds))
    return 0


def main(argv):
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--check" in argv:
        return check()
    if "--release" in argv:
        return build_release()
    if "--build" in argv:
        return build()
    if "--sync" in argv:
        return sync()
    print(__doc__)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))