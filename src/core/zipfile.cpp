// zipfile.cpp —— zip 读取 + inflate 实现（★ 第 147 轮）
//   inflate 按 RFC1951：STORE / 固定 Huffman / 动态 Huffman 三种块。
//   所有读取都过边界检查，坏流返回 false（考卷专门造坏流验证"不死循环、不越界"）。
#include "zipfile.h"
#include "../common.h"   // ★ 第 272 轮：FileOpenUTF8（中文路径 fopen 必失败）

#include <cstdio>
#include <cstring>

// ============================ 位读取器（LSB 优先）============================
namespace {

struct Bits {
    const uint8_t* p;
    size_t n, pos = 0;          // pos = 已消费的比特数
    bool bad = false;
    Bits(const uint8_t* d, size_t sz) : p(d), n(sz) {}
    int bit()
    {
        if (pos / 8 >= n) { bad = true; return 0; }
        const int b = (p[pos / 8] >> (pos & 7)) & 1;
        pos++;
        return b;
    }
    uint32_t bits(int k)                   // 取 k 位（LSB 先）
    {
        uint32_t v = 0;
        for (int i = 0; i < k; i++) v |= (uint32_t)bit() << i;
        return v;
    }
    void alignByte() { pos = (pos + 7) & ~(size_t)7; }
    size_t bytePos() const { return pos / 8; }
};

// 规范 Huffman：按码长计数 + 按符号顺序展开
struct Huff {
    short count[16] = {0};
    short symbol[288] = {0};
    int  nsym = 0;

    void Build(const uint8_t* lengths, int n)
    {
        for (int i = 0; i < 16; i++) count[i] = 0;
        nsym = n;
        for (int i = 0; i < n; i++) count[lengths[i]]++;
        count[0] = 0;
        short offs[16] = {0};
        for (int i = 1; i < 16; i++) offs[i] = (short)(offs[i - 1] + count[i - 1]);
        for (int i = 0; i < n; i++)
            if (lengths[i]) symbol[offs[lengths[i]]++] = (short)i;
    }

    int Decode(Bits& b) const
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++) {
            code |= b.bit();
            if (b.bad) return -1;
            const int c = count[len];
            if (code - first < c) return symbol[index + (code - first)];
            index += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};

// 固定 Huffman 表（RFC1951 3.2.6）
void FixedTables(Huff& lit, Huff& dist)
{
    uint8_t lengths[288];
    int i = 0;
    for (; i < 144; i++) lengths[i] = 8;
    for (; i < 256; i++) lengths[i] = 9;
    for (; i < 280; i++) lengths[i] = 7;
    for (; i < 288; i++) lengths[i] = 8;
    lit.Build(lengths, 288);
    uint8_t dl[32];
    for (int k = 0; k < 32; k++) dl[k] = 5;
    dist.Build(dl, 32);
}

const short kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
const short kLenExtra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
const short kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
const short kDistExtra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };

// 解一个 Huffman 块；返回 false = 坏流
bool InflateBlock(Bits& b, const Huff& lit, const Huff& dist, std::vector<uint8_t>& out, size_t maxOut)
{
    for (;;) {
        const int sym = lit.Decode(b);
        if (sym < 0) return false;
        if (sym < 256) {
            if (out.size() >= maxOut) return false;
            out.push_back((uint8_t)sym);
        } else if (sym == 256) {
            return true;                     // 块结束
        } else {
            const int li = sym - 257;
            if (li >= 29) return false;
            const int len = kLenBase[li] + (int)b.bits(kLenExtra[li]);
            const int ds = dist.Decode(b);
            if (ds < 0 || ds >= 30) return false;
            const int d = kDistBase[ds] + (int)b.bits(kDistExtra[ds]);
            if (d <= 0 || (size_t)d > out.size()) return false;   // 反向引用越界
            if (out.size() + (size_t)len > maxOut) return false;
            for (int k = 0; k < len; k++) out.push_back(out[out.size() - (size_t)d]);
        }
        if (b.bad) return false;
    }
}

}  // namespace

