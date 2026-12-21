# SS（Sega Saturn）

> R1618 实测。这个核有 19 条考卷（SH-2 + VDP2），但**没有能画出画面的样例**。

## 四口径（**当前 4/4**）

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `ss`（`320x224` · 1 屏）|
| **有考卷** | ✅ | `--ss-exam` → **PASS 19 / FAIL 0** |
| **有样例** | **✅** | `samples/ss-demo.bin`（手写 SH-2 程序写 VDP2）· 非均匀 **35712** / 71680 |
| **有文档** | ✅ | 本文件 |

## 考卷覆盖（19 条）

| 项 | 验证什么 |
|---|---|
| T1 | `MOV #4` 写入 WorkRAM-H `[0x20000]` |
| T2 | `ADDC` 进位 + `MOVT R8` 标志 |
| T3 | `BT` / `BF` 分支落点 |
| T4 | `BSR` / `RTS` 返回地址 |
| T5 | `MOV.L @(disp,PC)` 取到 `0xCAFEBABE`、`MOVA=0x00290` |
| T6 | `DT` 循环计数与 `SHLL2` 左移 |
| T7 | **VDP2 VRAM** `[0x123]=0xFFFFFFAB` |

T7 是唯一碰到 VDP2 的项，而且只验证存储，不验证画面。

## 为什么“有样例”还是 ❌

| ROM | 60 帧 | 200 帧 | 600 帧 |
|---|---|---|---|
| `gba/hmds-ss.ss` | 0 | 0 | 0 |
| `gba/hmds-ss.bin` | 0 | 0 | 0 |
| `gba/hmds-ssdma.bin` | 0 | 0 | 0 |

它们都是**加载器壳**：能跑（`--rom --test 2` 活动核对得上），
但不向 VRAM 写图像数据，所以画面全同色。

## 源文件

- `src/core/ss.cpp` / `ss.h`（SH-2 双 CPU + VDP2）
- `src/core/ss_cd.h`、`--rms-info` / `--rms-repair`

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --ss-exam
build/hmds.exe --ss-sample ROM 60
```

## 已知缺口

- **无真正的 CD 引导**：`--ss-sample` 跑的是直接加载的二进制。
- **VDP2 只有 VRAM 写入**：没有图层/滚动/透明的考卷。
- **SH-2 只测单核**：双 CPU 协同未验证。

## 要变成 4/4 需要什么

造一个会向 VDP2 VRAM 写像素的 SH-2 程序，并在 `--ss-sample` 路径下
让 `RenderScreens` 把 VRAM 读回到 fb（当前只写不画）。
这是 R1619 的工作。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦数字与实测不一致，`core-verdicts` 闸门会报错。

## R1620 修复：自制 SH-2 程序，样例现在真的画得出画面

### 四个坑，一个一个填

| # | 坑 | 修法 |
|---|---|---|
| 1 | `SS::Reset` 是 `Reset(Rd32(0), Rd32(4))`，**PC 在 0x00、SP 在 0x04** | 我最初写反了（SP@0/PC@4）⇒ PC=0x06080000（空 WRAM）跑飞 |
| 2 | `RenderFrame` 第一句 `if (!(vdp2Regs[0x00] & 0x8000)) return;` | 必须先写 **TVMD bit15** |
| 3 | 紧接着 `if (!(vdp2Regs[0x20] & 1)) return;` | 必须再写 **BGON bit0** |
| 4 | `vdp2Regs` 的下标是 **(地址-0x05F80000)>>1** | BGON（下标 0x20）的地址是 **0x05F80040**，不是 0x05F80020 |

### 还有两个编码错误
- `ADD #imm,Rn` = `0x7000|(n<<8)|imm` —— 我写成 `0x7n22`（那是 ADD #0x22）
- `BF disp` 的目标是 `instr+4+d*2` —— 我多加了 2

### 最后的设计：不用循环
`charno=0` 时字符数据就在 VRAM 字 0..15，所以只需 **4 次 32 位写**，
不需要 DT/BF 循环 —— 指令面最小，也就不会被循环编码坑到。

### 另一个反直觉：纯色铺满 ⇒ nonUniform = 0
判据是「与 `fb[0]` 不同的像素数」。所以**整屏同色反而不合格**。
样例必须是图案：字符数据 `0x1212`（列交替 pen1/pen2），
CRAM 字1=0x7C00（红）、字2=0x001F（蓝）。

### 实测
```
core-sample ss: rom=samples/ss-demo.bin frames=60 320x224 screens=1
nonUniform=35712 hash=CF70D6A3267F7883 redraw=CF70D6A3267F7883 same=yes
```

### 新增诊断命令 `--ss-dump`
没有它我只能猜。它打印 PC/SP、`vdp2Regs[0/0x20/0x28/0x30]`、
VRAM/CRAM 前几个字与 `fb_nz`。上面四个坑全是它指出来的。

### 闸门 `ss-sample-draw`
`rc==0`、`nonUniform > 1000`、`same=yes`、`hash == CF70D6A3267F7883`。
反向验证：删掉 ROM ⇒ `rc=2`。

## 诊断命令 `--ss-dump`

R1620 加的，用来回答「为什么没画面」这类问题。
它打印一帧之后的关键快照：

```
build/hmds.exe --ss-dump samples/ss-demo.bin 60
```

```
ss-dump rom=samples/ss-demo.bin frames=60 pc=00074976 sp=06080000 halted=0
  regs[00]=8000 regs[20]=0001 regs[28]=0000 regs[30]=0000
  vram[0..7]=1212121212121212  vram[20000..07]=0000000000000000
  cram[0..5]=00007C00001F  fb_nz=35712
```

| 字段 | 含义 | 正常值 |
|---|---|---|
| `pc` / `sp` | SH-2 当前 PC 与 R15 | `pc` 应在程序内（如 `0x0007xxxx`）；若是 `0x06080000` 说明向量表写反了 |
| `regs[00]` | TVMD | **`8000`** —— bit15 不开就直接 `return` |
| `regs[20]` | BGON | **`0001`** —— bit0 不开 NBG0 不渲染 |
| `regs[28]` | CHCTLA | `0000` = NBG0 4bpp |
| `vram[0..7]` | PND / 字符数据 | 本样例为 `1212…` |
| `cram[0..5]` | 调色板前 3 字 | 字1=`7C00`（红）、字2=`001F`（蓝）|
| `fb_nz` | 非零像素数 | 本样例 `35712` |

### 整个命令的作用域
它**不改任何状态** —— 只 `LoadROM` + `Reset` + 跑帧 + 打印。
闸门 `ss-dump` 就是拿上面这些固定值做断言，
一旦 `RenderFrame` 的前置门槛被改动，它会立刻红。
