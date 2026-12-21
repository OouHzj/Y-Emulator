# -*- coding: utf-8 -*-
"""tools/assert_probe.py —— 「恒真/恒假断言」静态探针（R1426）

动机
----
R1415 我写过 `chk("L5 ...", (long long)1, 1);` —— 恒真，永远绿。
**一个恒真的断言不是断言，是装饰。** 这类东西静态可查。

判据
----
在 `src/main.cpp` 里找 `chk*(` 调用，取**被测表达式**（第 2 个实参）：
若它化简后就是整数字面量（可带 `(long long)` 强制转换），
则该断言恒真/恒假 —— 无论代码怎么改都不会红。

白名单：极少数**故意**校验常量表的断言（例如"常量为 32767 时钳制应返回 32767"），
必须写明理由。

用法
----
    python tools/assert_probe.py
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAIN = os.path.join(REPO, "src", "main.cpp")

# R1604: 扩展到所有考卷文件 —— 只扫 main.cpp 会漏掉 nds_3d_exam.cpp
# R1775: 同步纳入 src/exams/*.cpp（从 main.cpp 拆出的独立考卷单元）
def _scan_files():
    files = [MAIN]
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    core = os.path.join(root, "src", "core")
    if os.path.isdir(core):
        for n in sorted(os.listdir(core)):
            if n.endswith("_exam.cpp"):
                files.append(os.path.join(core, n))
    exams = os.path.join(root, "src", "exams")
    if os.path.isdir(exams):
        for n in sorted(os.listdir(exams)):
            if n.endswith(".cpp"):
                files.append(os.path.join(exams, n))
    return files


SCAN_FILES = _scan_files()

CALL_RE = re.compile(r"\bchk[A-Za-z]*\s*\(")
# 被测表达式 = 第 2 个实参；若它是「可选 (long long) + 数字」，就是字面量
LITERAL_RE = re.compile(r"^\s*(?:\(long long\)\s*)?(-?\d+)\s*$")

# 「恒假」白名单：故意的响亮失败（如“前置条件不成立就必须红”）
WHITELIST_ALWAYS_FAIL = {
    "J56 单类执行仍可用 = 42":
        u"类解析失败时故意报红（-99999≠ 42），让前置条件失败可见",
}


def _split_args(text, start):
    """从 start（左括号后一位）起按顶层逗号切参数，返回 (列表, 右括号位置)。"""
    depth = 0
    args = []
    cur = []
    i = start
    while i < len(text):
        ch = text[i]
        if ch in "([{":
            depth += 1
            cur.append(ch)
        elif ch in ")]}":
            if depth == 0:
                args.append("".join(cur))
                return args, i
            depth -= 1
            cur.append(ch)
        elif ch == "," and depth == 0:
            args.append("".join(cur))
            cur = []
        else:
            cur.append(ch)
        i += 1
    return args, -1


def candidates():
    out = []
    for path in SCAN_FILES:
        if not os.path.exists(path):
            continue
        text = io.open(path, encoding="utf-8", errors="replace").read()
        base = os.path.basename(path)
        for m in CALL_RE.finditer(text):
            args, _end = _split_args(text, m.end())
            if len(args) < 3:
                continue
            got = args[1].strip()
            if not LITERAL_RE.match(got):
                continue
            line = text.count("\n", 0, m.start()) + 1
            name = args[0].strip().strip('"')[:60]
            want = args[2].strip()
            out.append((base, line, name, got, want))
    return out


def _bool_expr_issues(expr):
    """R1604: 检查 2 参数 Chk 的布尔表达式是否恒真。"""
    e = expr.strip()
    bad = []
    if "sizeof" in e and re.search(r"sizeof\s*\([^)]*\)\s*[=!<>]", e):
        bad.append(u"sizeof 是编译期常量，比较恒定")
    m = re.match(r"^\s*(?:\(long long\)\s*)?(-?\d+)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)\s*$", e)
    if m:
        a, op, b = int(m.group(1)), m.group(2), int(m.group(3))
        val = {"==": a == b, "!=": a != b, ">=": a >= b, "<=": a <= b,
               ">": a > b, "<": a < b}[op]
        bad.append(u"字面量比较恒为 %s" % ("真" if val else "假"))
    if re.search(r">=\s*0\s*$", e):
        bad.append(u"表达式以 >= 0 结尾（整型恒真）")
    if re.search(r"<=\s*0\s*$", e):
        bad.append(u"表达式以 <= 0 结尾（整型恒真）")
    return bad


def bool_candidates():
    """R1604: 收集 2 参数 Chk（name, boolExpr）中的恒真。"""
    out = []
    for path in SCAN_FILES:
        if not os.path.exists(path):
            continue
        text = io.open(path, encoding="utf-8", errors="replace").read()
        base = os.path.basename(path)
        for m in CALL_RE.finditer(text):
            args, _end = _split_args(text, m.end())
            if len(args) != 2:
                continue
            line = text.count("\n", 0, m.start()) + 1
            name = args[0].strip().strip('"')[:60]
            expr = args[1].strip()
            for why in _bool_expr_issues(expr):
                out.append((base, line, name, expr[:70], why))
    return out


def classify():
    """返回 (tautologies, always_fail_unjustified)。
    tautology = 被测字面量 == 期望值 （恒真，永远不会红）
    always_fail = 被测字面量 != 期望值 且不在白名单（永远红，但没写理由）
    """
    taut = []
    afail = []
    for _f, line, name, got, want in candidates():
        # ★ R1426 修：`got` 可能带 `(long long)` 强制转换 ⇒ 先抽数字再 int()
        mg = LITERAL_RE.match(got)
        if not mg:
            continue
        try:
            g = int(mg.group(1))
        except ValueError:
            continue
        try:
            w = int(want)
        except ValueError:
            continue
        if g == w:
            taut.append((_f, line, name, got, want))
        elif name not in WHITELIST_ALWAYS_FAIL:
            afail.append((_f, line, name, got, want))
    return taut, afail


def probe():
    return candidates()


def run():
    taut, afail = classify()
    bbool = bool_candidates()
    ok = (len(taut) == 0 and len(afail) == 0 and len(bbool) == 0)
    detail = u"断言探针：恒真 %d · 无理由恒假 %d · 布尔恒真 %d" % (
        len(taut), len(afail), len(bbool))
    return (ok, detail)


def main():
    taut, afail = classify()
    bbool = bool_candidates()
    if bbool:
        print(u"【布尔恒真】%d 处（表达式永远为真，不可能红）：" % len(bbool))
        for _f, line, name, expr, why in bbool:
            print(u"  %s:%d  %s  「%s」" % (_f, line, expr, name))
            print(u"      原因：%s" % why)
        return 1
    if not taut and not afail:
        print(u"断言探针：无恒真断言，无未登记的恒假断言")
        return 0
    if taut:
        print(u"【恒真】%d 处（被测字面量 == 期望，永远不会红）：" % len(taut))
        for _f, line, name, got, want in taut:
            print(u"  main.cpp:%d  被测=%s 期望=%s  「%s」" % (line, got, want, name))
    if afail:
        print(u"【无理由恒假】%d 处：" % len(afail))
        for _f, line, name, got, want in afail:
            print(u"  main.cpp:%d  被测=%s 期望=%s  「%s」" % (line, got, want, name))
    return 1


if __name__ == "__main__":
    sys.exit(main())
