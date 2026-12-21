#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mkjvmtestjar.py —— ★ R580：zip-exam 真 JAR 夹具生成器（复现 R147 手工制品）。

gba/hmds-test.jar（2 条目）：
  META-INF/MANIFEST.MF  STORE    （41 字节）
  T.class               DEFLATE  （源 128 字节 0-15 循环 ×8）
Z19-Z25 检查：打开/两条目/找 T.class/DEFLATE/解压 128/内容一致。
★ R580 教训：夹具原放 %TEMP%\test.jar（系统清理即丢、全量回归静默降级）——
  现入库 gba/（考卷优先读 gba/hmds-test.jar）。
"""
import struct, zlib, sys

def build():
    manifest = (b"Manifest-Version: 1.0\r\nCreated-By: hm")[:41]
    src = (b"Hello from JAR! ") * 8                     # 128 字节——Z25 检查前 16 字节与此串一致
    co = zlib.compressobj(9, zlib.DEFLATED, -15)      # raw deflate（zip 口径）
    tdef = co.compress(src) + co.flush()

    out = bytearray()
    central = bytearray()
    def put(name, data, cdata, method):
        loff = len(out)
        crc = zlib.crc32(data) & 0xFFFFFFFF
        out.extend(struct.pack('<IHHHHHIIIHH',   # 本地头：sig/ver/flag/method/time/date/crc/csz/usz/nlen/elen（11 字段）
                               0x04034B50, 20, 0, method, 0, 0,
                               crc, len(cdata), len(data), len(name), 0))
        out.extend(name); out.extend(cdata)
        central.extend(struct.pack('<IHHHHHHIIIHHHHHII',
                                   0x02014B50, 20, 20, 0, method, 0, 0,
                                   crc, len(cdata), len(data), len(name),
                                   0, 0, 0, 0, 0, loff))
        central.extend(name)
    put(b"META-INF/MANIFEST.MF", manifest, manifest, 0)
    put(b"T.class", src, tdef, 8)
    cdoff = len(out)
    out.extend(central)
    out.extend(struct.pack('<IHHHHIIH', 0x06054B50, 0, 0, 2, 2, len(central), cdoff, 0))
    return bytes(out)

def main():
    blob = build()
    out = sys.argv[1] if len(sys.argv) > 1 else 'gba/hmds-test.jar'
    with open(out, 'wb') as f:
        f.write(blob)
    print('%s：%d 字节' % (out, len(blob)))
    return 0

if __name__ == '__main__':
    sys.exit(main())
