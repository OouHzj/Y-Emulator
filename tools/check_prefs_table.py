# -*- coding: utf-8 -*-
"""R1231: `tools/check_prefs_table.py` —— 设置项总表的两向一致性。

**能抓到的三类真实错误**：
  ① **键名拼错**（`ui.lan` vs `ui.lang`）—— 编译过、运行静默失效；
  ② **只读不写**（本轮抓到的 `calX`/`calY`）；
  ③ **只写不读**。

判据：
  1. `PREF_TABLE` 存在，每行两列；
  2. Java 里出现的**每个键字面量**都必须在表里（表是基准，代码不许偷偷加键）；
  3. 表里的**每个键**必须在代码里出现（表不许写空条目）；
  4. 除了**动态族**（`bind.` / `pad.nx` / `pad.ny` 带下标拼接），
     每个键都必须**既被读也被写**；
  5. `resetAllSettings()` 存在，且用的是 `prefs.edit().clear()`（不是逐个 remove）。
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

# 允许"只读"或"只写"的例外，必须写明理由（空集合表示一条都不许）
EXEMPT = {
    # R1275: `lib.entries` 是**旧格式残留** —— 只在迁移时读一次，随后 remove。
    #   它不是设置项，不该有写入方（要它"读写配对"等于要求继续写旧格式）。
    "lib.entries": "历史遗留：迁移时只读一次后删除，非设置项",
}

DYNAMIC_PREFIX = ["bind.", "pad.nx", "pad.ny"]


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"], {}
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    m = re.search(r"PREF_TABLE = \{(.*?)\n    \};", tv, re.S)
    if not m:
        return [u"找不到 PREF_TABLE"], {}
    rows = re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}', m.group(1))
    table = [r[0] for r in rows]
    broken = len(re.findall(r'\{\s*"[^"]+"\s*\}', m.group(1)))
    if broken:
        problems.append(u"表里有 %d 行只有一列（缺说明）" % broken)

    gets = set(re.findall(r'prefs\.get\w+\("([^"]+)"', tv))
    puts = set(re.findall(r'put\w+\("([^"]+)"', tv))
    used = gets | puts

    def norm(k):
        for p in DYNAMIC_PREFIX:
            if k.startswith(p):
                return p
        return k

    table_norm = set()
    for k in table:
        # 表里的复合条目（如 "cal.sx / cal.sy"）拆开
        for part in re.split(r"\s*/\s*", k):
            part = part.strip()
            if part:
                table_norm.add(norm(part))

    used_norm = set(norm(k) for k in used)

    for k in sorted(used_norm - table_norm):
        problems.append(u"代码里用了但表里没有：%s（可能是拼错或漏登记）" % k)
    for k in sorted(table_norm - used_norm):
        problems.append(u"表里有但代码里没用到：%s（空条目）" % k)

    # 读写成对
    gets_norm = set(norm(k) for k in gets)
    puts_norm = set(norm(k) for k in puts)
    for k in sorted(gets_norm ^ puts_norm):
        if k in EXEMPT:
            continue
        problems.append(u"%s 只%s（不是既读又写）"
                        % (k, u"读" if k in gets_norm else u"写"))

    if not re.search(r"private void resetAllSettings\(\)", tv):
        problems.append(u"没有 resetAllSettings()")
    elif u"prefs.edit().clear()" not in tv:
        problems.append(u"resetAllSettings 没有用 clear()（会漏清）")
    return problems, {"table": len(table), "gets": len(gets), "puts": len(puts)}


def selftest():
    tv = io.open(JAVA, encoding="utf-8").read()
    import tempfile
    bad = tv.replace('prefs.getInt("emu.speed"', 'prefs.getInt("emu.speedy"', 1)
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
        ok = any(u"表里没有" in p for p in ps)
    finally:
        globals()["JAVA"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 键名拼错能被检出")
        return 0
    print(u"FAIL: 键名拼错没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems, facts = scan()
    print(u"设置项总表检查：问题 %d" % len(problems))
    if facts:
        print(u"  表 %d 条 / 读 %d / 写 %d" % (facts["table"], facts["gets"], facts["puts"]))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 表与代码两向一致、读写成对、resetAllSettings 用 clear()")
    return 0


if __name__ == "__main__":
    sys.exit(main())