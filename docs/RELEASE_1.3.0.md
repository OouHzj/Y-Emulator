# 1.3.0 发布说明（R491）

> 版本：**1.3.0 / R491**；渠道：内测；回归：**114 项 0 失败**（1.2.2 时 109 项）。
> 上一版：[`RELEASE_1.2.2.md`](RELEASE_1.2.2.md)。

## 一、这一版新增了什么

### 1.1 诊断：把"文件问题"和"核没实现"彻底分开

- `--check-rom` 现在按顺序回答四个问题：**是不是压缩包**（ZIP/RAR/7z/GZIP）→ **是不是空/截断**
  → **头部对不对**（SFC/GB/GBA/MD/NES）→ **能不能跑**；
- `--doctor` 扩到 **14 项**：ROM 体检（**递归扫子目录**）、**ROM 按核统计**、**快捷键冲突**；
- `--sfc-case <语料> <用例名>`：单条 65816 用例逐字段对照（打印操作码/模式位/dp+X 实际地址/期望/实测）。

### 1.2 SFC：Mode 5/6 的 512 宽 + 隔行

- Mode 5/6 输出 **512 宽**，**BG1 走偶列 / BG2 走奇列**（真子像素配对）；
- **隔行 448 行**双场交替；
- 仍未做：8bpp 合成、478 行 PAL。

### 1.3 N64 RDP：能贴图、能混色

- **TEXRECT(0xE4)** 真字段布局 + **16bpp 直取** + UV 最近邻；
- **CI4 / CI8 + TLUT** 调色板纹理；
- **组合器最小实现**：`SETPRIMCOLOR(0xFA)` + `SETCOMBINE(0xFC)`，支持 TEXEL0 × PRIMITIVE 与 **alpha 与运算**。

### 1.4 DOS：输入、滚屏、目录遍历

- `INT 16h` **16 槽键盘缓冲**（`AH=00/01/02`）+ **宿主按键边沿喂键**（可关）；
- `INT 10h 06h/07h` **滚窗**（含清窗）；
- `INT 21h 4Eh/4Fh` **目录遍历** + `AH=1Ah` 设 DTA + 通配符（**只在 `dos/` 沙箱内**，越界按"没有匹配文件"）；
- `--dos-exam` 从 51 涨到 **100 条**。

### 1.5 J2ME RMS：记录库 + 三件套工具

- `RmsStore`：`open / addRecord / getRecord / setRecord / numRecords / save / delete`，
  落盘 `rms/<库名>.rms`（`[magic RSM1][记录数][长度][字节…]`）；
- `--rms-info <文件|目录> [--json] [--sort size]`、`--rms-verify <目录>`（0/2 退出码）。

### 1.6 呈现与交互

- 显示预设 **8 套**（新增「整数倍优先」「铺满优先」，会连旋转/镜像/色彩一起复位）；
- 回放：**按帧步进** `,`/`.`、标题栏**输入摘要**、`F9` 导当前帧、`F10` 导前后各 5 帧；
- `--perf-bench`：**预算百分比**列、`statsParts` 占比、`--bench-only` 取表、`perf.json.partial` 标记。

## 二、验证方式（都能自己复现）

```bat
python tools/build.py                 :: 0 告警
python tools/regress.py               :: 114 项 0 失败（约 3 分钟）
hmds.exe --doctor                     :: 14 项环境体检
hmds.exe --version                    :: 1.3.0（R491 · 内测）
```

## 三、已知边界（不承诺）

- **N64 / DOS 是演示级**：不承诺商业卡带 / 商业 DOS 游戏；
- **65816 外部语料残余 1 条**（`e1 e 8669`）：已定论**语料自身不自洽**，复查
  `hmds.exe --sfc-case tools/testroms/sst-sparse/v1 "e1 e 8669"`；
- **RMS** 不支持加密 / 共享库 / `listRecordStores` / 事件监听；
- `COMPAT.md` 的 7 条未实测项（Win10、独显 vsync、不同 DPI、高刷）需要第二台机器。

## 四、升级注意

- 版本号单源在 `src/version.h`（`HMDS_VERSION` / `HMDS_ROUND`），包名/安装器/`--version`/崩溃抬头全部引用它；
- 存档格式**未变**（即时存档 + RMS 都是），可直接沿用旧档。
