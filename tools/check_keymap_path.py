# -*- coding: utf-8 -*-
"""R1230: `tools/check_keymap_path.py` —— 键位映射判据。

**数据驱动最容易出的是"三张表长度不一致"**：
`BIND_NAMES` 12 项、`BIND_MASKS` 11 项、`BIND_DEFAULT` 12 项 ——
编译照过，运行时第 12 个动作**永远查不到**，而且没有任何报错。
这类错只能靠判据抓。

其余：
  1. `keyToMask` 必须是**遍历 `bind` 查表**，且**老的硬编码 switch 已删除**
     （留着两份映射，改一处不生效另一处）；
  2. `bind.<i>` 读写成对；
  3. 等待重绑的分支必须在 `onKeyDown` 里**先于**正常映射（否则重绑会同时按到游戏键）；
  4. `resetBinds` 存在且接在某个按钮上；
  5. `loadBinds()` 在 `onCreate` 体内被调用（否则重启后映射回到默认）。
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


def _array_items(text, name):
    m = re.search(name + r" = \{(.*?)\};", text, re.S)
    if not m:
        return None
    body = m.group(1)
    if name == "BIND_NAMES":
        return re.findall(r'"[^"]*"', body)
    return re.findall(r"[A-Za-z0-9_.]+", body)


def scan():
    if not os.path.exists(JAVA):
        return [u"YActivity.java 不存在（先跑 python tools/mk_android.py）"]
    tv = _read_java_bundle(JAVA, REPO)
    problems = []

    names = _array_items(tv, "BIND_NAMES")
    masks = _array_items(tv, "BIND_MASKS")
    defs = _array_items(tv, "BIND_DEFAULT")
    if not names or not masks or not defs:
        problems.append(u"三张映射表不全")
    else:
        if not (len(names) == len(masks) == len(defs)):
            problems.append(u"三张表长度不一致：names=%d masks=%d default=%d"
                            % (len(names), len(masks), len(defs)))

    body = _method_body(tv, "private int keyToMask(int code)")
    if body is None:
        problems.append(u"找不到 keyToMask")
    else:
        if "bind[i] == code" not in body:
            problems.append(u"keyToMask 没有遍历 bind 查表")
        if "switch (code)" in body:
            problems.append(u"keyToMask 里还留着 switch（两套映射会打架）")

    # 老硬编码必须消失
    if re.search(r"case android\.view\.KeyEvent\.KEYCODE_DPAD_UP:\s*return K_UP;", tv):
        problems.append(u"老的硬编码 switch 仍在（改一处不生效另一处）")

    g = re.search(r'getInt\("bind\." \+ i', tv) is not None
    p = re.search(r'putInt\("bind\." \+ i', tv) is not None
    if g != p:
        problems.append(u"bind.<i> 不成对（读=%s 写=%s）" % (g, p))
    if not g and not p:
        problems.append(u"bind.<i> 没有持久化")

    kd = _method_body(tv, "public boolean onKeyDown(int code, android.view.KeyEvent e)")
    if kd is None:
        problems.append(u"找不到 onKeyDown")
    else:
        i_bind = kd.find("awaitingBind >= 0")
        i_back = kd.find("KEYCODE_BACK) { toggleDrawer")
        if i_bind < 0:
            problems.append(u"onKeyDown 没有等待重绑分支")
        elif i_back >= 0 and i_bind > i_back:
            problems.append(u"等待重绑排在正常映射之后（重绑会同时按到游戏键）")

    if not re.search(r"private void resetBinds\(\)", tv):
        problems.append(u"没有 resetBinds()")
    if "setPositiveButton(t(\"恢复默认\")" not in tv:
        problems.append(u"恢复默认没有接在按钮上")

    on_create = _method_body(tv, "protected void onCreate(Bundle b)")
    if on_create is None:
        problems.append(u"找不到 onCreate")
    elif "loadBinds()" not in on_create:
        problems.append(u"onCreate 里没有 loadBinds()（重启后映射回默认）")
    return problems


def selftest():
    tv = _read_java_bundle(JAVA, REPO)
    # 删掉 BIND_MASKS 的一项，造成长度不一致
    m = re.search(r"(    private static final int\[\] BIND_MASKS = \{)(.*?)(\};)", tv, re.S)
    if not m:
        print(u"FAIL: 构造不出反向样本")
        return 1
    items = [x.strip() for x in m.group(2).split(",") if x.strip()]
    if len(items) < 2:
        print(u"FAIL: 样本不足")
        return 1
    bad_body = u"\n        " + u", ".join(items[:-1]) + u"\n    "
    bad = tv[:m.start(2)] + bad_body + tv[m.end(2):]
    orig_loader = globals()["_read_java_bundle"]
    try:
        globals()["_read_java_bundle"] = lambda p, r=None: bad
        ok = any(u"长度不一致" in p for p in scan())
    finally:
        globals()["_read_java_bundle"] = orig_loader
    if ok:
        print(u"OK: 反向验证通过 —— 三张表长度不一致能被检出")
        return 0
    print(u"FAIL: 长度不一致没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"键位映射检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 三表等长、遍历查表且无旧 switch、等待重绑优先、持久化成对、启动载入")
    return 0


if __name__ == "__main__":
    sys.exit(main())