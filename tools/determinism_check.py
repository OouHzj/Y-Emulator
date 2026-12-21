# -*- coding: utf-8 -*-
"""R1727: \u6e32\u67d3\u786e\u5b9a\u6027\u68c0\u67e5\u3002

\u5bf9\u6bcf\u4e2a\u6837\u4f8b \u00d7 \u6a21\u5f0f\u8dd1**\u4e24\u6b21**\uff0c\u4e24\u4efd\u5e27 dump \u5fc5\u987b\u9010\u5b57\u8282\u76f8\u540c\u3002
\u7528\u9014\uff1a\u8bc1\u660e\u300c\u540c\u4ee3\u7801\u5fc5\u540c\u7ed3\u679c\u300d\uff0c\u4ece\u800c\u8bf4\u660e\u50cf\u7d20\u5feb\u7167\u4e0d\u9700\u8981\u4fdd\u8d28\u671f\u3002
"""
import hashlib
import io
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
SAMPLES = ["nds-3d.nds", "nds-3d-quad.nds", "nds-3d-quadseg.nds"]
MODES = [("immediate", None), ("retained", "1")]


def run(rom, ret, dump):
    env = dict(os.environ)
    if ret:
        env["Y_NDS3D_RETAINED"] = ret
    r = subprocess.run([EXE, "--play", "samples/" + rom, "--play-frames", "1",
                        "--play-hash", "--play-dump3d", dump],
                       cwd=REPO, capture_output=True, timeout=300, env=env)
    if r.returncode != 0:
        return None
    d = io.open(os.path.join(REPO, dump), "rb").read()
    # R1727 \u81ea\u68c0\u94a9\u5b50\uff1a\u7f6e\u4e00\u4f4d\u5fc5\u987b\u88ab\u6355\u83b7
    if os.environ.get("Y_DET_SELFTEST_CORRUPT") == "1" and dump.endswith("det_b.bin"):
        d = bytes([d[0] ^ 0xFF]) + d[1:]
    return hashlib.sha256(d).hexdigest()[:16]


def main():
    bad = []
    n = 0
    for rom in SAMPLES:
        name = rom[:-4]
        for tag, ret in MODES:
            a = run(rom, ret, "build/det_a.bin")
            b = run(rom, ret, "build/det_b.bin")
            n += 1
            if a is None or b is None:
                bad.append("%s/%s \u8dd1\u4e0d\u901a" % (name, tag))
            elif a != b:
                bad.append("%s/%s %s != %s" % (name, tag, a, b))
    if bad:
        for x in bad[:5]:
            print("FAIL: " + x)
        return 1
    print("OK: %d \u7ec4\uff08\u6837\u4f8b\u00d7\u6a21\u5f0f\uff09\u4e24\u6b21\u8dd1\u7684\u5e27\u9010\u5b57\u8282\u76f8\u540c" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
