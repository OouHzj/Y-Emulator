# -*- coding: utf-8 -*-
"""R1666: \u68c0\u67e5**\u672c\u8f6e\u4ea7\u7269**\u7684 APK \u662f\u5426\u542b\u771f\u6b63\u7684 libycore.so\u3002

\u770b\u4e24\u4e2a\u6587\u4ef6\uff08\u4e0d\u626b\u5168\u90e8\u5386\u53f2\uff09\uff1a
  1) dist/Y-arm64-debug.apk
  2) dist/ \u4e0b mtime \u6700\u65b0\u7684 Y-*-arm64-release.apk
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import zipfile


def check_one(p):
    if not _os.path.exists(p):
        return "%s \u4e0d\u5b58\u5728" % _os.path.basename(p)
    try:
        z = zipfile.ZipFile(p)
    except Exception as e:
        return "%s \u6253\u4e0d\u5f00: %s" % (_os.path.basename(p), e)
    so = [i for i in z.infolist() if i.filename.endswith("libycore.so")]
    big = [i for i in so if i.file_size >= 10 * 1024 * 1024]
    if not big:
        return "%s \u542b %d \u4e2a libycore.so\uff0c\u4f46\u6ca1\u6709 >=10MB \u7684" % (_os.path.basename(p), len(so))
    return None


def main():
    dist = _os.path.join(paths.REPO, "dist")
    if not _os.path.isdir(dist):
        print("FAIL: \u7f3a dist/")
        return 1
    targets = [_os.path.join(dist, "Y-arm64-debug.apk")]
    rel = [_os.path.join(dist, f) for f in _os.listdir(dist) if f.startswith("Y-") and f.endswith("-arm64-release.apk")]
    if rel:
        targets.append(max(rel, key=_os.path.getmtime))
    else:
        print("FAIL: dist \u4e0b\u6ca1\u6709 Y-*-arm64-release.apk")
        return 1
    bad = [m for m in (check_one(t) for t in targets) if m]
    if bad:
        for b in bad:
            print("FAIL: " + b)
        return 1
    print("OK: %d \u4e2a\u672c\u8f6e\u4ea7\u7269\u90fd\u542b >=10MB \u7684 libycore.so" % len(targets))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
