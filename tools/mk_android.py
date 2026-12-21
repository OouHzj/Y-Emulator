#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mk_android.py —— ★ 第 156 轮：生成 Android 端工程（包名 ou.zz.hsh，应用名 Y）

为什么用生成器而不是手写一堆文件：工程里 60% 是**重复的样板**（清单、图标 5 个密度、
Gradle、CMake），手写必然漂移。生成器保证每次产物一致，并且能被闸门逐项校验。

产物 android/：
  settings.gradle / build.gradle / gradle.properties
  app/build.gradle
  app/src/main/AndroidManifest.xml          package="ou.zz.hsh"  android:label="Y"
  app/src/main/java/ou/zz/hsh/YActivity.java  SurfaceView + 原生线程
  app/src/main/jni/CMakeLists.txt             用**同一套 src/core** 编译 libycore.so
  app/src/main/jni/ycore_jni.cpp              JNI 桥（帧缓冲 → Bitmap）
  app/src/main/res/mipmap-*/ic_launcher.png   5 个密度（深灰底 + 白色结环，参考 ChatGPT）
  README.md                                   怎么用 Android Studio / gradlew 构建

用法：
  python tools/mk_android.py [输出根目录]
"""
import os
import re
import struct
import sys
import zlib

# 与 Android 各密度对应的启动图标边长
ICON_SIZES = {
    "mipmap-mdpi": 48,
    "mipmap-hdpi": 72,
    "mipmap-xhdpi": 96,
    "mipmap-xxhdpi": 144,
    "mipmap-xxxhdpi": 192,
}


def u4(v):
    return struct.pack(">I", v & 0xFFFFFFFF)


def write_png(path, w, h, pixels):
    """pixels[y][x] = (r,g,b,a)；行滤波统一用 0（图标不需要压得很小）。"""
    def chunk(typ, body):
        return u4(len(body)) + typ + body + u4(zlib.crc32(typ + body) & 0xFFFFFFFF)

    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            raw += bytes(pixels[y][x])
    data = (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", u4(w) + u4(h) + bytes([8, 6, 0, 0, 0])) +
            chunk(b"IDAT", zlib.compress(bytes(raw), 9)) +
            chunk(b"IEND", b""))
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)
    return len(data)


# ===== R1857: 图标升级为用户定稿「Logo Teal Optimized.svg」（精确数学六环交织徽记，#168B7B）=====
#   使用 12 条精确 M/L/A/Z 矢量路径 + W3C SVG F.6.5 椭圆弧展开 + 4x4 超采样抗锯齿，零外部依赖。
ICON_VIEWBOX = "-64 -64 128 128"
ICON_FILL = "#168B7B"
ICON_PATH = (
    u"M 24.2000,-29.5917 L 24.2000,3.0022 L 17.8000,6.6973 L 17.8000,-27.2509 A 14.7156,14.7156 0 0 1 24.2000,-29.5917 Z "
    u"M 24.2000,17.5514 L 24.2000,30.0000 A 24.2000,24.2000 0 0 1 -21.0950,41.8592 A 27.3000,27.3000 0 0 0 -14.7917,39.9017 A 17.8000,17.8000 0 0 0 17.8000,30.0000 L 17.8000,21.2465 L 24.2000,17.5514 Z "
    u"M -24.2000,29.5917 L -24.2000,-3.0022 L -17.8000,-6.6973 L -17.8000,27.2509 A 14.7156,14.7156 0 0 1 -24.2000,29.5917 Z "
    u"M -24.2000,-17.5514 L -24.2000,-30.0000 A 24.2000,24.2000 0 0 1 21.0950,-41.8592 A 27.3000,27.3000 0 0 0 14.7917,-39.9017 A 17.8000,17.8000 0 0 0 -17.8000,-30.0000 L -17.8000,-21.2465 L -24.2000,-17.5514 Z "
    u"M 13.5272,35.7537 L -14.7000,19.4567 L -14.7000,12.0666 L 14.7000,29.0407 A 14.7156,14.7156 0 0 1 13.5272,35.7537 Z "
    u"M -27.3000,12.1821 L -38.0808,5.9578 A 24.2000,24.2000 0 0 1 -25.7037,-39.1984 A 27.3000,27.3000 0 0 0 -27.1600,-32.7609 A 17.8000,17.8000 0 0 0 -34.8808,0.4153 L -27.3000,4.7920 L -27.3000,12.1821 Z "
    u"M -13.5272,-35.7537 L 14.7000,-19.4567 L 14.7000,-12.0666 L -14.7000,-29.0407 A 14.7156,14.7156 0 0 1 -13.5272,-35.7537 Z "
    u"M 27.3000,-12.1821 L 38.0808,-5.9578 A 24.2000,24.2000 0 0 1 25.7037,39.1984 A 27.3000,27.3000 0 0 0 27.1600,32.7609 A 17.8000,17.8000 0 0 0 34.8808,-0.4153 L 27.3000,-4.7920 L 27.3000,-12.1821 Z "
    u"M -37.7272,-6.1619 L -9.5000,-22.4589 L -3.1000,-18.7639 L -32.5000,-1.7898 A 14.7156,14.7156 0 0 1 -37.7272,-6.1619 Z "
    u"M 3.1000,-29.7335 L 13.8808,-35.9578 A 24.2000,24.2000 0 0 1 46.7987,-2.6608 A 27.3000,27.3000 0 0 0 41.9518,-7.1408 A 17.8000,17.8000 0 0 0 17.0808,-30.4153 L 9.5000,-26.0385 L 3.1000,-29.7335 Z "
    u"M 37.7272,6.1619 L 9.5000,22.4589 L 3.1000,18.7639 L 32.5000,1.7898 A 14.7156,14.7156 0 0 1 37.7272,6.1619 Z "
    u"M -3.1000,29.7335 L -13.8808,35.9578 A 24.2000,24.2000 0 0 1 -46.7987,2.6608 A 27.3000,27.3000 0 0 0 -41.9518,7.1408 A 17.8000,17.8000 0 0 0 -17.0808,30.4153 L -9.5000,26.0385 L -3.1000,29.7335 Z"
)


def _sample_svg_arc(x1, y1, rx, ry, phi_deg, large_arc, sweep, x2, y2, segs=28):
    """按 W3C SVG F.6.5 规范将椭圆弧 A 采样为折线顶点（不含起点、含终点）。"""
    import math
    if abs(x1 - x2) < 1e-9 and abs(y1 - y2) < 1e-9:
        return []
    rx, ry = abs(rx), abs(ry)
    if rx < 1e-9 or ry < 1e-9:
        return [(x2, y2)]
    phi = math.radians(phi_deg % 360.0)
    cp, sp = math.cos(phi), math.sin(phi)
    dx2, dy2 = (x1 - x2) * 0.5, (y1 - y2) * 0.5
    x1p = cp * dx2 + sp * dy2
    y1p = -sp * dx2 + cp * dy2
    rx2, ry2 = rx * rx, ry * ry
    x1p2, y1p2 = x1p * x1p, y1p * y1p
    lam = x1p2 / rx2 + y1p2 / ry2
    if lam > 1.0:
        s = math.sqrt(lam)
        rx *= s; ry *= s
        rx2, ry2 = rx * rx, ry * ry
    num = max(0.0, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2)
    den = rx2 * y1p2 + ry2 * x1p2
    coef = math.sqrt(num / den) if den > 1e-12 else 0.0
    if bool(large_arc) == bool(sweep):
        coef = -coef
    cxp = coef * (rx * y1p / ry)
    cyp = coef * (-ry * x1p / rx)
    cx = cp * cxp - sp * cyp + (x1 + x2) * 0.5
    cy = sp * cxp + cp * cyp + (y1 + y2) * 0.5

    def _ang(ux, uy, vx, vy):
        dot = ux * vx + uy * vy
        nrm = math.hypot(ux, uy) * math.hypot(vx, vy)
        c = max(-1.0, min(1.0, dot / nrm if nrm > 1e-12 else 1.0))
        a = math.acos(c)
        return -a if (ux * vy - uy * vx) < 0.0 else a

    t1 = _ang(1.0, 0.0, (x1p - cxp) / rx, (y1p - cyp) / ry)
    dt = _ang((x1p - cxp) / rx, (y1p - cyp) / ry, (-x1p - cxp) / rx, (-y1p - cyp) / ry)
    if not sweep and dt > 0.0:
        dt -= 2.0 * math.pi
    elif sweep and dt < 0.0:
        dt += 2.0 * math.pi
    pts = []
    for k in range(1, segs + 1):
        a = t1 + dt * (k / float(segs))
        ca, sa = math.cos(a), math.sin(a)
        px = cp * (rx * ca) - sp * (ry * sa) + cx
        py = sp * (rx * ca) + cp * (ry * sa) + cy
        pts.append((px, py))
    return pts


def _icon_polys():
    """解析 M/L/H/V/A/Z 为多边形列表。"""
    import re as _re
    tokens = _re.findall(r"[MmLlZzHhVvAa]|-?\d*\.?\d+", ICON_PATH)
    polys, cur = [], []
    x = y = 0.0
    start = (0.0, 0.0)
    cmd = None
    i = 0
    n = len(tokens)
    while i < n:
        t = tokens[i]
        if t.isalpha():
            cmd = t
            i += 1
            if cmd in ("Z", "z"):
                if cur:
                    polys.append(cur)
                    cur = []
                x, y = start
            continue
        if cmd in ("M", "m"):
            nx, ny = float(tokens[i]), float(tokens[i + 1]); i += 2
            if cmd == "m":
                nx += x; ny += y
            if cur:
                polys.append(cur)
            cur = [(nx, ny)]
            x, y = nx, ny
            start = (nx, ny)
            cmd = "L" if cmd == "M" else "l"
        elif cmd in ("L", "l"):
            nx, ny = float(tokens[i]), float(tokens[i + 1]); i += 2
            if cmd == "l":
                nx += x; ny += y
            cur.append((nx, ny))
            x, y = nx, ny
        elif cmd in ("H", "h"):
            nx = float(t); i += 1
            if cmd == "h":
                nx += x
            cur.append((nx, y)); x = nx
        elif cmd in ("V", "v"):
            ny = float(t); i += 1
            if cmd == "v":
                ny += y
            cur.append((x, ny)); y = ny
        elif cmd in ("A", "a"):
            rx, ry = float(tokens[i]), float(tokens[i + 1])
            rot = float(tokens[i + 2])
            la = int(float(tokens[i + 3]))
            sw = int(float(tokens[i + 4]))
            nx, ny = float(tokens[i + 5]), float(tokens[i + 6])
            i += 7
            if cmd == "a":
                nx += x; ny += y
            cur.extend(_sample_svg_arc(x, y, rx, ry, rot, la, sw, nx, ny))
            x, y = nx, ny
        else:
            i += 1
    if cur:
        polys.append(cur)
    return polys


def _icon_polys_cached():
    """解析一次，缓存（5 个尺寸复用）。"""
    global _ICON_POLY_CACHE
    try:
        return _ICON_POLY_CACHE
    except NameError:
        pass
    _ICON_POLY_CACHE = _icon_polys()
    return _ICON_POLY_CACHE


def make_icon(size):
    """六环交织徽记（青色），透明背景。纯 Python：扫描线 + 奇偶规则 + 4x4 超采样。"""
    hexc = ICON_FILL.lstrip("#")
    cr, cg, cb = int(hexc[0:2], 16), int(hexc[2:4], 16), int(hexc[4:6], 16)

    vx, vy, vw, vh = [float(v) for v in ICON_VIEWBOX.split()]
    SS = 4
    W = H = size * SS
    scale = min(W / vw, H / vh)
    ox = (W - vw * scale) / 2.0
    oy = (H - vh * scale) / 2.0

    polys = [[((px - vx) * scale + ox, (py - vy) * scale + oy) for (px, py) in poly]
             for poly in _icon_polys_cached()]

    # 收集所有边（只保留跨越扫描线的）
    edges = []
    for poly in polys:
        np = len(poly)
        if np < 3:
            continue
        for k in range(np):
            x1, y1 = poly[k]
            x2, y2 = poly[(k + 1) % np]
            if y1 != y2:
                edges.append((x1, y1, x2, y2))

    # 逐扫描线求交点，奇偶规则填充
    rows = [None] * H
    for y in range(H):
        yc = y + 0.5
        xs = []
        for (x1, y1, x2, y2) in edges:
            if (y1 <= yc < y2) or (y2 <= yc < y1):
                t = (yc - y1) / (y2 - y1)
                xs.append(x1 + t * (x2 - x1))
        if not xs:
            continue
        xs.sort()
        row = bytearray(W)
        for k in range(0, len(xs) - 1, 2):
            xa, xb = xs[k], xs[k + 1]
            ia = int(xa + 0.5)
            ib = int(xb + 0.5)
            if ia < 0:
                ia = 0
            if ib > W:
                ib = W
            if ib > ia:
                row[ia:ib] = b"\x01" * (ib - ia)
        rows[y] = row

    # 下采样成 RGBA
    n2 = SS * SS
    px = [[(0, 0, 0, 0) for _ in range(size)] for _ in range(size)]
    for y in range(size):
        for x in range(size):
            hit = 0
            for dy in range(SS):
                r = rows[y * SS + dy]
                if r is None:
                    continue
                base = x * SS
                for dx in range(SS):
                    hit += r[base + dx]
            if hit:
                px[y][x] = (cr, cg, cb, hit * 255 // n2)
    return px

def _round_from_ledger():
    import io, os, re as _re
    p = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                     "docs", "ROUNDS.md")
    try:
        text = io.open(p, encoding="utf-8").read()
    except OSError:
        return 1
    # 只认台账的「结果」行，避免把正文里提到的轮次（如计划延伸到 R5000）算进来
    nums = [int(m) for m in _re.findall(r"^- \u7ed3\u679c\uff1aR(\d+)", text, _re.M)]
    return (max(nums) + 1) if nums else 1


VERSION_CODE = _round_from_ledger()
VERSION_NAME = "1.%d" % VERSION_CODE


_REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
_SRC_ROOT = os.path.join(_REPO_ROOT, "android_src")


def _load_tpl(rel):
    with open(os.path.join(_SRC_ROOT, rel), encoding="utf-8") as f:
        return f.read()


REC_PROVIDER = _load_tpl(os.path.join("java", "ou", "zz", "hsh", "RecProvider.java"))
MANIFEST = _load_tpl("AndroidManifest.xml.in")
ACTIVITY = _load_tpl(os.path.join("java", "ou", "zz", "hsh", "YActivity.java"))
JNI_CPP = _load_tpl(os.path.join("jni", "ycore_jni.cpp"))
CMAKE = _load_tpl("CMakeLists.txt.in")
APP_GRADLE = _load_tpl("app_build.gradle.in")
README = _load_tpl("README.md.in")

ROOT_GRADLE = """// ★ 第 156 轮：Android 端（应用名 Y，包名 ou.zz.hsh）
plugins {
    id 'com.android.application' version '8.5.2' apply false
}
"""

SETTINGS = """// ★ 第 202 轮：补 pluginManagement / dependencyResolutionManagement ——
pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}
rootProject.name = "Y"
include ':app'
"""

GRADLE_PROPS = """org.gradle.jvmargs=-Xmx2048m
android.useAndroidX=false
"""


def main(argv):
    repo = _REPO_ROOT
    root = argv[0] if argv else os.path.join(repo, "android")
    app = os.path.join(root, "app", "src", "main")

    def put(rel, text):
        p = os.path.join(root, rel)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        # 仅内容变化时落盘，保留增量构建时间戳
        data = text.encode("utf-8")
        if os.path.exists(p):
            try:
                if open(p, "rb").read() == data:
                    return
            except OSError:
                pass
        with open(p, "wb") as f:
            f.write(data)

    put("settings.gradle", SETTINGS)
    put("build.gradle", ROOT_GRADLE)
    put("gradle.properties", GRADLE_PROPS)
    put("README.md", _load_tpl("README.md.in"))
    put(os.path.join("app", "build.gradle"),
        _load_tpl("app_build.gradle.in")
        .replace("VERSION_CODE", str(VERSION_CODE))
        .replace("VERSION_NAME_PLACEHOLDER", '"%s"' % VERSION_NAME))
    put(os.path.join("app", "src", "main", "AndroidManifest.xml"),
        _load_tpl("AndroidManifest.xml.in")
        .replace("{VERSION_CODE}", str(VERSION_CODE))
        .replace("{VERSION_NAME}", VERSION_NAME))

    # R1804: 自动同步 android_src/java/ou/zz/hsh/ 下全部 .java 源码（支持模块化多类演进）
    java_src_dir = os.path.join(_SRC_ROOT, "java", "ou", "zz", "hsh")
    java_dst_dir = os.path.join(root, "app", "src", "main", "java", "ou", "zz", "hsh")
    os.makedirs(java_dst_dir, exist_ok=True)
    java_files = sorted(f for f in os.listdir(java_src_dir) if f.endswith(".java"))
    for jf in java_files:
        put(os.path.join("app", "src", "main", "java", "ou", "zz", "hsh", jf),
            _load_tpl(os.path.join("java", "ou", "zz", "hsh", jf)))
    for existing in os.listdir(java_dst_dir):
        if existing.endswith(".java") and existing not in java_files:
            try:
                os.remove(os.path.join(java_dst_dir, existing))
            except OSError:
                pass

    # R1804: 自动同步 android_src/jni/ 下全部原生 .cpp/.h 源码
    jni_src_dir = os.path.join(_SRC_ROOT, "jni")
    jni_dst_dir = os.path.join(root, "app", "src", "main", "jni")
    os.makedirs(jni_dst_dir, exist_ok=True)
    jni_files = sorted(f for f in os.listdir(jni_src_dir)
                       if f.endswith((".cpp", ".c", ".h", ".hpp")))
    for nf in jni_files:
        put(os.path.join("app", "src", "main", "jni", nf),
            _load_tpl(os.path.join("jni", nf)))
    for existing in os.listdir(jni_dst_dir):
        if existing.endswith((".cpp", ".c", ".h", ".hpp")) and existing not in jni_files:
            try:
                os.remove(os.path.join(jni_dst_dir, existing))
            except OSError:
                pass

    # 从 tools/build.py 读取 src/core/ 单一事实来源 + 自动附加 android_src/jni/ 下额外 .cpp
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "ybuild", os.path.join(os.path.dirname(os.path.abspath(__file__)), "build.py"))
    ybuild = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ybuild)
    core_srcs = [s for s in ybuild.SOURCES if s.startswith("src/core/")]
    srcblock = "\n".join("    ../../../../../" + s for s in core_srcs)
    extra_jni_cpp = [f for f in jni_files if f.endswith((".cpp", ".c")) and f != "ycore_jni.cpp"]
    jni_block = " ".join(["ycore_jni.cpp"] + extra_jni_cpp)
    cmake_txt = _load_tpl("CMakeLists.txt.in").replace("{SOURCES}", srcblock)
    if "{JNI_SOURCES}" in cmake_txt:
        cmake_txt = cmake_txt.replace("{JNI_SOURCES}", jni_block)
    else:
        cmake_txt = cmake_txt.replace("ycore_jni.cpp", jni_block)
    put(os.path.join("app", "src", "main", "jni", "CMakeLists.txt"), cmake_txt)
    print("  CMake 源列表: %d 个核心源 + %d 个 JNI 源（来自 tools/build.py + android_src/jni）"
          % (len(core_srcs), 1 + len(extra_jni_cpp)))

    total = 0
    for density, size in ICON_SIZES.items():
        p = os.path.join(app, "res", density, "ic_launcher.png")
        total += write_png(p, size, size, make_icon(size))

    print("已生成 Android 工程: %s" % root)
    print("  包名 ou.zz.hsh / 应用名 Y / Java=%d / JNI=%d / 图标 %d 个（共 %d 字节）"
          % (len(java_files), len(jni_files), len(ICON_SIZES), total))
    for density, size in ICON_SIZES.items():
        print("    %-16s %dx%d" % (density, size, size))
    print("  app/src/main/jni/CMakeLists.txt 复用 src/core（与桌面端同一套核心）")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
