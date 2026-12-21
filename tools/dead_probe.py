# -*- coding: utf-8 -*-
"""R1360: 死代码探针 `tools/dead_probe.py`（快版，无正则回溯）

**为什么**：R1358（PCE LFO 死字段）与 R1359（WSC 死参数）都是靠**手工统计标识符出现次数**
发现的。两次都命中真 bug ⇒ 把它做成工具。

**两种形态**：
  ① **死参数**：函数形参在函数体内出现次数 = 0
  ② **只写不读字段**：成员字段只有赋值/复位，从未被读取

**性能**：`find_functions` 用**逐字符花括号计数**定位函数体，
不使用带回溯的正则（原版在大文件上卡死超过 5 分钟）。

用法：`python tools/dead_probe.py [--json] [--min-body-lines N]`
"""
import io
import json
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CORE = os.path.join(REPO, "src", "core")

SKIP_DIRS = {"md_m68k_cpu"}        # 第三方 68K 内核：不扫（噪音大且非自研）


def strip_comments_and_strings(text):
    """把注释与字符串替换成空格，保持行号与长度不变。"""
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
        if c in ('"', "'"):
            q = c
            out.append(' ')
            i += 1
            while i < n and text[i] != q:
                if text[i] == '\\' and i + 1 < n:
                    out.append(' ')
                    i += 2
                    continue
                out.append('\n' if text[i] == '\n' else ' ')
                i += 1
            if i < n:
                out.append(' ')
                i += 1
            continue
        out.append(c)
        i += 1
    return ''.join(out)


WORD = re.compile(r'[A-Za-z_]\w*')


def find_functions(text, max_body_lines=400):
    """逐字符扫描：找 `名字 (...)` + `{`，用花括号计数定位函数体。
    返回 [(name, params_text, body, start_line)]"""
    res = []
    i = 0
    n = len(text)
    while i < n:
        # 找下一个 '{'
        j = text.find('{', i)
        if j < 0:
            break
        # 从 '{' 往回找匹配的 ')'（允许嵌套括号）
        k = j - 1
        depth = 0
        while k >= 0:
            c = text[k]
            if c == ')':
                depth += 1
            elif c == '(':
                depth -= 1
                if depth == 0:
                    break
            k -= 1
        if k < 0:
            i = j + 1
            continue
        # R1360: 参数文本必须止于最外层右括号 —— 否则 ") const" 会混进参数，
        #   split_params 把最后一段的名字解析成 "const"（被 KEYWORDS 吞掉），
        #   签名末尾的死参数就永远抓不到。
        rp = text.find(")", k + 1, j)
        if rp < 0:
            i = j + 1
            continue
        params = text[k + 1:rp]
        if "{" in params or "}" in params or ";" in params:
            i = j + 1
            continue
        # R1361: `)` 与 `{` 之间必须只有空白/const —— 否则是前向声明
        #   （extern 声明没有函数体，从 ")" 往前配对会把下一个函数的 "{" 配给它）
        mid = text[rp + 1:j]
        if re.search(r"[A-Za-z_]", re.sub(r"\bconst\b", "", mid)):
            i = j + 1
            continue
        # 函数名：从 '(' 往前的标识符
        m = None
        for mm in WORD.finditer(text, max(0, k - 200), k):
            m = mm
        if not m:
            i = j + 1
            continue
        name = m.group(0)
        # 前一个字符必须是空白/行首/成员符号（排除 "if (" 之类）
        pre = text[max(0, m.start() - 1):m.start()]
        if name in ("if", "for", "while", "switch", "return", "sizeof", "elif"):
            i = j + 1
            continue
        if pre and (pre.isalnum() or pre in ('_', ')')):
            i = j + 1
            continue
        # 函数体
        depth = 1
        p = j + 1
        while p < n and depth > 0:
            if text[p] == '{':
                depth += 1
            elif text[p] == '}':
                depth -= 1
            p += 1
        if depth != 0:
            i = j + 1
            continue
        body = text[j + 1:p - 1]
        if body.count('\n') <= max_body_lines:
            line = text.count('\n', 0, k) + 1
            res.append((name, params, body, line))
        i = p
    return res


def split_params(ptext):
    ptext = ptext.strip()
    if not ptext or ptext == 'void':
        return []
    out = []
    for p in ptext.split(','):
        p = p.strip()
        if not p:
            continue
        p = p.split('=')[0].strip()
        mm = re.search(r'([A-Za-z_]\w*)\s*(\[\s*\])?$', p)
        if mm:
            out.append(mm.group(1))
    return out