bool InflateRaw(const uint8_t* src, size_t n, std::vector<uint8_t>& out,
                size_t maxOut, std::string* err)
{
    out.clear();
    if (!src || n == 0) { if (err) *err = "空输入"; return false; }
    Bits b(src, n);
    int last = 0;
    do {
        last = b.bit();
        const int type = (int)b.bits(2);
        if (b.bad) { if (err) *err = "块头被截断"; return false; }
        if (type == 0) {                                  // STORE
            b.alignByte();
            const size_t at = b.bytePos();
            if (at + 4 > n) { if (err) *err = "STORE 头被截断"; return false; }
            const uint32_t len = (uint32_t)src[at] | ((uint32_t)src[at + 1] << 8);
            const uint32_t nlen = (uint32_t)src[at + 2] | ((uint32_t)src[at + 3] << 8);
            if ((len ^ 0xFFFFu) != nlen) { if (err) *err = "STORE 长度校验失败"; return false; }
            if (at + 4 + len > n) { if (err) *err = "STORE 数据被截断"; return false; }
            if (out.size() + len > maxOut) { if (err) *err = "STORE 超出上限"; return false; }
            out.insert(out.end(), src + at + 4, src + at + 4 + len);
            b.pos = (at + 4 + len) * 8;
        } else if (type == 1) {                           // 固定 Huffman
            Huff lit, dist;
            FixedTables(lit, dist);
            if (!InflateBlock(b, lit, dist, out, maxOut)) { if (err) *err = "固定 Huffman 块坏"; return false; }
        } else if (type == 2) {                           // 动态 Huffman
            const int hlit = (int)b.bits(5) + 257;
            const int hdist = (int)b.bits(5) + 1;
            const int hclen = (int)b.bits(4) + 4;
            if (b.bad) { if (err) *err = "动态块头被截断"; return false; }
            static const uint8_t order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
            uint8_t clen[19] = {0};
            for (int i = 0; i < hclen; i++) clen[order[i]] = (uint8_t)b.bits(3);
            Huff chuff;
            chuff.Build(clen, 19);
            uint8_t lengths[320] = {0};
            int idx = 0;
            while (idx < hlit + hdist) {
                const int sym = chuff.Decode(b);
                if (sym < 0) { if (err) *err = "码长表坏"; return false; }
                if (sym < 16) { lengths[idx++] = (uint8_t)sym; }
                else if (sym == 16) {
                    if (idx == 0) { if (err) *err = "重复码长但没有前值"; return false; }
                    const uint8_t prev = lengths[idx - 1];
                    const int rep = 3 + (int)b.bits(2);
                    for (int k = 0; k < rep && idx < hlit + hdist; k++) lengths[idx++] = prev;
                } else if (sym == 17) {
                    const int rep = 3 + (int)b.bits(3);
                    for (int k = 0; k < rep && idx < hlit + hdist; k++) lengths[idx++] = 0;
                } else {
                    const int rep = 11 + (int)b.bits(7);
                    for (int k = 0; k < rep && idx < hlit + hdist; k++) lengths[idx++] = 0;
                }
                if (b.bad) { if (err) *err = "码长表被截断"; return false; }
            }
            Huff lit, dist;
            lit.Build(lengths, hlit);
            dist.Build(lengths + hlit, hdist);
            if (!InflateBlock(b, lit, dist, out, maxOut)) { if (err) *err = "动态 Huffman 块坏"; return false; }
        } else {
            if (err) *err = "非法块类型 3";
            return false;
        }
    } while (!last);
    return true;
}

// ============================ zip ============================
bool ZipArchive::Has(const std::string& name) const { return Find(name) != nullptr; }

