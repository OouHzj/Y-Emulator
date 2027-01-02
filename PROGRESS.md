# Y-Emulator 工程进展与实测基线 · Engineering Progress

> 本文件按阶段记录真实基线、已完成的修复与优化、实测命令与同条件前后对比、已知问题与后续任务。所有性能数据均来自可复现的本机或 CI 实测，未验证项均明确标注。

---

## 一、参考基线（Commit `1c2e401` · 2027-01-02）

- **代码版本**：`src/version.h` `1.4.0`（`HMDS_ROUND 1913`），公开最新发行版 `v1.3.2`
- **构建产物基线**（Windows 11 x64 · MSYS2 UCRT64 GCC 16.2.0）：
  - `build/hmds.exe` 体积：`25,638,665` 字节（全量 115 源并行编译 `39.4s`，**0 警告**）
  - 4 路 GitHub Actions CI（Run `#53249410818`）：Linux + 真 SDL2（3m40s）、Linux ASan+UBSan（2m25s）、Windows MinGW-w64（4m58s）、Android 3-ABI NDK Debug APK（3m10s）全部通过
  - `tools/save_field_probe.py`：全部 17 核未序列化成员候选 = `0`
  - `ycore-safety-test`：`PASS 108 / FAIL 0`
  - `hmds.exe --selfcheck`：`14 suites / 688 assertions PASS, 0 FAIL`
  - `tools/nds_hd_check.py`：`6/6 PASS`
- **核心模拟帧时基线（`1c2e401` · `build/hmds.exe --<core>-perf`）**：

| 核心 | 测试夹具 | 帧数 | 平均帧时 | 最低 / 最高 | 吞吐 FPS | 备注 |
| :--- | :--- | ---: | ---: | ---: | ---: | :--- |
| **GBA** | `gba/hmds-demo.gba` | 600 | `2.107 ms` | `1.994 / 2.904 ms` | `474.7` | 含 PPU/DMA/Audio |
| **SFC** | `gba/hmds-sfcdemo.bin` | 600 | `0.824 ms` | `0.610 / 1.126 ms` | `1213.3` | Mode 0/1 + SPC700 |
| **GB** | `gba/hmds-gbtest.gb` | 600 | `0.240 ms` | `0.224 / 0.587 ms` | `4165.3` | 含 APU + PPU |
| **NDS** | `samples/nds-2d-layers.nds` | 300 | `6.259 ms` | `6.020 / 8.167 ms` | `159.8` | 2D 双屏合成 |

> 注：商业 ROM、实体 Android 真机帧时与外部 CPU 语料（65816 / SPC700）未纳入本基线，后续实测时单独注明环境。

---

## 二、阶段跟踪

### 已完成
- **v1.3.1–v1.3.2**：第三方组件署名（`THIRD_PARTY_NOTICES.md`）、Linux CMake 修复、GitHub Actions 接入、NDS/SFC/GB/GBA 电池存档保护、倒带与 NDS HD 4×–6× 提速。
- **`1c2e401`**：全核心软复位电池存档保留与换卡隔离、PS1 记忆卡（SIO0 `0x81`）/Scratchpad/SPU KOFF、GB/GBC/GBA/SFC/NDS 硬件精度修复、Linux/macOS 完整 SDL2 前端、Win64 拖放与 NDS 热键、4 路 CI（含 ASan+UBSan 与 Android 3-ABI NDK）。
- **Phase 1（P0 可靠性与存档安全）**：
  - 修复 Android 整机备份/恢复（`BackupRestoreHelper.java`、`android_bridge.cpp`）及快捷存档导出（`DiagnosticsSaveHelper.java`）遗漏逐游戏独立自动槽（`slot_auto_<gameKey>.sav/.png`）与 `.srm/.mcr` 电池存档；
  - 统一 Android Java 层全部即时存档、缩略图、ZIP 恢复与逐游戏 `.cfg` 配置（`BackupRestoreHelper.java`、`SlotCheatRewindHelper.java`、`PerGameConfigStore.java`）为同目录临时文件 + `fd.sync()` + 原子替换（绝不先删旧档）；
  - 新增 `yeng::SaveResult` / `FlushBatteryFileEx`（区分 `SAVE_OK / SAVE_UNCHANGED / SAVE_UNAVAILABLE / SAVE_SKIPPED_BLANK / SAVE_WRITE_FAILED / SAVE_CORRUPT_SOURCE`），接入 JNI（`ycore_jni.cpp`）与 `YActivity.java`，写盘失败时显式报错并保留脏标志等待重试；
  - 保护 `yeng::SelfCheck()` 在游戏运行期间仅做只读契约校验（标记 `active-game`），绝不重置或破坏活动核心状态与全局单例。
