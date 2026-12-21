#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mk_midpjar.py —— ★ 第 152 轮：不用 javac 造一个"能画一帧"的 MIDlet

产物：build/midp.jar
  META-INF/MANIFEST.MF     MIDlet-1: Demo, , MyMidlet
  MyMidlet.class           继承 javax/microedition/midlet/MIDlet
                           startApp(): Display.getDisplay(this).setCurrent(new MyCanvas())
  MyCanvas.class           继承 javax/microedition/lcdui/Canvas
                           paint(g): 填三个色块 + 一个边框

用法：
  python tools/mk_midpjar.py [输出路径]
"""
import os
import struct
import sys
import zipfile


def u1(v):
    return struct.pack(">B", v & 0xFF)


def u2(v):
    return struct.pack(">H", v & 0xFFFF)


def u4(v):
    return struct.pack(">I", v & 0xFFFFFFFF)


class Cp:
    def __init__(self):
        self.b = bytearray()
        self.n = 0
        self.u8 = {}

    def utf8(self, s):
        if s in self.u8:
            return self.u8[s]
        raw = s.encode("utf-8")
        self.n += 1
        self.u8[s] = self.n
        self.b += u1(1) + u2(len(raw)) + raw
        return self.n

    def cls(self, name):
        k = self.utf8(name)
        self.n += 1
        self.b += u1(7) + u2(k)
        return self.n

    def nt(self, name, desc):
        a = self.utf8(name)
        d = self.utf8(desc)
        self.n += 1
        self.b += u1(12) + u2(a) + u2(d)
        return self.n

    def mref(self, cls_name, name, desc):
        c = self.cls(cls_name)
        nt = self.nt(name, desc)
        self.n += 1
        self.b += u1(10) + u2(c) + u2(nt)
        return self.n

    def intc(self, v):
        self.n += 1
        self.b += u1(3) + u4(v)
        return self.n

    def str(self, s):
        k = self.utf8(s)
        self.n += 1
        self.b += u1(8) + u2(k)
        return self.n

    def fld(self, cls_idx, name, desc):
        nt = self.nt(name, desc)
        self.n += 1
        self.b += u1(9) + u2(cls_idx) + u2(nt)
        return self.n


def build_class(name, super_name, methods):
    cp = Cp()
    code_name = cp.utf8("Code")
    this_idx = cp.cls(name)
    super_idx = cp.cls(super_name)
    for m in methods:
        m["name_idx"] = cp.utf8(m["name"])
        m["desc_idx"] = cp.utf8(m["desc"])
    for m in methods:
        m["code"] = m["emit"](cp)

    out = bytearray()
    out += u4(0xCAFEBABE) + u2(0) + u2(52) + u2(cp.n + 1) + cp.b
    out += u2(0x0021) + u2(this_idx) + u2(super_idx)
    out += u2(0) + u2(0) + u2(len(methods))
    for m in methods:
        body = (u2(m["max_stack"]) + u2(m["max_locals"]) + u4(len(m["code"])) +
                m["code"] + u2(0) + u2(0))
        out += u2(0x0009) + u2(m["name_idx"]) + u2(m["desc_idx"])
        out += u2(1) + u2(code_name) + u4(len(body)) + body
    out += u2(0)
    return bytes(out)


def make_png(w, h, rows):
    """rows[y][x] = (r,g,b,a)；**每行用不同的滤波类型**，专门压测解码器的反滤波。"""
    import zlib

    def chunk(typ, body):
        return (u4(len(body)) + typ + body +
                struct.pack(">I", zlib.crc32(typ + body) & 0xFFFFFFFF))

    raw = bytearray()
    prev = bytes(w * 4)
    for y in range(h):
        line = bytearray()
        for (r, g, b, a) in rows[y]:
            line += bytes((r, g, b, a))
        ftype = y % 5
        out = bytearray()
        for x in range(w * 4):
            a = line[x - 4] if x >= 4 else 0
            b = prev[x]
            c = prev[x - 4] if x >= 4 else 0
            if ftype == 0:
                pred = 0
            elif ftype == 1:
                pred = a
            elif ftype == 2:
                pred = b
            elif ftype == 3:
                pred = (a + b) >> 1
            else:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pred = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
            out.append((line[x] - pred) & 0xFF)
        raw += bytes([ftype]) + out
        prev = bytes(line)

    ihdr = u4(w) + u4(h) + bytes([8, 6, 0, 0, 0])   # 8 位 RGBA
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) +
            chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main(argv):
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = argv[0] if argv else os.path.join(repo, "build", "midp.jar")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)

    CANVAS = "javax/microedition/lcdui/Canvas"
    GRAPHICS = "javax/microedition/lcdui/Graphics"
    DISPLAY = "javax/microedition/lcdui/Display"
    MIDLET = "javax/microedition/midlet/MIDlet"
    IMAGE = "javax/microedition/lcdui/Image"

    def ldci(v):
        # ldc 的立即数是 1 字节下标，调用方保证 < 256
        return bytes([0x12, v & 0xFF])

    # ---- MyCanvas ----
    def emit_canvas_init(cp):
        k = cp.mref(CANVAS, "<init>", "()V")
        return bytes([0x2A, 0xB7]) + u2(k) + bytes([0xB1])

    def emit_paint(cp):
        mColor = cp.mref(GRAPHICS, "setColor", "(I)V")
        mFill = cp.mref(GRAPHICS, "fillRect", "(IIII)V")
        mRect = cp.mref(GRAPHICS, "drawRect", "(IIII)V")
        mText = cp.mref(GRAPHICS, "drawString", "(Ljava/lang/String;II)V")
        cGreen = cp.intc(0x00C000)
        cRed = cp.intc(0xC00000)
        cBlue = cp.intc(0x0000C0)
        cBlack = cp.intc(0x000000)
        sText = cp.str("Y MIDP 153")
        c = bytearray()
        # g.setColor(green); g.fillRect(12, 12, 60, 40);
        c += bytes([0x2B]) + ldci(cGreen) + bytes([0xB6]) + u2(mColor)
        c += bytes([0x2B, 0x10, 0x0C, 0x10, 0x0C, 0x10, 0x3C, 0x10, 0x28, 0xB6]) + u2(mFill)
        # g.setColor(red); g.fillRect(90, 70, 60, 60);
        c += bytes([0x2B]) + ldci(cRed) + bytes([0xB6]) + u2(mColor)
        c += bytes([0x2B, 0x10, 0x5A, 0x10, 0x46, 0x10, 0x3C, 0x10, 0x3C, 0xB6]) + u2(mFill)
        # g.setColor(blue); g.drawRect(4, 4, 168, 200);
        c += bytes([0x2B]) + ldci(cBlue) + bytes([0xB6]) + u2(mColor)
        c += bytes([0x2B, 0x10, 0x04, 0x10, 0x04, 0x11, 0x00, 0xA8, 0x11, 0x00, 0xC8, 0xB6]) + u2(mRect)
        # g.setColor(black); g.drawString("Y MIDP 153", 12, 186);
        c += bytes([0x2B]) + ldci(cBlack) + bytes([0xB6]) + u2(mColor)
        c += bytes([0x2B]) + ldci(sText) + bytes([0x10, 0x0C, 0x11, 0x00, 0xBA, 0xB6]) + u2(mText)
        # ---- 第 154 轮：离屏 Image ----
        # Image img = Image.createImage(24,24); Graphics ig = img.getGraphics();
        mCreate = cp.mref(IMAGE, "createImage", "(II)Ljavax/microedition/lcdui/Image;")
        mGetG = cp.mref(IMAGE, "getGraphics", "()Ljavax/microedition/lcdui/Graphics;")
        mDrawImg = cp.mref(GRAPHICS, "drawImage",
                           "(Ljavax/microedition/lcdui/Image;III)V")
        cYellow = cp.intc(0xFFFF00)
        c += bytes([0x10, 0x18, 0x10, 0x18, 0xB8]) + u2(mCreate)   # [img]
        c += bytes([0x59, 0xB6]) + u2(mGetG)                       # [img, ig]
        c += bytes([0x4E])                                          # astore_3 = ig
        c += bytes([0x4D])                                          # astore_2 = img
        # ig.setColor(yellow); ig.fillRect(0,0,24,24)
        c += bytes([0x2D]) + ldci(cYellow) + bytes([0xB6]) + u2(mColor)
        c += bytes([0x2D, 0x03, 0x03, 0x10, 0x18, 0x10, 0x18, 0xB6]) + u2(mFill)
        # ig.setColor(black); ig.drawRect(0,0,24,24)
        c += bytes([0x2D]) + ldci(cBlack) + bytes([0xB6]) + u2(mColor)
        c += bytes([0x2D, 0x03, 0x03, 0x10, 0x18, 0x10, 0x18, 0xB6]) + u2(mRect)
        # g.drawImage(img, 140, 20, 20)   // 20 = LEFT|TOP；140 必须用 sipush（bipush 是带符号 8 位！）
        c += bytes([0x2B, 0x2C, 0x11, 0x00, 0x8C, 0x10, 0x14, 0x10, 0x14, 0xB6]) + u2(mDrawImg)
        # ---- 第 155 轮：从 JAR 里读 PNG 资源并贴图 ----
        # Image logo = Image.createImage("/logo.png"); g.drawImage(logo, 4, 60, 20);
        mCreateRes = cp.mref(IMAGE, "createImage", "(Ljava/lang/String;)Ljavax/microedition/lcdui/Image;")
        sLogo = cp.str("/logo.png")
        c += bytes([0x12]) + (bytes([sLogo & 0xFF]) if sLogo < 256 else b"") + bytes([0xB8]) + u2(mCreateRes)
        c += bytes([0x4D])                                   # astore_2 = logo（覆盖前面的 img）
        c += bytes([0x2B, 0x2C, 0x10, 0x04, 0x10, 0x3C, 0x10, 0x14, 0xB6]) + u2(mDrawImg)
        c += bytes([0xB1])
        return bytes(c)

    def emit_key(cp, text):
        mOut = cp.mref("java/io/PrintStream", "println", "(Ljava/lang/String;)V")
        sys_cls = cp.cls("java/lang/System")
        out_f = cp.fld(sys_cls, "out", "Ljava/io/PrintStream;")
        s = cp.str(text)
        return bytes([0xB2]) + u2(out_f) + ldci(s) + bytes([0xB6]) + u2(mOut) + bytes([0xB1])

    canvas = build_class("MyCanvas", CANVAS, [
        {"name": "<init>", "desc": "()V", "max_stack": 2, "max_locals": 1, "emit": emit_canvas_init},
        {"name": "paint", "desc": "(L%s;)V" % GRAPHICS, "max_stack": 6, "max_locals": 2,
         "emit": emit_paint},
        {"name": "keyPressed", "desc": "(I)V", "max_stack": 2, "max_locals": 2,
         "emit": lambda cp: emit_key(cp, "KEY PRESSED")},
        {"name": "keyReleased", "desc": "(I)V", "max_stack": 2, "max_locals": 2,
         "emit": lambda cp: emit_key(cp, "KEY RELEASED")},
    ])

    # ---- MyMidlet ----
    def emit_midlet_init(cp):
        k = cp.mref(MIDLET, "<init>", "()V")
        return bytes([0x2A, 0xB7]) + u2(k) + bytes([0xB1])

    def emit_start(cp):
        mDisplay = cp.mref(DISPLAY, "getDisplay",
                           "(L%s;)L%s;" % (MIDLET, DISPLAY))
        mSetCur = cp.mref(DISPLAY, "setCurrent", "(Ljavax/microedition/lcdui/Displayable;)V")
        canvas_cls = cp.cls("MyCanvas")
        mCanvasInit = cp.mref("MyCanvas", "<init>", "()V")
        c = bytearray()
        c += bytes([0x2A, 0xB8]) + u2(mDisplay)          # Display.getDisplay(this)
        c += bytes([0xBB]) + u2(canvas_cls) + bytes([0x59, 0xB7]) + u2(mCanvasInit)
        c += bytes([0xB6]) + u2(mSetCur)                  # display.setCurrent(new MyCanvas())
        c += bytes([0xB1])
        return bytes(c)

    def emit_void(cp):
        return bytes([0xB1])

    midlet = build_class("MyMidlet", MIDLET, [
        {"name": "<init>", "desc": "()V", "max_stack": 2, "max_locals": 1, "emit": emit_midlet_init},
        {"name": "startApp", "desc": "()V", "max_stack": 4, "max_locals": 2, "emit": emit_start},
        {"name": "pauseApp", "desc": "()V", "max_stack": 1, "max_locals": 1, "emit": emit_void},
        {"name": "destroyApp", "desc": "(Z)V", "max_stack": 1, "max_locals": 2, "emit": emit_void},
    ])

    manifest = ("Manifest-Version: 1.0\r\n"
                "Created-By: mk_midpjar.py\r\n"
                "MIDlet-1: Demo, , MyMidlet\r\n"
                "MIDlet-Name: Demo\r\n"
                "MIDlet-Vendor: dsh\r\n"
                "MIDlet-Version: 1.0\r\n"
                "MicroEdition-Profile: MIDP-2.0\r\n"
                "MicroEdition-Configuration: CLDC-1.1\r\n"
                "\r\n").encode("utf-8")

    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("META-INF/MANIFEST.MF", manifest)
        z.writestr("MyMidlet.class", midlet)
        z.writestr("MyCanvas.class", canvas)
        # 16x16 的 4 色棋盘 PNG（每行用不同滤波，解压/反滤波都要走一遍）
        rows = []
        for y in range(16):
            row = []
            for x in range(16):
                c = ((x // 4) + (y // 4)) % 3
                row.append([(255, 128, 0, 255), (0, 128, 255, 255), (40, 200, 40, 255)][c])
            rows.append(row)
        z.writestr("logo.png", make_png(16, 16, rows))

    print("已生成 %s（%d 字节）" % (out, os.path.getsize(out)))
    print("  MyMidlet.startApp -> Display.getDisplay(this).setCurrent(new MyCanvas())")
    print("  MyCanvas.paint    -> 两个色块 + 一个边框")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
