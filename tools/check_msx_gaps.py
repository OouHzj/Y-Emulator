# -*- coding: utf-8 -*-
"""R1148: MSX.md 的「缺口」表必须有具体理由，且不能与「能做什么」表矛盾。

规则：
  1) 缺口表每行的原因至少 15 个字
  2) 原因不得是空话（"未开始""同上""需要文档"这类，必须说清缺什么文档/什么规格）
  3) **交叉一致**：缺口里点名的功能，不得在「能做什么」表里被标 ✅
     —— 一条「PSG 未实现」和一条「PSG ✅」同时存在，就是自相矛盾
  4) 缺口表不许为空

证伪：① 把某条原因改成"未开始" → 必须报；② 造一条与 ✅ 冲突的缺口 → 必须报。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "MSX.md")

VAGUE = (u"未开始", u"同上", u"需要文档", u"需要资料", u"待补", u"暂时不做")
MIN_LEN = 15

# 允许"缺口"与"已实现的相邻能力"共存的情形：缺口名子串 -> 为什么它仍是缺口
COEXIST = {
    u"PSG 的 15 种包络形状":
        u"包络形状表是 PSG 的一个子侧面，三通道发声已实现，15 种折线未核实",
    u"VDP 帧中断的精确时序":
        u"端口协议已实现，中断时序是独立的时序问题，未核实",
}


def _tables(path):
    blocks = []
    cur = []
    in_fence = False
    for ln in io.open(path, encoding="utf-8").read().split("\n"):
        st = ln.lstrip()
        if st.startswith("```") or st.startswith("~~~"):
            in_fence = not in_fence
            cur = []
            continue
        if in_fence:
            continue
        if ln.strip().startswith("|"):
            cur.append(ln)
        else:
            if len(cur) >= 2:
                blocks.append(cur)
            cur = []
    if len(cur) >= 2:
        blocks.append(cur)
    return blocks


def _cells(ln):
    t = ln.strip()
    if t.startswith("|"):
        t = t[1:]
    if t.endswith("|"):
        t = t[:-1]
    return [c.strip() for c in re.split(r"(?<!\\)\|", t)]


def collect(path=DOC):
    problems = []
    if not os.path.exists(path):
        return [u"MSX.md 不存在"]

    caps = []      # 能做什么：(名称, 状态)
    gaps = []      # 缺口：(名称, 原因)
    for block in _tables(path):
        head = _cells(block[0])
        if u"缺口" in head and u"原因" in head:
            for ln in block[1:]:
                c = _cells(ln)
                if len(c) < 2 or set(c[0]) <= set("-: "):
                    continue
                gaps.append((c[0], c[1]))
        elif u"能力" in head and u"状态" in head:
            for ln in block[1:]:
                c = _cells(ln)
                if len(c) < 2 or set(c[0]) <= set("-: "):
                    continue
                caps.append((c[0], c[1]))

    if not gaps:
        problems.append(u"没有找到「缺口/原因」表")

    for name, reason in gaps:
        if len(reason) < MIN_LEN:
            problems.append(u"缺口「%s」原因太短（%d 字）：%r" % (_strip(name), len(reason), reason))
        for v in VAGUE:
            rs = reason.strip()
            if rs == v:
                problems.append(u"缺口「%s」原因是空话：%r" % (_strip(name), reason))
                break
            if rs.startswith(v + u"：") or rs.startswith(v + u":"):
                tail = rs[len(v) + 1:].strip()
                if len(tail) < 10:
                    problems.append(u"缺口「%s」只说「%s」没给理由" % (_strip(name), v))
                break

    # ③ 交叉一致：缺口里的关键词不能出现在 ✅ 能力行里
    ok_caps = [n for n, st in caps if u"✅" in st]
    for name, _r in gaps:
        key = _strip(name)
        # 取最长的中文/字母片段作为关键词
        words = re.findall(r"[A-Za-z0-9][A-Za-z0-9 ]{2,}|[\u4e00-\u9fff]{2,}", key)
        for w in words:
            w = w.strip()
            if len(w) < 3:
                continue
            for cap in ok_caps:
                if w in _strip(cap):
                    # 允许「子侧面」共存，但必须显式声明
                    if not any(k in key for k in COEXIST):
                        problems.append(u"缺口「%s」与能力「%s」都提到「%s」——一个说缺、一个说已实现"
                                        % (key, _strip(cap), w))
                    break
    # ⑥ FAQ：至少 3 条，每条答案 >= 40 字且要有可核对的东西（反引号名或数字）
    _text_all = io.open(path, encoding="utf-8").read()
    _faq = re.search(r"##\s*\S*FAQ(.+?)(?=\n##\s|\Z)", _text_all, re.S)
    if not _faq:
        problems.append(u"缺少 FAQ 段落")
    else:
        _body = _faq.group(1)
        _qs = re.findall(r"###\s*Q\d*[：:]\s*(.+?)\n\n(.+?)(?=\n###|\Z)", _body, re.S)
        if len(_qs) < 3:
            problems.append(u"FAQ 只有 %d 条（至少 3 条）" % len(_qs))
        for _qt, _ans in _qs:
            _a = _ans.strip()
            if len(_a) < 40:
                problems.append(u"FAQ「%s」答案太短（%d 字）" % (_qt.strip()[:20], len(_a)))
            elif not (re.search(r"`[^`]+`", _a) or re.search(r"\d", _a)):
                problems.append(u"FAQ「%s」答案没有可核对的东西（无反引号名/数字）" % _qt.strip()[:20])

    # ⑤ 考卷条数不许漂移（与 --msx-exam 实跑比对）
    try:
        import subprocess
        _exe = os.path.join(REPO, "build", "hmds.exe")
        if os.path.exists(_exe):
            _r = subprocess.run([_exe, "--msx-exam"], cwd=REPO, capture_output=True, timeout=120)
            _t = (_r.stdout or b"").decode("utf-8", "replace")
            _m = re.search(r"MSX1 考卷: PASS (\d+) / FAIL", _t)
            if _m:
                _actual = int(_m.group(1))
                _text = io.open(path, encoding="utf-8").read()
                for _pat, _label in [
                    (r"有考卷（(\d+) 条）", u"能力表"),
                    (r"--msx-exam\s+# (\d+) 条考卷", u"用法示例"),
                ]:
                    _mm = re.search(_pat, _text)
                    if not _mm:
                        problems.append(u"找不到「%s」里的考卷数" % _label)
                    elif int(_mm.group(1)) != _actual:
                        problems.append(u"「%s」写 %s 条，实跑 %d 条"
                                        % (_label, _mm.group(1), _actual))
    except Exception as _e:
        problems.append(u"考卷数比对失败: %s" % _e)

    # ④ 共存豁免不能是僵尸
    gap_names = [_strip(n) for n, _r in gaps]
    for k, why in COEXIST.items():
        if not any(k in n for n in gap_names):
            problems.append(u"共存豁免「%s」指向的缺口不存在" % k)
        elif len(why) < 12:
            problems.append(u"共存豁免「%s」理由太短" % k)

    return problems


def _strip(t):
    return re.sub(r"[*`]", "", t).strip()


def scan():
    problems = collect()
    print(u"MSX 缺口检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每条缺口都有具体理由，且与「能做什么」表不矛盾")
    return 0


def selftest():
    import tempfile
    text = io.open(DOC, encoding="utf-8").read()
    ok1 = ok2 = False

    # ① 原因改成空话
    lines = text.split("\n")
    for i, ln in enumerate(lines):
        if ln.startswith(u"| **磁盘"):
            parts = _cells(ln)
            lines[i] = u"| %s | 未开始 |" % parts[0]
            break
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        ok1 = any(u"空话" in p for p in collect(tmp))
    finally:
        os.remove(tmp)

    # ② 造一条与 ✅ 冲突的缺口
    lines2 = text.split("\n")
    for i, ln in enumerate(lines2):
        if ln.startswith(u"| 缺口 |"):
            lines2.insert(i + 2, u"| **PSG（AY-3-8910）三通道** | 完全没做，缺文档 |")
            break
    fd2, tmp2 = tempfile.mkstemp(suffix=".md")
    os.close(fd2)
    io.open(tmp2, "w", encoding="utf-8").write("\n".join(lines2))
    try:
        ok2 = any(u"一个说缺" in p for p in collect(tmp2))
    finally:
        os.remove(tmp2)

    # ③ 考卷条数改错 → 必须检出
    ok3 = False
    lines3 = text.split("\n")
    for i, ln in enumerate(lines3):
        if u"有考卷（" in ln:
            import re as _re3
            lines3[i] = _re3.sub(r"有考卷（\d+ 条）", u"有考卷（999 条）", ln)
            break
    fd3, tmp3 = tempfile.mkstemp(suffix=".md")
    os.close(fd3)
    io.open(tmp3, "w", encoding="utf-8").write("\n".join(lines3))
    try:
        probs3 = collect(tmp3)
        ok3 = any(u"实跑" in p for p in probs3)
    finally:
        os.remove(tmp3)

    # ④ 删掉 FAQ → 必须检出
    ok4 = False
    _cut = text.find(u"## 四、FAQ")
    if _cut > 0:
        fd4, tmp4 = tempfile.mkstemp(suffix=".md")
        os.close(fd4)
        io.open(tmp4, "w", encoding="utf-8").write(text[:_cut])
        try:
            probs4 = collect(tmp4)
            ok4 = any(u"缺少 FAQ" in p for p in probs4)
        finally:
            os.remove(tmp4)

    if ok1 and ok2 and ok3 and ok4:
        print(u"OK: 反向验证通过 —— 空话理由 / 与能力表矛盾 / 考卷条数漂移 / 缺 FAQ 都能被检出")
        return 0
    print(u"FAIL: ok1=%s ok2=%s ok3=%s ok4=%s" % (ok1, ok2, ok3, ok4))
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    return scan()


if __name__ == "__main__":
    sys.exit(main())
