# -*- coding: utf-8 -*-
"""tools/sfc_dsp_retire.py —— SfcDsp 的"删除条件"闸门（R1439）

背景
----
R1435 把 `SfcDsp` 标为 deprecated（被 live 的 `SDSP` 取代），并计划
"断言移植完再删文件"。但"移植完"不能靠感觉 —— 必须能算。

规则
----
1. 统计**针对 SfcDsp 的考卷**总断言数（SfcDsp 专属考卷的 minPass 之和）。
2. 统计**针对 SDSP 的考卷**总断言数。
3. 若 `SfcDsp` 仍在 `impl_registry.txt` 里 ⇒ 闸门**通过**，但把"还差 N 条"写进 detail
   （信息性：随时能看到进度）。
4. 若 `SfcDsp` **已从 registry 移除**（即声称已删/已退役），而 SDSP 侧断言数 < SfcDsp 侧
   ⇒ **红**：不允许"没补齐就删"。

这就是"删除条件"：**差额归零之前，删了就红**。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
REGRESS = os.path.join(REPO, "tools", "regress.py")
REG = os.path.join(REPO, "tools", "impl_registry.txt")

# SfcDsp 专属考卷（名字 -> 归属）
SFCDSP_EXAMS = [
    "sfc-brr-exam", "sfc-env-exam", "sfc-echo-exam",
    "sfc-loudness-exam", "sfc-gauss-exam", "sfc-dspreg-exam",
]
# SDSP（live）考卷
SDSP_EXAMS = [
    "sfc-sdsp-exam", "sfc-sdsp-brr-exam", "sfc-sdsp-env-exam", "sfc-sdsp-echo-exam",
    "sfc-sdsp-interp-exam",
    "sfc-sdsp-reg-exam",
    "sfc-sdsp-mix-exam",
    "sfc-sdsp-fine-exam",
    "sfc-sdsp-last-exam",
]


def minpass_of(text, name):
    m = re.search(r'\("%s",\s*\[[^\]]*\],\s*(\d+)\)' % re.escape(name), text)
    return int(m.group(1)) if m else 0


def counts():
    t = io.open(REGRESS, encoding="utf-8").read()
    a = sum(minpass_of(t, n) for n in SFCDSP_EXAMS)
    b = sum(minpass_of(t, n) for n in SDSP_EXAMS)
    return a, b


def registered(name):
    if not os.path.exists(REG):
        return False
    for ln in io.open(REG, encoding="utf-8", errors="replace").read().split("\n"):
        if ln.strip().startswith(name + " |"):
            return True
    return False


def run():
    a, b = counts()
    gap = a - b
    if registered("SfcDsp"):
        detail = u"SfcDsp \u4ecd\u5728\u767b\u8bb0\u8868\uff1aSfcDsp \u8003\u5377 %d \u6761 \u00b7 SDSP \u8003\u5377 %d \u6761 \u00b7 \u8fd8\u5dee %d \u6761" % (a, b, gap)
        return (True, detail)
    if gap > 0:
        return (False, u"SfcDsp \u5df2\u79fb\u9664\u4f46 SDSP \u5c11 %d \u6761\u65ad\u8a00\uff08%d vs %d\uff09" % (gap, b, a))
    return (True, u"SfcDsp \u5df2\u79fb\u9664\uff0cSDSP \u8986\u76d6\u5145\u5206\uff08%d \u2265 %d\uff09" % (b, a))


def main():
    ok, detail = run()
    print(detail)
    a, b = counts()
    print(u"  SfcDsp \u4fa7\uff1a" + u", ".join("%s=%d" % (n, minpass_of(io.open(REGRESS, encoding="utf-8").read(), n)) for n in SFCDSP_EXAMS))
    print(u"  SDSP \u4fa7\uff1a" + u", ".join("%s=%d" % (n, minpass_of(io.open(REGRESS, encoding="utf-8").read(), n)) for n in SDSP_EXAMS))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
