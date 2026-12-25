# 贡献指南 · Contributing to Y-Emulator

感谢你对 **Y-Emulator** 的关注与支持！无论你是修复 CPU/PPU 边界问题、完善跨平台 CMake 构建、增强畸形输入安全测试，还是改进界面与文档，都非常欢迎你的 Pull Request 与 Issue。

---

## 1. 开发环境准备

- **Linux / macOS**：CMake 3.16+ + 支持 C++20 的 GCC/Clang + Python 3.10+（可选 SDL2）
- **Windows 桌面端**：MinGW-w64（GCC 13+ / UCRT64）+ CMake + Python 3.10+
- **Android 移动端**：JDK 17 + Gradle 8.7 + Android SDK (API 34) + Android NDK (r26+)

干净克隆验证命令：

```bash
# 跨平台 CMake 构建 + CTest（含 ycore-cli、ycore-safety-test、开源夹具）
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure

# 生成可复现自动测试报告（明确区分 PASS / SKIPPED / NOT-RUN）
python3 tools/ci_report.py --cmake-dir build-cli

# Windows 桌面端构建与无 ROM 14 项自检
python tools/build.py
./build/hmds.exe --selfcheck
python tools/nds_hd_check.py
```

---

## 2. 工程约定与代码规范

为了保障多核心与跨端外壳长期可维护，提交代码时请遵循以下约定：

1. **零警告与显式构建清单**：
   - `tools/build.py`（`-Wall -Wextra`）编译保持 **0 告警**；
   - `CMakeLists.txt` 显式管理源文件列表（禁止用 `file(GLOB_RECURSE)` 无差别引入模板或非独立编译单元），新增 `src/core/` 源文件时须同步更新 `CMakeLists.txt`、`tools/build.py` 与 Android JNI 构建清单。
2. **如实署名第三方开源组件**：
   - 如需引入第三方开源实现，必须确认与 **GPL-3.0** 协议兼容，并在 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) 中如实列出作者、版本、文件路径与完整许可证声明；
   - 跨平台核心代码中的平台专属 API 必须使用 `#ifdef _WIN32` 等宏隔离，路径访问保持 UTF-8 安全。
3. **存档与原生渲染零污染**：
   - 外置高清替换（`ndshd::*`）只允许作用于放大后的显示缓冲区，严禁修改原生 VRAM、ROM 或核心存档结构；
   - 改动渲染或核心逻辑后需通过确定性哈希回归验证。
4. **边界与安全测试**：
   - 涉及 ROM 加载、压缩包解析、存档读取或 DOS 沙箱 I/O 的改动，请在 [`tools/safety_test.cpp`](tools/safety_test.cpp) 补充畸形/截断/越界回归用例。
5. **Android 纯 Java 前端规范**（`android_src/java/ou/zz/hsh/`）：
   - 不引入额外外部 UI 框架，统一通过 `UiStyle` 构建界面组件；
   - 新增 `SharedPreferences` 键须在 `YActivity.PREFS_TABLE` 成对登记，新增文案同步补充至 `I18nCatalog.java` 中英词条表。
6. **版权与合规底线**：
   - 严禁提交任何商业游戏 ROM、官方 BIOS、受版权保护的美术图集或个人密钥。

---

## 3. 提交 Pull Request 流程

1. Fork 本仓库并从 `main` 创建特性分支（例如 `fix/cmake-linux-build` 或 `feat/gba-audio`）。
2. 在本地完成编译与验证（Linux/macOS 跑通 `ctest` 与 `tools/ci_report.py`；Windows 额外跑通 `tools/build.py` 与 `--selfcheck`）。
3. 使用清晰的提交信息（如 `fix(cmake): list core sources explicitly and include opm.c`）发起 PR 并完成模板核对项。

---

## 4. 社区行为准则

参与讨论与开发请遵守 [行为准则 (CODE_OF_CONDUCT.md)](CODE_OF_CONDUCT.md)，保持友善、客观与务实的技术交流氛围。
