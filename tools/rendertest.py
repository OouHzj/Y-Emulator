# -*- coding: utf-8 -*-
"""离线渲染验证：把 dump 出来的 VRAM/调色板按 BG2/BG3 text 模式画成 BMP"""
import struct, sys

def load(n): return open(n,'rb').read()

vram = load(sys.argv[1] if len(sys.argv)>1 else 'v20.bin')
pal  = load(sys.argv[2] if len(sys.argv)>2 else 'p20.bin')

def rgb15(c):
    r=(c&0x1F)<<3; g=((c>>5)&0x1F)<<3; b=((c>>10)&0x1F)<<3
    return (b,g,r)

def render_bg(vram, pal, screen_base, char_base, bpp4=True, size=256):
    W=size; H=size
    out=[[(0,0,0)]*W for _ in range(H)]
    tiles_1d = W//8
    for ty in range(H//8):
        for tx in range(W//8):
            e = struct.unpack_from('<H', vram, screen_base + (ty*tiles_1d+tx)*2)[0]
            idx = e & 0x3FF
            paln = (e>>12)&0xF
            hf = (e>>10)&1; vf=(e>>11)&1
            tsz = 32 if bpp4 else 64
            toff = char_base + idx*tsz
            if toff+tsz > len(vram): continue
            for y in range(8):
                for x in range(8):
                    if bpp4:
                        b = vram[toff + y*4 + x//2]
                        c = (b >> (4 if (x&1) else 0)) & 0xF
                    else:
                        c = vram[toff + y*8 + x]
                    if c==0: continue
                    pi = paln*16 + c
                    col = rgb15(struct.unpack_from('<H', pal, pi*2)[0])
                    xx = tx*8 + (7-x if hf else x)
                    yy = ty*8 + (7-y if vf else y)
                    out[yy][xx]=col
    return out

def write_bmp(fn, px, W, H):
    row=(W*3+3)//4*4
    hdr=b'BM'+struct.pack('<IHH',0,0,0)+struct.pack('<I',54)
    hdr+=struct.pack('<IiiHHIIiiII',40,W,H,1,24,0,row*H,0,0,0,0)
    data=bytearray()
    for y in range(H-1,-1,-1):
        r=bytearray()
        for x in range(W):
            b,g,rr=px[y][x]; r+=bytes([b,g,rr])
        r+=b'\0'*(row-W*3)
        data+=r
    open(fn,'wb').write(bytes(hdr)+bytes(data))

bg2 = render_bg(vram, pal, 0x2000, 0x00000)
bg3 = render_bg(vram, pal, 0x3000, 0x08000)
write_bmp('bg2.bmp', bg2, 256, 256)
write_bmp('bg3.bmp', bg3, 256, 256)
nz2=sum(1 for y in bg2 for p in y if p!=(0,0,0))
nz3=sum(1 for y in bg3 for p in y if p!=(0,0,0))
print('BG2 非背景像素', nz2, '/65536  BG3', nz3, '/65536')
print('已写出 bg2.bmp / bg3.bmp')
