#!/usr/bin/env bash
# 一键启动（Git Bash / MSYS2）：用法 ./run.sh [任意模拟器开关]
cd "$(dirname "$0")"
exec ./build/hmds.exe "$@"
