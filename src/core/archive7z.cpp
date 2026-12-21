// ============================================================================
// archive7z.cpp —— R1861: 自研零依赖 .7z (LZMA / LZMA2 / Copy / Deflate / BCJ)
//                         与 .cso (CISO 压缩光盘) 原生容器解压实现
// ============================================================================
#include "core/archive7z.h"
#include "core/zipfile.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace {

constexpr uint32_t kTopValue   = 1u << 24;
constexpr int      kBitBits    = 11;
constexpr uint32_t kBitTotal   = 1u << kBitBits;
constexpr int      kMoveBits   = 5;
constexpr uint16_t kProbInit   = kBitTotal / 2;

constexpr uint8_t kSig7z[6] = { 0x37, 0x7A, 0xBC, 0xAF, 0x27, 0x1C };

// 7z 属性 ID（规范常量）
enum PropId7z : uint8_t {
    kEnd                  = 0x00,
    kHeader               = 0x01,
    kArchiveProperties    = 0x02,
    kAdditionalStreams    = 0x03,
    kMainStreamsInfo      = 0x04,
    kFilesInfo            = 0x05,
    kPackInfo             = 0x06,
    kUnpackInfo           = 0x07,
    kSubStreamsInfo       = 0x08,
    kSize                 = 0x09,
    kCRC                  = 0x0A,
    kFolder               = 0x0B,
    kCodersUnpackSize     = 0x0C,
    kNumUnpackStream      = 0x0D,
    kEmptyStream          = 0x0E,
    kEmptyFile            = 0x0F,
    kAnti                 = 0x10,
    kName                 = 0x11,
    kCTime                = 0x12,
    kATime                = 0x13,
    kMTime                = 0x14,
    kWinAttributes        = 0x15,
    kComment              = 0x16,
    kEncodedHeader        = 0x17,
    kStartPos             = 0x18,
    kDummy                = 0x19,
};

