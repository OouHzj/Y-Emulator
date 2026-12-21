# -*- coding: utf-8 -*-
"""R1669: dist \u6839\u76ee\u5f55\u7684 APK \u6570\u91cf\u4e0a\u9650\uff08\u9632\u5386\u53f2\u4ea7\u7269\u65e0\u9650\u5806\u79ef\uff09\u3002"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

LIMIT = 12


def main():
    dist = _os.path.join(paths.REPO, "dist")
    if not _os.path.isdir(dist):
        print("FAIL: \u7f3a dist/")
        return 1
    apks = [f for f in _os.listdir(dist) if f.endswith(".apk")]
    if len(apks) > LIMIT:
        print("FAIL: dist \u6839\u76ee\u5f55\u6709 %d \u4e2a APK\uff08\u4e0a\u9650 %d\uff09\uff0c\u8bf7\u8fd0\u884c python tools/prune_dist.py --apply" % (len(apks), LIMIT))
        return 1
    print("OK: dist \u6839\u76ee\u5f55 %d \u4e2a APK\uff08\u4e0a\u9650 %d\uff09" % (len(apks), LIMIT))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
