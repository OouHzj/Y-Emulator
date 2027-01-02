# -*- coding: utf-8 -*-
"""R1371 探针：存档字段完整性 —— 找出「成员声明了但没进存档」的字段。

**动机**：R1370 里 `Reset()` 漏清新字段导致考卷跨测试累计。
存档（`SerializeState`）是同一类问题的更严重后果：**漏存字段 ⇒ 读档后状态错乱**。

**做法**：
  1. 解析 `*.h` 里各核结构体的成员声明（`u8/u16/u32/bool/int/数组`）
  2. 解析同核 `SerializeState` 里出现过的字段名
  3. 差集 = 「声明了但没进存档」的候选

**口径（避免误报）**：
  · 只扫有 `SerializeState` 的核
  · 跳过明显不需要存的：`rom`/`romPath`/`title`/`fb*`（帧缓冲）/`*Cheat*`/静态常量
  · 只报「≥2 处赋值」的字段（真正有状态的）

用法：`python tools/save_field_probe.py [--core X] [--json]`
"""
import io
import json
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE = os.path.join(REPO, "src", "core")

# 有存档的核（头文件 → cpp）
CORES = {
    "nds":   ("nds.h",   "nds_state.cpp"),
    "gba":   ("gba.h",   "state_simple.cpp"),
    "gb":    ("gb.h",    "state_simple.cpp"),
    "nes":   ("nes.h",   "state_simple.cpp"),
    "md":    ("md.h",    "md.cpp"),
    "pce":   ("pce.h",   "state_simple.cpp"),
    "wsc":   ("wsc.h",   "state_simple.cpp"),
    "sfc":   ("sfc.h",   "sfc.cpp"),
    "n64":   ("n64.h",   "n64.cpp"),
    "ss":    ("ss.h",    "ss.cpp"),
    "sms":   ("sms.h",   "sms.cpp"),
    "msx":   ("msx.h",   "msx.cpp"),
    "zx":    ("zx.h",    "zx.cpp"),
    "cps1":  ("cps1.h",  "cps1.cpp"),
    "cps2":  ("cps2.h",  "cps2.cpp"),
    "neogeo": ("neogeo.h", "neogeo.cpp"),
    "psx":   ("psx.h",   "psx.cpp"),
    "ngp":   ("ngp.h",   "ngp.cpp"),
    "vb":    ("vb.h",    "vb.cpp"),
    "psp":   ("psp.h",   "psp.cpp"),
}

# 不需要进存档的字段（正则）
SKIP = re.compile(
    r'^(rom|romPath|title|romCopy_|romData|rdram_|fb|fbWsc|fbMd|fbSfc|fbNds|fbGba|'
    r'fbPce|fbSs|fbNeo|fbCps|cheat|Cheat|sram|Sram|SRAM|'
    r'k[A-Z]|s_|g_)', re.I)

SKIP_CONTAINS = ("cheat", "Cheat", "CheatMem", "path", "Path", "title", "Title")


def strip_comments(text):
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == '/' and i + 1 < n and text[i + 1] == '/':
            while i < n and text[i] != '\n':
                out.append(' ')
                i += 1
            continue
        if c == '/' and i + 1 < n and text[i + 1] == '*':
            i += 2
            while i < n:
                if text[i] == '*' and i + 1 < n and text[i + 1] == '/':
                    out.append('  ')
                    i += 2
                    break
                out.append('\n' if text[i] == '\n' else ' ')
                i += 1
            continue
        out.append(c)
        i += 1
    return ''.join(out)


# ★ R1372b：只认基础类型 —— 复合类型（Z80/MdAudio 等）整块进存档，子成员不算独立字段
BASIC_TYPES = ('u8', 'u16', 'u32', 'u64', 's8', 's16', 's32', 's64',
               'bool', 'int', 'short', 'long', 'double', 'float', 'char',
               'unsigned', 'signed', 'size_t')
MEMBER_RE = re.compile(
    r'^\s*(?:static\s+)?(?:const\s+)?'
    r'(' + '|'.join(BASIC_TYPES) + r')\s+'
    r'([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:=[^;]*)?;', re.M)


