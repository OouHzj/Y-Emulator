# 常见问题 · FAQ

更多上手细节见 [用户手册 (USER_GUIDE.md)](USER_GUIDE.md)，安装与构建步骤见 [安装说明 (INSTALL.md)](INSTALL.md)。

---

## Q1：双击 `hmds.exe` 无反应或闪退怎么排查？

1. 在终端运行内置自检（无需 ROM）：
   ```bash
   ./build/hmds.exe --selfcheck
   ```
   若 14 项全部 `PASS`，说明程序本体正常；
2. 查看程序同级目录的 `emu_log.txt` 末尾错误信息；
3. 如需反馈问题，可运行 `hmds.exe --export-log out.zip` 打包脱敏诊断日志，切勿附带商业 ROM。

## Q2：中文路径或含空格路径的 ROM 打不开？

程序内部统一使用 UTF-8 与宽字符文件 API，支持中文与含空格路径。如仍无法加载，请确认文件未被其他程序独占占用，且压缩包未损坏。

## Q3：画面颜色异常或发虚怎么办？

- 按 `F1` 检查显示预设是否停留在「护眼」或「高对比」；切回默认整数倍缩放预设即可恢复锐利像素；
- 若高 DPI（如 150%）下窗口模糊，优先选择整数倍缩放模式，避免非整数倍双线性拉伸。

## Q4：声音延迟或不同步如何调整？

可在游戏内设置面板微调「音视频偏移（AV Offset）」，或运行 `hmds.exe --audio-latency` 查看当前音频缓冲估算值。

## Q5：存档与配置保存在哪里？如何迁移到另一台设备？

- **卡带电池存档**：默认与 ROM 同目录的 `.sav` / `.srm`；
- **即时存档**：按槽位保存的 `.state` 文件（按 `F8` 查看槽位列表）；
- **便携迁移**：在 `hmds.exe` 同目录放置空文件 `portable.flag`，即可将配置、封面、存档与截图全部留在当前目录，直接拷贝文件夹即可迁移。

> 💡 **换设备前建议同时备份卡带存档和即时存档。** NDS 的 `.sav` 独立保存游戏内进度，`.state` 记录运行到某一帧时的机器状态。只复制其中一类文件，另一类进度不会跟着迁移。倒带快照只在当前游戏运行期间有效。

若提示已有存档无法读取，先保留原文件的副本，再检查存档是否为空、所在目录是否可写、文件是否被其他程序独占。详见 [卡带存档说明](SAVE.md)。

## Q6：DOS 核心为什么提示找不到文件，或者文件写到哪里去了？

DOS 实验核心采用**读写分离沙箱**（详见 [SECURITY.md](../SECURITY.md)）：
1. **只读输入**放在当前工作目录的 `dos/` 下（供 `INT 21h AH=3Dh/3Fh/4Eh/4Fh` 读取）；
2. **可写输出**由程序自动落盘到 `dos_out/`（供 `INT 21h AH=3Ch/40h/41h/43h/56h/39h/3Ah` 创建、写入、改名与删除），与 `dos/` 隔离；
3. 所有路径必须为相对路径，带盘符（`C:\...`）、`..` 或前导斜杠的路径会被拒绝。

此外，DOS 核心仅支持 16 位实模式 `.COM`/`.EXE(MZ)` 与文本/VGA Mode 13h，不支持保护模式（如 DOS4GW）、鼠标中断（`INT 33h`）与 TSR 常驻程序。

## Q7：为什么某个商业游戏在某个核心上无法运行或有画面瑕疵？

Y-Emulator 的 18 个核心 + J2ME 处于不同开发阶段（主力开发 / 可玩验证 / 基础验证 / 实验级）。仓库中可复现的测试夹具仅验证核心启动与基础硬件通路，**不等于**商业游戏全面兼容。各核心当前边界请查阅 [CORE_VERDICTS.md](CORE_VERDICTS.md)。

## Q8：Linux / macOS 如何验证构建是否通过？

```bash
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure
python3 tools/ci_report.py --cmake-dir build-cli
```

## Q9：开启 NDS HD 2.0 外置图集会影响即时存档或卡带存档吗？

不会。外置高清图集只在放大后的显示缓冲区生效，不会改写原生 ROM、VRAM 或任何存档字段，可随时开启或关闭且存档完全互通。

## Q10：这个项目使用了哪些第三方开源组件？

核心层在 68000 CPU、YM2151 音频与浮点支持中集成了 **Musashi v4.60**（MIT）、**Nuked-OPM v1.0**（LGPL-2.1+）、**Berkeley SoftFloat Release 2b** 与随 Musashi 附带的 MAME `m68kmmu.h`。完整署名、文件范围与许可证条款见 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)。
