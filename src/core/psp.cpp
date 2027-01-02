// ============================================================================
// psp.cpp —— 自研 Sony PlayStation Portable（PSP）核心实现
//
// 包含：
//   1. 多容器加载器：ELF32（ET_EXEC & ET_PSP_PRX 重定位 + .lib.stub NID 链接）、PBP、ISO9660、CSO
//   2. MIPS32r2 Allegrex CPU + COP1 单精度 FPU + VFPU 128 向量浮点单元
//   3. HLE 多线程调度（Thread / Sema / EventFlag / Callback）与全模块系统调用
//   4. GE 显示列表光栅引擎（ClearMode / 2D 透传 / 3D MVP / CLUT4·8 + Swizzle 纹理 / Alpha 混合）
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

constexpr u32 kPspStateMagic = 0x32505350u; // 'PSP2' (+VFPU/Tex/Threads)
constexpr u32 kPspStateVer   = 2u;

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
    HLE_GE_LIST_UPDATE_STALL,
    HLE_GE_LIST_SYNC,
    HLE_GE_DRAW_SYNC,
    HLE_AUDIO_CH_RESERVE = 0x40,
    HLE_AUDIO_CH_RELEASE,
    HLE_AUDIO_OUTPUT_BLOCKING,
    HLE_AUDIO_OUTPUT_PANNED_BLOCKING,
    HLE_KERNEL_CREATE_THREAD = 0x50,
    HLE_KERNEL_START_THREAD,
    HLE_KERNEL_EXIT_THREAD,
    HLE_KERNEL_EXIT_DELETE_THREAD,
    HLE_KERNEL_DELAY_THREAD,
    HLE_KERNEL_SLEEP_THREAD,
    HLE_KERNEL_EXIT_GAME,
    HLE_KERNEL_GET_SYS_TIME_LOW,
    HLE_KERNEL_GET_THREAD_ID,
    HLE_KERNEL_DELETE_THREAD,
    HLE_KERNEL_WAIT_THREAD_END,
    HLE_KERNEL_REFER_THREAD_STATUS,
    HLE_KERNEL_CREATE_SEMA,
    HLE_KERNEL_SIGNAL_SEMA,
    HLE_KERNEL_WAIT_SEMA,
    HLE_KERNEL_POLL_SEMA,
    HLE_KERNEL_DELETE_SEMA,
    HLE_KERNEL_CREATE_EVFLAG,
    HLE_KERNEL_SET_EVFLAG,
    HLE_KERNEL_CLEAR_EVFLAG,
    HLE_KERNEL_WAIT_EVFLAG,
    HLE_KERNEL_POLL_EVFLAG,
    HLE_KERNEL_CREATE_CALLBACK,
    HLE_KERNEL_CHECK_CALLBACK,
    HLE_KERNEL_MAX_FREE_MEM_SIZE = 0x6F,
    HLE_KERNEL_ALLOC_PART_MEM = 0x70,
    HLE_KERNEL_GET_BLOCK_HEAD_ADDR,
    HLE_KERNEL_FREE_PART_MEM,
    HLE_KERNEL_DCACHE_WB_ALL,
    HLE_IO_OPEN = 0x80,
    HLE_IO_READ,
    HLE_IO_WRITE,
    HLE_IO_LSEEK,
    HLE_IO_LSEEK32,
    HLE_IO_CLOSE,
    HLE_IO_GETSTAT,
    HLE_RTC_GET_TICK = 0x90,
    HLE_RTC_GET_TICK_RESOLUTION,
    HLE_RTC_GET_LOCAL_CLOCK,
    HLE_POWER_SET_CLOCK,
    HLE_LIBC_GETTIMEOFDAY,
    HLE_LIBC_TIME,
    HLE_LIBC_CLOCK,
    HLE_STDIO_STDIN,
    HLE_STDIO_STDOUT,
    HLE_STDIO_STDERR,
    HLE_CPU_SUSPEND_INTR,
    HLE_MT19937_INIT,
    HLE_MT19937_UINT,
    HLE_UTILITY_SAVEDATA_GET_STATUS,
};

