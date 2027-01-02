// ============================================================================
// psp.cpp —— 自研 Sony PlayStation Portable（PSP）核心实现
//
// 包含：
//   1. 多容器加载器：ELF32（ET_EXEC & ET_PSP_PRX 重定位 + .lib.stub NID 链接）、PBP、ISO9660、CSO
//   2. MIPS32r2 Allegrex CPU + COP1 单精度 FPU（含延迟槽与 Allegrex 位域/字节序/极值扩展）
//   3. HLE 系统调用分发（sceDisplay / sceGe_user / sceCtrl / sceAudio / ThreadMan / SysMem / IoFileMgr）
//   4. GE 显示列表光栅引擎（ClearMode / 2D 透传 / 3D MVP 变换 / Gouraud 三角形与精灵）与 480×272 呈像
//   5. 虚拟 Memory Stick 电池存档与稀疏 4 KB 页压缩确定性即时存档
// ============================================================================
#include "psp.h"
#include "archive7z.h"
#include "zipfile.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

constexpr u32 kPspStateMagic = 0x31505350u; // 'PSP1'
constexpr u32 kPspStateVer   = 1u;

// 内部 HLE 系统调用号（由 .lib.stub NID 解析绑定，也可供精简汇编直接调用）
enum PspHleId : u32 {
    HLE_NOP = 1,
    HLE_DISPLAY_SET_MODE = 0x10,
    HLE_DISPLAY_SET_FRAMEBUF,
    HLE_DISPLAY_WAIT_VBLANK_START,
    HLE_DISPLAY_WAIT_VBLANK,
    HLE_DISPLAY_GET_VCOUNT,
    HLE_CTRL_SET_SAMPLING_CYCLE = 0x20,
    HLE_CTRL_SET_SAMPLING_MODE,
    HLE_CTRL_READ_BUFFER_POSITIVE,
    HLE_CTRL_PEEK_BUFFER_POSITIVE,
    HLE_GE_EDRAM_GET_ADDR = 0x30,
    HLE_GE_EDRAM_GET_SIZE,
    HLE_GE_LIST_ENQUEUE,
    HLE_GE_LIST_SYNC,
    HLE_GE_DRAW_SYNC,
    HLE_AUDIO_CH_RESERVE = 0x40,
    HLE_AUDIO_CH_RELEASE,
    HLE_AUDIO_OUTPUT_BLOCKING,
    HLE_AUDIO_OUTPUT_PANNED_BLOCKING,
    HLE_KERNEL_CREATE_THREAD = 0x50,
    HLE_KERNEL_START_THREAD,
    HLE_KERNEL_EXIT_THREAD,
    HLE_KERNEL_DELAY_THREAD,
    HLE_KERNEL_SLEEP_THREAD,
    HLE_KERNEL_EXIT_GAME,
    HLE_KERNEL_GET_SYS_TIME_LOW,
    HLE_KERNEL_ALLOC_PART_MEM = 0x60,
    HLE_KERNEL_GET_BLOCK_HEAD_ADDR,
    HLE_KERNEL_FREE_PART_MEM,
    HLE_KERNEL_DCACHE_WB_ALL,
    HLE_IO_OPEN = 0x70,
    HLE_IO_READ,
    HLE_IO_WRITE,
    HLE_IO_LSEEK,
    HLE_IO_CLOSE,
};

inline u16 Rd16Le(const u8* p) { return (u16)((u16)p[0] | ((u16)p[1] << 8)); }
inline u32 Rd32Le(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
inline float U32ToF(u32 u) { float f = 0.0f; std::memcpy(&f, &u, sizeof(f)); return f; }
inline u32   FToU32(float f) { u32 u = 0; std::memcpy(&u, &f, sizeof(u)); return u; }
inline float GeFloat24(u32 arg) { return U32ToF((arg & 0x00FFFFFFu) << 8); }

inline u16 Rgb888To565(u8 r, u8 g, u8 b)
{
    return (u16)((((u32)r >> 3) << 11) | (((u32)g >> 2) << 5) | ((u32)b >> 3));
}

inline u32 UnpackColor565(u16 c)
{
    const u32 r = ((c & 0x1Fu) * 255u) / 31u;
    const u32 g = (((c >> 5) & 0x3Fu) * 255u) / 63u;
    const u32 b = (((c >> 11) & 0x1Fu) * 255u) / 31u;
    return 0xFF000000u | (b << 16) | (g << 8) | r;
}

inline u32 UnpackColor5551(u16 c)
{
    const u32 r = ((c & 0x1Fu) * 255u) / 31u;
    const u32 g = (((c >> 5) & 0x1Fu) * 255u) / 31u;
    const u32 b = (((c >> 10) & 0x1Fu) * 255u) / 31u;
    const u32 a = (c & 0x8000u) ? 255u : 0u;
    return (a << 24) | (b << 16) | (g << 8) | r;
}

inline u32 UnpackColor4444(u16 c)
{
    const u32 r = (c & 0xFu) * 17u;
    const u32 g = ((c >> 4) & 0xFu) * 17u;
    const u32 b = ((c >> 8) & 0xFu) * 17u;
    const u32 a = ((c >> 12) & 0xFu) * 17u;
    return (a << 24) | (b << 16) | (g << 8) | r;
}

inline u32 BitReverse32(u32 v)
{
    v = ((v >> 1) & 0x55555555u) | ((v & 0x55555555u) << 1);
    v = ((v >> 2) & 0x33333333u) | ((v & 0x33333333u) << 2);
    v = ((v >> 4) & 0x0F0F0F0Fu) | ((v & 0x0F0F0F0Fu) << 4);
    v = ((v >> 8) & 0x00FF00FFu) | ((v & 0x00FF00FFu) << 8);
    return (v >> 16) | (v << 16);
}

inline u32 Clz32(u32 v)
{
    if (v == 0u) return 32u;
    u32 n = 0;
    while ((v & 0x80000000u) == 0u) { v <<= 1; n++; }
    return n;
}

// ISO9660 目录项极简查找（不区分大小写，兼容 ';1' 版本后缀）
bool IsoFindFile(const std::vector<u8>& iso, const char* path, u32& outLba, u32& outSize)
{
    if (iso.size() < 17u * 2048u) return false;
    const u8* pvd = iso.data() + 16u * 2048u;
    if (pvd[0] != 1u || std::memcmp(pvd + 1, "CD001", 5) != 0) return false;

    u32 dirLba  = Rd32Le(pvd + 156 + 2);
    u32 dirSize = Rd32Le(pvd + 156 + 10);

    std::string rem(path);
    while (!rem.empty() && rem[0] == '/') rem.erase(rem.begin());
    while (!rem.empty()) {
        const size_t sl = rem.find('/');
        std::string part = (sl == std::string::npos) ? rem : rem.substr(0, sl);
        const bool wantDir = (sl != std::string::npos);
        rem = (sl == std::string::npos) ? std::string() : rem.substr(sl + 1);
        for (char& c : part) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');

        const u64 dirOff = (u64)dirLba * 2048ull;
        if (dirOff + dirSize > iso.size()) return false;

        bool found = false;
        u32 pos = 0;
        while (pos < dirSize) {
            const u8 recLen = iso[dirOff + pos];
            if (recLen == 0u) {
                const u32 nextSec = ((pos / 2048u) + 1u) * 2048u;
                if (nextSec >= dirSize) break;
                pos = nextSec;
                continue;
            }
            if (pos + recLen > dirSize || recLen < 34u) break;
            const u8* rec = iso.data() + dirOff + pos;
            const u8 nameLen = rec[32];
            if (33u + nameLen <= recLen) {
                std::string name(reinterpret_cast<const char*>(rec + 33), nameLen);
                const size_t semi = name.find(';');
                if (semi != std::string::npos) name.resize(semi);
                for (char& c : name) if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
                const bool isDir = (rec[25] & 0x02u) != 0u;
                if (name == part && isDir == wantDir) {
                    dirLba  = Rd32Le(rec + 2);
                    dirSize = Rd32Le(rec + 10);
                    found = true;
                    break;
                }
            }
            pos += recLen;
        }
        if (!found) return false;
    }
    if ((u64)dirLba * 2048ull + dirSize > iso.size()) return false;
    outLba  = dirLba;
    outSize = dirSize;
    return true;
}

template <typename T>
void PutPod(std::vector<u8>& out, const T& v)
{
    const auto* p = reinterpret_cast<const u8*>(&v);
    out.insert(out.end(), p, p + sizeof(T));
}

template <typename T>
bool GetPod(const std::vector<u8>& in, size_t& off, T& v)
{
    if (off + sizeof(T) > in.size()) return false;
    std::memcpy(&v, in.data() + off, sizeof(T));
    off += sizeof(T);
    return true;
}

void WriteSparsePages(std::vector<u8>& out, const std::vector<u8>& buf)
{
    const u32 numPages = (u32)(buf.size() / 4096u);
    std::vector<u32> active;
    for (u32 p = 0; p < numPages; ++p) {
        const u8* pg = buf.data() + (size_t)p * 4096u;
        bool nz = false;
        for (size_t i = 0; i < 4096u; i += 8u) {
            u64 w = 0;
            std::memcpy(&w, pg + i, sizeof(w));
            if (w != 0ull) { nz = true; break; }
        }
        if (nz) active.push_back(p);
    }
    const u32 cnt = (u32)active.size();
    PutPod(out, cnt);
    for (u32 p : active) {
        PutPod(out, p);
        const u8* pg = buf.data() + (size_t)p * 4096u;
        out.insert(out.end(), pg, pg + 4096u);
    }
}

bool ReadSparsePages(const std::vector<u8>& in, size_t& off, std::vector<u8>& buf)
{
    u32 cnt = 0;
    if (!GetPod(in, off, cnt)) return false;
    const u32 maxPages = (u32)(buf.size() / 4096u);
    if (cnt > maxPages) return false;
    if (off + (size_t)cnt * (4u + 4096u) > in.size()) return false;
    std::fill(buf.begin(), buf.end(), 0u);
    for (u32 i = 0; i < cnt; ++i) {
        u32 p = 0;
        if (!GetPod(in, off, p) || p >= maxPages) return false;
        std::memcpy(buf.data() + (size_t)p * 4096u, in.data() + off, 4096u);
        off += 4096u;
    }
    return true;
}

}  // namespace

