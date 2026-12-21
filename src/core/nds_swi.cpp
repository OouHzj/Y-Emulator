// nds_swi.cpp - SWI 安全实现（流式解压等，防止崩溃）
#include "nds.h"

typedef u8 (*ByteReader)(void* ctx);
struct RdCtx { NDS* n; int cpu; u32 addr; };

static u8 BusRead(void* c) { RdCtx* r = (RdCtx*)c; u8 v = (u8)r->n->ReadMem(r->cpu, r->addr, 1); r->addr++; return v; }

// ---------- LZ77（GBATEK 4 字节小端头：byte0=0x10，bytes1..3=24 位解压长度）----------
static void LZ77Decomp(u8* dst, u32 dstCap, RdCtx& rd, u32& outLen)
{
    u8 header = BusRead(&rd);
    if ((header & 0xF0) != 0x10) { outLen = 0; return; }
    u32 b1 = BusRead(&rd), b2 = BusRead(&rd), b3 = BusRead(&rd);
    u32 len = b1 | (b2 << 8) | (b3 << 16);
    u32 out = 0;
    while (out < len && out < dstCap) {
        u8 flags = BusRead(&rd);
        for (int i = 0; i < 8 && out < len && out < dstCap; i++) {
            if (flags & 0x80) {
                u8 x1 = BusRead(&rd), x2 = BusRead(&rd);
                u32 count = (x1 >> 4) + 3;
                u32 disp = ((u32)(x1 & 0x0F) << 8) | x2;
                u32 srcIdx = out - disp - 1;
                for (u32 k = 0; k < count && out < len && out < dstCap; k++)
                    dst[out++] = (srcIdx < out) ? dst[srcIdx++] : 0;
            } else {
                dst[out++] = BusRead(&rd);
            }
            flags <<= 1;
        }
    }
    outLen = (out < len) ? out : len;
}

// ---------- RL（GBATEK 4 字节小端头：byte0=0x30，bytes1..3=24 位解压长度）----------
static void RLDecomp(u8* dst, u32 dstCap, RdCtx& rd, u32& outLen)
{
    u8 header = BusRead(&rd);
    if ((header & 0xF0) != 0x30) { outLen = 0; return; }
    u32 b1 = BusRead(&rd), b2 = BusRead(&rd), b3 = BusRead(&rd);
    u32 len = b1 | (b2 << 8) | (b3 << 16);
    u32 out = 0;
    while (out < len && out < dstCap) {
        u8 b = BusRead(&rd);
        if (b & 0x80) {
            u32 count = (b & 0x7F) + 3;
            u8 val = BusRead(&rd);
            for (u32 k = 0; k < count && out < len && out < dstCap; k++) dst[out++] = val;
        } else {
            u32 count = (b & 0x7F) + 1;
            for (u32 k = 0; k < count && out < len && out < dstCap; k++) dst[out++] = BusRead(&rd);
        }
    }
    outLen = (out < len) ? out : len;
}