const ZipEntry* ZipArchive::Find(const std::string& name) const
{
    for (const auto& e : entries) if (e.name == name) return &e;
    return nullptr;
}

static uint32_t RdU32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t RdU16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool ZipOpen(const uint8_t* data, size_t n, ZipArchive& out)
{
    out = ZipArchive();
    if (!data || n < 22) { out.err = "太小（不足 EOCD）"; return false; }
    // 从尾部向前找 EOCD 签名 PK\x05\x06（最多回退 64KB 以容忍注释）
    const size_t limit = (n > 65557) ? (n - 65557) : 0;
    size_t eocd = (size_t)-1;
    for (size_t i = n - 22 + 1; i-- > limit;) {
        if (data[i] == 0x50 && data[i + 1] == 0x4B && data[i + 2] == 0x05 && data[i + 3] == 0x06) { eocd = i; break; }
    }
    if (eocd == (size_t)-1) { out.err = "找不到 EOCD"; return false; }
    const uint16_t total = RdU16(data + eocd + 10);
    const uint32_t cdSize = RdU32(data + eocd + 12);
    const uint32_t cdOff = RdU32(data + eocd + 16);
    if ((size_t)cdOff + cdSize > n) { out.err = "中央目录越界"; return false; }

    size_t p = cdOff;
    for (uint16_t k = 0; k < total; k++) {
        if (p + 46 > n) { out.err = "中央目录条目被截断"; return false; }
        if (!(data[p] == 0x50 && data[p + 1] == 0x4B && data[p + 2] == 0x01 && data[p + 3] == 0x02)) {
            out.err = "中央目录签名不符";
            return false;
        }
        ZipEntry e;
        e.method = RdU16(data + p + 10);
        e.crc32 = RdU32(data + p + 16);
        e.compSize = RdU32(data + p + 20);
        e.uncompSize = RdU32(data + p + 24);
        const uint16_t nameLen = RdU16(data + p + 28);
        const uint16_t extraLen = RdU16(data + p + 30);
        const uint16_t commentLen = RdU16(data + p + 32);
        e.localOffset = RdU32(data + p + 42);
        if (p + 46 + nameLen > n) { out.err = "条目名越界"; return false; }
        e.name.assign((const char*)(data + p + 46), nameLen);
        out.entries.push_back(e);
        p += 46 + nameLen + extraLen + commentLen;
    }
    out.ok = true;
    return true;
}

bool ZipExtract(const uint8_t* data, size_t n, const ZipEntry& e,
                std::vector<uint8_t>& out, std::string* err)
{
    out.clear();
    if (!data || e.localOffset + 30 > n) { if (err) *err = "本地头越界"; return false; }
    const uint8_t* lh = data + e.localOffset;
    if (!(lh[0] == 0x50 && lh[1] == 0x4B && lh[2] == 0x03 && lh[3] == 0x04)) {
        if (err) *err = "本地头签名不符";
        return false;
    }
    const uint16_t nameLen = RdU16(lh + 26);
    const uint16_t extraLen = RdU16(lh + 28);
    const size_t dataOff = e.localOffset + 30 + nameLen + extraLen;
    if (dataOff + e.compSize > n) { if (err) *err = "数据区越界"; return false; }

    if (e.method == 0) {
        out.assign(data + dataOff, data + dataOff + e.compSize);
        return true;
    }
    if (e.method == 8) {
        return InflateRaw(data + dataOff, e.compSize, out, 64u << 20, err);
    }
    if (err) *err = "不支持的压缩方法";
    return false;
}

bool ReadWholeFileBytes(const char* path, std::vector<uint8_t>& out)
{
    out.clear();
    FILE* f = FileOpenUTF8(path, "rb");   // ★ 第 272 轮：中文路径必须走宽字符打开
    if (!f) return false;
    uint8_t buf[65536];
    size_t got;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0) out.insert(out.end(), buf, buf + got);
    fclose(f);
    return true;
}