// ============================================================================
// 1. 容器探测、解析与 ELF32/PRX 加载器
// ============================================================================
bool PSP::LooksLikePspFile(const std::string& path)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return false;
    u8 hdr[40] = {};
    const size_t n = std::fread(hdr, 1, sizeof(hdr), f);
    if (n >= 4u && hdr[0] == 0x7Fu && hdr[1] == 'E' && hdr[2] == 'L' && hdr[3] == 'F') {
        std::fclose(f);
        return true;
    }
    if (n >= 40u && hdr[0] == 0x00u && hdr[1] == 'P' && hdr[2] == 'B' && hdr[3] == 'P') {
        // PBP: offset[6] = DATA.PSP; PS1 PBP has "PSISOIMG" at offset[7], PSP PBP has "\x7fELF" or "~PSP" at offset[6]
        const u32 dataPspOff = Rd32Le(hdr + 8 + 6 * 4);
        const u32 dataPsarOff = Rd32Le(hdr + 8 + 7 * 4);
        bool isPsp = false;
        if (dataPspOff < dataPsarOff && std::fseek(f, (long)dataPspOff, SEEK_SET) == 0) {
            u8 m[4] = {};
            if (std::fread(m, 1, 4, f) == 4u) {
                isPsp = (m[0] == 0x7Fu && m[1] == 'E' && m[2] == 'L' && m[3] == 'F') ||
                        (m[0] == '~' && m[1] == 'P' && m[2] == 'S' && m[3] == 'P');
            }
        }
        std::fclose(f);
        return isPsp;
    }
    if (n >= 4u && std::memcmp(hdr, "CISO", 4) == 0) {
        std::fclose(f);
        return true; // CSO predominantly PSP UMD; PS1 CSO falls back gracefully
    }
    // ISO9660: check PVD at 0x8000 for "PSP GAME" system identifier or PSP_GAME directory
    if (std::fseek(f, 16L * 2048L, SEEK_SET) == 0) {
        u8 pvd[128] = {};
        if (std::fread(pvd, 1, sizeof(pvd), f) == sizeof(pvd) &&
            pvd[0] == 1u && std::memcmp(pvd + 1, "CD001", 5) == 0) {
            if (std::memcmp(pvd + 8, "PSP GAME", 8) == 0) {
                std::fclose(f);
                return true;
            }
        }
    }
    std::fclose(f);
    return false;
}

void PSP::EnsureMemAllocated()
{
    if (mem.vram.size() != kVramSize) mem.vram.assign(kVramSize, 0u);
    if (mem.ram.size() != kRamSize)   mem.ram.assign(kRamSize, 0u);
    if (mem.msSave.size() != 65536u)  mem.msSave.assign(65536u, 0u);
}

void PSP::ParseParamSfoTitle(const u8* data, size_t size)
{
    if (!data || size < 20u || std::memcmp(data, "\x00PSF", 4) != 0) return;
    const u32 keyTableOff  = Rd32Le(data + 8);
    const u32 dataTableOff = Rd32Le(data + 12);
    const u32 count        = Rd32Le(data + 16);
    if (count > 256u) return;
    for (u32 i = 0; i < count; ++i) {
        const size_t e = 20u + (size_t)i * 16u;
        if (e + 16u > size) break;
        const u16 keyOff  = Rd16Le(data + e + 0);
        const u32 valLen  = Rd32Le(data + e + 4);
        const u32 valOff  = Rd32Le(data + e + 12);
        const size_t kPos = (size_t)keyTableOff + keyOff;
        const size_t vPos = (size_t)dataTableOff + valOff;
        if (kPos + 5u <= size && std::memcmp(data + kPos, "TITLE", 5) == 0 &&
            vPos < size && valLen > 0u) {
            const size_t n = std::min<size_t>(valLen, size - vPos);
            std::string t(reinterpret_cast<const char*>(data + vPos), n);
            while (!t.empty() && t.back() == '\0') t.pop_back();
            gameTitle = t;
            return;
        }
    }
}

int PSP::ResolveNidToSyscall(u32 nid) const
{
    switch (nid) {
        case 0x0E20F177u: return HLE_DISPLAY_SET_MODE;
        case 0x289D82FEu: return HLE_DISPLAY_SET_FRAMEBUF;
        case 0x984C27E7u: return HLE_DISPLAY_WAIT_VBLANK_START;
        case 0x36CDFADEu: return HLE_DISPLAY_WAIT_VBLANK;
        case 0x9C6EAAD7u: return HLE_DISPLAY_GET_VCOUNT;
        case 0x6A2774F3u: return HLE_CTRL_SET_SAMPLING_CYCLE;
        case 0x1F4011E6u: return HLE_CTRL_SET_SAMPLING_MODE;
        case 0x1F803938u: return HLE_CTRL_READ_BUFFER_POSITIVE;
        case 0x3A622550u: return HLE_CTRL_PEEK_BUFFER_POSITIVE;
        case 0xE47E40E4u: return HLE_GE_EDRAM_GET_ADDR;
        case 0x1F6752ADu: return HLE_GE_EDRAM_GET_SIZE;
        case 0xAB49E76Au:
        case 0x1C0D95A6u: return HLE_GE_LIST_ENQUEUE;
        case 0x03444EB4u: return HLE_GE_LIST_SYNC;
        case 0xB287BD61u: return HLE_GE_DRAW_SYNC;
        case 0x5EC81C55u: return HLE_AUDIO_CH_RESERVE;
        case 0x6FC46853u: return HLE_AUDIO_CH_RELEASE;
        case 0x136CAF51u:
        case 0x8C1009B2u: return HLE_AUDIO_OUTPUT_BLOCKING;
        case 0x13F592BCu: return HLE_AUDIO_OUTPUT_PANNED_BLOCKING;
        case 0x446D8DE6u: return HLE_KERNEL_CREATE_THREAD;
        case 0xF475845Du: return HLE_KERNEL_START_THREAD;
        case 0xAA73C935u: return HLE_KERNEL_EXIT_THREAD;
        case 0xCEADEB47u: return HLE_KERNEL_DELAY_THREAD;
        case 0x9ACE131Eu:
        case 0x82826F70u: return HLE_KERNEL_SLEEP_THREAD;
        case 0x05572A5Fu: return HLE_KERNEL_EXIT_GAME;
        case 0x369ED59Du: return HLE_KERNEL_GET_SYS_TIME_LOW;
        case 0x237DBD4Fu: return HLE_KERNEL_ALLOC_PART_MEM;
        case 0x9D9A5BA1u: return HLE_KERNEL_GET_BLOCK_HEAD_ADDR;
        case 0xB6D61D02u: return HLE_KERNEL_FREE_PART_MEM;
        case 0x79D1C3FAu:
        case 0xB435DEC5u: return HLE_KERNEL_DCACHE_WB_ALL;
        case 0x109F50BCu: return HLE_IO_OPEN;
        case 0x6A638D83u: return HLE_IO_READ;
        case 0x42EC03ACu: return HLE_IO_WRITE;
        case 0x27EB27B8u: return HLE_IO_LSEEK;
        case 0x810C4BC3u: return HLE_IO_CLOSE;
        default:          return HLE_NOP;
    }
}

