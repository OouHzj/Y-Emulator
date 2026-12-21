# 安装 / 卸载 / 便携说明（第 263 轮）

本工程有三种用法，选一种即可：

## 一、便携版（推荐：绿色、配置跟 exe 走）

1. 跑 `python tools/package.py` 得到 `dist/Y-<日期>-win64/`（exe + README + 内测说明 + 启动.cmd）；
2. 把整个目录拷到任意位置；
3. 想"配置/存档/日志都留在这个目录"，在目录里放一个空文件 `portable.flag`；
4. 双击 `hmds.exe`（或 `启动.cmd`）。

- 便携模式下工作目录 = exe 所在目录：`display.json / window.json / library.json / keymap.json /
  saves/ screenshots/ records/ covers/` 全部跟着走。
- 想恢复默认（配置在启动时的工作目录），删掉 `portable.flag` 即可。

## 二、安装版（Inno Setup）

```powershell
python tools\package.py            # 先出负载目录
python tools\make_installer.py     # 生成 dist/installer.iss
iscc dist\installer.iss            # 需要 Inno Setup 6（未安装则这步会失败，.iss 仍可用）
```

生成的 `dist/hmds-setup-2.0.exe` 会：装到 `%ProgramFiles%\牧场物语精灵驿站 PC`、建开始菜单项、
可选桌面快捷方式、可选安装后立即启动。

## 三、卸载清理（重要：哪些该删、哪些别删）

安装版的卸载器会删：

- `hmds.exe` 与随包文件（README / 内测说明 / 启动.cmd）；
- `emu_log.txt`、`emu_log.prev.txt`、`crash/`（运行期诊断产物）。

**不会删**（属于用户数据，卸载器刻意不碰）：

- `display.json / window.json / library.json / keymap.json / audio.json / pad.json / i18n.json`；
- `*.sav / *.state`（卡带电池存档与即时存档）；
- `screenshots/`、`records/`、`covers/`、`rom/`。

要彻底清干净，手动删除上面这些文件与目录即可（没有注册表残留；安装版只写 Inno 自己的卸载项）。

## 四、安装后自检

```
hmds.exe --selfcheck        # 13 项 / 338 断言，空目录也能全绿
hmds.exe --list-cores       # 10 个核
```

如果自检红了，先跑 `--export-log out.zip` 打包日志，再贴 `crash/` 里的报告（`--crash-copy` 可一键复制）。

## 装完还是有问题？

先看 [`FAQ.md`](FAQ.md)（12 条常见问题），
再跑 `hmds.exe --selfcheck`；仍然不行就 `hmds.exe --export-log out.zip` 把包发回。
