# -*- coding: utf-8 -*-
"""R1225: `tools/check_i18n_path.py` —— i18n 判据。

**i18n 最容易变成"翻了一半且无法测量"**：
  ① 用符号键（`STR_SAVE`）却漏了定义 → 界面出现空标签或 `null`；
  ② 只翻了几个按钮，剩余硬编码散落各处，**没人知道缺多少**；
  ③ 切语言要重建 Activity → ROM 被重载。

本工程采用**以中文原文为键**的查表：查不到就原样返回中文，
所以"翻了一半"表现为**英文界面里混着中文**，而不是坏掉 —— 但这仍然必须可测量。
判据：
  1. 词表 `STR` 存在，且**每行都是两列**（`{ "中文", "English" }`）；
  2. `t()` 有**回退**（`return cn;`），保证未译项不崩；
  3. `langBtn` 按钮接 `cycleLang()`，`ui.lang` 读写成对；
  4. `refreshLabels()` 出现在 **`onCreate` 体内**（沿用 R1224 的教训：字符串存在 ≠ 会被调用）；
  5. `refreshLabels` 内**不得** `nativeStart`（切语言不能重载 ROM）；
  6. 按钮 `setText("中文字面量")` **一处都不许剩**（题面必须全部走 `t()`）；
  7. **覆盖率基线**：词表条数不得低于 28（只许增不许减）。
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

MIN_ENTRIES = 125

# 已确认必须走 t() 的按钮（避免"新增按钮又写死中文"）
BUTTONS = ["themeBtn", "calBtn", "libBtn", "shotBtn", "cheatBtn", "saveBtn",
           "changeBtn", "padBtn", "screenBtn", "rotateBtn", "langBtn"]


def _method_body(text, header):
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
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"], {}
    tv = _read_java_bundle(JAVA, REPO)
    problems = []
    facts = {}

    # 词表
    m = re.search(r"STR = \{(.*?)\n    \};", tv, re.S)
    if not m:
        problems.append(u"找不到词表 STR")
        rows = 0
    else:
        rows = len(re.findall(r'\{\s*"[^"]*"\s*,\s*"[^"]*"\s*\}', m.group(1)))
        facts["entries"] = rows
        if rows < MIN_ENTRIES:
            problems.append(u"词表只有 %d 条，低于基线 %d（只许增不许减）" % (rows, MIN_ENTRIES))
        # 每行必须两列
        broken = re.findall(r'\{\s*"[^"]*"\s*\}', m.group(1))
        if broken:
            problems.append(u"有 %d 行只有一列（缺英文）" % len(broken))

    if not re.search(r"return cn;", tv):
        problems.append(u"t() 没有回退（未译项会变空）")

    if not re.search(r"private String t\(String cn\)", tv):
        problems.append(u"找不到 t(String cn)")

    g = re.search(r'getInt\("ui\.lang"', tv) is not None
    p = re.search(r'putInt\("ui\.lang"', tv) is not None
    if g != p:
        problems.append(u"ui.lang 不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"ui.lang 没有持久化")

    if not re.search(r"cycleLang\(\)", tv):
        problems.append(u"语言按钮没有接 cycleLang()")

    on_create = _method_body(tv, "protected void onCreate(Bundle b)")
    if on_create is None:
        problems.append(u"找不到 onCreate")
    elif "refreshLabels()" not in on_create:
        problems.append(u"onCreate 里没有 refreshLabels()（重启后语言不生效）")

    body = _method_body(tv, "private void refreshLabels()")
    if body is None:
        problems.append(u"找不到 refreshLabels")
    else:
        for bad in (u"nativeStart", u"nativeStop", u"Unload"):
            if bad in body:
                problems.append(u"refreshLabels 里调用了 %s（切语言会重载 ROM）" % bad)

    # 按钮一律不许写死中文
    # R1235g: 只判**含中文**的字面量（"● 12s" 这类不该被判红）
    for b in BUTTONS:
        m2 = re.findall(r'%s\.setText\("[^"]*[\u4e00-\u9fff][^"]*"\)' % b, tv)
        if m2:
            problems.append(u"%s.setText 仍写死中文字面量（必须走 t()）" % b)

    # R1226: status / toast 的**直接实参**不许出现中文（拼接首段也算）
    cn_pat = u"[\u4e00-\u9fff]"
    for fn in (u"status.setText", u"toast"):
        hits = re.findall(fn.replace(".", "\\.") + u'\\("' + cn_pat, tv)
        if hits:
            problems.append(u"%s(\"中文…\") 仍有 %d 处（必须走 t()）" % (fn, len(hits)))

    # 格式化重载必须在，且有异常回退
    if not re.search(r"private String t\(String cn, Object\.\.\. args\)", tv):
        problems.append(u"缺少 t(cn, args...) 格式化重载")
    elif u"catch (Throwable e)" not in tv:
        problems.append(u"格式化重载没有异常回退")

    # setTitle 一律走 t()
    hard_title = re.findall(r'setTitle\("(?!")[^"]*"\)', tv)
    hard_title = [x for x in hard_title if not x.startswith('setTitle(t(')]
    bad_titles = re.findall(r'setTitle\("[^"]*"\)', tv)
    if bad_titles:
        problems.append(u"有 %d 处 setTitle 写死（必须走 t()）" % len(bad_titles))
    return problems, facts


def selftest():
    tv = io.open(JAVA, encoding="utf-8").read()
    import tempfile
    bad = tv.replace('toast(t("存档失败"));', 'toast("存档失败");', 1)
    if bad == tv:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = JAVA
    try:
        globals()["JAVA"] = tmp
        ps, _ = scan()
        ok = any(u"仍有" in p and u"必须走 t()" in p for p in ps)
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 按钮写死中文能被检出")
        return 0
    print(u"FAIL: 写死中文没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems, facts = scan()
    print(u"i18n 检查：问题 %d" % len(problems))
    if facts.get("entries"):
        print(u"  词表条数：%d（基线 %d）" % (facts["entries"], MIN_ENTRIES))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 词表两列齐全、t() 有回退、11 个按钮全走 t()、setTitle 全走 t()、onCreate 内生效")
    return 0


if __name__ == "__main__":
    sys.exit(main())