inline u16 Rd16Le(const u8* p) { return (u16)((u16)p[0] | ((u16)p[1] << 8)); }
inline u32 Rd32Le(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
inline float U32ToF(u32 u) { float f = 0.0f; std::memcpy(&f, &u, sizeof(f)); return f; }
inline u32   FToU32(float f) { u32 u = 0; std::memcpy(&u, &f, sizeof(u)); return u; }
inline float GeFloat24(u32 arg) { return U32ToF((arg & 0x00FFFFFFu) << 8); }

inline float HalfToFloat(u16 h)
{
    const u32 s = (u32)(h >> 15) << 31;
    const u32 e = (h >> 10) & 0x1Fu;
    const u32 m = h & 0x3FFu;
    if (e == 0u) return (m == 0u) ? U32ToF(s) : U32ToF(s | ((127u - 14u) << 23) | (m << 13));
    if (e == 31u) return U32ToF(s | 0x7F800000u | (m << 13));
    return U32ToF(s | ((e + 112u) << 23) | (m << 13));
}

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

inline int VfpuVecSize(u32 ins)
{
    return 1 + (((ins >> 7) & 1u) ? 1 : 0) + (((ins >> 15) & 1u) ? 2 : 0);
}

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
        return true;
    }
    if (std::fseek(f, 16L * 2048L, SEEK_SET) == 0) {
        u8 pvd[128] = {};
        if (std::fread(pvd, 1, sizeof(pvd), f) == sizeof(pvd) &&
            pvd[0] == 1u && std::memcmp(pvd + 1, "CD001", 5) == 0 &&
            std::memcmp(pvd + 8, "PSP GAME", 8) == 0) {
            std::fclose(f);
            return true;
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
        case 0xE0D68148u: return HLE_GE_LIST_UPDATE_STALL;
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
        case 0x809CE29Bu: return HLE_KERNEL_EXIT_DELETE_THREAD;
        case 0xCEADEB47u:
        case 0x68DA9E36u: return HLE_KERNEL_DELAY_THREAD;
        case 0x9ACE131Eu:
        case 0x82826F70u: return HLE_KERNEL_SLEEP_THREAD;
        case 0x05572A5Fu: return HLE_KERNEL_EXIT_GAME;
        case 0x369ED59Du: return HLE_KERNEL_GET_SYS_TIME_LOW;
        case 0x293B45B8u: return HLE_KERNEL_GET_THREAD_ID;
        case 0x9FA03CD3u: return HLE_KERNEL_DELETE_THREAD;
        case 0x278C0DF5u:
        case 0x840E8133u: return HLE_KERNEL_WAIT_THREAD_END;
        case 0x17C1684Eu: return HLE_KERNEL_REFER_THREAD_STATUS;
        case 0xD6DA4BA1u: return HLE_KERNEL_CREATE_SEMA;
        case 0x3F53E640u: return HLE_KERNEL_SIGNAL_SEMA;
        case 0x4E3A1105u:
        case 0x6D212BACu: return HLE_KERNEL_WAIT_SEMA;
        case 0x58B1F937u: return HLE_KERNEL_POLL_SEMA;
        case 0x28B6489Cu: return HLE_KERNEL_DELETE_SEMA;
        case 0x55C20A00u: return HLE_KERNEL_CREATE_EVFLAG;
        case 0x1FB15A32u: return HLE_KERNEL_SET_EVFLAG;
        case 0x812346E4u: return HLE_KERNEL_CLEAR_EVFLAG;
        case 0x402FCF22u:
        case 0x328C546Au: return HLE_KERNEL_WAIT_EVFLAG;
        case 0x30FD48F0u: return HLE_KERNEL_POLL_EVFLAG;
        case 0xE81CAF8Fu: return HLE_KERNEL_CREATE_CALLBACK;
        case 0x349D6D6Cu:
        case 0xBA4051D6u: return HLE_KERNEL_CHECK_CALLBACK;
        case 0xA291F107u:
        case 0xF919F628u: return HLE_KERNEL_MAX_FREE_MEM_SIZE;
        case 0x237DBD4Fu: return HLE_KERNEL_ALLOC_PART_MEM;
        case 0x9D9A5BA1u: return HLE_KERNEL_GET_BLOCK_HEAD_ADDR;
        case 0xB6D61D02u: return HLE_KERNEL_FREE_PART_MEM;
        case 0x79D1C3FAu:
        case 0xB435DEC5u: return HLE_KERNEL_DCACHE_WB_ALL;
        case 0x109F50BCu: return HLE_IO_OPEN;
        case 0x6A638D83u: return HLE_IO_READ;
        case 0x42EC03ACu: return HLE_IO_WRITE;
        case 0x27EB27B8u: return HLE_IO_LSEEK;
        case 0x68963324u: return HLE_IO_LSEEK32;
        case 0x810C4BC3u: return HLE_IO_CLOSE;
        case 0xACE946E8u: return HLE_IO_GETSTAT;
        case 0x3F7AD767u: return HLE_RTC_GET_TICK;
        case 0xC41C2853u: return HLE_RTC_GET_TICK_RESOLUTION;
        case 0xE7C27D1Bu: return HLE_RTC_GET_LOCAL_CLOCK;
        case 0x737486F2u: return HLE_POWER_SET_CLOCK;
        case 0x71EC4271u: return HLE_LIBC_GETTIMEOFDAY;
        case 0x27CC57F0u: return HLE_LIBC_TIME;
        case 0x91E4F6A7u: return HLE_LIBC_CLOCK;
        case 0x172D316Eu: return HLE_STDIO_STDIN;
        case 0xA6BAB2E9u: return HLE_STDIO_STDOUT;
        case 0xF78BA90Au: return HLE_STDIO_STDERR;
        case 0x092968F4u: return HLE_CPU_SUSPEND_INTR;
        case 0x06FB8A63u: return HLE_MT19937_INIT;
        case 0xE860E75Eu: return HLE_MT19937_UINT;
        case 0x8874DBE0u: return HLE_UTILITY_SAVEDATA_GET_STATUS;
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

    bool anyLoaded = false;
    u32  maxEnd = 0x09000000u;
    romMeta.initGp = 0u;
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
        const u32 segEnd = (dstAddr + zeroSz + 0xFFFFu) & ~0xFFFFu;
        if (segEnd > maxEnd && segEnd < kRamBase + kRamSize - 0x00200000u) maxEnd = segEnd;
        anyLoaded = true;
    }
    if (!anyLoaded) { err = "PSP: ELF 不含可加载的 PT_LOAD 段"; return false; }
    romMeta.elfEndAddr = maxEnd;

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

        if (isPrx && shType == 0x700000A0u && shOff + shSize <= elf.size()) {
            for (u32 r = 0; r + 8u <= shSize; r += 8u) {
                const u32 rOff  = Rd32Le(elf.data() + shOff + r);
                const u32 rInfo = Rd32Le(elf.data() + shOff + r + 4);
                const u32 rType = rInfo & 0xFFu;
                const u32 targetAddr = relocBase + rOff;
                u32 w = Rd32(targetAddr);
                if (rType == 2u) {
                    Wr32(targetAddr, w + relocBase);
                } else if (rType == 4u) {
                    const u32 jmp = ((w & 0x03FFFFFFu) + (relocBase >> 2)) & 0x03FFFFFFu;
                    Wr32(targetAddr, (w & 0xFC000000u) | jmp);
                } else if (rType == 6u) {
                    const u32 lo = (u32)((s32)(s16)(w & 0xFFFFu) + (s32)relocBase) & 0xFFFFu;
                    Wr32(targetAddr, (w & 0xFFFF0000u) | lo);
                }
            }
        }

        if (shstrOff > 0u && shName < shstrSize && shstrOff + shName < elf.size()) {
            const char* name = reinterpret_cast<const char*>(elf.data() + shstrOff + shName);
            if (std::strcmp(name, ".rodata.sceModuleInfo") == 0 && shOff + 40u <= elf.size()) {
                const u32 gpVal = Rd32Le(elf.data() + shOff + 32u);
                if (gpVal != 0u) romMeta.initGp = (relocBase + gpVal) & 0x3FFFFFFFu;
            }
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
                        Wr32(slot + 4u, 0x0000000Cu | (hle << 6));    // SYSCALL hle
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

    if (raw[0] == 0x7Fu && raw[1] == 'E' && raw[2] == 'L' && raw[3] == 'F') {
        romMeta.elfData = raw;
        romMeta.isoData.clear();
        return true;
    }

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

    std::vector<u8> isoBuf;
    const std::vector<u8>* isoPtr = &raw;
    if (std::memcmp(raw.data(), "CISO", 4) == 0) {
        if (!DecompressCsoBuffer(raw.data(), raw.size(), isoBuf, 256u * 1024u * 1024u, &err)) {
            return false;
        }
        isoPtr = &isoBuf;
    }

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
    for (int i = 0; i < 8; ++i) romMeta.hostFd[i] = HostFile{};

    if (romMeta.loaded && !romMeta.elfData.empty()) {
        std::string ignored;
        LoadElfIntoRam(romMeta.elfData, ignored);
        heapPtr    = std::max<u32>(0x09000000u, romMeta.elfEndAddr);
        cpu.pc     = romMeta.entryPc;
        cpu.nextPc = romMeta.entryPc + 4u;
        cpu.r[29]  = 0x09FFF000u;
        cpu.r[28]  = romMeta.initGp;
        cpu.r[31]  = 0x08000000u;
        // 写入模拟 argv[0]（供 PSPSDK crt0 识别 EBOOT 所在虚拟路径）
        static const char kArg0[] = "ms0:/PSP/GAME/APP/EBOOT.PBP";
        const u32 argAddr = 0x09FFF200u;
        for (size_t i = 0; i <= sizeof(kArg0); ++i) Wr8(argAddr + (u32)i, (u8)(i < sizeof(kArg0) ? kArg0[i] : 0));
        cpu.r[4] = (u32)sizeof(kArg0);
        cpu.r[5] = argAddr;
        // 在线程默认返回地址 0x08000000 放置自动退出桩（防止入口 return 后空跑 NOP）
        Wr32(0x08000000u, 0x0000000Cu | ((u32)HLE_KERNEL_EXIT_DELETE_THREAD << 6));
        Wr32(0x08000004u, 0x00000000u);
        // 初始化主线程（Thread 0）
        GuestThread& t0 = kern.threads[0];
        t0.state = TH_READY;
        t0.uid   = kern.nextUid++;
        t0.entry = romMeta.entryPc;
        t0.stackTop = 0x09FFF000u;
        t0.prio  = 32;
        kern.curThread = 0;
        SaveCurThreadCtx();
    } else {
        cpu.halted = true;
    }
}

// ============================================================================
// 2. 32-bit 内存总线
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
// 3. VFPU 128 向量浮点单元（Sony Allegrex 核心向量协处理器）
// ============================================================================
float PSP::VfpuRd(int reg, int lane, int sz) const
{
    const int mtx = (reg >> 2) & 7;
    const int idx = reg & 3;
    const int fs  = (reg >> 5) & 3;
    int col = 0, row = 0;
    if (sz == 1) {
        col = idx;
        row = fs;
    } else {
        const bool transposed = (reg & 0x20) != 0;
        const int off = (sz == 2 && (reg & 0x40)) ? 2 : 0;
        if (transposed) {
            row = idx;
            col = (off + lane) & 3;
        } else {
            col = idx;
            row = (off + lane) & 3;
        }
    }
    return cpu.vfpu[mtx * 16 + col * 4 + row];
}

void PSP::VfpuWr(int reg, int lane, int sz, float v)
{
    const int mtx = (reg >> 2) & 7;
    const int idx = reg & 3;
    const int fs  = (reg >> 5) & 3;
    int col = 0, row = 0;
    if (sz == 1) {
        col = idx;
        row = fs;
    } else {
        const bool transposed = (reg & 0x20) != 0;
        const int off = (sz == 2 && (reg & 0x40)) ? 2 : 0;
        if (transposed) {
            row = idx;
            col = (off + lane) & 3;
        } else {
            col = idx;
            row = (off + lane) & 3;
        }
    }
    if (cpu.vfpuPfxDOn) {
        if ((cpu.vfpuPfxD >> (8 + lane)) & 1u) return; // 写屏蔽
        const u32 sat = (cpu.vfpuPfxD >> (lane * 2)) & 3u;
        if (sat == 1u) v = std::clamp(v, 0.0f, 1.0f);
        else if (sat == 3u) v = std::clamp(v, -1.0f, 1.0f);
    }
    cpu.vfpu[mtx * 16 + col * 4 + row] = v;
}

void PSP::VfpuClearPrefixes()
{
    cpu.vfpuPfxSOn = cpu.vfpuPfxTOn = cpu.vfpuPfxDOn = false;
}

void PSP::ExecVfpu(u32 ins)
{
    const u32 op = ins >> 26;
    const int vd = (int)(ins & 0x7Fu);
    const int vs = (int)((ins >> 8) & 0x7Fu);
    const int vt = (int)((ins >> 16) & 0x7Fu);
    const int sz = VfpuVecSize(ins);

    auto ReadSrc = [&](int reg, int lane, u32 pfx, bool hasPfx) -> float {
        if (!hasPfx) return VfpuRd(reg, lane, sz);
        const int swz = (int)((pfx >> (lane * 2)) & 3u);
        const bool isConst = ((pfx >> (12 + lane)) & 1u) != 0u;
        const bool isAbs   = ((pfx >> (8 + lane)) & 1u) != 0u;
        const bool isNeg   = ((pfx >> (16 + lane)) & 1u) != 0u;
        float val = 0.0f;
        if (isConst) {
            static const float kC0[4] = { 0.0f, 1.0f, 2.0f, 0.5f };
            static const float kC1[4] = { 3.0f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f };
            val = isAbs ? kC1[swz] : kC0[swz];
        } else {
            val = VfpuRd(reg, swz, sz);
            if (isAbs) val = std::fabs(val);
        }
        return isNeg ? -val : val;
    };

    if (op == 0x37u) { // VFPU5: VPFXS / VPFXT / VPFXD / VIIM / VFIM
        const u32 sub = (ins >> 24) & 3u;
        if (sub == 0u) { cpu.vfpuPfxS = ins & 0x000FFFFFu; cpu.vfpuPfxSOn = true; }
        else if (sub == 1u) { cpu.vfpuPfxT = ins & 0x000FFFFFu; cpu.vfpuPfxTOn = true; }
        else if (sub == 2u) { cpu.vfpuPfxD = ins & 0x000FFFFFu; cpu.vfpuPfxDOn = true; }
        else {
            const int dst = (int)((ins >> 16) & 0x7Fu);
            const u16 imm = (u16)(ins & 0xFFFFu);
            const bool isHalf = ((ins >> 23) & 1u) != 0u;
            const float v = isHalf ? HalfToFloat(imm) : (float)(s16)imm;
            VfpuWr(dst, 0, 1, v);
            VfpuClearPrefixes();
        }
        return;
    }

    if (op == 0x18u) { // VFPU0: VADD / VSUB / VSBN / VDIV
        const u32 fn = (ins >> 23) & 7u;
        float out[4] = {};
        for (int i = 0; i < sz; ++i) {
            const float a = ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn);
            const float b = ReadSrc(vt, i, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
            if (fn == 0u) out[i] = a + b;
            else if (fn == 1u) out[i] = a - b;
            else if (fn == 2u) out[i] = std::ldexp(a, (int)FToU32(b));
            else if (fn == 7u) out[i] = (b != 0.0f) ? (a / b) : 0.0f;
        }
        for (int i = 0; i < sz; ++i) VfpuWr(vd, i, sz, out[i]);
        VfpuClearPrefixes();
        return;
    }

    if (op == 0x19u) { // VFPU1: VMUL / VDOT / VSCL / VHDP / VCRS / VDET
        const u32 fn = (ins >> 23) & 7u;
        if (fn == 0u) { // VMUL
            float out[4] = {};
            for (int i = 0; i < sz; ++i)
                out[i] = ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn) * ReadSrc(vt, i, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
            for (int i = 0; i < sz; ++i) VfpuWr(vd, i, sz, out[i]);
        } else if (fn == 1u) { // VDOT -> scalar vd
            float sum = 0.0f;
            for (int i = 0; i < sz; ++i)
                sum += ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn) * ReadSrc(vt, i, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
            VfpuWr(vd, 0, 1, sum);
        } else if (fn == 2u) { // VSCL
            const float s = VfpuRd(vt, 0, 1);
            float out[4] = {};
            for (int i = 0; i < sz; ++i) out[i] = ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn) * s;
            for (int i = 0; i < sz; ++i) VfpuWr(vd, i, sz, out[i]);
        } else if (fn == 4u) { // VHDP
            float sum = ReadSrc(vt, sz - 1, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
            for (int i = 0; i < sz - 1; ++i)
                sum += ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn) * ReadSrc(vt, i, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
            VfpuWr(vd, 0, 1, sum);
        } else if (fn == 5u && sz == 3) { // VCRS.T
            const float a0 = VfpuRd(vs, 0, 3), a1 = VfpuRd(vs, 1, 3), a2 = VfpuRd(vs, 2, 3);
            const float b0 = VfpuRd(vt, 0, 3), b1 = VfpuRd(vt, 1, 3), b2 = VfpuRd(vt, 2, 3);
            VfpuWr(vd, 0, 3, a1 * b2 - a2 * b1);
            VfpuWr(vd, 1, 3, a2 * b0 - a0 * b2);
            VfpuWr(vd, 2, 3, a0 * b1 - a1 * b0);
        }
        VfpuClearPrefixes();
        return;
    }

    if (op == 0x1Bu) { // VFPU3: VCMP / VMIN / VMAX / VSGE / VSLT
        const u32 fn = (ins >> 23) & 7u;
        if (fn == 0u) { // VCMP
            const u32 cond = ins & 15u;
            u32 cc = 0u;
            int any = 0, all = 1;
            for (int i = 0; i < sz; ++i) {
                const float a = ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn);
                const float b = ReadSrc(vt, i, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
                bool hit = false;
                switch (cond & 7u) {
                    case 0: hit = false; break;
                    case 1: hit = (a == b); break;
                    case 2: hit = (a < b); break;
                    case 3: hit = (a <= b); break;
                    case 4: hit = (a == 0.0f); break;
                    case 5: hit = (a < 0.0f); break;
                    case 6: hit = (a <= 0.0f); break;
                    default: hit = true; break;
                }
                if (cond & 8u) hit = !hit;
                if (hit) { cc |= (1u << i); any = 1; } else { all = 0; }
            }
            if (any) cc |= (1u << 4);
            if (all) cc |= (1u << 5);
            cpu.vfpuCc = cc;
        } else {
            float out[4] = {};
            for (int i = 0; i < sz; ++i) {
                const float a = ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn);
                const float b = ReadSrc(vt, i, cpu.vfpuPfxT, cpu.vfpuPfxTOn);
                if (fn == 2u) out[i] = std::min(a, b);
                else if (fn == 3u) out[i] = std::max(a, b);
                else if (fn == 6u) out[i] = (a >= b) ? 1.0f : 0.0f;
                else if (fn == 7u) out[i] = (a < b) ? 1.0f : 0.0f;
            }
            for (int i = 0; i < sz; ++i) VfpuWr(vd, i, sz, out[i]);
        }
        VfpuClearPrefixes();
        return;
    }

    if (op == 0x34u) { // VFPU4: Unary (VMOV/VABS/VNEG/VZERO/VONE/VRCP/VRSQ/VSIN/VCOS/VSQRT/VIDT)
        const u32 fn = (ins >> 16) & 0x1Fu;
        const u32 hi = (ins >> 21) & 0x1Fu;
        if (hi == 0u) {
            constexpr float kHalfPi = 1.5707963267948966f;
            float out[4] = {};
            for (int i = 0; i < sz; ++i) {
                const float s = ReadSrc(vs, i, cpu.vfpuPfxS, cpu.vfpuPfxSOn);
                switch (fn) {
                    case 0x00u: out[i] = s; break;                                   // VMOV
                    case 0x01u: out[i] = std::fabs(s); break;                        // VABS
                    case 0x02u: out[i] = -s; break;                                  // VNEG
                    case 0x03u: out[i] = (i == (vd & 3)) ? 1.0f : 0.0f; break;       // VIDT
                    case 0x04u: out[i] = std::clamp(s, 0.0f, 1.0f); break;           // VSAT0
                    case 0x05u: out[i] = std::clamp(s, -1.0f, 1.0f); break;          // VSAT1
                    case 0x06u: out[i] = 0.0f; break;                                // VZERO
                    case 0x07u: out[i] = 1.0f; break;                                // VONE
                    case 0x10u: out[i] = (s != 0.0f) ? (1.0f / s) : 0.0f; break;     // VRCP
                    case 0x11u: out[i] = (s > 0.0f) ? (1.0f / std::sqrt(s)) : 0.0f; break; // VRSQ
                    case 0x12u: out[i] = std::sin(s * kHalfPi); break;               // VSIN (PSP单位为半周/2!)
                    case 0x13u: out[i] = std::cos(s * kHalfPi); break;               // VCOS
                    case 0x14u: out[i] = std::exp2(s); break;                        // VEXP2
                    case 0x15u: out[i] = (s > 0.0f) ? std::log2(s) : 0.0f; break;    // VLOG2
                    case 0x16u: out[i] = (s >= 0.0f) ? std::sqrt(s) : 0.0f; break;   // VSQRT
                    case 0x17u: out[i] = std::asin(std::clamp(s, -1.0f, 1.0f)) / kHalfPi; break;
                    default: out[i] = s; break;
                }
            }
            for (int i = 0; i < sz; ++i) VfpuWr(vd, i, sz, out[i]);
        }
        VfpuClearPrefixes();
        return;
    }

    if (op == 0x3Cu) { // VFPU6: 矩阵运算 VMMUL / VTFM / VHTFM / VMIDT / VMZERO / VMONE / VMMOV
        const u32 fn = (ins >> 23) & 7u;
        const int n = sz;
        if (fn == 0u) { // VMMUL: M[vd] = M[vs] * M[vt]
            float tmp[4][4] = {};
            const int vsT = vs ^ 0x20; // Sony VMMUL 对 vs 隐式转置
            for (int c = 0; c < n; ++c) {
                for (int r = 0; r < n; ++r) {
                    float sum = 0.0f;
                    for (int k = 0; k < n; ++k) {
                        const int colS = ((vsT & ~3) | ((vsT + r) & 3));
                        const int colT = ((vt & ~3) | ((vt + c) & 3));
                        sum += VfpuRd(colS, k, n) * VfpuRd(colT, k, n);
                    }
                    tmp[c][r] = sum;
                }
            }
            for (int c = 0; c < n; ++c) {
                const int colD = ((vd & ~3) | ((vd + c) & 3));
                for (int r = 0; r < n; ++r) VfpuWr(colD, r, n, tmp[c][r]);
            }
        } else if (fn == 1u || fn == 2u) { // VHTFM / VTFM: V[vd] = M[vs] * V[vt]
            float out[4] = {};
            const bool hom = (fn == 1u);
            for (int r = 0; r < n; ++r) {
                float sum = 0.0f;
                for (int k = 0; k < n; ++k) {
                    const int colS = ((vs & ~3) | ((vs + k) & 3));
                    const float vk = (hom && k == n - 1) ? 1.0f : VfpuRd(vt, k, n);
                    sum += VfpuRd(colS, r, n) * vk;
                }
                out[r] = sum;
            }
            for (int r = 0; r < n; ++r) VfpuWr(vd, r, n, out[r]);
        } else if (fn == 7u && ((ins >> 21) & 3u) == 3u) { // VMIDT / VMZERO / VMONE / VMMOV
            const u32 mfn = (ins >> 16) & 0x1Fu;
            for (int c = 0; c < n; ++c) {
                const int colD = ((vd & ~3) | ((vd + c) & 3));
                const int colS = ((vs & ~3) | ((vs + c) & 3));
                for (int r = 0; r < n; ++r) {
                    float val = 0.0f;
                    if (mfn == 0u) val = VfpuRd(colS, r, n);          // VMMOV
                    else if (mfn == 3u) val = (r == c) ? 1.0f : 0.0f; // VMIDT
                    else if (mfn == 6u) val = 0.0f;                   // VMZERO
                    else if (mfn == 7u) val = 1.0f;                   // VMONE
                    VfpuWr(colD, r, n, val);
                }
            }
        }
        VfpuClearPrefixes();
    }
}