def probe_core(cid, hdr, cpp):
    hp = os.path.join(CORE, hdr)
    cp = os.path.join(CORE, cpp)
    if not os.path.exists(hp) or not os.path.exists(cp):
        return None
    htext = strip_comments(io.open(hp, encoding="utf-8", errors="replace").read())
    ctext = strip_comments(io.open(cp, encoding="utf-8", errors="replace").read())

    # ★ R1376：类名表（用于锚定存档函数 —— state_simple.cpp 里有 5 个核的存档）
    ALIAS_ALL = {"gba": "GBA", "gb": "GB", "nes": "NES", "md": "MD", "pce": "PCE",
                 "wsc": "WSC", "sfc": "SFC", "n64": "N64Core", "ss": "SS",
                 "sms": "SMS", "msx": "MSX", "zx": "ZX", "cps1": "CPS1",
                 "cps2": "CPS2", "neogeo": "NeoGeo", "psx": "PSX", "nds": "NDS", "ngp": "NGP", "vb": "VB", "psp": "PSP"}
    cls_name = ALIAS_ALL.get(cid, cid.upper())

    # 存档函数体（★ 必须锚定类名，否则会读到同文件里别的核的存档）
    m = re.search(r'\b' + re.escape(cls_name) + r'::SerializeState\s*\([^)]*\)\s*\{', ctext)
    if not m:
        # 找不到存档函数 ⇒ 返回特殊标记，**不要**把全部成员算成"未存"
        return {"core": cid, "members": 0, "in_save": 0, "missing": [],
                "note": "无 SerializeState（%s）" % cpp}
    depth = 1
    i = m.end()
    while i < len(ctext) and depth > 0:
        if ctext[i] == '{':
            depth += 1
        elif ctext[i] == '}':
            depth -= 1
        i += 1
    body = ctext[m.end():i - 1]

    # ★ R1374：只取**目标结构体**的成员（嵌套小结构的成员不算）
    #   找到与核同名的 struct/class 的 { } 范围，只在这个范围内扫成员。
    target = cid.upper() if cid != "neogeo" else "NEOGEO"
    # 允许的名字（有些核类名与 cid 不同）
    ALIAS = {"gba": "GBA", "gb": "GB", "nes": "NES", "md": "MD", "pce": "PCE",
             "wsc": "WSC", "sfc": "SFC", "n64": "N64Core", "ss": "SS",
             "sms": "SMS", "msx": "MSX", "zx": "ZX", "cps1": "CPS1",
             "cps2": "CPS2", "neogeo": "NeoGeo", "psx": "PSX", "nds": "NDS"}
    cls = ALIAS.get(cid, target)
    m0 = re.search(r'\b(?:struct|class)\s+' + re.escape(cls) + r'\b[^;{]*\{', htext)
    if m0:
        depth = 1
        i2 = m0.end()
        while i2 < len(htext) and depth > 0:
            if htext[i2] == '{':
                depth += 1
            elif htext[i2] == '}':
                depth -= 1
            i2 += 1
        scan_text = htext[m0.end():i2 - 1]
    else:
        scan_text = htext          # 找不到就退回全文（保守）

    # ★ R1375：只在**花括号深度 0** 处匹配成员 —— 排除内联函数体里的局部变量
    #   （`int o1 = FmOpOut(...)` 这种是函数的局部变量，不是类成员）
    top_parts = []
    depth = 0
    seg_start = 0
    for i3, ch in enumerate(scan_text):
        if ch == '{':
            if depth == 0:
                top_parts.append(scan_text[seg_start:i3])   # 把 `{` 之前的顶层文本收进来
            depth += 1
        elif ch == '}':
            depth -= 1
            if depth == 0:
                seg_start = i3 + 1
        elif ch == ';' and depth == 0:
            top_parts.append(scan_text[seg_start:i3 + 1])
            seg_start = i3 + 1
    top_text = "\n".join(top_parts)

    members = []
    for mm in MEMBER_RE.finditer(top_text):
        nm = mm.group(2)
        if SKIP.match(nm):
            continue
        if any(s in nm for s in SKIP_CONTAINS):
            continue
        members.append(nm)

    # ★ R1372：表驱动存档 —— 同文件里 `add(&m.field` / `add(m.field` 形式的字段也算已存
    table_fields = set()
    for mm in re.finditer(r'\badd\s*\(\s*&?\s*m\.([A-Za-z_]\w*)', ctext):
        table_fields.add(mm.group(1))

    # ★ R1381：扣除「有理由不补」的字段（清单见 tools/save_ignore.py）
    try:
        sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
        import save_ignore as _si
    except Exception:
        _si = None

    missing = []
    ignored_n = 0
    for nm in sorted(set(members)):
        if nm in table_fields:
            continue
        if not re.search(r'\b' + re.escape(nm) + r'\b', body):
            if _si is not None and _si.is_ignored(cid, nm):
                ignored_n += 1
                continue
            missing.append(nm)
    return {"core": cid, "members": len(set(members)),
            "in_save": len(set(members)) - len(missing) - ignored_n,
            "missing": missing, "ignored": ignored_n}


def main():
    argv = sys.argv[1:]
    as_json = "--json" in argv
    only = None
    if "--core" in argv:
        i = argv.index("--core")
        if i + 1 < len(argv):
            only = argv[i + 1]

    results = []
    for cid, (hdr, cpp) in sorted(CORES.items()):
        if only and cid != only:
            continue
        r = probe_core(cid, hdr, cpp)
        if r:
            results.append(r)

    if as_json:
        print(json.dumps(results, ensure_ascii=False, indent=2))
        return 0

    print("%-8s %8s %8s %8s" % ("核", "成员", "已存", "未存"))
    print("-" * 40)
    total_missing = 0
    for r in results:
        print("%-8s %8d %8d %8d" % (r["core"], r["members"], r["in_save"], len(r["missing"])))
        total_missing += len(r["missing"])
    print()
    for r in results:
        if not r["missing"]:
            continue
        print("[%s] 未进存档的候选（%d）：" % (r["core"], len(r["missing"])))
        for nm in r["missing"]:
            print("   ", nm)
        print()
    print("合计未存候选：%d" % total_missing)
    return 0


if __name__ == "__main__":
    sys.exit(main())
