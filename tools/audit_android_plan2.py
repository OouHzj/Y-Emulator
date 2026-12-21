# -*- coding: utf-8 -*-
"""R1269d: 修正白名单解析 —— 值是 `android.permission.XXX`（带包名），不是纯大写。

**两处修正**：
  ① 提取用 `"([^"]+)"` 而不是 `"([A-Z_]+)"`（后者匹配不到带小写与点的包名）；
  ② 取**最后一段**（`READ_EXTERNAL_STORAGE`）便于对比。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CHK = os.path.join(REPO, "tools", "check_apk.py")


def allowed_perms():
    if not os.path.exists(CHK):
        return set()
    t = io.open(CHK, encoding="utf-8", errors="replace").read()
    m = re.search(r"ALLOWED_PERMS\s*=\s*\{(.*?)\}", t, re.S)
    if not m:
        return set()
    raw = re.findall(r'"([^"]+)"', m.group(1))
    out = set()
    for r in raw:
        out.add(r.split(u".")[-1])     # android.permission.X -> X
    return out


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    perms = allowed_perms()
    if not perms:
        print(u"FAIL: 白名单解析失败（不能假装通过）")
        return 1
    print(u"check_apk.py 的真实白名单：%s" % u", ".join(sorted(perms)))
    print()
    bad = []
    for p in (u"READ_EXTERNAL_STORAGE", u"RECORD_AUDIO", u"CAMERA", u"READ_PHONE_STATE"):
        okp = p in perms
        print(u"  %-24s -> %s" % (p, u"允许" if okp else u"不允许"))
        if p != u"READ_EXTERNAL_STORAGE" and okp:
            bad.append(p)
    print()
    if bad:
        print(u"FAIL: 敏感权限出现在白名单里：%s" % u", ".join(bad))
        return 1
    print(u"结论：R241 麦克风 / R242 摄像头 —— **策略上不允许**这些权限，故明确不做（不是遗漏）")
    print()
    print(u"OK: 白名单已核实（%d 项，无敏感权限）" % len(perms))
    return 0


if __name__ == "__main__":
    sys.exit(main())