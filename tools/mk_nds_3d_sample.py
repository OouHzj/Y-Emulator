# -*- coding: utf-8 -*-
"""R1584: 3D 样例改为「由 GE 命令流生成」——生成器写命令流，Python 侧解析命令流后渲染。

这样样例与考卷走同一条路径（命令流 -> 顶点 -> 三角形），不再直接调 draw_tri。
"""
import os
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
W, H = 256, 192

GE_MTX_MODE = 0x10
GE_COLOR = 0x20
GE_VTX_16 = 0x23
GE_BEGIN_VTXS = 0x40
GE_END_VTXS = 0x41


def packed(opcode, count):
    return ((opcode & 0xFF) << 16) | (count & 0xFFFF)


def build_cmd_stream():
    """构造 GE 命令流（32 位字列表）。"""
    words = []
    # 三角形 A（远，绿）
    words.append(packed(GE_COLOR, 1)); words.append(0x03E0)
    words.append(packed(GE_BEGIN_VTXS, 1)); words.append(0)
    for x, y in ((-40000, -40000), (40000, -40000), (-40000, 40000)):
        words.append(packed(GE_VTX_16, 2)); words.append(x & 0xFFFFFFFF); words.append(y & 0xFFFFFFFF)
    words.append(packed(GE_END_VTXS, 0))
    # 三角形 B（近，红）
    words.append(packed(GE_COLOR, 1)); words.append(0x001F)
    words.append(packed(GE_BEGIN_VTXS, 1)); words.append(0)
    for x, y in ((0, -30000), (60000, 0), (0, 30000)):
        words.append(packed(GE_VTX_16, 2)); words.append(x & 0xFFFFFFFF); words.append(y & 0xFFFFFFFF)
    words.append(packed(GE_END_VTXS, 0))
    return words


# ---- 与 C++ 完全一致的渲染（从 nds_3d.h 复刻）----

def edge64(ax, ay, bx, by, px, py):
    return (bx - ax) * (py - ay) - (by - ay) * (px - ax)


def to_screen(clip, sw, sh):
    x, y, z, w = clip
    if w <= 0:
        return None
    invw = (65536 * 65536) // w
    ndcx = (x * invw) >> 16
    ndcy = (y * invw) >> 16
    sx = ((ndcx + 65536) * sw * 65536) // (2 * 65536)
    sy = ((65536 - ndcy) * sh * 65536) // (2 * 65536)
    return sx, sy


def draw_tri(clip, zvals, sw, sh, cb, zb, color):
    scr = []
    for i in range(3):
        s = to_screen(clip[i], sw, sh)
        if s is None:
            return 0
        scr.append(s)
    sx = [p[0] for p in scr]
    sy = [p[1] for p in scr]
    x0 = max(0, (min(sx) + 65535) >> 16)
    x1 = min(sw, (max(sx) + 65535) >> 16)
    y0 = max(0, (min(sy) + 65535) >> 16)
    y1 = min(sh, (max(sy) + 65535) >> 16)
    area = edge64(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2])
    if area == 0:
        return 0
    n = 0
    for py in range(y0, y1):
        for px in range(x0, x1):
            cx = px * 65536 + 32768
            cy = py * 65536 + 32768
            e0 = edge64(sx[1], sy[1], sx[2], sy[2], cx, cy)
            e1 = edge64(sx[2], sy[2], sx[0], sy[0], cx, cy)
            e2 = edge64(sx[0], sy[0], sx[1], sy[1], cx, cy)
            ar = area
            if ar < 0:
                e0, e1, e2, ar = -e0, -e1, -e2, -ar
            if e0 < 0 or e1 < 0 or e2 < 0:
                continue
            z = (e0 * zvals[0] + e1 * zvals[1] + e2 * zvals[2]) // ar
            idx = py * sw + px
            if z < zb[idx]:
                zb[idx] = z
                cb[idx] = color
                n += 1
    return n


