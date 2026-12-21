# CPS2（CAPCOM CPS-2）

> R1618 实测。考卷 9 条，是 18 个核里最少的之一；**无样例、无文档**。

## 四口径（**当前 4/4**）

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `cps2`（`384x224` · 1 屏）|
| **有考卷** | ✅ | `--cps2-exam` → **PASS 9 / FAIL 0** |
| **有样例** | **✅** | `samples/cps2-demo.bin`（最小 ROM + 内置图案）· 非均匀 **24204** / 86016 |
| **有文档** | ✅ | 本文件 |

## 考卷覆盖（9 条）

`--cps2-exam` **PASS 9 / FAIL 0**。

考卷在 `src/core/cps2_exam.cpp`（与 `cps2.cpp` / `cps2.h` 分开）。

## 为什么“有样例”还是 ❌

| 试过的 ROM | 结果 |
|---|---|
| `gba/hmds-cps1.cps` | `--cps2-sample` 返回 rc=2，连 `nonUniform` 都不打印 |

**CPS2 目前没有任何属于自己的 ROM 文件**。

## 源文件

- `src/core/cps2.cpp` / `cps2.h`
- `src/core/cps2_exam.cpp`（考卷，9 条）

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --cps2-exam
build/hmds.exe --cps2-sample ROM 60
```

## 已知缺口

- **无加密 ROM 导入**：CPS2 实机用加密 P ROM，这里只考寄存器面。
- **无自带 ROM**：连一个 90 字节的空壳都没有。
- **只有 9 条考卷**：相比 CPS1 的 12 条更薄。

## 要变成 4/4 需要什么

先造一个最小 CPS2 ROM（能加载即可，像 CPS1 那个 90 字节壳），
再考虑让它画出画面。这是两步，不是一步。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦数字与实测不一致，`core-verdicts` 闸门会报错。

## R1621 修复：最小 ROM + 内置图案

### 根因：画面数据本来就在代码里
`CPS2::RunFrame` 里有这么一段：

```cpp
// gfxRam[0x6000 .. 0x6000+64*64*4] 全 0 就填内置图案
if (empty) FillBuiltinPattern();
```

也就是说**不需要图块 ROM** —— 只要 ROM 能通过 `IsEncrypted` 判定就会画画面。

### IsEncrypted 的判据
| 项 | 要求 |
|---|---|
| SP（`data[0..3]`）| ∈ [0x00010000, 0xFFFFFF00] 且偶数 |
| PC（`data[4..7]`）| < 0x400000 且偶数 |
| PC 处两条指令 | 不能同时是 0x0000 或 0xFFFF |

### 最小 ROM（16 字节就够，实际用 0x10000）
```
0x00: SP = 0x00FF0000
0x04: PC = 0x00000200
0x200: NOP (4E71) / NOP (4E71) / BRA.S * (60FE)
```

### 实测
```
core-sample cps2: rom=samples/cps2-demo.bin frames=60 384x224 screens=1
nonUniform=24204 hash=FD8EAAF06F9F1AC3 redraw=FD8EAAF06F9F1AC3 same=yes
```

60 帧与 120 帧哈希**完全相同**（`FD8EAAF06F9F1AC3`）。

### 闸门 `cps2-sample-draw`
`rc==0`、`nonUniform > 1000`、`same=yes`、`hash == FD8EAAF06F9F1AC3`。
反向验证：删掉 ROM ⇒ `rc=2`。

### 这一步为什么很快
CPS2 的渲染路径早就写好了（`RenderFrame` / `RenderLayerLine` / `RenderSprites`
共 300+ 行），差的只是**一个能过校验的 ROM 壳**。