bool PSP::LoadElfIntoRam(const std::vector<u8>& elf, std::string& err)
{
    if (elf.size() < 52u) { err = "PSP: ELF 头不完整"; return false; }
    if (elf[0] != 0x7Fu || elf[1] != 'E' || elf[2] != 'L' || elf[3] != 'F') {
        if (std::memcmp(elf.data(), "~PSP", 4) == 0) {
            err = "PSP: 检测到加密的商业 ~PSP 可执行文件（需提供解密后的 BOOT.BIN / ELF / 自制 PBP）";
        } else {
            err = "PSP: 非法的 ELF 魔数";
        }
        return false;
    }
    const u16 eType    = Rd16Le(elf.data() + 16);
    const u16 eMachine = Rd16Le(elf.data() + 18);
    if (eMachine != 8u) { err = "PSP: ELF 架构非 MIPS (EM_MIPS=8)"; return false; }

    const u32 eEntry   = Rd32Le(elf.data() + 24);
    const u32 ePhoff   = Rd32Le(elf.data() + 28);
    const u32 eShoff   = Rd32Le(elf.data() + 32);
    const u16 ePhent   = Rd16Le(elf.data() + 42);
    const u16 ePhnum   = Rd16Le(elf.data() + 44);
    const u16 eShent   = Rd16Le(elf.data() + 46);
    const u16 eShnum   = Rd16Le(elf.data() + 48);
    const u16 eShstrndx= Rd16Le(elf.data() + 50);

    const bool isPrx   = (eType == 0xFFA0u);
    const u32 relocBase = isPrx ? 0x08804000u : 0u;

    // 1. 装载所有 PT_LOAD 段到 32 MiB User RAM
    bool anyLoaded = false;
    for (u16 i = 0; i < ePhnum; ++i) {
        const size_t ph = (size_t)ePhoff + (size_t)i * ePhent;
        if (ph + 32u > elf.size()) break;
        const u32 pType   = Rd32Le(elf.data() + ph + 0);
        const u32 pOffset = Rd32Le(elf.data() + ph + 4);
        const u32 pVaddr  = Rd32Le(elf.data() + ph + 8);
        const u32 pFilesz = Rd32Le(elf.data() + ph + 16);
        const u32 pMemsz  = Rd32Le(elf.data() + ph + 20);
        if (pType != 1u || pMemsz == 0u) continue;

        const u32 dstAddr = (relocBase + pVaddr) & 0x3FFFFFFFu;
        if (dstAddr < kRamBase || dstAddr >= kRamBase + kRamSize) continue;
        const u32 ramOff = dstAddr - kRamBase;
        const u32 maxAvail = kRamSize - ramOff;
        const u32 copySz = std::min<u32>(pFilesz, maxAvail);
        const u32 zeroSz = std::min<u32>(pMemsz, maxAvail);
        if ((u64)pOffset + copySz > elf.size()) { err = "PSP: ELF PT_LOAD 段越界截断"; return false; }

        if (zeroSz > 0u) std::memset(mem.ram.data() + ramOff, 0, zeroSz);
        if (copySz > 0u) std::memcpy(mem.ram.data() + ramOff, elf.data() + pOffset, copySz);
        anyLoaded = true;
    }
    if (!anyLoaded) { err = "PSP: ELF 不含可加载的 PT_LOAD 段"; return false; }

    // 2. 处理 PRX 重定位段与 .lib.stub NID 导入表自动补丁
    u32 shstrOff = 0, shstrSize = 0;
    if (eShoff > 0u && eShstrndx < eShnum) {
        const size_t ss = (size_t)eShoff + (size_t)eShstrndx * eShent;
        if (ss + 40u <= elf.size()) {
            shstrOff  = Rd32Le(elf.data() + ss + 16);
            shstrSize = Rd32Le(elf.data() + ss + 20);
        }
    }
    for (u16 i = 0; i < eShnum; ++i) {
        const size_t sh = (size_t)eShoff + (size_t)i * eShent;
        if (sh + 40u > elf.size()) break;
        const u32 shName = Rd32Le(elf.data() + sh + 0);
        const u32 shType = Rd32Le(elf.data() + sh + 4);
        const u32 shAddr = Rd32Le(elf.data() + sh + 12);
        const u32 shOff  = Rd32Le(elf.data() + sh + 16);
        const u32 shSize = Rd32Le(elf.data() + sh + 20);

        // PRX 重定位 (SHT_PRXRELOC = 0x700000A0)
        if (isPrx && shType == 0x700000A0u && shOff + shSize <= elf.size()) {
            for (u32 r = 0; r + 8u <= shSize; r += 8u) {
                const u32 rOff  = Rd32Le(elf.data() + shOff + r);
                const u32 rInfo = Rd32Le(elf.data() + shOff + r + 4);
                const u32 rType = rInfo & 0xFFu;
                const u32 targetAddr = relocBase + rOff;
                u32 w = Rd32(targetAddr);
                if (rType == 2u) {        // R_MIPS_32
                    Wr32(targetAddr, w + relocBase);
                } else if (rType == 4u) { // R_MIPS_26
                    const u32 jmp = ((w & 0x03FFFFFFu) + (relocBase >> 2)) & 0x03FFFFFFu;
                    Wr32(targetAddr, (w & 0xFC000000u) | jmp);
                } else if (rType == 6u) { // R_MIPS_LO16
                    const u32 lo = (u32)((s32)(s16)(w & 0xFFFFu) + (s32)relocBase) & 0xFFFFu;
                    Wr32(targetAddr, (w & 0xFFFF0000u) | lo);
                }
            }
        }

        // .lib.stub 自动解析 NID 并把存根槽位打成 JR $ra + SYSCALL <hleId>
        if (shstrOff > 0u && shName < shstrSize && shstrOff + shName < elf.size()) {
            const char* name = reinterpret_cast<const char*>(elf.data() + shstrOff + shName);
            if (std::strncmp(name, ".lib.stub", 9) == 0 && std::strcmp(name, ".lib.stub.btm") != 0) {
                const u32 stubBase = relocBase + shAddr;
                u32 off = 0;
                while (off + 20u <= shSize) {
                    const u32 entryAddr = stubBase + off;
                    const u8  entryLenWords = Rd8(entryAddr + 8);
                    const u16 funcCount     = Rd16(entryAddr + 10);
                    const u32 nidTableAddr  = Rd32(entryAddr + 12);
                    const u32 stubTableAddr = Rd32(entryAddr + 16);
                    const u32 stepBytes     = (entryLenWords >= 5u && entryLenWords <= 16u) ? ((u32)entryLenWords * 4u) : 20u;
                    for (u16 fi = 0; fi < funcCount && fi < 256u; ++fi) {
                        const u32 nid = Rd32(nidTableAddr + (u32)fi * 4u);
                        const u32 hle = (u32)ResolveNidToSyscall(nid);
                        const u32 slot = stubTableAddr + (u32)fi * 8u;
                        Wr32(slot + 0u, 0x03E00008u);                 // JR $ra
                        Wr32(slot + 4u, 0x0000000Cu | (hle << 6));    // SYSCALL hle (延迟槽执行!)
                    }
                    off += stepBytes;
                }
            }
        }
    }

    romMeta.entryPc = (relocBase + eEntry) & 0x3FFFFFFFu;
    return true;
}

bool PSP::ParseContainer(const std::vector<u8>& raw, std::string& err)
{
    if (raw.size() < 52u) { err = "PSP: 文件过小"; return false; }

    // 1. 原始 ELF32
    if (raw[0] == 0x7Fu && raw[1] == 'E' && raw[2] == 'L' && raw[3] == 'F') {
        romMeta.elfData = raw;
        romMeta.isoData.clear();
        return true;
    }

    // 2. Sony PBP (\x00PBP)
    if (raw[0] == 0x00u && raw[1] == 'P' && raw[2] == 'B' && raw[3] == 'P') {
        const u32 sfoOff  = Rd32Le(raw.data() + 8 + 0 * 4);
        const u32 sfoEnd  = Rd32Le(raw.data() + 8 + 1 * 4);
        const u32 pspOff  = Rd32Le(raw.data() + 8 + 6 * 4);
        const u32 pspEnd  = Rd32Le(raw.data() + 8 + 7 * 4);
        if (sfoOff < sfoEnd && sfoEnd <= raw.size()) {
            ParseParamSfoTitle(raw.data() + sfoOff, sfoEnd - sfoOff);
        }
        const u32 end = (pspEnd > pspOff && pspEnd <= raw.size()) ? pspEnd : (u32)raw.size();
        if (pspOff >= end || end - pspOff < 52u) {
            err = "PSP: PBP 中缺少有效的 DATA.PSP 可执行段";
            return false;
        }
        romMeta.elfData.assign(raw.begin() + (ptrdiff_t)pspOff, raw.begin() + (ptrdiff_t)end);
        romMeta.isoData.clear();
        return true;
    }

    // 3. CSO 压缩光盘镜像 -> 解压为 ISO9660
    std::vector<u8> isoBuf;
    const std::vector<u8>* isoPtr = &raw;
    if (std::memcmp(raw.data(), "CISO", 4) == 0) {
        if (!DecompressCsoBuffer(raw.data(), raw.size(), isoBuf, 256u * 1024u * 1024u, &err)) {
            return false;
        }
        isoPtr = &isoBuf;
    }

    // 4. ISO9660 光盘镜像（查找 PSP_GAME/PARAM.SFO 与 BOOT.BIN / EBOOT.BIN）
    if (isoPtr->size() >= 17u * 2048u &&
        (*isoPtr)[16u * 2048u] == 1u &&
        std::memcmp(isoPtr->data() + 16u * 2048u + 1u, "CD001", 5) == 0) {
        u32 lba = 0, sz = 0;
        if (IsoFindFile(*isoPtr, "PSP_GAME/PARAM.SFO", lba, sz) && sz > 0u) {
            ParseParamSfoTitle(isoPtr->data() + (size_t)lba * 2048u, sz);
        }
        bool foundBoot = IsoFindFile(*isoPtr, "PSP_GAME/SYSDIR/BOOT.BIN", lba, sz);
        if (!foundBoot) foundBoot = IsoFindFile(*isoPtr, "PSP_GAME/SYSDIR/EBOOT.BIN", lba, sz);
        if (!foundBoot || sz < 52u) {
            err = "PSP: ISO9660 中未找到 PSP_GAME/SYSDIR/BOOT.BIN 或 EBOOT.BIN";
            return false;
        }
        const size_t start = (size_t)lba * 2048u;
        romMeta.elfData.assign(isoPtr->begin() + (ptrdiff_t)start, isoPtr->begin() + (ptrdiff_t)(start + sz));
        romMeta.isoData = *isoPtr;
        return true;
    }

    err = "PSP: 不支持的镜像格式（支持 .elf / .prx / .pbp / .iso / .cso）";
    return false;
}

bool PSP::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "PSP: 无法打开文件 " + path; return false; }
    std::vector<u8> raw;
    u8 buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        raw.insert(raw.end(), buf, buf + n);
        if (raw.size() > 256u * 1024u * 1024u) {
            std::fclose(f);
            err = "PSP: 镜像体积超过 256 MB 保护上限";
            return false;
        }
    }
    std::fclose(f);

    EnsureMemAllocated();
    gameTitle.clear();
    if (!ParseContainer(raw, err)) return false;

    std::fill(mem.ram.begin(), mem.ram.end(), 0u);
    std::fill(mem.vram.begin(), mem.vram.end(), 0u);
    if (!LoadElfIntoRam(romMeta.elfData, err)) return false;

    romPath = path;
    romMeta.loaded = true;
    Reset();
    return true;
}

void PSP::Reset()
{
    EnsureMemAllocated();
    cpu = Cpu{};
    ge  = GeState{};
    kern = KernelState{};
    std::memset(mem.scratch, 0, sizeof(mem.scratch));
    std::fill(mem.vram.begin(), mem.vram.end(), 0u);
    std::fill(mem.ram.begin(), mem.ram.end(), 0u);
    std::memset(fb, 0, sizeof(fb));
    audio = AudioBuf{};

    displayFbAddr = kVramBase;
    displayStride = 512u;
    displayPixFmt = 0u;
    vcount = 0u;
    frameCount = 0u;
    padButtons = 0u;
    analogX = analogY = 128u;
    heapPtr = 0x09000000u;
    geListsRun = 0u;

    if (romMeta.loaded && !romMeta.elfData.empty()) {
        std::string ignored;
        LoadElfIntoRam(romMeta.elfData, ignored);
        cpu.pc     = romMeta.entryPc;
        cpu.nextPc = romMeta.entryPc + 4u;
        cpu.r[29]  = 0x09FFF000u; // $sp 栈顶（32 MiB User RAM 顶部）
        cpu.r[28]  = romMeta.initGp;
        cpu.r[31]  = 0x08000000u; // 默认返回地址
    } else {
        cpu.halted = true;
    }
}

// ============================================================================
// 2. 32-bit 内存总线（Scratchpad / 2 MiB EDRAM / 32 MiB User RAM）
// ============================================================================
u8 PSP::Rd8(u32 a)
{
    const u32 p = a & 0x3FFFFFFFu;
    if (p >= kRamBase && p < kRamBase + kRamSize) {
        return mem.ram.empty() ? 0u : mem.ram[p - kRamBase];
    }
    if (p >= kVramBase && p < kVramBase + kVramSize * 4u) {
        return mem.vram.empty() ? 0u : mem.vram[(p - kVramBase) & (kVramSize - 1u)];
    }
    if (p >= 0x00010000u && p < 0x00014000u) return mem.scratch[p - 0x00010000u];
    return 0u;
}

