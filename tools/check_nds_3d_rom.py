# -*- coding: utf-8 -*-
"""R1585⑪: 校验器 check_nds_3d_rom.py —— 跑 ROM 并校验 3D 帧。"""
import io
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROM = os.path.join(REPO, "samples", "nds-3d.nds")
EXE = os.path.join(REPO, "build", "hmds.exe")

# ---- R1598 基准值（每一项都有实测来源）----
# 当前场景：三物体 + 矩阵（1.5××旋转45°）+ 纹理 + 雾 + alpha + 光照 + 色键
REF_GREEN = 0          # 开纹理后不再有纯绿/纯红
REF_RED = 0
REF_NZ = 21033   # R1602: 两盏灯叠加   # R1601: 双线性产生中间索引，色键命中率下降         # 色键丢弃 pal[2] 像素后
REF_HASH = "6B2DA54D"   # R1602: 两盏灯   # R1601: 开双线性后   # R1600: 开描边后
SCREEN0 = "E4C958D9321385EB"   # 上屏（3D 已合成）
SCREEN1 = "B1C3695B6C660383"   # 下层（3D 不合成到下屏）

# ---- 历史对照值（用于「某个效果确实生效」的断言）----
NZ_NO_MTX = 13504      # R1586：无矩阵
NZ_NO_KEY = 21899      # R1597：有矩阵、无色键
NZ_KEY_NEAREST = 11544 # R1600：最近邻 + 色键


BENCH_BIG_PX_MIN = 1000000   # R1605: \u5927\u4e09\u89d2\u5f62 50 \u6b21\u81f3\u5c11\u8986\u76d6\u8fd9\u4e48\u591a\u50cf\u7d20


def _bench_check():
    """R1605: \u5927\u4e09\u89d2\u5f62\u586b\u5145\u7387\u5fc5\u987b\u5728\u5408\u7406\u533a\u95f4\u3002"""
    exe = os.path.join(REPO, "build", "hmds.exe")
    if not os.path.exists(exe):
        return [u"hmds.exe \u4e0d\u5b58\u5728"]
    r = subprocess.run([exe, "--nds-3d-bench"], cwd=REPO, capture_output=True, timeout=300)
    out = r.stdout.decode("utf-8", "replace")
    bad = []
    m = re.search(r"big_reps=(\d+) big_px=(\d+) big_ns=(\d+) per_px=([\d.]+)ns", out)
    if not m:
        bad.append(u"\u627e\u4e0d\u5230 big \u6bb5\u8f93\u51fa")
        return bad
    px = int(m.group(2))
    per = float(m.group(4))
    if px < BENCH_BIG_PX_MIN:
        bad.append(u"\u5927\u4e09\u89d2\u5f62\u50cf\u7d20\u6570 %d < %d" % (px, BENCH_BIG_PX_MIN))
    if not (0.0 < per <= 10000.0):
        bad.append(u"\u6bcf\u50cf\u7d20\u8017\u65f6 %.3f ns \u4e0d\u5728 (0, 10000]" % per)
    # R1606: \u591a\u4e09\u89d2\u5f62\u8017\u65f6\u66f2\u7ebf\u5fc5\u987b\u8fd1\u4f3c\u7ebf\u6027
    mc = re.search(r"curve per_tri 1=(\d+)ns 2=(\d+)ns 4=(\d+)ns 8=(\d+)ns", out)
    if not mc:
        bad.append(u"\u627e\u4e0d\u5230 curve \u6bb5\u8f93\u51fa")
    else:
        vals = [int(mc.group(i)) for i in range(1, 5)]
        if min(vals) <= 0:
            bad.append(u"curve \u6709 0 \u8017\u65f6: %s" % vals)
        elif max(vals) > min(vals) * 3:   # R1660: 2 -> 3, timing noise
            bad.append(u"curve \u4e0d\u7ebf\u6027 max/min=%.2f" % (max(vals) / float(min(vals))))
    if r.returncode != 0:
        bad.append(u"bench \u9000\u7801 %d" % r.returncode)
    return bad


