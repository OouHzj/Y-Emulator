# -*- coding: utf-8 -*-
"""R1651: \u63a2\u9488\u516c\u5171\u5934 \u2014\u2014 \u628a tools/probes \u653e\u8fdb sys.path \u5e76\u5bfc\u5165 paths\u3002

\u4e3a\u4ec0\u4e48\u9700\u8981\uff1a
  \u63a2\u9488\u76f4\u63a5 `python tools/probes/xxx.py` \u8fd0\u884c\u65f6\uff0c`tools/probes` \u4e0d\u5728 sys.path \u4e0a\uff0c
  `import paths` \u4f1a\u62a5 ModuleNotFoundError\u3002R1644 \u4e0e R1648 \u4e24\u6b21\u8e29\u5230\u540c\u4e00\u4e2a\u5751\u3002

\u7528\u6cd5\uff08\u65b0\u63a2\u9488\u7b2c\u4e00\u884c\uff09\uff1a
    import _bootstrap  # noqa: F401
    import paths
"""
import os
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import paths  # noqa: E402  \u5bfc\u5165\u540e\u53ef\u76f4\u63a5\u7528 paths.REPO / paths.DOCS / ...

REPO = paths.REPO
DOCS = paths.DOCS
BUILD = paths.BUILD
PROBES = paths.PROBES
