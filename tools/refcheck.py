# -*- coding: utf-8 -*-
"""R1120: 三个参考校验器的公共部分抽成 tools/refcheck.py。

公共能力：
  · section_lines(text, keyword)  —— 取「### 含 keyword」到下一个同级/更高级标题之间的行
  · table_rows(seg)               —— 解析 markdown 表格的数据行（跳过表头与分隔线）
  · selftest_blank_cell(...)      —— 通用自检：把某行某列清空，要求 scan 报错
  · report(problems, ok_msg)      —— 统一输出与返回码

每个具体校验器只提供 scan(path) 的规则部分。
"""
import io, os

def section_lines(text, keyword, level=3):
    """取 `### 含 keyword` 到下一个同级或更高级标题之间的行。"""
    want = "#" * level + " "
    stop = "#" * level
    lines = text.split("\n")
    out = []
    inside = False
    for ln in lines:
        if ln.startswith(want) and keyword in ln:
            inside = True
            continue
        if inside:
            if ln.startswith(stop):
                break
            out.append(ln)
    return out


def table_rows(seg_lines, min_cols=2):
    """解析表格数据行，跳过表头、分隔线与「项」这类表头词。"""
    rows = []
    for ln in seg_lines:
        if not ln.startswith("|"):
            continue
        cols = [c.strip() for c in ln.strip().strip("|").split("|")]
        if len(cols) < min_cols:
            continue
        if set(cols[0]) <= set("-: "):
            continue
        if cols[0] in (u"项", u"标记", u"编号", u"命令", u"闸门"):
            continue
        rows.append(cols)
    return rows


def blank_cell_selftest(ref_path, scan_fn, marker, col=-2):
    """通用自检：把含 marker 的那行、倒数第 |col| 列清空，要求 scan_fn 报错。"""
    import tempfile
    text = io.open(ref_path, encoding="utf-8").read()
    lines = text.split("\n")
    hit = False
    for i, ln in enumerate(lines):
        if ln.startswith("|") and marker in ln:
            cells = ln.split("|")
            if len(cells) >= abs(col) + 1:
                cells[col] = " "
                lines[i] = "|".join(cells)
                hit = True
                break
    if not hit:
        print(u"FAIL: 找不到含「%s」的行，无法自检" % marker)
        return 1
    bad = "\n".join(lines)
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        problems = scan_fn(tmp)
        detected = len(problems) > 0
    finally:
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— 删掉关键内容时确实报错")
        return 0
    print(u"FAIL: 删掉关键内容却未被检出")
    return 1


def report(problems, ok_msg, title):
    try:
        import sys
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    print(u"%s：问题 %d" % (title, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: " + ok_msg)
    return 0


def _ranges(src):
    """从源码里提取 [lo, hi) 区间对（成对十六进制字面量 + 比较运算符）。"""
    import re
    lits = [(m.start(), m.end(), m.group(0)) for m in re.finditer(r"0x[0-9A-Fa-f]{6,8}", src)]
    out = []
    for i in range(len(lits) - 1):
        p1, e1, t1 = lits[i]
        p2, e2, t2 = lits[i + 1]
        between = src[e1:p2]
        if len(between) > 60:
            continue
        if ("<" not in between) and (">" not in between):
            continue
        try:
            v1 = int(t1, 16)
            v2 = int(t2, 16)
        except ValueError:
            continue
        lo, hi = (v1, v2) if v1 < v2 else (v2, v1)
        if hi - lo <= 0x10000:
            out.append((lo, hi, t1, t2))
    return out


def covers_offset(src, offset_text):
    """判断 offset_text 是否被源码覆盖（字面出现，或落在某个范围表达式内）。"""
    try:
        v = int(offset_text, 16)
    except ValueError:
        return False, u"不是合法十六进制"
    if offset_text.lower() in src.lower():
        return True, u"字面出现"
    for lo, hi, t1, t2 in _ranges(src):
        if lo <= v < hi:
            return True, u"落在区间 %s..%s" % (t1, t2)
    return False, u"既无字面也无区间覆盖"
