#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""dosdemo.py —— ★ 第 161 轮：生成 DOS 演示 .COM（8086 机器码，不依赖汇编器）

程序：
  1) INT 10h AH=00 设 80×25 文本模式
  2) INT 21h AH=09 打印两行（'$' 结尾）
  3) 循环 12 次，用 INT 21h AH=02 打 '#'
  4) 换行 + 打印 DONE，INT 21h AH=4C 退出

用法： python tools/dosdemo.py [输出路径]
"""
import os
import sys


class Asm:
    def __init__(self):
        self.code = bytearray()
        self.data = bytearray()
        self.data_base = 0
        self.fixups = []          # (code 中 imm16 位置, data 内偏移)

    def db(self, *bs):
        self.code += bytes(bs)

    def msg(self, text):
        """把字符串放进数据区，返回一个"待回填的 imm16 位置"记录"""
        pos = len(self.code) + 1          # 指令里 imm16 的位置（紧跟 opcode 之后）
        self.code += bytes([0xBA, 0x00, 0x00])   # mov dx, imm16
        self.fixups.append((pos, len(self.data)))
        self.data += text
        return pos

    def finish(self):
        # 数据紧跟代码
        out = bytearray(self.code)
        base = len(out)
        out += self.data
        # ★ .COM 被装载到偏移 0x100，所以数据地址 = 0x100 + 文件内偏移
        for pos, doff in self.fixups:
            v = 0x100 + base + doff
            out[pos] = v & 0xFF
            out[pos + 1] = (v >> 8) & 0xFF
        return bytes(out)


def main(argv):
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_path = argv[0] if argv else os.path.join(repo, "gba", "hmds-dosdemo.com")

    a = Asm()
    # --- 设文本模式 80x25 ---
    a.db(0xB4, 0x00)                 # mov ah, 0
    a.db(0xB0, 0x03)                 # mov al, 3
    a.db(0xCD, 0x10)                 # int 10h

    # --- 打印串（AH=09，DS:DX）---
    a.db(0xB4, 0x09)                 # mov ah, 9
    a.msg(b"Y DOS DEMO - 8086 CORE\r\n$")
    a.db(0xCD, 0x21)

    a.db(0xB4, 0x09)
    a.msg(b"80x25 TEXT MODE OK\r\n$")
    a.db(0xCD, 0x21)

    # --- 循环 12 次打 '#' ---
    a.db(0xB9, 0x0C, 0x00)           # mov cx, 12
    loop_body = len(a.code)
    a.db(0xB4, 0x02)                 # mov ah, 2
    a.db(0xB2, ord('#'))             # mov dl, '#'
    a.db(0xCD, 0x21)                 # int 21h
    a.db(0x49)                       # dec cx
    a.db(0x89, 0xC8)                 # mov ax, cx
    a.db(0x3D, 0x00, 0x00)           # cmp ax, 0
    jnz_at = len(a.code) + 1
    a.db(0x75, 0x00)                 # jnz loop_body（偏移回填）
    a.code[jnz_at] = (loop_body - (jnz_at + 1)) & 0xFF

    # --- 换行 + DONE ---
    a.db(0xB4, 0x09)
    a.msg(b"\r\nDONE.\r\n$")
    a.db(0xCD, 0x21)

    # --- 退出 ---
    a.db(0xB4, 0x4C)                 # mov ah, 4Ch
    a.db(0xCD, 0x21)                 # int 21h

    image = a.finish()
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(image)
    print("已生成 %s（%d 字节）" % (out_path, len(image)))
    print("  设文本模式 -> 两行文字 -> 12 个 '#' -> DONE -> 退出")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
