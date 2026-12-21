# MD（核文档）

> R1665 建立。此前只有 `MD_VIDEO_NOTES.md` 这类笔记，
> 判定表的「有文档」一直指向笔记而不是核文档。

## 四口径

| 口径 | 状态 | 依据 |
|---|---|---|
| **能启动** | ✅ | `hmds.exe --md-exam` 可执行并返回 0 |
| **有考卷** | ✅ | `--md-exam` **102 条**，0 失败 |
| **有样例** | ✅ | `gba/hmds-mddemo.bin`，`nonUniform=67568` |
| **有文档** | ✅ | 本文件 |

## 已实现
见 `MD_VIDEO_NOTES.md`。

## 已知缺口
见 `docs/CORE_GAPS.md`。
