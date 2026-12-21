#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""package.py —— ★ 第 132 轮：打一个"解压即跑"的 Windows 内测包

为什么要有脚本而不是手工拷文件：手工拷出来的包**每次都不一样**（漏 theme.json、漏 display.json、
README 还是上一轮的），而这恰恰是内测最容易出问题的地方。脚本化之后，包的构成是确定的，
并且打完后会**在包内目录里跑一遍自检**（--selfcheck / --version），确认这个包真的能跑。

产物：
  dist/Y-<日期>-win64/
    hmds.exe            主程序
    theme.json          主题（可手改；缺失则用内置默认）
    display.json        显示设置（缩放/滤波/扫描线）
    README.txt          内测说明（快捷键、日志导出、自检）
    rom/                放卡带的地方（**不打包任何商业 ROM**）
    启动.cmd            双击启动（ASCII 正文，避免 cmd 把 BOM 当命令执行）
  dist/Y-<日期>-win64.zip

用法：
  python tools/package.py                # 用现有 build/hmds.exe 打包
  python tools/package.py --build        # 先跑 tools/build.py 再打包
  python tools/package.py --no-zip       # 只出目录
  python tools/package.py --round-name --with-atlas   # 本地 2K 图集版，校验指定 R1908 包
  HMDS_KEEP_OLD_PACKAGES=1 可在连续打包和回归时保留旧日期的目录、ZIP 和 APK。
"""
import io
import hashlib
import datetime
import os
import shutil
import subprocess
import sys
import re
import zipfile

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")

# ★ 第 148 轮修：本脚本原来用 "⇒" 打印结论，而在 GBK 控制台/管道下写 stdout 会直接抛
#   UnicodeEncodeError —— 自检明明过了，脚本却以 1 退出（回归里 `package` 闸门因此长期假失败）。
#   两道保险：① 把 stdout/stderr 强制成 UTF-8 且**不可编码字符替换**而不是抛异常；
#             ② 结论行改成纯 ASCII。
for _s in (sys.stdout, sys.stderr):
    try:
        _s.reconfigure(encoding="utf-8", errors="replace")
    except Exception:
        pass

README = """\
Y 电脑端游戏库（本地内测）
=============================================================================
【怎么跑】
  1) 双击 `启动.cmd`，或直接运行 `hmds.exe`
  2) “添加游戏”或 Ctrl + O 可多选文件，只登记原路径。也可将游戏放在 rom 文件夹，按 R 扫描。
  3) / 或 Ctrl + F 搜索标题、标签。双击游戏、按 Enter 或点“启动游戏”进入。Tab 切回游戏库。
     H 切换高清图块，按 ROM 指纹匹配。首次默认关闭，正常退出后记住选择和排序。
     F 收藏，G 标签，S 排序，K 平台，O 新窗口，Page Up / Page Down 翻页。
     F1 打开快捷设置，可调整 NDS 高清渲染和双屏布局。“完整设置”保留原版设置面板。
     {art_note}
     也可以使用命令行 hmds.exe --rom <卡带路径>。
     支持的扩展名（按扩展名自动选核）：
       .nds        NDS
       .gba        GBA
       .gb .gbc    GB / GBC
       .nes        NES / FC
       .md .gen .smd .bin   MD / Genesis
       .pce .tg16  PCE / PC Engine
       .ws .wsc    WonderSwan / Color
       .sfc .smc   SFC / SNES
       .n64 .z64   N64（实验）
       .com        DOS（实验，仅 .COM + 文本模式）
  3) 没有卡带时程序也能起来：主界面可以浏览 rom/ 目录、改设置、看关于。

【十个核到底能跑到什么程度 —— 请按这张表期待】
  核      状态      能跑什么                              已知限制
  ----    --------  ------------------------------------  ------------------------------
  NDS     较好      真实商业卡带（实测牧场物语精灵驿站）  部分特效/声音细节未对齐
  GBA     可玩      演示 ROM + 真实样例                   无 RTC、部分音效
  GB/GBC  可玩      演示 ROM + 真实样例                   GBC 双速/HDMA 未全
  NES     可玩      演示 ROM                              MMC3 IRQ 时序近似
  MD      可玩      演示 ROM                              只支持 3 键手柄
  PCE     可玩      演示 ROM                              只支持 1P、2 键
  WSC     可玩      演示 ROM                              声音简化
  SFC     可玩      演示 ROM                              512 宽高分辨率未做
  N64     实验      **只能跑本项目的演示 ROM**            无真启动流程/纹理/VI
  DOS     实验      **只能跑 .COM + 文本模式**            无 EXE/文件/图形模式
  Java    实验      手写 MIDlet 演示（画布/PNG/字库）     无 long/异常/真实 MIDP 库

  "较好/可玩"= 画面能自己跑起来且有机器断言；**不等于**所有商业卡带都能玩。
  N64/DOS/Java 三项**明确是实验性质**，跑不了真游戏，只用于验证通路。

