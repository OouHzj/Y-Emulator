# -*- coding: utf-8 -*-
"""tools/width_probe.py —— 「计数器宽度不够」静态探针（R1411）

动机
----
R1409 在 NES 里挖到：`u8 frameCtr` 却与 **7457** 比较 ⇒ 帧序列器从未运行。
这不是笔误，而是一整类缺陷：**计数器的声明宽度 < 它被比较的常量**。
静态就能查出来，不该靠运气。

判据
----
1. 从 `src/core/*.h` 收集 `(类型, 成员名)`；支持 `u8 a = 0, b = 0;` 这种逗号分组。
2. 从 `src/core/*.cpp` 找 `NAME <op> CONST`（>= > == != <= <）。
3. 若 `CONST > 该类型最大值` ⇒ **候选**（比较永远/永不成立）。
4. 只保留**名字在全库里唯一声明**的成员（避免同名不同核的假阳性）。
5. 白名单：确实靠无符号回绕做比较的少数几处。

用法
----
    python tools/width_probe.py
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE = os.path.join(REPO, "src", "core")

TYPE_MAX = {
    "u8": 255, "s8": 127,
    "u16": 65535, "s16": 32767,
    "u32": 0xFFFFFFFF, "s32": 0x7FFFFFFF,
    "u64": (1 << 64) - 1, "s64": (1 << 63) - 1,
    "bool": 1,
}

DECL_RE = re.compile(r"\b(u8|u16|u32|u64|s8|s16|s32|s64|bool)\s+([A-Za-z_][^;{}()]*);")
CMP_RE = re.compile(r"\b([A-Za-z_]\w*)\s*(>=|>|==|!=|<=|<)\s*(0[xX][0-9A-Fa-f]+|\d+)")

# 明确「无符号回绕就是这个意思」的少数几处
WHITELIST = {
    # 帧计数器故意按 0xFFFF 掩码回绕（无实际比较）
}


def collect_decls():
    """返回 {name: (type, file)}，并统计重名。"""
    seen = {}
    dup = set()
    for fn in sorted(os.listdir(CORE)):
        if not fn.endswith(".h"):
            continue
        p = os.path.join(CORE, fn)
        t = io.open(p, encoding="utf-8", errors="replace").read()
        for m in DECL_RE.finditer(t):
            ty = m.group(1)
            body = m.group(2)
            for part in body.split(","):
                part = part.strip()
                nm = re.match(r"([A-Za-z_]\w*)", part)
                if not nm:
                    continue
                name = nm.group(1)
                if name in seen:
                    dup.add(name)
                else:
                    seen[name] = (ty, fn)
    for d in dup:
        seen.pop(d, None)
    return seen, dup


LOCAL_DECL_RE = re.compile(
    r"\b(?:const\s+)?(?:u8|u16|u32|u64|s8|s16|s32|s64|bool|int|unsigned|long|short|char|auto|size_t|int8_t|uint8_t|int16_t|uint16_t|int32_t|uint32_t|int64_t|uint64_t)\s+([A-Za-z_]\w*)\s*(?:=|;|,|\))")


def _locals_in(text):
    """该文件里被当作局部/成员声明过的名字集合。"""
    names = set()
    for m in LOCAL_DECL_RE.finditer(text):
        names.add(m.group(1))
    return names


def candidates():
    decls, _dup = collect_decls()
    out = []
    for fn in sorted(os.listdir(CORE)):
        if not fn.endswith(".cpp"):
            continue
        p = os.path.join(CORE, fn)
        text = io.open(p, encoding="utf-8", errors="replace").read()
        locals_here = _locals_in(text)          # ★ v2：同文件里的局部同名声明 ⇒ 跳过
        lines = text.split("\n")
        for ln_no, line in enumerate(lines, 1):
            for m in CMP_RE.finditer(line):
                name, op, lit = m.group(1), m.group(2), m.group(3)
                if name not in decls:
                    continue
                if name in locals_here:
                    continue
                if name in WHITELIST:
                    continue
                ty, hfile = decls[name]
                mx = TYPE_MAX.get(ty)
                if mx is None:
                    continue
                try:
                    val = int(lit, 0)
                except ValueError:
                    continue
                if op in (">=", ">"):
                    bad = val > mx
                elif op in ("<", "<="):
                    bad = False          # 小值比较不会因宽度失效
                elif op == "==":
                    bad = val > mx
                else:                    # !=
                    bad = val > mx
                if bad:
                    out.append((fn, ln_no, ty, hfile, name, op, val, mx))
    return out


def probe():
    return candidates()


def run():
    cs = candidates()
    detail = u"宽度探针：扫描 %d 个核源码 · 候选 %d 处" % (
        len([f for f in os.listdir(CORE) if f.endswith(".cpp")]), len(cs))
    return (len(cs) == 0, detail)


def main():
    cs = candidates()
    if not cs:
        print(u"宽度探针：未发现「声明宽度 < 比较常量」的位置")
        return 0
    print(u"宽度探针：发现 %d 处「声明宽度 < 比较常量」（这类比较永远/永不成立）" % len(cs))
    for fn, ln, ty, hfile, name, op, val, mx in cs:
        print(u"  %s:%d  %s %s = %d  (max %d, 声明于 %s)" % (fn, ln, ty, name, val, mx, hfile))
        print(u"      代码：%s" % u"%s %s %d" % (name, op, val))
    return 1


if __name__ == "__main__":
    sys.exit(main())
