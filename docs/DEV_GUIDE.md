# 开发者手册 · Developer Guide

本手册面向希望阅读源码、修复 Bug、优化核心或扩展新平台的开发者。

---

## 一、仓库目录结构

```text
Y-Emulator/
├── CMakeLists.txt            # 跨平台显式源文件构建与 CTest 测试配置
├── THIRD_PARTY_NOTICES.md    # 第三方开源组件署名与许可证全文
├── src/
│   ├── core/                 # 18 个模拟核 + J2ME + 统一引擎门面 (yeng) + NDS HD 2.0
│   │   ├── md_m68k_cpu/      # Musashi v4.60 预生成 680x0 指令表 (MIT)
│   │   ├── softfloat/        # Berkeley SoftFloat 2b 浮点库 (随 Musashi FPU 集成)
│   │   ├── opm.c / opm.h     # Nuked-OPM v1.0 YM2151 音频模拟 (LGPL-2.1+)
│   │   └── ...               # 项目自研核心、音频 DSP、存档与容器解压实现
│   ├── platform/             # Win32 + GDI+ 桌面前端、音频/手柄适配、可选 SDL2 外壳
│   ├── exams/                # 内置单元测试与验证考卷
│   └── main.cpp              # Win64 桌面端入口与 CLI 诊断命令
├── android_src/              # 纯 Java 移动端前端 (36 模块) 与 JNI / AAudio 桥接
├── android/                  # Gradle 构建工程配置
├── tools/
│   ├── build.py              # Windows MinGW-w64 并行构建脚本
│   ├── build_android.py      # Android 源码同步与 Gradle 封装构建脚本
│   ├── cli_main.cpp          # 跨平台无头运行器 ycore-cli
│   ├── safety_test.cpp       # 畸形 ROM / 压缩包 / 存档 / DOS 沙箱安全测试
│   ├── ci_report.py          # 干净克隆可复现自动化测试报告生成器
│   └── nds_hd_check.py       # NDS HD 2.0 像素与图集一致性验证脚本
├── samples/ & gba/           # 仓库自带的极简原创开源测试夹具 ROM（不含任何商业 ROM）
├── assets/ & site/           # 文档插图与 GitHub Pages 静态站点
└── docs/                     # 用户手册、开发文档与兼容性边界说明
```

---

## 二、构建系统同步原则

项目维护两套构建清单：
1. **跨平台核心构建**（[`CMakeLists.txt`](../CMakeLists.txt)）：显式维护 `YCORE_SOURCES`（含 C 语言源文件如 `src/core/opm.c`，排除模板/被 `#include` 的片段如 `md_m68k_in.cpp`、`md_m68kfpu.cpp`），严禁使用 `file(GLOB_RECURSE)` 无差别吞入 `.cpp`。
2. **Win64 桌面端构建**（[`tools/build.py`](../tools/build.py)）与 **Android JNI 构建**（[`CMakeLists.txt`](../android/app/src/main/jni/CMakeLists.txt)）也使用显式清单。新增或重命名 `src/core/` 下的编译单元时，请同步更新清单并验证 Linux CMake 与 Windows MinGW 构建。

---

## 三、本地验证与可复现测试报告

提交 PR 前，请至少在本地跑通以下干净克隆验证：

```bash
# 1. 跨平台 CMake 构建 + CTest（含 ycore-cli --selftest、ycore-safety-test、开源夹具校验）
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure

# 2. 生成标准 Markdown / JSON 自动化验证报告（明确区分 PASS / SKIPPED / NOT-RUN）
python3 tools/ci_report.py --cmake-dir build-cli --out TEST_REPORT.md
```

Windows 开发者还应额外验证：

```bash
# 3. Win64 MinGW-w64 零告警全量构建与 14 项内置无 ROM 自检
python tools/build.py
./build/hmds.exe --selfcheck

# 4. NDS HD 2.0 6 项逐像素与图集容错验证
python tools/nds_hd_check.py

# 5. 倒带、画面合成与双屏缓冲专项检查（在仓库根目录执行）
./build/hmds.exe --rewind-exam
./build/hmds.exe --nds-render-exam
./build/hmds.exe --nds-dualscreen-exam
```

> 🧪 **存档与倒带回归**　[`ycore-safety-test`](../tools/safety_test.cpp) 会载入内置 NDS 样例，检查截断读档、切换游戏、软复位和倒带采样间隔。测试存档写在独立的临时目录中。桌面端的 `--rewind-exam` 还会回退并重跑 30 帧，比对上下屏画面哈希。

### NDS 单项性能数据的测量方法

[首页性能表](../README.md#-可复现测试与性能基准说明) 对应 `84627b2` 和 `5d7c593` 两次提交。两版均使用 Win64 UCRT64、GCC 16.2.0 和 CMake Release 构建。载入 [`nds-2d-layers.nds`](../samples/nds-2d-layers.nds) 并运行 10 帧后，分别测量以下两项。

| 项目 | 计时范围 | 每组次数 |
| :--- | :--- | ---: |
| 倒带快照 | 新建字节缓冲，调用 `SaveState` 后把快照移入 `RewindBuffer`，上限 8 份 / 64 MiB | 40 |
| 单屏放大 | 固定原生上屏的 `256×192` RGB565 输入，预先分配输出缓冲，仅计 `NdsUpscale2DHiRes` | 30 |

每轮先预热一组，再测 5 组，取每组平均耗时的中位数。新旧版本交替运行 5 轮，最终再取中位数。不同画面中斜线、纯色和纹理的占比会影响耗时。例如同机 6× 放大时，样例上屏耗时降低 53.7%，随机像素输入降低 36.8%。随机像素 3× 测量中耗时增加 1.9%。

---

## 四、统一核心接口与扩展方式

所有核心实现均继承 `IEmulatorCore`（`src/core/core_api.h`）并通过统一门面 `yeng`（`src/core/engine.h`）暴露给各平台前端：
- 核心层 `src/core/` 须保持跨平台可编译（任何 Win32 API 必须使用 `#ifdef _WIN32` 隔离，文件读取统一通过 `common.h` 的 UTF-8 安全封装）。
- 引入任何第三方代码或开源组件时，必须在 [`THIRD_PARTY_NOTICES.md`](../THIRD_PARTY_NOTICES.md) 中如实登记作者、版本、源码位置与许可证，并核对与 GPL-3.0 的兼容性及二进制分发要求。
- 外置高清渲染（`src/core/nds_hd.*`）仅允许作用于放大后的显示帧缓冲，严禁改写原生 VRAM、ROM 镜像或核心存档结构。

---

## 五、安全与边界约束

- 新增归档解压、ROM 解析或存档读取代码时，必须对文件头、偏移、解压上限和目标路径执行严格边界检查，并在 [`tools/safety_test.cpp`](../tools/safety_test.cpp) 中补充畸形/截断/越界用例。
- 涉及 DOS 沙箱或文件 I/O 的改动必须确保读写路径经过 `DosCore::DosPathToHost()` 校验，详见 [`SECURITY.md`](../SECURITY.md)。
- 严禁向仓库提交任何商业 ROM、官方 BIOS、受版权保护的美术图集、签名密钥或本机绝对路径信息。
