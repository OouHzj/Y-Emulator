#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把 4bpp tile 数据按不同 stride 摊成图集，用于判定 1D boundary 的真值。
用法: python tools/r43_tilesheet.py <vram.bin> <base_off> <tile_lo> <tile_hi> <stride> <out.png>
"""
import sys, zlib, struct

def png_gray(px, w, h, path):
    raw = b''.join(b'\x00' + bytes(r) for r in px)
    def chunk(t, d):
        c = t + d
        return struct.pack('>I', len(d)) + c + struct.pack('>I', zlib.crc32(c) & 0xffffffff)
    hdr = struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)
    open(path,'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', hdr) + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))

def main():
    vram = open(sys.argv[1],'rb').read()
    base = int(sys.argv[2],0); lo = int(sys.argv[3]); hi = int(sys.argv[4]); stride = int(sys.argv[5])
    out = sys.argv[6]
    n = hi - lo
    cols = 16
    rows = (n + cols - 1)//cols
    W, H = cols*8, rows*8
    px = [[0]*W for _ in range(H)]
    for k in range(n):
        tn = lo + k
        off = base + tn*stride
        cx = (k % cols)*8; cy = (k//cols)*8
        for y in range(8):
            for x in range(8):
                a = off + y*4 + (x>>1)
                if a >= len(vram):
                    v = 0
                else:
                    b = vram[a]
                    v = (b>>4) if (x&1) else (b&0xF)
                px[cy+y][cx+x] = v*17
    png_gray(px, W, H, out)
    print("wrote", out, W, H)

main()