void PSP::Wr8(u32 a, u8 v)
{
    const u32 p = a & 0x3FFFFFFFu;
    if (p >= kRamBase && p < kRamBase + kRamSize) {
        if (!mem.ram.empty()) mem.ram[p - kRamBase] = v;
        return;
    }
    if (p >= kVramBase && p < kVramBase + kVramSize * 4u) {
        if (!mem.vram.empty()) mem.vram[(p - kVramBase) & (kVramSize - 1u)] = v;
        return;
    }
    if (p >= 0x00010000u && p < 0x00014000u) { mem.scratch[p - 0x00010000u] = v; return; }
}

u16 PSP::Rd16(u32 a)
{
    const u32 p = (a & ~1u) & 0x3FFFFFFFu;
    if (p >= kRamBase && p + 1u < kRamBase + kRamSize && !mem.ram.empty()) {
        return Rd16Le(mem.ram.data() + (p - kRamBase));
    }
    return (u16)((u16)Rd8(p) | ((u16)Rd8(p + 1u) << 8));
}

u32 PSP::Rd32(u32 a)
{
    const u32 p = (a & ~3u) & 0x3FFFFFFFu;
    if (p >= kRamBase && p + 3u < kRamBase + kRamSize && !mem.ram.empty()) {
        return Rd32Le(mem.ram.data() + (p - kRamBase));
    }
    return (u32)Rd8(p) | ((u32)Rd8(p + 1u) << 8) | ((u32)Rd8(p + 2u) << 16) | ((u32)Rd8(p + 3u) << 24);
}

void PSP::Wr16(u32 a, u16 v)
{
    const u32 p = (a & ~1u) & 0x3FFFFFFFu;
    if (p >= kRamBase && p + 1u < kRamBase + kRamSize && !mem.ram.empty()) {
        const u32 off = p - kRamBase;
        mem.ram[off] = (u8)v; mem.ram[off + 1u] = (u8)(v >> 8);
        return;
    }
    Wr8(p, (u8)v); Wr8(p + 1u, (u8)(v >> 8));
}

void PSP::Wr32(u32 a, u32 v)
{
    const u32 p = (a & ~3u) & 0x3FFFFFFFu;
    if (p >= kRamBase && p + 3u < kRamBase + kRamSize && !mem.ram.empty()) {
        const u32 off = p - kRamBase;
        mem.ram[off] = (u8)v; mem.ram[off + 1u] = (u8)(v >> 8);
        mem.ram[off + 2u] = (u8)(v >> 16); mem.ram[off + 3u] = (u8)(v >> 24);
        return;
    }
    Wr8(p, (u8)v); Wr8(p + 1u, (u8)(v >> 8)); Wr8(p + 2u, (u8)(v >> 16)); Wr8(p + 3u, (u8)(v >> 24));
}

// ============================================================================
// 3. GE 图形引擎显示列表解析与 2D/3D 光栅器
// ============================================================================
void PSP::GePutPixel(int x, int y, u16 z16, u8 r, u8 g, u8 b, u8 a)
{
    if (x < ge.scisX1 || x > ge.scisX2 || y < ge.scisY1 || y > ge.scisY2) return;
    if (x < 0 || x >= kScreenW || y < 0 || y >= kScreenH) return;
    const bool clearOn = (ge.clearMode & 1u) != 0u;
    const u32 stride = ge.fbw ? ge.fbw : 512u;

    if (ge.depthTestEn && !clearOn) {
        const u32 zOff = (ge.zbp + (u32)(y * (int)ge.zbw + x) * 2u) & (kVramSize - 2u);
        const u16 curZ = Rd16Le(mem.vram.data() + zOff);
        if (z16 < curZ) return; // GE 默认 GEQUAL
        mem.vram[zOff] = (u8)z16; mem.vram[zOff + 1u] = (u8)(z16 >> 8);
    } else if (clearOn && (ge.clearMode & 0x400u)) {
        const u32 zOff = (ge.zbp + (u32)(y * (int)ge.zbw + x) * 2u) & (kVramSize - 2u);
        mem.vram[zOff] = (u8)z16; mem.vram[zOff + 1u] = (u8)(z16 >> 8);
    }

    if (ge.psm == 3u) { // RGBA8888
        const u32 off = (ge.fbp + (u32)(y * (int)stride + x) * 4u) & (kVramSize - 4u);
        mem.vram[off + 0] = r; mem.vram[off + 1] = g; mem.vram[off + 2] = b; mem.vram[off + 3] = a;
    } else {
        const u32 off = (ge.fbp + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
        u16 pix = 0;
        if (ge.psm == 0u) { // RGB565 (R=bits0..4, G=5..10, B=11..15)
            pix = (u16)((r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11));
        } else if (ge.psm == 1u) { // RGBA5551
            pix = (u16)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10) | ((a >= 128) ? 0x8000u : 0u));
        } else { // RGBA4444
            pix = (u16)((r >> 4) | ((g >> 4) << 4) | ((b >> 4) << 8) | ((a >> 4) << 12));
        }
        mem.vram[off] = (u8)pix; mem.vram[off + 1u] = (u8)(pix >> 8);
    }
}

void PSP::GeDrawSprite(int x0, int y0, int x1, int y1, u16 z16, u32 color)
{
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    x0 = std::max(x0, std::max(0, ge.scisX1));
    y0 = std::max(y0, std::max(0, ge.scisY1));
    x1 = std::min(x1, std::min(kScreenW, ge.scisX2 + 1));
    y1 = std::min(y1, std::min(kScreenH, ge.scisY2 + 1));
    const u8 r = (u8)(color & 0xFFu);
    const u8 g = (u8)((color >> 8) & 0xFFu);
    const u8 b = (u8)((color >> 16) & 0xFFu);
    const u8 a = (u8)((color >> 24) & 0xFFu);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            GePutPixel(x, y, z16, r, g, b, a);
        }
    }
}

void PSP::GeDrawTriangle(float x0, float y0, float z0, u32 c0,
                         float x1, float y1, float z1, u32 c1,
                         float x2, float y2, float z2, u32 c2)
{
    const float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (std::fabs(area) < 0.001f) return;
    const float invArea = 1.0f / area;

    int minX = std::max(std::max(0, ge.scisX1), (int)std::floor(std::min({ x0, x1, x2 })));
    int maxX = std::min(std::min(kScreenW - 1, ge.scisX2), (int)std::ceil(std::max({ x0, x1, x2 })));
    int minY = std::max(std::max(0, ge.scisY1), (int)std::floor(std::min({ y0, y1, y2 })));
    int maxY = std::min(std::min(kScreenH - 1, ge.scisY2), (int)std::ceil(std::max({ y0, y1, y2 })));

    const float r0 = (float)(c0 & 0xFFu), g0 = (float)((c0 >> 8) & 0xFFu), b0 = (float)((c0 >> 16) & 0xFFu);
    const float r1 = (float)(c1 & 0xFFu), g1 = (float)((c1 >> 8) & 0xFFu), b1 = (float)((c1 >> 16) & 0xFFu);
    const float r2 = (float)(c2 & 0xFFu), g2 = (float)((c2 >> 8) & 0xFFu), b2 = (float)((c2 >> 16) & 0xFFu);

    for (int y = minY; y <= maxY; ++y) {
        const float py = (float)y + 0.5f;
        for (int x = minX; x <= maxX; ++x) {
            const float px = (float)x + 0.5f;
            const float w0 = ((x1 - px) * (y2 - py) - (y1 - py) * (x2 - px)) * invArea;
            const float w1 = ((x2 - px) * (y0 - py) - (y2 - py) * (x0 - px)) * invArea;
            const float w2 = 1.0f - w0 - w1;
            if (w0 < -0.0001f || w1 < -0.0001f || w2 < -0.0001f) continue;
            const int r = std::clamp((int)(r0 * w0 + r1 * w1 + r2 * w2), 0, 255);
            const int g = std::clamp((int)(g0 * w0 + g1 * w1 + g2 * w2), 0, 255);
            const int b = std::clamp((int)(b0 * w0 + b1 * w1 + b2 * w2), 0, 255);
            const int z = std::clamp((int)(z0 * w0 + z1 * w1 + z2 * w2), 0, 65535);
            GePutPixel(x, y, (u16)z, (u8)r, (u8)g, (u8)b, 255u);
        }
    }
}

