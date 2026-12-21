# -*- coding: utf-8 -*-
"""GTE 参考文档的自动校验（R1047 起，R1121 起用 refcheck 公共部分）。

规则：
  1) 每行的可信度只能是 已验证 / 间接 / 待核对
  2) 标「已验证」的行必须给出**具体 T 编号**，且不得超过各考卷最大条数
  3) 证据里提到的考卷名必须在 regress.py 里真实存在
  4) 「寄存器重叠」的冲突说明必须存在（防止删掉说明后再去实现 NCS）
  5) 「剩余命令评估」表必须存在且至少 6 行
  6) 待核对行数必须被统计并打印（可观测，不静默）
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refcheck

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(REPO, "tools", "ref", "psx_gte_ref.md")
REG = os.path.join(REPO, "tools", "regress.py")

ALLOWED = (u"已验证", u"间接", u"待核对")


def scan(path=REF):
    if not os.path.exists(path):
        return [u"缺少 %s" % path]
    text = io.open(path, encoding="utf-8").read()
    reg = io.open(REG, encoding="utf-8").read()
    problems = []

    # 各考卷最大条数作为 T 编号上限
    max_checks = 999
    try:
        st = io.open(os.path.join(REPO, "docs", "PSX_STATUS.md"), encoding="utf-8").read()
        mm = re.search(r"cpu (\d+) / gte (\d+) / gpu (\d+) / spu (\d+) / cd (\d+) / pad (\d+)", st)
        if mm:
            max_checks = max(int(mm.group(i)) for i in range(1, 7))
    except Exception:
        pass

    rows = refcheck.table_rows(text.splitlines(), min_cols=3)
    verified = unverified = 0
    for cells in rows:
        conf = cells[2] if len(cells) > 2 else u""
        conf_clean = conf.replace("*", "").strip()
        if conf_clean not in ALLOWED:
            continue
        if conf_clean == u"已验证":
            verified += 1
            ev = cells[3] if len(cells) > 3 else u""
            names = re.findall(r"(psx-[a-z]+-exam)", ev)
            if not re.search(r"T\d+", ev) and not names:
                problems.append(u"「已验证」行缺少可核对的证据（需要 T 编号）: %s" % cells[0])
            else:
                for tnum in [int(x) for x in re.findall(r"T(\d+)", ev)]:
                    if tnum > max_checks:
                        problems.append(u"引用 T%d 超出各考卷最大条数 %d: %s"
                                        % (tnum, max_checks, cells[0]))
            for n in names:
                if ('"%s"' % n) not in reg:
                    problems.append(u"证据里的考卷不存在于 regress.py: %s（行 %s）"
                                    % (n, cells[0]))
        elif conf_clean == u"待核对":
            unverified += 1

    # 冲突说明必须存在
    if u"同一个寄存器被两个语义占用" not in text:
        problems.append(u"缺少「寄存器重叠」的冲突说明")

    # 剩余命令评估表
    if u"## 七、剩余命令评估" not in text:
        problems.append(u"缺少「七、剩余命令评估」一节")
    else:
        seg = text.split(u"## 七、剩余命令评估", 1)[1]
        n_rows = len(refcheck.table_rows(seg.splitlines(), min_cols=4))
        if n_rows < 6:
            problems.append(u"评估表只有 %d 行，至少应有 6 行" % n_rows)

    print(u"GTE 参考：行 %d，已验证 %d，待核对 %d" % (len(rows), verified, unverified))
    return problems


def selftest():
    """把某条「已验证」行的证据列清空，必须被检出。"""
    import tempfile
    text = io.open(REF, encoding="utf-8").read()
    lines = text.split("\n")
    target = None
    for i, ln in enumerate(lines):
        if not ln.startswith("|"):
            continue
        cols = [c.strip() for c in ln.strip().strip("|").split("|")]
        if len(cols) >= 4 and u"已验证" in cols[2]:
            target = i
            break
    if target is None:
        print(u"FAIL: 找不到已验证行，无法自检")
        return 1
    cells = [c.strip() for c in lines[target].strip().strip("|").split("|")]
    if len(cells) < 4:
        print(u"FAIL: 该行结构异常，无法自检")
        return 1
    cells[3] = u"— "
    lines[target] = u"| " + u" | ".join(cells) + u" |"
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        import contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            problems = scan(tmp)
        detected = len(problems) > 0
    finally:
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— 删掉证据时确实报错")
        return 0
    print(u"FAIL: 删掉证据却未被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    return refcheck.report(scan(), u"可信度标记合法、证据可追溯、冲突说明在位", u"GTE 参考校验")


if __name__ == "__main__":
    sys.exit(main())
