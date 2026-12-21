# NeoGeo 四口径判定

> R1611 实测。上一次盘点时 neogeo 是唯一标为「脚手架」的核。

## 四口径

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--neogeo-boot-exam` 7 条全过；`CoreById("neogeo")` 可用 |
| **有考卷** | ✅ | `--neogeo-exam` **7 条**；`--neogeo-cart-exam` ZIP 载入与排序 |
| **有样例** | **✅（R1611 新增）** | **自制 P ROM** `samples/neogeo-demo.p1`（65536 字节）|
| **有文档** | ✅ | 本文件 |

**结论：NeoGeo = 四口径齐（4/4）。**

## 样例实测

```
core-sample neogeo: rom=samples/neogeo-demo.p1 frames=30 320x256 screens=1
nonUniform=59100 hash=8F142C338AA8EFD3 redraw=8F142C338AA8EFD3 same=yes
```

| 项 | 值 |
|---|---|
| 分辨率 | **320×256** |
| 非均匀像素 | **59100** |
| 帧哈希 | `8F142C338AA8EFD3` |
| 两次渲染 | **一致**（`same=yes`）|

## 样例 ROM 是怎么造的

纯手写 68000 机器码，不依赖任何工具链：

```
0x000: SP  = 0x0010F000
0x004: PC  = 0x000200
0x200: LEA   $3C0000, A0        ; 41 F9 00 3C 00 00
0x206: MOVEQ #imm, D0           ; 70 xx      × 32
0x208: MOVE.B D0, (A0)+         ; 10 C0
       BRA.S *                  ; 60 FE
```

往 VRAM 写 32 个不同字节，所以画面非空且非均匀（59100 个像素不同于背景）。

## 闸门（`neogeo-sample`，新增）

三条判据：
- `exit == 0`
- `same=yes`（两次渲染哈希一致）
- 输出含 `nonUniform=`

**反向验证**：删掉 `samples/neogeo-demo.p1` 后闸门立刻红（报「找不到样例」），恢复后回 0。

## 为什么这一步很重要

之前 neogeo 只能跑 `build/` 里临时生成的 P ROM，
**那不算「有样例」** —— 样例必须是**仓库里的固定文件**，
否则别人拿走仓库就复现不了。

这与 NDS 3D 的 R1585 同一个道理：`--play` 跑一个临时文件不算样例，
`samples/nds-3d.nds` 进仓才算。

## 全核样例盘点（R1612）

对 `regress.py` 里引用的**全部 11 个样例路径**做三项检查：

| 核 | 样例路径 | 存在 | 非空 | 已入库 |
|---|---|---|---|---|
| gba | `gba/hmds-demo.gba` | ✅ | ✅ | ✅ |
| gb | `gba/hmds-gbtest.gb` | ✅ | ✅ | ✅ |
| nes | `gba/hmds-nesdemo.nes` | ✅ | ✅ | ✅ |
| md | `gba/hmds-mddemo.bin` | ✅ | ✅ | ✅ |
| pce | `gba/hmds-pcedemo.bin` | ✅ | ✅ | ✅ |
| wsc | `gba/hmds-wscdemo.wsc` | ✅ | ✅ | ✅ |
| sfc | `gba/hmds-sfcdemo.bin` | ✅ | ✅ | ✅ |
| n64 | `gba/hmds-n64demo.n64` | ✅ | ✅ | ✅ |
| dos | `gba/hmds-dosdemo.com` | ✅ | ✅ | ✅ |
| nds | `rom/牧场物语精灵驿站.nds` | ✅ | ✅ | ✅ |
| **neogeo** | `samples/neogeo-demo.p1` | ✅ | ✅ | ✅ |

**11 / 11 全部合格。**

## 为什么要查「已入库」而不只是「存在」

`build/neogeo_boot_exam.p1` 也存在、也非空，但它是**考卷运行时写出来的**。
它永远会存在（只要跑过考卷），但别人 clone 下来就没有。

`git ls-files --error-unmatch` 是唯一能区分这两种情况的手段。

## 闸门（`samples-tracked`，新增）

对每个样例路径要求：存在 + 非空 + `git ls-files` 成功。

**反向验证**：`git rm --cached samples/neogeo-demo.p1`（不删文件）后闸门立刻红
（报「未入库（可能是运行时产物）」），`git add` 后恢复。
