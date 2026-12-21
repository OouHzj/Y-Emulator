# -*- coding: utf-8 -*-
"""R1235: `tools/check_rec_quality.py` —— 录屏质量档与时长显示判据。

**要点：档位必须真的被用上**。改了表却没改 `KEY_FRAME_RATE` / 循环步长，
界面显示"低/中/高"而输出完全一样 —— 这种"看起来可调"的功能最容易被当成做完了。

判据：
  1. `REC_PROFILES` 存在，每行 4 列（名称/缩放/帧率/码率倍数），且**帧率不止一种取值**
     （否则档位对帧率无效）；
  2. `KEY_FRAME_RATE` 用的是 `recFps()` 而**不是字面量 30**；
  3. 码率用的是 `recBitMul()`；
  4. **循环步长**用 `recFps()`（只改编码参数、不改喂帧节奏 = 时长会错）；
  5. 分辨率经过了 `recScale()` 且**取偶**；
  6. `rec.quality` 读写成对，且下标**被夹取**（越界会崩）；
  7. 计时器在**停止 / onDestroy 两处**都 removeCallbacks。
"""
import io
import os
import re
import sys

if os.path.dirname(os.path.abspath(__file__)) not in sys.path:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_java_bundle as _read_java_bundle

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")


def _method_body(text, header):
    i = text.find(header)
    if i < 0:
        return None
    j = text.find("{", i)
    if j < 0:
        return None
    depth = 0
    for k in range(j, len(text)):
        c = text[k]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[j + 1:k]
    return None


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    m = re.search(r"REC_PROFILES = \{(.*?)\n    \};", tv, re.S)
    if not m:
        problems.append(u"找不到 REC_PROFILES")
        rows = []
    else:
        rows = re.findall(r'\{\s*"[^"]+"\s*,\s*([0-9.]+)f\s*,\s*(\d+)\s*,\s*(\d+)\s*\}', m.group(1))
        if len(rows) != 3:
            problems.append(u"档位数不是 3（实际 %d）" % len(rows))
        fps = set(r[1] for r in rows)
        if len(fps) < 2:
            problems.append(u"三档帧率全相同（%s）—— 档位对帧率无效" % ",".join(fps))

    if "KEY_FRAME_RATE, 30" in tv:
        problems.append(u"KEY_FRAME_RATE 仍是字面量 30（没有用档位帧率）")
    elif "KEY_FRAME_RATE, recFps()" not in tv:
        problems.append(u"KEY_FRAME_RATE 没有用 recFps()")

    if "recBitMul()" not in tv:
        problems.append(u"码率没有用 recBitMul()")

    loop = _method_body(tv, "private void mp4Loop()")
    if loop is None:
        problems.append(u"找不到 mp4Loop")
    elif "recFps()" not in loop:
        problems.append(u"喂帧步长没有用 recFps()（只改编码参数会让时长错）")

    if "recScale()" not in tv:
        problems.append(u"分辨率没有用 recScale()")
    if not re.search(r"mp4W = .*& ~1", tv):
        problems.append(u"缩放后的分辨率没有取偶")

    g = re.search(r'getInt\("rec\.quality"', tv) is not None
    p = re.search(r'putInt\("rec\.quality"', tv) is not None
    if g != p:
        problems.append(u"rec.quality 不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"rec.quality 没有持久化")

    qb = _method_body(tv, "private int recQuality()")
    if qb is None:
        problems.append(u"找不到 recQuality()")
    elif "Math.max(0, Math.min(" not in qb:
        problems.append(u"档位下标没有被夹取（越界会崩）")

    # 计时器两处清
    n_remove = len(re.findall(r"recUi\.removeCallbacks\(recTimer\)", tv))
    if n_remove < 3:
        problems.append(u"recTimer 只清了 %d 处（开始前/停止/退出 都要清）" % n_remove)
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    bad = tv.replace("f.setInteger(android.media.MediaFormat.KEY_FRAME_RATE, recFps());",
                     "f.setInteger(android.media.MediaFormat.KEY_FRAME_RATE, 30);", 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any(u"字面量 30" in p for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 帧率写死能被检出")
        return 0
    print(u"FAIL: 帧率写死没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"录屏质量检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 三档真的生效（帧率/码率/步长/分辨率）、下标夹取、计时器三处清")
    return 0


if __name__ == "__main__":
    sys.exit(main())