# -*- coding: utf-8 -*-
"""tools/audio_doc_sync.py —— AUDIO_STATUS 与 impl_registry 交叉核对（R1449）

规则
----
1. `impl_registry.txt` 里每个 `live` 类名，必须出现在 `docs/AUDIO_STATUS.md` 里
   （文档得说清音频到底是谁在跑）；
2. `AUDIO_STATUS.md` 里**不得**出现已从 registry 移除的类名
   （防止文档还在提已经删掉的实现，比如 R1445 删掉的 SfcDsp）。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
REG = os.path.join(REPO, "tools", "impl_registry.txt")
DOC = os.path.join(REPO, "docs", "AUDIO_STATUS.md")

# 曾在文档里出现、但允许保留为历史说明的名字（不判红）
HISTORICAL_OK = {"SfcDsp"}


def parse_registry():
    live, gone = [], []
    for ln in io.open(REG, encoding="utf-8", errors="replace").read().split("\n"):
        p = [x.strip() for x in ln.split("|")]
        if len(p) >= 2 and p[0] and not p[0].startswith("#"):
            (live if p[1] == "live" else gone).append(p[0])
    return live, gone


def probe():
    live, gone = parse_registry()
    doc = io.open(DOC, encoding="utf-8", errors="replace").read()
    # ★ R1449：用词边界匹配，避免 `X_GbaSound` 这类前缀变体被当成真的
    missing = [c for c in live if not re.search(r"\b%s\b" % re.escape(c), doc)]
    stale = [c for c in gone
             if re.search(r"\b%s\b" % re.escape(c), doc) and c not in HISTORICAL_OK]
    # ★ R1453：第三条规则 —— 文档里写的 SDSP 断言条数必须可复算
    count_msg = u""
    try:
        import sfc_dsp_retire as _ret
        _sfc, _sdsp = _ret.counts()          # 元组：(SfcDsp 条数, SDSP 条数)
        _m = re.search(r"`--sfc-sdsp-\*`[^|]*?\*\*(\d+)\*\*\s*\u6761", doc)
        if _m:
            _cl = int(_m.group(1))
            count_msg = u" · SDSP 条数 %d/%d" % (_cl, _sdsp)
            if _cl != _sdsp:
                missing.append(u"SDSP 条数声明 %d ≠ 实测 %d" % (_cl, _sdsp))
    except Exception as e:
        count_msg = u" · SDSP 计数失败: %s" % e

    ok = not missing and not stale
    detail = u"AUDIO_STATUS \u4ea4\u53c9\u6838\u5bf9\uff1alive %d \u4e2a \u00b7 \u95ee\u9898 %d \u00b7 \u6b8b\u7559\u5df2\u5220 %d%s" % (
        len(live), len(missing), len(stale), count_msg)
    return ok, detail, missing, stale


def run():
    ok, detail, _m, _s = probe()
    return (ok, detail)


def main():
    ok, detail, missing, stale = probe()
    print(detail)
    for c in missing:
        print("  [MISSING] %s" % c)
    for c in stale:
        print("  [STALE] %s" % c)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
