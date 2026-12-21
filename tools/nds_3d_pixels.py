# -*- coding: utf-8 -*-
"""R1702: \u6837\u4f8b\u50cf\u7d20\u5feb\u7167\uff08docs/NDS_3D_PIXELS.json\uff09\u3002

    python tools/nds_3d_pixels.py --write
    python tools/nds_3d_pixels.py --check
"""
import io
import json
import os
import struct
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
OUT = os.path.join(REPO, "docs", "NDS_3D_PIXELS.json")
W, H = 256, 192
SAMPLES = [
    "nds-3d.nds", "nds-3d-quad.nds", "nds-3d-strip.nds", "nds-3d-fan.nds",
    "nds-3d-mix.nds", "nds-3d-seg.nds", "nds-3d-quadseg.nds",
]


def load(p):
    d = io.open(p, "rb").read()
    return list(struct.unpack("<%dH" % (W * H), d[:W * H * 2]))


def measure(rom, retained, dump):
    env = dict(os.environ)
    if retained:
        env["Y_NDS3D_RETAINED"] = "1"
    r = subprocess.run([EXE, "--play", "samples/" + rom, "--play-frames", "1",
                        "--play-hash", "--play-dump3d", dump],
                       cwd=REPO, capture_output=True, timeout=300, env=env)
    if r.returncode != 0:
        return None
    px = load(os.path.join(REPO, dump))
    pts = [(i % W, i // W) for i in range(W * H) if px[i] != 0]
    if not pts:
        return {"nz": 0, "hash": "-", "bbox": [0, 0]}
    xs = [q[0] for q in pts]; ys = [q[1] for q in pts]
    out = (r.stdout or b"").decode("utf-8", "replace")
    h = "-"
    for ln in out.splitlines():
        if "hash=" in ln:
            h = ln.split("hash=")[1].split()[0]
            break
    out_d = {"nz": len(pts), "hash": h, "bbox": [max(xs) - min(xs) + 1, max(ys) - min(ys) + 1]}
    # R1706: \u6309\u989c\u8272\u8ba1\u6570\uff08\u4f9b \u00a764.3 / \u00a768 \u8868\u683c\u751f\u6210\uff09
    for cname, cval in (("green", 0x03E0), ("blue", 0x7C00), ("red", 0x001F), ("yellow", 0x03FF)):
        c = sum(1 for v in px if v == cval)
        if c:
            out_d[cname] = c
    return out_d


def snapshot():
    data = {}
    for rom in SAMPLES:
        name = rom[:-4]
        for mode, ret in (("immediate", False), ("retained", True)):
            data["%s/%s" % (name, mode)] = measure(rom, ret, "build/px_%s_%s.bin" % (name, mode))
    return data


def ground_truth(argv):
    """R1771: \u51e0\u4f55 + \u989c\u8272\u5730\u9762\u771f\u503c\uff08\u4e0d\u4f9d\u8d56\u5feb\u7167\uff09\u3002"""
    dump = "build/gt_nds3d.bin"
    r = subprocess.run([EXE, "--play", "samples/nds-3d.nds", "--play-frames", "1",
                        "--play-hash", "--play-dump3d", dump],
                       cwd=REPO, capture_output=True, timeout=300)
    if r.returncode != 0:
        print("FAIL: nds-3d.nds \u8dd1\u4e0d\u8d77\u6765 rc=%d" % r.returncode)
        return 1
    px = load(os.path.join(REPO, dump))
    corner = px[0]
    center = px[96 * W + 128]
    bad = []
    if corner != 0:
        bad.append("\u89d2\u843d\u5e94\u4e3a\u80cc\u666f 0\uff0c\u5b9e\u6d4b 0x%04X" % corner)
    if center == 0:
        bad.append("\u4e2d\u5fc3\u5e94\u975e 0\uff0c\u5b9e\u6d4b 0")
    if bad:
        for b in bad:
            print("FAIL: " + b)
        return 1
    print("OK: \u5730\u9762\u771f\u503c \u89d2\u843d=0 \u4e2d\u5fc3=0x%04X" % center)
    return 0


def main(argv):
    cur = snapshot()
    if "--write" in argv:
        io.open(OUT, "w", encoding="utf-8", newline="\n").write(
            json.dumps(cur, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
        print("OK: \u5df2\u5199 %s\uff08%d \u9879\uff09" % (OUT, len(cur)))
        return 0
    if "--check" in argv:
        # R1771: \u5148\u9a8c\u5730\u9762\u771f\u503c\uff08\u51e0\u4f55+\u989c\u8272\uff09\uff0c\u518d\u6bd4\u5feb\u7167
        if ground_truth(argv) != 0:
            return 1
        if not os.path.exists(OUT):
            print("FAIL: \u7f3a\u5feb\u7167")
            return 1
        old = json.loads(io.open(OUT, encoding="utf-8").read())
        bad = [k for k in sorted(set(old) | set(cur)) if old.get(k) != cur.get(k)]
        if bad:
            for k in bad[:6]:
                print("FAIL: %s \u5feb\u7167=%s \u5b9e\u6d4b=%s" % (k, old.get(k), cur.get(k)))
            return 1
        print("OK: %d \u9879\u50cf\u7d20\u6570\u636e\u4e0e\u5feb\u7167\u4e00\u81f4" % len(old))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
