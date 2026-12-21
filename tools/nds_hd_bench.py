#!/usr/bin/env python3
"""R1904 · NDS 双屏可重复基准（Windows / MinGW）。

  python tools/nds_hd_bench.py --pack D:/tmp_android/hd-pack --gpu --json build/hd-layers.json
  python tools/nds_hd_bench.py --rom samples/nds-2d.nds --triangle --scales 1 2 3 6 --json build/hd-3d.json

每种倍率和素材模式使用独立进程，启动及预热不计入统计。默认测模拟与双屏
RGB565 合成。--gpu 另测离屏 OpenGL 参考路径；同步等 GPU 结束的总耗时只
代表该实验，不推算 Android/GDI 帧率。没有硬件计时器时明确返回不可用。
"""
import os
import sys

# tools/inspect.py 遮蔽标准库，沿用 build.py 的处理。
here = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.getcwd()) != here]

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import math
from pathlib import Path
import runpy
import shutil
from statistics import median
import subprocess
import tempfile

ROOT = Path(here).parent
BUILD = runpy.run_path(str(ROOT / "tools/build.py"))


def compile_probe(work, cache, pack, env):
    # 与 build.py --cli 一样只链接 src/core。读取既有对象，不向主构建缓存写入。
    gxx, version, _ = BUILD["find_compiler"]()
    if not gxx:
        raise RuntimeError("找不到项目使用的 MinGW 编译器")
    flags = [gxx, *BUILD["COMMON_FLAGS"], *BUILD["WINDOWS_DEFS"]]
    flags += ["-I" + str(ROOT / p) for p in BUILD["INCLUDE_DIRS"]]

    def obj(src):
        path = ROOT / src
        key = hashlib.md5(src.encode("utf-8")).hexdigest()[:8]
        out = cache / (path.stem + "_" + key + ".o")
        if out.is_file():
            deps = [path, *(ROOT / p for p in BUILD["scan_deps"](src))]
            if out.stat().st_mtime_ns > max(p.stat().st_mtime_ns for p in deps):
                return out
        out = work / out.name
        subprocess.run([*flags, "-c", path, "-o", out], env=env, check=True)
        return out

    with ThreadPoolExecutor(max_workers=3) as pool:
        objs = list(pool.map(obj, (p for p in BUILD["SOURCES"] if p.startswith("src/core/"))))
    exe = work / "hd-bench.exe"
    driver = work / "bench.o"
    defines = ["-DBENCH_HD_PACK"] if pack else []
    subprocess.run([*flags, *defines, "-Wall", "-Wextra", "-c", ROOT / "tools/nds_hd_bench.cpp",
                    "-o", driver], env=env, check=True)
    subprocess.run([gxx, driver, *objs, "-o", exe, "-static", "-lpsapi", "-lopengl32",
                    "-lgdi32", "-luser32"], env=env, check=True)
    return exe, version


def timings(values):
    ordered = sorted(values)
    return {"median": round(median(ordered), 4), "p95": round(ordered[math.ceil(.95 * len(ordered)) - 1], 4)}


def trial(exe, scale, args, pack, env, gpu):
    child_env = dict(env)
    if pack:
        child_env["HMDS_HD_PACK"] = str(pack)
    run = subprocess.run([exe, str(scale), str(args.warmup), str(args.frames), "1" if gpu else "0", str(int(args.triangle))],
                         cwd=exe.parent, env=child_env, capture_output=True,
                         encoding="utf8", errors="replace", timeout=max(120, args.frames + args.warmup))
    if run.returncode:
        if gpu and run.returncode == 5:
            raise GpuError(run.stderr.strip())
        raise RuntimeError(f"{scale}x 测量失败，退出码 {run.returncode} {run.stderr.strip()}")
    lines = run.stdout.splitlines()
    renderer = next((l[9:] for l in lines if l.startswith("renderer ")), None)
    rows = [list(map(float, l.split()[1:])) for l in lines if l.startswith("frame ")]
    if len(rows) != args.frames or (gpu and not renderer):
        raise RuntimeError("基准数据不完整")
    _, peak, native_hash, output_hash = next(l for l in lines if l.startswith("final ")).split()
    sim, compose, wall, gl, matched, raster, triangles, hardware = zip(*rows)
    return dict(scale=scale, mode="pack" if pack else "base", cpu_emulation_ms=timings(sim),
                cpu_output_ms=timings(compose), wall_ms=timings(wall),
                gpu_ms=timings(gl) if gpu else None, renderer=renderer,
                peak_working_set_bytes=int(peak), rgb565_bytes_per_frame=256 * 192 * 2 * 2 * scale * scale,
                hit_frames=sum(v > 0 for v in matched), max_matched_pixels=int(max(matched)),
                hardware_probe_ms=timings(hardware) if args.triangle else None,
                max_raster_scale=int(max(raster)) if any(triangles) else None, max_triangles=int(max(triangles)),
                last_native_hash=native_hash, last_output_hash=output_hash)


class GpuError(RuntimeError):
    pass