void PSP::GeDrawPrim(int primType, int count)
{
    if (count <= 0 || count > 4096) return;
    const u32 vt = ge.vtype;
    const int texFmt = (int)(vt & 3u);
    const int colFmt = (int)((vt >> 2) & 7u);
    const int nrmFmt = (int)((vt >> 5) & 3u);
    const int posFmt = (int)((vt >> 7) & 3u);
    const int idxFmt = (int)((vt >> 11) & 3u);
    const bool through = (vt & (1u << 23)) != 0u;
    if (posFmt == 0) return;

    struct Vert { float x, y, z; u32 col; };
    std::vector<Vert> verts;
    verts.reserve((size_t)count);

    auto alignUp = [](u32 v, u32 a) { return (v + a - 1u) & ~(a - 1u); };
    // 计算单个顶点大小（按 Sony GE 对齐规范）
    u32 maxAlign = 1u;
    auto bump = [&](u32 sz) { if (sz > maxAlign) maxAlign = sz; };
    u32 offTex = 0, offCol = 0, offNrm = 0, offPos = 0, stride = 0;
    if (texFmt) { const u32 s = (texFmt == 1) ? 1u : ((texFmt == 2) ? 2u : 4u); bump(s); stride = alignUp(stride, s); offTex = stride; stride += s * 2u; }
    if (colFmt) { const u32 s = (colFmt == 7) ? 4u : 2u; bump(s); stride = alignUp(stride, s); offCol = stride; stride += s; }
    if (nrmFmt) { const u32 s = (nrmFmt == 1) ? 1u : ((nrmFmt == 2) ? 2u : 4u); bump(s); stride = alignUp(stride, s); offNrm = stride; stride += s * 3u; }
    { const u32 s = (posFmt == 1) ? 1u : ((posFmt == 2) ? 2u : 4u); bump(s); stride = alignUp(stride, s); offPos = stride; stride += s * 3u; }
    stride = alignUp(stride, maxAlign);
    (void)offTex; (void)offNrm;

    for (int i = 0; i < count; ++i) {
        u32 idx = (u32)i;
        if (idxFmt == 1) idx = Rd8(ge.iaddr + (u32)i);
        else if (idxFmt == 2) idx = Rd16(ge.iaddr + (u32)i * 2u);
        const u32 va = ge.vaddr + idx * stride;

        u32 col = ge.ambientColor;
        if (colFmt == 4) col = UnpackColor565(Rd16(va + offCol));
        else if (colFmt == 5) col = UnpackColor5551(Rd16(va + offCol));
        else if (colFmt == 6) col = UnpackColor4444(Rd16(va + offCol));
        else if (colFmt == 7) col = Rd32(va + offCol);

        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (posFmt == 1) {
            x = (float)(s8)Rd8(va + offPos); y = (float)(s8)Rd8(va + offPos + 1u); z = (float)(s8)Rd8(va + offPos + 2u);
        } else if (posFmt == 2) {
            x = (float)(s16)Rd16(va + offPos); y = (float)(s16)Rd16(va + offPos + 2u); z = (float)(s16)Rd16(va + offPos + 4u);
        } else {
            x = U32ToF(Rd32(va + offPos)); y = U32ToF(Rd32(va + offPos + 4u)); z = U32ToF(Rd32(va + offPos + 8u));
        }

        if (!through) {
            // 3D 顶点变换：World -> View -> Proj -> Viewport
            const float* W = ge.matWorld;
            const float wx = W[0]*x + W[3]*y + W[6]*z + W[9];
            const float wy = W[1]*x + W[4]*y + W[7]*z + W[10];
            const float wz = W[2]*x + W[5]*y + W[8]*z + W[11];
            const float* V = ge.matView;
            const float vx = V[0]*wx + V[3]*wy + V[6]*wz + V[9];
            const float vy = V[1]*wx + V[4]*wy + V[7]*wz + V[10];
            const float vz = V[2]*wx + V[5]*wy + V[8]*wz + V[11];
            const float* P = ge.matProj;
            const float cx = P[0]*vx + P[4]*vy + P[8]*vz  + P[12];
            const float cy = P[1]*vx + P[5]*vy + P[9]*vz  + P[13];
            const float cz = P[2]*vx + P[6]*vy + P[10]*vz + P[14];
            const float cw = P[3]*vx + P[7]*vy + P[11]*vz + P[15];
            const float invW = (std::fabs(cw) > 1e-6f) ? (1.0f / cw) : 1.0f;
            x = (cx * invW) * ge.vpScaleX + ge.vpOffX;
            y = (cy * invW) * ge.vpScaleY + ge.vpOffY;
            z = (cz * invW) * ge.vpScaleZ + ge.vpOffZ;
        }
        verts.push_back({ x, y, z, col });
    }
    if (idxFmt == 0) ge.vaddr += (u32)count * stride;
    else ge.iaddr += (u32)count * (u32)idxFmt;

    if (primType == 6) { // Sprites (pairs)
        for (size_t i = 0; i + 1 < verts.size(); i += 2) {
            GeDrawSprite((int)verts[i].x, (int)verts[i].y,
                         (int)verts[i + 1].x, (int)verts[i + 1].y,
                         (u16)std::clamp((int)verts[i + 1].z, 0, 65535), verts[i + 1].col);
        }
    } else if (primType == 3) { // Triangles
        for (size_t i = 0; i + 2 < verts.size(); i += 3) {
            GeDrawTriangle(verts[i].x, verts[i].y, verts[i].z, verts[i].col,
                           verts[i+1].x, verts[i+1].y, verts[i+1].z, verts[i+1].col,
                           verts[i+2].x, verts[i+2].y, verts[i+2].z, verts[i+2].col);
        }
    } else if (primType == 4) { // Triangle Strip
        for (size_t i = 0; i + 2 < verts.size(); ++i) {
            GeDrawTriangle(verts[i].x, verts[i].y, verts[i].z, verts[i].col,
                           verts[i+1].x, verts[i+1].y, verts[i+1].z, verts[i+1].col,
                           verts[i+2].x, verts[i+2].y, verts[i+2].z, verts[i+2].col);
        }
    } else if (primType == 5) { // Triangle Fan
        for (size_t i = 1; i + 1 < verts.size(); ++i) {
            GeDrawTriangle(verts[0].x, verts[0].y, verts[0].z, verts[0].col,
                           verts[i].x, verts[i].y, verts[i].z, verts[i].col,
                           verts[i+1].x, verts[i+1].y, verts[i+1].z, verts[i+1].col);
        }
    } else if (primType == 0) { // Points
        for (const auto& v : verts) {
            GePutPixel((int)v.x, (int)v.y, (u16)std::clamp((int)v.z, 0, 65535),
                       (u8)(v.col & 0xFFu), (u8)((v.col >> 8) & 0xFFu), (u8)((v.col >> 16) & 0xFFu), 255u);
        }
    }
}

void PSP::ExecuteGeList(u32 listAddr, u32 stallAddr)
{
    u32 pc = listAddr & 0x3FFFFFFCu;
    u32 callStack[8] = {};
    int sp = 0;
    for (int steps = 0; steps < 8192; ++steps) {
        if (stallAddr != 0u && pc == (stallAddr & 0x3FFFFFFCu)) break;
        const u32 cmd = Rd32(pc);
        pc += 4u;
        const u32 op  = cmd >> 24;
        const u32 arg = cmd & 0x00FFFFFFu;
        switch (op) {
            case 0x00u: break;                                            // NOP
            case 0x01u: ge.vaddr = ge.base | arg; break;                  // VADDR
            case 0x02u: ge.iaddr = ge.base | arg; break;                  // IADDR
            case 0x04u: GeDrawPrim((int)((arg >> 16) & 7u), (int)(arg & 0xFFFFu)); break; // PRIM
            case 0x08u: pc = (ge.base | arg) & 0x3FFFFFFCu; break;        // JUMP
            case 0x0Au: if (sp < 8) callStack[sp++] = pc; pc = (ge.base | arg) & 0x3FFFFFFCu; break; // CALL
            case 0x0Bu: if (sp > 0) pc = callStack[--sp]; else steps = 99999; break;                 // RET
            case 0x0Cu: steps = 99999; break;                             // END
            case 0x0Fu: break;                                            // FINISH
            case 0x10u: ge.base = (arg & 0x000F0000u) << 8; break;        // BASE
            case 0x12u: ge.vtype = arg; break;                            // VTYPE
            case 0x13u: ge.offset = arg << 8; break;                      // OFFSET_ADDR
            case 0x14u: ge.origin = pc - 4u; break;                       // ORIGIN_ADDR
            case 0x22u: ge.depthTestEn = (arg & 1u) != 0u; break;         // ZTE
            case 0x3Au: ge.matWorldIdx = (int)(arg % 12u); break;         // WORLDN
            case 0x3Bu: ge.matWorld[ge.matWorldIdx % 12] = GeFloat24(arg); ge.matWorldIdx = (ge.matWorldIdx + 1) % 12; break;
            case 0x3Cu: ge.matViewIdx = (int)(arg % 12u); break;          // VIEWN
            case 0x3Du: ge.matView[ge.matViewIdx % 12] = GeFloat24(arg); ge.matViewIdx = (ge.matViewIdx + 1) % 12; break;
            case 0x3Eu: ge.matProjIdx = (int)(arg % 16u); break;          // PROJN
            case 0x3Fu: ge.matProj[ge.matProjIdx % 16] = GeFloat24(arg); ge.matProjIdx = (ge.matProjIdx + 1) % 16; break;
            case 0x42u: ge.vpScaleX = GeFloat24(arg); break;
            case 0x43u: ge.vpScaleY = GeFloat24(arg); break;
            case 0x44u: ge.vpScaleZ = GeFloat24(arg); break;
            case 0x45u: ge.vpOffX   = GeFloat24(arg); break;
            case 0x46u: ge.vpOffY   = GeFloat24(arg); break;
            case 0x47u: ge.vpOffZ   = GeFloat24(arg); break;
            case 0x55u: ge.ambientColor = (ge.ambientColor & 0xFF000000u) | arg; break;
            case 0x9Cu: ge.fbp = (ge.fbp & 0xFF000000u) | arg; break;
            case 0x9Du: ge.fbp = (ge.fbp & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.fbw = arg & 0xFFFFu; break;
            case 0x9Eu: ge.zbp = (ge.zbp & 0xFF000000u) | arg; break;
            case 0x9Fu: ge.zbp = (ge.zbp & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.zbw = arg & 0xFFFFu; break;
            case 0xD2u: ge.psm = arg & 3u; break;
            case 0xD3u: ge.clearMode = arg; break;
            case 0xD4u: ge.scisX1 = (int)(arg & 0x3FFu); ge.scisY1 = (int)((arg >> 10) & 0x3FFu); break;
            case 0xD5u: ge.scisX2 = (int)(arg & 0x3FFu); ge.scisY2 = (int)((arg >> 10) & 0x3FFu); break;
            default: break;
        }
    }
    geListsRun++;
}

void PSP::PresentDisplay()
{
    if (mem.vram.size() != kVramSize) return;
    const u32 base   = displayFbAddr & (kVramSize - 1u);
    const u32 stride = displayStride ? displayStride : 512u;
    for (int y = 0; y < kScreenH; ++y) {
        u16* const dst = &fb[y * kScreenW];
        if (displayPixFmt == 3u) { // RGBA8888
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 4u) & (kVramSize - 4u);
                dst[x] = Rgb888To565(mem.vram[off], mem.vram[off + 1u], mem.vram[off + 2u]);
            }
        } else if (displayPixFmt == 0u) { // PSP BGR565 (R=lo5, G=mid6, B=hi5) -> host RGB565 (R=hi5, G=mid6, B=lo5)
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
                const u16 c = Rd16Le(mem.vram.data() + off);
                const u16 r5 = c & 0x1Fu, g6 = (c >> 5) & 0x3Fu, b5 = (c >> 11) & 0x1Fu;
                dst[x] = (u16)((r5 << 11) | (g6 << 5) | b5);
            }
        } else if (displayPixFmt == 1u) { // RGBA5551
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
                const u16 c = Rd16Le(mem.vram.data() + off);
                const u16 r5 = c & 0x1Fu, g5 = (c >> 5) & 0x1Fu, b5 = (c >> 10) & 0x1Fu;
                dst[x] = (u16)((r5 << 11) | ((g5 << 1 | (g5 >> 4)) << 5) | b5);
            }
        } else { // RGBA4444
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
                const u16 c = Rd16Le(mem.vram.data() + off);
                const u8 r = (u8)((c & 0xFu) * 17u), g = (u8)(((c >> 4) & 0xFu) * 17u), b = (u8)(((c >> 8) & 0xFu) * 17u);
                dst[x] = Rgb888To565(r, g, b);
            }
        }
    }
}

