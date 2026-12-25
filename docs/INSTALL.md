# 安装、构建与便携说明 · Install Guide

---

## 一、直接下载预编译发行版（推荐）

前往 [**GitHub Releases**](https://github.com/OouHzj/Y-Emulator/releases) 下载对应平台文件：

| 平台 | 文件名 | 说明 |
| :--- | :--- | :--- |
| **Windows x64** | `Y-Emulator-v1.3.1-win64.zip` | 绿色便携压缩包，内含 `hmds.exe`、`LICENSE`、`THIRD_PARTY_NOTICES.md` 与 `TEST_REPORT.md` |
| **Android** | `Y-Emulator-v1.3.1-android.apk` | 通用正式版 APK（内置 `arm64-v8a` / `armeabi-v7a` / `x86_64` 原生库） |
| **完整性校验** | `SHA256SUMS.txt` | 发行版所有产物的 SHA-256 校验清单 |

### 1.1 校验文件完整性（可选）

Windows PowerShell：
```powershell
Get-FileHash Y-Emulator-v1.3.1-win64.zip -Algorithm SHA256
Get-FileHash Y-Emulator-v1.3.1-android.apk -Algorithm SHA256
```

Linux / macOS：
```bash
sha256sum -c SHA256SUMS.txt
```

### 1.2 Windows 便携模式

- 解压 `Y-Emulator-v1.3.1-win64.zip` 到任意英文或中文目录（建议避开受 UAC 保护的系统目录）。
- 如希望所有配置、封面、截图与存档都随程序目录移动，在 `hmds.exe` 同级目录新建一个名为 `portable.flag` 的空文件即可。
- 删除该目录即可完成彻底卸载，本程序不写入任何非必要的系统注册表项。

---

## 二、从源码构建

### 2.1 Windows x64（MinGW-w64 UCRT64 + Python 3.10+）

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

# 并行编译 Win64 桌面端（生成 build/hmds.exe）
python tools/build.py

# 运行 14 项无 ROM 内置自检
./build/hmds.exe --selfcheck
```

也可在 Windows 上使用 CMake 构建无头核心与跨平台测试：
```bash
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure
```

### 2.2 Linux / macOS（CMake 3.16+ 与支持 C++20 的 GCC/Clang）

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure

# 生成完整的干净克隆自动测试报告
python3 tools/ci_report.py --cmake-dir build-cli
```

> 若系统安装了 `SDL2` 开发包，CMake 会同时编译带窗口的 `ycore-sdl`；若只需要无头命令行与测试可执行文件，可传 `-DYBUILD_SDL=OFF`。

### 2.3 Android（JDK 17 + Gradle 8.7 + Android SDK/NDK r26+）

```bash
# 在 android/local.properties 中配置 sdk.dir 与 ndk.dir，然后运行：
python tools/build_android.py --build
```

---

## 三、第三方开源组件与许可证

Y-Emulator 整体以 [GPL-3.0](../LICENSE) 协议发布，并在核心层集成了 Musashi（MIT）、Nuked-OPM（LGPL-2.1+）与 Berkeley SoftFloat（Release 2b）等开源组件。完整署名、版本与许可证条款见 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)。
