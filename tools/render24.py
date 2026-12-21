#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 24 轮：按真实寄存器值离线合成 NDS 主屏（256x192）。

用法: python tools/render24.py <vram.bin> <pal.bin> <io9.bin 或--> [out.png] [--bg0..3] [--obj]
  vram.bin : --dumpmem 0 06000000 80000 的结果（ARM9 的 0x06000000 窗口视图）
  pal.bin  : --dumpmem 0 05000000 800  的结果
  io9.bin  : --dumpmem 0 04000000 60   的结果（含 DISPCNT/BGxCNT）
不带 --bgN 时输出全部 4 层按优先级合成后的整屏。
"""
import struct, sys, zlib


def load(path, n=None):
    d = open(path, 'rb').read()
    return d[:n] if n else d


def pal16(pal, idx):
    v = struct.unpack_from('<H', pal, idx * 2)[0]
    r, g, b = v & 31, (v >> 5) & 31, (v >> 10) & 31
    return (r * 255 // 31, g * 255 // 31, b * 255 // 31)


def render_text(vram, pal, cnt, W, H, xoff=0, yoff=0):
    """文本 BG（16/256 色）。返回 (W,H) 的像素列表，透明处为 None。"""
    prio = cnt & 3
    cb = ((cnt >> 2) & 0xF) * 0x4000
    sb = ((cnt >> 8) & 0x1F) * 0x800
    depth256 = (cnt >> 7) & 1
    size = (cnt >> 14) & 3
    mw = 256 << (size & 1)          # 256 / 512
    mh = 256 << (size >> 1)
    out = []
    for y in range(H):
        row = []
        ty, fy = (y + yoff) & (mh - 1), (y + yoff) & 7
        for x in range(W):
            tx, fx = (x + xoff) & (mw - 1), (x + xoff) & 7
            e = struct.unpack_from('<H', vram, sb + ((ty // 8) * (mw // 8) + tx // 8) * 2)[0]
            tn = e & 0x3FF
            if e & 0x400: fx = 7 - fx
            if e & 0x800: fy = 7 - fy
            if depth256:
                a = cb + tn * 64 + fy * 8 + fx
                idx = vram[a]
            else:
                a = cb + tn * 32 + fy * 4 + fx // 2
                by = vram[a]
                idx = (by & 0xF) if (fx & 1) == 0 else (by >> 4)
                if idx:
                    idx += ((e >> 12) & 0xF) * 16
            row.append(pal16(pal, idx) if idx else None)
        out.append(row)
    return out, prio


def write_png(path, W, H, pixels):
    raw = b''.join(b'\x00' + b''.join(bytes(p) for p in row) for row in pixels)

    def chunk(tag, data):
        return (struct.pack('>I', len(data)) + tag + data +
                struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = (b'\x89PNG\r\n\x1a\n' +
           chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) +
           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
    open(path, 'wb').write(png)


def main():
    vram, pal = load(sys.argv[1]), load(sys.argv[2])
    io = load(sys.argv[3])
    out = 'screen24.png'
    want = [False] * 4
    obj = False
    for a in sys.argv[4:]:
        if a.endswith('.png'):
            out = a
        elif a == '--obj':
            obj = True
        elif a.startswith('--bg'):
            want[int(a[4])] = True
    allbg = not any(want)
    W, H = 256, 192
    dispcnt = struct.unpack_from('<H', io, 0)[0] if len(io) >= 2 else 0x1F00
    print('DISPCNT=0x%04X  forced_blank=%d' % (dispcnt, (dispcnt >> 7) & 1))
    cx = [struct.unpack_from('<H', io, 8 + i * 2)[0] for i in range(4)] if len(io) >= 16 else [0] * 4
    hofs = [struct.unpack_from('<H', io, 0x10 + i * 4)[0] for i in range(4)] if len(io) >= 0x20 else [0] * 4
    vofs = [struct.unpack_from('<H', io, 0x12 + i * 4)[0] for i in range(4)] if len(io) >= 0x20 else [0] * 4
    layers = []
    for b in range(4):
        if not ((dispcnt >> (8 + b)) & 1):
            continue
        print('BG%dCNT=0x%04X prio=%d char=0x%X screen=0x%X %s size=%d  scroll=(%d,%d)'
              % (b, cx[b], cx[b] & 3, ((cx[b] >> 2) & 0xF) * 0x4000, ((cx[b] >> 8) & 0x1F) * 0x800,
                 '256色' if (cx[b] >> 7) & 1 else '16色', (cx[b] >> 14) & 3, hofs[b], vofs[b]))
        px, prio = render_text(vram, pal, cx[b], W, H, hofs[b], vofs[b])
        layers.append((prio, b, px))
    bg = (0, 0, 0)
    screen = [[bg for _ in range(W)] for _ in range(H)]
    shown = 0
    # ★ 第 25 轮修正：NDS 优先级语义是「prio 数字小 = 在上」。原实现用 sorted(layers)
    #   让 prio0 先画、后被 prio1/2/3 覆盖，等于把最低优先层放到了最上，合成结果是错的
    #   （曾据此得出"静态蓝白竖条纹"的错误结论）。正确做法：按 prio 降序画（低优先先画）。
    #   注意：单层导出（--bgN）不受影响。
    for prio, b, px in sorted(layers, key=lambda t: -t[0]):
        if allbg or want[b]:
            for y in range(H):
                for x in range(W):
                    if px[y][x]:
                        screen[y][x] = px[y][x]
            shown += 1
    if not shown:
        print('没有可显示层（检查 DISPCNT 的 BG 使能位）')
    write_png(out, W, H, screen)
    print('已写出', out, '%dx%d' % (W, H))


if __name__ == '__main__':
    main()
