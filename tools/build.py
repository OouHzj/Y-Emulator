#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
build.py —— ★ 第 107 轮：跨平台构建入口（不依赖 bash，也不依赖 PowerShell）

背景：项目此前的权威构建脚本是 build.sh（bash + MinGW g++），但
  · 本机（Windows 11）根本没有 bash.exe；
  · build.ps1 长期陈旧，只编译 NDS 的 4 个源文件，编出来的 exe 跑考卷必然失败；
  ⇒ 两条路都不可靠。本脚本用 Python 单文件承担构建，三平台通用，且**只认一份源文件清单**。

用法：
    python tools/build.py                # 增量并行编译，产物 build/hmds.exe
    python tools/build.py --clean        # 清空中间产物后全量编译
    python tools/build.py --single-shot  # 一次性 g++ 全量编译（等价旧 build.sh 行为）
    python tools/build.py --check        # 只做编译器探测与版本自检

设计要点：
  1) **非 ASCII 路径**：MinGW 的 ld 在含中文的路径下可能建不出输出文件，
     因此中间产物一律落在 ASCII 临时目录，最后再复制回 build/。
  2) **增量 + 并行**：逐文件 -c 到 build/.obj，按 mtime 判断是否需要重编；
     `--clean` 或首轮则全量。头文件变动用 `-MMD` 依赖文件跟踪（够用且简单）。
  3) **编译器探测**：优先 PATH 上的 g++，其次 WinGet 装的 WinLibs，最后 Dev-Cpp；
     并要求支持 -std=c++20（本项目代码用了 C++20 特性）。
