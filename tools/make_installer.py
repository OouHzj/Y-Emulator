#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""tools/make_installer.py —— 生成 Inno Setup 脚本（第 263 轮）

为什么单独一步：安装包内容由 package.py 决定（exe + README + 内测说明 + 启动.cmd），
这里只负责把"装到哪、卸载删什么、开始菜单放什么"写成 .iss，交给 Inno Setup 编译。
没有 Inno Setup 也能跑：本脚本会生成 dist/installer.iss 并打印用法。

用法：
    python tools/package.py          # 先出 dist/Y-<日期>-win64/ 目录
    python tools/make_installer.py   # 生成 dist/installer.iss
    iscc dist/installer.iss          # 用 Inno Setup 编译出安装包（需自行安装 Inno Setup 6）
"""
import os
import re
import sys
import datetime

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIST = os.path.join(REPO, "dist")


def find_payload():
    """找 package.py 产出的最新目录（Y-<日期>-win64）。"""
    if not os.path.isdir(DIST):
        return None
    cands = [d for d in os.listdir(DIST) if d.startswith("Y-") and os.path.isdir(os.path.join(DIST, d))]
    if not cands:
        return None
    cands.sort()
    return os.path.join(DIST, cands[-1])


def main():
    payload = find_payload()
    if not payload:
        print("没有找到 dist/Y-<日期>-win64，请先跑 python tools/package.py")
        return 1
    # ★ 第 287 轮：版本号统一从 src/version.h 读，别再手写（手写必然和 --version 对不上）
    ver = "0.0.0"
    rnd = "0"
    try:
        _vh = open(os.path.join(REPO, "src", "version.h"), encoding="utf-8").read()
        ver = re.search(r'HMDS_VERSION\s+"([^"]+)"', _vh).group(1)
        rnd = re.search(r"HMDS_ROUND\s+(\d+)", _vh).group(1)
    except Exception:
        pass
    name = "牧场物语精灵驿站 PC"
    iss = """; ★ 由 tools/make_installer.py 生成（第 263 轮），可手改
#define AppName "{name}"
#define AppVersion "{ver}"
#define Payload "{payload}"

[Setup]
AppId={{{{8E2A6C1B-4E2B-4C7E-9B7D-6C0F2B7A1D31}}}}
AppName={{#AppName}}
AppVersion={{#AppVersion}}
DefaultDirName={{autopf}}\\{{#AppName}}
DefaultGroupName={{#AppName}}
OutputDir={dist}
OutputBaseFilename=hmds-setup-{{#AppVersion}}
Compression=lzma2
SolidCompression=yes
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayName={{#AppName}}

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Languages\\ChineseSimplified.isl"

[Files]
Source: "{{#Payload}}\\*"; DestDir: "{{app}}"; Flags: recursesubdirs createallsubdirs
; 便携模式标记：安装版默认不启用（配置进用户目录），要绿色的用户自己放
; Source: "{{#Payload}}\\portable.flag"; DestDir: "{{app}}"; Flags: onlyifdoesntexist

[Icons]
Name: "{{group}}\\{{#AppName}}"; Filename: "{{app}}\\hmds.exe"
Name: "{{autodesktop}}\\{{#AppName}}"; Filename: "{{app}}\\hmds.exe"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加快捷方式："

[Run]
Filename: "{{app}}\\hmds.exe"; Description: "立即启动"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
; ★ 只删"程序自己生成的运行期文件"，用户 ROM/存档请自行保留
Type: files; Name: "{{app}}\\emu_log.txt"
Type: files; Name: "{{app}}\\emu_log.prev.txt"
Type: filesandordirs; Name: "{{app}}\\crash"
; 注意：display.json / window.json / library.json / keymap.json / *.sav / *.state 不删
""".format(name=name, ver=ver, payload=payload, dist=DIST)
    os.makedirs(DIST, exist_ok=True)
    out = os.path.join(DIST, "installer.iss")
    with open(out, "w", encoding="utf-8", newline="\r\n") as f:
        f.write(iss)
    print("已生成:", out)
    print("用法: iscc \"%s\"（需 Inno Setup 6；本机未安装时这条命令会失败，但 .iss 已可用）" % out)
    print("负载目录:", payload)
    return 0


if __name__ == "__main__":
    sys.exit(main())