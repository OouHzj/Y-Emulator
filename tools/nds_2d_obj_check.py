# -*- coding: utf-8 -*-
"""R1774: NDS 2D 三图层（BG0+BG1+OBJ）逐像素归因校验器（含地面真值 + 反例自检）。

检验四件事：
  1) 2D 地面真值：samples/nds-2d.nds 主屏必须为 红 64 / 蓝 49088（锁住 BMP BGRA 通道顺序）
  2) 三图层颜色计数：samples/nds-2d-obj.nds 主屏精确等于
       红(BG0)=20480 / 绿(BG1)=22016 / 黄(OBJ#0)=4096 / 白(OBJ#1夹层)=2048 / 青(OBJ#2半透明)=512 / 蓝=0
  3) 空间归因（bbox/采样点）：
       - OBJ#1 夹层左侧 (112, 144) 必须是绿（BG1 prio0 遮挡 OBJ#1 prio1）
       - OBJ#1 夹层右侧 (144, 144) 必须是白（OBJ#1 prio1 覆盖 BG0 prio2）
       - OBJ#0 跨界两侧 (112, 64) 与 (144, 64) 都是黄（同 prio0 OBJ > BG1）
       - OBJ#2 透明回退 (16, 16) 为青、(20, 16) 为绿
  4) 反例自检（每次重放）：把白像素清半或交换通道，judge() 必须拒绝。
"""
import io
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.append(HERE)

RED = (0xFF, 0x00, 0x00)
GREEN = (0x00, 0xFF, 0x00)
BLUE = (0x00, 0x00, 0xFF)
YELLOW = (0xFF, 0xFF, 0x00)
WHITE = (0xFF, 0xFF, 0xFF)
CYAN = (0x00, 0xFF, 0xFF)

EXPECTED = {
    RED: 20480,
    GREEN: 22016,
    YELLOW: 4096,
    WHITE: 2048,
    CYAN: 512,
}

GROUND_TRUTH = {RED: 64, BLUE: 49088}

PROBES = [
    ((112, 64), YELLOW, "OBJ#0左侧(同prio0 OBJ>BG1)"),
    ((144, 64), YELLOW, "OBJ#0右侧(OBJ>BG0)"),
    ((112, 144), GREEN, "OBJ#1夹层左侧(BG1 prio0 遮挡 OBJ#1 prio1)"),
    ((144, 144), WHITE, "OBJ#1夹层右侧(OBJ#1 prio1 覆盖 BG0 prio2)"),
    ((16, 16), CYAN, "OBJ#2不透明半区"),
    ((20, 16), GREEN, "OBJ#2透明像素回退到BG1"),
]


def load_top_rgb(bmp_path):
    """读取 256x384 BMP 的上半屏（256x192）为 list[(R,G,B)]，严格按 BGRA 字节序。"""
    d = io.open(bmp_path, "rb").read()
    off = struct.unpack_from("<I", d, 10)[0]
    w = struct.unpack_from("<i", d, 18)[0]
    h_raw = struct.unpack_from("<i", d, 22)[0]
    bpp = struct.unpack_from("<H", d, 28)[0] // 8
    top_down = h_raw < 0
    h = abs(h_raw)
    stride = (w * bpp + 3) & ~3
    px = []
    # 主屏（Engine A）位于 BMP 下半或上半？逐行读取整幅，按需取 256x192
    # 注意：nds-2d-layers 在上半/下半哪块由 POWCNT1 bit15 决定（0x0203 bit15=0 -> Engine A 在下屏 y=192..383）
    for y in range(h):
        row = off + (y if top_down else (h - 1 - y)) * stride
        for x in range(w):
            o = row + x * bpp
            px.append((d[o + 2], d[o + 1], d[o]))
    return w, h, px


