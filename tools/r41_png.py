#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""极简 PNG 写出（无第三方依赖）。供 r41 渲染图集/裁剪用。
用法: python tools/r41_png.py
（作为库使用：from r41_png import write_png）
"""
import zlib, struct

def write_png(path, W, H, pix):
    """pix: list of (r,g,b) 长度 W*H，行序自顶向下。"""
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        for x in range(W):
            r, g, b = pix[y * W + x]
            raw += bytes((r & 0xFF, g & 0xFF, b & 0xFF))
    def chunk(tag, data):
        c = struct.pack('>I', len(data)) + tag + data
        return c + struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF)
    sig = b'\x89PNG\r\n\x1a\n'
    ihdr = struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)
    out = sig + chunk(b'IHDR', ihdr) + chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b'')
    open(path, 'wb').write(out)