def probe_dead_params(paths):
    findings = []
    for path in paths:
        raw = io.open(path, encoding="utf-8", errors="replace").read()
        clean = strip_comments_and_strings(raw)
        for name, ptext, body, line in find_functions(clean):
            if body.count('\n') < 3:      # 桩函数跳过
                continue
            for p in split_params(ptext):
                cnt = len(re.findall(r'\b' + re.escape(p) + r'\b', body))
                if cnt == 0:
                    findings.append({
                        "kind": "dead-param",
                        "file": os.path.relpath(path, REPO).replace("\\", "/"),
                        "line": line,
                        "func": name,
                        "name": p,
                    })
    return findings


ASSIGN_RE = re.compile(r'\b[A-Za-z_]\w*\s*\.\s*([A-Za-z_]\w*)\s*(=[^=]|\+\+|--|\+=|-=|\|=|&=|\^=)')


def probe_write_only_fields(paths):
    """成员字段：`obj.field = ...` 出现 ≥2 次且从未被读取（不出现在任何非赋值位置）。"""
    findings = []
    for path in paths:
        if not path.endswith(".h"):
            continue
        raw = io.open(path, encoding="utf-8", errors="replace").read()
        clean = strip_comments_and_strings(raw)
        decls = set()
        for m in re.finditer(r'^\s*(?:u8|u16|u32|u64|s8|s16|s32|s64|int|bool|short|long|double|float|char|unsigned|signed|size_t|std::\w+)\s+([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:=[^;]*)?;', clean, re.M):
            decls.add(m.group(1))
        for f in sorted(decls):
            # 该字段名在整个文件里的出现次数（含声明）
            occ = re.findall(r'\b' + re.escape(f) + r'\b', clean)
            if len(occ) < 2:
                continue
            # 只统计 `xxx.f` 形式的出现
            uses = re.findall(r'\b[A-Za-z_]\w*\s*\.\s*' + re.escape(f) + r'\b', clean)
            if not uses:
                continue      # 裸字段（不是成员访问），跳过
            # 有没有非赋值使用？
            non_assign = 0
            for m in re.finditer(r'\b[A-Za-z_]\w*\s*\.\s*' + re.escape(f) + r'\b(?![^;]*=[^=])', clean):
                seg = clean[m.end():m.end() + 200]
                seg = seg.split(';')[0]
                if '=' in seg:
                    continue      # 是赋值目标
                non_assign += 1
            if non_assign == 0:
                findings.append({
                    "kind": "write-only-field",
                    "file": os.path.relpath(path, REPO).replace("\\", "/"),
                    "line": 0,
                    "func": "",
                    "name": f,
                })
    return findings


def main():
    argv = sys.argv[1:]
    as_json = "--json" in argv
    limit_kind = None
    if "--kind" in argv:
        i = argv.index("--kind")
        if i + 1 < len(argv):
            limit_kind = argv[i + 1]

    paths = []
    for root, dirs, files in os.walk(CORE):
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
        for fn in sorted(files):
            if fn.endswith(".cpp") or fn.endswith(".h"):
                paths.append(os.path.join(root, fn))
    paths.sort()

    findings = probe_dead_params(paths) + probe_write_only_fields(paths)
    if limit_kind:
        findings = [f for f in findings if f["kind"] == limit_kind]

    if as_json:
        print(json.dumps({"total": len(findings), "findings": findings},
                         ensure_ascii=False, indent=2))
        return 0

    print("死代码探针：扫描 %d 个文件，发现 %d 处" % (len(paths), len(findings)))
    print("-" * 78)
    by_kind = {}
    for f in findings:
        by_kind.setdefault(f["kind"], []).append(f)
    for kind in ("dead-param", "write-only-field"):
        lst = by_kind.get(kind, [])
        if not lst:
            continue
        print("[%s] %d 处" % (kind, len(lst)))
        for f in lst[:60]:
            loc = "%s:%d" % (f["file"], f["line"]) if f["line"] else f["file"]
            print("  %-46s %-18s %s" % (loc, f["func"], f["name"]))
        if len(lst) > 60:
            print("  …（还有 %d 处）" % (len(lst) - 60))
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