// ============================================================================
// 4. HLE 系统调用分发（sceDisplay / sceCtrl / sceGe / sceAudio / Kernel）
// ============================================================================
void PSP::PushStereoSamples(const short* pcm, int pairs, int volL, int volR)
{
    for (int i = 0; i < pairs; ++i) {
        int l = ((int)pcm[i * 2 + 0] * volL) >> 15;
        int r = ((int)pcm[i * 2 + 1] * volR) >> 15;
        if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
        if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
        audio.out[audio.wr * 2 + 0] = (short)l;
        audio.out[audio.wr * 2 + 1] = (short)r;
        audio.wr = (audio.wr + 1) & 16383;
        if (audio.wr == audio.rd) audio.rd = (audio.rd + 1) & 16383;
        audio.total++;
    }
}

void PSP::HandleSyscall(u32 code)
{
    u32 a0 = cpu.r[4], a1 = cpu.r[5], a2 = cpu.r[6], a3 = cpu.r[7];
    u32 ret = 0u;
    switch (code) {
        case HLE_DISPLAY_SET_MODE:
            ret = 0u;
            break;
        case HLE_DISPLAY_SET_FRAMEBUF:
            if (a0 != 0u) displayFbAddr = a0;
            if (a1 != 0u) displayStride = a1;
            displayPixFmt = a2 & 3u;
            ret = 0u;
            break;
        case HLE_DISPLAY_WAIT_VBLANK_START:
        case HLE_DISPLAY_WAIT_VBLANK:
            cpu.vblankWait = true;
            ret = 0u;
            break;
        case HLE_DISPLAY_GET_VCOUNT:
            ret = vcount;
            break;
        case HLE_CTRL_SET_SAMPLING_CYCLE:
        case HLE_CTRL_SET_SAMPLING_MODE:
            ret = 0u;
            break;
        case HLE_CTRL_READ_BUFFER_POSITIVE:
        case HLE_CTRL_PEEK_BUFFER_POSITIVE: {
            const int cnt = (a1 > 0u && a1 <= 64u) ? (int)a1 : 1;
            for (int i = 0; i < cnt; ++i) {
                const u32 p = a0 + (u32)i * 16u;
                Wr32(p + 0u, frameCount * 16667u);
                Wr32(p + 4u, padButtons);
                Wr8(p + 8u, analogX);
                Wr8(p + 9u, analogY);
                for (u32 z = 10u; z < 16u; ++z) Wr8(p + z, 0u);
            }
            ret = (u32)cnt;
            break;
        }
        case HLE_GE_EDRAM_GET_ADDR:
            ret = kVramBase;
            break;
        case HLE_GE_EDRAM_GET_SIZE:
            ret = kVramSize;
            break;
        case HLE_GE_LIST_ENQUEUE:
            ExecuteGeList(a0, a1);
            ret = 1u;
            break;
        case HLE_GE_LIST_SYNC:
        case HLE_GE_DRAW_SYNC:
            ret = 0u;
            break;
        case HLE_AUDIO_CH_RESERVE: {
            int ch = (s32)a0;
            if (ch < 0 || ch >= 8) {
                ch = -1;
                for (int i = 0; i < 8; ++i) if (!kern.audioCh[i].reserved) { ch = i; break; }
            }
            if (ch >= 0 && ch < 8) {
                kern.audioCh[ch].reserved  = true;
                kern.audioCh[ch].sampleCnt = (a1 >= 64u && a1 <= 4096u) ? (int)a1 : 735;
                kern.audioCh[ch].format    = (int)a2;
                ret = (u32)ch;
            } else {
                ret = 0x80260003u;
            }
            break;
        }
        case HLE_AUDIO_CH_RELEASE:
            if (a0 < 8u) kern.audioCh[a0].reserved = false;
            ret = 0u;
            break;
        case HLE_AUDIO_OUTPUT_BLOCKING:
        case HLE_AUDIO_OUTPUT_PANNED_BLOCKING: {
            if (a0 < 8u && kern.audioCh[a0].reserved) {
                const bool panned = (code == HLE_AUDIO_OUTPUT_PANNED_BLOCKING);
                const int volL = (int)(a1 & 0xFFFFu);
                const int volR = panned ? (int)(a2 & 0xFFFFu) : volL;
                const u32 bufAddr = panned ? a3 : a2;
                const int pairs = kern.audioCh[a0].sampleCnt;
                std::vector<short> tmp((size_t)pairs * 2u, 0);
                if (kern.audioCh[a0].format == 0x10) { // Mono
                    for (int i = 0; i < pairs; ++i) {
                        const short s = (short)Rd16(bufAddr + (u32)i * 2u);
                        tmp[(size_t)i * 2u + 0u] = s;
                        tmp[(size_t)i * 2u + 1u] = s;
                    }
                } else { // Stereo
                    for (int i = 0; i < pairs; ++i) {
                        tmp[(size_t)i * 2u + 0u] = (short)Rd16(bufAddr + (u32)i * 4u + 0u);
                        tmp[(size_t)i * 2u + 1u] = (short)Rd16(bufAddr + (u32)i * 4u + 2u);
                    }
                }
                PushStereoSamples(tmp.data(), pairs, volL ? volL : 0x8000, volR ? volR : 0x8000);
                ret = (u32)pairs;
            }
            break;
        }
        case HLE_KERNEL_CREATE_THREAD:
            ret = kern.nextUid++;
            break;
        case HLE_KERNEL_START_THREAD:
            ret = 0u;
            break;
        case HLE_KERNEL_EXIT_THREAD:
        case HLE_KERNEL_SLEEP_THREAD:
        case HLE_KERNEL_EXIT_GAME:
            cpu.halted = true;
            ret = 0u;
            break;
        case HLE_KERNEL_DELAY_THREAD:
            if (a0 >= 8000u) cpu.vblankWait = true;
            ret = 0u;
            break;
        case HLE_KERNEL_GET_SYS_TIME_LOW:
            ret = frameCount * 16667u;
            break;
        case HLE_KERNEL_ALLOC_PART_MEM: {
            const u32 sz = (a3 + 255u) & ~255u;
            if (kern.memBlkCount < 64u && heapPtr + sz < kRamBase + kRamSize - 0x10000u) {
                const u32 id = kern.memBlkCount;
                kern.memBlkBase[id] = heapPtr;
                kern.memBlkSize[id] = sz;
                heapPtr += sz;
                kern.memBlkCount++;
                ret = 0x200u + id;
            } else {
                ret = 0x800200D9u;
            }
            break;
        }
        case HLE_KERNEL_GET_BLOCK_HEAD_ADDR:
            if (a0 >= 0x200u && (a0 - 0x200u) < kern.memBlkCount) ret = kern.memBlkBase[a0 - 0x200u];
            break;
        case HLE_KERNEL_FREE_PART_MEM:
        case HLE_KERNEL_DCACHE_WB_ALL:
            ret = 0u;
            break;
        case HLE_IO_OPEN:
            ret = 1u; // 虚拟内存棒句柄
            break;
        case HLE_IO_READ: {
            const u32 n = std::min<u32>(a2, (u32)mem.msSave.size());
            for (u32 i = 0; i < n; ++i) Wr8(a1 + i, mem.msSave[i]);
            ret = n;
            break;
        }
        case HLE_IO_WRITE: {
            const u32 n = std::min<u32>(a2, (u32)mem.msSave.size());
            for (u32 i = 0; i < n; ++i) mem.msSave[i] = Rd8(a1 + i);
            if (n > 0u) mem.msDirty = true;
            ret = n;
            break;
        }
        case HLE_IO_LSEEK:
        case HLE_IO_CLOSE:
        case HLE_NOP:
        default:
            ret = 0u;
            break;
    }
    cpu.r[2] = ret; // $v0
}

