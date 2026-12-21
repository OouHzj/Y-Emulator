"""R1585: 生成 NDS 3D 样例 ROM —— ARM9 写 GE 命令流，SWAP_BUFFERS 触发渲染。

与 2D 样例同一套 ROM 头构造（tools/gbaasm.py + crc16）。
ARM9 程序：
  1) 开主引擎（POWCNT1 = 0x0203）
  2) 对 0x04000444 逐字写入 GE 命令流（COLOR / BEGIN_VTXS / VTX_16 / END_VTXS / SWAP）
  3) 死循环
"""
import os
import sys

_SELF_DIR = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or os.getcwd()) != _SELF_DIR] + [_SELF_DIR]

import argparse
import hashlib
from pathlib import Path
import struct

REPO = Path(__file__).resolve().parent.parent

ARM9_RAM = 0x02000000
ARM7_RAM = 0x02380000
IDLE = struct.pack("<I", 0xEAFFFFFE)

GE_COLOR = 0x20
GE_VTX_16 = 0x23
GE_BEGIN_VTXS = 0x40
GE_END_VTXS = 0x41
GE_SWAP_BUFFERS = 0x50
GE_NORMAL = 0x21
GE_LIGHT_VECTOR = 0x31
GE_MTX_PUSH = 0x11
GE_MTX_POP = 0x12
GE_POLYGON_ATTR = 0x29
GE_COLOR_KEY = 0x3A
GE_OUTLINE = 0x3B
GE_TEXFILTER = 0x3C
GE_FOG_COLOR = 0x38
GE_FOG_OFFSET = 0x39
GE_TEXIMAGE = 0x2A
GE_TEXCOORD = 0x22
GE_MTX_LOAD_4x4 = 0x15
GE_MTX_IDENTITY = 0x14


def crc16(data):
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xA001 if crc & 1 else 0)
    return crc


