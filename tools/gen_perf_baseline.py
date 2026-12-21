# -*- coding: utf-8 -*-
"""R1267: `tools/gen_perf_baseline.py` —— **自动生成** `docs/PERF_BASELINE.md` 的数据表。

**为什么写脚本而不是手工填**：手工填一次就过时了 —— 下一轮改了渲染或音频，
表里还是旧数字，而**没人会记得重填**。脚本生成则每条命令都能重跑核对。

用法：
  python tools/gen_perf_baseline.py            # 打印表格（不写文件）
  python tools/gen_perf_baseline.py --write    # 写进 docs/PERF_BASELINE.md 的标记区
"""
import io
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")

# 核 → ROM（与 core-perf / core-sample 闸门同一份映射）
ROMS = [
    ("nds", "rom/牧场物语精灵驿站.nds"),
    ("gba", "gba/hmds-demo.gba"),
    ("gb", "gba/hmds-gbtest.gb"),
    ("nes", "gba/hmds-nesdemo.nes"),
    ("md", "gba/hmds-mddemo.bin"),
    ("pce", "gba/hmds-pcedemo.bin"),
    ("wsc", "gba/hmds-wscdemo.wsc"),
    ("sfc", "gba/hmds-sfcdemo.bin"),
    ("n64", "gba/hmds-n64demo.n64"),
    ("dos", "gba/hmds-dosdemo.com"),
    ("msx", "gba/hmds-msx.msx"),
    ("zx", "gba/hmds-zx.rom"),
    # R1309: 补上有真实样例 ROM 的两个核
    #   （cps1/sms/psx/ss 的考卷不落 ROM 文件，所以不进这张表 —— 不伪造路径）
    ("neogeo", "build/neogeo_boot_exam.p1"),
    ("cps2", "build/neogeo_boot_exam.p1"),   # CPS2 也吃这个最小 ROM（PC=0x200 原地循环）
]

FRAMES = 900


def run_one(cid, rom, frames):
    """返回 dict 或 None"""
    if not os.path.exists(os.path.join(REPO, rom)):
        return None
    try:
        r = subprocess.run([EXE, "--%s-perf" % cid, rom, str(frames)],
                           cwd=REPO, capture_output=True, timeout=600)
    except Exception:
        return None
    out = (r.stdout or b"").decode("utf-8", "replace")
    if r.returncode != 0:
        return None

    def grab(pat, default=None):
        m = re.search(pat, out)
        return m.group(1) if m else default

    avg = grab(r"avg=([0-9.]+)ms")
    mn = grab(r"min=([0-9.]+)ms")
    mx = grab(r"max=([0-9.]+)ms")
    fps = grab(r"fps=([0-9.]+)")
    spikes = grab(r"spikes=(\d+)", "0")
    seg = re.search(r"分段：前 ([0-9.]+)ms · 中 ([0-9.]+)ms · 后 ([0-9.]+)ms（差 (-?\d+)%）", out)
    if not avg:
        return None
    return {
        "id": cid, "rom": rom, "frames": frames,
        "avg": float(avg), "min": float(mn), "max": float(mx),
        "fps": float(fps), "spikes": int(spikes),
        "s0": float(seg.group(1)) if seg else None,
        "s1": float(seg.group(2)) if seg else None,
        "s2": float(seg.group(3)) if seg else None,
        "dseg": int(seg.group(4)) if seg else None,
    }


def build_table(rows):
    L = []
    L.append(u"| 核 | avg | min | max | FPS | 尖峰 | 分段差 |")
    L.append(u"|---|---|---|---|---|---|---|")
    for r in rows:
        dseg = (u"%+d%%" % r["dseg"]) if r["dseg"] is not None else u"—"
        L.append(u"| `%s` | %.3f ms | %.3f ms | %.3f ms | %.1f | %d | %s |" % (
            r["id"], r["avg"], r["min"], r["max"], r["fps"], r["spikes"], dseg))
    return u"\n".join(L)


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    if not os.path.exists(EXE):
        print(u"FAIL: build/hmds.exe 不存在（先跑 python tools/build.py）")
        return 1

    rows = []
    for cid, rom in ROMS:
        r = run_one(cid, rom, FRAMES)
        if r:
            rows.append(r)
            print(u"  %-4s avg=%.3fms fps=%.1f spikes=%d" % (cid, r["avg"], r["fps"], r["spikes"]))
        else:
            print(u"  %-4s 跳过（无 ROM 或跑失败）" % cid)

    if len(rows) < 10:
        print(u"FAIL: 只测到 %d 核（<10）" % len(rows))
        return 1

    table = build_table(rows)
    print()
    print(table)

    if "--write" in sys.argv:
        P = os.path.join(REPO, "docs", "PERF_BASELINE.md")
        s = io.open(P, encoding="utf-8").read()
        B0 = u"<!-- PERF_TABLE_BEGIN -->"
        B1 = u"<!-- PERF_TABLE_END -->"
        if B0 in s and B1 in s:
            i = s.index(B0) + len(B0)
            j = s.index(B1)
            s = s[:i] + u"\n" + table + u"\n" + s[j:]
        else:
            s += u"\n\n## %d 帧实测全表（由 tools/gen_perf_baseline.py 生成）\n\n" % FRAMES
            s += B0 + u"\n" + table + u"\n" + B1 + u"\n"
        io.open(P, "w", encoding="utf-8").write(s)
        print(u"\n已写入 docs/PERF_BASELINE.md")

    print(u"OK: %d 核基线生成完毕（%d 帧）" % (len(rows), FRAMES))
    return 0


if __name__ == "__main__":
    sys.exit(main())