"""

import os
import sys

# ★ 必须先做：本目录（tools/）里有 inspect.py 之类的既有辅助脚本，会遮蔽标准库同名模块
#   （Python 会把脚本所在目录放到 sys.path[0]）。这里把自身目录从搜索路径里摘掉，
#   否则 `import inspect` 会命中 tools/inspect.py，argparse/dataclasses 直接崩。
_SELF_DIR = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.getcwd()) != _SELF_DIR]

# 控制台走 UTF-8（本机默认 936，中文会变乱码）；Windows Terminal 正常显示
try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass
if os.name == "nt":
    try:
        import ctypes
        ctypes.windll.kernel32.SetConsoleOutputCP(65001)
    except Exception:
        pass

import argparse
import hashlib
import re
import shutil
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def release_version():
    """Share the display version and monotonic build number across Win64 and Android."""
    header = (ROOT / "src" / "version.h").read_text(encoding="utf-8")
    version = re.search(r'^#define\s+HMDS_VERSION\s+"(\d+\.\d+\.\d+)"', header, re.M)
    number = re.search(r'^#define\s+HMDS_ROUND\s+([1-9]\d*)\b', header, re.M)
    if not version or not number:
        raise ValueError("Invalid HMDS_VERSION or HMDS_ROUND in src/version.h")
    return version.group(1), int(number.group(1))


# ---- 权威源文件清单（新增核心时只改这里；build.sh / build.ps1 已改为转调本脚本）----
SOURCES = [
    "src/main.cpp",
    "src/core/nds.cpp",
    "src/core/nds_boot.cpp",
    "src/core/nds_hd.cpp",
    "src/core/retro_hd_pack.cpp",
    "src/core/netplay.cpp",
    "src/core/nds_swi.cpp",
    "src/core/nds_hw3d.cpp",
    "src/core/cheat.cpp",
    "src/core/nds_state.cpp",
    "src/core/scanner.cpp",
    "src/core/json.cpp",
    "src/core/memlib.cpp",
    "src/core/gba.cpp",
    "src/core/gba_sound.cpp",
    "src/core/gb.cpp",
    "src/core/gb_sound.cpp",
    "src/core/nes.cpp",
    "src/core/md.cpp",
    "src/core/md_vdp.cpp",
    "src/core/md_z80.cpp",
    "src/core/md_snd.cpp",
    "src/core/core_api.cpp",
    "src/core/pce.cpp",
    "src/core/wsc.cpp",
    "src/core/sfc.cpp",
    "src/core/ss.cpp",            # ★ R573：SS（土星）第十一核——SH-2 主核 + Mednafen 定案内存图
    "src/core/cps1.cpp",          # ★ R578：CPS1（街机）第十二核——Musashi 复用 + CPS-A 动态基址
    "src/core/psx.cpp",          # R991: PS1（R3000A CPU 骨架，第十二核）
    "src/core/psx_gte.cpp",      # R1001: PS1 GTE（定点 + RTPS 矩阵段）
    "src/core/psx_gpu.cpp",      # R1006: PS1 GPU（GP0 命令解析）
    "src/core/psx_spu.cpp",      # R1027: PS1 SPU（ADPCM 最小通路）
    "src/core/psx_cd.cpp",       # R1031: PS1 CD-ROM（命令 FIFO + 读扇区）
    "src/core/psx_sweep.cpp",    # R1108: 空实现扫描器
    "src/core/psx_wav.cpp",      # R1113: 客机程序驱动 SPU 导出 WAV
    "src/core/sms.cpp",        # ★ R602：SMS/GG 骨架——Z80 + 内存映射 + VDP 端口协议
    "src/core/msx.cpp",        # R1142: MSX1（Z80 + TMS9918 文本模式）
        "src/core/zx.cpp",         # R1181: ZX Spectrum（Z80 + ULA 位图）
        "src/core/zx_exam.cpp",
    "src/core/video_yuv.cpp",   # R1232: RGB565 -> NV12（录屏用）
    "src/core/yuv_exam.cpp",    # R1232: 该转换的考卷
    "src/core/reset_exam.cpp",   # R1238: 未载 ROM 时 Reset 的探针
    "src/core/core_audio.cpp",   # R1244: 通用 --<核>-audio
    "src/core/core_sample.cpp",  # R1252: 通用 --<核>-sample
    "src/core/core_romtest.cpp", # R1253: 通用 --<核>-rom-test
    "src/core/nds_spu_exam.cpp",   # R1250: NDS SPU 考卷
    "src/core/nds_3d_exam.cpp",    # R1564: NDS 3D 矩阵考卷
    "src/core/nds_exam.cpp",       # R1251: NDS 总考卷
    "src/core/gba_exam.cpp",       # R1254: GBA 总考卷
    "src/core/gb_nes_psx_exam.cpp", # R1254: GB/NES/PSX 总考卷
    "src/core/core_contract.cpp", # R1255: 跨核契约考卷
    "src/core/cheat_text.cpp",    # R1256: 金手指自由文本码
    "src/core/core_save_contract.cpp", # R1259: 存档格式契约
    "src/core/core_perf.cpp",        # R1262: 各核跑帧耗时
    "src/core/yeng_selfcheck_cli.cpp", # R1271: yeng 自检 CLI
    "src/core/md_fm_exam.cpp",   # R1280: 4 操作器 FM 考卷
    "src/core/md_fm_reg_exam.cpp", # R1281: 寄存器→4op 接线考卷
    "src/core/md_eg_exam.cpp",     # R1282: 包络考卷
    "src/core/md_fb_pan_exam.cpp", # R1283: 反馈+立体声考卷
    "src/core/md_ssg_exam.cpp",    # R1284: SSG-EG 考卷
    "src/core/neogeo.cpp",         # R1286: NeoGeo 内存映射骨架
    "src/core/cps2.cpp",           # R1296: CPS2 加密检测骨架
    "src/core/ngp.cpp",            # 自研 Neo Geo Pocket / Color（TLCS-900H + Z80 + K2GE + T6W28）
    "src/core/vb.cpp",             # 自研 Nintendo Virtual Boy（NEC V810 + VIP 3D + VSU）
    "src/core/psp.cpp",            # 自研 Sony PlayStation Portable（MIPS32r2 Allegrex + GE + HLE）
    "src/core/core_registry.cpp",  # R1306: 核 id 唯一数据源
    "src/core/cps2_exam.cpp",      # R1296: CPS2 考卷
    "src/core/neogeo_exam.cpp",    # R1286: NeoGeo 考卷
    "src/core/core_status.cpp",
    "src/core/core_soak.cpp",    # R1181: ZX 考卷
    "src/core/msx_exam.cpp",   # R1142: MSX1 考卷与样例
    "src/core/opm.c",             # ★ R583：Nuked-OPM（YM2151，LGPL）——CPS1 音源
    "src/core/spc700.cpp",
    "src/core/sdsp.cpp",
    "src/core/state_simple.cpp",   # ★ 第 129 轮：WSC/NES/PCE 的即时存档序列化
    "src/core/md_m68kcpu.cpp",
    "src/core/md_m68k_cpu/m68kops.cpp",
    "src/core/softfloat/softfloat.cpp",
    "src/ui/theme.cpp",
    "src/ui/shell.cpp",
    "src/ui/home.cpp",
    "src/ui/display.cpp",          # ★ 第 126 轮：显示设置（缩放/滤波/扫描线；纯函数可单测）
    "src/core/library.cpp",          # ★ 第 133 轮：游戏库（最近/收藏/全部/检索）
    "src/ui/keymap.cpp",           # ★ 第 136 轮：快捷键表（可改键/可禁用/冲突检测）
    "src/core/rewind.cpp",           # ★ 第 137 轮：倒带（环形快照）
    "src/ui/audio.cpp",            # ★ 第 138 轮：音频统一（音量/重采样/WAV）
    "src/ui/replay.cpp",           # ★ 第 139 轮：录像/确定性回放
    "src/ui/pad.cpp",              # ★ 第 140 轮：手柄（XInput）+ 重映射
    "src/ui/i18n.cpp",             # ★ 第 141 轮：多语言（中/英）
    "src/ui/themeedit.cpp",       # ★ 第 142 轮：主题可视化改色
    "src/ui/memstat.cpp",         # ★ 第 143 轮：内存 HUD / 预算
    "src/core/classfile.cpp",     # ★ 第 146 轮：Java class 解析（J2ME 预研）
    "src/core/zipfile.cpp",       # ★ 第 147 轮：JAR/zip + DEFLATE
    "src/core/archive7z.cpp",     # ★ R1861：自研零依赖 .7z (LZMA/LZMA2/BCJ) 与 .cso 容器解压
    "src/core/jvm.cpp",           # ★ 第 148 轮：字节码解释器（J2ME 预研第 3 步）
    "src/core/midp.cpp",          # ★ 第 152 轮：最小 MIDP 壳（MIDlet + 帧缓冲）
    "src/core/rms.cpp",           # ★ 第 456 轮：RecordStore（RMS）核心逻辑
    "src/core/png.cpp",           # ★ 第 155 轮：PNG 解码（JAR 资源图）
    "src/core/engine.cpp",        # ★ 第 157 轮：平台无关门面（Android/macOS/Linux 共用）
    "src/core/n64.cpp",           # ★ 第 159 轮：N64（MIPS III 解释器骨架）
    "src/core/dos.cpp",           # ★ 第 161 轮：DOS（8086 解释器 + 文本模式）
    "src/exams/core_hw_exams.cpp", # R1775: 从 main.cpp 拆出的硬件/IRQ/存档/DMA/定时考卷
    "src/exams/audio_exams.cpp",   # R1775: 从 main.cpp 拆出的多核音频/响度/声像考卷
    "src/exams/sfc_sdsp_exams.cpp",# R1775: 从 main.cpp 拆出的 SFC SDSP + NDS/PSX 专项考卷
    "src/exams/jvm_and_input_exams.cpp", # R1778: 从 main.cpp 拆出的双人输入/PCE手柄/Class/Engine/JVM/Zip 考卷
    "src/exams/sfc_core_exams.cpp",      # R1778: 从 main.cpp 拆出的 SFC CPU/SPC/视频/HDMA/中断/存档考卷
    "src/exams/n64_dos_exams.cpp",       # R1778: 从 main.cpp 拆出的 N64/RMS/DOS/Soak/MD手柄/SCD 考卷
    "src/exams/nds_render_exam.cpp",     # R1784: 从 main.cpp 拆出的 NDS 渲染与 GBA/NDS 写读回考卷
    "src/exams/gb_gba_exams.cpp",        # R1784: 从 main.cpp 拆出的 GB/GBA 自测与色彩考卷
    "src/exams/ui_exams.cpp",            # R1784: 从 main.cpp 拆出的显示/存档/金手指/快捷键/倒带/音频/手柄/多语言/主题/内存考卷
    "src/exams/psx_inline_exams.cpp",    # R1791: 从 wmain 拆出的 10 组 PS1 考卷/演示
    "src/exams/retro_inline_exams.cpp",  # R1791: 从 wmain 拆出的 17 组复古核内联考卷 + GB 写读回
    "src/cli/diagnostics.cpp",           # R1799: 从 main.cpp 拆出的自检/基准/ROM预检/包校验/核状态/工具
    "src/exams/core_cli_exams.cpp",      # R1799: 从 main.cpp 与 wmain 拆出的 CLI 考卷与 MD/NES/GB/GBA 命令行驱动
    "src/core/c64.cpp",                  # R1801: C64 核心（MOS 6510 + PLA 银行 + PRG + 存档，第 19 核）
    "src/exams/c64_exam.cpp",            # R1801: C64 考卷（独立单元）
    "src/core/android_bridge.cpp",       # R1803: Android 原生桥接纯 C++ 核心（路由/布局/裁剪/触屏/节拍/存档缓存）
    "src/exams/android_bridge_exam.cpp", # R1803: Android 原生桥接考卷（62 条）
    "src/core/audio_dsp.cpp",            # R1809: 跨平台统一 48kHz 音频重采样/DC阻断/软限幅/DRC/无锁环形缓冲
    "src/exams/android_audio_exam.cpp",  # R1809: Android 统一 48kHz AudioDsp 考卷（32 条）
]

# R1318h: Windows 资源（图标）。只在 Windows 构建时编译。
RESOURCE_RC = "src/ui/app.rc"

INCLUDE_DIRS = ["src", "src/core", "src/core/md_m68k_cpu"]

WINDOWS_DEFS = ["-municode"]
WINDOWS_LIBS = ["-lgdi32", "-lgdiplus", "-lole32", "-lcomdlg32", "-lshell32", "-luser32", "-lwinmm", "-static", "-static-libgcc", "-static-libstdc++"]
COMMON_FLAGS = ["-O2", "-std=c++20", "-fdiagnostics-color=never"]


def log(msg=""):
    print(msg, flush=True)


def find_compiler(explicit=None):
    """按可信度顺序找 g++；返回 (路径, 版本串)。"""
    cands = []
    if explicit:
        cands.append(explicit)
    # 1) PATH
    for name in ("g++", "g++.exe"):
        p = shutil.which(name)
        if p:
            cands.append(p)
    # 2) WinGet 的 WinLibs（本机实测的唯一现代工具链）
    winget = Path(os.environ.get("LOCALAPPDATA", "")) / "Microsoft" / "WinGet" / "Packages"
    if winget.is_dir():
        for d in sorted(winget.glob("BrechtSanders.WinLibs*")):
            for exe in d.glob("mingw64/bin/g++.exe"):
                cands.append(str(exe))
    # 3) Dev-Cpp（4.9.2，太老，通常会在版本检查里被淘汰，仍列出来给错误信息用）
    cands.append(r"E:\Dev-Cpp\MinGW64\bin\g++.exe")

    seen, tried = set(), []
    for c in cands:
        key = os.path.normcase(os.path.abspath(c))
        if key in seen or not os.path.exists(c):
            continue
        seen.add(key)
        try:
            out = subprocess.run([c, "--version"], capture_output=True, text=True, timeout=20).stdout
        except Exception as e:
            tried.append((c, f"启动失败: {e}"))
            continue
        first = out.splitlines()[0] if out else ""
        m = re.search(r"(\d+)\.(\d+)\.(\d+)", first)
        if not m:
            tried.append((c, "版本号解析失败"))
            continue
        ver = tuple(int(x) for x in m.groups())
        if ver < (8, 0, 0):                       # C++20 基本支持的最低线（GCC 8 起 -std=c++20 可用）
            tried.append((c, f"版本过旧 {first.strip()}"))
            continue
        if ver < (10, 0, 0):
            tried.append((c, f"版本偏旧，风险高 {first.strip()}"))
        return c, first.strip(), tried
    return None, None, tried


def run(cmd, **kw):
    return subprocess.run(cmd, **kw)


# ============================================================================
# ★ 第 286 轮：头文件依赖图
#   旧判据是"任何一个头文件比对象新 ⇒ 全部重编"（R108 的保守做法），代价是改一行
#   注释都全量重编 24s。这里做**精确一档**：扫描源文件里所有 `#include "..."`，
#   递归解析到 src/ 下的实际文件；只重编"自身或它的某个依赖头比对象新"的源。
#   扫不出来的（`#include <...>` 的系统头）不参与判断——它们不会变。
# ============================================================================
_INC_RE = re.compile(r'^\s*#\s*include\s*"([^"]+)"', re.M)


def _read_text(p):
    try:
        return p.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def _resolve_include(rel_from, name):
    """把 `#include "x.h"` 解析成 src/ 下的实际路径（先相对本文件目录，再相对 src/ 根）。"""
    base = (ROOT / rel_from).parent
    for cand in (base / name, ROOT / "src" / name):
        try:
            if cand.exists():
                return cand
        except OSError:
            continue
    return None


def scan_deps(src_rel_path, seen=None):
    """返回该源文件**传递**依赖的所有头文件（相对路径 set）。"""
    if seen is None:
        seen = set()
    p = ROOT / src_rel_path
    text = _read_text(p)
    for m in _INC_RE.finditer(text):
        tgt = _resolve_include(src_rel_path, m.group(1))
        if not tgt:
            continue
        try:
            rel = str(tgt.relative_to(ROOT)).replace("\\", "/")
        except ValueError:
            continue
        if rel in seen:
            continue
        seen.add(rel)
        scan_deps(rel, seen)
    return seen


def build_deps_graph():
    """src 下所有源文件的直接+传递依赖（供 --deps-report 与闸门使用）。"""
    graph = {}
    for src in SOURCES:
        graph[src] = sorted(scan_deps(src))
    return graph


def write_deps_report():
    import json
    graph = build_deps_graph()
    edges = sum(len(v) for v in graph.values())
    path = ROOT / "build" / "deps.json"
    path.parent.mkdir(exist_ok=True)
    path.write_text(json.dumps({"edges": edges, "sources": graph}, ensure_ascii=False, indent=1),
                    encoding="utf-8")
    log(f"  依赖图: {len(graph)} 个源 · {edges} 条依赖边 → build/deps.json")
    return path


def find_windres(gxx):
    """R1318i: windres 通常与 g++ 同目录。"""
    import shutil as _sh
    d = os.path.dirname(os.path.abspath(gxx))
    p = os.path.join(d, "windres.exe")
    if os.path.exists(p):
        return p
    return _sh.which("windres")


def build_resource(gxx, obj_dir):
    """Build the complete Win32 resource table, including both library PNGs."""
    if os.name != "nt":
        return None
    rc = ROOT / RESOURCE_RC
    wr = find_windres(gxx)
    if not wr:
        log("  [FAIL] 构建 Windows 资源需要 windres")
        return None
    out = Path(obj_dir) / "app_res.o"
    # Pass the .rc basename only. The preprocessor invoked by windres cannot
    # reliably round-trip an absolute Windows path containing Chinese characters.
    # This step is cheap. Always rebuild to catch changed PNG and ICO files.
    version, _ = release_version()
    numeric_version = version.replace(".", ",") + ",0"
    cmd = [wr, "--use-temp-file", "-DHMDS_FILE_VERSION=" + numeric_version,
           "-i", rc.name, "-o", str(out), "-O", "coff"]
    try:
        pr = subprocess.run(cmd, cwd=rc.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding="utf-8", errors="replace")
        if pr.returncode != 0:
            log("  [FAIL] windres: " + (pr.stdout or "").strip()[:1000])
            return None
        return out
    except OSError as exc:
        log("  [FAIL] windres: %s" % exc)
        return None


def build_parallel(gxx, exe_path, clean, jobs):
    """逐文件编译 + 链接。返回 (成功?, 耗时, 日志行列表)。"""
    # 中间产物放 ASCII 临时目录（中文路径下 ld 可能写不出文件）
    tmp_root = Path(tempfile.gettempdir()) / "hmds_build_obj"
    if clean and tmp_root.exists():
        shutil.rmtree(tmp_root, ignore_errors=True)
    tmp_root.mkdir(parents=True, exist_ok=True)

    inc = [f"-I{ROOT / d}" for d in INCLUDE_DIRS]
    base = COMMON_FLAGS + inc
    if os.name == "nt":
        base = base + WINDOWS_DEFS

    objs, jobs_todo, msgs = [], [], []
    reasons = {}      # ★ 第 286 轮：谁因为什么被判定要重编
    t0 = time.time()

    # ★ 第 108 轮：曾因"只看 .d 里列的依赖"漏掉传递包含，编出与头文件布局不一致的对象
    #   （现象 = 退出时析构崩溃、--clean 后消失）⇒ 当时改成"任何头文件更新就全量重编"。
    # ★ 第 286 轮：改成**逐源传递依赖**判据（改哪个头只重编包含它的源），并把
    #   "扫不出依赖"的源当作保守项（一律按全量重编处理），两边都不吃亏。
    dep_cache = {}
    for src in SOURCES:
        try:
            dep_cache[src] = scan_deps(src)
        except Exception:
            dep_cache[src] = None

    newest_hdr_all = 0.0
    for pat in ("*.h", "*.inc", "*.hpp"):
        for hp in (ROOT / "src").rglob(pat):
            try:
                newest_hdr_all = max(newest_hdr_all, hp.stat().st_mtime)
            except OSError:
                pass
    if newest_hdr_all:
        log(f"  头文件最新时间: {time.strftime('%H:%M:%S', time.localtime(newest_hdr_all))}")

    for src in SOURCES:
        sp = ROOT / src
        if not sp.exists():
            return False, 0.0, [f"[FAIL] 源文件缺失: {src}"]
        # 对象名带上路径哈希，避免不同目录同名文件冲突
        h = hashlib.md5(src.encode("utf-8")).hexdigest()[:8]
        obj = tmp_root / f"{sp.stem}_{h}.o"
        objs.append(obj)
        need = clean or not obj.exists()
        if not need:
            ot = obj.stat().st_mtime
            if sp.stat().st_mtime >= ot:
                need = True
                reasons.setdefault("源文件更新", []).append(src)
            else:
                deps = dep_cache.get(src)
                if deps is None:                      # 依赖扫不出来 ⇒ 退回保守判据
                    if newest_hdr_all >= ot:
                        need = True
                        reasons.setdefault("依赖未知(保守)", []).append(src)
                else:
                    hit = None
                    for d in deps:
                        try:
                            if (ROOT / d).stat().st_mtime > ot:
                                hit = d
                                break
                        except OSError:
                            continue
                    if hit or newest_hdr_all >= ot:   # R762: 兜底，任何头文件更新都重建
                        need = True
                        reasons.setdefault("依赖头更新", []).append(f"{src} ← {hit}")
        if need:
            jobs_todo.append((sp, obj))

    if jobs <= 0:
        jobs = auto_jobs(len(jobs_todo), len(SOURCES))
    if reasons and len(jobs_todo) < len(SOURCES):
        for why, items in reasons.items():
            shown = items[:4]
            more = "" if len(items) <= 4 else f" …共 {len(items)} 个"
            log(f"  重编原因[{why}]: " + ", ".join(shown) + more)
    log(f"  编译 {len(jobs_todo)}/{len(SOURCES)} 个源文件（并行 {jobs}）…")
    procs = []
    sem_fail = []
    i = 0
    while i < len(jobs_todo) or procs:
        while i < len(jobs_todo) and len(procs) < jobs:
            sp, obj = jobs_todo[i]
            i += 1
            cmd = [gxx] + base + ["-MMD", "-MF", str(obj.with_suffix(".d")), "-c", str(sp), "-o", str(obj)]
            procs.append((sp, obj, subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")))
        sp, obj, pr = procs.pop(0)
        out, _ = pr.communicate()
        for line in (out or "").splitlines():
            if line.strip():
                msgs.append(line)
        if pr.returncode != 0:
            sem_fail.append(src_rel(sp))

    if sem_fail:
        return False, time.time() - t0, msgs

    res_obj = build_resource(gxx, tmp_root)     # R1318i: 图标资源
    link = [gxx] + [str(o) for o in objs]
    if os.name == "nt" and not res_obj:
        return False, time.time() - t0, msgs + ["error: Windows resources missing"]
    if res_obj:
        link.append(str(res_obj))
    link += ["-o", str(exe_path)]
    if os.name == "nt":
        link += WINDOWS_DEFS + WINDOWS_LIBS     # -municode 必须同时给链接器，否则找 wmain 失败
    log("  链接 …")
    pr = run(link, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    for line in (pr.stdout or "").splitlines():
        if line.strip():
            msgs.append(line)
    return pr.returncode == 0, time.time() - t0, msgs


def build_single_shot(gxx, exe_path, clean):
    inc = [f"-I{ROOT / d}" for d in INCLUDE_DIRS]
    cmd = [gxx] + COMMON_FLAGS + inc
    if os.name == "nt":
        cmd += WINDOWS_DEFS
    cmd += [str(ROOT / s) for s in SOURCES]
    # R1318n: Windows 全量单步构建也要带图标资源
    _sstmp = Path(tempfile.gettempdir()) / "hmds_build_obj"
    _sstmp.mkdir(parents=True, exist_ok=True)
    _ssres = build_resource(gxx, _sstmp)
    if os.name == "nt" and not _ssres:
        return False, 0.0, ["error: Windows resources missing"]
    if _ssres:
        cmd.append(str(_ssres))
    cmd += ["-o", str(exe_path)]
    if os.name == "nt":
        cmd += WINDOWS_LIBS
    t0 = time.time()
    pr = run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")
    msgs = [l for l in (pr.stdout or "").splitlines() if l.strip()]
    return pr.returncode == 0, time.time() - t0, msgs


def src_rel(p):
    try:
        return str(Path(p).resolve().relative_to(ROOT))
    except Exception:
        return str(p)


def build_cli(gxx, jobs):
    """★ 第 158 轮：编跨平台 headless 入口 ycore-cli。

    刻意**不带 WINDOWS_LIBS**、不带 main.cpp 那套外壳 —— 它只依赖 src/core + 标准库。
    在 Windows 上编得过，就等于证明了"这份代码没有 Win32 依赖"（Linux/macOS 用同一份源）。
    """
    tmp = Path(tempfile.gettempdir()) / "ycore_cli_obj"
    if tmp.exists():
        shutil.rmtree(tmp, ignore_errors=True)
    tmp.mkdir(parents=True, exist_ok=True)

    srcs = [s for s in SOURCES if s.startswith("src/core/")] + ["tools/cli_main.cpp"]
    inc = [f"-I{ROOT / d}" for d in INCLUDE_DIRS]
    base = COMMON_FLAGS + inc
    if os.name == "nt":
        base = base + WINDOWS_DEFS

    objs, msgs = [], []
    t0 = time.time()
    procs = []
    for src in srcs:
        sp = ROOT / src
        if not sp.exists():
            return False, 0.0, [f"[FAIL] 源文件缺失: {src}"]
        obj = tmp / (sp.stem + ".o")
        objs.append(obj)
        procs.append((sp, obj, subprocess.Popen(
            [gxx] + base + ["-c", str(sp), "-o", str(obj)],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
            encoding="utf-8", errors="replace")))
        if len(procs) >= jobs:
            sp2, obj2, pr = procs.pop(0)
            out, _ = pr.communicate()
            msgs += [f"{src_rel(sp2)}: {l}" for l in (out or "").splitlines()]
            if pr.returncode != 0:
                return False, time.time() - t0, msgs
    for sp2, obj2, pr in procs:
        out, _ = pr.communicate()
        msgs += [f"{src_rel(sp2)}: {l}" for l in (out or "").splitlines()]
        if pr.returncode != 0:
            return False, time.time() - t0, msgs

    exe = Path(tempfile.gettempdir()) / "ycore_cli" / "ycore-cli.exe"
    exe.parent.mkdir(parents=True, exist_ok=True)
    # R1318n: CLI 是跨平台 headless，**不带** Windows 图标资源
    link = [gxx] + [str(o) for o in objs] + ["-o", str(exe), "-static", "-static-libgcc", "-static-libstdc++"]
    pr = subprocess.run(link, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if pr.returncode != 0:
        msgs.append("[link] " + (pr.stdout or "") + (pr.stderr or ""))
        return False, time.time() - t0, msgs
    final = ROOT / "build" / "ycore-cli.exe"
    shutil.copyfile(exe, final)
    return True, time.time() - t0, [f"[OK] build/ycore-cli.exe {final.stat().st_size:,} 字节（{len(srcs)} 个源）"]


def auto_jobs(n_todo, total):
    """★ 第 285 轮：并行度自适应。
    过小的文件集开满核只会增加进程调度开销；过大的文件集才需要满载。
    经验规则：取(核数, ceil(n_todo/2))的较小值，且至少 2、至多核数。"""
    cpus = max(1, os.cpu_count() or 4)
    if n_todo <= 0:
        return 1
    want = max(2, (n_todo + 1) // 2)
    return max(1, min(cpus, want))


def write_build_stats(payload):
    """★ 第 285 轮：把本次构建的时间/告警/对象数写进 build/buildstats.json，
    并保留最近 20 条历史，便于看"构建是不是越拖越久"。"""
    import json
    path = ROOT / "build" / "buildstats.json"
    hist = []
    try:
        if path.exists():
            hist = json.loads(path.read_text(encoding="utf-8")).get("history", [])
    except Exception:
        hist = []
    hist = (hist + [payload])[-20:]
    path.write_text(json.dumps({"history": hist}, ensure_ascii=False, indent=1), encoding="utf-8")
    return path


def last_build_secs():
    import json
    path = ROOT / "build" / "buildstats.json"
    try:
        hist = json.loads(path.read_text(encoding="utf-8")).get("history", [])
        return float(hist[-1]["totalSec"]) if hist else None
    except Exception:
        return None


def main():
    ap = argparse.ArgumentParser(add_help=True)
    ap.add_argument("--clean", action="store_true", help="清空对象缓存后全量编译")
    ap.add_argument("--single-shot", action="store_true", help="一次性 g++ 编译（旧 build.sh 行为）")
    ap.add_argument("--check", action="store_true", help="只探测编译器")
    ap.add_argument("--compiler", default=None, help="显式指定 g++ 路径")
    ap.add_argument("--jobs", type=int, default=0, help="并行编译数（0 = 自适应）")
    ap.add_argument("--cli", action="store_true", help="只编跨平台 headless 入口 ycore-cli")
    ap.add_argument("--deps-report", action="store_true", help="只输出头文件依赖图（build/deps.json）")
    args = ap.parse_args()

    gxx, ver, tried = find_compiler(args.compiler)
    if not gxx:
        log("[FAIL] 找不到可用的 g++（需要支持 -std=c++20 的 MinGW-w64 / GCC 8+）")
        for p, why in tried:
            log(f"       跳过 {p}: {why}")
        return 1
    log(f"编译器: {gxx}")
    log(f"版本  : {ver}")
    if args.check:
        for p, why in tried:
            log(f"  (跳过 {p}: {why})")
        return 0

    if args.deps_report:
        write_deps_report()
        return 0

    if args.cli:
        ok, secs, msgs = build_cli(gxx, args.jobs)
        for m in (msgs[-15:] if not ok else msgs[-3:]):
            log("   " + m)
        if not ok:
            log(f"\n[FAIL] ycore-cli 构建失败（{secs:.1f}s）")
            return 1
        log(f"\n[OK] ycore-cli 构建成功（{secs:.1f}s）")
        return 0

    out_dir = ROOT / "build"
    out_dir.mkdir(exist_ok=True)
    final = out_dir / "hmds.exe"

    # 输出先落到 ASCII 临时目录
    tmp_exe = Path(tempfile.gettempdir()) / "hmds_build" / "hmds.exe"
    tmp_exe.parent.mkdir(parents=True, exist_ok=True)

    t_all = time.time()
    if args.single_shot:
        ok, secs, msgs = build_single_shot(gxx, tmp_exe, args.clean)
    else:
        ok, secs, msgs = build_parallel(gxx, tmp_exe, args.clean, args.jobs)

    warns = [m for m in msgs if "warning:" in m]
    errs = [m for m in msgs if "error:" in m]
    for m in msgs[-40:] if not ok else warns[-10:]:
        log("   " + m)

    if not ok:
        log(f"\n[FAIL] 构建失败（{len(errs)} 条 error，耗时 {secs:.1f}s）")
        return 1

    shutil.copyfile(tmp_exe, final)
    size = final.stat().st_size
    total_secs = time.time() - t_all
    log(f"\n[OK] 构建成功: build/hmds.exe  {size:,} 字节  "
        f"（编译 {secs:.1f}s，总计 {total_secs:.1f}s，警告 {len(warns)} 条）")

    # ★ 第 285 轮：统计落盘 + 与上次对比
    prev = last_build_secs()
    n_obj = len(list((out_dir / ".obj").glob("*.o"))) if (out_dir / ".obj").exists() else 0
    stats_path = write_build_stats({
        "when": time.strftime("%Y-%m-%d %H:%M:%S"),
        "totalSec": round(total_secs, 2),
        "compileSec": round(secs, 2),
        "jobs": args.jobs if args.jobs > 0 else auto_jobs(len(SOURCES), len(SOURCES)),
        "objs": n_obj,
        "warnings": len(warns),
        "bytes": size,
        "clean": bool(args.clean),
        "singleShot": bool(args.single_shot),
    })
    if prev is not None:
        delta = total_secs - prev
        log(f"     构建耗时: {total_secs:.1f}s（上次 {prev:.1f}s，{'+' if delta >= 0 else ''}{delta:.1f}s）"
            f" · 统计: build/buildstats.json")
    else:
        log("     构建耗时已记录到 build/buildstats.json（下次构建会自动对比）")
    if warns:
        # ★ 第 362 轮：唯一那条"既有告警"已经修掉了（nds_boot.cpp 的 VRAM 越界扫描——
        #   它其实不是误报，是真越界读）。所以这里不再给任何人开后门：
        #   有告警就是要处理，别再往"已知告警"里塞名字。
        log("     注意：有 %d 条告警。构建基线是 0 条——新告警必须在当轮修掉。" % len(warns))
    return 0


if __name__ == "__main__":
    sys.exit(main())
