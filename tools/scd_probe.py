#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""scd_probe.py —— Sega CD 镜像探针（R626 工具轮）

用法：
    python tools/scd_probe.py <镜像.iso|.cue> [--sector N] [--json]

输出：格式、扇区大小、扇区数、FAD 范围、指定扇区前 16 字节（十六进制）。
"""
import json
import os
import struct
import sys


def parse_cue(path):
    d = os.path.dirname(path) or "."
    ref, size, tracks = None, None, 0
    for ln in open(path, "r", encoding="utf-8", errors="replace"):
        t = ln.strip()
        if t.upper().startswith("FILE"):
            q = t.find('"')
            if q >= 0:
                ref = t[q + 1:t.find('"', q + 1)]
        elif t.upper().startswith("TRACK"):
            tracks += 1
            if "MODE1/2352" in t:
                size = 2352
            elif "MODE2/2352" in t:
                size = 2352
            elif "MODE1/2048" in t:
                size = 2048
    if not ref or not size:
        raise SystemExit("cue 解析失败：缺 FILE 或 TRACK 模式")
    return os.path.join(d, ref), size, tracks


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    path = sys.argv[1]
    sector = 0
    as_json = "--json" in sys.argv
    if "--sector" in sys.argv:
        sector = int(sys.argv[sys.argv.index("--sector") + 1])

    ext = os.path.splitext(path)[1].lower()
    if ext == ".cue":
        binp, size, tracks = parse_cue(path)
    elif ext == ".iso":
        binp, size, tracks = path, 2048, 1
    else:
        raise SystemExit("只支持 .iso / .cue")
    if not os.path.exists(binp):
        raise SystemExit("数据文件不存在：%s" % binp)
    total = os.path.getsize(binp) // size
    if sector < 0 or sector >= total:
        raise SystemExit("扇区越界：%d（共 %d）" % (sector, total))

    with open(binp, "rb") as f:
        f.seek(sector * size + (16 if size == 2352 else 0))
        data = f.read(16)

    out = {
        "image": path,
        "data": binp,
        "format": "cue" if ext == ".cue" else "iso",
        "sectorSize": size,
        "sectors": total,
        "tracks": tracks,
        "fadFirst": 150,
        "fadLast": 150 + total - 1,
        "sector": sector,
        "head16": data.hex().upper(),
    }
    if as_json:
        print(json.dumps(out, ensure_ascii=False, indent=2))
    else:
        for k, v in out.items():
            print("%-10s %s" % (k, v))


if __name__ == "__main__":
    main()
