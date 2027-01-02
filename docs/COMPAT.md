# 平台与兼容性边界说明 · Compatibility & Platform Support

本文说明 Y-Emulator 在各操作系统、前端界面及硬件特性上的已验证范围与未测试范围，所有未在当前环境验证的项均如实标注。

---

## 一、平台支持矩阵

| 平台 | 构建方式 | 输出形态 | 公开 CI 自动验证状态 | 备注 |
| :--- | :--- | :--- | :--- | :--- |
| **Linux x86_64** | CMake + GCC/Clang (C++20) | `ycore-cli`、`ycore-sdl`、`ycore-safety-test` | **已接入 GitHub Actions**（真 SDL2 构建 + **ASan/UBSan 内存安全** + CTest 108 项 + `ci_report.py`） | 安装 `libsdl2-dev` 自动构建完整窗口版 `ycore-sdl` |
| **Windows x64** | MinGW-w64 (UCRT64) + Python / CMake | `hmds.exe`（Win32 + GDI+ 现代游戏库）、`ycore-cli`、`ycore-safety-test` | **已接入 GitHub Actions**（0 警告构建 + 14 项自检 + NDS HD 检查 + CTest） | 原生支持文件拖放、全核心电池存档、XInput 手柄与 waveOut 音频 |
| **Android** | Gradle 8.7 + Android NDK (`arm64-v8a` / `armeabi-v7a` / `x86_64`) | `app-debug.apk`（CI） / 发行版 APK | **已接入 GitHub Actions 3-ABI NDK 构建与权限白名单校验**；实体真机帧时于 vivo V2199A (ARM64, 60 Hz) 本地实测 | 36 模块纯 Java 前端 + JNI + OpenGL ES + AAudio |
| **macOS** | CMake + Clang (C++20) | `ycore-cli`、可选 `ycore-sdl` | **未在公共 CI 实测**（源码与 CMake 保持标准 POSIX/C++20 兼容） | 欢迎 macOS 开发者反馈构建结果 |

---

## 二、核心兼容性原则

1. **自研开源夹具 ≠ 商业游戏全兼容**：
   - `samples/` 与 `gba/` 中的 17 个极简测试夹具用于验证各核心的启动、基础渲染与跨平台确定性，不代表对应机种的商业游戏全部可流畅通关。
   - 各核心当前成熟度（主力开发 / 可玩验证 / 基础验证 / 实验级）与第三方组件清单请查阅 [CORE_VERDICTS.md](CORE_VERDICTS.md) 与 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)。
2. **NDS HD 2.0 兼容性承诺**：
   - 外置高清图集严格绑定 16 位 ROM 指纹，不匹配的 ROM 自动回退原生渲染。
   - 开启或关闭外置图集仅影响放大后的显示输出，**不改变**原生模拟状态、VRAM 与即时存档格式。
3. **未全面测试的宿主硬件组合**：
   - 多显示器混合 DPI（非 100%/150% 缩放）、高刷 VRR 独显垂直同步细节、老旧 Windows 7/8 系统、以及不同厂商 Android GPU 驱动（Mali / PowerVR / Adreno 极端机型）尚未全部覆盖，如遇问题欢迎通过 Issue 反馈。
