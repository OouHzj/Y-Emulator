# ============================================================================
# build.ps1 —— ★ 第 107 轮：改为转调 tools/build.py（唯一构建入口）
#
# 历史包袱：本脚本长期只编译 NDS 的 4 个源文件，编出来的 exe 跑任何考卷都会失败
# （缺 GBA/GB/NES/MD/PCE/WSC/SFC 的实现与 core_api），而 README 又写着"构建：build.ps1"，
# 等于对外承诺了一个坏掉的入口。现在源文件清单只有一份（tools/build.py 的 SOURCES）。
#
# 用法： .\build.ps1 [-Clean] [-SingleShot] [-Jobs 8]
# ============================================================================
param(
    [switch]$Clean,
    [switch]$SingleShot,
    [int]$Jobs = 0
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
Set-Location $root

$py = $null
foreach ($c in @('py', 'python', 'python3')) {
    if (Get-Command $c -ErrorAction SilentlyContinue) { $py = $c; break }
}
if (-not $py) {
    Write-Host '错误：找不到 py / python / python3；构建需要 Python 3（见 tools/build.py 头部说明）' -ForegroundColor Red
    exit 1
}

$argv = @('tools/build.py')
if ($Clean)      { $argv += '--clean' }
if ($SingleShot) { $argv += '--single-shot' }
if ($Jobs -gt 0) { $argv += @('--jobs', "$Jobs") }

& $py @argv
exit $LASTEXITCODE
