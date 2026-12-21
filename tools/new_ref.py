# -*- coding: utf-8 -*-
"""R1122: 新参考文档生成器 —— 一条命令产出「文档骨架 + 校验器」。

用法：
    python tools/new_ref.py --stem psx_cd --title "PS1 CD-ROM" --source src/core/psx_cd.cpp

产出：
    tools/ref/psx_<stem>_ref.md   三段式骨架（可核实 / 未核实 / 处置）
    tools/check_<stem>_ref.py      基于 refcheck 的通用三规则校验器

关键性质：**刚生成的骨架必须不能通过校验**。
未核实的表格是空的，校验器会报「未核实表只有 0 行」——
这样"生成了骨架"永远不会被误当成"写完了文档"。
"""
import io
import os
import shutil
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REG = os.path.join(REPO, "tools", "regress.py")

REF_TMPL = u"""# {title} 参考（可核实的事实 vs 知识缺口）

> 用途：`--psx-{stem}-exam` 的期望值来源。凡标「未核实」的条目，**不得**用于推导实现细节。

## 一、{title} 基础（待填）

### 可核实

| 项 | 内容 | 依据 |
|---|---|---|
| （待填） | （待填） | （待填） |

### 未核实（本轮明确记录，不用于实现）

| 项 | 为什么没核实 |
|---|---|

### 本轮的处置

（待填：查到这一程度后决定做什么、不做什么、为什么）

## 二、已实现的部分

见 `docs/PSX_NOTES.md` 与 `docs/PSX_STATUS.md`。
"""

