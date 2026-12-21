# -*- coding: utf-8 -*-
"""R1669: `tools/prune_dist.py` —— 把 dist 里的历史 APK 归档，只留最近的。

用法：
    python tools/prune_dist.py            # 预览（默认不改动）
    python tools/prune_dist.py --apply    # 真的移动

规则：
  - 永远保留 `Y-arm64-debug.apk`；
  - 永远保留 mtime 最新的 3 个 `Y-*-arm64-release.apk`；
  - 其余 `*.apk` 移到 `dist/archive/`（同盘移动，秒级）。
"""
import argparse
import os
import shutil

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIST = os.path.join(REPO, "dist")
ARCHIVE = os.path.join(DIST, "archive")
KEEP_RELEASES = 3


def plan():
    if not os.path.isdir(DIST):
        return [], []
    apks = [os.path.join(DIST, f) for f in os.listdir(DIST) if f.endswith(".apk")]
    rel = [p for p in apks if os.path.basename(p).startswith("Y-") and p.endswith("-arm64-release.apk")]
    rel.sort(key=os.path.getmtime, reverse=True)
    keep = set(rel[:KEEP_RELEASES])
    dbg = os.path.join(DIST, "Y-arm64-debug.apk")
    if os.path.exists(dbg):
        keep.add(dbg)
    move = [p for p in apks if p not in keep]
    return keep, move


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true")
    ap.add_argument("positional", nargs="?", default=None,
                    help="\u5199 apply \u7b49\u4ef7\u4e8e --apply")
    args = ap.parse_args()
    argv_apply = args.apply or (args.positional == "apply")
    keep, move = plan()
    print("保留 %d 个，归档 %d 个" % (len(keep), len(move)))
    for p in sorted(keep, key=os.path.basename):
        print("  KEEP   %-36s %10d" % (os.path.basename(p), os.path.getsize(p)))
    if not move:
        print("无需归档")
        return 0
    for p in move[:5]:
        print("  ARCH   %-36s %10d" % (os.path.basename(p), os.path.getsize(p)))
    if len(move) > 5:
        print("  ... 其余 %d 个" % (len(move) - 5))
    if not argv_apply:
        print("\n预览模式；加 --apply 执行移动")
        return 0
    os.makedirs(ARCHIVE, exist_ok=True)
    n = 0
    for p in move:
        dst = os.path.join(ARCHIVE, os.path.basename(p))
        if os.path.exists(dst):
            base, ext = os.path.splitext(os.path.basename(p))
            dst = os.path.join(ARCHIVE, base + ".dup" + ext)
        shutil.move(p, dst)
        n += 1
    print("已归档 %d 个到 dist/archive/" % n)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
