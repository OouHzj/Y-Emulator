#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""tools/round.py —— 连续化推进工具（给自己用的"轮次驱动器"）

为什么需要它：跨会话/跨轮次最容易断的是"接下来做什么、验收怎么跑"。
这个脚本把三件事固定下来：
  1) 读 docs/STATE.md 的「下一步」清单，生成 rNN/_task.md（目标 + 验收命令）
  2) 记录轮次台账 docs/ROUNDS.md（哪轮做了什么、验收结果）
  3) 一条命令跑验收：build → 指定闸门 → （可选）全量回归

用法：
    python tools/round.py status           # 看当前轮次与下一步
    python tools/round.py next             # 生成下一轮的 rNN/_task.md
    python tools/round.py check            # build + 本轮闸门（自动从 _task.md 读）
    python tools/round.py check --full     # 再加全量回归
    python tools/round.py done "做了什么"   # 记录到台账（并清掉本轮 _task.md）

约定：
    · 轮次号取 docs/ROUNDS.md 里最大的 RN 加一；没有就从 r1 起。
    · _task.md 里的验收命令用 `- 闸门: 名称` 行列出，check 会逐个跑。
"""
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATE = os.path.join(REPO, "docs", "STATE.md")
ROUNDS = os.path.join(REPO, "docs", "ROUNDS.md")
# 注意：某些环境里 python 会解析到 LibreOffice 自带的解释器（sys.executable 不可靠），
# 所以默认用 PATH 上的 python，可用 Y_PYTHON 覆盖。
PY = os.environ.get("Y_PYTHON") or "python"


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)


def recorded_rounds():
    """台账里已经记过的轮次（## RNN 小节）"""
    if not os.path.exists(ROUNDS):
        return set()
    return set(int(m) for m in re.findall(r"^##\s*R(\d+)", read(ROUNDS), re.M))


def in_progress_round():
    """正在做的轮次：有 rNN/_task.md 且台账还没记（取最大）。0 = 没有进行中的轮次。

    ★ R227b 修正：旧版 max_round() 把"目录存在"一律当成"已完成"，于是一旦
      `round.py next` 生成了 r227/_task.md，下一次 status/next/done 就跳到 R228，
      表现成"任务卡丢了"。现在把"有没有 _task.md"作为进行中/已完成的判据。
    """
    best = 0
    done = recorded_rounds()
    for name in os.listdir(REPO):
        m = re.match(r"^r(\d+)$", name)
        if not m:
            continue
        r = int(m.group(1))
        if r in done:
            continue
        if os.path.exists(os.path.join(REPO, name, "_task.md")):
            best = max(best, r)
    return best


def max_round():
    """已完成的最大轮次：**以台账为准**。

    ★ R229b 修正：只按"目录里没有 _task.md"判完成同样会错——先写报告目录、后收尾时，
      目录已经存在但这一轮还没 `done`，`done` 就会把它记成下一轮（R229 被记成 R230）。
      台账（docs/ROUNDS.md）才是"哪轮做完了"的唯一事实来源；台账不存在时才退回扫目录（历史兼容）。
    """
    rec = recorded_rounds()
    if rec:
        return max(rec)
    nums = []
    for name in os.listdir(REPO):
        m = re.match(r"^r(\d+)$", name)
        if m and os.path.isdir(os.path.join(REPO, name)):
            if not os.path.exists(os.path.join(REPO, name, "_task.md")):
                nums.append(int(m.group(1)))
    return max(nums) if nums else 0