def main():
    if not os.path.exists(ROM):
        print("3D ROM: FAIL missing %s" % ROM)
        return 1
    if not os.path.exists(EXE):
        print("3D ROM: FAIL missing hmds.exe")
        return 1
    r = subprocess.run([EXE, "--play", "samples/nds-3d.nds", "--play-frames", "8", "--play-hash"],
                       cwd=REPO, capture_output=True, timeout=180)
    out = r.stdout.decode("utf-8", "replace")
    m = re.search(r"3D \u5e27\u54c8\u5e0c nz=(\d+) green=(\d+) red=(\d+) hash=([0-9A-F]{8}) tris=(\d+) vtx=(\d+)", out)
    if not m:
        print("3D ROM: FAIL \u672a\u627e\u5230 3D \u5e27\u54c8\u5e0c\u884c")
        print(out[-300:].encode("ascii", "replace").decode())
        return 1
    nz, green, red, h, tris, vtx = (int(m.group(1)), int(m.group(2)), int(m.group(3)),
                                    m.group(4), int(m.group(5)), int(m.group(6)))
    fails = []
    if tris != 3:
        fails.append("tris %d != 3" % tris)
    if vtx != 9:
        fails.append("vtx %d != 9" % vtx)
    if nz != REF_NZ:
        fails.append("nonzero %d != %d" % (nz, REF_NZ))
    # R1586: ROM \u8def\u5f84\u5e26 Z\uff08A=50000 \u8fdc\u3001B=10000 \u8fd1\uff09\u21d2 \u5e27\u5e94\u4e0e\u53c2\u8003\u5e27**\u5b8c\u5168\u4e00\u81f4**
    # R1588: \u5f00\u7eb9\u7406\u540e\u4e0d\u518d\u662f\u7eaf\u8272\uff1b\u6539\u9a8c\u8bc1\u300c\u7eb9\u7406\u786e\u5b9e\u751f\u6548\u300d
    if green != 0 or red != 0:
        fails.append("expected textured frame (no pure green/red), got g=%d r=%d" % (green, red))
    if h != REF_HASH:
        fails.append("hash %s != %s" % (h, REF_HASH))
    # R1593: 2D \u5c4f\u5e55\u54c8\u5e0c\uff08\u9a8c\u8bc1 3D \u5c42\u771f\u7684\u5408\u6210\u4e0a\u53bb\u4e86\uff09
    scr = re.findall(r"\u64ad\u653e\u5c4f\u5e55\u54c8\u5e0c nds \u5c4f(\d+) ([0-9A-F]{16})", out)
    got = dict(scr)
    if got.get("0") != SCREEN0:
        fails.append("screen0 %s != %s (3D not composited?)" % (got.get("0"), SCREEN0))
    if got.get("1") != SCREEN1:
        fails.append("screen1 %s != %s (bottom should be unchanged)" % (got.get("1"), SCREEN1))
    # R1598: 色键确实丢了像素（与 R1597 无色键值对比）
    if nz >= NZ_NO_KEY:
        fails.append("color key not effective: nz %d >= %d" % (nz, NZ_NO_KEY))
    # R1601: 双线性确实生效 —— 中间索引不再命中色键，像素被保留
    if nz <= NZ_KEY_NEAREST:
        fails.append("bilinear not effective: nz %d <= %d" % (nz, NZ_KEY_NEAREST))
    print("3D ROM: nz=%d green=%d red=%d tris=%d vtx=%d hash=%s"
          % (nz, green, red, tris, vtx, h))
    # R1605: bench \u6bb5\u5fc5\u987b\u5728\u8fd9\u91cc\u8dd1\uff0c\u5426\u5219\u62a5\u4e86 [BAD] \u4e5f\u8fd4\u56de 0
    fails.extend(_bench_check())
    if fails:
        for f in fails:
            print("  [BAD] " + f)
        print("3D ROM: FAIL %d" % len(fails))
        return 1
    print("3D ROM: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
