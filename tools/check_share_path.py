# -*- coding: utf-8 -*-
"""R1237: `tools/check_share_path.py` —— 共享入口的安全判据。

**Provider 是最容易把私有目录开放出去的一类组件**，所以判据必须盯边界：
  1. 清单声明存在，且 `exported="false"` + `grantUriPermissions="true"` ——
     两者缺一，要么外人直连、要么根本授不了权；
  2. **authority 三处一致**：Provider 代码常量、清单、Java 侧拼 URI；
  3. `resolve()` 必须挡**路径穿越**（`..`、`/`），且**只接受一段路径**；
  4. `openFile` **只读**：写模式一律拒绝；
  5. 规范化路径必须仍在 recDir 之下（双保险）；
  6. 分享/播放必须带 `FLAG_GRANT_READ_URI_PERMISSION`（否则对方打不开）。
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
PROV = os.path.join(REPO, "android", "app", "src", "main", "java", "ou", "zz", "hsh", "RecProvider.java")
MANIFEST = os.path.join(REPO, "android", "app", "src", "main", "AndroidManifest.xml")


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
    problems = []
    for p, nm in ((JAVA, "YActivity.java"), (PROV, "RecProvider.java"), (MANIFEST, "AndroidManifest.xml")):
        if not os.path.exists(p):
            problems.append(u"%s 不存在" % nm)
    if problems:
        return problems

    tv = _read_java_bundle(JAVA, REPO)
    tp = io.open(PROV, encoding="utf-8").read()
    tm = io.open(MANIFEST, encoding="utf-8").read()
    tm_nc = re.sub(r"<!--.*?-->", "", tm, flags=re.S)

    # ① 清单三件套
    if "ou.zz.hsh.rec" not in tm_nc:
        problems.append(u"清单没有声明 Provider authority")
    if 'android:exported="false"' not in tm_nc:
        problems.append(u"Provider 不是 exported=false（外人可直连）")
    if 'android:grantUriPermissions="true"' not in tm_nc:
        problems.append(u"Provider 没有 grantUriPermissions（授不了权）")

    # ② authority 一致
    if 'AUTHORITY = "ou.zz.hsh.rec"' not in tp:
        problems.append(u"Provider 的 AUTHORITY 常量不对")
    if "content://ou.zz.hsh.rec/" not in tv:
        problems.append(u"Java 侧拼 URI 用的 authority 不一致")

    # ③ 路径校验
    res = _method_body(tp, "private File resolve(Uri uri)")
    if res is None:
        problems.append(u"找不到 resolve()")
    else:
        if 'contains("..")' not in res:
            problems.append(u"resolve 没有挡路径穿越 `..`")
        if 'contains("/")' not in res:
            problems.append(u"resolve 没有挡路径分隔符")
        if "getPathSegments().size() != 1" not in res:
            problems.append(u"resolve 没有限制只接受一段路径")
        if "getCanonicalPath" not in res:
            problems.append(u"resolve 没有做规范化校验（双保险缺失）")

    # ④ 只读
    of = _method_body(tp, "public ParcelFileDescriptor openFile(Uri uri, String mode)")
    if of is None:
        problems.append(u"找不到 openFile")
    else:
        if 'mode.contains("w")' not in of:
            problems.append(u"openFile 没有拒绝写模式")
        if "MODE_READ_ONLY" not in of:
            problems.append(u"openFile 不是只读打开")

    # ⑥ 授权标志
    n_grant = len(re.findall(r"FLAG_GRANT_READ_URI_PERMISSION", tv))
    if n_grant < 2:
        problems.append(u"分享/播放缺少 FLAG_GRANT_READ_URI_PERMISSION（实际 %d 处）" % n_grant)

    # 不许新权限
    for p in ("WRITE_EXTERNAL_STORAGE", "MANAGE_EXTERNAL_STORAGE"):
        if p in tm_nc:
            problems.append(u"清单出现 %s（本功能应零新权限）" % p)
    return problems


def selftest():
    tp = io.open(PROV, encoding="utf-8").read()
    import tempfile
    bad = tp.replace('if (name.contains("..") || name.contains("/") || name.contains("\\\\")) return null;',
                     'if (false) return null;', 1)
    if bad == tp:
        print(u"FAIL: 构造不出反向样本")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".java")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = PROV
    try:
        globals()["PROV"] = tmp
        ok = any(u"没有挡路径穿越" in p or u"没有挡路径分隔符" in p for p in scan())
    finally:
        globals()["PROV"] = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 去掉路径穿越校验能被检出")
        return 0
    print(u"FAIL: 路径穿越校验缺失没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"共享入口检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: exported=false + 授权标志、authority 三处一致、路径穿越与写模式被拒、零新权限")
    return 0


if __name__ == "__main__":
    sys.exit(main())