// ============================================================================
// 4. GE 图形引擎（CLUT4/8 + 16×8 Swizzle 纹理 + Alpha 混合 + 2D/3D 光栅）
// ============================================================================
void PSP::GeLoadClut(int blocks)
{
    const u32 fmt = ge.clutMode & 3u;
    const int nColors = std::min(256, blocks * ((fmt == 3u) ? 8 : 16));
    for (int i = 0; i < nColors; ++i) {
        if (fmt == 0u) ge.clut[i] = UnpackColor565(Rd16(ge.clutAddr + (u32)i * 2u));
        else if (fmt == 1u) ge.clut[i] = UnpackColor5551(Rd16(ge.clutAddr + (u32)i * 2u));
        else if (fmt == 2u) ge.clut[i] = UnpackColor4444(Rd16(ge.clutAddr + (u32)i * 2u));
        else ge.clut[i] = Rd32(ge.clutAddr + (u32)i * 4u);
    }
}

u32 PSP::GeSampleTexel(float u, float v, bool through)
{
    if (!ge.texEnable || ge.texW <= 0 || ge.texH <= 0) return 0xFFFFFFFFu;
    float fu = through ? u : (u * ge.uScale + ge.uOff) * (float)ge.texW;
    float fv = through ? v : (v * ge.vScale + ge.vOff) * (float)ge.texH;
    int tx = (int)std::floor(fu);
    int ty = (int)std::floor(fv);
    if (ge.texWrap & 1u) tx = std::clamp(tx, 0, ge.texW - 1);
    else tx &= (ge.texW - 1);
    if (ge.texWrap & 0x100u) ty = std::clamp(ty, 0, ge.texH - 1);
    else ty &= (ge.texH - 1);

    const u32 stride = ge.texBufW ? ge.texBufW : (u32)ge.texW;
    auto ReadSwizzledByte = [&](u32 byteX, u32 y, u32 rowBytes) -> u8 {
        if (!ge.texSwizzle) return Rd8(ge.texAddr + y * rowBytes + byteX);
        const u32 rowBlocks = std::max<u32>(1u, rowBytes >> 4);
        const u32 bx = byteX >> 4;
        const u32 by = y >> 3;
        const u32 off = (by * rowBlocks + bx) * 128u + (y & 7u) * 16u + (byteX & 15u);
        return Rd8(ge.texAddr + off);
    };

    const u32 shift = (ge.clutMode >> 2) & 0x1Fu;
    const u32 mask  = (ge.clutMode >> 8) & 0xFFu;
    const u32 start = ((ge.clutMode >> 16) & 0x1Fu) << 4;

    if (ge.texFmt == 4u) { // T4 (4bpp CLUT)
        const u32 rowBytes = std::max<u32>(1u, stride >> 1);
        const u8 b = ReadSwizzledByte((u32)tx >> 1, (u32)ty, rowBytes);
        const u32 ci = (((tx & 1) ? (u32)(b >> 4) : (u32)(b & 0xFu)) >> shift) & mask;
        return ge.clut[(start + ci) & 0xFFu];
    }
    if (ge.texFmt == 5u) { // T8 (8bpp CLUT)
        const u8 b = ReadSwizzledByte((u32)tx, (u32)ty, stride);
        const u32 ci = (((u32)b) >> shift) & mask;
        return ge.clut[(start + ci) & 0xFFu];
    }
    if (ge.texFmt == 3u) { // RGBA8888
        const u32 rowBytes = stride * 4u;
        const u32 bx = (u32)tx * 4u;
        const u32 r = ReadSwizzledByte(bx + 0u, (u32)ty, rowBytes);
        const u32 g = ReadSwizzledByte(bx + 1u, (u32)ty, rowBytes);
        const u32 b = ReadSwizzledByte(bx + 2u, (u32)ty, rowBytes);
        const u32 a = ReadSwizzledByte(bx + 3u, (u32)ty, rowBytes);
        return (a << 24) | (b << 16) | (g << 8) | r;
    }
    // 16bpp (565 / 5551 / 4444)
    const u32 rowBytes = stride * 2u;
    const u32 bx = (u32)tx * 2u;
    const u16 c = (u16)((u16)ReadSwizzledByte(bx, (u32)ty, rowBytes) |
                        ((u16)ReadSwizzledByte(bx + 1u, (u32)ty, rowBytes) << 8));
    if (ge.texFmt == 0u) return UnpackColor565(c);
    if (ge.texFmt == 1u) return UnpackColor5551(c);
    return UnpackColor4444(c);
}

void PSP::GePutPixel(int x, int y, u16 z16, u8 r, u8 g, u8 b, u8 a)
{
    if (x < ge.scisX1 || x > ge.scisX2 || y < ge.scisY1 || y > ge.scisY2) return;
    if (x < 0 || x >= kScreenW || y < 0 || y >= kScreenH) return;
    const bool clearOn = (ge.clearMode & 1u) != 0u;
    const u32 stride = ge.fbw ? ge.fbw : 512u;

    if (ge.depthTestEn && !clearOn) {
        const u32 zOff = (ge.zbp + (u32)(y * (int)ge.zbw + x) * 2u) & (kVramSize - 2u);
        const u16 curZ = Rd16Le(mem.vram.data() + zOff);
        if (z16 < curZ) return;
        mem.vram[zOff] = (u8)z16; mem.vram[zOff + 1u] = (u8)(z16 >> 8);
    } else if (clearOn && (ge.clearMode & 0x400u)) {
        const u32 zOff = (ge.zbp + (u32)(y * (int)ge.zbw + x) * 2u) & (kVramSize - 2u);
        mem.vram[zOff] = (u8)z16; mem.vram[zOff + 1u] = (u8)(z16 >> 8);
    }

    // Alpha 混合（非 ClearMode 时）
    if (ge.alphaBlendEn && !clearOn) {
        u32 dstCol = 0xFF000000u;
        if (ge.psm == 3u) {
            const u32 off = (ge.fbp + (u32)(y * (int)stride + x) * 4u) & (kVramSize - 4u);
            dstCol = Rd32Le(mem.vram.data() + off);
        } else {
            const u32 off = (ge.fbp + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
            const u16 dc = Rd16Le(mem.vram.data() + off);
            dstCol = (ge.psm == 0u) ? UnpackColor565(dc) : ((ge.psm == 1u) ? UnpackColor5551(dc) : UnpackColor4444(dc));
        }
        const int dr = (int)(dstCol & 0xFFu), dg = (int)((dstCol >> 8) & 0xFFu), db = (int)((dstCol >> 16) & 0xFFu);
        const int sa = (int)a;
        const int ia = 255 - sa;
        const u32 bop = (ge.blendAlpha >> 8) & 7u;
        int nr = 0, ng = 0, nb = 0;
        if (bop == 1u) { // SUB
            nr = std::clamp((r * sa - dr * ia) / 255, 0, 255);
            ng = std::clamp((g * sa - dg * ia) / 255, 0, 255);
            nb = std::clamp((b * sa - db * ia) / 255, 0, 255);
        } else { // ADD (默认 SRC_ALPHA / 1-SRC_ALPHA)
            nr = std::clamp((r * sa + dr * ia) / 255, 0, 255);
            ng = std::clamp((g * sa + dg * ia) / 255, 0, 255);
            nb = std::clamp((b * sa + db * ia) / 255, 0, 255);
        }
        r = (u8)nr; g = (u8)ng; b = (u8)nb;
    }

    if (ge.psm == 3u) {
        const u32 off = (ge.fbp + (u32)(y * (int)stride + x) * 4u) & (kVramSize - 4u);
        mem.vram[off + 0] = r; mem.vram[off + 1] = g; mem.vram[off + 2] = b; mem.vram[off + 3] = a;
    } else {
        const u32 off = (ge.fbp + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
        u16 pix = 0;
        if (ge.psm == 0u) pix = (u16)((r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11));
        else if (ge.psm == 1u) pix = (u16)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10) | ((a >= 128) ? 0x8000u : 0u));
        else pix = (u16)((r >> 4) | ((g >> 4) << 4) | ((b >> 4) << 8) | ((a >> 4) << 12));
        mem.vram[off] = (u8)pix; mem.vram[off + 1u] = (u8)(pix >> 8);
    }
}