def run_stream(words, depth):
    """解析命令流并渲染；返回 (像素缓冲, 三角形数)。"""
    cb = [0] * (W * H)
    zb = [1 << 30] * (W * H)
    color = 0x7C00
    verts = []
    tris = 0
    i = 0
    while i < len(words):
        w = words[i]
        op = (w >> 16) & 0xFF
        cnt = w & 0xFFFF
        i += 1
        if cnt == 0:
            # 即时命令：参数就在低 16 位（与 C++ 一致）
            params = [w & 0xFFFF]
        else:
            params = words[i:i + cnt]
            i += cnt
        if op == GE_COLOR:
            color = params[0] & 0x7FFF
        elif op == GE_BEGIN_VTXS:
            verts = []
        elif op == GE_VTX_16 and len(params) == 2:
            x = params[0] if params[0] < 0x80000000 else params[0] - 0x100000000
            y = params[1] if params[1] < 0x80000000 else params[1] - 0x100000000
            verts.append((x, y))
        elif op == GE_END_VTXS:
            k = 0
            while k + 3 <= len(verts):
                clip = [[verts[k + t][0], verts[k + t][1], 0, 65536] for t in range(3)]
                n = draw_tri(clip, [depth] * 3, W, H, cb, zb, color)
                if n > 0:
                    tris += 1
                k += 3
            verts = []
    return cb, tris


def main():
    words = build_cmd_stream()
    outdir = os.path.join(REPO, "samples")
    os.makedirs(outdir, exist_ok=True)

    # 命令流落盘（可复现的输入）
    cmdpath = os.path.join(outdir, "nds-3d-cmd.bin")
    with open(cmdpath, "wb") as f:
        f.write(struct.pack("<I", len(words)))
        for w in words:
            f.write(struct.pack("<I", w & 0xFFFFFFFF))

    # 先远后近：用同一命令流渲染两遍，第二遍深度更近
    cb1, t1 = run_stream(words, 50000)   # 两三角形都远
    cb2, t2 = run_stream(words, 10000)   # 都近 —— 用于验证深度覆盖
    # 最终帧：A 远、B 近
    cb = [0] * (W * H)
    zb = [1 << 30] * (W * H)
    color = 0x7C00
    verts = []
    tris = 0
    i = 0
    triIndex = 0
    while i < len(words):
        w = words[i]
        op = (w >> 16) & 0xFF
        cnt = w & 0xFFFF
        i += 1
        if cnt == 0:
            # 即时命令：参数就在低 16 位（与 C++ 一致）
            params = [w & 0xFFFF]
        else:
            params = words[i:i + cnt]
            i += cnt
        if op == GE_COLOR:
            color = params[0] & 0x7FFF
        elif op == GE_BEGIN_VTXS:
            verts = []
        elif op == GE_VTX_16 and len(params) == 2:
            x = params[0] if params[0] < 0x80000000 else params[0] - 0x100000000
            y = params[1] if params[1] < 0x80000000 else params[1] - 0x100000000
            verts.append((x, y))
        elif op == GE_END_VTXS:
            k = 0
            while k + 3 <= len(verts):
                clip = [[verts[k + t][0], verts[k + t][1], 0, 65536] for t in range(3)]
                d = 50000 if triIndex == 0 else 10000
                n = draw_tri(clip, [d] * 3, W, H, cb, zb, color)
                if n > 0:
                    tris += 1
                triIndex += 1
                k += 3
            verts = []
    path = os.path.join(outdir, "nds-3d-frame.bin")
    with open(path, "wb") as f:
        f.write(struct.pack("<II", W, H))
        f.write(struct.pack("<%dH" % (W * H), *cb))
    nz = sum(1 for v in cb if v)
    print("cmd words=%d -> %s" % (len(words), cmdpath))
    print("frame tris=%d nonzero=%d -> %s" % (tris, nz, path))
    return 0


if __name__ == "__main__":
    sys.exit(main())
