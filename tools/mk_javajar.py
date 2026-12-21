#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mk_javajar.py —— ★ 第 150 轮：不用 javac 也能造一个"真的多类 JAR"

为什么需要它：类加载器写好之后，需要**端到端**证明"打开 JAR → 取两个 class →
按名字跨类调用 → 拿到返回值"。本机没有 JDK，所以这里按 class 文件格式逐字节拼出
两个类（Helper / App），再用 zipfile 打成一个 DEFLATE 压缩的 JAR。

产物：build/javademo.jar
  META-INF/MANIFEST.MF      Main-Class: App
  Helper.class              static int twice(int a) { return a * 2; }
  App.class                 static int main() { return Helper.twice(21); }

用法：
  python tools/mk_javajar.py           # 默认写到 build/javademo.jar
  python tools/mk_javajar.py out.jar   # 指定路径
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
    """极简常量池：按调用顺序追加，返回的下标就是真实下标。"""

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

    def fld(self, cls_idx, name, desc):
        nt = self.nt(name, desc)
        self.n += 1
        self.b += u1(9) + u2(cls_idx) + u2(nt)
        return self.n

    def str(self, s):
        k = self.utf8(s)
        self.n += 1
        self.b += u1(8) + u2(k)
        return self.n


def build_class(name, super_name, methods):
    """methods: [{'name','desc','max_stack','max_locals','emit': fn(cp)->bytes}]"""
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
    out += u2(0)              # 接口
    out += u2(0)              # 字段
    out += u2(len(methods))
    for m in methods:
        body = (u2(m["max_stack"]) + u2(m["max_locals"]) + u4(len(m["code"])) +
                m["code"] + u2(0) + u2(0))
        out += u2(0x0009) + u2(m["name_idx"]) + u2(m["desc_idx"])
        out += u2(1) + u2(code_name) + u4(len(body)) + body
    out += u2(0)              # 类属性
    return bytes(out)


def main(argv):
    repo = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = argv[0] if argv else os.path.join(repo, "build", "javademo.jar")
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)

    # static int twice(int a) { return a * 2; }
    helper = build_class("Helper", "java/lang/Object", [
        {"name": "twice", "desc": "(I)I", "max_stack": 1, "max_locals": 1,
         "emit": lambda cp: bytes([0x1A, 0x05, 0x68, 0xAC])},   # iload_0 iconst_2 imul ireturn
    ])

    # static int main() { return Helper.twice(21); }
    def emit_main(cp):
        k = cp.mref("Helper", "twice", "(I)I")
        return bytes([0x10, 0x15, 0xB8]) + u2(k) + bytes([0xAC])   # bipush 21 / invokestatic

    app = build_class("App", "java/lang/Object", [
        {"name": "main", "desc": "()I", "max_stack": 2, "max_locals": 1, "emit": emit_main},
    ])

    # static int main() { System.out.println("Hello from jar"); return 0; }
    def emit_hello(cp):
        sys_cls = cp.cls("java/lang/System")
        ps_cls = cp.cls("java/io/PrintStream")
        out_f = cp.fld(sys_cls, "out", "Ljava/io/PrintStream;")
        prn = cp.mref("java/io/PrintStream", "println", "(Ljava/lang/String;)V")
        k = cp.str("Hello from jar")
        return (bytes([0xB2]) + u2(out_f) + bytes([0x12]) + u1(k) +
                bytes([0xB6]) + u2(prn) + bytes([0x03, 0xAC]))

    hello = build_class("Hello", "java/lang/Object", [
        {"name": "main", "desc": "()I", "max_stack": 2, "max_locals": 1, "emit": emit_hello},
    ])

    manifest = ("Manifest-Version: 1.0\r\n"
                "Created-By: mk_javajar.py\r\n"
                "Main-Class: App\r\n"
                "\r\n").encode("utf-8")

    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("META-INF/MANIFEST.MF", manifest)
        z.writestr("Helper.class", helper)
        z.writestr("App.class", app)
        z.writestr("Hello.class", hello)

    print("已生成 %s（%d 字节）" % (out, os.path.getsize(out)))
    print("  App.main   -> Helper.twice(21) = 42")
    print("  Hello.main -> System.out.println(\"Hello from jar\")")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
