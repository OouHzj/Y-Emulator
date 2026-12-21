# -*- coding: utf-8 -*-
"""R1179: 第四个样例 ROM —— 磁盘控制器由真实 Z80 程序驱动。

前面三个 ROM 覆盖视频与声音。这个覆盖 **WD2793（0x7C–0x7F 端口）**：
依次发 Restore / Step / Seek / ForceInterrupt，每条命令后把状态字节存进 RAM，
最后写一个标记。考卷再从 RAM 读回来 —— **证明客机程序真的碰到了磁盘寄存器**。
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-msx-disk.msx")


def cmd(a, op, dst):
    a.emit(0x3E, op)          # LD A,op
    a.emit(0xD3, 0x7C)        # OUT (0x7C),A
    a.emit(0xDB, 0x7C)        # IN A,(0x7C)
    a.emit(0x32, dst & 0xFF, (dst >> 8) & 0xFF)   # LD (dst),A


def build():
    code = bytearray()

    def emit(*bs):
        for b in bs:
            code.append(b & 0xFF)

    class _Sink(object):
        pass

    a = _Sink()
    a.emit = emit
    cmd(a, 0x00, 0xC000)      # Restore
    cmd(a, 0x20, 0xC001)      # Step
    cmd(a, 0x10, 0xC002)      # Seek
    cmd(a, 0xD0, 0xC003)      # Force Interrupt
    emit(0x3E, 0x2A)          # LD A,0x2A
    emit(0x32, 0x0F, 0xC0)    # LD (0xC00F),A   ← 标记
    emit(0x76)                # HALT
    return bytes(code)


def main():
    code = build()
    img = bytearray(b"\xFF" * 0x800)
    img[0:len(code)] = code
    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes, code=%d)" % (OUT, len(img), len(code)))


if __name__ == "__main__":
    main()