static inline uint16_t RdLE16(const uint8_t* p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t RdLE32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint64_t RdLE64(const uint8_t* p)
{
    return (uint64_t)RdLE32(p) | ((uint64_t)RdLE32(p + 4) << 32);
}

static uint32_t CalcCrc32(const uint8_t* data, size_t len)
{
    static const auto tbl = [] {
        std::array<uint32_t, 256> table{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        return table;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i)
        crc = tbl[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// ============================================================================
// 标准 LZMA 区间解码器与模型状态（可供 LZMA1 与 LZMA2 复用）
// ============================================================================
struct RangeDec {
    const uint8_t* p = nullptr;
    const uint8_t* end = nullptr;
    uint32_t range = 0xFFFFFFFFu;
    uint32_t code = 0;
    bool overflow = false;

    bool Init(const uint8_t* src, size_t len)
    {
        if (len < 5 || src[0] != 0) return false;
        p = src + 1;
        end = src + len;
        range = 0xFFFFFFFFu;
        code = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16)
             | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
        p += 4;
        overflow = false;
        return true;
    }

    inline void Normalize()
    {
        if (range < kTopValue) {
            range <<= 8;
            if (p < end) {
                code = (code << 8) | (uint32_t)(*p++);
            } else {
                code <<= 8;
                overflow = true;
            }
        }
    }

    inline uint32_t Bit(uint16_t& prob)
    {
        const uint32_t bound = (range >> kBitBits) * (uint32_t)prob;
        if (code < bound) {
            range = bound;
            prob = (uint16_t)(prob + ((kBitTotal - prob) >> kMoveBits));
            Normalize();
            return 0u;
        }
        range -= bound;
        code -= bound;
        prob = (uint16_t)(prob - (prob >> kMoveBits));
        Normalize();
        return 1u;
    }

    inline uint32_t DirectBits(int n)
    {
        uint32_t res = 0;
        for (int i = 0; i < n; ++i) {
            range >>= 1;
            code -= range;
            const uint32_t t = 0u - (code >> 31);
            code += range & t;
            res = (res << 1) | (t + 1u);
            Normalize();
        }
        return res;
    }

    inline uint32_t BitTree(uint16_t* probs, int bits)
    {
        uint32_t m = 1;
        for (int i = 0; i < bits; ++i) m = (m << 1) | Bit(probs[m]);
        return m - (1u << bits);
    }

    inline uint32_t BitTreeRev(uint16_t* probs, int bits)
    {
        uint32_t m = 1, sym = 0;
        for (int i = 0; i < bits; ++i) {
            const uint32_t b = Bit(probs[m]);
            m = (m << 1) | b;
            sym |= (b << i);
        }
        return sym;
    }
};

struct LenModel {
    uint16_t choice = kProbInit;
    uint16_t choice2 = kProbInit;
    uint16_t low[16][8];
    uint16_t mid[16][8];
    uint16_t high[256];

    void Reset()
    {
        choice = choice2 = kProbInit;
        for (int p = 0; p < 16; ++p)
            for (int i = 0; i < 8; ++i) low[p][i] = mid[p][i] = kProbInit;
        for (int i = 0; i < 256; ++i) high[i] = kProbInit;
    }

    uint32_t Decode(RangeDec& rc, uint32_t posState)
    {
        if (rc.Bit(choice) == 0u) return rc.BitTree(low[posState], 3);
        if (rc.Bit(choice2) == 0u) return 8u + rc.BitTree(mid[posState], 3);
        return 16u + rc.BitTree(high, 8);
    }
};

struct LzmaCore {
    int lc = 3, lp = 0, pb = 2;
    uint32_t state = 0;
    uint32_t rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;

    uint16_t isMatch[12][16];
    uint16_t isRep[12];
    uint16_t isRepG0[12];
    uint16_t isRepG1[12];
    uint16_t isRepG2[12];
    uint16_t isRep0Long[12][16];
    uint16_t posSlot[4][64];
    uint16_t posDecoders[115];
    uint16_t posAlign[16];
    LenModel lenDec;
    LenModel repLenDec;
    std::vector<uint16_t> litProbs;

    bool SetPropsByte(uint8_t d)
    {
        if (d >= 225u) return false;
        lc = (int)(d % 9u);
        d = (uint8_t)(d / 9u);
        lp = (int)(d % 5u);
        pb = (int)(d / 5u);
        if (lc + lp > 12) return false;
        litProbs.assign((size_t)0x300u << (lc + lp), kProbInit);
        return true;
    }

    void ResetState()
    {
        state = 0;
        rep0 = rep1 = rep2 = rep3 = 0;
        for (int s = 0; s < 12; ++s) {
            isRep[s] = isRepG0[s] = isRepG1[s] = isRepG2[s] = kProbInit;
            for (int p = 0; p < 16; ++p)
                isMatch[s][p] = isRep0Long[s][p] = kProbInit;
        }
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < 64; ++i) posSlot[k][i] = kProbInit;
        for (int i = 0; i < 115; ++i) posDecoders[i] = kProbInit;
        for (int i = 0; i < 16; ++i) posAlign[i] = kProbInit;
        lenDec.Reset();
        repLenDec.Reset();
        std::fill(litProbs.begin(), litProbs.end(), kProbInit);
    }

    bool DecodeChunk(const uint8_t* src, size_t srcLen,
                     std::vector<uint8_t>& out, size_t dictBase,
                     size_t targetSize, std::string* err)
    {
        RangeDec rc;
        if (!rc.Init(src, srcLen)) {
            if (err) *err = "LZMA 区间编码头无效";
            return false;
        }
        const uint32_t pbMask = (1u << pb) - 1u;
        const uint32_t lpMask = (1u << lp) - 1u;

        while (out.size() < targetSize) {
            const size_t dictPos = out.size() - dictBase;
            const uint32_t posState = (uint32_t)dictPos & pbMask;

            if (rc.Bit(isMatch[state][posState]) == 0u) {
                const uint8_t prev = (dictPos > 0) ? out.back() : 0u;
                const size_t litIdx = (((dictPos & lpMask) << lc) + (size_t)(prev >> (8 - lc))) * 0x300u;
                uint16_t* probs = litProbs.data() + litIdx;
                uint32_t sym = 1;
                if (state >= 7u) {
                    if ((size_t)rep0 >= dictPos) {
                        if (err) *err = "LZMA 字面匹配偏移越界";
                        return false;
                    }
                    uint8_t matchByte = out[out.size() - 1u - (size_t)rep0];
                    do {
                        const uint32_t matchBit = (uint32_t)((matchByte >> 7) & 1u);
                        matchByte <<= 1;
                        const uint32_t bit = rc.Bit(probs[((1u + matchBit) << 8) + sym]);
                        sym = (sym << 1) | bit;
                        if (matchBit != bit) break;
                    } while (sym < 0x100u);
                }
                while (sym < 0x100u) sym = (sym << 1) | rc.Bit(probs[sym]);
                out.push_back((uint8_t)(sym & 0xFFu));
                state = (state < 4u) ? 0u : ((state < 10u) ? (state - 3u) : (state - 6u));
            } else {
                uint32_t len = 0;
                if (rc.Bit(isRep[state]) == 1u) {
                    if (rc.Bit(isRepG0[state]) == 0u) {
                        if (rc.Bit(isRep0Long[state][posState]) == 0u) {
                            if ((size_t)rep0 >= dictPos) {
                                if (err) *err = "LZMA ShortRep 偏移越界";
                                return false;
                            }
                            out.push_back(out[out.size() - 1u - (size_t)rep0]);
                            state = (state < 7u) ? 9u : 11u;
                            continue;
                        }
                    } else {
                        uint32_t dist;
                        if (rc.Bit(isRepG1[state]) == 0u) {
                            dist = rep1;
                        } else {
                            if (rc.Bit(isRepG2[state]) == 0u) {
                                dist = rep2;
                            } else {
                                dist = rep3;
                                rep3 = rep2;
                            }
                            rep2 = rep1;
                        }
                        rep1 = rep0;
                        rep0 = dist;
                    }
                    len = 2u + repLenDec.Decode(rc, posState);
                    state = (state < 7u) ? 8u : 11u;
                } else {
                    rep3 = rep2;
                    rep2 = rep1;
                    rep1 = rep0;
                    len = 2u + lenDec.Decode(rc, posState);
                    state = (state < 7u) ? 7u : 10u;
                    const uint32_t lenCtx = std::min<uint32_t>(len - 2u, 3u);
                    const uint32_t slot = rc.BitTree(posSlot[lenCtx], 6);
                    if (slot < 4u) {
                        rep0 = slot;
                    } else {
                        const int directBits = (int)((slot >> 1) - 1u);
                        uint32_t dist = (2u | (slot & 1u)) << directBits;
                        if (slot < 14u) {
                            dist += rc.BitTreeRev(posDecoders + dist - slot, directBits);
                        } else {
                            dist += rc.DirectBits(directBits - 4) << 4;
                            dist += rc.BitTreeRev(posAlign, 4);
                            if (dist == 0xFFFFFFFFu) {
                                // 标准 EOS 标记
                                break;
                            }
                        }
                        rep0 = dist;
                    }
                }
                const size_t curDictPos = out.size() - dictBase;
                if ((size_t)rep0 >= curDictPos) {
                    if (err) *err = "LZMA 回溯距离超出字典";
                    return false;
                }
                const size_t copyN = std::min<size_t>((size_t)len, targetSize - out.size());
                const size_t backDist = (size_t)rep0 + 1u;
                for (size_t i = 0; i < copyN; ++i) {
                    out.push_back(out[out.size() - backDist]);
                }
            }
            if (rc.overflow && out.size() < targetSize) {
                if (err) *err = "LZMA 压缩流提前截断";
                return false;
            }
        }
        return out.size() == targetSize;
    }
};

// ============================================================================
// BCJ 过滤器解码（x86 / ARM / ARM-Thumb —— 7-Zip 默认用于可执行体与 ROM）
// ============================================================================
static void FilterBcjX86(uint8_t* data, size_t size)
{
    if (size < 5) return;
    static const bool kMaskAllowed[8] = { true, true, true, false, true, false, false, false };
    static const uint8_t kMaskToBit[8] = { 0, 1, 2, 2, 3, 3, 3, 3 };
    uint32_t prevMask = 0;
    size_t prevPos = (size_t)-5;
    const size_t limit = size - 4;
    for (size_t pos = 0; pos < limit; ) {
        uint8_t b = data[pos];
        if (b != 0xE8u && b != 0xE9u) { pos++; continue; }
        const size_t d = pos - prevPos;
        if (d > 3) prevMask = 0;
        else {
            prevMask = (prevMask << (d - 1)) & 7u;
            if (prevMask != 0) {
                const uint8_t check = data[pos + 4 - kMaskToBit[prevMask]];
                if (!kMaskAllowed[prevMask] || (check == 0x00u || check == 0xFFu)) {
                    prevPos = pos;
                    prevMask = (prevMask << 1) | 1u;
                    pos++;
                    continue;
                }
            }
        }
        prevPos = pos;
        const uint8_t hi = data[pos + 4];
        if (hi == 0x00u || hi == 0xFFu) {
            uint32_t src = RdLE32(data + pos + 1);
            uint32_t dest;
            for (;;) {
                dest = src - (uint32_t)(pos + 5u);
                if (prevMask == 0) break;
                const uint32_t idx = kMaskToBit[prevMask] * 8u;
                const uint8_t tb = (uint8_t)(dest >> (24u - idx));
                if (tb != 0x00u && tb != 0xFFu) break;
                src = dest ^ ((1u << (32u - idx)) - 1u);
            }
            data[pos + 1] = (uint8_t)(dest & 0xFFu);
            data[pos + 2] = (uint8_t)((dest >> 8) & 0xFFu);
            data[pos + 3] = (uint8_t)((dest >> 16) & 0xFFu);
            data[pos + 4] = (uint8_t)(~(((dest >> 24) & 1u) - 1u));
            pos += 5;
            prevMask = 0;
        } else {
            prevMask = (prevMask << 1) | 1u;
            pos++;
        }
    }
}

static void FilterBcjArm(uint8_t* data, size_t size)
{
    for (size_t i = 0; i + 4 <= size; i += 4) {
        if (data[i + 3] == 0xEBu) {
            uint32_t v = ((uint32_t)data[i] | ((uint32_t)data[i + 1] << 8) | ((uint32_t)data[i + 2] << 16)) << 2;
            v -= (uint32_t)(i + 8u);
            v >>= 2;
            data[i]     = (uint8_t)(v & 0xFFu);
            data[i + 1] = (uint8_t)((v >> 8) & 0xFFu);
            data[i + 2] = (uint8_t)((v >> 16) & 0xFFu);
        }
    }
}

static void FilterBcjArmThumb(uint8_t* data, size_t size)
{
    for (size_t i = 0; i + 4 <= size; i += 2) {
        if ((data[i + 1] & 0xF8u) == 0xF0u && (data[i + 3] & 0xF8u) == 0xF8u) {
            uint32_t src = (((uint32_t)(data[i + 1] & 0x7u) << 19)
                          | ((uint32_t)data[i] << 11)
                          | ((uint32_t)(data[i + 3] & 0x7u) << 8)
                          | (uint32_t)data[i + 2]) << 1;
            uint32_t dest = (src - (uint32_t)(i + 4u)) >> 1;
            data[i + 1] = (uint8_t)(0xF0u | ((dest >> 19) & 0x7u));
            data[i]     = (uint8_t)((dest >> 11) & 0xFFu);
            data[i + 3] = (uint8_t)(0xF8u | ((dest >> 8) & 0x7u));
            data[i + 2] = (uint8_t)(dest & 0xFFu);
            i += 2;
        }
    }
}

// ============================================================================
// 7z 二进制流游标与变长整数解析
// ============================================================================
struct Reader7z {
    const uint8_t* data = nullptr;
    size_t size = 0;
    size_t pos = 0;

    bool CanRead(size_t n) const { return n <= size && pos <= size - n; }

    bool ReadU8(uint8_t& v)
    {
        if (!CanRead(1)) return false;
        v = data[pos++];
        return true;
    }

    bool ReadU32(uint32_t& v)
    {
        if (!CanRead(4)) return false;
        v = RdLE32(data + pos);
        pos += 4;
        return true;
    }

    bool Skip(uint64_t n)
    {
        if (n > size || pos > size - (size_t)n) return false;
        pos += (size_t)n;
        return true;
    }

    bool ReadVarU64(uint64_t& out)
    {
        uint8_t first = 0;
        if (!ReadU8(first)) return false;
        uint8_t mask = 0x80u;
        uint64_t val = 0;
        for (int i = 0; i < 8; ++i) {
            if ((first & mask) == 0u) {
                const uint64_t hi = (uint64_t)(first & (mask - 1u));
                out = val | (hi << (8 * i));
                return true;
            }
            uint8_t b = 0;
            if (!ReadU8(b)) return false;
            val |= ((uint64_t)b << (8 * i));
            mask >>= 1;
        }
        out = val;
        return true;
    }

    bool ReadBoolVec(size_t count, std::vector<uint8_t>& flags)
    {
        flags.assign(count, 0);
        uint8_t cur = 0;
        for (size_t i = 0; i < count; ++i) {
            if ((i & 7u) == 0u) {
                if (!ReadU8(cur)) return false;
            }
            flags[i] = (cur & (0x80u >> (i & 7u))) ? 1u : 0u;
        }
        return true;
    }

    bool ReadBoolVecOrAll(size_t count, std::vector<uint8_t>& flags)
    {
        uint8_t allDef = 0;
        if (!ReadU8(allDef)) return false;
        if (allDef != 0u) {
            flags.assign(count, 1u);
            return true;
        }
        return ReadBoolVec(count, flags);
    }

    bool ReadCrcDigests(size_t count, std::vector<uint8_t>& has, std::vector<uint32_t>& crcs)
    {
        if (!ReadBoolVecOrAll(count, has)) return false;
        crcs.assign(count, 0u);
        for (size_t i = 0; i < count; ++i) {
            if (has[i]) {
                if (!ReadU32(crcs[i])) return false;
            }
        }
        return true;
    }
};

struct ParsedStreams7z {
    uint64_t              packPos = 0;
    std::vector<uint64_t> packSizes;
    std::vector<Folder7z> folders;
    std::vector<uint64_t> subSizes;
    std::vector<uint8_t>  subHasCrc;
    std::vector<uint32_t> subCrcs;
    std::vector<int>      subFolderIdx;
    std::vector<uint64_t> subOffsetInFolder;
    bool                  encrypted = false;
};

static bool IsCoderId(const Coder7z& c, const uint8_t* pat, uint8_t len)
{
    return c.idLen == len && std::memcmp(c.id, pat, len) == 0;
}

static bool ParsePackInfo(Reader7z& r, ParsedStreams7z& ps, std::string& err)
{
    if (!r.ReadVarU64(ps.packPos)) { err = "PackInfo packPos 截断"; return false; }
    uint64_t numPack = 0;
    if (!r.ReadVarU64(numPack) || numPack > 65536u) { err = "PackInfo 数量异常"; return false; }
    ps.packSizes.assign((size_t)numPack, 0);

    for (;;) {
        uint8_t id = 0;
        if (!r.ReadU8(id)) { err = "PackInfo 提前结束"; return false; }
        if (id == kEnd) break;
        if (id == kSize) {
            for (size_t i = 0; i < ps.packSizes.size(); ++i) {
                if (!r.ReadVarU64(ps.packSizes[i])) { err = "PackInfo size 截断"; return false; }
            }
        } else if (id == kCRC) {
            std::vector<uint8_t> has; std::vector<uint32_t> crcs;
            if (!r.ReadCrcDigests(ps.packSizes.size(), has, crcs)) { err = "PackInfo CRC 截断"; return false; }
        } else {
            err = "PackInfo 含未知属性";
            return false;
        }
    }
    return true;
}

static bool ParseFolder(Reader7z& r, Folder7z& f, bool& encrypted, std::string& err)
{
    uint64_t numCoders = 0;
    if (!r.ReadVarU64(numCoders) || numCoders == 0 || numCoders > 16u) {
        err = "7z Folder Coder 数量异常";
        return false;
    }
    uint32_t totalIn = 0, totalOut = 0;
    f.coders.resize((size_t)numCoders);
    for (size_t i = 0; i < (size_t)numCoders; ++i) {
        uint8_t flags = 0;
        if (!r.ReadU8(flags)) { err = "Coder flags 截断"; return false; }
        Coder7z& c = f.coders[i];
        c.idLen = flags & 0x0Fu;
        if (c.idLen == 0 || c.idLen > 15u || !r.CanRead(c.idLen)) {
            err = "Coder ID 长度非法";
            return false;
        }
        std::memcpy(c.id, r.data + r.pos, c.idLen);
        r.pos += c.idLen;

        static const uint8_t kAesId[4] = { 0x06, 0xF1, 0x07, 0x01 };
        if (IsCoderId(c, kAesId, 4)) encrypted = true;

        if (flags & 0x10u) {
            uint64_t nin = 0, nout = 0;
            if (!r.ReadVarU64(nin) || !r.ReadVarU64(nout) || nin > 16u || nout > 16u) {
                err = "复杂 Coder 流数异常";
                return false;
            }
            c.numInStreams = (uint32_t)nin;
            c.numOutStreams = (uint32_t)nout;
        } else {
            c.numInStreams = 1;
            c.numOutStreams = 1;
        }
        if (flags & 0x20u) {
            uint64_t propSz = 0;
            if (!r.ReadVarU64(propSz) || propSz > 256u || !r.CanRead((size_t)propSz)) {
                err = "Coder 属性体截断";
                return false;
            }
            c.props.assign(r.data + r.pos, r.data + r.pos + (size_t)propSz);
            r.pos += (size_t)propSz;
        }
        totalIn += c.numInStreams;
        totalOut += c.numOutStreams;
    }
    if (totalOut == 0 || totalIn < totalOut) {
        err = "Folder 流拓扑异常";
        return false;
    }
    const uint32_t numBind = totalOut - 1u;
    f.bindPairs.resize(numBind);
    std::vector<uint8_t> inBound(totalIn, 0);
    for (uint32_t i = 0; i < numBind; ++i) {
        uint64_t inIdx = 0, outIdx = 0;
        if (!r.ReadVarU64(inIdx) || !r.ReadVarU64(outIdx) || inIdx >= totalIn || outIdx >= totalOut) {
            err = "Folder BindPair 越界";
            return false;
        }
        f.bindPairs[i] = { (uint32_t)inIdx, (uint32_t)outIdx };
        inBound[(size_t)inIdx] = 1;
    }
    const uint32_t numPacked = totalIn - numBind;
    f.packedStreams.clear();
    if (numPacked == 1u) {
        for (uint32_t i = 0; i < totalIn; ++i) {
            if (!inBound[i]) { f.packedStreams.push_back(i); break; }
        }
    } else {
        for (uint32_t i = 0; i < numPacked; ++i) {
            uint64_t idx = 0;
            if (!r.ReadVarU64(idx) || idx >= totalIn) { err = "PackedStream 索引越界"; return false; }
            f.packedStreams.push_back((uint32_t)idx);
        }
    }
    return true;
}

static bool ParseUnpackInfo(Reader7z& r, ParsedStreams7z& ps, std::string& err)
{
    uint8_t id = 0;
    if (!r.ReadU8(id) || id != kFolder) { err = "UnpackInfo 缺少 kFolder"; return false; }
    uint64_t numFolders = 0;
    if (!r.ReadVarU64(numFolders) || numFolders > 16384u) { err = "Folder 数量异常"; return false; }
    uint8_t external = 0;
    if (!r.ReadU8(external) || external != 0u) { err = "暂不支持外部流目录表"; return false; }

    ps.folders.resize((size_t)numFolders);
    for (size_t i = 0; i < (size_t)numFolders; ++i) {
        if (!ParseFolder(r, ps.folders[i], ps.encrypted, err)) return false;
    }

    if (!r.ReadU8(id) || id != kCodersUnpackSize) { err = "UnpackInfo 缺少 kCodersUnpackSize"; return false; }
    for (size_t i = 0; i < ps.folders.size(); ++i) {
        uint32_t totalOut = 0;
        for (const auto& c : ps.folders[i].coders) totalOut += c.numOutStreams;
        ps.folders[i].unpackSizes.resize(totalOut);
        for (uint32_t k = 0; k < totalOut; ++k) {
            if (!r.ReadVarU64(ps.folders[i].unpackSizes[k])) { err = "UnpackSize 截断"; return false; }
        }
    }

    for (;;) {
        if (!r.ReadU8(id)) { err = "UnpackInfo 提前结束"; return false; }
        if (id == kEnd) break;
        if (id == kCRC) {
            std::vector<uint8_t> has; std::vector<uint32_t> crcs;
            if (!r.ReadCrcDigests(ps.folders.size(), has, crcs)) { err = "UnpackInfo CRC 截断"; return false; }
            for (size_t i = 0; i < ps.folders.size(); ++i) {
                ps.folders[i].hasCrc = (has[i] != 0);
                ps.folders[i].unpackCrc = crcs[i];
            }
        } else {
            err = "UnpackInfo 含未知属性";
            return false;
        }
    }

    // 把 PackInfo 切片偏移绑定到每个 Folder
    size_t pIdx = 0;
    uint64_t curOff = ps.packPos;
    for (size_t i = 0; i < ps.folders.size(); ++i) {
        Folder7z& f = ps.folders[i];
        f.packOffset = curOff;
        f.packSizes.clear();
        for (size_t k = 0; k < f.packedStreams.size(); ++k) {
            if (pIdx >= ps.packSizes.size()) { err = "PackSizes 数量不足"; return false; }
            const uint64_t sz = ps.packSizes[pIdx++];
            f.packSizes.push_back(sz);
            curOff += sz;
        }
    }
    return true;
}

static uint32_t FindMainOutStream(const Folder7z& f)
{
    uint32_t totalOut = 0;
    for (const auto& c : f.coders) totalOut += c.numOutStreams;
    std::vector<uint8_t> outBound(totalOut, 0);
    for (const auto& bp : f.bindPairs) {
        if (bp.second < totalOut) outBound[bp.second] = 1;
    }
    for (uint32_t i = 0; i < totalOut; ++i) {
        if (!outBound[i]) return i;
    }
    return totalOut > 0 ? totalOut - 1u : 0u;
}

static bool ParseSubStreamsInfo(Reader7z& r, ParsedStreams7z& ps, std::string& err)
{
    std::vector<uint64_t> numSub(ps.folders.size(), 1u);
    uint8_t id = 0;
    for (;;) {
        if (!r.ReadU8(id)) { err = "SubStreamsInfo 提前结束"; return false; }
        if (id == kNumUnpackStream) {
            for (size_t i = 0; i < ps.folders.size(); ++i) {
                if (!r.ReadVarU64(numSub[i]) || numSub[i] > 65536u) {
                    err = "SubStreams 数量异常";
                    return false;
                }
            }
            continue;
        }
        break;
    }

    ps.subSizes.clear();
    ps.subFolderIdx.clear();
    ps.subOffsetInFolder.clear();
    if (id == kSize) {
        for (size_t fi = 0; fi < ps.folders.size(); ++fi) {
            const uint32_t outIdx = FindMainOutStream(ps.folders[fi]);
            const uint64_t fUnpack = ps.folders[fi].unpackSizes[outIdx];
            uint64_t sum = 0;
            for (uint64_t s = 0; s + 1u < numSub[fi]; ++s) {
                uint64_t sz = 0;
                if (!r.ReadVarU64(sz) || sum + sz > fUnpack) { err = "SubStream 大小越界"; return false; }
                ps.subSizes.push_back(sz);
                ps.subFolderIdx.push_back((int)fi);
                ps.subOffsetInFolder.push_back(sum);
                sum += sz;
            }
            if (numSub[fi] > 0) {
                ps.subSizes.push_back(fUnpack - sum);
                ps.subFolderIdx.push_back((int)fi);
                ps.subOffsetInFolder.push_back(sum);
            }
        }
        if (!r.ReadU8(id)) { err = "SubStreamsInfo 缺少结束标志"; return false; }
    } else {
        for (size_t fi = 0; fi < ps.folders.size(); ++fi) {
            const uint32_t outIdx = FindMainOutStream(ps.folders[fi]);
            const uint64_t fUnpack = ps.folders[fi].unpackSizes[outIdx];
            if (numSub[fi] == 1u) {
                ps.subSizes.push_back(fUnpack);
                ps.subFolderIdx.push_back((int)fi);
                ps.subOffsetInFolder.push_back(0);
            } else if (numSub[fi] > 1u) {
                err = "多文件固实块缺少 kSize";
                return false;
            }
        }
    }

    size_t needCrcCount = 0;
    for (size_t fi = 0; fi < ps.folders.size(); ++fi) {
        if (numSub[fi] != 1u || !ps.folders[fi].hasCrc) needCrcCount += (size_t)numSub[fi];
    }
    ps.subHasCrc.assign(ps.subSizes.size(), 0);
    ps.subCrcs.assign(ps.subSizes.size(), 0);

    while (id != kEnd) {
        if (id == kCRC) {
            std::vector<uint8_t> has; std::vector<uint32_t> crcs;
            if (!r.ReadCrcDigests(needCrcCount, has, crcs)) { err = "SubStreams CRC 截断"; return false; }
            size_t di = 0, si = 0;
            for (size_t fi = 0; fi < ps.folders.size(); ++fi) {
                if (numSub[fi] == 1u && ps.folders[fi].hasCrc) {
                    ps.subHasCrc[si] = 1;
                    ps.subCrcs[si] = ps.folders[fi].unpackCrc;
                    si++;
                } else {
                    for (uint64_t k = 0; k < numSub[fi]; ++k) {
                        ps.subHasCrc[si] = has[di];
                        ps.subCrcs[si] = crcs[di];
                        si++; di++;
                    }
                }
            }
        } else {
            err = "SubStreamsInfo 含未知属性";
            return false;
        }
        if (!r.ReadU8(id)) { err = "SubStreamsInfo 提前结束"; return false; }
    }
    return true;
}

static bool ParseStreamsInfo(Reader7z& r, ParsedStreams7z& ps, std::string& err)
{
    bool hasSub = false;
    for (;;) {
        uint8_t id = 0;
        if (!r.ReadU8(id)) { err = "StreamsInfo 提前结束"; return false; }
        if (id == kEnd) break;
        if (id == kPackInfo) {
            if (!ParsePackInfo(r, ps, err)) return false;
        } else if (id == kUnpackInfo) {
            if (!ParseUnpackInfo(r, ps, err)) return false;
        } else if (id == kSubStreamsInfo) {
            if (!ParseSubStreamsInfo(r, ps, err)) return false;
            hasSub = true;
        } else {
            err = "StreamsInfo 含未知段";
            return false;
        }
    }
    if (!hasSub) {
        for (size_t fi = 0; fi < ps.folders.size(); ++fi) {
            const uint32_t outIdx = FindMainOutStream(ps.folders[fi]);
            ps.subSizes.push_back(ps.folders[fi].unpackSizes[outIdx]);
            ps.subFolderIdx.push_back((int)fi);
            ps.subOffsetInFolder.push_back(0);
            ps.subHasCrc.push_back(ps.folders[fi].hasCrc ? 1u : 0u);
            ps.subCrcs.push_back(ps.folders[fi].unpackCrc);
        }
    }
    return true;
}

static bool DecodeSingleCoder(const Coder7z& c, const uint8_t* src, size_t srcLen,
                              uint64_t outSize, std::vector<uint8_t>& out,
                              size_t maxOutBytes, std::string* err)
{
    if (outSize > (uint64_t)maxOutBytes) {
        if (err) *err = "7z 条目解压体积超出安全上限";
        return false;
    }
    static const uint8_t kCopy[1]     = { 0x00 };
    static const uint8_t kLzma[3]     = { 0x03, 0x01, 0x01 };
    static const uint8_t kLzma2[1]    = { 0x21 };
    static const uint8_t kDeflate[3]  = { 0x04, 0x01, 0x08 };
    static const uint8_t kBcjX86[4]   = { 0x03, 0x03, 0x01, 0x03 };
    static const uint8_t kBcjArm[4]   = { 0x03, 0x03, 0x05, 0x01 };
    static const uint8_t kBcjThumb[4] = { 0x03, 0x03, 0x07, 0x01 };
    static const uint8_t kAesId[4]    = { 0x06, 0xF1, 0x07, 0x01 };

    if (IsCoderId(c, kAesId, 4)) {
        if (err) *err = "7z 压缩包已加密（需要密码），暂不支持密码保护压缩包";
        return false;
    }
    if (IsCoderId(c, kCopy, 1)) {
        if (srcLen < (size_t)outSize) { if (err) *err = "7z Copy 流截断"; return false; }
        out.assign(src, src + (size_t)outSize);
        return true;
    }
    if (IsCoderId(c, kLzma, 3)) {
        if (c.props.size() < 5) { if (err) *err = "7z LZMA 属性缺失"; return false; }
        return LzmaDecodeRaw(c.props.data(), src, srcLen, outSize, out, err);
    }
    if (IsCoderId(c, kLzma2, 1)) {
        if (c.props.empty()) { if (err) *err = "7z LZMA2 属性缺失"; return false; }
        return Lzma2DecodeRaw(c.props[0], src, srcLen, outSize, out, err);
    }
    if (IsCoderId(c, kDeflate, 3)) {
        if (!InflateRaw(src, srcLen, out, maxOutBytes, err)) return false;
        if (out.size() > (size_t)outSize) out.resize((size_t)outSize);
        return out.size() == (size_t)outSize;
    }
    if (IsCoderId(c, kBcjX86, 4)) {
        out.assign(src, src + std::min<size_t>(srcLen, (size_t)outSize));
        FilterBcjX86(out.data(), out.size());
        return true;
    }
    if (IsCoderId(c, kBcjArm, 4)) {
        out.assign(src, src + std::min<size_t>(srcLen, (size_t)outSize));
        FilterBcjArm(out.data(), out.size());
        return true;
    }
    if (IsCoderId(c, kBcjThumb, 4)) {
        out.assign(src, src + std::min<size_t>(srcLen, (size_t)outSize));
        FilterBcjArmThumb(out.data(), out.size());
        return true;
    }
    if (err) *err = "7z 使用了暂不支持的压缩算法";
    return false;
}

static bool DecodeFolder(const uint8_t* arcData, size_t arcSize,
                         const Folder7z& f, std::vector<uint8_t>& out,
                         size_t maxOutBytes, std::string* err)
{
    if (f.coders.empty() || f.packedStreams.empty() || f.packSizes.empty()) {
        if (err) *err = "7z Folder 信息为空";
        return false;
    }
    // 7z 打包数据紧跟 32 字节签名头之后
    const uint64_t packAbs = 32ull + f.packOffset;
    if (packAbs > arcSize || f.packSizes[0] > arcSize - packAbs) {
        if (err) *err = "7z 压缩数据区越界";
        return false;
    }

    // 单一线性链（含 1 级 LZMA/LZMA2/Copy/Deflate 或 2 级 BCJ+LZMA/LZMA2）
    // 建立每个 coder 的输入/输出流号表
    std::vector<uint32_t> coderInBase(f.coders.size(), 0);
    std::vector<uint32_t> coderOutBase(f.coders.size(), 0);
    uint32_t ti = 0, to = 0;
    for (size_t i = 0; i < f.coders.size(); ++i) {
        if (f.coders[i].numInStreams != 1u || f.coders[i].numOutStreams != 1u) {
            if (err) *err = "暂不支持 BCJ2 多流复合编码";
            return false;
        }
        coderInBase[i] = ti++;
        coderOutBase[i] = to++;
    }

    // 递归从最终未绑定输出流倒推执行顺序
    const uint32_t mainOut = FindMainOutStream(f);
    std::vector<uint32_t> order;
    uint32_t curOut = mainOut;
    for (size_t guard = 0; guard < f.coders.size(); ++guard) {
        order.push_back(curOut);
        const uint32_t curIn = coderInBase[curOut];
        bool foundPrev = false;
        for (const auto& bp : f.bindPairs) {
            if (bp.first == curIn) {
                curOut = bp.second;
                foundPrev = true;
                break;
            }
        }
        if (!foundPrev) break;
    }
    std::reverse(order.begin(), order.end());

    std::vector<uint8_t> curBuf;
    const uint8_t* srcPtr = arcData + (size_t)packAbs;
    size_t srcLen = (size_t)f.packSizes[0];

    for (size_t step = 0; step < order.size(); ++step) {
        const uint32_t ci = order[step];
        const uint64_t outSz = f.unpackSizes[ci];
        std::vector<uint8_t> nextBuf;
        if (!DecodeSingleCoder(f.coders[ci], srcPtr, srcLen, outSz, nextBuf, maxOutBytes, err)) {
            return false;
        }
        curBuf.swap(nextBuf);
        srcPtr = curBuf.data();
        srcLen = curBuf.size();
    }

    if (f.hasCrc && CalcCrc32(curBuf.data(), curBuf.size()) != f.unpackCrc) {
        if (err) *err = "7z 固实块 CRC32 校验失败";
        return false;
    }
    out.swap(curBuf);
    return true;
}

static void AppendUtf16LeAsUtf8(const uint8_t* bytes, size_t byteLen, std::vector<std::string>& names)
{
    std::string cur;
    for (size_t i = 0; i + 1 < byteLen; i += 2) {
        const uint16_t ch = RdLE16(bytes + i);
        if (ch == 0) {
            names.push_back(cur);
            cur.clear();
            continue;
        }
        if (ch < 0x80u) {
            cur.push_back((char)ch);
        } else if (ch < 0x800u) {
            cur.push_back((char)(0xC0u | (ch >> 6)));
            cur.push_back((char)(0x80u | (ch & 0x3Fu)));
        } else {
            cur.push_back((char)(0xE0u | (ch >> 12)));
            cur.push_back((char)(0x80u | ((ch >> 6) & 0x3Fu)));
            cur.push_back((char)(0x80u | (ch & 0x3Fu)));
        }
    }
}

static bool ParseFilesInfo(Reader7z& r, const ParsedStreams7z& ps, Archive7z& out)
{
    uint64_t numFiles = 0;
    if (!r.ReadVarU64(numFiles) || numFiles > 65536u) {
        out.err = "FilesInfo 文件数异常";
        return false;
    }
    std::vector<std::string> names;
    std::vector<uint8_t> emptyStream((size_t)numFiles, 0);
    std::vector<uint8_t> emptyFile;
    size_t emptyCount = 0;

    for (;;) {
        uint8_t id = 0;
        if (!r.ReadU8(id)) { out.err = "FilesInfo 提前结束"; return false; }
        if (id == kEnd) break;
        uint64_t propSz = 0;
        if (!r.ReadVarU64(propSz) || !r.CanRead((size_t)propSz)) {
            out.err = "FilesInfo 属性体越界";
            return false;
        }
        const size_t nextPos = r.pos + (size_t)propSz;
        if (id == kName) {
            uint8_t ext = 0;
            if (!r.ReadU8(ext) || ext != 0u) { out.err = "不支持外部文件名流"; return false; }
            AppendUtf16LeAsUtf8(r.data + r.pos, nextPos - r.pos, names);
        } else if (id == kEmptyStream) {
            if (!r.ReadBoolVec((size_t)numFiles, emptyStream)) { out.err = "kEmptyStream 截断"; return false; }
            emptyCount = 0;
            for (uint8_t b : emptyStream) if (b) emptyCount++;
        } else if (id == kEmptyFile) {
            if (!r.ReadBoolVec(emptyCount, emptyFile)) { out.err = "kEmptyFile 截断"; return false; }
        }
        r.pos = nextPos;
    }

    out.entries.clear();
    out.entries.reserve((size_t)numFiles);
    size_t nonEmptyIdx = 0;
    size_t emptyIdx = 0;
    for (size_t i = 0; i < (size_t)numFiles; ++i) {
        Entry7z e;
        e.name = (i < names.size()) ? names[i] : ("entry_" + std::to_string(i));
        if (emptyStream[i]) {
            const bool isEmptyFile = (emptyIdx < emptyFile.size() && emptyFile[emptyIdx] != 0);
            emptyIdx++;
            e.isDir = !isEmptyFile;
            e.size = 0;
            e.folderIndex = -1;
        } else {
            if (nonEmptyIdx >= ps.subSizes.size()) {
                out.err = "文件流数量与 SubStreams 不一致";
                return false;
            }
            e.isDir = false;
            e.size = ps.subSizes[nonEmptyIdx];
            e.folderIndex = ps.subFolderIdx[nonEmptyIdx];
            e.offsetInFolder = ps.subOffsetInFolder[nonEmptyIdx];
            e.hasCrc = (nonEmptyIdx < ps.subHasCrc.size() && ps.subHasCrc[nonEmptyIdx] != 0);
            e.crc32 = (nonEmptyIdx < ps.subCrcs.size()) ? ps.subCrcs[nonEmptyIdx] : 0u;
            nonEmptyIdx++;
        }
        out.entries.push_back(std::move(e));
    }
    return true;
}

static bool ParseHeaderBody(Reader7z& r, Archive7z& out)
{
    ParsedStreams7z ps;
    for (;;) {
        uint8_t id = 0;
        if (!r.ReadU8(id)) { out.err = "7z Header 提前结束"; return false; }
        if (id == kEnd) break;
        if (id == kArchiveProperties) {
            for (;;) {
                uint8_t pid = 0;
                if (!r.ReadU8(pid)) { out.err = "ArchiveProperties 截断"; return false; }
                if (pid == kEnd) break;
                uint64_t sz = 0;
                if (!r.ReadVarU64(sz) || !r.Skip(sz)) { out.err = "ArchiveProperties 跳过失败"; return false; }
            }
        } else if (id == kMainStreamsInfo) {
            if (!ParseStreamsInfo(r, ps, out.err)) return false;
            if (ps.encrypted) out.encrypted = true;
        } else if (id == kFilesInfo) {
            if (!ParseFilesInfo(r, ps, out)) return false;
        } else {
            out.err = "7z Header 含未知顶层块";
            return false;
        }
    }
    out.folders = std::move(ps.folders);
    out.ok = true;
    return true;
}

}  // namespace

// ============================================================================
// 公开 API
// ============================================================================
bool LzmaDecodeRaw(const uint8_t* props5, const uint8_t* src, size_t srcLen,
                   uint64_t outSize, std::vector<uint8_t>& out, std::string* err)
{
    if (!props5 || !src) { if (err) *err = "LZMA 空指针"; return false; }
    if (outSize == 0) { out.clear(); return true; }
    if (outSize > 256ull * 1024ull * 1024ull) { if (err) *err = "LZMA 解压体积超限"; return false; }

    LzmaCore core;
    if (!core.SetPropsByte(props5[0])) {
        if (err) *err = "LZMA 属性字节非法";
        return false;
    }
    core.ResetState();
    out.clear();
    out.reserve((size_t)outSize);
    return core.DecodeChunk(src, srcLen, out, 0, (size_t)outSize, err);
}

bool Lzma2DecodeRaw(uint8_t prop1, const uint8_t* src, size_t srcLen,
                    uint64_t outSize, std::vector<uint8_t>& out, std::string* err)
{
    if (!src) { if (err) *err = "LZMA2 空指针"; return false; }
    if (prop1 > 40u) { if (err) *err = "LZMA2 字典属性非法"; return false; }
    if (outSize == 0) { out.clear(); return true; }
    if (outSize > 256ull * 1024ull * 1024ull) { if (err) *err = "LZMA2 解压体积超限"; return false; }

    LzmaCore core;
    bool haveProps = false;
    bool needDictReset = true;
    size_t dictBase = 0;

    out.clear();
    out.reserve((size_t)outSize);

    size_t pos = 0;
    while (pos < srcLen) {
        const uint8_t ctrl = src[pos++];
        if (ctrl == 0x00u) break;

        if (ctrl == 0x01u || ctrl == 0x02u) {
            if (pos + 2 > srcLen) { if (err) *err = "LZMA2 未压缩块头截断"; return false; }
            const size_t chunkSz = (((size_t)src[pos] << 8) | (size_t)src[pos + 1]) + 1u;
            pos += 2;
            if (pos + chunkSz > srcLen) { if (err) *err = "LZMA2 未压缩块体截断"; return false; }
            if (ctrl == 0x01u) {
                dictBase = out.size();
                needDictReset = false;
            }
            if (out.size() + chunkSz > (size_t)outSize) {
                if (err) *err = "LZMA2 解压输出超出声明大小";
                return false;
            }
            out.insert(out.end(), src + pos, src + pos + chunkSz);
            pos += chunkSz;
            continue;
        }

        if ((ctrl & 0x80u) == 0u) {
            if (err) *err = "LZMA2 未知控制字节";
            return false;
        }

        const int mode = (int)((ctrl >> 5) & 3u);
        if (pos + 4 > srcLen) { if (err) *err = "LZMA2 压缩块头截断"; return false; }
        const size_t uncompSz = ((((size_t)(ctrl & 0x1Fu)) << 16)
                               | ((size_t)src[pos] << 8) | (size_t)src[pos + 1]) + 1u;
        const size_t compSz = (((size_t)src[pos + 2] << 8) | (size_t)src[pos + 3]) + 1u;
        pos += 4;

        if (mode >= 2) {
            if (pos >= srcLen) { if (err) *err = "LZMA2 属性字节缺失"; return false; }
            if (!core.SetPropsByte(src[pos++])) { if (err) *err = "LZMA2 内嵌属性非法"; return false; }
            haveProps = true;
        } else if (!haveProps) {
            if (err) *err = "LZMA2 首次压缩块缺少属性";
            return false;
        }

        if (mode == 3) {
            dictBase = out.size();
            needDictReset = false;
        } else if (needDictReset) {
            if (err) *err = "LZMA2 首块未复位字典";
            return false;
        }

        if (mode >= 1) core.ResetState();
        if (pos + compSz > srcLen) { if (err) *err = "LZMA2 压缩块体截断"; return false; }
        if (out.size() + uncompSz > (size_t)outSize) {
            if (err) *err = "LZMA2 输出超出预期大小";
            return false;
        }
        if (!core.DecodeChunk(src + pos, compSz, out, dictBase, out.size() + uncompSz, err)) {
            return false;
        }
        pos += compSz;
    }

    if (out.size() != (size_t)outSize) {
        if (err) *err = "LZMA2 最终输出长度不匹配";
        return false;
    }
    return true;
}

bool Archive7zOpen(const uint8_t* data, size_t size, Archive7z& out)
{
    out = Archive7z{};
    if (!data || size < 32u) {
        out.err = "不是有效的 .7z 文件（长度不足 32 字节）";
        return false;
    }
    if (std::memcmp(data, kSig7z, 6) != 0) {
        out.err = "不是有效的 .7z 文件（签名不匹配）";
        return false;
    }
    const uint32_t startCrc = RdLE32(data + 8);
    if (CalcCrc32(data + 12, 20) != startCrc) {
        out.err = ".7z 起始头 CRC 校验失败";
        return false;
    }
    const uint64_t nextOff  = RdLE64(data + 12);
    const uint64_t nextSize = RdLE64(data + 20);
    const uint32_t nextCrc  = RdLE32(data + 28);

    if (nextSize == 0 || nextSize > 32ull * 1024ull * 1024ull ||
        nextOff > size - 32u || nextSize > size - 32u - nextOff) {
        out.err = ".7z 目录头偏移越界";
        return false;
    }
    const uint8_t* hdrPtr = data + 32u + (size_t)nextOff;
    if (CalcCrc32(hdrPtr, (size_t)nextSize) != nextCrc) {
        out.err = ".7z 目录头 CRC 校验失败";
        return false;
    }

    Reader7z r{ hdrPtr, (size_t)nextSize, 0 };
    uint8_t topId = 0;
    if (!r.ReadU8(topId)) { out.err = ".7z 目录头为空"; return false; }

    if (topId == kHeader) {
        return ParseHeaderBody(r, out);
    }
    if (topId == kEncodedHeader) {
        ParsedStreams7z encPs;
        if (!ParseStreamsInfo(r, encPs, out.err)) return false;
        if (encPs.encrypted) {
            out.encrypted = true;
            out.err = ".7z 目录头已加密（需要密码），暂不支持密码保护压缩包";
            return false;
        }
        if (encPs.folders.empty()) {
            out.err = ".7z 压缩目录头无数据块";
            return false;
        }
        std::vector<uint8_t> realHdr;
        if (!DecodeFolder(data, size, encPs.folders[0], realHdr, 32u * 1024u * 1024u, &out.err)) {
            return false;
        }
        Reader7z r2{ realHdr.data(), realHdr.size(), 0 };
        uint8_t innerId = 0;
        if (!r2.ReadU8(innerId) || innerId != kHeader) {
            out.err = ".7z 解压后目录头标识无效";
            return false;
        }
        return ParseHeaderBody(r2, out);
    }

    out.err = ".7z 目录头类型不支持";
    return false;
}

bool Archive7zExtract(const uint8_t* data, size_t size, const Archive7z& arc,
                      size_t entryIndex, std::vector<uint8_t>& out,
                      size_t maxOutBytes, std::string* err)
{
    out.clear();
    if (!arc.ok || entryIndex >= arc.entries.size()) {
        if (err) *err = ".7z 条目索引无效";
        return false;
    }
    const Entry7z& e = arc.entries[entryIndex];
    if (e.isDir) {
        if (err) *err = ".7z 目标条目为目录";
        return false;
    }
    if (e.size == 0) return true;
    if (e.size > (uint64_t)maxOutBytes) {
        if (err) *err = ".7z 条目体积超出安全上限";
        return false;
    }
    if (e.folderIndex < 0 || (size_t)e.folderIndex >= arc.folders.size()) {
        if (err) *err = ".7z 条目未绑定数据块";
        return false;
    }

    std::vector<uint8_t> folderData;
    if (!DecodeFolder(data, size, arc.folders[(size_t)e.folderIndex], folderData, maxOutBytes, err)) {
        return false;
    }
    if (e.offsetInFolder > folderData.size() || e.size > folderData.size() - e.offsetInFolder) {
        if (err) *err = ".7z 条目切片超出固实块边界";
        return false;
    }
    out.assign(folderData.begin() + (ptrdiff_t)e.offsetInFolder,
               folderData.begin() + (ptrdiff_t)(e.offsetInFolder + e.size));
    if (e.hasCrc && CalcCrc32(out.data(), out.size()) != e.crc32) {
        if (err) *err = ".7z 解压文件 CRC32 校验失败";
        out.clear();
        return false;
    }
    return true;
}

// ============================================================================
// CISO (.cso) 压缩 ISO 光盘镜像解压
// ============================================================================
bool IsCsoBuffer(const uint8_t* data, size_t size)
{
    return data && size >= 24u && data[0] == 'C' && data[1] == 'I' && data[2] == 'S' && data[3] == 'O';
}

bool DecompressCsoBuffer(const uint8_t* data, size_t size,
                         std::vector<uint8_t>& out,
                         size_t maxOutBytes, std::string* err)
{
    out.clear();
    if (!IsCsoBuffer(data, size)) {
        if (err) *err = "不是有效的 .cso (CISO) 压缩镜像";
        return false;
    }
    const uint64_t totalBytes = RdLE64(data + 8);
    const uint32_t blockSize  = RdLE32(data + 16);
    const uint8_t  alignShift = data[21];
    if (blockSize == 0 || (blockSize & (blockSize - 1u)) != 0 || blockSize > 65536u || alignShift > 16u) {
        if (err) *err = ".cso 块参数非法";
        return false;
    }
    if (totalBytes == 0 || totalBytes > (uint64_t)maxOutBytes) {
        if (err) *err = ".cso 展开体积超出安全上限";
        return false;
    }
    const uint64_t numBlocks = (totalBytes + blockSize - 1u) / blockSize;
    const uint64_t idxBytes = (numBlocks + 1u) * 4ull;
    if (24ull + idxBytes > size) {
        if (err) *err = ".cso 块索引表截断";
        return false;
    }

    out.reserve((size_t)totalBytes);
    std::vector<uint8_t> blkOut;
    for (uint64_t i = 0; i < numBlocks; ++i) {
        const uint32_t idx0 = RdLE32(data + 24u + (size_t)i * 4u);
        const uint32_t idx1 = RdLE32(data + 24u + (size_t)(i + 1u) * 4u);
        const bool plain = (idx0 & 0x80000000u) != 0;
        const uint64_t off0 = ((uint64_t)(idx0 & 0x7FFFFFFFu)) << alignShift;
        const uint64_t off1 = ((uint64_t)(idx1 & 0x7FFFFFFFu)) << alignShift;
        if (off0 > size || off1 < off0 || off1 > size) {
            if (err) *err = ".cso 块偏移越界";
            out.clear();
            return false;
        }
        const size_t need = (size_t)std::min<uint64_t>(blockSize, totalBytes - out.size());
        if (plain) {
            if (off0 + need > size) {
                if (err) *err = ".cso 原文块截断";
                out.clear();
                return false;
            }
            out.insert(out.end(), data + (size_t)off0, data + (size_t)off0 + need);
        } else {
            blkOut.clear();
            if (!InflateRaw(data + (size_t)off0, (size_t)(off1 - off0), blkOut, blockSize * 2u, err) ||
                blkOut.size() < need) {
                if (err && err->empty()) *err = ".cso DEFLATE 块解压失败";
                out.clear();
                return false;
            }
            out.insert(out.end(), blkOut.begin(), blkOut.begin() + (ptrdiff_t)need);
        }
    }
    return out.size() == (size_t)totalBytes;
}

uint32_t CalcCrc32Bytes(const uint8_t* data, size_t size)
{
    return CalcCrc32(data, size);
}

// ============================================================================
// R1864: MAME CHD v5 (.chd) 原生压缩光盘容器解析与解压（零第三方库）
//   支持：
//     · 无压缩 CHD v5（compressors[0] == 0）
//     · 压缩 CHD v5 Map（标准 16 符号 Canonical Huffman + RLE + 位流）
//     · 编解码器：zlib / lzma / cdzl (CD 2352 zlib + 96 subcode zlib) /
//                 cdlz (CD 2352 lzma + 96 subcode zlib) / NONE / SELF / MINI
//     · 自动从 2448/2352 原始 CD 扇区提取标准 2048 字节 ISO9660 数据轨
// ============================================================================
namespace {

inline uint16_t RdBE16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}
inline uint32_t RdBE32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
inline uint64_t RdBE48(const uint8_t* p) {
    return ((uint64_t)p[0] << 40) | ((uint64_t)p[1] << 32) | ((uint64_t)p[2] << 24) |
           ((uint64_t)p[3] << 16) | ((uint64_t)p[4] << 8)  | p[5];
}
inline uint64_t RdBE64(const uint8_t* p) {
    return ((uint64_t)RdBE32(p) << 32) | RdBE32(p + 4);
}

constexpr uint32_t kChdCodecNone = 0x00000000u;
constexpr uint32_t kChdCodecZlib = 0x7A6C6962u;   // 'zlib'
constexpr uint32_t kChdCodecLzma = 0x6C7A6D61u;   // 'lzma'
constexpr uint32_t kChdCodecCdzl = 0x63647A6Cu;   // 'cdzl'
constexpr uint32_t kChdCodecCdlz = 0x63646C7Au;   // 'cdlz'

struct ChdBitReader {
    const uint8_t* p = nullptr;
    size_t len = 0;
    size_t bytePos = 0;
    uint64_t buf = 0;
    int bits = 0;

    void Refill() {
        while (bits <= 56 && bytePos < len) {
            buf = (buf << 8) | p[bytePos++];
            bits += 8;
        }
    }
    uint32_t Peek(int n) {
        if (n <= 0) return 0;
        Refill();
        if (bits < n) {
            const uint64_t mask = (bits > 0) ? ((1ull << bits) - 1ull) : 0ull;
            return (uint32_t)((buf & mask) << (n - bits));
        }
        return (uint32_t)((buf >> (bits - n)) & ((1ull << n) - 1ull));
    }
    void Drop(int n) {
        bits -= n;
        if (bits < 0) bits = 0;
    }
    uint32_t Read(int n) {
        if (n <= 0) return 0;
        if (n <= 24) {
            uint32_t v = Peek(n);
            Drop(n);
            return v;
        }
        uint32_t hi = Read(n - 16);
        uint32_t lo = Read(16);
        return (hi << 16) | lo;
    }
};

// MAME CHD v5 压缩 Map 专用 16 符号经典规范 Huffman 表（最大码长 <= 8 bit）
struct ChdMapHuff {
    static constexpr int kSyms = 16;
    static constexpr int kMaxBits = 8;
    uint8_t symLen[kSyms] = {};
    uint8_t lutSym[1 << kMaxBits] = {};
    uint8_t lutLen[1 << kMaxBits] = {};

    bool DecodeTree(ChdBitReader& br) {
        memset(symLen, 0, sizeof(symLen));
        // MAME huffman_decoder::import_tree_rle: 4-bit 码长，1 = RLE 标记（后跟 4-bit 重复值与 4-bit 次数）
        int cur = 0;
        while (cur < kSyms) {
            uint32_t v = br.Read(4);
            if (v != 1u) {
                symLen[cur++] = (uint8_t)v;
            } else {
                uint32_t rv = br.Read(4);
                if (rv == 1u) {
                    symLen[cur++] = 1;
                } else {
                    int cnt = (int)br.Read(4) + 3;
                    for (int i = 0; i < cnt && cur < kSyms; ++i) symLen[cur++] = (uint8_t)rv;
                }
            }
        }
        // 构建规范前缀码查找表
        uint32_t blCount[kMaxBits + 1] = {};
        int activeSyms = 0;
        for (int i = 0; i < kSyms; ++i) {
            if (symLen[i] > kMaxBits) return false;
            if (symLen[i] > 0) { blCount[symLen[i]]++; activeSyms++; }
        }
        if (activeSyms == 0) return false;
        uint32_t nextCode[kMaxBits + 1] = {};
        uint32_t code = 0;
        for (int b = 1; b <= kMaxBits; ++b) {
            code = (code + blCount[b - 1]) << 1;
            nextCode[b] = code;
        }
        memset(lutLen, 0, sizeof(lutLen));
        for (int s = 0; s < kSyms; ++s) {
            int l = symLen[s];
            if (l == 0) continue;
            uint32_t c = nextCode[l]++;
            int fill = 1 << (kMaxBits - l);
            uint32_t base = c << (kMaxBits - l);
            if (base + (uint32_t)fill > (1u << kMaxBits)) return false;
            for (int k = 0; k < fill; ++k) {
                lutSym[base + (uint32_t)k] = (uint8_t)s;
                lutLen[base + (uint32_t)k] = (uint8_t)l;
            }
        }
        return true;
    }

    int DecodeOne(ChdBitReader& br) const {
        uint32_t idx = br.Peek(kMaxBits) & ((1u << kMaxBits) - 1u);
        uint8_t l = lutLen[idx];
        if (l == 0) return -1;
        br.Drop(l);
        return (int)lutSym[idx];
    }
};

struct ChdMapEntry {
    uint8_t  type = 4;      // 0..3=compressor, 4=NONE, 5=SELF, 6=PARENT, 7=MINI
    uint32_t length = 0;
    uint64_t offset = 0;
    uint16_t crc16 = 0;
};

static bool DecodeChdLzmaStream(const uint8_t* src, size_t srcLen, uint32_t outSize,
                                std::vector<uint8_t>& out, std::string* err)
{
    // MAME CHD LZMA 固定属性：lc=3, lp=0, pb=2 -> byte0 = (2*5 + 0)*9 + 3 = 93 (0x5D)
    uint32_t dict = 1u << 12;
    while (dict < outSize && dict < (1u << 23)) dict <<= 1;
    uint8_t props[5] = {
        0x5Du,
        (uint8_t)(dict & 0xFFu),
        (uint8_t)((dict >> 8) & 0xFFu),
        (uint8_t)((dict >> 16) & 0xFFu),
        (uint8_t)((dict >> 24) & 0xFFu)
    };
    return LzmaDecodeRaw(props, src, srcLen, (uint64_t)outSize, out, err);
}

static bool DecodeChdCdHunk(bool useLzmaBase, const uint8_t* src, size_t srcLen,
                            uint32_t hunkBytes, std::vector<uint8_t>& out, std::string* err)
{
    constexpr uint32_t kFrameRaw = 2448u;
    constexpr uint32_t kDataSize = 2352u;
    constexpr uint32_t kSubSize  = 96u;
    if (hunkBytes == 0 || (hunkBytes % kFrameRaw) != 0) {
        if (err) *err = "CHD CD Hunk 大小不是 2448 的整数倍";
        return false;
    }
    const uint32_t frames = hunkBytes / kFrameRaw;
    const size_t complenBytes = (hunkBytes < 65536u) ? 2u : 3u;
    const size_t eccBytes = (frames + 7u) / 8u;
    if (srcLen < eccBytes + complenBytes) {
        if (err) *err = "CHD CD Hunk 头部截断";
        return false;
    }
    const uint8_t* eccMap = src;
    size_t baseCompLen = 0;
    if (complenBytes == 2u) {
        baseCompLen = (size_t)RdBE16(src + eccBytes);
    } else {
        baseCompLen = ((size_t)src[eccBytes] << 16) | ((size_t)src[eccBytes + 1] << 8) | src[eccBytes + 2];
    }
    const size_t hdrLen = eccBytes + complenBytes;
    if (hdrLen + baseCompLen > srcLen) {
        if (err) *err = "CHD CD 主数据流长度越界";
        return false;
    }
    const uint32_t baseOutBytes = frames * kDataSize;
    std::vector<uint8_t> baseData;
    if (useLzmaBase) {
        if (!DecodeChdLzmaStream(src + hdrLen, baseCompLen, baseOutBytes, baseData, err)) return false;
    } else {
        if (!InflateRaw(src + hdrLen, baseCompLen, baseData, baseOutBytes + 4096u, err) ||
            baseData.size() < baseOutBytes) {
            if (err && err->empty()) *err = "CHD cdzl 主扇区 DEFLATE 解压失败";
            return false;
        }
    }

    const size_t subSrcOff = hdrLen + baseCompLen;
    const size_t subSrcLen = srcLen - subSrcOff;
    const uint32_t subOutBytes = frames * kSubSize;
    std::vector<uint8_t> subData;
    if (subSrcLen == 0) {
        subData.assign(subOutBytes, 0);
    } else if (subSrcLen == subOutBytes) {
        subData.assign(src + subSrcOff, src + subSrcOff + subOutBytes);
    } else {
        if (!InflateRaw(src + subSrcOff, subSrcLen, subData, subOutBytes + 1024u, err) ||
            subData.size() < subOutBytes) {
            subData.assign(subOutBytes, 0);   // 子码流容错补零，不影响 2048B 用户数据
        }
    }

    static const uint8_t kSync12[12] = {
        0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00
    };
    out.resize(hunkBytes);
    for (uint32_t f = 0; f < frames; ++f) {
        uint8_t* dst = out.data() + (size_t)f * kFrameRaw;
        memcpy(dst, baseData.data() + (size_t)f * kDataSize, kDataSize);
        if ((eccMap[f >> 3] & (1u << (f & 7))) != 0) {
            memcpy(dst, kSync12, 12);   // 还原被 ECC 剥离的 12 字节同步头
        }
        memcpy(dst + kDataSize, subData.data() + (size_t)f * kSubSize, kSubSize);
    }
    return true;
}

static bool ExtractCdSector2048(const uint8_t* sector, uint32_t unitBytes, uint8_t out2048[2048])
{
    if (unitBytes == 2048u) {
        memcpy(out2048, sector, 2048u);
        return true;
    }
    if (unitBytes == 2352u || unitBytes == 2448u) {
        // 标准同步头 00 FF*10 00：Mode 1 (+16) / Mode 2 XA Form 1 (+24)
        static const uint8_t kSync[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
        if (memcmp(sector, kSync, 12) == 0) {
            const uint8_t mode = sector[15];
            if (mode == 2u) {
                memcpy(out2048, sector + 24u, 2048u);
                return true;
            }
            memcpy(out2048, sector + 16u, 2048u);
            return true;
        }
        memcpy(out2048, sector + 16u, 2048u);
        return true;
    }
    return false;
}

}  // namespace

bool IsChdBuffer(const uint8_t* data, size_t size)
{
    return data && size >= 16u && memcmp(data, "MComprHD", 8) == 0;
}

bool ParseChdV5Header(const uint8_t* data, size_t size, ChdInfo& out, std::string* err)
{
    out = ChdInfo{};
    if (!IsChdBuffer(data, size)) {
        if (err) *err = "不是有效的 .chd 镜像（缺少 MComprHD 魔数）";
        return false;
    }
    const uint32_t hdrLen = RdBE32(data + 8);
    const uint32_t ver    = RdBE32(data + 12);
    if (ver != 5u || hdrLen < 124u || size < 124u) {
        if (err) *err = "仅支持标准 CHD v5 镜像（请使用 chdman v5 打包）";
        return false;
    }
    out.version = ver;
    for (int i = 0; i < 4; ++i) out.compressors[i] = RdBE32(data + 16 + i * 4);
    out.logicalBytes = RdBE64(data + 32);
    out.mapOffset    = RdBE64(data + 40);
    out.metaOffset   = RdBE64(data + 48);
    out.hunkBytes    = RdBE32(data + 56);
    out.unitBytes    = RdBE32(data + 60);
    if (out.hunkBytes == 0 || out.hunkBytes > 4u * 1024u * 1024u || out.logicalBytes == 0) {
        if (err) *err = ".chd Hunk 或逻辑容量字段非法";
        return false;
    }
    const uint64_t hunks64 = (out.logicalBytes + out.hunkBytes - 1ull) / out.hunkBytes;
    if (hunks64 == 0 || hunks64 > 2000000ull) {
        if (err) *err = ".chd Hunk 数量超出合理范围";
        return false;
    }
    out.totalHunks = (uint32_t)hunks64;
    out.compressed = (out.compressors[0] != 0);
    out.isCd = (out.unitBytes == 2448u || out.unitBytes == 2352u || out.unitBytes == 2048u);

    // 扫描元数据链首条 CD 音轨描述（CHTR / CHT2 / CHGD）
    uint64_t moff = out.metaOffset;
    for (int guard = 0; moff != 0 && moff + 16u <= size && guard < 64; ++guard) {
        const uint32_t tag = RdBE32(data + (size_t)moff);
        const uint32_t fl  = RdBE32(data + (size_t)moff + 4);
        const uint32_t mlen = fl & 0x00FFFFFFu;
        const uint64_t next = RdBE64(data + (size_t)moff + 8);
        if ((tag == 0x43485452u || tag == 0x43485432u || tag == 0x43484744u) &&
            moff + 16u + mlen <= size && out.firstTrackMeta.empty()) {
            out.firstTrackMeta.assign((const char*)(data + (size_t)moff + 16u), std::min<uint32_t>(mlen, 256u));
            out.isCd = true;
            break;
        }
        moff = next;
    }
    return true;
}

bool DecompressChdV5Buffer(const uint8_t* data, size_t size,
                           std::vector<uint8_t>& out,
                           bool extractIso2048,
                           size_t maxOutBytes, std::string* err)
{
    out.clear();
    ChdInfo info;
    if (!ParseChdV5Header(data, size, info, err)) return false;

    const bool doStripCd = extractIso2048 && (info.unitBytes == 2448u || info.unitBytes == 2352u);
    const uint64_t estOut = doStripCd
        ? ((info.logicalBytes / info.unitBytes) * 2048ull)
        : info.logicalBytes;
    if (estOut == 0 || estOut > (uint64_t)maxOutBytes) {
        if (err) *err = ".chd 展开体积超出安全上限（192MB）";
        return false;
    }

    std::vector<ChdMapEntry> map(info.totalHunks);
    if (!info.compressed) {
        // 无压缩 CHD v5 Map：每 Hunk 4 字节大端块号
        if (info.mapOffset + (uint64_t)info.totalHunks * 4ull > size) {
            if (err) *err = ".chd 无压缩 Map 表截断";
            return false;
        }
        for (uint32_t i = 0; i < info.totalHunks; ++i) {
            const uint32_t blk = RdBE32(data + (size_t)info.mapOffset + (size_t)i * 4u);
            map[i].type = 4;   // NONE
            map[i].length = (blk == 0) ? 0u : info.hunkBytes;
            map[i].offset = (uint64_t)blk * (uint64_t)info.hunkBytes;
        }
    } else {
        // 压缩 CHD v5 Map：标准 16 字节头 (V5_COMPRESS_MAP_HEADER_SIZE) + 16 符号规范 Huffman 类型流 + 位流参数
        if (info.mapOffset + 16u > size) {
            if (err) *err = ".chd 压缩 Map 头截断";
            return false;
        }
        const uint8_t* mh = data + (size_t)info.mapOffset;
        const uint32_t mapBytes     = RdBE32(mh + 0);
        const uint64_t firstOffs    = RdBE48(mh + 4);
        const uint8_t  lengthBits   = mh[12];
        const uint8_t  hunkBits     = mh[13];
        const uint8_t  parentBits   = mh[14];
        if (mapBytes == 0 || info.mapOffset + 16u + mapBytes > size || lengthBits > 28u || hunkBits > 28u || parentBits > 28u) {
            if (err) *err = ".chd 压缩 Map 参数越界";
            return false;
        }
        ChdBitReader br{ mh + 16u, mapBytes, 0, 0, 0 };
        ChdMapHuff huff;
        if (!huff.DecodeTree(br)) {
            if (err) *err = ".chd 压缩 Map Huffman 树损坏";
            return false;
        }
        // 第一趟：解出每个 Hunk 的压缩类型（严格对齐 MAME/libchdr 枚举：7=RLE_SMALL, 8=RLE_LARGE, 9=SELF_0, 10=SELF_1）
        uint8_t lastComp = 0;
        uint32_t repLeft = 0;
        for (uint32_t i = 0; i < info.totalHunks; ++i) {
            if (repLeft > 0) {
                map[i].type = lastComp;
                repLeft--;
                continue;
            }
            int raw = huff.DecodeOne(br);
            if (raw < 0) {
                if (err) *err = ".chd 压缩 Map 类型流解码失败";
                return false;
            }
            if (raw == 7) {           // COMPRESSION_RLE_SMALL (3..18 次)
                map[i].type = lastComp;
                repLeft = 2u + br.Read(4);
            } else if (raw == 8) {    // COMPRESSION_RLE_LARGE (19..274 次)
                map[i].type = lastComp;
                repLeft = 2u + 16u + br.Read(8);
            } else {
                map[i].type = (uint8_t)raw;
                lastComp = (uint8_t)raw;
            }
        }
        // 第二趟：读取各 Hunk 长度 / 偏移 / CRC16
        uint64_t curOff = firstOffs;
        uint32_t lastSelf = 0;
        for (uint32_t i = 0; i < info.totalHunks; ++i) {
            ChdMapEntry& e = map[i];
            switch (e.type) {
            case 0: case 1: case 2: case 3:   // COMPRESSION_TYPE_0..3
                e.length = br.Read(lengthBits);
                e.offset = curOff;
                e.crc16  = (uint16_t)br.Read(16);
                curOff  += e.length;
                break;
            case 4:                           // COMPRESSION_NONE（未压缩原文）
                e.length = info.hunkBytes;
                e.offset = curOff;
                e.crc16  = (uint16_t)br.Read(16);
                curOff  += e.length;
                break;
            case 5:                           // COMPRESSION_SELF（引用本盘先前 Hunk）
                lastSelf = br.Read(hunkBits);
                e.offset = lastSelf;
                break;
            case 6:                           // COMPRESSION_PARENT（差分盘，不支持无父盘）
            case 11: case 12: case 13:        // COMPRESSION_PARENT_SELF / PARENT_0 / PARENT_1
                if (err) *err = ".chd 为差分镜像（依赖父 CHD 文件），请合并为独立 CHD";
                return false;
            case 9:                           // COMPRESSION_SELF_0
                e.type = 5;
                e.offset = lastSelf;
                break;
            case 10:                          // COMPRESSION_SELF_1
                e.type = 5;
                e.offset = ++lastSelf;
                break;
            default:
                if (err) *err = ".chd 含暂不支持的 Map 条目类型";
                return false;
            }
        }
    }

    // 逐 Hunk 解码并输出
    out.reserve((size_t)estOut);
    std::vector<std::vector<uint8_t>> decodedCache;   // 仅在存在 SELF 引用时缓存
    bool hasSelfRef = false;
    for (const auto& e : map) { if (e.type == 5) { hasSelfRef = true; break; } }
    if (hasSelfRef) decodedCache.resize(info.totalHunks);

    uint64_t logicalLeft = info.logicalBytes;
    std::vector<uint8_t> hunkBuf;
    uint8_t sec2048[2048];

    for (uint32_t hi = 0; hi < info.totalHunks; ++hi) {
        const ChdMapEntry& e = map[hi];
        hunkBuf.clear();
        if (e.type == 4) {
            if (e.length == 0) {
                hunkBuf.assign(info.hunkBytes, 0);
            } else {
                if (e.offset + info.hunkBytes > size) {
                    if (err) *err = ".chd 原文 Hunk 越界";
                    out.clear();
                    return false;
                }
                hunkBuf.assign(data + (size_t)e.offset, data + (size_t)e.offset + info.hunkBytes);
            }
        } else if (e.type == 5) {
            if (e.offset >= hi || decodedCache[(size_t)e.offset].empty()) {
                if (err) *err = ".chd SELF 引用索引非法";
                out.clear();
                return false;
            }
            hunkBuf = decodedCache[(size_t)e.offset];
        } else if (e.type == 7) {
            hunkBuf.resize(info.hunkBytes);
            uint8_t pat[8];
            for (int b = 0; b < 8; ++b) pat[7 - b] = (uint8_t)((e.offset >> (b * 8)) & 0xFFu);
            for (uint32_t k = 0; k < info.hunkBytes; ++k) hunkBuf[k] = pat[k & 7u];
        } else if (e.type <= 3) {
            if (e.offset + e.length > size) {
                if (err) *err = ".chd 压缩 Hunk 偏移越界";
                out.clear();
                return false;
            }
            const uint32_t codec = info.compressors[e.type];
            const uint8_t* sp = data + (size_t)e.offset;
            if (codec == kChdCodecZlib) {
                if (!InflateRaw(sp, e.length, hunkBuf, info.hunkBytes + 4096u, err) ||
                    hunkBuf.size() < info.hunkBytes) {
                    if (err && err->empty()) *err = ".chd zlib Hunk 解压失败";
                    out.clear();
                    return false;
                }
                hunkBuf.resize(info.hunkBytes);
            } else if (codec == kChdCodecLzma) {
                if (!DecodeChdLzmaStream(sp, e.length, info.hunkBytes, hunkBuf, err)) {
                    out.clear();
                    return false;
                }
            } else if (codec == kChdCodecCdzl) {
                if (!DecodeChdCdHunk(false, sp, e.length, info.hunkBytes, hunkBuf, err)) {
                    out.clear();
                    return false;
                }
            } else if (codec == kChdCodecCdlz) {
                if (!DecodeChdCdHunk(true, sp, e.length, info.hunkBytes, hunkBuf, err)) {
                    out.clear();
                    return false;
                }
            } else {
                if (err) *err = ".chd 使用了暂不支持的编解码器（当前支持无压缩/zlib/lzma/cdzl/cdlz）";
                out.clear();
                return false;
            }
        }
        if (hasSelfRef) decodedCache[hi] = hunkBuf;

        const size_t validBytes = (size_t)std::min<uint64_t>(info.hunkBytes, logicalLeft);
        logicalLeft -= validBytes;
        if (doStripCd) {
            for (size_t pos = 0; pos + info.unitBytes <= validBytes; pos += info.unitBytes) {
                if (ExtractCdSector2048(hunkBuf.data() + pos, info.unitBytes, sec2048)) {
                    out.insert(out.end(), sec2048, sec2048 + 2048u);
                }
            }
        } else {
            out.insert(out.end(), hunkBuf.begin(), hunkBuf.begin() + (ptrdiff_t)validBytes);
        }
        if (out.size() > maxOutBytes) {
            if (err) *err = ".chd 解压输出超出安全上限";
            out.clear();
            return false;
        }
    }
    return !out.empty();
}

const char* DetectDiscCoreFromImage(const uint8_t* data, size_t size)
{
    if (!data || size < 16u) return "psx";
    const size_t scanLen = std::min<size_t>(size, 0x12000u);
    auto hasSub = [&](const char* needle) -> bool {
        const size_t nlen = std::strlen(needle);
        if (nlen == 0 || scanLen < nlen) return false;
        for (size_t i = 0; i + nlen <= scanLen; ++i) {
            if (memcmp(data + i, needle, nlen) == 0) return true;
        }
        return false;
    };
    if (hasSub("SEGA SEGASATURN")) return "ss";
    if (hasSub("SEGADISCSYSTEM") || hasSub("SEGABOOT")) return "md";
    if (hasSub("PLAYSTATION") || hasSub("PS-X EXE") || hasSub("SYSTEM.CNF")) return "psx";
    return "psx";
}
