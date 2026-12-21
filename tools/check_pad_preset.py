# -*- coding: utf-8 -*-
"""R1241: `tools/check_pad_preset.py` —— 手柄预设判据。

**要防的是"看起来有两套预设"**：
  ① 表里只有一行，或两行内容**完全相同** —— 切换按钮就是个装饰；
  ② 每行长度与 `BIND_NAMES` 不等 —— 会越界或漏配；
  ③ 预设**另存第二真相来源**（例如只存"当前预设号"、载入时再覆盖 `bind[]`）——
     这样手动改键重启后就丢了（R1231 踩过）；
  ④ 预设写入没有逐条持久化 `bind.i`；
  ⑤ 预设下标没夹取 —— 越界会崩；
  ⑥ `pad.preset` 没进配置总表 / 没在抽屉里有入口。
"""
import io
import os
import re
import sys

if os.path.dirname(os.path.abspath(__file__)) not in sys.path:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from _android_src_loader import read_java_bundle as _read_java_bundle

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JAVA = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "YActivity.java")


def _body(text, header):
    i = text.find(header)
    if i < 0:
        return None
    j = text.find("{", i)
    if j < 0:
        return None
    depth = 0
    for k in range(j, len(text)):
        c = text[k]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return text[j + 1:k]
    return None


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    # ① 预设表：以 BIND_DEFAULT 序列为基准，任何一行与它相同 = 装饰性切换
    def _seq(txt):
        return re.findall(r"KEYCODE_[A-Z0-9_]+", txt)

    md = re.search(r"BIND_DEFAULT = \{(.*?)\};", tv, re.S)
    default_seq = _seq(md.group(1)) if md else []
    if not default_seq:
        problems.append(u"找不到 BIND_DEFAULT 的按键序列")

    m = re.search(r"PAD_PRESETS = \{(.*?)\n    \};", tv, re.S)
    rows = []
    if not m:
        problems.append(u"找不到 PAD_PRESETS")
    else:
        body = m.group(1)
        n_clone = body.count("BIND_DEFAULT.clone()")
        lit = re.findall(r"new int\[\] \{([^}]*)\}", body, re.S)
        n_rows = n_clone + len(lit)
        if n_rows < 2:
            problems.append(u"预设只有 %d 行（至少 2 行才谈得上切换）" % n_rows)
        for k, r in enumerate(lit):
            seq = _seq(r)
            rows.append(seq)
            if default_seq and seq == default_seq:
                problems.append(u"第 %d 套预设与「标准」完全相同（切换无效果）" % (k + 2))
        for a in range(len(rows)):
            for b in range(a + 1, len(rows)):
                if rows[a] and rows[a] == rows[b]:
                    problems.append(u"第 %d 与第 %d 套预设完全相同" % (a + 2, b + 2))

    # ② 行长与 BIND_NAMES 一致
    names = re.search(r"BIND_NAMES = \{(.*?)\};", tv, re.S)
    if not names:
        problems.append(u"找不到 BIND_NAMES")
        n_names = 0
    else:
        n_names = len(re.findall(r'"[^"]+"', names.group(1)))
    if n_names:
        for k, seq in enumerate(rows):
            if len(seq) != n_names:
                problems.append(u"第 %d 套预设 %d 项，与 BIND_NAMES(%d) 不等"
                                % (k + 2, len(seq), n_names))
        if default_seq and len(default_seq) != n_names:
            problems.append(u"BIND_DEFAULT %d 项，与 BIND_NAMES(%d) 不等"
                            % (len(default_seq), n_names))

    # ③ 不许第二真相来源
    if re.search(r'getInt\("bind\."\s*\+\s*i,\s*PAD_PRESETS', tv):
        problems.append(u"loadBinds 由预设表直接取值（第二真相来源，手动改键会丢）")

    # ④ 预设写入必须持久化 bind.i
    ap = _body(tv, "private void applyPadPreset(int p)")
    if ap is None:
        problems.append(u"找不到 applyPadPreset")
    else:
        if 'putInt("bind." + i' not in ap:
            problems.append(u"applyPadPreset 没有逐条持久化 bind.i")
        if "bind[i] = row[i]" not in ap:
            problems.append(u"applyPadPreset 没有真正写入 bind[]")
        if 'putInt("pad.preset"' not in ap:
            problems.append(u"applyPadPreset 没有记录当前预设号")
        if "row.length != bind.length" not in ap:
            problems.append(u"applyPadPreset 没有长度校验（会越界）")

    # ⑤ 下标夹取
    pp = _body(tv, "private int padPreset()")
    if pp is None:
        problems.append(u"找不到 padPreset()")
    elif "Math.max(0, Math.min(" not in pp:
        problems.append(u"padPreset() 下标没有夹取")

    # ⑥ 总表 + 抽屉
    tb = tv[tv.find("PREF_TABLE = {"):tv.find("\n    };", tv.find("PREF_TABLE = {"))]
    if '"pad.preset"' not in tb:
        problems.append(u"pad.preset 不在配置总表里")
    if "cyclePadPreset()" not in tv:
        problems.append(u"没有抽屉入口调用 cyclePadPreset")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    import tempfile
    m = re.search(r"PAD_PRESETS = \{(.*?)\n    \};", tv, re.S)
    if not m:
        print(u"FAIL: 找不到 PAD_PRESETS")
        return 1
    body = m.group(1)
    lits = re.findall(r"new int\[\] \{([^}]*)\}", body, re.S)
    if not lits:
        print(u"FAIL: 没有字面量预设行")
        return 1
    # 把字面量行里的 A/B、X/Y 换回默认顺序 → 该行将与「标准」完全相同
    lit = lits[0]
    same = lit
    for a, b in ((u"KEYCODE_BUTTON_A", u"KEYCODE_BUTTON_B"),
                 (u"KEYCODE_BUTTON_B", u"KEYCODE_BUTTON_A"),
                 (u"KEYCODE_BUTTON_X", u"KEYCODE_BUTTON_Y"),
                 (u"KEYCODE_BUTTON_Y", u"KEYCODE_BUTTON_X")):
        same = same.replace(a, b, 1)
    bad = tv.replace(lit, same, 1)
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ok = any((u"完全相同" in p) for p in scan())
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 与「标准」重复的预设能被检出")
        return 0
    print(u"FAIL: 重复预设没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"手柄预设检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 两套预设内容不同、行长一致、写入走 bind.i 单一来源、下标夹取、总表与入口齐")
    return 0


if __name__ == "__main__":
    sys.exit(main())