【键位】（全部可在设置面板里改，改完存 keymap.json）
  X=A  Z=B  回车=Start  退格=Select  Q=L  W=R   （触摸 = 鼠标点下屏）
  F1 设置面板  F2 金手指面板  Tab 开关面板  Esc 关面板/退出
  F5 落盘存档  F6 即时存档  F7 即时读档  F8 截图   F9/F10 切换存档槽
  - / = 调速（0.25x~4x）    [ / ] 音量    F11 连发    F4 倒带

【出问题了怎么办 —— 请把这两样给我】
  0) 先确认包是完整的：在本目录运行 `hmds.exe --verify-package .`
   （对照 MANIFEST.txt 逐个复算大小与 sha256，少的/多的/被改过的都会列出来）
1) 双击运行：`hmds.exe --selfcheck`，把窗口里的 "自检结论" 那一行发我
     （现在覆盖 13 项 / 338 条断言，含 N64/DOS/JVM，且**不需要任何卡带**）
  2) 再运行：`hmds.exe --export-log out.zip`，把 out.zip 发我
     （里面是本次日志 + 上一轮日志 + 系统/构建信息 + 主题 + 崩溃现场）
  崩溃时会自动在 `crash/` 下留报告与日志快照；重开程序也会提示。
  注意：日志里不含任何卡带内容。

【这个包里有什么】
  有：10 个核 + Java 运行环境、设置面板、金手指、即时存档、倒带、录像/回放、
      手柄（XInput）、主题编辑器、中英双语、截图、日志导出、崩溃兜底、自检。
  没有：任何商业卡带（请自备）、Android/Mac/Linux 的成品包
      （Android 是可编译工程、Mac/Linux 有 headless CLI 与 SDL2 源码，见仓库）。
  内存：常驻约 20MB（NDS 加载后约 60MB），设置面板里能看到实时占用。

【开发】
  构建：python tools/build.py     回归：python tools/regress.py（67 项闸门）
  打包：python tools/package.py   跨平台 CLI：python tools/build.py --cli
