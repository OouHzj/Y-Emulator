@echo off
rem ASCII-only launcher (paths come from %~dp0, so Chinese install dirs are safe)
cd /d "%~dp0"
start "" "build\hmds.exe" %*