- **Phase 2（P0 自动化验证盲区修复）**：
  - 升级 `tools/cli_main.cpp` 遍历全部 `ScreenCount()`，支持 `--json`、上下双屏独立哈希、双屏堆叠 24-bit BMP `--shot` 与 `--key-at` / `--touch` 自动化输入验证；
  - 升级 `tools/ci_report.py` 与 `CMakeLists.txt` CTest 校验 NDS 上下双屏（含 `nds-2d.nds`、`nds-2d-layers.nds`、`nds-2d-obj.nds` 与 `nds-2d-input.nds` 按键后下屏哈希由 `F8A625B558C62943` 变为 `115D4869CC0B3943`）；
  - 修复 `tools/check_nds_2d_sample.py` 对已删除 `docs/NDS_SAMPLE.md` 的失效依赖，支持跨平台 `ycore-cli` + Win64 `hmds.exe` 逐像素校验并纳入 `ci_report.py`；
  - 扩展 `ycore-safety-test` 至 **PASS 118 / FAIL 0**（覆盖自动槽白名单、`FlushBatteryFileEx` 全状态码、运行中 `SelfCheck` 状态零污染）。
- **多机种画质与帧率优化 · 第一批（GBA / SFC / GBC 核心与 LCD 校色）**：
  - **SFC**：图层优先 + 8 像素瓦片跨度扫描线渲染、空瓦片早退、32K `s_sfc555to565` 查表、零除法总线、SPC700 2 的幂环形掩码、SDSP `DecodeBlock` 滤波器分支外提；实测 `hmds-sfcdemo.bin` 600 帧由 `0.824 ms`（`1213.3 FPS`）降至 **`0.456 ms`（`2193.4 FPS`，+80.8%）**；
  - **GBA**：F/1 定时器内联快路径与溢出直跳、8 像素瓦片跨度文本 BG + 稀疏全零跳行、非仿射 OBJ 专路径、零开销 32K `AGB-001` LCD 色彩校正查表（默认关闭保哈希逐位一致）；实测 `hmds-demo.gba` 600 帧由 `2.107 ms`（`474.7 FPS`）降至 **`1.694 ms`（`590.3 FPS`，+24.4%）**；
  - **GB / GBC**：零拷贝 `MapRomBank` 指针缓存（彻底消除《牧场物语 GBC 2/3》高频切 bank 的 16 KB `memcpy`）、`GbApu::TickFast` 内联快路径、`RunFrame` 事件对齐 HALT 跳步、瓦片跨度扫描线 PPU、零开销 32K `CGB-001` LCD 色彩校正查表；实测 `hmds-gbtest.gb` 600 帧由 `0.240 ms`（`4165.3 FPS`）降至 **`0.181 ms`（`5517.2 FPS`，+32.5%）**；
  - 验证：`build/hmds.exe` 0 警告、`save_field_probe.py` 未存候选 0、`ycore-safety-test` **PASS 121 / FAIL 0**、19/19 夹具全屏哈希零漂移、`hmds.exe --selfcheck` 14/14（688 断言全绿）。

### 进行中
- **多机种画质与帧率双优化 · 第二批（PS1 真 2× 高清 3D + PS1/NDS 3D/CPU/2D 提速）**：
  - **PS1**：消除每像素 2–5 次 64 位整数除法、4bpp CLUT 预解码、RAM 优先总线、活跃声道批混音 + 真 2×（`640×480`）内部分辨率 3D 光栅化；
  - **NDS**：3D 增量梯度/遮罩直出合成/3×→4–6× 3D 透传/消除 2D 前景 UI 暗边/Top-Left 填充、扫描线脏区合并、ARM/Thumb 跳表译码；
  - **GBA / SFC / GBC**：SFC 图层优先瓦片跨度渲染与零除法总线、GBA 定时器内联与瓦片跨度 PPU、GB 零拷贝切 bank 与内联 APU/定时器 + 零开销 32K GBA/GBC LCD 色彩校正查表；
  - **跨平台显示与着色器**：抽离 `src/core/retro_hd.h`、Win64 单屏原生比例高清直出（告别 512×768 竖屏黑边）+ 64K 融合 LUT + QPC 帧节拍、Android 9-tap xBR GLSL + 正交 LCD 色彩校正 + 分模式 Shader + Ping-Pong 双纹理 + 消除非插值核 120Hz 双倍上传、Linux SDL2 高清热键与 `SDL_LockTexture`。

---

## 三、已知限制与待验证项
- 全局核心单例架构仍需在后续阶段按需实例化与会话隔离（当前通过 `yeng::SelfCheck()` 运行态保护先兜底零破坏）。
- Android CI 当前已验证 3-ABI 编译、打包、元数据与权限白名单，真机长时间运行与商业游戏兼容性需在合法自备 ROM 与实体设备上复测。
