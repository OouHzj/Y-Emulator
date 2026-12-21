# PCE（PC Engine / HuC6280）

> R1616 实测。这个核之前被判为「2/4（无考卷无文档）」，R1615 发现考卷一直在（写日志）。

## 四口径

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `pce`（`256x224` · 1 屏）|
| **有考卷** | ✅ | `--pce-exam` → **PASS 14 / FAIL 0** |
| **有样例** | ✅ | `gba/hmds-pcedemo.bin` · 非均匀 **54272** 像素 |
| **有文档** | ✅ | 本文件 |

## 样例实测

```
core-sample pce: rom=gba/hmds-pcedemo.bin frames=60 256x224 screens=1 nonUniform=54272 hash=DA6663869314F703 redraw=DA6663869314F703 same=yes
```

两次渲染哈希相同（`same=yes`）—— 确定性成立。

## 考卷覆盖

`--pce-exam` 共 **14 条**，每条都是 HuC6280 指令后的**寄存器/内存快照**：

| 项 | 验证什么 |
|---|---|
| T1 / T2 / T10 | `lda`、`sta`、寻址模式后 A 的值 |
| T3 / T14 | 立即数与零页写回 |
| T4 / T5 | 栈操作后 SP 与内存 |
| T6 / T9 | 分页寄存器 MPR 切换 |
| T7 / T8 | `inc`/`dec` 与标志位 |
| T11 / T12 / T13 | 逻辑运算与比较 |

**注意**：输出写在 `emu_log.txt`，stdout 为空。
只读 stdout 会把它误判为「无考卷」（R1613 就这么错了）。

## 源文件

- `src/core/pce.cpp` / `pce.h`（HuC6280 + VDC + PSG 6 声道）
- 外部语料对比在 `tools/ref/`

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --pce-exam
build/hmds.exe --pce-sample gba/hmds-pcedemo.bin 60
```

## 已知缺口

- **无独立的 VDC 画面考卷**：现有 14 条全是 CPU 层，没有“写 VRAM 后画面对不对”的断言。
- **ADPCM 只有 4 声道实现**，没做 OKI MSW5205 的完整寄存器面。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦这里的数字与实测不一致，`core-verdicts` 闸门会报错。
