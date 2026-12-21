# GB（Game Boy DMG）

> R1616 实测。R1616 收紧文档判据后新暴露：之前被 `GBA.md` 冒充了文档。

## 四口径

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `gb`（`160x144` · 1 屏）|
| **有考卷** | ✅ | `--gb-exam` → **PASS 26 / FAIL 0** |
| **有样例** | ✅ | `gba/hmds-gbtest.gb` · 非均匀 **17366** 像素 |
| **有文档** | ✅ | 本文件 |

## 样例实测

```
core-sample gb: rom=gba/hmds-gbtest.gb frames=60 160x144 screens=1 nonUniform=17366 hash=37912181D6B3959B redraw=37912181D6B3959B same=yes
```

两次渲染哈希相同（`same=yes`）—— 确定性成立。

## 考卷覆盖

`--gb-exam` **PASS 26 / FAIL 0**，覆盖 WRAM/VRAM/OAM/HRAM/IO/栈/中断/音频。

> 注意：`--gb-exam` 的实现在 `src/core/gb_nes_psx_exam.cpp`，
> 与 NES / PSX 共用同一个文件（都是 Z80/6502/MIPS 类考卷）。

## 源文件

- `src/core/gb.cpp` / `gb.h`（LR35902 + PPU + APU）
- `src/core/gb_sound.cpp` / `gb_sound.h`
- 考卷在 `src/core/gb_nes_psx_exam.cpp`

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --gb-exam
build/hmds.exe --gb-sample gba/hmds-gbtest.gb 60
```

## 已知缺口

- **无 MBC 存档的跨进程恢复考卷**（GBA 有）。
- **色彩渲染未验证**：DMG 绿色调色板在不同实现间可能不一致。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦这里的数字与实测不一致，`core-verdicts` 闸门会报错。
