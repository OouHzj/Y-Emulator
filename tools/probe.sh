#!/usr/bin/env bash
# 探针：跑 60/300 帧，比较调色板与 VRAM 是否推进
# 用法: tools/probe.sh <标签> [额外参数...]
set -u
cd "$(dirname "$0")/.."
LABEL="$1"; shift || true
EXTRA=("$@")

mkdir -p dumps/probe
for F in 60 300; do
  ./build/hmds.exe --guard --test "$F" "${EXTRA[@]}" \
      --dumpmem 0 05000000 0x400     "dumps/probe/${LABEL}_pal${F}.bin" \
      --dumpmem 0 06000000 0x20000   "dumps/probe/${LABEL}_vram${F}.bin" \
      --dumpmem 0 027FFC00 0x100     "dumps/probe/${LABEL}_shr${F}.bin" \
      --dumpmem 0 027FFF00 0x100     "dumps/probe/${LABEL}_hi${F}.bin" >/dev/null 2>&1
done

python - <<PY
import sys
L="$LABEL"
def rd(p): return open("dumps/probe/%s"%p,'rb').read()
pal60, pal300 = rd(L+"_pal60.bin"), rd(L+"_pal300.bin")
vr60,  vr300  = rd(L+"_vram60.bin"), rd(L+"_vram300.bin")
sh60,  sh300  = rd(L+"_shr60.bin"),  rd(L+"_shr300.bin")
hi60,  hi300  = rd(L+"_hi60.bin"),   rd(L+"_hi300.bin")
def nz(b): return sum(1 for x in b if x)
def diff(a,b): return sum(1 for x,y in zip(a,b) if x!=y)
fc = lambda b: int.from_bytes(b[0x3C:0x40],'little')
print("== %s ==" % L)
print("  调色板非零: 60帧=%d 300帧=%d | 差异字节=%d" % (nz(pal60), nz(pal300), diff(pal60,pal300)))
print("  VRAM  非零: 60帧=%d 300帧=%d | 差异字节=%d" % (nz(vr60),  nz(vr300),  diff(vr60,vr300)))
print("  帧计数 [0x027FFC3C]: 60帧=0x%X 300帧=0x%X" % (fc(sh60), fc(sh300)))
print("  共享输入字 [0x027FFFA8]: 60帧=0x%04X 300帧=0x%04X" % (
      int.from_bytes(hi60[0xA8:0xAA],'little'), int.from_bytes(hi300[0xA8:0xAA],'little')))
print("  验收 [0x027FFF8C]=0x%04X  [0x027FFF88]=0x%04X (bit8=%d)" % (
      int.from_bytes(hi300[0x8C:0x8E],'little'), int.from_bytes(hi300[0x88:0x8A],'little'),
      (int.from_bytes(hi300[0x8C:0x8E],'little') >> 8) & 1))
PY
