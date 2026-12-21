# -*- coding: utf-8 -*-
"""core_verdicts_probe.py —— R1615: 判定表必须与实测一致。

为什么改
--------
R1613 初版只读子进程 **stdout**，但部分核的考卷写的是 `emu_log.txt`。
结果 `--md-exam`（102 条）与 `--sfc-exam`（43 条）都被误判为「无考卷」。

现在同时读 stdout + 日志，并要求：
  1) 表里每行的判定列 N/4 必须等于同行 ✅ 的个数；
  2) 核名集合必须等于 `--list-cores` 的实际清单；
  3) 表里标为「有考卷 ✅」的核，实测 `--<core>-exam` 必须真的有 `PASS > 0`。
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "CORE_VERDICTS.md")

def _sample_map():
    """\u4ece tools/regress.py \u8bfb\u6837\u4f8b\u8def\u5f84\u6620\u5c04\u3002"""
    reg = os.path.join(paths.TOOLS, "regress.py")
    out = {}
    if not os.path.exists(reg):
        return out
    t = io.open(reg, encoding="utf-8", errors="replace").read()
    i = t.find("_mapsa = {")
    if i > 0:
        j = t.find("}", i)
        for m in re.finditer(r'"([a-z0-9]+)":\s*"([^"]+)"', t[i:j]):
            out[m.group(1)] = m.group(2)
    for m in re.finditer(r'\[EXE,\s*"--([a-z0-9]+)-sample",\s*"([^"]+)"', t):
        if not m.group(2).startswith("--"):
            out[m.group(1)] = m.group(2)
    return out


# R1615: 样例路径覆盖表——nds 用**自制**样例（商用 ROM 需 200 帧才出画面）
_SAMPLE_OVERRIDE = {
    "nds": ("samples/nds-3d.nds", 60),
    # R1617: \u65e7\u6837\u4f8b hmds-sms.sms \u753b\u4e0d\u51fa\u753b\u9762\uff08nonUniform=0\uff09\uff0c
    #        hmds-sms-draw.sms \u624d\u771f\u6b63\u94fa\u80cc\u666f\uff0843008\uff09
    "sms": ("gba/hmds-sms-draw.sms", 60),
    # R1619: \u81ea\u5236\u6837\u4f8b\uff08tile ROM + pal RAM\uff09\uff0c\u65e7 hmds-cps1.cps \u4e0d\u5e26\u56fe\u5757\u6570\u636e
    "cps1": ("samples/cps1-demo.bin", 60),
    # R1620: SS 自制 ROM（SH-2 程序写 VDP2）
    "ss": ("samples/ss-demo.bin", 60),
    # R1621: CPS2 最小 ROM（内置图案）
    "cps2": ("samples/cps2-demo.bin", 60),
}
LOG = os.path.join(paths.REPO, "emu_log.txt")


def _builtin_sample(cid):
    """R1617: \u5185\u7f6e\u573a\u666f\u6837\u4f8b\uff08\u4e0d\u63a5\u53d7 ROM \u53c2\u6570\uff09\u3002\u8fd4\u56de (ok, \u5feb\u7167\u503c)\u3002"""
    exe = os.path.join(paths.BUILD, "hmds.exe")
    if not os.path.exists(exe):
        return False, -1
    if cid == "psx":
        sp = os.path.join(paths.BUILD, "psx_state.txt")
        if os.path.exists(sp):
            try:
                os.remove(sp)
            except OSError:
                pass
        try:
            r = subprocess.run([exe, "--psx-sample"], cwd=paths.REPO, capture_output=True, timeout=300)
        except Exception:
            return False, -1
        txt = ""
        if os.path.exists(sp):
            txt = io.open(sp, encoding="utf-8", errors="replace").read()
        m = re.search(r"gpu_px=(\d+)", txt)
        px = int(m.group(1)) if m else -1
        return (r.returncode == 0 and px > 0), px
    try:
        r = subprocess.run([exe, "--%s-sample" % cid], cwd=paths.REPO,
                           capture_output=True, timeout=300)
    except Exception:
        return False, -1
    out = r.stdout.decode("utf-8", "replace")
    if cid == "msx":
        m = re.search(r"MSX1 sample: (\d+)x(\d+) lit=(\d+)", out)
        lit = int(m.group(3)) if m else -1
        dims_ok = bool(m) and m.group(1) == "256" and m.group(2) == "192"
        return (r.returncode == 0 and dims_ok and lit > 100), lit
    if cid == "zx":
        m = re.search(r"ZX sample: lit=(\d+)", out)
        lit = int(m.group(1)) if m else -1
        same = bool(re.search(r"digest=([0-9A-F]{16}) redraw=\1", out))
        return (r.returncode == 0 and lit > 0 and same), lit
    return False, -1


def _doc_for(cid):
    """R1665: \u9009**\u6838\u6587\u6863**\uff0c\u4e0d\u662f\u7b14\u8bb0\u3002

    \u65e7\u89c4\u5219\u6309\u5b57\u6bcd\u5e8f\u53d6\u7b2c\u4e00\u4e2a `<CORE>_*.md`\uff0c\u4f1a\u53d6\u5230
    `NES_VIDEO_NOTES.md` / `PSX_CHECKLIST.md` / `MD_AUDIO_CHAIN.md` \u8fd9\u7c7b\u7b14\u8bb0\u3002

    \u65b0\u89c4\u5219\uff1a
      1) \u7cbe\u786e `<CORE>.md` \u6700\u4f18\uff1b
      2) \u5426\u5219\u5728 `<CORE>_*.md` \u91cc\u4f18\u5148\u9009\u6b63\u6587\u542b\u300c\u56db\u53e3\u5f84\u300d\u7684\uff1b
      3) \u518d\u5426\u5219\u9009\u4f53\u79ef\u6700\u5927\u7684\u3002
    """
    up = cid.upper()
    exact, cands = None, []
    for name in os.listdir(paths.DOCS):
        if not name.endswith(".md"):
            continue
        n = name[:-3].upper()
        if n == up:
            exact = name
        elif n.startswith(up + "_"):
            cands.append(name)
    if exact:
        return exact
    if not cands:
        return None
    def score(name):
        p = os.path.join(paths.DOCS, name)
        try:
            body = io.open(p, encoding="utf-8", errors="replace").read()
        except Exception:
            return (0, 0)
        return (1 if u"\u56db\u53e3\u5f84" in body else 0, len(body))
    cands.sort(key=score, reverse=True)
    return cands[0]

def _cores():
    exe = os.path.join(paths.BUILD, "hmds.exe")
    if not os.path.exists(exe):
        return None
    r = subprocess.run([exe, "--list-cores"], cwd=paths.REPO, capture_output=True, timeout=120)
    cs = []
    for ln in r.stdout.decode("utf-8", "replace").split("\n"):
        parts = ln.split()
        if len(parts) >= 3 and not ln.startswith("id") and not ln.startswith("-"):
            cid = parts[0].strip()
            if re.match(r"^[a-z][a-z0-9]{1,8}$", cid):
                cs.append(cid)
    return cs


def _exam_pass(core):
    """跑 --<core>-exam，同时读 stdout 与 emu_log.txt。"""
    exe = os.path.join(paths.BUILD, "hmds.exe")
    if not os.path.exists(exe):
        return -1
    if os.path.exists(LOG):
        try:
            os.remove(LOG)
        except OSError:
            pass
    try:
        r = subprocess.run([exe, "--%s-exam" % core], cwd=paths.REPO,
                           capture_output=True, timeout=300)
    except Exception:
        return -1
    # R1647: \u4e24\u4e2a\u6765\u6e90**\u5206\u5f00\u7edf\u8ba1\u540e\u53d6\u8f83\u5927\u503c**\u3002
    #   \u4e4b\u524d\u62fc\u6210\u4e00\u4e2a\u5b57\u7b26\u4e32\u518d sum(PASS N)\uff0c\u800c\u8003\u5377\u65e2\u6253 stdout \u53c8\u5199\u65e5\u5fd7\uff0c
    #   \u540c\u4e00\u4efd\u7ed3\u679c\u88ab\u52a0\u4e86\u4e24\u904d\uff08n64 41\u219282\u3001dos 111\u2192222\uff09\u3002
    def _count(text):
        t = sum(int(m) for m in re.findall(r"PASS (\d+)", text))
        f = sum(int(m) for m in re.findall(r"FAIL (\d+)", text))
        for m in re.finditer(r"(\d+)\s*\u901a\u8fc7\s*[\u00b7/]\s*(\d+)\s*\u5931\u8d25", text):
            t += int(m.group(1))
            f += int(m.group(2))
        return t, f
    out_txt = r.stdout.decode("utf-8", "replace")
    log_txt = u""
    if os.path.exists(LOG):
        log_txt = io.open(LOG, "rb").read().decode("utf-8", "replace")
    t_out, f_out = _count(out_txt)
    t_log, f_log = _count(log_txt)
    tot, fails = (t_out, f_out) if t_out >= t_log else (t_log, f_log)
    if fails > 0:
        return 0
    return tot


def _sample_pass(core, rom, frames):
    """\u8dd1 --<core>-sample\uff0c\u8981\u6c42 rc==0 \u4e14 nonUniform>0\u3002"""
    exe = os.path.join(paths.BUILD, "hmds.exe")
    full = os.path.join(paths.REPO, rom) if rom else None
    if not full or not os.path.exists(full):
        return False, -1
    try:
        r = subprocess.run([exe, "--%s-sample" % core, rom, str(frames)],
                           cwd=paths.REPO, capture_output=True, timeout=300)
    except Exception:
        return False, -1
    out = r.stdout.decode("utf-8", "replace")
    m = re.search(r"nonUniform=(\d+)", out)
    nu = int(m.group(1)) if m else -1
    return (r.returncode == 0 and nu > 0), nu


def probe():
    if not os.path.exists(DOC):
        return False, u"CORE_VERDICTS.md \u4e0d\u5b58\u5728", []
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    bad = []
        # R1616: 不依赖列数——只要行里有 "**N/4**" 就算判定行
    rows = []
    for line in t.split("\n"):
        if not line.startswith("| "):
            continue
        m = re.search(r"^\| ([a-z0-9]+) \|(.*)\*\*(\d)/4\*\*", line)
        if m:
            rows.append((m.group(1), m.group(2), m.group(3)))
    if not rows:
        return False, u"\u627e\u4e0d\u5230\u5224\u5b9a\u8868", []
    for cid, mid, n in rows:
        marks = mid.count(u"\u2705")
        if int(n) != marks:
            bad.append(u"%s \u5224\u5b9a %s/4 \u4f46 \u2705 \u6570 = %d" % (cid, n, marks))
    cores = _cores()
    if cores:
        doc_set = set(c[0] for c in rows)
        miss = set(cores) - doc_set
        extra = doc_set - set(cores)
        if miss:
            bad.append(u"\u8868\u4e2d\u7f3a\u6838\uff1a%s" % ",".join(sorted(miss)))
        if extra:
            bad.append(u"\u8868\u4e2d\u591a\u6838\uff1a%s" % ",".join(sorted(extra)))
    # R1615: 表里标 ✅ 有考卷的，实测必须真有 PASS
    for cid, mid, n in rows:
        cells = [c.strip() for c in mid.split(u"|")]
        # cells: ['', reach列, exam列, sample列, doc列, '']
        if len(cells) >= 4 and u"\u2705" in cells[1]:
            got = _exam_pass(cid)
            if got <= 0:
                bad.append(u"%s \u8868标\u6709\u8003\u5377\uff0c\u5b9e\u6d4b PASS=%d" % (cid, got))
    # R1615: \u8868\u91cc\u6807 \u2705 \u6709\u6837\u4f8b\u7684\uff0c\u5b9e\u6d4b\u5fc5\u987b nonUniform > 0
    smap = _sample_map()
    for cid, mid, n in rows:
        cells = [c.strip() for c in mid.split(u"|")]
        if len(cells) >= 4 and u"\u2705" in cells[2]:
            if cid in ("msx", "zx", "psx"):
                # R1617: \u8fd9\u4e09\u4e2a\u6838\u7684 --<core>-sample \u4e0d\u63a5\u53d7 ROM\uff0c\u81ea\u5efa\u573a\u666f
                good, nu = _builtin_sample(cid)
            else:
                rom, frames = _SAMPLE_OVERRIDE.get(cid, (smap.get(cid), 60))
                good, nu = _sample_pass(cid, rom, frames)
            if not good:
                bad.append(u"%s \u8868\u6807\u6709\u6837\u4f8b\uff0c\u5b9e\u6d4b nonUniform=%d" % (cid, nu))
    # R1616: \u8868\u91cc\u6807 \u2705 \u6709\u6587\u6863\u7684\uff0c\u5fc5\u987b\u771f\u6709 <CORE>.md \u6216 <CORE>_*.md
    for cid, mid, n in rows:
        cells = [c.strip() for c in mid.split(u"|")]
        if len(cells) >= 4 and u"\u2705" in cells[3]:
            if _doc_for(cid) is None:
                bad.append(u"%s \u8868\u6807\u6709\u6587\u6863\uff0c\u4f46 docs/ \u91cc\u6ca1\u6709" % cid)
    ok = not bad
    return ok, u"\u5224\u5b9a\u8868 %d \u884c \u00b7 \u95ee\u9898 %d" % (len(rows), len(bad)), bad


def run():
    ok, d, _b = probe()
    return (ok, d)


def main():
    ok, d, bad = probe()
    print(d)
    for b in bad:
        print("  [BAD] " + b)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
