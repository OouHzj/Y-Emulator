## 改动摘要 / Summary

<!-- 请简明说明本次 PR 解决的问题、实现的功能或优化点 -->

## 改动类型 / Type of Change

- [ ] Bug 修复 (Bug fix)
- [ ] 新特性 / 渲染或核心增强 (New feature)
- [ ] 性能优化 (Performance improvement)
- [ ] Android / Win64 前端体验优化 (Frontend UX)
- [ ] 安全、文档、构建或 CI 完善 (Security / Docs / Build / CI)

## 自检核对清单 / Checklist

- [ ] 跨平台 CMake 构建与测试通过（`cmake -S . -B build-cli && cmake --build build-cli && ctest --test-dir build-cli --output-on-failure`）
- [ ] Windows 构建保持 0 警告基线（`python tools/build.py`）且 `./build/hmds.exe --selfcheck` 全部通过
- [ ] 未破坏 `struct NDS` 核心存档布局，未向原生 VRAM 写入外置高清数据
- [ ] 若新增或改动第三方代码：已核对与 GPL-3.0 的许可证兼容性并同步更新 `THIRD_PARTY_NOTICES.md`
- [ ] 若改动 Android Java 代码：遵守零外部 UI 库、零裸弹窗、偏好表成对登记与中英词条同步规范
- [ ] 确认本 PR **不含任何商业 ROM、官方 BIOS、签名密钥或本机隐私路径**