def split_active_screen(w, h, px):
    """返回非全黑的那块 256x192 屏幕像素数组（Engine A，y=192..383 或 y=0..191）。"""
    half = w * (h // 2)
    top = px[:half]
    bot = px[half:]
    top_nz = sum(1 for c in top if c != (0, 0, 0))
    bot_nz = sum(1 for c in bot if c != (0, 0, 0))
    return bot if bot_nz >= top_nz else top


def count_colors(screen):
    out = {}
    for c in screen:
        out[c] = out.get(c, 0) + 1
    return out


def judge_screen(screen):
    """纯函数判据：输入 256x192 RGB 列表，返回 (ok, reasons)。"""
    reasons = []
    if len(screen) != 256 * 192:
        return False, ["像素总数 %d != 49152" % len(screen)]
    cnt = count_colors(screen)
    for col, exp in EXPECTED.items():
        got = cnt.get(col, 0)
        if got != exp:
            reasons.append("颜色%s=%d 期望=%d" % (col, got, exp))
    extra = sum(v for k, v in cnt.items() if k not in EXPECTED)
    if extra != 0:
        reasons.append("未预期颜色像素=%d（期望 0）" % extra)
    for (x, y), exp, desc in PROBES:
        got = screen[y * 256 + x]
        if got != exp:
            reasons.append("探针(%d,%d)[%s]=%s 期望=%s" % (x, y, desc, got, exp))
    return len(reasons) == 0, reasons


def run_shot(exe, rom_rel, shot_rel):
    shot_abs = os.path.join(REPO, shot_rel)
    if os.path.exists(shot_abs):
        os.remove(shot_abs)
    r = subprocess.run(
        [exe, "--play", rom_rel, "--play-frames", "3", "--play-shot", shot_rel],
        cwd=REPO,
        capture_output=True,
        timeout=300,
    )
    if not os.path.exists(shot_abs):
        return None, "未生成截图 rc=%d" % r.returncode
    w, h, px = load_top_rgb(shot_abs)
    return split_active_screen(w, h, px), None


def check_ground_truth(exe):
    scr, err = run_shot(exe, "samples/nds-2d.nds", "build/obj3l-gt.bmp")
    if err:
        return False, "地面真值失败: " + err
    cnt = count_colors(scr)
    r = cnt.get(RED, 0)
    b = cnt.get(BLUE, 0)
    if r != GROUND_TRUTH[RED] or b != GROUND_TRUTH[BLUE]:
        return False, "地面真值漂移: 红=%d 蓝=%d（期望 64 / 49088）" % (r, b)
    return True, "地面真值 OK（红 64 / 蓝 49088）"


def selftest_counterexamples(good_screen):
    """反例自检：通道互换、破坏夹层、破坏透明回退都必须被拒绝。"""
    # 反例 1：R/B 通道读反
    swapped = [(b, g, r) for (r, g, b) in good_screen]
    ok1, _ = judge_screen(swapped)
    if ok1:
        return False, "反例1(R/B互换)竟通过"
    # 反例 2：把 OBJ#1 夹层左侧改成白（模拟 BG1 未能遮挡 prio1 OBJ）
    bad_sandwich = list(good_screen)
    bad_sandwich[144 * 256 + 112] = WHITE
    ok2, _ = judge_screen(bad_sandwich)
    if ok2:
        return False, "反例2(夹层失效)竟通过"
    # 反例 3：把 OBJ#2 透明像素改成青（模拟透明回退失效）
    bad_trans = list(good_screen)
    bad_trans[16 * 256 + 20] = CYAN
    ok3, _ = judge_screen(bad_trans)
    if ok3:
        return False, "反例3(透明回退失效)竟通过"
    return True, "3 反例均拒绝"


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = os.path.join(REPO, "build", "hmds.exe")
    if not os.path.exists(exe):
        print("FAIL: 缺 build/hmds.exe")
        return 1
    rom_rel = "samples/nds-2d-obj.nds"
    if not os.path.exists(os.path.join(REPO, rom_rel)):
        print("FAIL: 缺 " + rom_rel)
        return 1

    gt_ok, gt_msg = check_ground_truth(exe)
    if not gt_ok:
        print("FAIL: " + gt_msg)
        return 1

    scr, err = run_shot(exe, rom_rel, "build/obj3l-check.bmp")
    if err:
        print("FAIL: " + err)
        return 1

    ok, reasons = judge_screen(scr)
    if not ok:
        print("FAIL: " + "; ".join(reasons[:6]))
        return 1

    ce_ok, ce_msg = selftest_counterexamples(scr)
    if not ce_ok:
        print("FAIL: " + ce_msg)
        return 1

    print("OK: 三图层 红20480/绿22016/黄4096/白2048/青512 + %s + %s" % (gt_msg, ce_msg))
    return 0


if __name__ == "__main__":
    sys.exit(main())