// ============================================================================
// 5. MIPS32r2 Allegrex + COP1 FPU 指令执行器
// ============================================================================
void PSP::StepCpu()
{
    cpu.r[0] = 0u;
    const u32 curPc = cpu.pc;
    const u32 ins   = Rd32(curPc);
    u32 next        = cpu.nextPc;
    u32 afterNext   = next + 4u;

    const u32 op = ins >> 26;
    const u32 rs = (ins >> 21) & 31u;
    const u32 rt = (ins >> 16) & 31u;
    const u32 rd = (ins >> 11) & 31u;
    const u32 sa = (ins >> 6) & 31u;
    const u32 fn = ins & 63u;
    const u16 imm = (u16)(ins & 0xFFFFu);
    const s32 simm = (s32)(s16)imm;

    auto Branch = [&](bool cond, bool likely) {
        if (cond) {
            afterNext = next + ((u32)simm << 2);
        } else if (likely) {
            next += 4u; // 跳过延迟槽
            afterNext = next + 4u;
        }
    };

    switch (op) {
        case 0x00u: { // SPECIAL
            switch (fn) {
                case 0x00u: if (rd) cpu.r[rd] = cpu.r[rt] << sa; break;                            // SLL
                case 0x02u: if (rd) cpu.r[rd] = (rs == 1u) ? ((cpu.r[rt] >> sa) | (cpu.r[rt] << ((32u - sa) & 31u))) : (cpu.r[rt] >> sa); break; // SRL/ROTR
                case 0x03u: if (rd) cpu.r[rd] = (u32)((s32)cpu.r[rt] >> sa); break;                // SRA
                case 0x04u: if (rd) cpu.r[rd] = cpu.r[rt] << (cpu.r[rs] & 31u); break;             // SLLV
                case 0x06u: { const u32 s = cpu.r[rs] & 31u; if (rd) cpu.r[rd] = (sa == 1u) ? ((cpu.r[rt] >> s) | (cpu.r[rt] << ((32u - s) & 31u))) : (cpu.r[rt] >> s); break; }
                case 0x07u: if (rd) cpu.r[rd] = (u32)((s32)cpu.r[rt] >> (cpu.r[rs] & 31u)); break; // SRAV
                case 0x08u: afterNext = cpu.r[rs]; break;                                          // JR
                case 0x09u: { const u32 t = cpu.r[rs]; if (rd) cpu.r[rd] = next + 4u; afterNext = t; break; } // JALR
                case 0x0Au: if (cpu.r[rt] == 0u && rd) cpu.r[rd] = cpu.r[rs]; break;               // MOVZ
                case 0x0Bu: if (cpu.r[rt] != 0u && rd) cpu.r[rd] = cpu.r[rs]; break;               // MOVN
                case 0x0Cu: HandleSyscall((ins >> 6) & 0xFFFFFu); break;                           // SYSCALL
                case 0x0Du: cpu.halted = true; break;                                              // BREAK
                case 0x0Fu: break;                                                                 // SYNC
                case 0x10u: if (rd) cpu.r[rd] = cpu.hi; break;                                     // MFHI
                case 0x11u: cpu.hi = cpu.r[rs]; break;                                             // MTHI
                case 0x12u: if (rd) cpu.r[rd] = cpu.lo; break;                                     // MFLO
                case 0x13u: cpu.lo = cpu.r[rs]; break;                                             // MTLO
                case 0x16u: if (rd) cpu.r[rd] = Clz32(cpu.r[rs]); break;                           // CLZ (Allegrex)
                case 0x17u: if (rd) cpu.r[rd] = Clz32(~cpu.r[rs]); break;                          // CLO (Allegrex)
                case 0x18u: { const s64 m = (s64)(s32)cpu.r[rs] * (s64)(s32)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)((u64)m >> 32); break; }
                case 0x19u: { const u64 m = (u64)cpu.r[rs] * (u64)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; }
                case 0x1Au: if (cpu.r[rt]) { const s32 a = (s32)cpu.r[rs], b = (s32)cpu.r[rt]; if (!(a == (s32)0x80000000u && b == -1)) { cpu.lo = (u32)(a / b); cpu.hi = (u32)(a % b); } } break;
                case 0x1Bu: if (cpu.r[rt]) { cpu.lo = cpu.r[rs] / cpu.r[rt]; cpu.hi = cpu.r[rs] % cpu.r[rt]; } break;
                case 0x1Cu: { const s64 acc = ((s64)cpu.hi << 32) | (u64)cpu.lo; const s64 m = acc + (s64)(s32)cpu.r[rs] * (s64)(s32)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)((u64)m >> 32); break; } // MADD
                case 0x1Du: { const u64 acc = ((u64)cpu.hi << 32) | (u64)cpu.lo; const u64 m = acc + (u64)cpu.r[rs] * (u64)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; } // MADDU
                case 0x20u: case 0x21u: if (rd) cpu.r[rd] = cpu.r[rs] + cpu.r[rt]; break;          // ADD/ADDU
                case 0x22u: case 0x23u: if (rd) cpu.r[rd] = cpu.r[rs] - cpu.r[rt]; break;          // SUB/SUBU
                case 0x24u: if (rd) cpu.r[rd] = cpu.r[rs] & cpu.r[rt]; break;                      // AND
                case 0x25u: if (rd) cpu.r[rd] = cpu.r[rs] | cpu.r[rt]; break;                      // OR
                case 0x26u: if (rd) cpu.r[rd] = cpu.r[rs] ^ cpu.r[rt]; break;                      // XOR
                case 0x27u: if (rd) cpu.r[rd] = ~(cpu.r[rs] | cpu.r[rt]); break;                   // NOR
                case 0x2Au: if (rd) cpu.r[rd] = ((s32)cpu.r[rs] < (s32)cpu.r[rt]) ? 1u : 0u; break;// SLT
                case 0x2Bu: if (rd) cpu.r[rd] = (cpu.r[rs] < cpu.r[rt]) ? 1u : 0u; break;          // SLTU
                case 0x2Cu: if (rd) cpu.r[rd] = (u32)std::max((s32)cpu.r[rs], (s32)cpu.r[rt]); break; // MAX (Allegrex)
                case 0x2Du: if (rd) cpu.r[rd] = (u32)std::min((s32)cpu.r[rs], (s32)cpu.r[rt]); break; // MIN (Allegrex)
                case 0x2Eu: { const s64 acc = ((s64)cpu.hi << 32) | (u64)cpu.lo; const s64 m = acc - (s64)(s32)cpu.r[rs] * (s64)(s32)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)((u64)m >> 32); break; } // MSUB
                case 0x2Fu: { const u64 acc = ((u64)cpu.hi << 32) | (u64)cpu.lo; const u64 m = acc - (u64)cpu.r[rs] * (u64)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; } // MSUBU
                default: break;
            }
            break;
        }
        case 0x01u: { // REGIMM
            const s32 v = (s32)cpu.r[rs];
            switch (rt) {
                case 0x00u: Branch(v < 0, false); break;
                case 0x01u: Branch(v >= 0, false); break;
                case 0x02u: Branch(v < 0, true); break;
                case 0x03u: Branch(v >= 0, true); break;
                case 0x10u: cpu.r[31] = next + 4u; Branch(v < 0, false); break;
                case 0x11u: cpu.r[31] = next + 4u; Branch(v >= 0, false); break;
                default: break;
            }
            break;
        }
        case 0x02u: afterNext = (next & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;             // J
        case 0x03u: cpu.r[31] = next + 4u; afterNext = (next & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break; // JAL
        case 0x04u: Branch(cpu.r[rs] == cpu.r[rt], false); break;                                     // BEQ
        case 0x05u: Branch(cpu.r[rs] != cpu.r[rt], false); break;                                     // BNE
        case 0x06u: Branch((s32)cpu.r[rs] <= 0, false); break;                                        // BLEZ
        case 0x07u: Branch((s32)cpu.r[rs] > 0, false); break;                                         // BGTZ
        case 0x08u: case 0x09u: if (rt) cpu.r[rt] = cpu.r[rs] + (u32)simm; break;                     // ADDI/ADDIU
        case 0x0Au: if (rt) cpu.r[rt] = ((s32)cpu.r[rs] < simm) ? 1u : 0u; break;                     // SLTI
        case 0x0Bu: if (rt) cpu.r[rt] = (cpu.r[rs] < (u32)simm) ? 1u : 0u; break;                     // SLTIU
        case 0x0Cu: if (rt) cpu.r[rt] = cpu.r[rs] & (u32)imm; break;                                  // ANDI
        case 0x0Du: if (rt) cpu.r[rt] = cpu.r[rs] | (u32)imm; break;                                  // ORI
        case 0x0Eu: if (rt) cpu.r[rt] = cpu.r[rs] ^ (u32)imm; break;                                  // XORI
        case 0x0Fu: if (rt) cpu.r[rt] = (u32)imm << 16; break;                                        // LUI

        case 0x11u: { // COP1 单精度 FPU
            const u32 fs = rd, ft = rt, fd = sa;
            if (rs == 0x00u) { if (rt) cpu.r[rt] = FToU32(cpu.f[fs]); }                               // MFC1
            else if (rs == 0x02u) { if (rt) cpu.r[rt] = (fs == 31u) ? cpu.fcr31 : 0u; }               // CFC1
            else if (rs == 0x04u) { cpu.f[fs] = U32ToF(cpu.r[rt]); }                                  // MTC1
            else if (rs == 0x06u) { if (fs == 31u) cpu.fcr31 = cpu.r[rt]; }                           // CTC1
            else if (rs == 0x08u) { // BC1F/T/FL/TL
                const bool cc = (cpu.fcr31 & (1u << 23)) != 0u;
                const bool want = (rt & 1u) != 0u;
                const bool likely = (rt & 2u) != 0u;
                Branch(cc == want, likely);
            } else if (rs == 0x10u) { // Single-precision (.S)
                switch (fn) {
                    case 0x00u: cpu.f[fd] = cpu.f[fs] + cpu.f[ft]; break;
                    case 0x01u: cpu.f[fd] = cpu.f[fs] - cpu.f[ft]; break;
                    case 0x02u: cpu.f[fd] = cpu.f[fs] * cpu.f[ft]; break;
                    case 0x03u: cpu.f[fd] = (cpu.f[ft] != 0.0f) ? (cpu.f[fs] / cpu.f[ft]) : 0.0f; break;
                    case 0x04u: cpu.f[fd] = (cpu.f[fs] >= 0.0f) ? std::sqrt(cpu.f[fs]) : 0.0f; break;
                    case 0x05u: cpu.f[fd] = std::fabs(cpu.f[fs]); break;
                    case 0x06u: cpu.f[fd] = cpu.f[fs]; break;
                    case 0x07u: cpu.f[fd] = -cpu.f[fs]; break;
                    case 0x0Cu: cpu.f[fd] = U32ToF((u32)(s32)std::lrintf(cpu.f[fs])); break;
                    case 0x0Du: cpu.f[fd] = U32ToF((u32)(s32)cpu.f[fs]); break;
                    case 0x0Eu: cpu.f[fd] = U32ToF((u32)(s32)std::ceil(cpu.f[fs])); break;
                    case 0x0Fu: cpu.f[fd] = U32ToF((u32)(s32)std::floor(cpu.f[fs])); break;
                    case 0x24u: cpu.f[fd] = U32ToF((u32)(s32)cpu.f[fs]); break; // CVT.W.S
                    default:
                        if ((fn & 0x30u) == 0x30u) {
                            const float a = cpu.f[fs], b = cpu.f[ft];
                            const bool un = std::isnan(a) || std::isnan(b);
                            bool res = false;
                            if (fn & 1u) res = res || un;
                            if (fn & 2u) res = res || (!un && a == b);
                            if (fn & 4u) res = res || (!un && a < b);
                            if (res) cpu.fcr31 |= (1u << 23); else cpu.fcr31 &= ~(1u << 23);
                        }
                        break;
                }
            } else if (rs == 0x14u && fn == 0x20u) { // CVT.S.W
                cpu.f[fd] = (float)(s32)FToU32(cpu.f[fs]);
            }
            break;
        }

        case 0x14u: Branch(cpu.r[rs] == cpu.r[rt], true); break;                                      // BEQL
        case 0x15u: Branch(cpu.r[rs] != cpu.r[rt], true); break;                                      // BNEL
        case 0x16u: Branch((s32)cpu.r[rs] <= 0, true); break;                                         // BLEZL
        case 0x17u: Branch((s32)cpu.r[rs] > 0, true); break;                                          // BGTZL

        case 0x1Cu: { // SPECIAL2
            if (fn == 0x02u && rd) cpu.r[rd] = (u32)((s32)cpu.r[rs] * (s32)cpu.r[rt]);                // MUL
            else if (fn == 0x20u && rd) cpu.r[rd] = Clz32(cpu.r[rs]);                                 // CLZ
            else if (fn == 0x21u && rd) cpu.r[rd] = Clz32(~cpu.r[rs]);                                // CLO
            break;
        }

        case 0x1Fu: { // SPECIAL3 (Allegrex EXT / INS / BSHFL: WSBH, WSBW, SEB, SEH, BITREV)
            if (fn == 0x00u) { // EXT
                const u32 sz = rd + 1u;
                const u32 mask = (sz == 32u) ? 0xFFFFFFFFu : ((1u << sz) - 1u);
                if (rt) cpu.r[rt] = (cpu.r[rs] >> sa) & mask;
            } else if (fn == 0x04u) { // INS
                if (rd >= sa) {
                    const u32 sz = rd - sa + 1u;
                    const u32 mask = (sz == 32u) ? 0xFFFFFFFFu : ((1u << sz) - 1u);
                    if (rt) cpu.r[rt] = (cpu.r[rt] & ~(mask << sa)) | ((cpu.r[rs] & mask) << sa);
                }
            } else if (fn == 0x20u && rd) { // BSHFL
                const u32 v = cpu.r[rt];
                if (sa == 0x02u) cpu.r[rd] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);     // WSBH
                else if (sa == 0x03u) cpu.r[rd] = ((v >> 24) & 0xFFu) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24); // WSBW
                else if (sa == 0x10u) cpu.r[rd] = (u32)(s32)(s8)(v & 0xFFu);                          // SEB
                else if (sa == 0x14u) cpu.r[rd] = BitReverse32(v);                                    // BITREV
                else if (sa == 0x18u) cpu.r[rd] = (u32)(s32)(s16)(v & 0xFFFFu);                       // SEH
            }
            break;
        }

        case 0x20u: if (rt) cpu.r[rt] = (u32)(s32)(s8)Rd8(cpu.r[rs] + (u32)simm); break;              // LB
        case 0x21u: if (rt) cpu.r[rt] = (u32)(s32)(s16)Rd16(cpu.r[rs] + (u32)simm); break;            // LH
        case 0x22u: { // LWL
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 w = Rd32(a & ~3u);
            const u32 sh = (3u - (a & 3u)) * 8u;
            const u32 mask = (sh == 0u) ? 0u : ((1u << sh) - 1u);
            if (rt) cpu.r[rt] = (cpu.r[rt] & mask) | (w << sh);
            break;
        }
        case 0x23u: if (rt) cpu.r[rt] = Rd32(cpu.r[rs] + (u32)simm); break;                           // LW
        case 0x24u: if (rt) cpu.r[rt] = (u32)Rd8(cpu.r[rs] + (u32)simm); break;                       // LBU
        case 0x25u: if (rt) cpu.r[rt] = (u32)Rd16(cpu.r[rs] + (u32)simm); break;                      // LHU
        case 0x26u: { // LWR
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 w = Rd32(a & ~3u);
            const u32 sh = (a & 3u) * 8u;
            const u32 mask = (sh == 0u) ? 0u : (0xFFFFFFFFu << (32u - sh));
            if (rt) cpu.r[rt] = (cpu.r[rt] & mask) | (w >> sh);
            break;
        }
        case 0x28u: Wr8(cpu.r[rs] + (u32)simm, (u8)cpu.r[rt]); break;                                 // SB
        case 0x29u: Wr16(cpu.r[rs] + (u32)simm, (u16)cpu.r[rt]); break;                               // SH
        case 0x2Au: { // SWL
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 cur = Rd32(a & ~3u);
            const u32 sh = (3u - (a & 3u)) * 8u;
            const u32 keep = (sh == 0u) ? 0u : (0xFFFFFFFFu << (32u - sh));
            Wr32(a & ~3u, (cur & keep) | (cpu.r[rt] >> sh));
            break;
        }
        case 0x2Bu: Wr32(cpu.r[rs] + (u32)simm, cpu.r[rt]); break;                                    // SW
        case 0x2Eu: { // SWR
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 cur = Rd32(a & ~3u);
            const u32 sh = (a & 3u) * 8u;
            const u32 keep = (sh == 0u) ? 0u : ((1u << sh) - 1u);
            Wr32(a & ~3u, (cur & keep) | (cpu.r[rt] << sh));
            break;
        }
        case 0x31u: cpu.f[rt] = U32ToF(Rd32(cpu.r[rs] + (u32)simm)); break;                           // LWC1
        case 0x39u: Wr32(cpu.r[rs] + (u32)simm, FToU32(cpu.f[rt])); break;                            // SWC1
        default: break;
    }

    cpu.pc     = next;
    cpu.nextPc = afterNext;
    cpu.cycles++;
}

