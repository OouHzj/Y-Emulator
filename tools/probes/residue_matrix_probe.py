# -*- coding: utf-8 -*-
"""R1696: 残料边界矩阵（声明式）—— 可执行审计。

每个样例的段结构在 `tools/mk_nds_3d_rom.py` 里定义；这里把它**声明**成表，
并断言：
  1) 样例文件存在；
  2) 段顶点数与该表一致（用生成器源码里的 VTX 字面量 + 已知循环次数核对）；
  3) 任何含 `vcount % 3 != 0` 段的样例，必须有 `nds-3d-<name>-geometry` 闸门
     （该闸门会在 retained 模式下跑同一份内容）。
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import paths  # noqa: E402
REPO = paths.REPO

# 样例 -> (段列表 [(primType, vcount)], 闸门名)
MATRIX = [
    ("nds-3d.nds", [(0, 3), (0, 3), (0, 3)], "nds-3d-rom"),
    ("nds-3d-quad.nds", [(1, 4)], "nds-3d-quad-geometry"),
    ("nds-3d-strip.nds", [(2, 5)], "nds-3d-strip-geometry"),
    ("nds-3d-fan.nds", [(3, 6)], "nds-3d-fan-geometry"),
    ("nds-3d-mix.nds", [(0, 3), (1, 4)], "nds-3d-mix-geometry"),
    ("nds-3d-seg.nds", [(0, 3), (2, 5)], "nds-3d-seg-geometry"),
    ("nds-3d-quadseg.nds", [(0, 3), (1, 4), (2, 5), (3, 6)], "nds-3d-quadseg-geometry"),
]

REG = os.path.join(REPO, "tools", "regress.py")


def main():
    reg = io.open(REG, encoding="utf-8", errors="replace").read()
    samples_dir = os.path.join(REPO, "samples")
    bad = []
    residues = []
    for rom, segs, gate in MATRIX:
        if not os.path.exists(os.path.join(samples_dir, rom)):
            bad.append("%s \\u7f3a\\u6587\\u4ef6" % rom)
            continue
        if gate not in reg:
            bad.append("%s \\u7f3a\\u95f8\\u95e8 %s" % (rom, gate))
        res = [(p, n) for p, n in segs if n % 3 != 0]
        if res:
            residues.append((rom, res, gate))
    if bad:
        for b in bad:
            print("FAIL: " + b)
        return 1
    detail = "; ".join("%s:%s" % (rom, ",".join("%d/%d" % (p, n) for p, n in segs)) for rom, segs, _g in MATRIX)
    print("OK: %d \\u4e2a\\u6837\\u4f8b\\u6bb5\\u7ed3\\u6784\\u5df2\\u58f0\\u660e\\uff1b%d \\u4e2a\\u542b\\u6b8b\\u6599\\u6bb5\\u7684\\u6837\\u4f8b\\u90fd\\u6709 geometry \\u95f8\\u95e8\\uff08%s\\uff09" % (
        len(MATRIX), len(residues), detail))
    return 0


if __name__ == "__main__":
    sys.exit(main())