def state_steps():
    """把 STATE.md 的「下一步 / 后续」小节拆成条目；折行续写会拼回去。

    ★ 第 369 轮：小节名同时认「下一步」与「后续」。R360 把状态板重写成固定 5 段后，
    小节名从「下一步（按序…）」变成「后续（若要继续）」，而这里只认「下一步」——
    于是 `round.py done` 拿到的目标是空清单的占位串「(下一步清单为空)」，
    R360–R368 九轮的台账「目标」全是这一句。台账是判断"哪轮做完了"的唯一事实来源，
    这种漂移必须在工具层堵死。
    """
    if not os.path.exists(STATE):
        return []
    text = read(STATE)
    # R1763: 必须锚行首且只认二级标题——否则 `### 下一步…` 会抢在 `## 后续` 前面
    m = re.search(r"^##[ \t]*(?:下一步|后续)[^\n]*\n(.*?)(?:\n##[ \t]|\Z)", text, re.S | re.M)
    if not m:
        return []
    steps, cur = [], None
    for line in m.group(1).splitlines():
        s = line.strip()
        mm = re.match(r"^(\d+\.|[-*])\s*(.+)$", s)
        if mm:
            if cur:
                steps.append(cur)
            cur = mm.group(2).strip()
            continue
        if not s:
            continue
        if s.startswith("#"):
            if cur:
                steps.append(cur)
            cur = None
            continue
        if cur is not None:
            # 中文折行直接拼；两侧都是 ASCII 字母数字时补一个空格，免得粘成一个词
            glue = " " if (cur[-1:].isascii() and cur[-1:].isalnum()
                           and s[:1].isascii() and s[:1].isalnum()) else ""
            cur += glue + s
    if cur:
        steps.append(cur)
    return [x for x in steps if "~~" not in x and "[x]" not in x.lower()]


def next_step():
    """从 STATE.md 里取「下一步」清单的第一条未完成项（完整文本，含折行）"""
    steps = state_steps()
    return steps[0] if steps else "(下一步清单为空)"


def cmd_status():
    cur = in_progress_round()
    done = max_round()
    print("当前已完成轮次: R%d" % done)
    if cur:
        print("进行中的轮次   : R%d（任务卡已生成，未收尾）" % cur)
    print("下一步         : %s" % next_step())
    r = cur if cur else done + 1
    task = os.path.join(REPO, "r%d" % r, "_task.md")
    print("本轮任务文件    : R%d %s" % (r, "存在" if os.path.exists(task) else "未生成"))
    return 0


def cmd_next():
    cur = in_progress_round()
    if cur:
        print("已存在进行中的任务卡: %s（不重复生成）" % os.path.join(REPO, "r%d" % cur, "_task.md"))
        return 0
    r = max_round() + 1
    step = next_step()
    d = os.path.join(REPO, "r%d" % r)
    path = os.path.join(d, "_task.md")
    body = """# R%d 任务卡（自动生成，可手改）

## 目标
%s

## 硬性要求
- 构建：`python tools/build.py` 通过且 **0 警告**
- 本轮闸门：见下（全绿）
- 既有闸门零回归；NDS 双哈希逐位不变
- 收尾：写 `r%d/round%d_report.md` → `git commit` → 更新 `docs/STATE.md`

## 验收命令
- build: python tools/build.py
- 闸门: layout-exam
- 闸门: display-exam

## 备注
（在这里记思路、卡点、下一步线索；`round.py done` 不会删这段以前的内容，
 但会把整张卡归档到 docs/ROUNDS.md 的对应小节里）
""" % (r, step, r, r)
    write(path, body)
    print("已生成: %s" % path)
    print("目标  : %s" % step)
    return 0


def current_task_round():
    """本轮：有进行中的任务卡就用它，否则用最大已完成轮次+1"""
    return in_progress_round() or (max_round() + 1)


def task_gates(r):
    path = os.path.join(REPO, "r%d" % r, "_task.md")
    if not os.path.exists(path):
        return []
    return re.findall(r"^-\s*闸门:\s*(\S+)", read(path), re.M)


def run(cmd):
    # 不用 subprocess（沙箱下 CreateProcess 偶发 WinError 5），改用 os.system：
    # 子进程继承当前终端句柄，输出直接可见，返回码与 shell 一致。
    line = " ".join('"%s"' % c if " " in c else c for c in cmd)
    print("$ %s" % line)
    rc = os.system(line)
    return 0 if rc == 0 else 1


def cmd_check(argv):
    full = "--full" in argv
    r = current_task_round()
    rc = run([PY, "tools/build.py"])
    if rc != 0:
        print("[FAIL] 构建失败，先修构建")
        return 1
    gates = task_gates(r) or ["selfcheck"]
    for g in gates:
        rc |= run([PY, "tools/regress.py", "--only", g])
    if full:
        rc |= run([PY, "tools/regress.py"])
    print("[%s] R%d 验收" % ("OK" if rc == 0 else "FAIL", r))
    return 0 if rc == 0 else 1


