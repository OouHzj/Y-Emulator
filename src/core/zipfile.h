// ============================================================================
// zipfile.h —— ★ 第 147 轮：JAR/zip 读取 + DEFLATE 解压（J2ME 预研第 2 步）
//
//   为什么必须自己写 inflate：JAR 里的 class 几乎都是 **DEFLATE** 压缩的，
//   只支持 STORE 等于"什么都打不开"。inflate 也是后续能吃 zip 形态资源的基础。
//
//   实现取舍：
//     · 只做**解压**（deflate 编码用不到，不会写）
//     · 按 RFC1951 支持三种块：STORE / 固定 Huffman / 动态 Huffman
//     · 全程边界检查：坏流必须返回失败而不是越界或死循环（考卷专门造坏流）
//     · 不做 CRC 校验以外的完整性承诺（CRC 可选，读得出就返回）
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// 解压一段 raw deflate 数据到 out（自动扩容）。失败返回 false 并写 err。
bool InflateRaw(const uint8_t* src, size_t n, std::vector<uint8_t>& out,
                size_t maxOut = 64u << 20, std::string* err = nullptr);

struct ZipEntry {
    std::string name;
    uint16_t method = 0;        // 0 = STORE, 8 = DEFLATE
    uint32_t crc32 = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localOffset = 0;
};

struct ZipArchive {
    std::vector<ZipEntry> entries;
    bool ok = false;
    std::string err;

    bool Has(const std::string& name) const;
    const ZipEntry* Find(const std::string& name) const;
};

// 只解析中央目录（不读数据体）；坏包返回 false
bool ZipOpen(const uint8_t* data, size_t n, ZipArchive& out);

// 取出某个条目的**解压后**内容（STORE 直接拷，DEFLATE 走 inflate）
bool ZipExtract(const uint8_t* data, size_t n, const ZipEntry& e,
                std::vector<uint8_t>& out, std::string* err = nullptr);

// 小工具：读整个文件（UTF-8 路径），失败返回 false
bool ReadWholeFileBytes(const char* path, std::vector<uint8_t>& out);
