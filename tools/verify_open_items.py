# -*- coding: utf-8 -*-
"""R1099: 未决问题里**可机器判定的部分**必须真的仍然成立。

可判定项：
  ③ NCS / DPCS 两族未实现   —— 源码里不该出现这些命令的方法
  ④ OP 的 D 向量取 V0        —— psx_gte.cpp 的 Op() 应读写 dr[0]/dr[1]
  ⑤ GPU 24bit 输出未实现     —— psx_gpu.cpp 里不该有 24bit 实现

不可判定项（策略/资料依赖）在输出里明确标出，不计入通过与否。
"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GTE_H = os.path.join(REPO, "src", "core", "psx_gte.h")
GTE_C = os.path.join(REPO, "src", "core", "psx_gte.cpp")
GPU_C = os.path.join(REPO, "src", "core", "psx_gpu.cpp")

MANUAL = [
    u"① GTE 光照矩阵与 BK 编号重叠（知识缺口，需可靠出处）",
    u"② LZC 的 44 位打包未核实（需资料）",
    u"⑥ SPU 湿度单调性 —— R1783 已由 --psx-loudness-exam S9–S12 实测关闭",
    u"⑦ 不承诺商业游戏可玩性（策略）",
]


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    problems = []
    h = io.open(GTE_H, encoding="utf-8").read()
    c = io.open(GTE_C, encoding="utf-8").read()
    g = io.open(GPU_C, encoding="utf-8").read()

    # ③
    for name in ("Ncs", "Ncds", "Nccs", "Dpcs", "Intpl", "Dcpl", "Dpct", "Lzc"):
        if re.search(r"void\s+%s\s*\(" % name, h):
            problems.append(u"③ %s 已实现，未决项该关闭" % name)

    # ④
    m = re.search(r"void Gte::Op\(.*?\n\}", c, re.S)
    if not m:
        problems.append(u"④ 找不到 Gte::Op 实现")
    else:
        body = m.group(0)
        if "dr[0]" not in body or "dr[1]" not in body:
            problems.append(u"④ Op 没有从 V0（dr[0]/dr[1]）取 D 向量")

    # ⑤
    if re.search(r"24\s*-?\s*bit|bpp24|Bit24", g, re.I):
        problems.append(u"⑤ psx_gpu.cpp 出现了 24bit 相关实现，未决项该关闭")

    print(u"未决项复核：可判定 3 项、需人工 4 项")
    for item in MANUAL:
        print(u"  [手动] " + item)
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 可判定的三项仍然成立（NCS/DPCS 未实现、OP 用 V0、无 24bit 实现）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