// ============================================================================
// 6. 主帧循环（60 Hz，执行至 sceDisplayWaitVblankStart 或周期预算上限）
// ============================================================================
void PSP::RunFrame()
{
    if (!romMeta.loaded) return;
    cpu.vblankWait = false;
    constexpr int kMaxInsnsPerFrame = 250000;
    for (int i = 0; i < kMaxInsnsPerFrame && !cpu.halted && !cpu.vblankWait; ++i) {
        StepCpu();
    }
    PresentDisplay();
    vcount++;
    frameCount++;
}

// ============================================================================
// 7. 稀疏 4 KB 页确定性即时存档与虚拟 Memory Stick 电池存档
// ============================================================================
bool PSP::SerializeState(std::vector<u8>& buf, bool saving)
{
    EnsureMemAllocated();
    if (saving) {
        buf.clear();
        PutPod(buf, kPspStateMagic);
        PutPod(buf, kPspStateVer);
        const u32 elfSz = (u32)romMeta.elfData.size();
        PutPod(buf, elfSz);
        PutPod(buf, cpu);
        PutPod(buf, displayFbAddr);
        PutPod(buf, displayStride);
        PutPod(buf, displayPixFmt);
        PutPod(buf, vcount);
        PutPod(buf, frameCount);
        PutPod(buf, padButtons);
        PutPod(buf, analogX);
        PutPod(buf, analogY);
        PutPod(buf, heapPtr);
        PutPod(buf, geListsRun);
        PutPod(buf, ge);
        PutPod(buf, kern);
        buf.insert(buf.end(), mem.scratch, mem.scratch + sizeof(mem.scratch));
        WriteSparsePages(buf, mem.vram);
        WriteSparsePages(buf, mem.ram);
        const auto* fbBytes = reinterpret_cast<const u8*>(fb);
        buf.insert(buf.end(), fbBytes, fbBytes + sizeof(fb));
        return true;
    }

    size_t off = 0;
    u32 magic = 0, ver = 0, elfSz = 0;
    if (!GetPod(buf, off, magic) || magic != kPspStateMagic) return false;
    if (!GetPod(buf, off, ver) || ver != kPspStateVer) return false;
    if (!GetPod(buf, off, elfSz) || elfSz != (u32)romMeta.elfData.size()) return false;

    const size_t minFixed = off + sizeof(cpu) + sizeof(displayFbAddr) + sizeof(displayStride) +
                            sizeof(displayPixFmt) + sizeof(vcount) + sizeof(frameCount) +
                            sizeof(padButtons) + sizeof(analogX) + sizeof(analogY) +
                            sizeof(heapPtr) + sizeof(geListsRun) + sizeof(ge) + sizeof(kern) +
                            sizeof(mem.scratch) + 8u + sizeof(fb);
    if (buf.size() < minFixed) return false;

    // 事务式还原：先试读到临时对象，全校验通过才提交
    Cpu tmpCpu = cpu;
    u32 tFbAddr = 0, tStride = 0, tPixFmt = 0, tVc = 0, tFc = 0, tPad = 0, tHeap = 0, tGeCnt = 0;
    u8  tAx = 128, tAy = 128;
    GeState tmpGe = ge;
    KernelState tmpKern = kern;
    u8 tmpScratch[0x4000] = {};
    std::vector<u8> tmpVram(kVramSize, 0u);
    std::vector<u8> tmpRam(kRamSize, 0u);

    if (!GetPod(buf, off, tmpCpu) ||
        !GetPod(buf, off, tFbAddr) || !GetPod(buf, off, tStride) || !GetPod(buf, off, tPixFmt) ||
        !GetPod(buf, off, tVc) || !GetPod(buf, off, tFc) || !GetPod(buf, off, tPad) ||
        !GetPod(buf, off, tAx) || !GetPod(buf, off, tAy) || !GetPod(buf, off, tHeap) ||
        !GetPod(buf, off, tGeCnt) || !GetPod(buf, off, tmpGe) || !GetPod(buf, off, tmpKern)) {
        return false;
    }
    if (off + sizeof(tmpScratch) > buf.size()) return false;
    std::memcpy(tmpScratch, buf.data() + off, sizeof(tmpScratch));
    off += sizeof(tmpScratch);

    if (!ReadSparsePages(buf, off, tmpVram)) return false;
    if (!ReadSparsePages(buf, off, tmpRam)) return false;
    if (off + sizeof(fb) != buf.size()) return false;

    cpu = tmpCpu;
    displayFbAddr = tFbAddr; displayStride = tStride; displayPixFmt = tPixFmt;
    vcount = tVc; frameCount = tFc; padButtons = tPad;
    analogX = tAx; analogY = tAy; heapPtr = tHeap; geListsRun = tGeCnt;
    ge = tmpGe; kern = tmpKern;
    std::memcpy(mem.scratch, tmpScratch, sizeof(mem.scratch));
    mem.vram.swap(tmpVram);
    mem.ram.swap(tmpRam);
    std::memcpy(fb, buf.data() + off, sizeof(fb));
    return true;
}

bool PSP::ExportBattery(std::vector<u8>& out) const
{
    out.clear();
    if (!mem.msDirty || mem.msSave.empty()) return false;
    out = mem.msSave;
    return true;
}

bool PSP::ImportBattery(const std::vector<u8>& in)
{
    EnsureMemAllocated();
    if (in.empty()) return false;
    const size_t n = std::min<size_t>(in.size(), mem.msSave.size());
    std::memcpy(mem.msSave.data(), in.data(), n);
    mem.msDirty = false;
    return true;
}
