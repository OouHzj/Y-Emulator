# 贡献指南 · Contributing to Y-Emulator

感谢你对 **Y-Emulator** 的关注与支持！无论你是修复一个 CPU 指令边界问题、优化渲染管线、完善多平台构建脚本，还是改进文档与翻译，我们都非常欢迎你的 Pull Request 与 Issue。

---

## 1. 开发环境准备

- **Windows 桌面端**：MinGW-w64（GCC 13+ / UCRT64）+ Python 3.10+
- **Linux / macOS**：CMake 3.16+ + GCC/Clang（支持 C++20）+ 可选 SDL2
- **Android 移动端**：JDK 17 + Gradle 8.7 + Android SDK (API 34) + Android NDK (r26+)

构建与验证命令：

```bash
# Windows 全量/增量构建（零告警基线）
python tools/build.py

# 无 ROM 内置 14 项核心自检
./build/hmds.exe --selfcheck

# NDS HD 2.0 引擎 6 项逐像素自检
python tools/nds_hd_check.py

# Linux / macOS 跨平台 CLI 构建
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release && cmake --build build-cli -j
```

---

## 2. 工程红线与代码规范

为了保障 18 核 + 双端外壳长期稳定可维护，所有提交请务必遵守以下红线：

1. **零警告基线**：`tools/build.py`（开启 `-Wall -Wextra`）编译必须保持 **0 告警**。
2. **零第三方核心库依赖**：`src/core/` 下严禁引入外部模拟库或非标准平台头；跨平台文件/路径访问保持 UTF-8 安全。
3. **存档与原生渲染零污染**：
   - 外置高清替换（`ndshd::*`）只允许作用于放大后的显示缓冲区，严禁修改原生 VRAM、ROM 或 `struct NDS` 核心存档字段；
   - 任何涉及渲染或核心逻辑的改动，都需保持确定性哈希一致。
4. **Android 纯 Java 界面四零规范**（`android_src/java/ou/zz/hsh/`）：
   - 零外部 UI 框架依赖，统一通过 `UiStyle` 渲染暗色现代组件；
   - 严禁使用原生 `AlertDialog.Builder` 裸弹窗、`setItems` / `SingleChoice` / `MultiChoice` 原生列表或原生 `CheckBox`；
   - 严禁使用块注释（`/* ... */`），统一使用单行 `//` 注释；
   - 所有新增 `SharedPreferences` 键必须在 `YActivity.PREFS_TABLE` 双向登记且读写成对，所有新增界面文案必须同步补充至 `I18nCatalog.java` 中英词条表。
5. **严禁提交任何受版权保护素材**：绝不可在 PR 中附带任何商业游戏 ROM、官方 BIOS 或第三方受版权保护的美术图集。

---

## 3. 提交 Pull Request 流程

1. Fork 本仓库并从 `main` 创建特性分支（如 `feat/gba-audio-fix` 或 `fix/nds-hd-cache`）。
2. 编写清晰、精炼的改动，并尽可能补充独立自测断言（如 `src/exams/` 下的单元考卷）。
3. 提交前请本地跑通构建与自检：
   - Win64：`python tools/build.py && ./build/hmds.exe --selfcheck`
   - 若修改了 NDS HD：`python tools/nds_hd_check.py`
   - 若修改了 Android 代码：`python tools/build_android.py --build`
4. 使用清晰语义化 Commit Message（如 `fix(nds): avoid clearing HD hit counter on paused frames`），发起 PR 并填写模板核对项。

---

## 4. 社区行为准则

参与本项目讨论与开发请遵守 [行为准则 (CODE_OF_CONDUCT.md)](CODE_OF_CONDUCT.md)，保持友善、理性与务实的技术交流氛围。