void PSP::GeDrawSprite(int x0, int y0, int x1, int y1, u16 z16, u32 color,
                       float u0, float v0, float u1, float v1, bool through)
{
    const bool flipX = x0 > x1;
    const bool flipY = y0 > y1;
    if (flipX) { std::swap(x0, x1); std::swap(u0, u1); }
    if (flipY) { std::swap(y0, y1); std::swap(v0, v1); }
    const int rx0 = std::max(x0, std::max(0, ge.scisX1));
    const int ry0 = std::max(y0, std::max(0, ge.scisY1));
    const int rx1 = std::min(x1, std::min(kScreenW, ge.scisX2 + 1));
    const int ry1 = std::min(y1, std::min(kScreenH, ge.scisY2 + 1));
    const u8 cr = (u8)(color & 0xFFu), cg = (u8)((color >> 8) & 0xFFu),
             cb = (u8)((color >> 16) & 0xFFu), ca = (u8)((color >> 24) & 0xFFu);
    const bool useTex = ge.texEnable && !(ge.clearMode & 1u);
    const float invW = (x1 > x0) ? (1.0f / (float)(x1 - x0)) : 0.0f;
    const float invH = (y1 > y0) ? (1.0f / (float)(y1 - y0)) : 0.0f;
    for (int y = ry0; y < ry1; ++y) {
        const float tv = useTex ? (v0 + (v1 - v0) * ((float)(y - y0) * invH)) : 0.0f;
        for (int x = rx0; x < rx1; ++x) {
            u8 r = cr, g = cg, b = cb, a = ca;
            if (useTex) {
                const float tu = u0 + (u1 - u0) * ((float)(x - x0) * invW);
                const u32 tc = GeSampleTexel(tu, tv, through);
                const u8 tr = (u8)(tc & 0xFFu), tg = (u8)((tc >> 8) & 0xFFu),
                         tb = (u8)((tc >> 16) & 0xFFu), ta = (u8)((tc >> 24) & 0xFFu);
                const u32 tf = ge.texFunc & 7u;
                if (tf == 3u) { r = tr; g = tg; b = tb; a = (ge.texFunc & 0x100u) ? ta : ca; }
                else {
                    r = (u8)((r * tr) / 255u); g = (u8)((g * tg) / 255u); b = (u8)((b * tb) / 255u);
                    a = (ge.texFunc & 0x100u) ? (u8)((a * ta) / 255u) : ca;
                }
            }
            GePutPixel(x, y, z16, r, g, b, a);
        }
    }
}