CHECK_TMPL = u'''# -*- coding: utf-8 -*-
"""{title} 参考文档的自动校验（R1122 由 tools/new_ref.py 生成）。

三条规则：
  1) 每个「未核实」表格项必须给出**为什么没核实**（至少 2 行）
  2) 文档提到的 `0x` 偏移必须能在 {source_basename} 里找到，或该行明确标为未实现
  3) 文档必须写明「处置」
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refcheck

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(REPO, "tools", "ref", "{ref_name}")
SRCS = [os.path.join(REPO, p) for p in {source_list!r}]

OK_MSG = u"未核实项都有理由、偏移可追溯、处置已写明"


def scan(path=REF):
    problems = []
    if not os.path.exists(path):
        return [u"参考文档不存在"]
    text = io.open(path, encoding="utf-8").read()

    if u"未核实" not in text:
        problems.append(u"没有「未核实」小节")
    else:
        rows = refcheck.table_rows(refcheck.section_lines(text, u"未核实"))
        if len(rows) < 2:
            problems.append(u"未核实表只有 %d 行（至少 2 行）" % len(rows))
        for cols in rows:
            if len(cols) < 2 or not cols[1] or u"待填" in cols[1]:
                problems.append(u"未核实项没写理由: %s" % cols[0])

    missing = [p for p in SRCS if not os.path.exists(p)]
    for p in missing:
        problems.append(u"源码不存在: %s" % os.path.basename(p))
    src_all = u"".join(io.open(p, encoding="utf-8").read() for p in SRCS if os.path.exists(p))
    for m in re.finditer(r"0x[0-9A-Fa-f]{{4,}}", text):
        line_start = text.rfind(u"\\n", 0, m.start()) + 1
        line_end = text.find(u"\\n", m.end())
        if line_end < 0:
            line_end = len(text)
        ctx = text[line_start:line_end]
        if (u"未核实" in ctx) or (u"不实现" in ctx) or (u"未实现" in ctx):
            continue
        cov, _why = refcheck.covers_offset(src_all, m.group(0))
        if not cov:
            problems.append(u"文档提到 %s，源码里既没有也没标未实现" % m.group(0))

    if u"处置" not in text:
        problems.append(u"缺少「处置」小节")
    if u"待填" in text:
        problems.append(u"文档里还有「待填」占位")
    return problems


def selftest():
    return refcheck.blank_cell_selftest(REF, scan, u"需要真机") if u"需要真机" in io.open(
        REF, encoding="utf-8").read() else refcheck.blank_cell_selftest(REF, scan, u"")


def main():
    if "--selftest" in sys.argv:
        return selftest()
    return refcheck.report(scan(), OK_MSG, u"{title} 参考校验")


if __name__ == "__main__":
    sys.exit(main())
'''


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    args = sys.argv[1:]

    if "--selftest" in args:
        # 用临时 stem 跑一遍：骨架必须**不能**通过校验，然后清理
        tmp_stem = "zz_newref_selftest"
        tmpargs = ["--stem", tmp_stem, "--title", "SELFTEST", "--source", "src/core/psx_cd.cpp"]
        save = sys.argv
        sys.argv = [save[0]] + tmpargs
        try:
            rc = main()
        finally:
            sys.argv = save
            for p in (os.path.join(REPO, "tools", "ref", "%s_ref.md" % tmp_stem),
                      os.path.join(REPO, "tools", "check_%s_ref.py" % tmp_stem)):
                try:
                    if os.path.exists(p):
                        os.remove(p)
                except Exception:
                    pass
        if rc != 0:
            print("FAIL: 生成器自检未通过")
            return 1
        print("OK: 生成器自检通过 —— 骨架被校验器拒绝，临时文件已清理")
        return 0

    if "--stem" not in args:
        print("用法: python tools/new_ref.py --stem psx_cd --title \"PS1 CD-ROM\" --source src/core/psx_cd.cpp")
        return 2

    def val(flag, default=""):
        if flag in args:
            i = args.index(flag)
            if i + 1 < len(args):
                return args[i + 1]
        return default

    stem = val("--stem")
    title = val("--title", stem.upper())
    source = val("--source", "src/core/%s.cpp" % stem)
    source_list = [x.strip() for x in source.split(",") if x.strip()]
    source_rel = source_list[0]

    # R1125f: 先校验 stem，再写文件 —— 避免拒绝时留下孤儿文件
    if "--register" in args and not _known_stem(stem):
        print(u"FAIL: stem %r 不是已知子系统（%s 之一），拒绝生成"
              % (stem, u"/".join(KNOWN_SUBSYSTEMS)))
        return 1

    ref_name = "%s_ref.md" % stem
    check_name = "check_%s_ref.py" % stem
    ref_path = os.path.join(REPO, "tools", "ref", ref_name)
    check_path = os.path.join(REPO, "tools", check_name)

    written = []
    if not os.path.exists(ref_path):
        io.open(ref_path, "w", encoding="utf-8").write(
            REF_TMPL.format(title=title, stem=stem))
        written.append(ref_path)
    if not os.path.exists(check_path):
        io.open(check_path, "w", encoding="utf-8").write(
            CHECK_TMPL.format(title=title, ref_name=ref_name,
                              source_list=source_list,
                              source_rel=source_rel,
                              source_basename=os.path.basename(source_rel)))
        written.append(check_path)

    for p in written:
        print("生成: %s" % p)
    if not written:
        print("已存在，未覆盖")

    # 关键性质：骨架必须**不能**通过校验
    if ref_path in written:
        import importlib.util
        spec = importlib.util.spec_from_file_location("hmds_newref_check", check_path)
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        import contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            rc = mod.main()
        out = buf.getvalue()
        if rc == 0:
            print("FAIL: 新生成的骨架竟然通过了校验 —— 占位内容没被拦住")
            return 1
        print("OK: 骨架未通过校验（符合预期）")
        for ln in out.splitlines():
            if ln.startswith("FAIL:"):
                print("     " + ln)
                break
    if "--register" in args:
        ok, msg = register(stem, title)
        print(("OK: " if ok else "FAIL: ") + msg)
        if not ok:
            return 1
    else:
        print("")
        print("接下来：加 --register 可自动注册闸门；或手工改 tools/regress.py。")
    print("填满文档后再跑校验。")
    return 0




GATE_LINE = u'    ("{stem}-ref", "{title} 参考文档：未核实项都有理由、偏移可追溯、处置已写明"),'