def measure(args):
    tmp = args.temp.resolve()
    tmp.mkdir(exist_ok=True, parents=True)
    env = {**os.environ, "TEMP": str(tmp), "TMP": str(tmp), "HMDS_RTCFIX": "1"}
    for k in list(env):
        if k.startswith("HMDS_HD_") or k == "HMDS_RTCREAL":
            env.pop(k)
    with tempfile.TemporaryDirectory(prefix="nds-bench-", dir=tmp) as stage:
        work = Path(stage)
        rom = work / "bench.nds"
        shutil.copyfile(args.rom, rom)
        exe, compiler = compile_probe(work, tmp / "hmds_build_obj", args.pack, env)
        modes = [None, args.pack] if args.pack else [None]
        rows, recommendations = [], {}
        for pack in modes:
            trials = [trial(exe, k, args, pack, env, args.gpu) for k in sorted(set(args.scales))]
            fits = [row["scale"] for row in trials if row["wall_ms"]["p95"] <= args.budget_ms]
            recommendations[trials[0]["mode"]] = max(fits, default=None)
            rows.extend(trials)
        if args.pack:
            for base, hd in zip(rows[:len(trials)], trials):
                if base["last_native_hash"] != hd["last_native_hash"]:
                    raise RuntimeError(f"{hd['scale']}× 启用外置素材后原生画面出现差异")
                hd["changed_display"] = base["last_output_hash"] != hd["last_output_hash"]
            if not any(x["hit_frames"] for x in trials):
                raise RuntimeError("所有档位均未命中素材，不记录为有效替换测试")
        return dict(rom=args.rom.name, sha256=hashlib.sha256(rom.read_bytes()).hexdigest(), compiler=compiler,
                    frames=args.frames, warmup=args.warmup, budget_ms=args.budget_ms,
                    backend="offscreen-GL-2560x1440-sync" if args.gpu else "cpu-no-present",
                    highest_tested_scale_in_budget=recommendations, measurements=rows)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rom", type=Path, default=ROOT / "samples/nds-2d-layers.nds")
    ap.add_argument("--pack", type=Path, help="额外运行一组外置素材对照")
    ap.add_argument("--scales", nargs="+", type=int, choices=range(1, 7), default=[1, 2, 3, 4, 5, 6])
    ap.add_argument("--frames", type=int, default=60)
    ap.add_argument("--warmup", type=int, default=8)
    ap.add_argument("--budget-ms", type=float, default=16.7)
    ap.add_argument("--triangle", action="store_true", help="额外注入单个三角形，使用 nds-2d.nds 验证硬件光栅、引擎 A 帧中心和双屏输出")
    ap.add_argument("--gpu", action="store_true", help="使用 Windows 离屏 OpenGL 同步测量")
    ap.add_argument("--json", type=Path)
    ap.add_argument("--temp", type=Path, default=Path("D:/tmp_android"), help="与 build.py 使用的 ASCII 临时根相同")
    args = ap.parse_args()
    if os.name != "nt":
        ap.error("本基准使用 Windows 进程工作集和 WGL")
    if not args.rom.is_file() or not args.temp.resolve().as_posix().isascii():
        ap.error("检查 ROM 与 ASCII 临时目录")
    if args.frames < 1 or args.warmup < 0 or not 0 < args.budget_ms < math.inf:
        ap.error("采样帧数、预热帧数或时限无效")
    if args.triangle and (not args.warmup or args.pack or args.rom.resolve() != (ROOT / 'samples/nds-2d.nds').resolve()):
        ap.error("--triangle 需要 --rom samples/nds-2d.nds、预热帧且不加载图块包")
    if args.pack:
        args.pack = args.pack.resolve()
        if not args.pack.is_dir():
            ap.error("--pack 需要一个已存在的目录")
    try:
        data = measure(args)
    except GpuError as ex:
        ap.exit(2, f"离屏 GPU 计时不可用 ({ex})，可去掉 --gpu 仅测 CPU。\n")
    except (RuntimeError, OSError, subprocess.SubprocessError) as ex:
        ap.exit(1, f"测量未完成：{ex}\n")
    if args.json:
        args.json.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(data["backend"], data["rom"], "frames", data["frames"])
    print("mode scale  sim_p95  output_p95  gpu_p95  total_median  total_p95 (ms)  peak_MiB  RGB565_MiB  hit_frames")
    for m in data["measurements"]:
        gpu = f"{m['gpu_ms']['p95']:.3f}" if m['gpu_ms'] else "n/a"
        print(f"{m['mode']} {m['scale']:4d} {m['cpu_emulation_ms']['p95']:9.3f} {m['cpu_output_ms']['p95']:11.3f}"
              f" {gpu:>9s} {m['wall_ms']['median']:13.3f} {m['wall_ms']['p95']:11.3f}"
              f" {m['peak_working_set_bytes']/2**20:14.2f} {m['rgb565_bytes_per_frame']/2**20:11.4f} {m['hit_frames']:11d}")
    if args.triangle:
        print("Hardware triangle P95 (ms)", [m["hardware_probe_ms"]["p95"] for m in data["measurements"]])
    print("按 p95 预算推荐最高已测档 (None 表示所有档均超时)", data["highest_tested_scale_in_budget"])


if __name__ == "__main__":
    main()
