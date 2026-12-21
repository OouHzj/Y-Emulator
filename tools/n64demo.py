#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""n64demo.py —— ★ 第 160 轮：生成 N64 自显示演示 ROM（MIPS 机器码，不依赖汇编器）

ROM 里就是一段裸 MIPS：把显示列表写进 RDRAM 0x100，然后写 DPC_START/DPC_END 提交。
显示列表用的命令（见 r160 报告的"口径"一节）：
  0xFF SET_COLOR_IMAGE   设颜色缓冲地址
  0xF7 SET_FILL_COLOR    设填充色（RGBA5551）
  0xF6 FILL_RECT         填充矩形
  0xD1 TRI               平坦三角形（**本项目自定义**，真 RDP 三角形下轮再接）

用法： python tools/n64demo.py [输出路径]
"""
import os
import struct
import sys


def I(op, rs, rt, imm):
    return ((op & 0x3F) << 26) | ((rs & 0x1F) << 21) | ((rt & 0x1F) << 16) | (imm & 0xFFFF)


def run(rom_words, dl_words, start, reg_base, reg_tmp):
    """生成：把 dl_words 写进 (reg_base + start) 的 MIPS 代码"""
    out = []
    t0, t2 = 8, 10
    out.append(I(0x0F, 0, t0, (reg_base >> 16) & 0xFFFF))      # lui t0, hi
    out.append(I(0x0D, t0, t0, reg_base & 0xFFFF))             # ori t0, lo
    out.append(I(0x09, t0, t0, start))                         # addiu t0, start
    for i, w in enumerate(dl_words):
        out.append(I(0x0F, 0, t2, (w >> 16) & 0xFFFF))         # lui t2, hi(w)
        out.append(I(0x0D, t2, t2, w & 0xFFFF))                # ori t2, lo(w)
        out.append(I(0x2B, t0, t2, i * 4))                     # sw t2, i*4(t0)
    # 提交：DPC_START = start, DPC_END = start + len*4
    out.append(I(0x0F, 0, t2, 0xA410))                         # lui t2, 0xA410
    out.append(I(0x09, 0, t0, start))                          # addiu t0, zero, start
    out.append(I(0x2B, t2, t0, 0x0))                           # sw t0, 0(t2)   START
    out.append(I(0x09, t0, t0, len(dl_words) * 4))             # addiu t0, len*4
    out.append(I(0x2B, t2, t0, 0x4))                           # sw t0, 4(t2)   END
    # 死循环：beq zero,zero,-1 ; nop
    out.append(I(0x04, 0, 0, -1))
    out.append(I(0x00, 0, 0, 0))
    return out


def main(argv):
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = argv[0] if argv else os.path.join(repo, "gba", "hmds-n64demo.n64")

    # RGBA5551 颜色
    C_BG = (0 << 11) | (0 << 6) | 31          # 深蓝
    C_GREEN = (0 << 11) | (31 << 6) | 0       # 绿
    C_RED = (31 << 11) | (0 << 6) | 0         # 红
    C_YELLOW = (31 << 11) | (31 << 6) | 0     # 黄

    def set_fill(c):
        return [0xF7000000, (c & 0xFFFF) << 16]

    def fill_rect(x0, y0, x1, y1):
        return [0xF6000000 | ((x1 & 0x3FF) << 14) | ((y1 & 0xFFF) << 2),
                ((x0 & 0x3FF) << 14) | ((y0 & 0xFFF) << 2)]

    dl = []
    dl += [0xFF000000, 0x00200000]             # SET_COLOR_IMAGE -> RDRAM 0x200000
    dl += set_fill(C_BG)
    dl += fill_rect(0, 0, 319, 239)            # 整屏底色
    dl += set_fill(C_GREEN)
    dl += fill_rect(40, 40, 120, 100)
    dl += set_fill(C_RED)
    dl += fill_rect(150, 60, 280, 180)
    # 自定义三角形：顶点 (160,20) (20,200) (300,200)，黄色
    dl += [0xD1000000,
           (160 << 16) | 20,
           (20 << 16) | 200,
           (300 << 16) | 200,
           C_YELLOW]

    code = run([], dl, 0x100, 0xA0000000, 0)

    # ROM 头 0x40 字节（0x20 起是标题），代码从 0x40 开始，整体会被搬到 RDRAM 0x1000
    hdr = bytearray(0x40)
    title = b"HMD N64 DEMO - SELF DISPLAY"
    hdr[0x20:0x20 + len(title)] = title
    body = b"".join(struct.pack(">I", w) for w in code)
    data = bytes(hdr) + body
    data += b"\x00" * ((0x1000 - len(data)) if len(data) < 0x1000 else 0)
    # 注意：N64Core::LoadROM 会把整个文件搬到 RDRAM 0x1000 并把 PC 设到 0x80001000，
    # 所以我们把代码放在文件开头之后即可（头部 0x40 会被当成指令，因此这里改用 0 头部 + 偏移）。
    # 为了让第 1 条指令就正确，把代码前置：
    data = body + b"\x00" * (0x1000 - len(body))

    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(data)
    print("已生成 %s（%d 字节，%d 条显示列表命令字）" % (out_path, len(data), len(dl)))
    print("  代码 %d 条指令，显示列表 %d 字 @ RDRAM 0x100" % (len(code), len(dl)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
