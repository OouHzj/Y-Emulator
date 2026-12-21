# -*- coding: utf-8 -*-
"""探针工具统一入口（R1460）。

用法：
    python tools/probes/run_all.py            # 跑全部，汇总
    python tools/probes/run_all.py claim_probe state_claims   # 只跑指定
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.dirname(HERE))   # check_docs 等工具在 tools/下

MODULES = [
    "claim_probe", "state_claims", "selfcheck_claims", "roadmap_claims",
    "pitfalls_probe", "substring_probe", "chk_label_probe", "live_wiring_probe",
    "audio_doc_sync", "dsp_coverage", "dup_impl_probe", "sfc_dsp_retire",
]


def main(argv):
    names = argv[1:] or MODULES
    bad = 0
    for n in names:
        mod = __import__(n)
        ok, detail = mod.run()
        print("%-18s %s  %s" % (n, "OK  " if ok else "FAIL", detail))
        if not ok:
            bad += 1
    print("探针 %d 个 · 失败 %d" % (len(names), bad))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
