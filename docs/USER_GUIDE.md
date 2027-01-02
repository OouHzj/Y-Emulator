# Y-Emulator 用户手册 · User Guide

本手册面向 **Windows x64 桌面端**、**Android 移动端**与 **Linux / macOS 命令行端**用户，涵盖快速上手、游戏库管理、键位操作、即时存档、金手指、NDS HD 2.0 外置高清图集及常见问题排查。

> **免责声明**：Y-Emulator 不包含任何商业游戏 ROM、官方 BIOS 或受版权保护的游戏素材。请仅使用您合法拥有的个人游戏备份。

---

## 一、Windows 桌面端快速上手

### 1.1 启动与现代游戏库

解压发行版压缩包（`Y-Emulator-v1.4.0-win64.zip`）后，直接双击 `hmds.exe` 即可进入现代 Win32 + GDI+ 桌面游戏库：

![Windows 现代 GDI+ 游戏库](../assets/desktop-library.png)

游戏库支持以下常用操作：
- **拖放直接启动 / 导入**：直接将单个 ROM 或压缩包（`.zip`/`.7z`/`.cso`/`.chd`/`.m3u`）拖入主窗口即可立即导入并启动；拖入多个文件或整个文件夹会自动批量导入游戏库；
- **原路径添加游戏**：点击右上角 `+ 添加游戏`，支持一次多选多个 ROM（支持含空格与中文的路径），不会强制复制占用额外磁盘空间；
- **扫描目录**：可将常用 ROM 放入程序同级 `rom/` 目录，或按 `R` 触发重新扫描；
- **检索与分组**：支持实时搜索、按平台筛选、收藏与自定义标签；
- **2K 高清图集开关**：当选中匹配外置图集的 NDS 游戏时，顶部横幅会自动识别图集并显示高清徽章；开启「高清图块」后启动即可自动启用对应档位。

### 1.2 游戏内界面与常用快捷键

进入游戏后，顶部提供半透明悬浮顶栏（显示运行倍率与 2K 图集实时命中率），按下 `Esc` 可唤出暂停菜单：

| 按键 | 功能 |
| :--- | :--- |
| 方向键 | 方向键（D-Pad） |
| `Z` / `X` / `A` / `S` | 动作键（B / A / Y / X） |
| `Q` / `W` | 肩键（L / R） |
| `Enter` / `Backspace` | Start / Select |
| 鼠标左键点击下屏 | NDS 触控笔输入 |
| `Esc` / `Tab` | 暂停菜单 / 游戏库 |
| `F1` / `F2` | 设置面板 / 金手指面板 |
| `F3` | 循环切换 NDS 双屏布局 |
| `F4` | 倒带一步（启动时需启用 `--rewind`） |
| `F5` | 手动写入当前卡带电池存档（含 PS1 `.mcr`）及已启用的金手指配置 |
| `F6` / `F7` | 保存 / 读取当前槽位的即时存档 |
| `F8` | 打开或关闭槽位面板，默认截图快捷键也绑定在此键 |
| `F9` / `F10` | 上一个 / 下一个存档槽 |
| `F11` / `F12` | 切换快进 / 暂停并向前运行一帧 |
| `Ctrl + H` | 切换单屏复古高清 / NDS HD 渲染倍率（1×–4×） |
| `Ctrl + G` | 开关 GBA / GBC 硬件 LCD 色彩校正（`AGB-001` / `CGB-001`） |
| `Ctrl + P` | 切换 PS1 真 2×（`640×480`）内部 3D 高清分辨率 |
| `Ctrl + M`（按住） | NDS 零权限合成吹麦（风车等互动场景） |
| `Ctrl + L` / `Ctrl + T` | NDS 软件合盖开关 / 切换系统实时 RTC 时钟 |
| `Ctrl + F9` | 开始 / 停止录屏 |

> 桌面端原生支持 **XInput 手柄**（即插即用），键位可在设置面板中自定义并自动持久化至 `keymap.json`。

---

## 二、Android 移动端上手指南

安装官方发行包 **`Y-Emulator-v1.4.0-android.apk`**（支持 `arm64-v8a` / `armeabi-v7a` / `x86_64`）后打开应用：

| 横屏大厅 | 4× (1K) 实时高清运行 | NDS 专属工具与帧时监控 |
| :---: | :---: | :---: |
| ![Android 横屏大厅](../assets/android-home.png) | ![Android 实时运行](../assets/android-2k-live.png) | ![Android NDS 工具面板](../assets/android-timing.png) |

### 2.1 导入与管理
- 点击顶部 `+ 导入` 通过系统文档选择器导入单个 ROM（支持 `.nds` / `.gba` / `.gb` / `.gbc` / `.nes` / `.sfc` / `.md` / `.zip` / `.7z` 等格式）；
- 点击 `扫目录` 可批量扫描已授权的本地目录；
- 支持横竖屏自适应、平台筛选、搜索排序，以及整机存档与配置备份/恢复。

