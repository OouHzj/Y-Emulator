// ============================================================================
// archive7z.h —— R1861: 自研零依赖 .7z (LZMA / LZMA2 / Copy / Deflate / BCJ)
//                       与 .cso (CISO 压缩光盘) 原生容器解压引擎
//
//   设计原则：
//     · 零第三方库、全跨平台（Win64 GCC + Android arm64/armv7/x86_64 Clang）
//     · 全程严格边界与内存上限校验（防损坏流/炸弹包 OOM）
//     · 支持明文头 kHeader(0x01) 与压缩头 kEncodedHeader(0x17) 及固实块切片
// ============================================================================
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// 原始 LZMA1 流解压（props5 = 5 字节属性头：lc/lp/pb + 4 字节字典大小）
bool LzmaDecodeRaw(const uint8_t* props5, const uint8_t* src, size_t srcLen,
                   uint64_t outSize, std::vector<uint8_t>& out,
                   std::string* err = nullptr);

// 原始 LZMA2 分块流解压（prop1 = 1 字节字典属性）
bool Lzma2DecodeRaw(uint8_t prop1, const uint8_t* src, size_t srcLen,
                    uint64_t outSize, std::vector<uint8_t>& out,
                    std::string* err = nullptr);

// 7z 归档条目元数据
struct Entry7z {
    std::string name;
    uint64_t    size = 0;
    uint64_t    offsetInFolder = 0;
    uint32_t    crc32 = 0;
    int         folderIndex = -1;
    bool        hasCrc = false;
    bool        isDir = false;
};

struct Coder7z {
    uint8_t              id[16] = {};
    uint8_t              idLen = 0;
    uint32_t             numInStreams = 1;
    uint32_t             numOutStreams = 1;
    std::vector<uint8_t> props;
};

struct Folder7z {
    std::vector<Coder7z>                 coders;
    std::vector<std::pair<uint32_t,uint32_t>> bindPairs;   // (inIdx, outIdx)
    std::vector<uint32_t>                packedStreams;
    std::vector<uint64_t>                unpackSizes;
    uint64_t                             packOffset = 0;
    std::vector<uint64_t>                packSizes;
    uint32_t                             unpackCrc = 0;
    bool                                 hasCrc = false;
};

struct Archive7z {
    std::vector<Folder7z> folders;
    std::vector<Entry7z>  entries;
    bool                  ok = false;
    bool                  encrypted = false;
    std::string           err;
};

// 解析 .7z 文件头（自动解码 kEncodedHeader 压缩目录表），不解压正文件体
bool Archive7zOpen(const uint8_t* data, size_t size, Archive7z& out);

// 解压单个条目到 out（支持固实块切片、多级 Coder 链与 CRC32 校验）
bool Archive7zExtract(const uint8_t* data, size_t size, const Archive7z& arc,
                      size_t entryIndex, std::vector<uint8_t>& out,
                      size_t maxOutBytes = 192u * 1024u * 1024u,
                      std::string* err = nullptr);

// CISO (.cso) 压缩 ISO 光盘镜像识别与解压
bool IsCsoBuffer(const uint8_t* data, size_t size);
bool DecompressCsoBuffer(const uint8_t* data, size_t size,
                         std::vector<uint8_t>& out,
                         size_t maxOutBytes = 192u * 1024u * 1024u,
                         std::string* err = nullptr);

// R1864: MAME CHD v5 (.chd) 压缩光盘容器识别、头部解析与解压（零第三方库：支持未压缩/zlib/lzma/cdzl/cdlz 与 CD 2448->2048 数据轨提取）
struct ChdInfo {
    uint32_t version = 0;
    uint32_t compressors[4] = {};
    uint64_t logicalBytes = 0;
    uint64_t mapOffset = 0;
    uint64_t metaOffset = 0;
    uint32_t hunkBytes = 0;
    uint32_t unitBytes = 0;
    uint32_t totalHunks = 0;
    bool     isCd = false;
    bool     compressed = false;
    std::string firstTrackMeta;
};

bool IsChdBuffer(const uint8_t* data, size_t size);
bool ParseChdV5Header(const uint8_t* data, size_t size, ChdInfo& out, std::string* err = nullptr);
// 解压 CHD v5 为连续数据流；当 unitBytes==2448 或 2352 且 extractIso2048==true 时自动提取 2048 字节 ISO 数据扇区
bool DecompressChdV5Buffer(const uint8_t* data, size_t size,
                           std::vector<uint8_t>& out,
                           bool extractIso2048 = true,
                           size_t maxOutBytes = 192u * 1024u * 1024u,
                           std::string* err = nullptr);
// 依据光盘引导扇区/ISO9660 PVD 特征自动判断所属核心（"psx" / "ss" / "md"）
const char* DetectDiscCoreFromImage(const uint8_t* data, size_t size);
// 标准 IEEE 802.3 CRC32（供 BIOS/固件指纹与归档校验共用）
uint32_t CalcCrc32Bytes(const uint8_t* data, size_t size);
