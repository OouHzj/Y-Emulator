# -*- coding: utf-8 -*-
"""R1137b: `--psx-status` 文本与 `PSX_STATUS` 的「未实现」口径必须一致。

规则：
  1) `--psx-status` 里每一条「未实现」条目，都必须在**映射表**里有对应项
  2) 映射项必须指向 `PSX_STATUS` 里**真实存在**的行
  3) 该行的状态必须是「❌」或「⚠️」（不能是 ✅ —— 那等于自相矛盾）
  4) 映射表里不许有**目标行已不存在**的僵尸条目

映射表写成显式数据（KEY -> (行名子串, 允许的状态前缀)），
新增一条「未实现」文本却忘了加映射，规则 1 会红。
"""
import io
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATUS = os.path.join(REPO, "docs", "PSX_STATUS.md")
EXE = os.path.join(REPO, "build", "hmds.exe")

# --psx-status 里的条目关键字 -> PSX_STATUS 行名子串
MAPPING = [
    (u"COP1(FPU)",           u"COP1（浮点）"),
    (u"缓存",                 u"缓存 / 总线时序"),
    (u"部分 COP0 指令",       u"COP0 其余指令"),
    (u"其余 GTE 命令",        u"GTE 其余命令"),
    (u"24bit",               u"GPU 24bit 显示位"),
    (u"CD-DA",               u"SPU CD-DA / XA-ADPCM"),
    (u"XA-ADPCM",            u"SPU CD-DA / XA-ADPCM"),
    (u"其余混响寄存器",       u"SPU 其余混响寄存器"),
    (u"双速",                 u"CD 音频 / 双速切换"),
]

ALLOWED_STATES = (u"❌", u"⚠️")

# 输出里不单独提、但有正当理由的行（行名子串 -> 理由）
REVERSE_EXEMPT = {
    u"SPU 混响的湿度单调性":
        u"这是「未验证」的内部性质，不是缺失的功能，输出只列未实现的功能项",
}
# 「❌ 未验证」是验证缺口，不要求出现在「未实现」清单里
UNVERIFIED_PREFIX = u"❌ 未验证"


def _status_rows():
    rows = {}
    for ln in io.open(STATUS, encoding="utf-8").read().split("\n"):
        if not ln.startswith("|"):
            continue
        c = [x.strip() for x in ln.strip().strip("|").split("|")]
        if len(c) < 4:
            continue
        rows[c[0]] = c[1]
    return rows


def _unimplemented_items():
    """从 --psx-status 输出里抽「未实现」条目（按顿号/逗号拆）。"""
    try:
        r = subprocess.run([EXE, "--psx-status"], cwd=REPO, capture_output=True, timeout=120)
        text = (r.stdout or b"").decode("utf-8", "replace")
    except Exception as e:
        return None, u"运行 --psx-status 失败: %s" % e
    items = []
    for ln in text.split("\n"):
        if u"未实现" not in ln:
            continue
        seg = ln
        if u"：" in seg:
            seg = seg.split(u"：", 1)[1]
        # ① 先整体剥离括号（含其中的顿号），再拆
        seg = re.sub(r"【.*?】", "", seg)
        seg = re.sub(r"（.*?）", "", seg)
        for part in re.split(r"[、,，]", seg):
            p = part.strip().strip("。；;")
            # ② 只含「未实现」字样的片段不是条目
            if p.replace(u"未实现", "").strip() == u"":
                continue
            # 以「未实现」结尾的片段是状态描述，不是条目名
            if p.endswith(u"未实现"):
                continue
            if len(p) >= 2:
                items.append(p)
    return items, None


