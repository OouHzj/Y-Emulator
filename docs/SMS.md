# SMS（Sega Master System）

> R1617 实测。这个核有考卷、有样例，但之前**没有文档**。

## 四口径

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `sms`（256x192 · 1 屏）|
| **有考卷** | ✅ | `--sms-exam` → **PASS 25 / FAIL 0** |
| **有样例** | ✅ | `gba/hmds-sms-draw.sms` · 非均匀 **43008** 像素 |
| **有文档** | ✅ | 本文件 |

## 样例实测

```
core-sample sms: rom=gba/hmds-sms-draw.sms frames=60 256x192 screens=1
nonUniform=43008 hash=CF96341F2E52EB83 redraw=CF96341F2E52EB83 same=yes
```

两次渲染哈希相同（`same=yes`）。

## 两个样例，只有一个画得出画面

| ROM | 帧数 | nonUniform | 结论 |
|---|---|---|---|
| `gba/hmds-sms.sms`（26 字节）| 60 / 200 / 600 | **0** | 只是个加载器壳，不画东西 |
| `gba/hmds-sms-draw.sms`（69 字节）| 60 | **43008** | 铺背景 + 图块 |

> 旧闸门 `sms-sample` 只验证「ROM 能加载 + 活动核是 sms」，
> **不验证画面**。所以 `hmds-sms.sms` 能通过旧闸门，但画面全同色。

## 考卷覆盖（25 条）

`--sms-exam` 覆盖 Z80 指令、VDP 寄存器、图块与中断。

## 源文件

- `src/core/sms.cpp` / `sms.h`（Z80 + VDP + PSG）

## 复现命令

```
build/hmds.exe --sms-exam
build/hmds.exe --sms-sample gba/hmds-sms-draw.sms 60
```

## 已知缺口

- **无 FM 音源**（YM2413）：只有 PSG 方波/噪声。
- **无 ゲームギア转换**（SMS↔GG 屏幕尺寸与寄存器差异）。
- **样例只有一个真正画画面的**：其余 ROM 都是加载器壳。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦数字与实测不一致，`core-verdicts` 闸门会报错。