def cmd_stream():
    """返回 [(opcode, [params...]), ...]，与 mk_nds_3d_sample.py 的命令流一致。"""
    # R1642: \u56db\u8fb9\u5f62\u6a21\u5f0f\uff08\u73af\u5883\u53d8\u91cf\uff09\u2014\u2014\u7528\u4e8e\u9a8c\u8bc1 primType=1
    # R1643: strip \u6a21\u5f0f\uff08primType=2\uff0c5 \u9876\u70b9\uff09
    # R1652: \u6df7\u5408\u6a21\u5f0f \u2014\u2014 \u4e00\u6bb5\u4e09\u89d2\u5f62 + \u4e00\u6bb5\u56db\u8fb9\u5f62
    # R1684: fan 模式 —— 6 顶点（中心 + 5 个半圆弧点）→ 4 个三角形
    # R1688: 多段样例 —— 第 1 段三角形（绿）+ 第 2 段 strip（蓝）
    # R1691: 四段样例 —— 三角/quad/strip/fan 各一段
    if os.environ.get("Y_NDS3D_QUADSEG") == "1":
        qs = []
        qs.append((GE_MTX_IDENTITY, []))
        # 第 1 段：三角形（绿 0x03E0）
        qs.append((GE_COLOR, [0x03E0]))
        qs.append((GE_BEGIN_VTXS, [0]))
        for _x, _y in ((-60000, -16000), (-48000, -16000), (-54000, 16000)):
            qs.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        qs.append((GE_END_VTXS, []))
        # 第 2 段：四边形（蓝 0x7C00）
        qs.append((GE_COLOR, [0x7C00]))
        qs.append((GE_BEGIN_VTXS, [1]))
        for _x, _y in ((-40000, -16000), (-28000, -16000), (-28000, 16000), (-40000, 16000)):
            qs.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        qs.append((GE_END_VTXS, []))
        # 第 3 段：strip（红 0x001F）
        qs.append((GE_COLOR, [0x001F]))
        qs.append((GE_BEGIN_VTXS, [2]))
        for _x, _y in ((-20000, -16000), (-8000, -16000), (-8000, 16000), (-20000, 16000), (-20000, -16000)):
            qs.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        qs.append((GE_END_VTXS, []))
        # 第 4 段：fan（黄 0x03FF）
        qs.append((GE_COLOR, [0x03FF]))
        qs.append((GE_BEGIN_VTXS, [3]))
        qs.append((GE_VTX_16, [4000 & 0xFFFFFFFF, 0, 1000]))
        for _x, _y in ((4000, -16000), (16000, -16000), (16000, 16000), (4000, 16000)):
            qs.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        qs.append((GE_END_VTXS, []))
        qs.append((GE_SWAP_BUFFERS, [0]))
        return qs

    if os.environ.get("Y_NDS3D_SEG") == "1":
        sg = []
        sg.append((GE_MTX_IDENTITY, []))
        sg.append((GE_COLOR, [0x03E0]))
        sg.append((GE_BEGIN_VTXS, [0]))
        sg.append((GE_VTX_16, [(-56000) & 0xFFFFFFFF, (-20000) & 0xFFFFFFFF, 1000]))
        sg.append((GE_VTX_16, [(-16000) & 0xFFFFFFFF, (-20000) & 0xFFFFFFFF, 1000]))
        sg.append((GE_VTX_16, [(-36000) & 0xFFFFFFFF, (30000) & 0xFFFFFFFF, 1000]))
        sg.append((GE_END_VTXS, []))
        sg.append((GE_COLOR, [0x7C00]))
        sg.append((GE_BEGIN_VTXS, [2]))
        for _x, _y in ((16000, -20000), (56000, -20000), (56000, 30000), (16000, 30000), (16000, -20000)):
            sg.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        sg.append((GE_END_VTXS, []))
        sg.append((GE_SWAP_BUFFERS, [0]))
        return sg

    if os.environ.get("Y_NDS3D_FAN") == "1":
        fa = []
        fa.append((GE_MTX_IDENTITY, []))
        fa.append((GE_COLOR, [0x03E0]))
        fa.append((GE_BEGIN_VTXS, [3]))          # primType = 3 fan
        pts = [(0, 0), (-30000, 0), (-21213, 21213), (0, 30000), (21213, 21213), (30000, 0)]
        for _x, _y in pts:
            fa.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        fa.append((GE_END_VTXS, []))
        fa.append((GE_SWAP_BUFFERS, [0]))
        return fa

    if os.environ.get("Y_NDS3D_MIX") == "1":
        mx = []
        mx.append((GE_MTX_IDENTITY, []))
        # \u7b2c 1 \u6bb5\uff1a\u4e09\u89d2\u5f62\uff08\u7eff\uff0c\u5c45\u4e2d\u504f\u5de6\uff09
        mx.append((GE_COLOR, [0x03E0]))
        mx.append((GE_BEGIN_VTXS, [0]))
        mx.append((GE_VTX_16, [(-56000) & 0xFFFFFFFF, (-20000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_VTX_16, [(-16000) & 0xFFFFFFFF, (-20000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_VTX_16, [(-36000) & 0xFFFFFFFF, (30000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_END_VTXS, []))
        # \u7b2c 2 \u6bb5\uff1a\u56db\u8fb9\u5f62\uff08\u7ea2\uff0c\u5c45\u4e2d\u504f\u53f3\uff09
        mx.append((GE_COLOR, [0x7C00]))
        mx.append((GE_BEGIN_VTXS, [1]))
        mx.append((GE_VTX_16, [(16000) & 0xFFFFFFFF, (-20000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_VTX_16, [(56000) & 0xFFFFFFFF, (-20000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_VTX_16, [(56000) & 0xFFFFFFFF, (30000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_VTX_16, [(16000) & 0xFFFFFFFF, (30000) & 0xFFFFFFFF, 1000]))
        mx.append((GE_END_VTXS, []))
        mx.append((GE_SWAP_BUFFERS, [0]))
        return mx

    if os.environ.get("Y_NDS3D_STRIP") == "1":
        st = []
        st.append((GE_MTX_IDENTITY, []))
        st.append((GE_COLOR, [0x7C00]))
        st.append((GE_BEGIN_VTXS, [2]))
        for _x, _y in ((-30000, -30000), (30000, -30000), (30000, 30000),
                       (-30000, 30000), (-30000, -30000)):
            st.append((GE_VTX_16, [_x & 0xFFFFFFFF, _y & 0xFFFFFFFF, 1000]))
        st.append((GE_END_VTXS, []))
        st.append((GE_SWAP_BUFFERS, [0]))
        return st

    if os.environ.get("Y_NDS3D_QUAD") == "1":
        q = []
        q.append((GE_MTX_IDENTITY, []))
        q.append((GE_COLOR, [0x03E0]))
        q.append((GE_BEGIN_VTXS, [1]))          # primType = 1 \u56db\u8fb9\u5f62
        q.append((GE_VTX_16, [(-30000) & 0xFFFFFFFF, (-30000) & 0xFFFFFFFF, 1000]))
        q.append((GE_VTX_16, [(30000) & 0xFFFFFFFF, (-30000) & 0xFFFFFFFF, 1000]))
        q.append((GE_VTX_16, [(30000) & 0xFFFFFFFF, (30000) & 0xFFFFFFFF, 1000]))
        q.append((GE_VTX_16, [(-30000) & 0xFFFFFFFF, (30000) & 0xFFFFFFFF, 1000]))
        q.append((GE_END_VTXS, []))
        q.append((GE_SWAP_BUFFERS, [0]))
        return q

    out = []
    # R1587: 变换矩阵 = 缩放 1.5 × 绕 Z 旋转 45°（行主序 4x4，16.16）
    c45 = 46341      # cos45 * 65536
    s45 = 46341      # sin45 * 65536
    k15 = 98304      # 1.5 * 65536
    # S * R 的左上 2x2：[[k15*c45, -k15*s45], [k15*s45, k15*c45]]
    m00 = (k15 * c45) >> 16
    m01 = -((k15 * s45) >> 16)
    m10 = (k15 * s45) >> 16
    m11 = (k15 * c45) >> 16
    mat = [
        m00, m01, 0, 0,
        m10, m11, 0, 0,
        0, 0, 65536, 0,
        0, 0, 0, 65536,
    ]
    # R1594: \u5149\u65b9\u5411 +Z\uff0c\u6cd5\u7ebf +Z\uff08\u5e73\u884c \u21d2 \u5168\u4eae\uff09
    out.append((GE_LIGHT_VECTOR, [46341, 0, 46341]))   # R1594: 45\u00b0
    # R1602: \u7b2c\u4e8c\u76cf\u706f\uff08+X \u65b9\u5411\uff09
    out.append((GE_LIGHT_VECTOR, [65536, 0, 0]))
    # R1601: \u7eb9\u7406\u8fc7\u6ee4 = \u53cc\u7ebf\u6027
    out.append((GE_TEXFILTER, [1]))
    out.append((GE_TEXIMAGE, [134285313, 134285313, 17301768, 17301768, 134285313, 134285313, 17301768, 17301768, 134285313, 134285313, 17301768, 17301768, 134285313, 134285313, 17301768, 17301768]))   # R1588: 16 \u4e2a\u7eb9\u7d20\u5b57\uff08\u68cb\u76d8\uff09

    out.append((GE_MTX_LOAD_4x4, [v & 0xFFFFFFFF for v in mat]))
    # R1590: \u96fe\u8272 = \u767d\uff080x7FFF\uff09\uff0c\u5bc6\u5ea6 20
    # R1591: \u591a\u8fb9\u5f62 alpha = 16\uff08\u534a\u900f\u660e\uff09
    # R1598: \u8272\u952e = pal[2] \u7684\u503c\uff08pal[i] = i*7 \u21d2 14\uff09
    out.append((GE_COLOR_KEY, [56]))
    # R1600: 描边 N=16，颜色 = 0x7FFF（白）
    out.append((GE_OUTLINE, [16 | (0x7FFF << 16)]))
    out.append((GE_POLYGON_ATTR, [16]))
    out.append((GE_FOG_COLOR, [0x7FFF]))
    out.append((GE_FOG_OFFSET, [20]))
    # 三角形 A（远 z=50000，绿）
    out.append((GE_COLOR, [0x03E0]))
    out.append((GE_BEGIN_VTXS, [0]))
    texcoords = [(0, 0), (65536, 0), (0, 65536)]
    for i, (x, y) in enumerate(((-40000, -40000), (40000, -40000), (-40000, 40000))):
        u, v = texcoords[i]
        out.append((GE_TEXCOORD, [u, v]))
        out.append((GE_VTX_16, [x & 0xFFFFFFFF, y & 0xFFFFFFFF, 50000]))
    out.append((GE_END_VTXS, []))
    # R1592: push 基准层，给第二个物体一个平移
    out.append((GE_MTX_PUSH, []))
    shift = [
        65536, 0, 0, 20000,
        0, 65536, 0, 0,
        0, 0, 65536, 0,
        0, 0, 0, 65536,
    ]
    out.append((GE_MTX_LOAD_4x4, [v & 0xFFFFFFFF for v in shift]))
    # 三角形 B（近 z=10000，红）
    out.append((GE_COLOR, [0x001F]))
    out.append((GE_BEGIN_VTXS, [0]))
    for i, (x, y) in enumerate(((0, -30000), (60000, 0), (0, 30000))):
        u, v = texcoords[i]
        out.append((GE_TEXCOORD, [u, v]))
        out.append((GE_VTX_16, [x & 0xFFFFFFFF, y & 0xFFFFFFFF, 10000]))
    out.append((GE_END_VTXS, []))
    # R1592: pop 回基准层
    # R1597: \u7b2c三个物体 \u2014\u2014 \u518d push \u4e00\u5c42\uff0c\u5411\u4e0b\u5e73\u79fb
    out.append((GE_MTX_PUSH, []))
    shift2 = [
        65536, 0, 0, -60000,
        0, 65536, 0, 0,
        0, 0, 65536, 0,
        0, 0, 0, 65536,
    ]
    out.append((GE_MTX_LOAD_4x4, [v & 0xFFFFFFFF for v in shift2]))
    out.append((GE_COLOR, [0x7FE0]))     # \u9ec4\uff08\u975e\u7eaf\u7ea2/\u975e\u7eaf\u7eff\uff09
    out.append((GE_BEGIN_VTXS, [0]))
    for i, (x, y) in enumerate(((-20000, 0), (20000, 0), (0, 25000))):
        u, v = texcoords[i]
        out.append((GE_TEXCOORD, [u, v]))
        out.append((GE_VTX_16, [x & 0xFFFFFFFF, y & 0xFFFFFFFF, 20000]))
    out.append((GE_END_VTXS, []))
    out.append((GE_MTX_POP, [0]))
    out.append((GE_MTX_POP, [0]))
    # SWAP 触发渲染
    out.append((GE_SWAP_BUFFERS, [0]))
    # R1597: \u81ea\u68c0 \u2014\u2014 BEGIN/END \u5fc5\u987b\u914d\u5e73\uff0c\u5426\u5219\u547d\u4ee4\u6d41\u672c\u8eab\u5c31\u574f\u4e86
    nbeg = sum(1 for op, _ in out if op == GE_BEGIN_VTXS)
    nend = sum(1 for op, _ in out if op == GE_END_VTXS)
    if nbeg != nend:
        raise SystemExit("cmd_stream: BEGIN %d != END %d" % (nbeg, nend))
    npush = sum(1 for op, _ in out if op == GE_MTX_PUSH)
    npop = sum(1 for op, _ in out if op == GE_MTX_POP)
    if npush != npop:
        raise SystemExit("cmd_stream: PUSH %d != POP %d" % (npush, npop))
    return out


def arm9_program():
    from gbaasm import Asm

    asm = Asm(ARM9_RAM)
    asm.mov("r0", 0x04000000)
    asm.ldr_pc("r1", "power")
    asm.add("r2", "r0", 0x300)
    asm.strh("r1", "r2", 4)          # POWCNT1：主引擎开

    asm.add("r5", "r0", 0x400)      # 0x444 不能单指令编码
    asm.add("r5", "r5", 0x44)

    for idx, (op, params) in enumerate(cmd_stream()):
        cnt = len(params)
        word = ((op & 0xFF) << 16) | (cnt & 0xFFFF)
        asm.ldr_pc("r3", "w%d" % idx)
        asm.str("r3", "r5")
        for k, pv in enumerate(params):
            asm.ldr_pc("r3", "p%d_%d" % (idx, k))
            asm.str("r3", "r5")

    asm.lab("idle")
    asm.b("idle")

    asm.lab("power")
    asm.word(0x0203)

    for idx, (op, params) in enumerate(cmd_stream()):
        cnt = len(params)
        word = ((op & 0xFF) << 16) | (cnt & 0xFFFF)
        asm.lab("w%d" % idx)
        asm.word(word)
        for k, pv in enumerate(params):
            asm.lab("p%d_%d" % (idx, k))
            asm.word(pv & 0xFFFFFFFF)

    return asm.build()[0]


def build_rom():
    arm9 = arm9_program()
    arm9_offset = 0x8000
    arm7_offset = (arm9_offset + len(arm9) + 0x1FF) & ~0x1FF
    used = arm7_offset + len(IDLE)
    rom = bytearray(128 * 1024)
    title = b"Y NDS 3D"
    rom[:12] = title.ljust(12, b"\0")
    rom[12:18] = b"Y3DE00"
    struct.pack_into("<4I", rom, 0x20, arm9_offset, ARM9_RAM, ARM9_RAM, len(arm9))
    struct.pack_into("<4I", rom, 0x30, arm7_offset, ARM7_RAM, ARM7_RAM, len(IDLE))
    struct.pack_into("<2I", rom, 0x80, used, 0x200)
    struct.pack_into("<H", rom, 0x15C, crc16(rom[0xC0:0x15C]))
    struct.pack_into("<H", rom, 0x15E, crc16(rom[:0x15E]))
    rom[arm9_offset:arm9_offset + len(arm9)] = arm9
    rom[arm7_offset:used] = IDLE
    return bytes(rom)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("output", type=Path, nargs="?", default=REPO / "samples" / "nds-3d.nds")
    args = ap.parse_args()
    data = build_rom()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    # R1625: 同时落盘命令流 —— 与 ROM 内嵌的**同一份**数据
    #   序列化格式：word = (op<<16) | count，紧跟 count 个参数字
    #   count == 0 时，low16 本身就是参数
    if (os.environ.get("Y_NDS3D_QUAD") == "1" or os.environ.get("Y_NDS3D_STRIP") == "1"
            or os.environ.get("Y_NDS3D_MIX") == "1"
            or os.environ.get("Y_NDS3D_FAN") == "1"
            or os.environ.get("Y_NDS3D_SEG") == "1"
            or os.environ.get("Y_NDS3D_QUADSEG") == "1"):
        print("quad \u6a21\u5f0f\uff1a\u8df3\u8fc7 cmd.bin \u843d\u76d8\uff08\u907f\u514d\u8986\u76d6\u4e09\u89d2\u5f62\u547d\u4ee4\u6d41\uff09")
        print(f"{hashlib.sha256(data).hexdigest()}  {args.output}")
        return 0
    _stream = cmd_stream()
    _words = []
    for _op, _ps in _stream:
        if not _ps:
            _words.append((_op << 16) & 0xFFFFFFFF)
        else:
            _words.append(((_op << 16) | (len(_ps) & 0xFFFF)) & 0xFFFFFFFF)
            for _p in _ps:
                _words.append(_p & 0xFFFFFFFF)
    _cp = REPO / "samples" / "nds-3d-cmd.bin"
    with open(_cp, "wb") as _f:
        _f.write(struct.pack("<I", len(_words)))
        for _w in _words:
            _f.write(struct.pack("<I", _w))
    print("cmd words=%d -> %s" % (len(_words), _cp))
    print(f"{hashlib.sha256(data).hexdigest()}  {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
