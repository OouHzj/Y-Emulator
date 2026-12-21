#!/usr/bin/env bash
# ============================================================================
# build.sh —— ★ 第 107 轮：改为转调 tools/build.py（唯一构建入口）
#
# 原因：本脚本原来是"唯一权威构建方案"，但把 27 个源文件硬编码在这里，与
#       build.ps1（只编 NDS 4 个文件，早已陈旧）长期漂移；而本机（Windows）
#       根本没有 bash.exe，实际谁也跑不了它。
#       现在源文件清单只有一份（tools/build.py 的 SOURCES），三平台共用。
#
# 用法： ./build.sh [--clean] [--single-shot] [--jobs N]
# ============================================================================
set -e
cd "$(dirname "$0")"

if command -v python3 >/dev/null 2>&1; then
    exec python3 tools/build.py "$@"
elif command -v python >/dev/null 2>&1; then
    exec python tools/build.py "$@"
elif command -v py >/dev/null 2>&1; then
    exec py tools/build.py "$@"
else
    echo "错误：找不到 python3 / python / py；构建需要 Python 3（见 tools/build.py 头部说明）" >&2
    exit 1
fi
