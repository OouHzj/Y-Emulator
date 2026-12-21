# -*- coding: utf-8 -*-
"""R1269: 校准 `docs/PLAN_ANDROID_NEXT50.md` —— 逐条查证 R205–R254 的落地情况。

**为什么不能只改编号**：那 50 条是 R204 时代写的计划，**现在已经是 R1269**。
把 R205 改成 R1269 等于**篡改历史**。正确做法是保留原表，另加一份
**「计划 vs 实际」对照**，每条的落地轮次都有据可查。

**查证方法**：每条给一组关键词，在
  · `tools/mk_android.py`（安卓实现，由它生成整个工程）
  · `docs/ROUNDS.md`（轮次台账，R227 起）
里搜。命中则报"有证据"，并给出 ROUNDS.md 里**最后一次**命中的轮次。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# (轮, 摘要, [关键词...]) —— 关键词要求足够特异，避免"设置"这种泛词
ITEMS = [
    ("R205", u"虚拟按键可拖拽 + 位置/大小持久化", [u"pad.nx", u"pad.ny", u"可拖"]),
    ("R206", u"按键透明度/大小/间距可调", [u"pad.alpha", u"pad.size", u"透明度"]),
    ("R207", u"音频输出 AudioTrack + 音量/静音", [u"AudioTrack", u"audio.vol", u"audio.muted"]),
    ("R208", u"存档/读档 10 槽 + 缩略图", [u"saveToSlot", u"loadFromSlot", u"thumbnail"]),
    ("R209", u"金手指文本导入 + 开关（复用 cheat 引擎）", [u"nativeCheat", u"applyCheatsByName"]),
    ("R210", u"倍速 0.25x-4x 与快进按住", [u"emu.speed", u"g_fastHold", u"setSpeed"]),
    ("R211", u"截图 + 录屏", [u"MediaRecorder", u"mp4Loop", u"截图"]),
    ("R212", u"横竖屏切换 + 全屏沉浸", [u"emu.orient", u"immersive", u"全屏"]),
    ("R213", u"游戏库（导入即入库、最近/收藏、封面）", [u"libUpsert", u"library", u"封面"]),
    ("R214", u"崩溃兜底（UncaughtExceptionHandler）", [u"UncaughtException", u"crash"]),
    ("R215", u"手势：双指缩放、单指滑动=方向", [u"ScaleGesture", u"gesture", u"双指"]),
    ("R216", u"快捷键条可收起", [u"快捷键", u"quickBar"]),
    ("R217", u"触屏校准", [u"cal.sx", u"cal.ox", u"校准"]),
    ("R218", u"外接手柄映射", [u"KEYCODE_BUTTON", u"InputDevice", u"手柄"]),
    ("R219", u"按键震动反馈", [u"Vibrator", u"震动"]),
    ("R220", u"电池/温度友好：帧率上限、后台暂停", [u"g_paused", u"帧率上限"]),
    ("R221", u"多语言 中/英", [u"ui.lang", u"STR = {"]),
    ("R222", u"深色/浅色主题 + 主色", [u"ui.theme", u"ui.palette"]),
    ("R223", u"首次启动引导三步", [u"onboard.done", u"showOnboardStep"]),
    ("R224", u"设置页整合（抽屉）", [u"buildDrawer", u"drawer"]),
    ("R225", u"J2ME MIDlet 在安卓上跑", [u"midp", u"MIDlet", u"jvm"]),
    ("R226", u"N64 / DOS 在安卓上跑", [u"n64", u"dos"]),
    ("R227", u"录像回放（跨端 replay 格式）", [u"replay", u"回放"]),
    ("R228", u"联机对打（局域网 TCP）", [u"TCP", u"联机", u"socket"]),
    ("R229", u"云同步（WebDAV/HTTP）", [u"WebDAV", u"云同步"]),
    ("R230", u"存档压缩与批量导出 zip", [u"ZipOutputStream", u"zip"]),
    ("R231", u"金手指库（GameShark/CodeBreaker/AR）", [u"GameShark", u"CodeBreaker", u"ActionReplay"]),
    ("R232", u"多窗口/分屏（安卓12+）", [u"multiWindow", u"分屏"]),
    ("R233", u"TV/手柄模式 leanback", [u"leanback", u"Android TV"]),
    ("R234", u"ROM 格式识别增强（zip/7z/cue/bin/m3u）", [u"zip", u"cue", u"m3u"]),
    ("R235", u"配置导入导出（与桌面同格式）", [u"导出配置", u"exportConfig"]),
    ("R236", u"游戏库与桌面共用 library.json", [u"library.json"]),
    ("R237", u"存档格式与桌面双向兼容", [u".sav", u"state"]),
    ("R238", u"日志导出", [u"export-log", u"日志导出"]),
    ("R239", u"崩溃报告本地保存", [u"crash", u"崩溃报告"]),
    ("R240", u"性能剖析页", [u"perf", u"帧耗时"]),
    ("R241", u"NDS 麦克风（RECORD_AUDIO）", [u"RECORD_AUDIO", u"麦克风"]),
    ("R242", u"摄像头（CAMERA）", [u"CAMERA", u"摄像头"]),
    ("R243", u"传感器（重力/陀螺）", [u"SensorManager", u"传感器"]),
    ("R244", u"无障碍（TalkBack/大字体）", [u"contentDescription", u"无障碍"]),
    ("R245", u"签名配置 release keystore", [u"keystore", u"y-release.jks"]),
    ("R246", u"混淆与体积优化 R8", [u"minifyEnabled", u"R8"]),
    ("R247", u"分 ABI 出包 arm64", [u"arm64-v8a", u"abiFilters"]),
    ("R248", u"一键构建脚本 tools/build_apk.py", [u"build_android.py", u"build_apk"]),
    ("R249", u"安装包自检（启动跑 native 自检）", [u"selfcheck", u"自检"]),
    ("R250", u"内测说明与免责声明", [u"免责", u"内测"]),
    ("R251", u"崩溃与 ANR 处理 + 导出日志按钮", [u"ANR", u"导出日志"]),
    ("R252", u"兼容性矩阵", [u"兼容性", u"COMPAT"]),
    ("R253", u"回归脚本扩展 adb 装机冒烟", [u"adb", u"冒烟"]),
    ("R254", u"安卓内测包 v1", [u"dist/Y-", u"release.apk"]),
]


def load(path):
    if not os.path.exists(path):
        return u""
    return io.open(path, encoding="utf-8", errors="replace").read()


def last_round_for(kw, rounds_text):
    """在 ROUNDS.md 里找含 kw 的最后一条 R#### 标题"""
    best = None
    cur = None
    for ln in rounds_text.split(u"\n"):
        m = re.match(r"^## (R\d+)$", ln.strip())
        if m:
            cur = m.group(1)
        elif kw in ln and cur:
            best = cur
    return best


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    gen_parts = [load(os.path.join(REPO, "tools", "mk_android.py"))]
    src_root = os.path.join(REPO, "android_src")
    if os.path.isdir(src_root):
        for r, _ds, fs in os.walk(src_root):
            for fn in sorted(fs):
                gen_parts.append(load(os.path.join(r, fn)))
    gen = u"\n".join(gen_parts)
    rounds = load(os.path.join(REPO, "docs", "ROUNDS.md"))
    if not gen.strip() or not rounds:
        print(u"FAIL: 缺 mk_android.py/android_src 或 ROUNDS.md")
        return 1

    done, partial, missing = 0, 0, 0
    lines = []
    lines.append(u"| 原计划 | 内容 | 证据 | 状态 |")
    lines.append(u"|---|---|---|---|")

    for rid, title, kws in ITEMS:
        hits_gen = [k for k in kws if k in gen]
        hits_rnd = []
        for k in kws:
            r = last_round_for(k, rounds)
            if r:
                hits_rnd.append(r)

        if hits_gen and hits_rnd:
            st = u"✅ 已实现"
            ev = u"代码 `%s` · 台账 %s" % (hits_gen[0], hits_rnd[-1])
            done += 1
        elif hits_gen:
            st = u"✅ 代码在"
            ev = u"代码 `%s`（台账无记录）" % hits_gen[0]
            done += 1
        elif hits_rnd:
            st = u"⚠️ 仅台账提及"
            ev = u"台账 %s" % hits_rnd[-1]
            partial += 1
        else:
            st = u"❌ 未见证据"
            ev = u"—"
            missing += 1
        lines.append(u"| %s | %s | %s | %s |" % (rid, title, ev, st))

    table = u"\n".join(lines)
    print(table)
    print()
    print(u"统计：已实现 %d · 仅提及 %d · 未见 %d（共 %d）" % (done, partial, missing, len(ITEMS)))
    print(u"OK: 50 条查证完毕")
    return 0


if __name__ == "__main__":
    sys.exit(main())