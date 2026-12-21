# WSC（WonderSwan Color）

> R1616 实测。R1615 发现它一直有 18 条考卷（写日志）。

## 四口径

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `wsc`（`224x144` · 1 屏）|
| **有考卷** | ✅ | `--wsc-exam` → **PASS 18 / FAIL 0** |
| **有样例** | ✅ | `gba/hmds-wscdemo.wsc` · 非均匀 **30208** 像素 |
| **有文档** | ✅ | 本文件 |

## 样例实测

```
core-sample wsc: rom=gba/hmds-wscdemo.wsc frames=60 224x144 screens=1 nonUniform=30208 hash=FA3208ACBE126683 redraw=FA3208ACBE126683 same=yes
```

两次渲染哈希相同（`same=yes`）—— 确定性成立。

## 考卷覆盖

`--wsc-exam` 共 **18 条**，覆盖 V30MZ 指令与显示层：

| 项 | 验证什么 |
|---|---|
| T1 | `mov bx,imm` 后 `[0x601]` 写回 |
| T2 | `pushf` / `ax` 与 CF、bit1 |
| T3 | `jz` 跳转落点 |
| T4 | `call` / `ret` 的返回地址 |
| T5 | `out` / `in` 与寄存器读回 |
| T5b | **分页寄存器** `[0x4000:0x9000]=0xA7`（bank0）|
| T6 | VBlank 中断后的计数 |
| T7 | **BG/FG tile 像素**（`(4,4)=0xF800`、`(18,3)=0x001F`）|

T7 是唯一直接验证画面的项。

## 源文件

- `src/core/wsc.cpp` / `wsc.h`（V30MZ + 显示 + 4 声道音频）

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --wsc-exam
build/hmds.exe --wsc-sample gba/hmds-wscdemo.wsc 60
```

## 已知缺口

- **旋转模式只有 `--wsc-rotate-exam`**，没并入主考卷。
- **存档 SRAM 的跨进程恢复**未在主考卷里验证。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦这里的数字与实测不一致，`core-verdicts` 闸门会报错。