"""


LAUNCH_CMD = (
    "@echo off\r\n"
    "rem HMDS launcher (ASCII only on purpose: cmd treats a UTF-8 BOM as a command)\r\n"
    "rem If rom\\ is empty, the app still starts: browse Rom Library / Settings / About.\r\n"
    "cd /d \"%~dp0\"\r\n"
    "rem Start anyway even when rom\\ is empty: library/settings/about are available.\r\n"
    "if \"%~1\"==\"\" (start \"\" hmds.exe & exit /b)\r\n"
    "hmds.exe %*\r\n"
    "if errorlevel 1 pause\r\n"
)


def run(args, cwd):
    """跑子进程并返回 (exit, stdout 摘要)。不捕获就直接继承，便于看输出。"""
    try:
        r = subprocess.run(args, cwd=cwd, timeout=300)
        return r.returncode
    except Exception as e:                      # noqa: BLE001
        print("  [警告] 无法执行 %s：%s" % (args, e))
        return -1


def local_atlas():
    """Return only the files in the audited, standalone HD 2.0 R1911 package.

    Do not copy a user's working nds-hd/ tree into a portable package. A release
    requested with --with-atlas must fail rather than silently ship sample art.
    """
    src = os.path.join(REPO, "dist", "Y-1.1911-nds-hd-2k-atlas.zip")
    expected = "1690b53867c2ff866298e2a3aec3822122666d40a94ad601a7a4f3a80b8c8f5e"
    names = ["nds-hd/D19B7555C847DD76/" + n for n in ("atlas.txt", "atlas_00.png", "atlas_01.png", "atlas_02.png")]
    with open(src, "rb") as src_file:
        if hashlib.sha256(src_file.read()).hexdigest() != expected:
            raise ValueError("R1911 外置图集校验失败")
        with zipfile.ZipFile(src_file) as z:
            if sorted(z.namelist()) != names:
                raise ValueError("图集文件清单异常")
            content = {name: z.read(name) for name in names}
    if len(content[names[0]].splitlines()) != 3802:
        raise ValueError("应包含 3802 块图集记录")
    return content


def main(argv):
    do_build = "--build" in argv
    no_zip = "--no-zip" in argv
    artwork = local_atlas() if "--with-atlas" in argv else None
    keep_old = os.environ.get("HMDS_KEEP_OLD_PACKAGES") == "1"

    if do_build:
        print("== 构建 ==")
        p = os.path.join(REPO, "tools", "build.py")
        if run([sys.executable, p], REPO) != 0:
            print("构建失败，中止打包")
            return 1

    if not os.path.exists(EXE):
        print("找不到 %s —— 先跑 python tools/build.py" % EXE)
        return 1

    # R1720: 打包前先校验性能基线（退化就不出包）
    #   为什么放在这里：出包是「把当前快照交给别人」的时刻，
    #   带着明显退化的性能去内测，比出包后被告知更糟。
    # R1752: \u51fa\u5305\u65f6\u6253\u5370\u8d35\u95f8\u95e8\u8017\u65f6\uff08\u8ba9\u300c\u4ee3\u4ef7\u300d\u51fa\u73b0\u5728\u4eba\u771f\u4f1a\u770b\u7684\u5730\u65b9\uff09
    _gt = os.path.join(REPO, "build", "gate_times.json")
    if os.path.exists(_gt):
        try:
            import json as _json
            _d = _json.loads(io.open(_gt, encoding="utf-8").read())
            _items = "\u3001".join("%s %.1fs" % (k, v) for k, v in sorted(_d.get("gates", {}).items(), key=lambda kv: -kv[1]))
            print("\u8d35\u95f8\u95e8\u8017\u65f6\uff1a\u5408\u8ba1 %.1fs\uff08%s\uff09" % (float(_d.get("total", 0)), _items))
        except Exception as _e:
            print("\u8d35\u95f8\u95e8\u8017\u65f6\uff1a\u8bfb\u53d6\u5931\u8d25 %s" % _e)
    else:
        print("\u8d35\u95f8\u95e8\u8017\u65f6\uff1a\u672a\u8bb0\u5f55\uff08\u8dd1 python tools/gate_times.py --write\uff09")

    # R1756: \u8d85\u9884\u7b97\u63d0\u9192\uff08\u4e0d\u963b\u65ad\u51fa\u5305\uff09
    _budget = os.path.join(REPO, "tools", "gate_budget.py")
    if os.path.exists(_budget):
        _rb = run([sys.executable, "-I", _budget], REPO)
        if _rb != 0:
            print("  [\u63d0\u9192] \u8d35\u95f8\u95e8\u8017\u65f6\u8d85\u51fa\u9884\u7b97\uff0c\u8bf7\u770b\u4e0a\u4e00\u884c\uff08\u4e0d\u963b\u65ad\u51fa\u5305\uff09")

    _perf = os.path.join(REPO, "tools", "perf_snapshot.py")
    if os.path.exists(_perf):
        print("== 性能基线校验 ==")
        if run([sys.executable, "-I", _perf, "--check"], REPO) != 0:
            print("性能基线校验未通过，停止打包")
            return 1

    stamp = datetime.date.today().strftime("%Y%m%d")
    name = "Y-%s-win64" % stamp
    # ★ 第 287 轮：版本号统一从 src/version.h 读（包名/清单/打印三处同源）
    try:
        _vh = open(os.path.join(REPO, "src", "version.h"), encoding="utf-8").read()
        APP_VER = re.search(r'HMDS_VERSION\s+"([^"]+)"', _vh).group(1)
        APP_ROUND = re.search(r"HMDS_ROUND\s+(\d+)", _vh).group(1)
    except Exception:
        APP_VER, APP_ROUND = "0.0.0", "0"
    if "--round-name" in argv:
        if not re.fullmatch(r"[0-9]+(?:[.][0-9]+)*", APP_VER) or APP_ROUND == "0":
            print("版本号或轮次无效，停止打包")
            return 1
        keep_old = True
        name = "Y-%s-r%s-win64" % (APP_VER, APP_ROUND)
    out = os.path.join(REPO, "dist", name)

    # ★ 第 148 轮：清掉**旧日期**的产物。dist 里堆着前几天的 Y-YYYYMMDD-win64(.zip) 时，
    #   回归的 package 闸门会去检查每一个旧目录，主程序换代后旧目录迟早缺文件 → 假失败。
    #   只删严格匹配 `Y-8位数字-win64` 的目录与同名 zip，别的一概不碰。
    dist = os.path.join(REPO, "dist")
    if not keep_old and os.path.isdir(dist):
        import re as _re
        pat = _re.compile(r"^Y-\d{8}-win64(\.zip)?$")
        for entry in sorted(os.listdir(dist)):
            if not pat.match(entry) or entry.startswith(name):
                continue
            p = os.path.join(dist, entry)
            try:
                if os.path.isdir(p):
                    shutil.rmtree(p)
                else:
                    os.remove(p)
                print("  [清理] 旧产物 %s" % entry)
            except OSError as exc:
                print("  [提示] 旧产物删不掉（%s）: %s" % (entry, exc))

    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(out)
    os.makedirs(os.path.join(out, "rom"), exist_ok=True)

    # ★ 第 496 轮：**白名单**。每写一个文件就登记，最后"目录 == 清单 == zip"三者同源。
    #   动因：R493 起清单在**自检之前**生成，而自检会在包目录里写日志；zip 又只清 3 个已知垃圾名。
    #   于是包里可能出现清单外的文件 —— 用户拿清单去校验必然对不上，等于凭证作废。
    keep = []

    # 1) 主程序
    shutil.copy2(EXE, os.path.join(out, "hmds.exe"))
    keep.append("hmds.exe")

    # 1.5) ★ 第 173 轮：把内测说明一起打进包（README 是速查，这份是"能玩/不能玩"的完整口径）
    notes = os.path.join(REPO, "docs", "BETA_NOTES.md")
    if os.path.exists(notes):
        with open(notes, encoding="utf-8") as f:
            body = f.read()
        with open(os.path.join(out, "内测说明.txt"), "w", encoding="utf-8", newline="\r\n") as f:
            f.write(body)
        keep.append("内测说明.txt")
    else:
        print("  [提示] 仓库没有 docs/BETA_NOTES.md，包里不带内测说明")

    # R1754: \u5305\u5185\u8bf4\u660e\u8ffd\u52a0\u300c\u81ea\u8bc1\u5f00\u9500\u300d\u4e00\u8282\uff08\u7528\u6237\u4fa7\u53ef\u89c1\uff09
    _note = os.path.join(out, "\u5185\u6d4b\u8bf4\u660e.txt")
    if os.path.exists(_note):
        _lines = [u"", u"", u"== \u8fd9\u4e2a\u5305\u600e\u4e48\u81ea\u8bc1 ==", u""]
        _gt = os.path.join(REPO, "build", "gate_times.json")
        if os.path.exists(_gt):
            try:
                import json as _json2
                _gd = _json2.loads(io.open(_gt, encoding="utf-8").read())
                _lines.append(u"\u51fa\u5305\u524d\u8dd1\u7684\u8d35\u95f8\u95e8\u5408\u8ba1 %.1f \u79d2\uff1a%s" % (
                    float(_gd.get("total", 0)),
                    u"\u3001".join("%s %.1fs" % (k, v) for k, v in sorted(_gd.get("gates", {}).items(), key=lambda kv: -kv[1]))))
            except Exception:
                _lines.append(u"\u8d35\u95f8\u95e8\u8017\u65f6\uff1a\u8bfb\u53d6\u5931\u8d25")
        else:
            _lines.append(u"\u8d35\u95f8\u95e8\u8017\u65f6\uff1a\u672a\u8bb0\u5f55")
        _lines.append(u"")
        _lines.append(u"\u8fd9\u4e9b\u6570\u5b57\u4e0d\u662f\u5ba3\u4f20\uff0c\u662f\u6bcf\u8f6e\u5f52\u96c6\u90fd\u4f1a\u91cd\u65b0\u6d4b\u7684\u4e8b\u5b9e\uff1a")
        _lines.append(u"  - \u56de\u5f52\u9879\u6570\u4e0e\u95f8\u95e8\u6570\u5199\u5728 docs/GATES.md\uff0c\u6bcf\u8f6e `python tools/regress.py` \u5b9e\u8dd1\uff1b")
        _lines.append(u"  - \u6027\u80fd\u4e0e\u6296\u52a8\u7531 `tools/perf_snapshot.py` \u4e0e `tools/perf_jitter.py` \u91cd\u6d4b\uff1b")
        _lines.append(u"  - \u4f60\u4e5f\u53ef\u4ee5\u81ea\u5df1\u9a8c\uff1a`hmds.exe --selfcheck`\u3001`hmds.exe --verify-package .`\u3002")
        with open(_note, "a", encoding="utf-8", newline="\r\n") as _f:
            _f.write("\n".join(_lines) + "\n")
        print("  \u5305\u5185\u8bf4\u660e\u5df2\u8ffd\u52a0\u300c\u81ea\u8bc1\u5f00\u9500\u300d\u4e00\u8282")

    # 1.6) ★ 第 357 轮：出包前给 rom/ 做一次体检（--check-rom --json），结果一起进包。
    #   为什么放在打包里：出包是最容易"带着坏 ROM 去内测"的时刻。
    #   注意：这不是**放行条件**（开发者手里有临时坏文件也正常），只是留证 + 提醒。
    print("== ROM 体检 ==")
    try:
        # 用**相对路径 + REPO 作为工作目录**，这样 roms.json 里不会出现本机绝对路径（会随包发出去）
        r = subprocess.run([os.path.join(out, "hmds.exe"), "--check-rom", "rom", "--json"],
                           cwd=REPO, capture_output=True, timeout=600)
        rom_report = (r.stdout or b"").decode("utf-8", "replace").strip()
        rc = r.returncode
    except Exception as e:
        rom_report, rc = "{\"error\": \"%s\"}" % str(e).replace('"', "'"), -1
    if rom_report:
        with open(os.path.join(out, "roms.json"), "w", encoding="utf-8", newline="\n") as fp:
            fp.write(rom_report + "\n")
        keep.append("roms.json")
        print("  --check-rom exit=%d → roms.json（%d 字节）" % (rc, len(rom_report)))
        if rc == 2:
            print("  [提示] rom/ 里有卡带没通过体检（详见包内 roms.json）——不影响出包，但内测前值得看一眼")
    else:
        print("  [提示] 没拿到体检输出（rom/ 可能是空的）")

    # 2) 配置：主题与显示设置（有就用仓库里的，没有就留空让程序用内置默认）
    for f in ("theme.json", "display.json"):
        src = os.path.join(REPO, f)
        if os.path.exists(src):
            shutil.copy2(src, os.path.join(out, f))
            keep.append(f)
        else:
            print("  [提示] 仓库没有 %s，包里不带（程序会用内置默认）" % f)

    # 2.5) ★ 第 492 轮：发布说明（含「已知边界」一节）与兼容矩阵一起进包。
    #   为什么：用户拿到包先问"能不能跑我的东西"——README 是速查、内测说明是逐核口径，
    #   而这两份回答的是"这一版改了什么、哪些明确不承诺、我这类 ROM 有没有实测过"。
    _rel = os.path.join(REPO, "docs", "RELEASE_%s.md" % APP_VER)
    if os.path.exists(_rel):
        with open(_rel, encoding="utf-8") as f:
            body = f.read()
        with open(os.path.join(out, "发布说明-%s.txt" % APP_VER), "w",
                  encoding="utf-8", newline="\r\n") as f:
            f.write(body)
        keep.append("发布说明-%s.txt" % APP_VER)
        print("  发布说明: 发布说明-%s.txt" % APP_VER)
    else:
        print("  [提示] 仓库没有 docs/RELEASE_%s.md，包里不带发布说明" % APP_VER)
    _compat = os.path.join(REPO, "docs", "COMPAT.md")
    if os.path.exists(_compat):
        with open(_compat, encoding="utf-8") as f:
            body = f.read()
        with open(os.path.join(out, "兼容矩阵.txt"), "w", encoding="utf-8", newline="\r\n") as f:
            f.write(body)
        keep.append("兼容矩阵.txt")
        print("  兼容矩阵: 兼容矩阵.txt")

    # 2.6) ★ 第 287 轮：版本清单（谁拿到包都能一眼看出是哪个版本、第几轮）
    with open(os.path.join(out, "VERSION.txt"), "w", encoding="utf-8", newline="\r\n") as fp:
        fp.write("HMDS 版本: %s\n轮次: R%s\n渠道: 内测\n构建日期: %s\n" % (APP_VER, APP_ROUND, stamp))
    keep.append("VERSION.txt")

    # 3) 说明与启动器
    with open(os.path.join(out, "README.txt"), "w", encoding="utf-8", newline="\r\n") as fp:
        note = ("本包含《精灵驿站》R1910 2K 绘本图集，共 3,477 块（3 页图集）。覆盖标题、室内、正午与晨光农场、忘忧谷全境大地图、主角/女神/托马斯立绘与装备背包 UI，未覆盖部分保留原画。"
                if artwork else "本包含《精灵驿站》木板和对话框样板，完整试点图集可另外导入。")
        fp.write(README.replace("{art_note}", note))
    # ★ .cmd 必须 ASCII 正文、无 BOM（cmd 会把 BOM 当命令执行，见项目长期记忆）
    with open(os.path.join(out, "启动.cmd"), "wb") as fp:
        fp.write(LAUNCH_CMD.encode("ascii"))
    keep += ["README.txt", "启动.cmd", "rom/把卡带放在这里.txt"]
    with open(os.path.join(out, "rom", "把卡带放在这里.txt"), "w", encoding="utf-8", newline="\r\n") as fp:
        fp.write("把 .nds/.gba/.gb/.nes/.md/.pce/.ws/.sfc 卡带放进本目录，\n"
                 "然后双击上层的 启动.cmd（或 hmds.exe）。\n"
                 "本包**不附带任何商业卡带**。\n")


    from pathlib import Path
    if artwork:
        for rel, data in artwork.items():
            target = Path(out) / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            keep.append(rel)
        n_rec = len(artwork["nds-hd/D19B7555C847DD76/atlas.txt"].splitlines())
        print(f"  2K 试点图集已校验，{n_rec:,} 条记录")
    else:
        # Source-only builds continue to include the reproducible sample.
        import tempfile
        with tempfile.TemporaryDirectory(dir=os.path.join(REPO, "build")) as art:
            subprocess.run([sys.executable, "-I", "-B", os.path.join(REPO, "tools", "nds_honey_pack.py"), art], check=True)
            for tile in sorted(Path(art).glob("*/*")):
                rel = "nds-hd/" + tile.relative_to(art).as_posix()
                target = Path(out) / rel
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(tile, target)
                keep.append(rel)

    # 4) 在**包内目录**里自检：证明这个包真的能跑，而不是"文件凑齐了"
    print("== 包内自检 ==")
    rc_ver = run([os.path.join(out, "hmds.exe"), "--version"], out)
    rc_chk = run([os.path.join(out, "hmds.exe"), "--selfcheck"], out)
    ok = (rc_ver == 0 and rc_chk == 0)
    print("  --version exit=%d   --selfcheck exit=%d  => %s（版本 %s / R%s）"
          % (rc_ver, rc_chk, "通过" if ok else "失败", APP_VER, APP_ROUND))

    # 3.5) ★ 第 493 轮：清单（文件 → 字节数）+ 主程序 sha256。
    #   ★ 第 496 轮：位置挪到**自检之后**，且以白名单为准 —— 目录里多出来的东西先清掉，
    #   保证「目录 == 清单 == zip」三者说的是同一批文件（否则用户拿清单校验必然对不上）。
    #   为什么需要：便携包没有安装器，"包是否完整/是否被杀软改过"只能靠清单回答。
    import hashlib as _hl
    _stray = []
    for _root, _dirs, _files in os.walk(out):
        for _fn in _files:
            _fp = os.path.join(_root, _fn)
            _rel = os.path.relpath(_fp, out).replace("\\", "/")
            if _rel == "MANIFEST.txt":
                continue
            if _rel not in keep:
                _stray.append((_rel, _fp))
    for _rel, _fp in _stray:
        try:
            os.remove(_fp)
            print("  [清场] 清单外文件不进包: %s" % _rel)
        except OSError as _e2:
            print("  [提示] 清不掉 %s: %s" % (_rel, _e2))
    # 清场后剩下的空目录（build/、dos_out/ …）也别留着 —— rom/ 是留给用户放卡带的，保留
    for _root, _dirs, _names in os.walk(out, topdown=False):
        for _dn in _dirs:
            _dp = os.path.join(_root, _dn)
            if os.path.relpath(_dp, out).replace("\\", "/") == "rom":
                continue
            try:
                if not os.listdir(_dp):
                    os.rmdir(_dp)
            except OSError:
                pass
    keep = sorted(set(keep))
    _rows = []
    for _rel in keep:
        _fp = os.path.join(out, _rel)
        if not os.path.exists(_fp):
            print("  [提示] 清单项不存在，跳过: %s" % _rel)
            continue
        _rows.append((_rel, os.path.getsize(_fp)))
    _exe = os.path.join(out, "hmds.exe")
    _sha = _hl.sha256(open(_exe, "rb").read()).hexdigest() if os.path.exists(_exe) else ""
    with open(os.path.join(out, "MANIFEST.txt"), "w", encoding="utf-8", newline="\r\n") as fp:
        fp.write("HMDS 包清单 %s (R%s)\n" % (APP_VER, APP_ROUND))
        fp.write("共 %d 个文件\n" % len(_rows))
        fp.write("hmds.exe sha256: %s\n\n" % _sha)
        for _rel, _sz in _rows:
            fp.write("%-40s %10d\n" % (_rel, _sz))
    print("  清单: MANIFEST.txt（%d 个文件，sha256 %s…）" % (len(_rows), _sha[:16]))


    # 5) 打包（★ 第 496 轮：只打**清单里的**文件，清单 + MANIFEST 就是发货清单本身）
    if not no_zip:
        zpath = os.path.join(REPO, "dist", name + ".zip")
        if os.path.exists(zpath):
            os.remove(zpath)
        _zip_names = [r for r, _ in _rows] + ["MANIFEST.txt"]
        with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
            for rel in _zip_names:
                full = os.path.join(out, rel)
                if os.path.exists(full):
                    z.write(full, os.path.join(name, rel))
        size = os.path.getsize(zpath)
        print("== 产物 ==")
        print("  目录: %s" % out)
        print("  压缩: %s（%.1f KB）" % (zpath, size / 1024.0))
        total = sum(os.path.getsize(os.path.join(r, f)) for r, _d, fs in os.walk(out) for f in fs)
        print("  展开: %.1f MB" % (total / 1024.0 / 1024.0))
    else:
        print("== 产物 ==\n  目录: %s（--no-zip）" % out)

    # 6) ★ 第 496 轮：出包自证 —— 用包里的 hmds.exe 校验这个包本身。
    #   为什么放在最后：清单/zip 都可能"生成了但不对"，让产物自己说话比谁发誓都强。
    print("== 包自校验 ==")
    ver_p = os.path.join(out, "hmds.exe")
    try:
        r = subprocess.run([ver_p, "--verify-package", out], cwd=out, capture_output=True, timeout=120)
        vtxt = (r.stdout or b"").decode("utf-8", "replace").strip()
        for ln in vtxt.splitlines():
            print("  " + ln)
        if r.returncode != 0:
            ok = False
            print("  [失败] 包自校验没过（exit=%d）" % r.returncode)
    except Exception as e:
        ok = False
        print("  [失败] 包自校验跑不起来: %s" % e)

    # 7) R1672: \u6253\u5305\u540e\u81ea\u52a8\u5f52\u6863 dist \u5386\u53f2 APK\uff08\u4e0d\u9760\u4eba\u8bb0\uff09
    try:
        _pr = os.path.join(REPO, "tools", "prune_dist.py")
        if not keep_old and os.path.exists(_pr):
            _r = subprocess.run([sys.executable, "-I", _pr, "apply"], cwd=REPO,
                                capture_output=True, timeout=300)
            _o = (_r.stdout or b"").decode("utf-8", "replace").strip().splitlines()
            if _o:
                print("  \u5f52\u6863: " + _o[-1])
    except Exception as _e:
        print("  \u5f52\u6863\u5931\u8d25\uff08\u4e0d\u5f71\u54cd\u6253\u5305\uff09: %s" % _e)

    return 0 if ok else 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