void PSP::GeDrawTriangle(float x0, float y0, float z0, u32 c0, float u0, float v0,
                         float x1, float y1, float z1, u32 c1, float u1, float v1,
                         float x2, float y2, float z2, u32 c2, float u2, float v2, bool through)
{
    const float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (std::fabs(area) < 0.001f) return;
    const float invArea = 1.0f / area;

    int minX = std::max(std::max(0, ge.scisX1), (int)std::floor(std::min({ x0, x1, x2 })));
    int maxX = std::min(std::min(kScreenW - 1, ge.scisX2), (int)std::ceil(std::max({ x0, x1, x2 })));
    int minY = std::max(std::max(0, ge.scisY1), (int)std::floor(std::min({ y0, y1, y2 })));
    int maxY = std::min(std::min(kScreenH - 1, ge.scisY2), (int)std::ceil(std::max({ y0, y1, y2 })));

    const float r0 = (float)(c0 & 0xFFu), g0 = (float)((c0 >> 8) & 0xFFu), b0 = (float)((c0 >> 16) & 0xFFu), a0 = (float)((c0 >> 24) & 0xFFu);
    const float r1 = (float)(c1 & 0xFFu), g1 = (float)((c1 >> 8) & 0xFFu), b1 = (float)((c1 >> 16) & 0xFFu), a1 = (float)((c1 >> 24) & 0xFFu);
    const float r2 = (float)(c2 & 0xFFu), g2 = (float)((c2 >> 8) & 0xFFu), b2 = (float)((c2 >> 16) & 0xFFu), a2 = (float)((c2 >> 24) & 0xFFu);
    const bool useTex = ge.texEnable && !(ge.clearMode & 1u);

    for (int y = minY; y <= maxY; ++y) {
        const float py = (float)y + 0.5f;
        for (int x = minX; x <= maxX; ++x) {
            const float px = (float)x + 0.5f;
            const float w0 = ((x1 - px) * (y2 - py) - (y1 - py) * (x2 - px)) * invArea;
            const float w1 = ((x2 - px) * (y0 - py) - (y2 - py) * (x0 - px)) * invArea;
            const float w2 = 1.0f - w0 - w1;
            if (w0 < -0.0001f || w1 < -0.0001f || w2 < -0.0001f) continue;
            int r = std::clamp((int)(r0 * w0 + r1 * w1 + r2 * w2), 0, 255);
            int g = std::clamp((int)(g0 * w0 + g1 * w1 + g2 * w2), 0, 255);
            int b = std::clamp((int)(b0 * w0 + b1 * w1 + b2 * w2), 0, 255);
            int a = std::clamp((int)(a0 * w0 + a1 * w1 + a2 * w2), 0, 255);
            if (useTex) {
                const float tu = u0 * w0 + u1 * w1 + u2 * w2;
                const float tv = v0 * w0 + v1 * w1 + v2 * w2;
                const u32 tc = GeSampleTexel(tu, tv, through);
                const int tr = (int)(tc & 0xFFu), tg = (int)((tc >> 8) & 0xFFu),
                          tb = (int)((tc >> 16) & 0xFFu), ta = (int)((tc >> 24) & 0xFFu);
                if ((ge.texFunc & 7u) == 3u) {
                    r = tr; g = tg; b = tb;
                    if (ge.texFunc & 0x100u) a = ta;
                } else {
                    r = (r * tr) / 255; g = (g * tg) / 255; b = (b * tb) / 255;
                    if (ge.texFunc & 0x100u) a = (a * ta) / 255;
                }
            }
            const int z = std::clamp((int)(z0 * w0 + z1 * w1 + z2 * w2), 0, 65535);
            GePutPixel(x, y, (u16)z, (u8)r, (u8)g, (u8)b, (u8)a);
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

    struct Vert { float x, y, z, u, v; u32 col; };
    std::vector<Vert> verts;
    verts.reserve((size_t)count);

    auto alignUp = [](u32 v, u32 a) { return (v + a - 1u) & ~(a - 1u); };
    u32 maxAlign = 1u;
    auto bump = [&](u32 sz) { if (sz > maxAlign) maxAlign = sz; };
    u32 offTex = 0, offCol = 0, offNrm = 0, offPos = 0, stride = 0;
    if (texFmt) { const u32 s = (texFmt == 1) ? 1u : ((texFmt == 2) ? 2u : 4u); bump(s); stride = alignUp(stride, s); offTex = stride; stride += s * 2u; }
    if (colFmt) { const u32 s = (colFmt == 7) ? 4u : 2u; bump(s); stride = alignUp(stride, s); offCol = stride; stride += s; }
    if (nrmFmt) { const u32 s = (nrmFmt == 1) ? 1u : ((nrmFmt == 2) ? 2u : 4u); bump(s); stride = alignUp(stride, s); offNrm = stride; stride += s * 3u; }
    { const u32 s = (posFmt == 1) ? 1u : ((posFmt == 2) ? 2u : 4u); bump(s); stride = alignUp(stride, s); offPos = stride; stride += s * 3u; }
    stride = alignUp(stride, maxAlign);
    (void)offNrm;

    for (int i = 0; i < count; ++i) {
        u32 idx = (u32)i;
        if (idxFmt == 1) idx = Rd8(ge.iaddr + (u32)i);
        else if (idxFmt == 2) idx = Rd16(ge.iaddr + (u32)i * 2u);
        const u32 va = ge.vaddr + idx * stride;

        float u = 0.0f, v = 0.0f;
        if (texFmt == 1) {
            u = (float)Rd8(va + offTex) * (through ? 1.0f : (1.0f / 128.0f));
            v = (float)Rd8(va + offTex + 1u) * (through ? 1.0f : (1.0f / 128.0f));
        } else if (texFmt == 2) {
            u = (float)Rd16(va + offTex) * (through ? 1.0f : (1.0f / 32768.0f));
            v = (float)Rd16(va + offTex + 2u) * (through ? 1.0f : (1.0f / 32768.0f));
        } else if (texFmt == 3) {
            u = U32ToF(Rd32(va + offTex));
            v = U32ToF(Rd32(va + offTex + 4u));
        }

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
            x = (cx * invW) * ge.vpScaleX + ge.vpOffX - ge.screenOffX;
            y = (cy * invW) * ge.vpScaleY + ge.vpOffY - ge.screenOffY;
            z = (cz * invW) * ge.vpScaleZ + ge.vpOffZ;
        }
        verts.push_back({ x, y, z, u, v, col });
    }
    if (idxFmt == 0) ge.vaddr += (u32)count * stride;
    else ge.iaddr += (u32)count * (u32)idxFmt;

    if (primType == 6) {
        for (size_t i = 0; i + 1 < verts.size(); i += 2) {
            GeDrawSprite((int)verts[i].x, (int)verts[i].y,
                         (int)verts[i + 1].x, (int)verts[i + 1].y,
                         (u16)std::clamp((int)verts[i + 1].z, 0, 65535), verts[i + 1].col,
                         verts[i].u, verts[i].v, verts[i + 1].u, verts[i + 1].v, through);
        }
    } else if (primType == 3) {
        for (size_t i = 0; i + 2 < verts.size(); i += 3) {
            GeDrawTriangle(verts[i].x, verts[i].y, verts[i].z, verts[i].col, verts[i].u, verts[i].v,
                           verts[i+1].x, verts[i+1].y, verts[i+1].z, verts[i+1].col, verts[i+1].u, verts[i+1].v,
                           verts[i+2].x, verts[i+2].y, verts[i+2].z, verts[i+2].col, verts[i+2].u, verts[i+2].v, through);
        }
    } else if (primType == 4) {
        for (size_t i = 0; i + 2 < verts.size(); ++i) {
            GeDrawTriangle(verts[i].x, verts[i].y, verts[i].z, verts[i].col, verts[i].u, verts[i].v,
                           verts[i+1].x, verts[i+1].y, verts[i+1].z, verts[i+1].col, verts[i+1].u, verts[i+1].v,
                           verts[i+2].x, verts[i+2].y, verts[i+2].z, verts[i+2].col, verts[i+2].u, verts[i+2].v, through);
        }
    } else if (primType == 5) {
        for (size_t i = 1; i + 1 < verts.size(); ++i) {
            GeDrawTriangle(verts[0].x, verts[0].y, verts[0].z, verts[0].col, verts[0].u, verts[0].v,
                           verts[i].x, verts[i].y, verts[i].z, verts[i].col, verts[i].u, verts[i].v,
                           verts[i+1].x, verts[i+1].y, verts[i+1].z, verts[i+1].col, verts[i+1].u, verts[i+1].v, through);
        }
    } else if (primType == 0) {
        for (const auto& v : verts) {
            GePutPixel((int)v.x, (int)v.y, (u16)std::clamp((int)v.z, 0, 65535),
                       (u8)(v.col & 0xFFu), (u8)((v.col >> 8) & 0xFFu), (u8)((v.col >> 16) & 0xFFu), 255u);
        }
    }
}

u32 PSP::ExecuteGeList(u32 listAddr, u32 stallAddr, bool* outFinished)
{
    u32 pc = listAddr & 0x3FFFFFFCu;
    u32 callStack[8] = {};
    int sp = 0;
    bool finished = false;
    for (int steps = 0; steps < 32768; ++steps) {
        if (stallAddr != 0u && pc == (stallAddr & 0x3FFFFFFCu)) break;
        const u32 cmd = Rd32(pc);
        pc += 4u;
        const u32 op  = cmd >> 24;
        const u32 arg = cmd & 0x00FFFFFFu;
        switch (op) {
            case 0x00u: break;
            case 0x01u: ge.vaddr = ge.base | arg; break;
            case 0x02u: ge.iaddr = ge.base | arg; break;
            case 0x04u: GeDrawPrim((int)((arg >> 16) & 7u), (int)(arg & 0xFFFFu)); break;
            case 0x08u: pc = (ge.base | arg) & 0x3FFFFFFCu; break;
            case 0x0Au: if (sp < 8) callStack[sp++] = pc; pc = (ge.base | arg) & 0x3FFFFFFCu; break;
            case 0x0Bu: if (sp > 0) pc = callStack[--sp]; else { finished = true; steps = 99999; } break;
            case 0x0Cu: finished = true; steps = 99999; break;
            case 0x0Fu: break;
            case 0x10u: ge.base = (arg & 0x000F0000u) << 8; break;
            case 0x12u: ge.vtype = arg; break;
            case 0x13u: ge.offset = arg << 8; break;
            case 0x14u: ge.origin = pc - 4u; break;
            case 0x1Eu: ge.texEnable = (arg & 1u) != 0u; break;           // TME
            case 0x21u: ge.alphaBlendEn = (arg & 1u) != 0u; break;        // ABE
            case 0x22u: ge.depthTestEn = (arg & 1u) != 0u; break;         // ZTE
            case 0x3Au: ge.matWorldIdx = (int)(arg % 12u); break;
            case 0x3Bu: ge.matWorld[ge.matWorldIdx % 12] = GeFloat24(arg); ge.matWorldIdx = (ge.matWorldIdx + 1) % 12; break;
            case 0x3Cu: ge.matViewIdx = (int)(arg % 12u); break;
            case 0x3Du: ge.matView[ge.matViewIdx % 12] = GeFloat24(arg); ge.matViewIdx = (ge.matViewIdx + 1) % 12; break;
            case 0x3Eu: ge.matProjIdx = (int)(arg % 16u); break;
            case 0x3Fu: ge.matProj[ge.matProjIdx % 16] = GeFloat24(arg); ge.matProjIdx = (ge.matProjIdx + 1) % 16; break;
            case 0x42u: ge.vpScaleX = GeFloat24(arg); break;
            case 0x43u: ge.vpScaleY = GeFloat24(arg); break;
            case 0x44u: ge.vpScaleZ = GeFloat24(arg); break;
            case 0x45u: ge.vpOffX   = GeFloat24(arg); break;
            case 0x46u: ge.vpOffY   = GeFloat24(arg); break;
            case 0x47u: ge.vpOffZ   = GeFloat24(arg); break;
            case 0x48u: ge.uScale   = GeFloat24(arg); break;
            case 0x49u: ge.vScale   = GeFloat24(arg); break;
            case 0x4Au: ge.uOff     = GeFloat24(arg); break;
            case 0x4Bu: ge.vOff     = GeFloat24(arg); break;
            case 0x4Cu: ge.screenOffX = (float)(arg & 0xFFFFu) / 16.0f; break; // OFFSETX (12.4)
            case 0x4Du: ge.screenOffY = (float)(arg & 0xFFFFu) / 16.0f; break; // OFFSETY (12.4)
            case 0x55u: ge.ambientColor = (ge.ambientColor & 0xFF000000u) | arg; break;
            case 0x9Cu: ge.fbp = (ge.fbp & 0xFF000000u) | arg; break;
            case 0x9Du: ge.fbp = (ge.fbp & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.fbw = arg & 0xFFFFu; break;
            case 0x9Eu: ge.zbp = (ge.zbp & 0xFF000000u) | arg; break;
            case 0x9Fu: ge.zbp = (ge.zbp & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.zbw = arg & 0xFFFFu; break;
            case 0xA0u: ge.texAddr = (ge.texAddr & 0xFF000000u) | arg; break;           // TBP0
            case 0xA8u: ge.texAddr = (ge.texAddr & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.texBufW = arg & 0xFFFFu; break; // TBW0
            case 0xB0u: ge.clutAddr = (ge.clutAddr & 0xFF000000u) | arg; break;         // CBP
            case 0xB1u: ge.clutAddr = (ge.clutAddr & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); break; // CBPH
            case 0xB2u: ge.trxSbp = (ge.trxSbp & 0xFF000000u) | arg; break;             // TRXSBP
            case 0xB3u: ge.trxSbp = (ge.trxSbp & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.trxSbw = arg & 0xFFFFu; break;
            case 0xB4u: ge.trxDbp = (ge.trxDbp & 0xFF000000u) | arg; break;             // TRXDBP
            case 0xB5u: ge.trxDbp = (ge.trxDbp & 0x00FFFFFFu) | ((arg & 0x00FF0000u) << 8); ge.trxDbw = arg & 0xFFFFu; break;
            case 0xB8u: ge.texW = 1 << std::min<int>(9, (int)(arg & 0xFu)); ge.texH = 1 << std::min<int>(9, (int)((arg >> 8) & 0xFu)); break; // TSIZE0
            case 0xC2u: ge.texSwizzle = (arg & 1u) != 0u; break;                        // TMODE
            case 0xC3u: ge.texFmt = arg & 0xFu; break;                                  // TPSM
            case 0xC4u: GeLoadClut((int)(arg & 0x3Fu)); break;                          // CLOAD
            case 0xC5u: ge.clutMode = arg; break;                                       // CMODE
            case 0xC7u: ge.texWrap = arg; break;                                        // TWRAP
            case 0xC9u: ge.texFunc = arg; break;                                        // TFUNC
            case 0xD2u: ge.psm = arg & 3u; break;
            case 0xD3u: ge.clearMode = arg; break;
            case 0xD4u: ge.scisX1 = (int)(arg & 0x3FFu); ge.scisY1 = (int)((arg >> 10) & 0x3FFu); break;
            case 0xD5u: ge.scisX2 = (int)(arg & 0x3FFu); ge.scisY2 = (int)((arg >> 10) & 0x3FFu); break;
            case 0xDFu: ge.blendAlpha = arg; break;
            case 0xE0u: ge.blendSfix = arg; break;
            case 0xE1u: ge.blendDfix = arg; break;
            case 0xEBu: ge.trxSx = arg & 0x3FFu; ge.trxSy = (arg >> 10) & 0x3FFu; break; // TRXSPOS
            case 0xECu: ge.trxDx = arg & 0x3FFu; ge.trxDy = (arg >> 10) & 0x3FFu; break; // TRXDPOS
            case 0xEEu: ge.trxW = (arg & 0x3FFu) + 1u; ge.trxH = ((arg >> 10) & 0x3FFu) + 1u; break; // TRXSIZE
            case 0xEAu: { // TRXKICK (bit 0: 0=16bpp, 1=32bpp)
                const u32 bpp = (arg & 1u) ? 4u : 2u;
                const u32 sbw = ge.trxSbw ? ge.trxSbw : ge.trxW;
                const u32 dbw = ge.trxDbw ? ge.trxDbw : ge.trxW;
                for (u32 y = 0; y < ge.trxH && y < 1024u; ++y) {
                    const u32 srcRow = ge.trxSbp + ((ge.trxSy + y) * sbw + ge.trxSx) * bpp;
                    const u32 dstRow = ge.trxDbp + ((ge.trxDy + y) * dbw + ge.trxDx) * bpp;
                    const u32 rowBytes = ge.trxW * bpp;
                    for (u32 x = 0; x < rowBytes; ++x) Wr8(dstRow + x, Rd8(srcRow + x));
                }
                break;
            }
            default: break;
        }
    }
    if (outFinished) *outFinished = finished;
    geListsRun++;
    return pc;
}

void PSP::PresentDisplay()
{
    if (mem.vram.size() != kVramSize) return;
    const u32 base   = displayFbAddr & (kVramSize - 1u);
    const u32 stride = displayStride ? displayStride : 512u;
    for (int y = 0; y < kScreenH; ++y) {
        u16* const dst = &fb[y * kScreenW];
        if (displayPixFmt == 3u) {
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 4u) & (kVramSize - 4u);
                dst[x] = Rgb888To565(mem.vram[off], mem.vram[off + 1u], mem.vram[off + 2u]);
            }
        } else if (displayPixFmt == 0u) {
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
                const u16 c = Rd16Le(mem.vram.data() + off);
                const u16 r5 = c & 0x1Fu, g6 = (c >> 5) & 0x3Fu, b5 = (c >> 11) & 0x1Fu;
                dst[x] = (u16)((r5 << 11) | (g6 << 5) | b5);
            }
        } else if (displayPixFmt == 1u) {
            for (int x = 0; x < kScreenW; ++x) {
                const u32 off = (base + (u32)(y * (int)stride + x) * 2u) & (kVramSize - 2u);
                const u16 c = Rd16Le(mem.vram.data() + off);
                const u16 r5 = c & 0x1Fu, g5 = (c >> 5) & 0x1Fu, b5 = (c >> 10) & 0x1Fu;
                dst[x] = (u16)((r5 << 11) | ((g5 << 1 | (g5 >> 4)) << 5) | b5);
            }
        } else {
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
// 5. HLE 协作多线程调度与系统调用分发
// ============================================================================
void PSP::SaveCurThreadCtx()
{
    if (kern.curThread < 0 || kern.curThread >= kMaxThreads) return;
    GuestThread& t = kern.threads[kern.curThread];
    if (t.state == TH_UNUSED) return;
    std::memcpy(t.r, cpu.r, sizeof(t.r));
    std::memcpy(t.f, cpu.f, sizeof(t.f));
    t.hi = cpu.hi; t.lo = cpu.lo; t.pc = cpu.pc; t.nextPc = cpu.nextPc; t.fcr31 = cpu.fcr31;
}

void PSP::LoadCurThreadCtx()
{
    if (kern.curThread < 0 || kern.curThread >= kMaxThreads) return;
    const GuestThread& t = kern.threads[kern.curThread];
    std::memcpy(cpu.r, t.r, sizeof(cpu.r));
    std::memcpy(cpu.f, t.f, sizeof(cpu.f));
    cpu.hi = t.hi; cpu.lo = t.lo; cpu.pc = t.pc; cpu.nextPc = t.nextPc; cpu.fcr31 = t.fcr31;
}

void PSP::WakeWaiters()
{
    for (int i = 0; i < kMaxThreads; ++i) {
        GuestThread& t = kern.threads[i];
        if (t.state == TH_SLEEPING && t.wakeFrame > 0u && frameCount >= t.wakeFrame) {
            t.state = TH_READY;
            t.wakeFrame = 0u;
        } else if (t.state == TH_WAIT_SEMA) {
            for (int s = 0; s < kMaxSemas; ++s) {
                if (kern.semas[s].used && kern.semas[s].uid == t.waitUid && kern.semas[s].count >= (s32)t.waitMask) {
                    kern.semas[s].count -= (s32)t.waitMask;
                    t.state = TH_READY;
                    t.r[2] = 0u;
                    break;
                }
            }
        } else if (t.state == TH_WAIT_EV) {
            for (int e = 0; e < kMaxEvFlags; ++e) {
                if (kern.evFlags[e].used && kern.evFlags[e].uid == t.waitUid) {
                    const u32 cur = kern.evFlags[e].bits;
                    const bool isOr = (t.waitMode & 1u) != 0u;
                    const bool match = isOr ? ((cur & t.waitMask) != 0u) : ((cur & t.waitMask) == t.waitMask);
                    if (match) {
                        if (t.waitOutAddr) Wr32(t.waitOutAddr, cur);
                        if (t.waitMode & 0x20u) kern.evFlags[e].bits &= ~t.waitMask;
                        else if (t.waitMode & 0x10u) kern.evFlags[e].bits = 0u;
                        t.state = TH_READY;
                        t.r[2] = 0u;
                    }
                    break;
                }
            }
        }
    }
}

bool PSP::ScheduleNextThread(bool allowCurrent)
{
    WakeWaiters();
    int best = -1;
    int bestPrio = 9999;
    for (int step = 1; step <= kMaxThreads; ++step) {
        const int idx = (kern.curThread + step) % kMaxThreads;
        if (!allowCurrent && idx == kern.curThread) continue;
        const GuestThread& t = kern.threads[idx];
        if (t.state == TH_READY && t.prio < bestPrio) {
            bestPrio = t.prio;
            best = idx;
        }
    }
    if (best < 0 && allowCurrent && kern.curThread >= 0 && kern.threads[kern.curThread].state == TH_READY) {
        best = kern.curThread;
    }
    if (best < 0) return false;
    if (best != kern.curThread) {
        SaveCurThreadCtx();
        kern.curThread = best;
        LoadCurThreadCtx();
    }
    return true;
}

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
    u32 t0 = cpu.r[8];
    u32 ret = 0u;
    bool needResched = false;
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
        case HLE_GE_EDRAM_GET_ADDR: ret = kVramBase; break;
        case HLE_GE_EDRAM_GET_SIZE: ret = kVramSize; break;
        case HLE_GE_LIST_ENQUEUE: {
            bool fin = false;
            const u32 endPc = ExecuteGeList(a0, a1, &fin);
            kern.geListCur    = endPc;
            kern.geListStall  = a1;
            kern.geListActive = (!fin && a1 != 0u);
            ret = 1u;
            break;
        }
        case HLE_GE_LIST_UPDATE_STALL: {
            if (kern.geListActive) {
                bool fin = false;
                kern.geListStall = a1;
                kern.geListCur = ExecuteGeList(kern.geListCur, a1, &fin);
                if (fin || a1 == 0u) kern.geListActive = false;
            }
            ret = 0u;
            break;
        }
        case HLE_GE_LIST_SYNC:
        case HLE_GE_DRAW_SYNC:
            if (kern.geListActive) {
                bool fin = false;
                kern.geListCur = ExecuteGeList(kern.geListCur, 0u, &fin);
                kern.geListActive = false;
            }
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
                if (kern.audioCh[a0].format == 0x10) {
                    for (int i = 0; i < pairs; ++i) {
                        const short s = (short)Rd16(bufAddr + (u32)i * 2u);
                        tmp[(size_t)i * 2u + 0u] = s;
                        tmp[(size_t)i * 2u + 1u] = s;
                    }
                } else {
                    for (int i = 0; i < pairs; ++i) {
                        tmp[(size_t)i * 2u + 0u] = (short)Rd16(bufAddr + (u32)i * 4u + 0u);
                        tmp[(size_t)i * 2u + 1u] = (short)Rd16(bufAddr + (u32)i * 4u + 2u);
                    }
                }
                PushStereoSamples(tmp.data(), pairs, volL ? volL : 0x8000, volR ? volR : 0x8000);
                ret = (u32)pairs;
                // 真实 PSP 中 *Blocking 音频输出会阻塞至下帧播放完，让出 CPU 给主渲染线程
                bool hasOtherThread = false;
                for (int ti = 0; ti < kMaxThreads; ++ti) {
                    if (ti != kern.curThread && kern.threads[ti].state == TH_READY) {
                        hasOtherThread = true;
                        break;
                    }
                }
                if (hasOtherThread) {
                    kern.threads[kern.curThread].state = TH_SLEEPING;
                    kern.threads[kern.curThread].wakeFrame = frameCount + 1u;
                    needResched = true;
                }
            }
            break;
        }
        case HLE_KERNEL_CREATE_THREAD: {
            int slot = -1;
            for (int i = 1; i < kMaxThreads; ++i) if (kern.threads[i].state == TH_UNUSED) { slot = i; break; }
            if (slot >= 0) {
                const u32 stkSz = std::clamp<u32>(a3 ? a3 : 0x8000u, 0x1000u, 0x40000u);
                const u32 stkBase = heapPtr;
                heapPtr = (heapPtr + stkSz + 255u) & ~255u;
                GuestThread& th = kern.threads[slot];
                th = GuestThread{};
                th.state    = TH_DORMANT;
                th.uid      = kern.nextUid++;
                th.entry    = a1;
                th.prio     = (int)(a2 ? a2 : 32u);
                th.stackTop = stkBase + stkSz - 16u;
                ret = th.uid;
            } else {
                ret = 0x80020190u;
            }
            break;
        }
        case HLE_KERNEL_START_THREAD: {
            for (int i = 1; i < kMaxThreads; ++i) {
                GuestThread& th = kern.threads[i];
                if (th.state == TH_DORMANT && th.uid == a0) {
                    u32 sp = th.stackTop;
                    u32 argDst = 0u;
                    if (a1 > 0u && a2 != 0u && a1 <= 4096u) {
                        sp = (sp - a1) & ~15u;
                        argDst = sp;
                        for (u32 k = 0; k < a1; ++k) Wr8(argDst + k, Rd8(a2 + k));
                    }
                    th.r[4]   = a1;
                    th.r[5]   = argDst;
                    th.r[28]  = cpu.r[28];
                    th.r[29]  = sp;
                    th.r[31]  = 0x08000000u;
                    th.pc     = th.entry;
                    th.nextPc = th.entry + 4u;
                    th.state  = TH_READY;
                    ret = 0u;
                    needResched = (th.prio < kern.threads[kern.curThread].prio);
                    break;
                }
            }
            break;
        }
        case HLE_KERNEL_EXIT_THREAD:
            kern.threads[kern.curThread].state = TH_DORMANT;
            needResched = true;
            break;
        case HLE_KERNEL_EXIT_DELETE_THREAD:
            kern.threads[kern.curThread].state = (kern.curThread == 0) ? TH_DORMANT : TH_UNUSED;
            needResched = true;
            break;
        case HLE_KERNEL_DELETE_THREAD:
            for (int i = 1; i < kMaxThreads; ++i) if (kern.threads[i].uid == a0) { kern.threads[i].state = TH_UNUSED; break; }
            ret = 0u;
            break;
        case HLE_KERNEL_WAIT_THREAD_END:
            ret = 0u;
            break;
        case HLE_KERNEL_REFER_THREAD_STATUS:
            if (a1) {
                const GuestThread& cur = kern.threads[kern.curThread];
                const u32 sz = Rd32(a1);
                const u32 n = (sz >= 16u && sz <= 256u) ? sz : 108u;
                for (u32 z = 4u; z < n; z += 4u) Wr32(a1 + z, 0u);
                Wr32(a1 + 0u, n);
                Wr32(a1 + 40u, 1u); // PSP_THREAD_RUNNING
                Wr32(a1 + 44u, cur.entry);
                Wr32(a1 + 48u, cur.stackTop - 0x4000u);
                Wr32(a1 + 52u, 0x4000u);
                Wr32(a1 + 56u, cpu.r[28]);
                Wr32(a1 + 60u, (u32)cur.prio);
                Wr32(a1 + 64u, (u32)cur.prio);
            }
            ret = 0u;
            break;
        case HLE_KERNEL_DELAY_THREAD: {
            const u32 frames = std::max<u32>(1u, a0 / 16667u);
            if (a0 >= 8000u) {
                kern.threads[kern.curThread].state = TH_SLEEPING;
                kern.threads[kern.curThread].wakeFrame = frameCount + frames;
                needResched = true;
            }
            ret = 0u;
            break;
        }
        case HLE_KERNEL_SLEEP_THREAD:
            kern.threads[kern.curThread].state = TH_SLEEPING;
            kern.threads[kern.curThread].wakeFrame = 0u;
            needResched = true;
            break;
        case HLE_KERNEL_EXIT_GAME:
            cpu.halted = true;
            ret = 0u;
            break;
        case HLE_KERNEL_GET_SYS_TIME_LOW:
            ret = frameCount * 16667u;
            break;
        case HLE_KERNEL_GET_THREAD_ID:
            ret = kern.threads[kern.curThread].uid;
            break;
        case HLE_KERNEL_CREATE_SEMA: {
            int s = -1;
            for (int i = 0; i < kMaxSemas; ++i) if (!kern.semas[i].used) { s = i; break; }
            if (s >= 0) {
                kern.semas[s] = { true, kern.nextUid++, (s32)a2, (s32)(a3 ? a3 : 1u) };
                ret = kern.semas[s].uid;
            } else ret = 0x80020190u;
            break;
        }
        case HLE_KERNEL_SIGNAL_SEMA:
            for (int i = 0; i < kMaxSemas; ++i) {
                if (kern.semas[i].used && kern.semas[i].uid == a0) {
                    kern.semas[i].count = std::min(kern.semas[i].maxCnt, kern.semas[i].count + (s32)a1);
                    WakeWaiters();
                    break;
                }
            }
            ret = 0u;
            break;
        case HLE_KERNEL_WAIT_SEMA:
        case HLE_KERNEL_POLL_SEMA: {
            const bool poll = (code == HLE_KERNEL_POLL_SEMA);
            ret = 0x800201A1u;
            for (int i = 0; i < kMaxSemas; ++i) {
                if (kern.semas[i].used && kern.semas[i].uid == a0) {
                    if (kern.semas[i].count >= (s32)a1) {
                        kern.semas[i].count -= (s32)a1;
                        ret = 0u;
                    } else if (!poll) {
                        GuestThread& cur = kern.threads[kern.curThread];
                        cur.state = TH_WAIT_SEMA;
                        cur.waitUid = a0;
                        cur.waitMask = a1;
                        ret = 0u;
                        needResched = true;
                    } else {
                        ret = 0x800201AAu;
                    }
                    break;
                }
            }
            break;
        }
        case HLE_KERNEL_DELETE_SEMA:
            for (int i = 0; i < kMaxSemas; ++i) if (kern.semas[i].used && kern.semas[i].uid == a0) { kern.semas[i].used = false; break; }
            ret = 0u;
            break;
        case HLE_KERNEL_CREATE_EVFLAG: {
            int e = -1;
            for (int i = 0; i < kMaxEvFlags; ++i) if (!kern.evFlags[i].used) { e = i; break; }
            if (e >= 0) {
                kern.evFlags[e] = { true, kern.nextUid++, a2 };
                ret = kern.evFlags[e].uid;
            } else ret = 0x80020190u;
            break;
        }
        case HLE_KERNEL_SET_EVFLAG:
            for (int i = 0; i < kMaxEvFlags; ++i) if (kern.evFlags[i].used && kern.evFlags[i].uid == a0) { kern.evFlags[i].bits |= a1; WakeWaiters(); break; }
            ret = 0u;
            break;
        case HLE_KERNEL_CLEAR_EVFLAG:
            for (int i = 0; i < kMaxEvFlags; ++i) if (kern.evFlags[i].used && kern.evFlags[i].uid == a0) { kern.evFlags[i].bits &= a1; break; }
            ret = 0u;
            break;
        case HLE_KERNEL_WAIT_EVFLAG:
        case HLE_KERNEL_POLL_EVFLAG: {
            const bool poll = (code == HLE_KERNEL_POLL_EVFLAG);
            ret = 0x800201A3u;
            for (int i = 0; i < kMaxEvFlags; ++i) {
                if (kern.evFlags[i].used && kern.evFlags[i].uid == a0) {
                    const u32 cur = kern.evFlags[i].bits;
                    const bool isOr = (a2 & 1u) != 0u;
                    const bool match = isOr ? ((cur & a1) != 0u) : ((cur & a1) == a1);
                    if (match) {
                        if (a3) Wr32(a3, cur);
                        if (a2 & 0x20u) kern.evFlags[i].bits &= ~a1;
                        else if (a2 & 0x10u) kern.evFlags[i].bits = 0u;
                        ret = 0u;
                    } else if (!poll) {
                        GuestThread& ct = kern.threads[kern.curThread];
                        ct.state = TH_WAIT_EV;
                        ct.waitUid = a0; ct.waitMask = a1; ct.waitMode = a2; ct.waitOutAddr = a3;
                        ret = 0u;
                        needResched = true;
                    } else {
                        ret = 0x800201ACu;
                    }
                    break;
                }
            }
            (void)t0;
            break;
        }
        case HLE_KERNEL_CREATE_CALLBACK:
            if (kern.cbCount < 16u) {
                kern.cbFunc[kern.cbCount] = a1;
                kern.cbArg[kern.cbCount]  = a2;
                ret = 0x400u + kern.cbCount++;
            }
            break;
        case HLE_KERNEL_CHECK_CALLBACK:
            ret = 0u;
            break;
        case HLE_KERNEL_MAX_FREE_MEM_SIZE: {
            const u32 limit = kRamBase + kRamSize - 0x00100000u;
            ret = (heapPtr < limit) ? (limit - heapPtr) : 0u;
            break;
        }
        case HLE_KERNEL_ALLOC_PART_MEM: {
            const u32 sz = (a3 + 255u) & ~255u;
            const u32 limit = kRamBase + kRamSize - 0x00100000u;
            if (kern.memBlkCount < 64u && sz > 0u && heapPtr + sz <= limit) {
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
        case HLE_IO_OPEN: {
            // 读取沙箱内同目录配套资源（禁止 .. 路径穿越），写/存档请求回退到虚拟 Memory Stick 电池区
            std::string req;
            if (a0) {
                for (u32 k = 0; k < 256u; ++k) {
                    const char c = (char)Rd8(a0 + k);
                    if (c == '\0') break;
                    req.push_back(c);
                }
            }
            auto ResolveSafeAssetPath = [&](const std::string& p) -> std::string {
                std::string s = p;
                for (char& c : s) if (c == '\\') c = '/';
                if (s.rfind("ms0:/PSP/GAME/APP/", 0) == 0) s = s.substr(18);
                else if (s.rfind("ms0:/", 0) == 0) s = s.substr(5);
                else if (s.rfind("host0:/", 0) == 0) s = s.substr(7);
                while (s.rfind("./", 0) == 0) s = s.substr(2);
                if (s.empty() || s.find("..") != std::string::npos || s.find(':') != std::string::npos || s[0] == '/')
                    return {};
                const size_t sep = romPath.find_last_of("/\\");
                if (sep == std::string::npos) return {};
                return romPath.substr(0, sep + 1) + s;
            };
            const bool wantWrite = (a1 & 0x0602u) != 0u; // PSP_O_WRONLY | CREAT | TRUNC
            const std::string hostPath = (!wantWrite && !romPath.empty()) ? ResolveSafeAssetPath(req) : std::string();
            int slot = -1;
            if (!hostPath.empty()) {
                FILE* hf = FileOpenUTF8(hostPath.c_str(), "rb");
                if (hf) {
                    for (int i = 0; i < 8; ++i) if (!romMeta.hostFd[i].open) { slot = i; break; }
                    if (slot >= 0) {
                        romMeta.hostFd[slot].data.clear();
                        u8 tmp[16384];
                        size_t rn = 0;
                        while ((rn = std::fread(tmp, 1, sizeof(tmp), hf)) > 0 && romMeta.hostFd[slot].data.size() < 16u * 1024u * 1024u) {
                            romMeta.hostFd[slot].data.insert(romMeta.hostFd[slot].data.end(), tmp, tmp + rn);
                        }
                        romMeta.hostFd[slot].pos  = 0;
                        romMeta.hostFd[slot].open = true;
                        ret = (u32)(10 + slot);
                    }
                    std::fclose(hf);
                }
            }
            if (slot < 0) {
                if (wantWrite || req.find("save") != std::string::npos || req.find("SAVE") != std::string::npos || req.empty()) {
                    ret = 1u; // 虚拟 Memory Stick 电池区
                } else {
                    ret = 0x80010002u; // ENOENT
                }
            }
            break;
        }
        case HLE_IO_READ: {
            if (a0 >= 10u && a0 < 18u && romMeta.hostFd[a0 - 10u].open) {
                HostFile& hf = romMeta.hostFd[a0 - 10u];
                const size_t avail = (hf.pos < hf.data.size()) ? (hf.data.size() - hf.pos) : 0u;
                const u32 n = (u32)std::min<size_t>(a2, avail);
                for (u32 i = 0; i < n; ++i) Wr8(a1 + i, hf.data[hf.pos + i]);
                hf.pos += n;
                ret = n;
            } else {
                const u32 n = std::min<u32>(a2, (u32)mem.msSave.size());
                for (u32 i = 0; i < n; ++i) Wr8(a1 + i, mem.msSave[i]);
                ret = n;
            }
            break;
        }
        case HLE_IO_WRITE: {
            if (a0 == 1u) {
                const u32 n = std::min<u32>(a2, (u32)mem.msSave.size());
                for (u32 i = 0; i < n; ++i) mem.msSave[i] = Rd8(a1 + i);
                if (n > 0u) mem.msDirty = true;
                ret = n;
            } else {
                ret = a2;
            }
            break;
        }
        case HLE_IO_LSEEK:
        case HLE_IO_LSEEK32: {
            if (a0 >= 10u && a0 < 18u && romMeta.hostFd[a0 - 10u].open) {
                HostFile& hf = romMeta.hostFd[a0 - 10u];
                const s64 delta = (code == HLE_IO_LSEEK) ? (s64)(((u64)a3 << 32) | (u64)a2) : (s64)(s32)a1;
                const u32 whence = (code == HLE_IO_LSEEK) ? t0 : a2;
                s64 base = 0;
                if (whence == 1u) base = (s64)hf.pos;
                else if (whence == 2u) base = (s64)hf.data.size();
                s64 np = std::clamp<s64>(base + delta, 0, (s64)hf.data.size());
                hf.pos = (size_t)np;
                ret = (u32)np;
                if (code == HLE_IO_LSEEK) cpu.r[3] = (u32)((u64)np >> 32);
            } else {
                ret = 0u;
                if (code == HLE_IO_LSEEK) cpu.r[3] = 0u;
            }
            break;
        }
        case HLE_IO_CLOSE:
            if (a0 >= 10u && a0 < 18u) romMeta.hostFd[a0 - 10u] = HostFile{};
            ret = 0u;
            break;
        case HLE_IO_GETSTAT: {
            ret = 0x80010002u;
            std::string req;
            if (a0) {
                for (u32 k = 0; k < 256u; ++k) {
                    const char c = (char)Rd8(a0 + k);
                    if (c == '\0') break;
                    req.push_back(c);
                }
            }
            for (char& c : req) if (c == '\\') c = '/';
            if (req.rfind("ms0:/PSP/GAME/APP/", 0) == 0) req = req.substr(18);
            else if (req.rfind("ms0:/", 0) == 0) req = req.substr(5);
            while (req.rfind("./", 0) == 0) req = req.substr(2);
            const size_t sep = romPath.find_last_of("/\\");
            if (!req.empty() && req.find("..") == std::string::npos && req.find(':') == std::string::npos &&
                req[0] != '/' && sep != std::string::npos && a1) {
                FILE* hf = FileOpenUTF8((romPath.substr(0, sep + 1) + req).c_str(), "rb");
                if (hf) {
                    std::fseek(hf, 0, SEEK_END);
                    const long sz = std::ftell(hf);
                    std::fclose(hf);
                    for (u32 z = 0; z < 88u; z += 4u) Wr32(a1 + z, 0u);
                    Wr32(a1 + 0u, 0x21FFu);
                    Wr32(a1 + 4u, 0x0020u);
                    Wr32(a1 + 8u, (u32)(sz > 0 ? sz : 0));
                    Wr32(a1 + 12u, 0u);
                    ret = 0u;
                }
            }
            break;
        }
        case HLE_POWER_SET_CLOCK:
            ret = 0u;
            break;
        case HLE_RTC_GET_TICK_RESOLUTION:
            ret = 1000000u;
            break;
        case HLE_RTC_GET_TICK:
            if (a0) {
                const u64 tick = 63940000000000000ull + (u64)frameCount * 16667ull;
                Wr32(a0, (u32)tick); Wr32(a0 + 4u, (u32)(tick >> 32));
            }
            ret = 0u;
            break;
        case HLE_RTC_GET_LOCAL_CLOCK:
            if (a0) {
                Wr16(a0 + 0u, 2027); Wr16(a0 + 2u, 1); Wr16(a0 + 4u, 3);
                Wr16(a0 + 6u, 0); Wr16(a0 + 8u, 0); Wr16(a0 + 10u, (u16)(frameCount / 60u));
                Wr32(a0 + 12u, (frameCount % 60u) * 16667u);
            }
            ret = 0u;
            break;
        case HLE_LIBC_GETTIMEOFDAY:
            if (a0) {
                Wr32(a0 + 0u, 1798934400u + frameCount / 60u);
                Wr32(a0 + 4u, (frameCount % 60u) * 16667u);
            }
            ret = 0u;
            break;
        case HLE_LIBC_TIME: {
            const u32 t = 1798934400u + frameCount / 60u;
            if (a0) Wr32(a0, t);
            ret = t;
            break;
        }
        case HLE_LIBC_CLOCK:
            ret = frameCount * 16667u;
            break;
        case HLE_STDIO_STDIN:  ret = 0u; break;
        case HLE_STDIO_STDOUT: ret = 1u; break;
        case HLE_STDIO_STDERR: ret = 2u; break;
        case HLE_CPU_SUSPEND_INTR: ret = 1u; break;
        case HLE_MT19937_INIT:
            if (a0) Wr32(a0, a1 ? a1 : 0x12345678u);
            ret = 0u;
            break;
        case HLE_MT19937_UINT: {
            u32 s = a0 ? Rd32(a0) : (0x9E3779B9u ^ frameCount);
            if (s == 0u) s = 0x12345678u;
            s ^= s << 13; s ^= s >> 17; s ^= s << 5;
            if (a0) Wr32(a0, s);
            ret = s;
            break;
        }
        case HLE_UTILITY_SAVEDATA_GET_STATUS:
            ret = 3u;
            break;
        case HLE_NOP:
        default:
            ret = 0u;
            break;
    }
    cpu.r[2] = ret;
    if (needResched) {
        // 先完成当前指令的 pc 推进再保存上下文（由调用方 StepCpu 推进后调度更稳妥）
        cpu.r[2] = ret;
    }
}

// ============================================================================
// 6. MIPS32r2 Allegrex + COP1 FPU + VFPU 指令执行器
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
            next += 4u;
            afterNext = next + 4u;
        }
    };

    bool didSyscall = false;
    switch (op) {
        case 0x00u: {
            switch (fn) {
                case 0x00u: if (rd) cpu.r[rd] = cpu.r[rt] << sa; break;
                case 0x02u: if (rd) cpu.r[rd] = (rs == 1u) ? ((cpu.r[rt] >> sa) | (cpu.r[rt] << ((32u - sa) & 31u))) : (cpu.r[rt] >> sa); break;
                case 0x03u: if (rd) cpu.r[rd] = (u32)((s32)cpu.r[rt] >> sa); break;
                case 0x04u: if (rd) cpu.r[rd] = cpu.r[rt] << (cpu.r[rs] & 31u); break;
                case 0x06u: { const u32 s = cpu.r[rs] & 31u; if (rd) cpu.r[rd] = (sa == 1u) ? ((cpu.r[rt] >> s) | (cpu.r[rt] << ((32u - s) & 31u))) : (cpu.r[rt] >> s); break; }
                case 0x07u: if (rd) cpu.r[rd] = (u32)((s32)cpu.r[rt] >> (cpu.r[rs] & 31u)); break;
                case 0x08u: afterNext = cpu.r[rs]; break;
                case 0x09u: { const u32 t = cpu.r[rs]; if (rd) cpu.r[rd] = next + 4u; afterNext = t; break; }
                case 0x0Au: if (cpu.r[rt] == 0u && rd) cpu.r[rd] = cpu.r[rs]; break;
                case 0x0Bu: if (cpu.r[rt] != 0u && rd) cpu.r[rd] = cpu.r[rs]; break;
                case 0x0Cu: HandleSyscall((ins >> 6) & 0xFFFFFu); didSyscall = true; break;
                case 0x0Du: cpu.halted = true; break;
                case 0x0Fu: break;
                case 0x10u: if (rd) cpu.r[rd] = cpu.hi; break;
                case 0x11u: cpu.hi = cpu.r[rs]; break;
                case 0x12u: if (rd) cpu.r[rd] = cpu.lo; break;
                case 0x13u: cpu.lo = cpu.r[rs]; break;
                case 0x16u: if (rd) cpu.r[rd] = Clz32(cpu.r[rs]); break;
                case 0x17u: if (rd) cpu.r[rd] = Clz32(~cpu.r[rs]); break;
                case 0x18u: { const s64 m = (s64)(s32)cpu.r[rs] * (s64)(s32)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)((u64)m >> 32); break; }
                case 0x19u: { const u64 m = (u64)cpu.r[rs] * (u64)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; }
                case 0x1Au: if (cpu.r[rt]) { const s32 a = (s32)cpu.r[rs], b = (s32)cpu.r[rt]; if (!(a == (s32)0x80000000u && b == -1)) { cpu.lo = (u32)(a / b); cpu.hi = (u32)(a % b); } } break;
                case 0x1Bu: if (cpu.r[rt]) { cpu.lo = cpu.r[rs] / cpu.r[rt]; cpu.hi = cpu.r[rs] % cpu.r[rt]; } break;
                case 0x1Cu: { const s64 acc = ((s64)cpu.hi << 32) | (u64)cpu.lo; const s64 m = acc + (s64)(s32)cpu.r[rs] * (s64)(s32)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)((u64)m >> 32); break; }
                case 0x1Du: { const u64 acc = ((u64)cpu.hi << 32) | (u64)cpu.lo; const u64 m = acc + (u64)cpu.r[rs] * (u64)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; }
                case 0x20u: case 0x21u: if (rd) cpu.r[rd] = cpu.r[rs] + cpu.r[rt]; break;
                case 0x22u: case 0x23u: if (rd) cpu.r[rd] = cpu.r[rs] - cpu.r[rt]; break;
                case 0x24u: if (rd) cpu.r[rd] = cpu.r[rs] & cpu.r[rt]; break;
                case 0x25u: if (rd) cpu.r[rd] = cpu.r[rs] | cpu.r[rt]; break;
                case 0x26u: if (rd) cpu.r[rd] = cpu.r[rs] ^ cpu.r[rt]; break;
                case 0x27u: if (rd) cpu.r[rd] = ~(cpu.r[rs] | cpu.r[rt]); break;
                case 0x2Au: if (rd) cpu.r[rd] = ((s32)cpu.r[rs] < (s32)cpu.r[rt]) ? 1u : 0u; break;
                case 0x2Bu: if (rd) cpu.r[rd] = (cpu.r[rs] < cpu.r[rt]) ? 1u : 0u; break;
                case 0x2Cu: if (rd) cpu.r[rd] = (u32)std::max((s32)cpu.r[rs], (s32)cpu.r[rt]); break;
                case 0x2Du: if (rd) cpu.r[rd] = (u32)std::min((s32)cpu.r[rs], (s32)cpu.r[rt]); break;
                case 0x2Eu: { const s64 acc = ((s64)cpu.hi << 32) | (u64)cpu.lo; const s64 m = acc - (s64)(s32)cpu.r[rs] * (s64)(s32)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)((u64)m >> 32); break; }
                case 0x2Fu: { const u64 acc = ((u64)cpu.hi << 32) | (u64)cpu.lo; const u64 m = acc - (u64)cpu.r[rs] * (u64)cpu.r[rt]; cpu.lo = (u32)m; cpu.hi = (u32)(m >> 32); break; }
                default: break;
            }
            break;
        }
        case 0x01u: {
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
        case 0x02u: afterNext = (next & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;
        case 0x03u: cpu.r[31] = next + 4u; afterNext = (next & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;
        case 0x04u: Branch(cpu.r[rs] == cpu.r[rt], false); break;
        case 0x05u: Branch(cpu.r[rs] != cpu.r[rt], false); break;
        case 0x06u: Branch((s32)cpu.r[rs] <= 0, false); break;
        case 0x07u: Branch((s32)cpu.r[rs] > 0, false); break;
        case 0x08u: case 0x09u: if (rt) cpu.r[rt] = cpu.r[rs] + (u32)simm; break;
        case 0x0Au: if (rt) cpu.r[rt] = ((s32)cpu.r[rs] < simm) ? 1u : 0u; break;
        case 0x0Bu: if (rt) cpu.r[rt] = (cpu.r[rs] < (u32)simm) ? 1u : 0u; break;
        case 0x0Cu: if (rt) cpu.r[rt] = cpu.r[rs] & (u32)imm; break;
        case 0x0Du: if (rt) cpu.r[rt] = cpu.r[rs] | (u32)imm; break;
        case 0x0Eu: if (rt) cpu.r[rt] = cpu.r[rs] ^ (u32)imm; break;
        case 0x0Fu: if (rt) cpu.r[rt] = (u32)imm << 16; break;

        case 0x11u: { // COP1 单精度 FPU
            const u32 fs = rd, ft = rt, fd = sa;
            if (rs == 0x00u) { if (rt) cpu.r[rt] = FToU32(cpu.f[fs]); }
            else if (rs == 0x02u) { if (rt) cpu.r[rt] = (fs == 31u) ? cpu.fcr31 : 0u; }
            else if (rs == 0x04u) { cpu.f[fs] = U32ToF(cpu.r[rt]); }
            else if (rs == 0x06u) { if (fs == 31u) cpu.fcr31 = cpu.r[rt]; }
            else if (rs == 0x08u) {
                const bool cc = (cpu.fcr31 & (1u << 23)) != 0u;
                Branch(cc == ((rt & 1u) != 0u), (rt & 2u) != 0u);
            } else if (rs == 0x10u) {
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
                    case 0x24u: cpu.f[fd] = U32ToF((u32)(s32)cpu.f[fs]); break;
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
            } else if (rs == 0x14u && fn == 0x20u) {
                cpu.f[fd] = (float)(s32)FToU32(cpu.f[fs]);
            }
            break;
        }

        case 0x12u: { // COP2 (VFPU MFV / MTV / BVF / BVT)
            if (rs == 0x03u) { // MFV rt, vs
                const int vreg = (int)(ins & 0x7Fu);
                if (rt) cpu.r[rt] = FToU32(VfpuRd(vreg, 0, 1));
            } else if (rs == 0x07u) { // MTV rt, vd
                const int vreg = (int)(ins & 0x7Fu);
                VfpuWr(vreg, 0, 1, U32ToF(cpu.r[rt]));
            } else if (rs == 0x08u) { // BVF / BVT / BVFL / BVTL
                const int ccIdx = (int)((ins >> 18) & 7u);
                const bool cc = (ccIdx < 6) ? (((cpu.vfpuCc >> ccIdx) & 1u) != 0u) : false;
                Branch(cc == ((ins & 0x10000u) != 0u), (ins & 0x20000u) != 0u);
            }
            break;
        }

        case 0x14u: Branch(cpu.r[rs] == cpu.r[rt], true); break;
        case 0x15u: Branch(cpu.r[rs] != cpu.r[rt], true); break;
        case 0x16u: Branch((s32)cpu.r[rs] <= 0, true); break;
        case 0x17u: Branch((s32)cpu.r[rs] > 0, true); break;

        // VFPU 向量指令组
        case 0x18u: case 0x19u: case 0x1Bu: case 0x34u: case 0x37u: case 0x3Cu:
            ExecVfpu(ins);
            break;

        case 0x1Cu: {
            if (fn == 0x02u && rd) cpu.r[rd] = (u32)((s32)cpu.r[rs] * (s32)cpu.r[rt]);
            else if (fn == 0x20u && rd) cpu.r[rd] = Clz32(cpu.r[rs]);
            else if (fn == 0x21u && rd) cpu.r[rd] = Clz32(~cpu.r[rs]);
            break;
        }

        case 0x1Fu: {
            if (fn == 0x00u) {
                const u32 sz = rd + 1u;
                const u32 mask = (sz == 32u) ? 0xFFFFFFFFu : ((1u << sz) - 1u);
                if (rt) cpu.r[rt] = (cpu.r[rs] >> sa) & mask;
            } else if (fn == 0x04u) {
                if (rd >= sa) {
                    const u32 sz = rd - sa + 1u;
                    const u32 mask = (sz == 32u) ? 0xFFFFFFFFu : ((1u << sz) - 1u);
                    if (rt) cpu.r[rt] = (cpu.r[rt] & ~(mask << sa)) | ((cpu.r[rs] & mask) << sa);
                }
            } else if (fn == 0x20u && rd) {
                const u32 v = cpu.r[rt];
                if (sa == 0x02u) cpu.r[rd] = ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
                else if (sa == 0x03u) cpu.r[rd] = ((v >> 24) & 0xFFu) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
                else if (sa == 0x10u) cpu.r[rd] = (u32)(s32)(s8)(v & 0xFFu);
                else if (sa == 0x14u) cpu.r[rd] = BitReverse32(v);
                else if (sa == 0x18u) cpu.r[rd] = (u32)(s32)(s16)(v & 0xFFFFu);
            }
            break;
        }

        case 0x20u: if (rt) cpu.r[rt] = (u32)(s32)(s8)Rd8(cpu.r[rs] + (u32)simm); break;
        case 0x21u: if (rt) cpu.r[rt] = (u32)(s32)(s16)Rd16(cpu.r[rs] + (u32)simm); break;
        case 0x22u: {
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 w = Rd32(a & ~3u);
            const u32 sh = (3u - (a & 3u)) * 8u;
            const u32 mask = (sh == 0u) ? 0u : ((1u << sh) - 1u);
            if (rt) cpu.r[rt] = (cpu.r[rt] & mask) | (w << sh);
            break;
        }
        case 0x23u: if (rt) cpu.r[rt] = Rd32(cpu.r[rs] + (u32)simm); break;
        case 0x24u: if (rt) cpu.r[rt] = (u32)Rd8(cpu.r[rs] + (u32)simm); break;
        case 0x25u: if (rt) cpu.r[rt] = (u32)Rd16(cpu.r[rs] + (u32)simm); break;
        case 0x26u: {
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 w = Rd32(a & ~3u);
            const u32 sh = (a & 3u) * 8u;
            const u32 mask = (sh == 0u) ? 0u : (0xFFFFFFFFu << (32u - sh));
            if (rt) cpu.r[rt] = (cpu.r[rt] & mask) | (w >> sh);
            break;
        }
        case 0x28u: Wr8(cpu.r[rs] + (u32)simm, (u8)cpu.r[rt]); break;
        case 0x29u: Wr16(cpu.r[rs] + (u32)simm, (u16)cpu.r[rt]); break;
        case 0x2Au: {
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 cur = Rd32(a & ~3u);
            const u32 sh = (3u - (a & 3u)) * 8u;
            const u32 keep = (sh == 0u) ? 0u : (0xFFFFFFFFu << (32u - sh));
            Wr32(a & ~3u, (cur & keep) | (cpu.r[rt] >> sh));
            break;
        }
        case 0x2Bu: Wr32(cpu.r[rs] + (u32)simm, cpu.r[rt]); break;
        case 0x2Eu: {
            const u32 a = cpu.r[rs] + (u32)simm;
            const u32 cur = Rd32(a & ~3u);
            const u32 sh = (a & 3u) * 8u;
            const u32 keep = (sh == 0u) ? 0u : ((1u << sh) - 1u);
            Wr32(a & ~3u, (cur & keep) | (cpu.r[rt] << sh));
            break;
        }
        case 0x31u: cpu.f[rt] = U32ToF(Rd32(cpu.r[rs] + (u32)simm)); break;
        case 0x32u: { // LV.S vt, imm14(rs)
            const int vreg = (int)(((ins >> 16) & 0x1Fu) | ((ins & 3u) << 5));
            const s32 off = (s32)(s16)(ins & 0xFFFCu);
            VfpuWr(vreg, 0, 1, U32ToF(Rd32(cpu.r[rs] + (u32)off)));
            break;
        }
        case 0x36u: { // LV.Q vt, imm14(rs)
            const int vreg = (int)(((ins >> 16) & 0x1Fu) | ((ins & 1u) << 5));
            const s32 off = (s32)(s16)(ins & 0xFFFCu);
            const u32 a = cpu.r[rs] + (u32)off;
            for (int k = 0; k < 4; ++k) VfpuWr(vreg, k, 4, U32ToF(Rd32(a + (u32)k * 4u)));
            break;
        }
        case 0x39u: Wr32(cpu.r[rs] + (u32)simm, FToU32(cpu.f[rt])); break;
        case 0x3Au: { // SV.S vt, imm14(rs)
            const int vreg = (int)(((ins >> 16) & 0x1Fu) | ((ins & 3u) << 5));
            const s32 off = (s32)(s16)(ins & 0xFFFCu);
            Wr32(cpu.r[rs] + (u32)off, FToU32(VfpuRd(vreg, 0, 1)));
            break;
        }
        case 0x3Eu: { // SV.Q vt, imm14(rs)
            const int vreg = (int)(((ins >> 16) & 0x1Fu) | ((ins & 1u) << 5));
            const s32 off = (s32)(s16)(ins & 0xFFFCu);
            const u32 a = cpu.r[rs] + (u32)off;
            for (int k = 0; k < 4; ++k) Wr32(a + (u32)k * 4u, FToU32(VfpuRd(vreg, k, 4)));
            break;
        }
        default: break;
    }

    cpu.pc     = next;
    cpu.nextPc = afterNext;
    cpu.cycles++;

    // 若刚执行系统调用改变了线程状态（阻塞/退出/高优先级就绪），立刻切换上下文
    if (didSyscall && !cpu.halted) {
        if (kern.threads[kern.curThread].state != TH_READY) {
            if (!ScheduleNextThread(false)) {
                cpu.vblankWait = true;
            }
        }
    }
}

// ============================================================================
// 7. 主帧循环（60 Hz，支持多线程时间片轮转 + VBlank 唤醒）
// ============================================================================
void PSP::RunFrame()
{
    if (!romMeta.loaded) return;
    WakeWaiters();
    if (kern.threads[kern.curThread].state != TH_READY) {
        ScheduleNextThread(true);
    }
    cpu.vblankWait = false;
    constexpr int kMaxInsnsPerFrame = 250000;
    constexpr int kTimeSlice = 8000;
    int sliceCnt = 0;
    for (int i = 0; i < kMaxInsnsPerFrame && !cpu.halted && !cpu.vblankWait; ++i) {
        if (kern.threads[kern.curThread].state != TH_READY) {
            if (!ScheduleNextThread(true)) break;
        }
        StepCpu();
        if (++sliceCnt >= kTimeSlice) {
            sliceCnt = 0;
            ScheduleNextThread(true);
        }
    }
    PresentDisplay();
    vcount++;
    frameCount++;
}

// ============================================================================
// 8. 稀疏 4 KB 页确定性即时存档与虚拟 Memory Stick 电池存档
// ============================================================================
bool PSP::SerializeState(std::vector<u8>& buf, bool saving)
{
    EnsureMemAllocated();
    if (saving) {
        SaveCurThreadCtx();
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
