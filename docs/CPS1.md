# CPS1（CAPCOM CPS-1）

> R1618 实测。考卷已经验证到**具体像素值**（如 `(4,4)=0xF800`），但样例 ROM 里没有图块数据。

## 四口径（**当前 4/4**）

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `cps1`（`384x224` · 1 屏）|
| **有考卷** | ✅ | `--cps1-exam` → **PASS 12 / FAIL 0** |
| **有样例** | **✅** | `samples/cps1-demo.bin` + `+gfx` · 非均匀 **85760** / 86016（**99.7%**）|
| **有文档** | ✅ | 本文件 |

## 考卷覆盖（12 条）

考卷直接验证**像素值**，这是比“能加载”强得多的证据：

| 坐标 | 期望值 | 含义 |
|---|---|---|
| `(4,4)` | `0xF800` | L2 tile1 用 pal 0x40，2×1（红）|
| `(40,12)` | `0x001F` | L2 tile2 H 翻转后左半（蓝）|
| `(36,12)` | `0x0000` | L2 tile2 H 翻转后右半为空 |
| `(204,108)` | `0x001F` | 大 tile2 @(200,100) 的 px4 |
| `(50,4)` | `0xF800` | L1 8x8 gfxset0（code8）|
| `(58,4)` | `0x001F` | L1 8x8 gfxset1（code0x28）|
| `(300,150)` | `0x0000` | 图层外为空 |

另外 T10 验证 IN1 手柄位、T11 验证 DSW、T12 验证帧计数。

## 为什么“有样例”还是 ❌

`--cps1-sample gba/hmds-cps1.cps 60` 返回 `nonUniform=0`。

原因不在渲染（考卷已证明 L1/L2 图层能画对），
而在这个 90 字节的 ROM **没往 tile ROM / pal RAM 写东西**。

## 源文件

- `src/core/cps1.cpp` / `cps1.h`（Z80 + 68000 + L1/L2 图层 + PSG/OKI）

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --cps1-exam
build/hmds.exe --cps1-sample ROM 60
```

## 已知缺口

- **无 QSound**：只有 PSG 与 OKI 通道。
- **图层只有 L1/L2**：没有 star field 与 line scroll 的考卷。
- **样例 ROM 是空壳**：与会画画面的 SM `hmds-sms-draw.sms` 形成对比。

## 要变成 4/4 需要什么

把考卷里已经用到的 tile 数据写成一个真实 ROM（写 tile ROM + pal RAM 后让图层真的铺满）。
因为渲染路径已经对了，这一步应该很短。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦数字与实测不一致，`core-verdicts` 闸门会报错。

## R1619 修复：样例现在真的画得出画面

### 根因
`CPS1::LoadROM` **从不填 `gfxRom`** —— 它只读主 ROM，
`gfxRom` 只有考卷 harness 在内存里 `assign(0x4000, 0)` 再逐字节填。

于是 `TilePix` 第一句 `base + tileBytes > gfxRom.size()` 必然返回 0
⇒ 所有图层都是空 ⇒ 画面全同色。

### 修法
`LoadROM` 时若存在 `<rom>+gfx` 伴随文件，就读进 `gfxRom`。
这与 `cps1.h` 注释里早就写着的 `"+gfx"` 约定一致（当时没实现）。

### 自制样例怎么造
照考卷 harness 的做法：

| 步骤 | 内容 |
|---|---|
| `+gfx`（0x4000）| tile code 1（16×16, 128B）的 plane0/2 全 `0xFF` ⇒ pen 1 铺满 |
| 主 ROM 程序 | `A_PAL_BASE=0x90`、`A_SC2_BASE=0x100` |
| pal | `gfxRam[0x9000+5*2]=0xFF00`（pal 5 = 红）|
| scroll | `gfxRam[0x10000+0]=0x0001`、`+2=0x0000`（L2 (0,0)=code1 pal0）|

### 实测
```
core-sample cps1: rom=samples/cps1-demo.bin frames=60 384x224 screens=1
nonUniform=85760 hash=71066DE201D40383 redraw=71066DE201D40383 same=yes
```

384×224 = 86016，非均匀 **85760** ⇒ 覆盖率 **99.7%**。

### 闸门（`cps1-sample-draw`）
四条判据：`rc==0`、`nonUniform > 1000`、`same=yes`、`hash == 71066DE201D40383`。

**反向验证**：把 `+gfx` 移走 ⇒ 闸门 `rc=2`；还原 ⇒ `rc=0`。