// ---------- Huffman（GBATEK 4-bit / 8-bit 规范解码）----------
static void HuffmanDecomp(u8* dst, u32 dstCap, RdCtx& rd, u32& outLen)
{
    u8 header = BusRead(&rd);
    if ((header & 0xF0) != 0x20) { outLen = 0; return; }
    u32 dataBits = header & 0x0F;
    if (dataBits != 4 && dataBits != 8) { outLen = 0; return; }
    u32 b1 = BusRead(&rd), b2 = BusRead(&rd), b3 = BusRead(&rd);
    u32 datalen = b1 | (b2 << 8) | (b3 << 16);
    u8 treeSizeByte = BusRead(&rd);
    u32 treeBytes = ((u32)treeSizeByte + 1u) * 2u - 1u;
    u8 tree[0x200] = {};
    for (u32 i = 0; i < treeBytes && i < sizeof(tree); i++) tree[i] = BusRead(&rd);
    u32 out = 0;
    u32 nodePos = 0;
    u32 wordOut = 0;
    int wordBits = 0;
    u32 maxWords = (datalen < dstCap ? datalen : dstCap) * 2u + 1024u;
    u32 wordsRead = 0;
    while (out < datalen && out < dstCap && wordsRead < maxWords) {
        wordsRead++;
        u32 bits32 = (u32)BusRead(&rd) | ((u32)BusRead(&rd) << 8) |
                     ((u32)BusRead(&rd) << 16) | ((u32)BusRead(&rd) << 24);
        for (int bi = 31; bi >= 0 && out < datalen && out < dstCap; bi--) {
            u8 node = (nodePos < sizeof(tree)) ? tree[nodePos] : 0;
            u32 bit = (bits32 >> bi) & 1u;
            u32 nextPos = ((nodePos & ~1u) + ((u32)(node & 0x3Fu) + 1u) * 2u + bit) - 1u;
            bool isLeaf = bit ? ((node & 0x40u) != 0) : ((node & 0x80u) != 0);
            if (isLeaf) {
                u8 val = (nextPos < sizeof(tree)) ? tree[nextPos] : 0;
                if (dataBits == 8) {
                    dst[out++] = val;
                } else {
                    wordOut |= ((u32)(val & 0x0Fu) << wordBits);
                    wordBits += 4;
                    if (wordBits >= 8) {
                        dst[out++] = (u8)(wordOut & 0xFFu);
                        wordOut = 0;
                        wordBits = 0;
                    }
                }
                nodePos = 0;
            } else {
                nodePos = nextPos;
            }
        }
    }
    outLen = (out < datalen) ? out : datalen;
}

// ---------- Diff 过滤 ----------
static void DiffUnfilter(u8* data, u32 len, bool is16)
{
    if (!is16) {
        u8 cur = 0;
        for (u32 i = 0; i < len; i++) { cur += data[i]; data[i] = cur; }
    } else {
        u16 cur = 0;
        u32 words = len / 2;
        for (u32 i = 0; i < words; i++) {
            cur += *(u16*)(data + i * 2);
            *(u16*)(data + i * 2) = cur;
        }
    }
}

