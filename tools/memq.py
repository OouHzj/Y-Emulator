#!/usr/bin/env python3
# 小工具：内存镜像检索
#   python tools/memq.py dump <文件> <基址hex> <起始hex> <结束hex>   # 逐 dword 转储
#   python tools/memq.py scan <文件> <基址hex> <值hex> [值hex ...]   # 按小端 dword 字面量搜索
import sys, struct

def main():
    mode = sys.argv[1]
    with open(sys.argv[2], 'rb') as f:
        data = f.read()
    base = int(sys.argv[3], 16)
    if mode == 'dump':
        s, e = int(sys.argv[4], 16), int(sys.argv[5], 16)
        for o in range(s, e, 4):
            v = struct.unpack_from('<I', data, o)[0]
            print(f"{base+o:08X}: {v:08X}")
    elif mode == 'scan':
        for xs in sys.argv[4:]:
            v = int(xs, 16)
            p = struct.pack('<I', v)
            hits, start = [], 0
            while True:
                i = data.find(p, start)
                if i < 0:
                    break
                hits.append(base + i)
                start = i + 1
                if len(hits) >= 60:
                    break
            print(f"{v:08X}: {len(hits)}{'(截断)' if len(hits) >= 60 else ''} -> " +
                  (", ".join(f"{h:08X}" for h in hits) if hits else "(无)"))
    elif mode == 'findbytes':
        p = bytes.fromhex(sys.argv[4])
        hits, start = [], 0
        while True:
            i = data.find(p, start)
            if i < 0:
                break
            hits.append(base + i)
            start = i + 1
            if len(hits) >= 40:
                break
        print(f"字节串 {sys.argv[4]}: {len(hits)} -> " + (", ".join(f"{h:08X}" for h in hits) if hits else "(无)"))
    elif mode == 'callers':
        # 扫描 ARM BL(0xEB) 与 Thumb BL(F000 F8xx) 指令，列出目标命中的调用点
        targets = set(int(x, 16) for x in sys.argv[4:])
        found = {}
        for o in range(0, len(data) - 4, 4):
            op = struct.unpack_from('<I', data, o)[0]
            pc = base + o + 8
            if (op & 0xFF000000) == 0xEB000000:
                imm = op & 0xFFFFFF
                if imm & 0x800000: imm -= 0x1000000
                t = (pc + (imm << 2)) & 0xFFFFFFFF
                if t in targets: found.setdefault(t, []).append(base + o)
        for o in range(0, len(data) - 4, 2):
            h1 = struct.unpack_from('<H', data, o)[0]
            if (h1 & 0xF800) != 0xF000: continue
            h2 = struct.unpack_from('<H', data, o + 2)[0]
            if (h2 & 0xF800) != 0xF800: continue
            imm = ((h1 & 0x7FF) << 11) | (h2 & 0x7FF)
            if imm & 0x400000: imm -= 0x800000
            t = (base + o + 4 + (imm << 1)) & 0xFFFFFFFF
            if t in targets: found.setdefault(t, []).append(base + o)
        for t in sorted(targets):
            hs = found.get(t, [])
            print(f"目标 {t:08X}: {len(hs)} 处调用 -> " + (", ".join(f"{h:08X}" for h in hs[:40]) if hs else "(无)"))
    else:
        print("用法: dump/scan/findbytes/callers"); sys.exit(1)

main()