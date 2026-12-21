## 改动摘要 / Summary

<!-- 请简明说明本次 PR 解决的问题、实现的功能或优化点 -->

## 改动类型 / Type of Change

- [ ] 🐛 Bug 修复 (Bug fix)
- [ ] ✨ 新特性 / 渲染或核心增强 (New feature)
- [ ] ⚡ 性能优化 (Performance improvement)
- [ ] 📱 Android / 🖥️ Win64 前端体验优化 (Frontend UX)
- [ ] 📚 文档、构建或 CI 完善 (Docs / Build / CI)

## 自检核对清单 / Checklist

- [ ] 代码遵循 0 警告编译基线（`python tools/build.py`）
- [ ] 已运行 `./build/hmds.exe --selfcheck`（14/14 PASS）
- [ ] 未修改或破坏 `struct NDS` 核心存档布局，未在原生 VRAM 中写入外置高清数据
- [ ] 若改动 Android Java 代码：遵守零裸弹窗、零块注释、偏好表双向成对与 `I18nCatalog` 双语同步
- [ ] 确认本 PR **不含任何商业 ROM、官方 BIOS、密钥或个人路径信息**
