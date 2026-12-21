# DOS（8086 / .COM 与 .EXE）

> R1616 实测。考卷 222 条，是 18 个核里最多的之一。

## 四口径

| 口径 | 状态 | 证据 |
|---|---|---|
| **能启动** | ✅ | `--list-cores` 列出 `dos`（`640x400` · 1 屏）|
| **有考卷** | ✅ | `--dos-exam` → **PASS 222 / FAIL 0** |
| **有样例** | ✅ | `gba/hmds-dosdemo.com` · 非均匀 **2800** 像素 |
| **有文档** | ✅ | 本文件 |

## 样例实测

```
core-sample dos: rom=gba/hmds-dosdemo.com frames=60 640x400 screens=1 nonUniform=2800 hash=B59CAA90118F3003 redraw=B59CAA90118F3003 same=yes
```

两次渲染哈希相同（`same=yes`）—— 确定性成立。

## 考卷覆盖

`--dos-exam` **PASS 222 / FAIL 0**，主要层：

| 项 | 验证什么 |
|---|---|
| D1 / D2 | `mov ax,0x1234`、`ah`/`al` 拆分与再组合 |
| D3 / D4 | `add` / `sub` 结果 |
| D5 | ZF 标志位 |
| D6 / D7 | 循环 4 次与计数 |
| D8 / D9 | `push`/`pop` 栈平衡 |
| D10 | 乘法 22136 |
| D11 / D11b / D12 | **`INT 21h` AH=02 输出字符、AH=09 串输出** |

`INT 21h` 共实现 **36 个功能号**（6h/2Eh/...）。

## 源文件

- `src/core/dos.cpp` / `dos.h`（8086 解码 + 40 个指令 + MZ 装载器 + INT 21h）
- `dos/`、`dos_out/` 沙箱目录（`--dos-status` 查看）

## 复现命令

```
build/hmds.exe --list-cores
build/hmds.exe --dos-exam
build/hmds.exe --dos-sample gba/hmds-dosdemo.com 60
```

## 已知缺口

- **只实现 40 个指令**：距完整 8086 差得远。
- **没有真模式与保护模式切换**。
- 非均匀像素只有 **2800**（640x400 = 256000，占 1.1%）—— DOX 样例只打了几行字。

---

本文件由 `docs/CORE_VERDICTS.md` 的判定驱动：
一旦这里的数字与实测不一致，`core-verdicts` 闸门会报错。