### 2.2 游戏内操控与 NDS 专属工具
- 游戏内滑动或点击侧边栏按钮可打开快捷面板，支持即时存档、倒带、自由调整虚拟按键位置与透明度、自由拖拽双屏布局；
- **渲染滤镜与画质选项**：支持 Sharp Bilinear、CRT、LCD、Vibrant、真 9-tap xBR 硬件着色器，以及 GBA/GBC LCD 硬件校色与 PS1 1×/2× 内部分辨率切换；
- **NDS 专属工具**：内置软件合盖、零权限合成吹麦（不申请麦克风权限）、RTC 时间偏移、高清倍率切换与实时 P95 帧时面板。

---

## 三、NDS HD 2.0 外置高清图集

Y-Emulator 支持在不修改 ROM、不污染原生 VRAM 与存档的前提下，通过外置图集在显示层实时替换 NDS 2D 图层（BG0–3 含 256 色扩展调色板 + OAM 精灵）：

- **图集目录位置**：
  - Windows：`<程序目录>/nds-hd/<16位ROM指纹>/`
  - Android：`Android/data/ou.zz.hsh/files/nds-hd/<16位ROM指纹>/`
- **加载方式**：
  - Windows：在游戏库打开「高清图块」开关，启动匹配 ROM 时自动识别；
  - Android：进入游戏内侧边栏 `画面 → NDS 专属工具`，点击「加载高清图块」，也可开启「开局自动加载高清图块」。
- **自制图集指南**：开发者可使用 `hmds.exe --nds-hd-scan out.csv` 导出画面图块键，格式规范详见 [NDS HD 2.0 技术说明](PLAN_NDS_HD_PILOT.md)。

---

## 四、存档与金手指

> 💡 **想在剧情分支前留个档？** 先在游戏内正常存档。Windows 端可用 `F9` / `F10` 选一个空槽，按 `F6` 记下这一刻。想回到分支前，选回同一槽位再按 `F7`。

- **卡带电池存档（`.sav` / `.srm`）**：默认保存在 ROM 同目录或应用私有存档目录中，定期自动落盘并在正常退出时写入。详见 [存档机制说明](SAVE.md)。
- **即时存档（`.state`）**：按槽位保存完整机器状态；启用或关闭外置 NDS HD 图集**不会改变**任何即时存档数据结构。
- **倒带**只保存在内存中。Windows 端用 `hmds.exe --rewind` 启动，运行一段时间后按 `F4` 回退。Android 端在游戏内快捷面板启用倒带。退出后如需接着玩，请使用卡带存档或即时存档。
- **内置金手指与内存搜索**：支持导入标准 Action Replay / `usrcheat.dat` 格式金手指库、按游戏单独开关条目、地址冲突提示及实时内存数值搜索。详见 [内置金手指模块说明](CHEAT_MODULE.md)。

---

## 五、Linux / macOS 桌面端（SDL2）与命令行运行器

在 Linux 或 macOS 上使用 CMake 构建后：
- 若系统安装了 `libsdl2-dev`（SDL2 开发库），将自动构建完整可玩的图形窗口端 `ycore-sdl`（含 48 kHz 音频、NDS 双屏布局与鼠标触控、手柄热插拔、多槽位即时存档 `F5`/`F7` + `1–5`、倒带 `Backspace`、快进 `Tab`、NDS 吹麦 `F6` / 合盖 `F9` 与 NDS HD 2.0）；
- 无头命令行工具 `ycore-cli` 可用于批量跑帧、截图或校验确定性画面哈希：

```bash
# 启动 SDL2 桌面窗口（自动识别后缀与 .zip/.7z/.m3u，可选 NDS HD 倍率）
./build-cli/ycore-sdl path/to/game.nds --hd-scale 3

# 运行内置开源测试夹具并输出屏幕哈希
./build-cli/ycore-cli --core md --rom gba/hmds-mddemo.bin --frames 60 --hash

# 输出首帧/末帧 BMP 截图
./build-cli/ycore-cli --core gba --rom gba/hmds-demo.gba --frames 20 --shot out.bmp

# 查看全部支持的核心 ID
./build-cli/ycore-cli --help
```

---

## 六、遇到问题如何自查

1. **运行内置自检**：
   - Windows：`./build/hmds.exe --selfcheck`（无需任何 ROM，验证 14 项核心子系统）
   - 跨平台：`ctest --test-dir build-cli --output-on-failure`
2. **查看常见问题**：请参阅 [FAQ.md](FAQ.md)。
3. **提交反馈**：请前往 [GitHub Issues](https://github.com/OouHzj/Y-Emulator/issues) 提交复现步骤与版本号，**切勿附带任何商业 ROM 或 BIOS 文件**。
