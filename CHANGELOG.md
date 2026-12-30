# 更新日志 · Changelog

本项目遵循 [语义化版本 (SemVer)](https://semver.org/lang/zh-CN/)。

> 🌱 **说明**：此版本不会是最终版，项目会保持缓慢、稳定的持续更新。

---

## [1.3.2] — 2026-12-30（存档保护 · 倒带提速 · NDS HD 双屏合成优化）

> 🌱 [下载 Windows x64 绿色版与 Android 通用正式版](https://github.com/OouHzj/Y-Emulator/releases/tag/v1.3.2) · [查看完整改动](https://github.com/OouHzj/Y-Emulator/compare/v1.3.1...v1.3.2)

### 双端版本与升级
- **Windows x64** 和 **Android** 统一显示 `1.3.2`。Windows 可在 `hmds.exe` 的文件属性中查看版本，也可运行 `hmds.exe --version`。
- **Windows 便携启动**。修复 `--portable` 被误判为未知参数的问题。只指定 `--rewind` 或 `--portable` 时直接进入游戏库，无需准备默认卡带。
- **Android** 沿用包名 `ou.zz.hsh` 与原正式版签名，`versionCode` 从 `1911` 升至 `1912`。此前 v1.3.1 的应用信息中显示的 `1.1911` 是旧版本编号，升级时请直接覆盖安装。

### 卡带存档与即时存档
- **NDS 换卡不串档**。载入新游戏时重新初始化备份芯片，再读取该游戏的 `.sav`。修复大于 512 KiB 的存档经统一引擎导入时被截短的问题，最大支持 8 MiB。
- **SFC 软复位保留 SRAM**。修复读到同名 `.sav` 后，启动复位又把进度清空的问题。换卡时仍会重新初始化卡带内存。
- **GB / GBA 存档写回保护**。根据核心实际映射容量读写，保留原文件超出映射范围的尾部。修复 GB 的 MBC2 写入未标记存档变更的问题。
- **写完再替换**。卡带存档和桌面端即时存档先写入同目录的独立临时文件。写入、关闭或替换失败时，保留原文件。详见 [存档机制说明](docs/SAVE.md)。

### 倒带与 NDS HD 2.0
- **倒带记录随游戏和读档进度一起切换**。换游戏、成功读入即时存档后清空旧记录，读档失败时保留原来的倒带记录。连续倒带后从回退位置重新计帧。
- **减少整份快照复制**。桌面端和移动端共用倒带采样逻辑，生成的快照直接移入缓冲区。本机 NDS 样例单次快照耗时由 `2.201 ms` 降至 `0.868 ms`。
- **双屏高清合成共用同一套实现**。按倍率选择放大算法，4×–6× 只在需要混色的角落计算边缘像素。移动端纯 2D 路径同步跳过已被全不透明图块覆盖的底图区域。

### 音频诊断与回归验证
- 修复 PS1、CPS2、NeoGeo 的音频诊断持续等待缓冲区读空、无法结束的问题。静音样例仍会单独标记为 `SILENT`。
- [`ycore-safety-test`](tools/safety_test.cpp) 从 **23 项扩展至 73 项**。倒带自检改用仓库自带的 NDS 样例，干净克隆后即可运行。
- **本地对照**　1×–6× 共 120 组输入的 18,594,576 个输出像素逐字节一致。NDS 样例第 10 帧的即时存档也逐字节一致，新版可读回旧版存档。
- **验证范围**　17 个内置开源样例的屏幕哈希全部匹配，Win64 的 14 组无 ROM 自检和 6 项高清图集检查通过。Android 三种 ABI 的原生库编译通过，本轮未复测手机真机帧率与商业游戏兼容性。

---

## [1.3.1] — 2026-12（开源审查修复 · Linux 构建与可复现验证完善）

### 构建与跨平台修复
- **修复 Linux / CMake 构建失败**：重写 [`CMakeLists.txt`](CMakeLists.txt)，用显式源文件清单替代 `file(GLOB_RECURSE)`，补充 `src/core/md_m68k_cpu` 头文件路径、显式加入 `src/core/opm.c`（C11）并排除 `md_m68k_in.cpp` 等模板片段；补充完整 `CTest` 回归项。
- **启用真实 GitHub Actions 持续集成**：将 CI 与 GitHub Pages 工作流移入 `.github/workflows/`，在 `ubuntu-latest` 与 `windows-latest` 上自动执行干净克隆编译、CTest、安全测试与自动化验证报告生成。

### 许可证合规与诚实署名
- 新增 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)，完整如实署名并附带核心层集成的开源组件条款：
  - **Musashi v4.60**（MIT License，Karl Stenerud，用于 MD / CPS1 / CPS2 / NeoGeo 68000 CPU 模拟）
  - **MAME `m68kmmu.h`**（随 Musashi 附带的 PMMU 辅助实现）
  - **Nuked-OPM v1.0**（LGPL-2.1-or-later，Nuke.YKT，用于 CPS1 YM2151 FM 音频模拟）
  - **Berkeley SoftFloat Release 2b**（John R. Hauser，随 Musashi FPU 集成）
- 移除了 README、官网与文档中不准确的“零第三方核心依赖 / 全线自研”绝对化表述，并在发行版压缩包中随附 `LICENSE` 与 `THIRD_PARTY_NOTICES.md`。

### 安全边界修正与可复现测试报告
- 新增跨平台内存与边界安全测试目标 [`ycore-safety-test`](tools/safety_test.cpp)（23 项断言，已接入 CTest/CI），覆盖畸形/截断 ROM、损坏 ZIP/7z/CSO、ZIP 路径穿越隔离、损坏即时存档、截断 J2ME RMS 及真实 DOS `.COM` 沙箱拦截验证。
- 修正 [`SECURITY.md`](SECURITY.md)，如实说明 DOS 8086 沙箱采用 `dos/` 只读输入与 `dos_out/` 可写输出分离策略（非纯只读）。
- 新增干净克隆可复现自动测试报告脚本 [`tools/ci_report.py`](tools/ci_report.py)，明确区分 `PASS`、`FAIL`、`SKIPPED`（外部 CPU 语料 / 跨平台专属目标）与 `NOT-RUN`（实体移动端硬件 / 商业 ROM）。

### 文档整理
- 统一发行版包名（`Y-Emulator-v1.3.1-win64.zip`、`Y-Emulator-v1.3.1-android.apk`）与文档描述；
- 重写过时的 [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md)、[`docs/INSTALL.md`](docs/INSTALL.md)、[`docs/DEV_GUIDE.md`](docs/DEV_GUIDE.md)、[`docs/CORE_VERDICTS.md`](docs/CORE_VERDICTS.md) 与 [`docs/PLAN_NDS_HD_PILOT.md`](docs/PLAN_NDS_HD_PILOT.md)，修复全部失效链接并清理内部开发过程性记录。

---

## [1.3.0] — 2026-12（首个公开发布开源版本）

### NDS HD 2.0 外置高清渲染引擎
- 支持 NDS 双屏 1×–6×（单屏最高 `1536×1152`）显示层替换，支持 BG0–3（含 256 色扩展调色板）与 OAM 精灵识别、16,384 容量分页 `atlas.txt` 图集、ROM 指纹隔离与帧内写代数缓存。
- 落地纯 2D 零冗余合成优化（同行连续块批量 `memcpy` + 全不透明 2K 块跳过冗余底图放大），Win64 6× 合成 P95 降低 18.9%（`3.497 → 2.838 ms`），移除暂停瞬间的命中率提前清零。
- 显示层替换与原生 VRAM、ROM、即时存档完全解耦。

### Windows x64 现代桌面端
- 全新 Win32 + GDI+ 暗色翡翠青游戏库：支持原路径多选导入（含中文与空格路径）、实时搜索、平台筛选、收藏与标签、只读 2K 图集探测、游戏内半透明顶栏（实时倍率与命中率）与暂停菜单、XInput 手柄、倒带、即时存档与内置金手指引擎。

### Android 移动端
- 36 模块纯 Java 前端 + JNI + OpenGL ES 硬件着色器（Sharp Bilinear / CRT / LCD / Vibrant）+ AAudio 低延迟音频、分机种虚拟手柄、自由双屏拖拽、零权限合成吹麦、离线金手指库、内存搜索与 2K 图集开局自动加载。
- 在 vivo V2199A (ARM64, 60 Hz) 上使用 3,802 块 2K 测试图集实测：2×/3×/4× 达 59.9–60.0 FPS，6× 达 59.0 FPS。
