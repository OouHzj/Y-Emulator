// ============================================================================
// core_registry.h —— R1306: **核 id 的唯一数据源**
//
//   加一个核只需改 **两个文件**：
//     ① `src/core/core_api.cpp` 的 `CoreById`（必须，因为要返回实例）
//     ② `src/core/core_registry.cpp` 的 `kAllCoreIds[]`（必须，因为要出现在列表里）
//   契约考卷 / `--list-cores` / `regress.py` **全部自动跟随**。
//
//   为什么不自动注册：静态初始化顺序在跨编译单元时不可靠，
//   而本项目要求零警告 + 可预测。一个显式数组是最简单可靠的单一数据源。
// ============================================================================
#pragma once

// 全部已注册核的 id（顺序 = `--list-cores` 的显示顺序）
extern const char* const kAllCoreIds[];
extern const int kAllCoreCount;

// 与 kAllCoreCount 一致（供断言用）
int CoreRegistryCount();
// 下标越界返回 nullptr
const char* CoreIdAt(int idx);