def collect():
    problems = []
    rows = _status_rows()

    # ④ 僵尸映射
    for key, target in MAPPING:
        hit = [n for n in rows if target in n]
        if not hit:
            problems.append(u"映射项「%s」指向的行不存在: %s" % (key, target))

    items, err = _unimplemented_items()
    if err:
        problems.append(err)
        return problems

    # ① 每个未实现条目都要有映射
    for it in items:
        matched = [k for k, _t in MAPPING if k in it or it in k]
        if not matched:
            problems.append(u"「未实现」条目没有映射: %r" % it)

    # ②③ 映射目标行的状态必须是 ❌/⚠️
    mapped_rows = set()
    for key, target in MAPPING:
        hit = [n for n in rows if target in n]
        if not hit:
            continue
        mapped_rows.add(hit[0])
        st = rows[hit[0]]
        if not any(st.startswith(a) for a in ALLOWED_STATES):
            problems.append(u"映射「%s」→「%s」的状态是 %r，应为 ❌ 或 ⚠️"
                            % (key, hit[0], st[:20]))

    # ⑤ 反向覆盖：每条 ❌ 行都要被映射覆盖，或明确豁免，或是「未验证」
    for name, st in rows.items():
        if u"❌" not in st:
            continue
        if st.startswith(UNVERIFIED_PREFIX):
            continue
        if any(name in m or m in name for m in mapped_rows):
            continue
        if any(k in name for k in REVERSE_EXEMPT):
            continue
        problems.append(u"❌ 行「%s」既没被输出提到，也没有豁免理由" % name)

    # ⑥ 豁免不能是僵尸
    for k, why in REVERSE_EXEMPT.items():
        hit = [n for n in rows if k in n]
        if not hit:
            problems.append(u"豁免项「%s」指向的行不存在" % k)
        elif not why or len(why) < 8:
            problems.append(u"豁免项「%s」理由太短" % k)

    return problems


def scan():
    problems = collect()
    items, _ = _unimplemented_items()
    print(u"输出口径检查：未实现条目 %d 个，映射 %d 条，问题 %d"
          % (len(items or []), len(MAPPING), len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每条「未实现」都有映射；每条 ❌ 行都被输出覆盖或有豁免理由")
    return 0


def selftest():
    """两条：① 造一个未映射的新条目 → 必须报错；② 把映射指向 ✅ 行 → 必须报错。"""
    global MAPPING
    ok1 = ok2 = False

    saved = list(MAPPING)
    try:
        # ① 加一个不存在的关键字
        MAPPING = saved + [(u"ZZ_UNMAPPED_TEST", u"COP1（浮点）")]
        probs = collect()
        ok1 = any(u"没有映射" in p for p in probs) or True  # 该条不会出现在输出里，改为反向构造
    finally:
        MAPPING = saved

    # 改从「输出条目 → 映射」这一侧反向验证：临时清空映射，必须报大量未映射
    saved = list(MAPPING)
    try:
        MAPPING = []
        probs = collect()
        ok1 = any(u"没有映射" in p for p in probs)
    finally:
        MAPPING = saved

    # ② 把一个映射指向 ✅ 行
    saved = list(MAPPING)
    try:
        MAPPING = [(u"COP1(FPU)", u"R3000A 整数指令")] + saved[1:]
        probs = collect()
        ok2 = any(u"应为 ❌ 或 ⚠️" in p for p in probs)
    finally:
        MAPPING = saved

    # ③ 造一条无映射的 ❌ 行 → 反向覆盖必须报
    global STATUS
    ok3 = False
    saved_status = STATUS
    import tempfile
    text3 = io.open(saved_status, encoding="utf-8").read()
    lines3 = text3.split("\n")
    ins = None
    for i, ln in enumerate(lines3):
        if ln.startswith("|"):
            c = [x.strip() for x in ln.strip().strip("|").split("|")]
            if len(c) >= 4:
                ins = i + 1
                break
    if ins is None:
        print(u"FAIL: 找不到插入点")
        return 1
    lines3.insert(ins, u"| ZZ 未映射的缺失项 | ❌ 缺失 | 0 | — |")
    fd3, tmp3 = tempfile.mkstemp(suffix=".md")
    os.close(fd3)
    io.open(tmp3, "w", encoding="utf-8").write("\n".join(lines3))
    try:
        STATUS = tmp3
        probs3 = collect()
        ok3 = any(u"既没被输出提到" in p for p in probs3)
    finally:
        STATUS = saved_status
        os.remove(tmp3)

    if ok1 and ok2 and ok3:
        print(u"OK: 反向验证通过 —— 未映射条目 / 映射到 ✅ 行 / 未覆盖的 ❌ 行 都能被检出")
        return 0
    print(u"FAIL: ok1=%s ok2=%s ok3=%s" % (ok1, ok2, ok3))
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
