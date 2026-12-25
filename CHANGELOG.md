# 更新日志 · Changelog

本项目遵循 [语义化版本 (SemVer)](https://semver.org/lang/zh-CN/)。

> 🌱 **说明**：此版本不会是最终版，项目会保持缓慢、稳定的持续更新。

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