def head_subject(round_no):
    """★ 第 369 轮：取该轮 git 提交的正文（`R359: xxx` 里的 xxx）。

    为什么以提交主题为准：台账的「目标」是**哪轮做了什么**的唯一记录，
    而它当年是从 STATE.md 抄的——STATE 一漂，台账就跟着错（R321–R358 整 38 轮全写成
    「R320 交付说明」）。提交主题是当时真正干的事，且 `round.py done` 约定在**提交之后**跑，
    所以 HEAD 里一定有它。git 不可用时返回 None，退回原来的取法。
    """
    try:
        out = subprocess.run(["git", "-C", REPO, "log", "--pretty=%s", "-n", "80"],
                             capture_output=True, timeout=30)
        txt = (out.stdout or b"").decode("utf-8", "replace")
    except Exception:
        return None
    pref = "R%d:" % round_no
    for ln in txt.splitlines():
        s = ln.strip()
        if s.startswith(pref):
            body = s[len(pref):].strip()
            if body:
                return body
    return None


def sync_counts():
    """R1653: \u6309\u6587\u4ef6\u771f\u503c\u91cd\u7b97\u5e76\u5199\u56de STATE \u7684\u8ba1\u6570\u8868\u3002"""
    try:
        reg = read(os.path.join(REPO, "tools", "regress.py"))
        n_entries = len(re.findall(r'\(\s*"([a-z0-9\-]+)"\s*,\s*\[\s*"--', reg))
        gates_path = os.path.join(REPO, "docs", "GATES.md")
        n_rows = 0
        if os.path.exists(gates_path):
            g = read(gates_path)
            n_rows = len(re.findall(r"^\|\s*`[a-z0-9_\-]+`\s*\|", g, re.M))
        st = read(STATE)
        st2 = re.sub(r"(\|\s*regress \u6761\u76ee\s*\|\s*)\d+(\s*\|)", r"\g<1>%d\2" % n_entries, st, count=1)
        st2 = re.sub(r"(\|\s*GATES \u884c\s*\|\s*)\d+(\s*\|)", r"\g<1>%d\2" % n_rows, st2, count=1)
        if st2 != st:
            write(STATE, st2)
            print("\u8ba1\u6570\u540c\u6b65: regress=%d GATES=%d" % (n_entries, n_rows))
        return 0
    except Exception as e:
        print("\u8ba1\u6570\u540c\u6b65\u5931\u8d25: %s" % e)
        return 1


def cmd_done(argv):
    note = " ".join(argv) or "(未写说明)"
    r = in_progress_round() or (max_round() + 1)
    task = os.path.join(REPO, "r%d" % r, "_task.md")
    goal = head_subject(r) or next_step()          # ★ 第 369 轮：提交主题优先
    if os.path.exists(task):
        m = re.search(r"##\s*目标\s*\n(.+?)(?:\n##|\Z)", read(task), re.S)
        if m and not head_subject(r):
            goal = m.group(1).strip()
    entry = "## R%d\n\n- 目标：%s\n- 结果：%s\n\n" % (r, goal, note)
    old = read(ROUNDS) if os.path.exists(ROUNDS) else "# 轮次台账\n\n"
    write(ROUNDS, old.rstrip("\n") + "\n\n" + entry)
    if os.path.exists(task):
        os.remove(task)
    sync_counts()   # R1653: \u8bb0\u8d26\u540c\u65f6\u540c\u6b65\u8ba1\u6570\u8868
    print("已记入台账: R%d" % r)
    return 0


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 0
    cmd = sys.argv[1]
    if cmd == "status":
        return cmd_status()
    if cmd == "next":
        return cmd_next()
    if cmd == "check":
        return cmd_check(sys.argv[2:])
    if cmd == "done":
        return cmd_done(sys.argv[2:])
    print(__doc__)
    return 1


if __name__ == "__main__":
    sys.exit(main())
