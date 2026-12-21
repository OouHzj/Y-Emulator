Y —— Android 端（包名 ou.zz.hsh）

这些工程文件由 `python tools/mk_android.py` 组装生成（与桌面端共用 `src/core/` 全部 18+ 模拟器核心）。

## 构建

1. 推荐使用项目一键构建脚本：`python tools/build_android.py --build`（debug）或 `--release`（自签 release）
2. 或用 Android Studio（含 NDK + CMake 3.22+）直接打开 `android/` 目录构建

## 当前能力（R1803）

- **18 核 + J2ME + C64 底座共享编译**：三架构（`arm64-v8a` / `armeabi-v7a` / `x86_64`）NDK Clang 0 告警；
- **线程安全 JNI 桥接**：双锁隔离核心与 `ANativeWindow`，放大裁剪零越界，支持竖屏/横屏并排精准浮点触屏；
- **完整游玩链路**：双屏布局、可拖拽自定义虚拟按键、音频输出、10 槽缩略图存档、金手指、倍速/倒带、MP4 录屏与跨端 `library.json`。