GATE_BLOCK = u'''    # {roundtag}) {stem}-ref —— {title} 参考文档校验
    if wanted("{stem}-ref"):
        ok = False
        detail = "未执行"
        try:
            import importlib.util as _ilu{sfx}, io as _io{sfx}, contextlib as _cl{sfx}
            _p{sfx} = os.path.join(REPO, "tools", "check_{stem}_ref.py")
            _sp{sfx} = _ilu{sfx}.spec_from_file_location("hmds_{stem}_ref", _p{sfx})
            _m{sfx} = _ilu{sfx}.module_from_spec(_sp{sfx})
            _sp{sfx}.loader.exec_module(_m{sfx})
            _b{sfx} = _io{sfx}.StringIO()
            _argv_save{sfx} = list(sys.argv)
            sys.argv = [_p{sfx}]
            try:
                with _cl{sfx}.redirect_stdout(_b{sfx}):
                    _rc{sfx}1 = _m{sfx}.main()
            finally:
                sys.argv = _argv_save{sfx}
            _b{sfx}2 = _io{sfx}.StringIO()
            sys.argv = [_p{sfx}, "--selftest"]
            try:
                with _cl{sfx}.redirect_stdout(_b{sfx}2):
                    _rc{sfx}2 = _m{sfx}.main()
            finally:
                sys.argv = _argv_save{sfx}
            ok = (_rc{sfx}1 == 0) and (_rc{sfx}2 == 0)
            _l{sfx} = [l for l in _b{sfx}.getvalue().splitlines() if l.strip()]
            detail = (_l{sfx}[-1].strip() if ok and _l{sfx} else "通过") if ok else (
                "失败: " + _b{sfx}.getvalue().strip()[:120])
        except Exception as e:
            detail = "失败: %s" % e
        rows.append(("{stem}-ref", ok, detail))
        if not ok:
            fails += 1

'''


# 已知子系统前缀：stem 必须以其中之一开头，否则拒绝注册。
# （早期无效防护是「保留名」，但生成的闸门名总是 <stem>-ref，永远撞不上保留名。）
KNOWN_SUBSYSTEMS = (
    u"psx", u"md", u"sfc", u"nes", u"gb", u"gba", u"nds",
    u"pce", u"wsc", u"n64", u"dos", u"cps1", u"java", u"ss", u"sms",
    u"msx", u"zx", u"c64", u"cpc",   # R1142 起的新核
)


def _known_stem(stem):
    for sname in KNOWN_SUBSYSTEMS:
        if stem == sname or stem.startswith(sname + u"_") or stem.startswith(sname + u"-"):
            return True
    return False


def register(stem, title, roundtag="R1123"):
    """把闸门写进 tools/regress.py。返回 (ok, message)。"""
    if not _known_stem(stem):
        return False, (u"stem %r 不是已知子系统（%s 之一），拒绝注册"
                       % (stem, u"/".join(KNOWN_SUBSYSTEMS)))
    if not os.path.exists(REG):
        return False, u"找不到 tools/regress.py"
    text = io.open(REG, encoding="utf-8").read()
    if ('"%s-ref"' % stem) in text:
        return True, u"闸门已存在，跳过"

    bak = REG + u".newrefbak"
    shutil.copyfile(REG, bak)
    try:
        lines = text.split("\n")
        start = None
        for i, ln in enumerate(lines):
            if ln.strip() == "FLOW_GATES = [":
                start = i
                break
        if start is None:
            return False, u"找不到 FLOW_GATES"
        end = None
        for j in range(start, start + 220):
            if lines[j].strip() == "]":
                end = j
                break
        if end is None:
            return False, u"FLOW_GATES 没有闭合"

        lines.insert(end, GATE_LINE.format(stem=stem, title=title))

        anchor_idx = None
        for i, ln in enumerate(lines):
            if ln.strip().startswith(u"# R1122) cd-ref"):
                anchor_idx = i
                break
        if anchor_idx is None:
            return False, u"找不到唯一锚点（R1122) cd-ref）"

        sfx = stem.replace("psx_", "").replace("_", "")[:6]
        block = GATE_BLOCK.format(stem=stem, title=title, roundtag=roundtag, sfx=sfx)
        lines[anchor_idx:anchor_idx] = block.split("\n")

        io.open(REG, "w", encoding="utf-8").write("\n".join(lines))

        # 进程内编译检查（子进程被沙箱拦）
        import py_compile
        try:
            py_compile.compile(REG, doraise=True)
        except Exception as e:
            shutil.copyfile(bak, REG)
            return False, u"编译失败，已还原：%s" % e
        return True, u"已注册闸门 %s-ref" % stem
    finally:
        try:
            if os.path.exists(bak):
                os.remove(bak)
        except Exception:
            pass


if __name__ == "__main__":
    sys.exit(main())