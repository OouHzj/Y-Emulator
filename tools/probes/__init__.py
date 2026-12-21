# -*- coding: utf-8 -*-
"""探针工具包（R1460 合并）。把自身目录加入 sys.path，
使同目录内部的 `import sfc_dsp_retire` 这种写法继续可用。"""
import os
import sys

_d = os.path.dirname(os.path.abspath(__file__))
if _d not in sys.path:
    sys.path.insert(0, _d)