// ---------- 对外入口 ----------
bool SafeSWI(NDS* n, int cpu, u32 num)
{
    CPU<BusView>& c = (cpu == 0) ? n->cpu9 : n->cpu7;
    u32 src = c.r[0], dst = c.r[1];

    // 输出上限：最高到 4MB 主存
    const u32 CAP = 4 * 1024 * 1024;
    static std::vector<u8> buf;
    buf.resize(CAP);

    switch (num) {
        case 0x10: {   // BitUnPack(r0=src, r1=dst, r2=info)
            u32 info = c.r[2];
            u32 srcLen = n->ReadMem(cpu, info + 0, 2);
            u32 srcBits = n->ReadMem(cpu, info + 2, 1);
            u32 dstBits = n->ReadMem(cpu, info + 3, 1);
            u32 ofsWord = n->ReadMem(cpu, info + 4, 4);
            u32 dataOfs = ofsWord & 0x7FFFFFFFu;
            bool zeroFlag = (ofsWord & 0x80000000u) != 0;
            if (srcBits == 0 || dstBits == 0 || srcBits > 8 || dstBits > 32) return false;
            u32 srcMask = (1u << srcBits) - 1u;
            u32 outWord = 0;
            u32 outBits = 0;
            u32 outAddr = dst;
            for (u32 i = 0; i < srcLen; i++) {
                u8 b = (u8)n->ReadMem(cpu, src + i, 1);
                for (u32 sh = 0; sh < 8; sh += srcBits) {
                    u32 v = (b >> sh) & srcMask;
                    if (v != 0 || zeroFlag) v += dataOfs;
                    outWord |= (v << outBits);
                    outBits += dstBits;
                    if (outBits >= 32) {
                        n->WriteMem(cpu, outAddr, outWord, 4);
                        outAddr += 4;
                        outWord = 0;
                        outBits = 0;
                    }
                }
            }
            if (outBits > 0) n->WriteMem(cpu, outAddr, outWord, 4);
            return false;
        }
        case 0x11: case 0x12: {   // LZ77
            RdCtx rd = { n, cpu, src };
            u32 outLen = 0;
            LZ77Decomp(buf.data(), CAP, rd, outLen);
            if (num == 0x12) {
                for (u32 i = 0; i + 1 < outLen && i + 1 < CAP; i += 2) {
                    u32 w = (u32)buf[i] | ((u32)buf[i + 1] << 8);
                    n->WriteMem(cpu, dst + i, w, 2);
                }
                if ((outLen & 1u) && outLen <= CAP) n->WriteMem(cpu, dst + outLen - 1, buf[outLen - 1], 1);
            } else {
                for (u32 i = 0; i < outLen && i < CAP; i++) n->WriteMem(cpu, dst + i, buf[i], 1);
            }
            return false;
        }
        case 0x13: {   // Huffman
            RdCtx rd = { n, cpu, src };
            u32 outLen = 0;
            HuffmanDecomp(buf.data(), CAP, rd, outLen);
            for (u32 i = 0; i + 3 < outLen && i + 3 < CAP; i += 4) {
                u32 w = (u32)buf[i] | ((u32)buf[i + 1] << 8) | ((u32)buf[i + 2] << 16) | ((u32)buf[i + 3] << 24);
                n->WriteMem(cpu, dst + i, w, 4);
            }
            for (u32 i = (outLen & ~3u); i < outLen && i < CAP; i++) n->WriteMem(cpu, dst + i, buf[i], 1);
            return false;
        }
        case 0x14: case 0x15: {   // RL
            RdCtx rd = { n, cpu, src };
            u32 outLen = 0;
            RLDecomp(buf.data(), CAP, rd, outLen);
            if (num == 0x15) {
                for (u32 i = 0; i + 1 < outLen && i + 1 < CAP; i += 2) {
                    u32 w = (u32)buf[i] | ((u32)buf[i + 1] << 8);
                    n->WriteMem(cpu, dst + i, w, 2);
                }
                if ((outLen & 1u) && outLen <= CAP) n->WriteMem(cpu, dst + outLen - 1, buf[outLen - 1], 1);
            } else {
                for (u32 i = 0; i < outLen && i < CAP; i++) n->WriteMem(cpu, dst + i, buf[i], 1);
            }
            return false;
        }
        case 0x16: case 0x17: {   // Diff8（4 字节小端头：byte0=0x81, bytes1..3=len）
            RdCtx rd = { n, cpu, src };
            u8 hdr = BusRead(&rd);
            (void)hdr;
            u32 len = (u32)BusRead(&rd) | ((u32)BusRead(&rd) << 8) | ((u32)BusRead(&rd) << 16);
            if (len > CAP) len = CAP;
            for (u32 i = 0; i < len; i++) buf[i] = BusRead(&rd);
            DiffUnfilter(buf.data(), len, false);
            for (u32 i = 0; i < len; i++) n->WriteMem(cpu, dst + i, buf[i], 1);
            return false;
        }
        case 0x18: {   // Diff16（4 字节小端头：byte0=0x82, bytes1..3=len）
            RdCtx rd = { n, cpu, src };
            u8 hdr = BusRead(&rd);
            (void)hdr;
            u32 len = (u32)BusRead(&rd) | ((u32)BusRead(&rd) << 8) | ((u32)BusRead(&rd) << 16);
            if (len > CAP) len = CAP;
            for (u32 i = 0; i < len; i++) buf[i] = BusRead(&rd);
            DiffUnfilter(buf.data(), len, true);
            for (u32 i = 0; i + 1 < len; i += 2) {
                u32 w = (u32)buf[i] | ((u32)buf[i + 1] << 8);
                n->WriteMem(cpu, dst + i, w, 2);
            }
            return false;
        }
    }
    return false;
}