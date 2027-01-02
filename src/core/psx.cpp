// ============================================================================
// R991: PS1 R3000A —— 指令执行（MIPS I 子集 + 分支延迟槽）
// ============================================================================
#include "psx.h"
#include "psx_gte.h"
#include "psx_gpu.h"
#include "psx_spu.h"
#include "psx_cd.h"
#include "../common.h"
#include <cstdio>   // R993: LOGI/LOGW
#include <cstdlib>
#include <cctype>
#include <algorithm>

Psx g_psx;

// R1864 / R1866: 512KB 真实 PS1 BIOS 与热引导快照（均在文件静态区，零新增 struct Psx 存档成员）
namespace {
u8   s_psxBios[512u * 1024u] = {};
bool s_psxBiosLoaded = false;

struct PsxBootSnapshot {
    bool valid = false;
    u32  entry = 0;
    u32  gp = 0;
    u32  sp = 0x801FFFF0u;
    u32  taddr = 0;
    std::vector<u8> code;
};
PsxBootSnapshot s_psxBoot;

inline u32 RdLE32Iso(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
std::string UpperAscii(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    for (unsigned char c : s) r.push_back((char)std::toupper(c));
    return r;
}
std::string StripIsoVer(const std::string& s) {
    const size_t sc = s.find(';');
    std::string base = (sc == std::string::npos) ? s : s.substr(0, sc);
    while (!base.empty() && base.back() == '.') base.pop_back();
    return UpperAscii(base);
}
bool HasExtCI(const char* path, const char* ext) {
    if (!path || !ext) return false;
    const size_t pl = strlen(path), el = strlen(ext);
    if (pl < el) return false;
    for (size_t i = 0; i < el; ++i) {
        if (std::tolower((unsigned char)path[pl - el + i]) != std::tolower((unsigned char)ext[i])) return false;
    }
    return true;
}
}

u8 Psx::BiosRd8(u32 off)
{
    return (s_psxBiosLoaded && off < sizeof(s_psxBios)) ? s_psxBios[off] : 0;
}

u16 Psx::BiosRd16(u32 off)
{
    if (!s_psxBiosLoaded || off + 1u >= sizeof(s_psxBios)) return 0;
    const u32 o = off & ~1u;
    return (u16)s_psxBios[o] | ((u16)s_psxBios[o + 1u] << 8);
}

u32 Psx::BiosRd32(u32 off)
{
    if (!s_psxBiosLoaded || off + 3u >= sizeof(s_psxBios)) return 0;
    const u32 o = off & ~3u;
    return (u32)s_psxBios[o] | ((u32)s_psxBios[o + 1u] << 8) |
           ((u32)s_psxBios[o + 2u] << 16) | ((u32)s_psxBios[o + 3u] << 24);
}

bool Psx::LoadBiosFile(const char* path)
{
    if (!path || !path[0]) return false;
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz != (long)sizeof(s_psxBios)) {
        fclose(f);
        return false;
    }
    const size_t got = fread(s_psxBios, 1, sizeof(s_psxBios), f);
    fclose(f);
    s_psxBiosLoaded = (got == sizeof(s_psxBios));
    return s_psxBiosLoaded;
}

bool Psx::HasBios() { return s_psxBiosLoaded; }

void Psx::ClearBios()
{
    memset(s_psxBios, 0, sizeof(s_psxBios));
    s_psxBiosLoaded = false;
}

// R1103: 停机原因名（下标 = haltReason）
const char* const kHaltNames[7] = {
    "none", "opcode", "special", "cop0", "gte-cmd", "gte-move", "cop1-fpu"
};

// 寄存器写：r0 永远保持 0
static inline void SetR(Psx& p, int i, u32 v) { if (i) p.r[i] = v; }

void Psx::Step()
{
    // R992: 取走**上一条**指令留下的加载结果（本条的加载结果留到下一轮）
    const int pendReg = ldReg;
    const u32 pendVal = ldVal;
    ldReg = 0;

    if (__builtin_expect(g_cd.irqDelay > 0, 0)) g_cd.Tick(1);
    if (__builtin_expect(g_cd.irqPending, 0)) RaiseIrq(2);
    if (__builtin_expect((istat & imask) != 0u, 0)) CheckIrq();
    const u32 cur = pc;
    const u32 ins = Fetch(cur);

    // 先推进 pc/npc，分支指令会覆盖 npc —— 于是延迟槽语义自然成立
    pc = npc;
    npc = npc + 4;
    steps++;

    const u32 op  = (ins >> 26) & 0x3F;
    const u32 rs  = (ins >> 21) & 0x1F;
    const u32 rt  = (ins >> 16) & 0x1F;
    const u32 rd  = (ins >> 11) & 0x1F;
    const u32 sa  = (ins >> 6) & 0x1F;
    const u32 fn  = ins & 0x3F;
    const u16 imm = (u16)(ins & 0xFFFF);
    const s32 simm = (s32)(int16_t)imm;

    switch (op) {
    case 0x00:   // SPECIAL
        switch (fn) {
        case 0x00: SetR(*this, rd, r[rt] << sa); break;
        // R1108p: 变长移位（扫描器发现此前未实现，走 default 停机）
        case 0x04: SetR(*this, rd, r[rt] << (r[rs] & 31u)); break;                          // SLLV
        case 0x06: SetR(*this, rd, r[rt] >> (r[rs] & 31u)); break;                          // SRLV
        case 0x07: SetR(*this, rd, (u32)((s32)r[rt] >> (r[rs] & 31u))); break;              // SRAV
        case 0x02: SetR(*this, rd, r[rt] >> sa); break;                       // SRL
        case 0x03: SetR(*this, rd, (u32)((s32)r[rt] >> sa)); break;           // SRA
        case 0x08: npc = r[rs]; break;                                        // JR
        case 0x09: { const u32 t = r[rs]; SetR(*this, rd, pc + 4); npc = t; } break;   // JALR
        case 0x20: SetR(*this, rd, (u32)((s32)r[rs] + (s32)r[rt])); break;    // ADD
        case 0x21: SetR(*this, rd, r[rs] + r[rt]); break;                     // ADDU
        case 0x22: SetR(*this, rd, (u32)((s32)r[rs] - (s32)r[rt])); break;    // SUB
        case 0x23: SetR(*this, rd, r[rs] - r[rt]); break;                     // SUBU
        case 0x24: SetR(*this, rd, r[rs] & r[rt]); break;                     // AND
        case 0x25: SetR(*this, rd, r[rs] | r[rt]); break;                     // OR
        case 0x26: SetR(*this, rd, r[rs] ^ r[rt]); break;                     // XOR
        case 0x27: SetR(*this, rd, ~(r[rs] | r[rt])); break;                  // NOR
        case 0x2A: SetR(*this, rd, ((s32)r[rs] < (s32)r[rt]) ? 1u : 0u); break;   // SLT
        case 0x2B: SetR(*this, rd, (r[rs] < r[rt]) ? 1u : 0u); break;          // SLTU
        case 0x18: { const int64_t t = (int64_t)(s32)r[rs] * (int64_t)(s32)r[rt]; lo = (u32)t; hi = (u32)(t >> 32); } break;   // MULT
        case 0x19: { const uint64_t t = (uint64_t)r[rs] * (uint64_t)r[rt]; lo = (u32)t; hi = (u32)(t >> 32); } break;          // MULTU
        // R1101: DIV/DIVU 的边界
        //   · 除零：LO 置确定值（正数 0xFFFFFFFF / 负数 1），HI = 被除数
        //     —— 真机按 R3000 惯例如此，本项目未在真机验证，见 PSX_NOTES 第十六节
        //   · 溢出：INT_MIN / -1 在 C++ 是未定义行为（x86 直接 #DE 崩宿主），
        //     必须特判成 LO=0x80000000 / HI=0
        case 0x1A: {
            const s32 a = (s32)r[rs], b = (s32)r[rt];
            if (b == 0) { lo = (a >= 0) ? 0xFFFFFFFFu : 1u; hi = (u32)a; }
            else if (a == (s32)0x80000000 && b == -1) { lo = 0x80000000u; hi = 0u; }
            else { lo = (u32)(a / b); hi = (u32)(a % b); }
        } break;                                                              // DIV
        case 0x1B: {
            const u32 a = r[rs], b = r[rt];
            if (b == 0) { lo = 0xFFFFFFFFu; hi = a; }
            else { lo = a / b; hi = a % b; }
        } break;                                                              // DIVU
        case 0x10: SetR(*this, rd, hi); break;                                 // MFHI
        case 0x11: hi = r[rs]; break;                                          // MTHI
        case 0x12: SetR(*this, rd, lo); break;                                 // MFLO
        case 0x13: lo = r[rs]; break;                                          // MTLO
        default: halted = true; haltReason = kHaltSpecial; haltPc = cur; haltIns = ins; break;   // 未实现 → 停机（可观测）
        }
        break;
    case 0x02: npc = (pc & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;   // J
    case 0x03: SetR(*this, 31, pc + 4); npc = (pc & 0xF0000000u) | ((ins & 0x03FFFFFFu) << 2); break;   // JAL
    case 0x04: if (r[rs] == r[rt]) npc = pc + ((u32)simm << 2); break;             // BEQ（R1024b: pc 已是分支+4）
    case 0x05: if (r[rs] != r[rt]) npc = pc + ((u32)simm << 2); break;             // BNE
    case 0x06: if ((s32)r[rs] <= 0) npc = pc + ((u32)simm << 2); break;            // BLEZ
    case 0x07: if ((s32)r[rs] > 0) npc = pc + ((u32)simm << 2); break;             // BGTZ
    case 0x08: SetR(*this, rt, (u32)((s32)r[rs] + simm)); break;               // ADDI
    case 0x09: SetR(*this, rt, r[rs] + (u32)simm); break;                      // ADDIU
    case 0x0A: SetR(*this, rt, ((s32)r[rs] < simm) ? 1u : 0u); break;          // SLTI
    case 0x0B: SetR(*this, rt, (r[rs] < (u32)simm) ? 1u : 0u); break;          // SLTIU
    case 0x0C: SetR(*this, rt, r[rs] & (u32)imm); break;                       // ANDI
    case 0x0D: SetR(*this, rt, r[rs] | (u32)imm); break;                       // ORI
    case 0x0E: SetR(*this, rt, r[rs] ^ (u32)imm); break;                       // XORI
    case 0x0F: SetR(*this, rt, (u32)imm << 16); break;                         // LUI
    // R1004/R1107: COP2 与内存之间的搬运
    //   MFC2 只给低 16 位符号扩展，读全 32 位要靠 LWC2/SWC2。
    //   R1107 前 LWC2 是空实现（把 dr[rt] 赋给自己），指令不报错但什么也没读。
    case 0x32: g_gte.dr[rt] = Rd(r[rs] + (u32)simm); break;                                           // LWC2
    case 0x3A: Wr(r[rs] + (u32)simm, (u32)g_gte.dr[rt]); break;                                       // SWC2
    case 0x20: { const u32 a = PhysAddr(r[rs] + (u32)simm); if (rt) {
        const bool sp = (a >= 0x1F800000u && a < 0x1F800400u);
        const bool io = (a >= 0x1F801000u && a < 0x1F802000u);
        const bool bio = (a >= 0x1FC00000u && a < 0x1FC80000u);
        const u8 b = sp ? ScratchRd8(a - 0x1F800000u)
                        : (io ? (u8)(IoRd(a) & 0xFFu) : (bio ? BiosRd8(a - 0x1FC00000u) : ram[a & 0x1FFFFF]));
        ldReg = (int)rt; ldVal = (u32)(int32_t)(int8_t)b; } } break;   // LB
    case 0x21: { const u32 a = PhysAddr(r[rs] + (u32)simm); if (rt) {
        const bool sp = (a >= 0x1F800000u && a < 0x1F800400u);
        const bool io = (a >= 0x1F801000u && a < 0x1F802000u);
        const bool bio = (a >= 0x1FC00000u && a < 0x1FC80000u);
        const u16 h = sp ? ScratchRd16(a - 0x1F800000u)
                         : (io ? (u16)(IoRd(a) & 0xFFFFu)
                               : (bio ? BiosRd16(a - 0x1FC00000u)
                                      : (u16)(ram[a & 0x1FFFFF] | (ram[(a + 1) & 0x1FFFFF] << 8))));
        ldReg = (int)rt; ldVal = (u32)(int32_t)(int16_t)h; } } break;   // LH
    case 0x23: if (rt) { ldReg = (int)rt; ldVal = Rd(r[rs] + (u32)simm); } break;   // LW
    case 0x24: { const u32 a = PhysAddr(r[rs] + (u32)simm); if (rt) {
        const bool sp = (a >= 0x1F800000u && a < 0x1F800400u);
        const bool io = (a >= 0x1F801000u && a < 0x1F802000u);
        const bool bio = (a >= 0x1FC00000u && a < 0x1FC80000u);
        ldReg = (int)rt;
        ldVal = sp ? (u32)ScratchRd8(a - 0x1F800000u)
                   : (io ? (IoRd(a) & 0xFFu) : (bio ? (u32)BiosRd8(a - 0x1FC00000u) : ram[a & 0x1FFFFF])); } } break;   // LBU
    case 0x25: { const u32 a = PhysAddr(r[rs] + (u32)simm); if (rt) {
        const bool sp = (a >= 0x1F800000u && a < 0x1F800400u);
        const bool io = (a >= 0x1F801000u && a < 0x1F802000u);
        const bool bio = (a >= 0x1FC00000u && a < 0x1FC80000u);
        ldReg = (int)rt;
        ldVal = sp ? (u32)ScratchRd16(a - 0x1F800000u)
                   : (io ? (IoRd(a) & 0xFFFFu)
                         : (bio ? (u32)BiosRd16(a - 0x1FC00000u)
                                : (u32)(ram[a & 0x1FFFFF] | (ram[(a + 1) & 0x1FFFFF] << 8)))); } } break;   // LHU
    // R1102: LWL/LWR —— 非对齐加载（MIPS I 标准指令）
    //   PS1 是**小端**机器，LWL/LWR 的定义随端序变化：下面的表是小端版
    //   小端 LWL(k) == 大端 LWR(3-k)，两者正好互换（见 PSX_NOTES 第十七节）
    case 0x22: { const u32 a = r[rs] + (u32)simm; if (rt) {
        const u32 w = Rd(a & ~3u);
        // R1102j: 同一寄存器的连续 LWL/LWR 必须转发挂起值，否则合并结果被丢掉
        u32 v = (pendReg == (int)rt) ? pendVal : r[rt];
        switch (a & 3u) {
        case 0: v = (v & 0x00FFFFFFu) | (w << 24); break;
        case 1: v = (v & 0x0000FFFFu) | (w << 16); break;
        case 2: v = (v & 0x000000FFu) | (w << 8); break;
        default: v = w; break;
        }
        ldReg = (int)rt; ldVal = v; } } break;                        // LWL（挂起）
    case 0x26: { const u32 a = r[rs] + (u32)simm; if (rt) {
        const u32 w = Rd(a & ~3u);
        u32 v = (pendReg == (int)rt) ? pendVal : r[rt];   // R1102j: 同上
        switch (a & 3u) {
        case 0: v = w; break;
        case 1: v = (v & 0xFF000000u) | (w >> 8); break;
        case 2: v = (v & 0xFFFF0000u) | (w >> 16); break;
        default: v = (v & 0xFFFFFF00u) | (w >> 24); break;
        }
        ldReg = (int)rt; ldVal = v; } } break;                        // LWR（挂起）
    case 0x28: { const u32 a = PhysAddr(r[rs] + (u32)simm);
        if (a >= 0x1F800000u && a < 0x1F800400u) { ScratchWr8(a - 0x1F800000u, (u8)(r[rt] & 0xFFu)); }
        else if (a >= 0x1F801000u && a < 0x1F802000u) { IoWr(a, r[rt] & 0xFFu); }
        else ram[a & 0x1FFFFF] = (u8)(r[rt] & 0xFF); } break;         // SB
    case 0x29: { const u32 a = PhysAddr(r[rs] + (u32)simm);
        if (a >= 0x1F800000u && a < 0x1F800400u) { ScratchWr16(a - 0x1F800000u, (u16)(r[rt] & 0xFFFFu)); }
        else if (a >= 0x1F801000u && a < 0x1F802000u) { IoWr(a, r[rt] & 0xFFFFu); }
        else { ram[a & 0x1FFFFF] = (u8)(r[rt] & 0xFF); ram[(a + 1) & 0x1FFFFF] = (u8)((r[rt] >> 8) & 0xFF); } } break;   // SH
    case 0x2B: Wr(r[rs] + (u32)simm, r[rt]); break;                            // SW
    case 0x12:   // R1004: COP2（GTE）
        if (ins & 0x02000000u) {                     // 命令字（bit25 = 1）
            const u32 cmd = ins & 0x3F;
            switch (cmd) {
            case 0x01: g_gte.Rtps(0); break;         // RTPS
            case 0x06: g_gte.Nclip(); break;         // NCLIP
            case 0x28: g_gte.Sqr(); break;           // SQR
            case 0x2D: g_gte.Avsz3(); break;         // AVSZ3
            case 0x2E: g_gte.Avsz4(); break;         // AVSZ4
            default: halted = true; haltReason = kHaltCop2Cmd; haltPc = cur; haltIns = ins; break;   // 其余命令未实现
            }
        } else if (rs == 0x00) {                     // MFC2
            SetR(*this, rt, (u32)(s32)(s16)(u16)(g_gte.dr[rd] & 0xFFFF));
        } else if (rs == 0x02) {                     // CFC2
            SetR(*this, rt, (u32)(s32)(s16)(u16)(g_gte.cr[rd] & 0xFFFF));
        } else if (rs == 0x04) {                     // MTC2
            g_gte.dr[rd] = r[rt];
        } else if (rs == 0x06) {                     // CTC2
            g_gte.cr[rd] = r[rt];
        } else {
            halted = true; haltReason = kHaltCop2Mv; haltPc = cur; haltIns = ins;
        }
        break;
    case 0x11:   // R1104: COP1（FPU）—— 不做浮点，遇到即停机并记准原因
        halted = true; haltReason = kHaltCop1; haltPc = cur; haltIns = ins;
        break;
    case 0x10:   // COP0（R992）
        {
            static const bool s_psxTrace = (getenv("PSX_TRACE") != nullptr);
            if (__builtin_expect(s_psxTrace && steps < 400, 0)) {
                LOGI("PSX cop0: ins=%08X rs=%u rt=%u rd=%u cop0rd=%08X r6=%08X", ins, rs, rt, rd, cop0[rd], r[6]);
            }
        }
        if (ins & 0x02000000u) {                          // R1026: ERET
            if ((ins & 0x3Fu) == 0x18u) { pc = cop0[14]; npc = pc + 4; }
            else { halted = true; haltReason = kHaltCop0; haltPc = cur; haltIns = ins; }
            break;
        }
        if (rs == 0x00) SetR(*this, rt, cop0[rd]);        // MFC0
        else if (rs == 0x04) cop0[rd] = r[rt];            // MTC0
        else { halted = true; haltReason = kHaltCop0; haltPc = cur; haltIns = ins; }   // 其余 COP0 指令未实现
        break;
    default: halted = true; haltReason = kHaltOpcode; haltPc = cur; haltIns = ins; break;   // 未实现的操作码
    }

    // R992: 加载结果在**本条指令执行完之后**才落地；
    //   于是紧跟 LW 的那条指令读到的仍是旧值（真 R3000A 的行为）。
    if (pendReg) SetR(*this, pendReg, pendVal);
}

void Psx::RunFrameSteps(int budget)
{
    for (int i = 0; i < budget; ++i) {
        Step();
        if (__builtin_expect(halted, 0)) { halted = false; break; }
    }
    VBlank();
}

// ============================================================================
// R996: PS-EXE 装载 —— 头 0x800 字节；0x10 入口、0x18 装入地址、0x1C 长度
//   装载后 PC 指向入口，栈指针设为 0x801FFFF0（PSX 惯例）
// ============================================================================
bool Psx::LoadExeBuffer(const u8* data, size_t size, std::string& err)
{
    if (!data || size < 0x800u) { err = "头不足 0x800 字节"; return false; }
    if (memcmp(data, "PS-X EXE", 8) != 0) { err = "不是 PS-X EXE（缺 magic）"; return false; }
    auto rd32 = [&](int o) { return (u32)data[o] | ((u32)data[o + 1] << 8) | ((u32)data[o + 2] << 16) | ((u32)data[o + 3] << 24); };
    const u32 entry = rd32(0x10);
    const u32 gpVal = rd32(0x14);
    const u32 taddr = rd32(0x18);
    const u32 tsize = rd32(0x1C);
    const u32 spBase = rd32(0x30);
    const u32 spOff  = rd32(0x34);
    if (tsize == 0 || tsize > sizeof(ram)) { err = "长度非法"; return false; }
    const u32 dstOff = taddr & 0x1FFFFFu;
    const size_t avail = size - 0x800u;
    const size_t copyLen = std::min<size_t>({ (size_t)tsize, avail, sizeof(ram) - (size_t)dstOff });
    if (copyLen == 0) { err = "代码段为空"; return false; }
    Reset();
    memset(ram, 0, sizeof(ram));
    memcpy(ram + dstOff, data + 0x800u, copyLen);
    pc = entry;
    npc = entry + 4;
    const u32 spFinal = (spBase != 0u) ? (spBase + spOff) : 0x801FFFF0u;
    const u32 gpFinal = (gpVal != 0u) ? gpVal : 0x801FFFF0u;
    r[29] = spFinal;
    r[28] = gpFinal;

    // R1866: 保存热引导快照，确保 PsxCore::Reset() 不会清零已装载主程序入口
    s_psxBoot.valid = true;
    s_psxBoot.entry = entry;
    s_psxBoot.gp = gpFinal;
    s_psxBoot.sp = spFinal;
    s_psxBoot.taddr = dstOff;
    s_psxBoot.code.assign(data + 0x800u, data + 0x800u + copyLen);
    return true;
}

void Psx::RestoreBootState()
{
    if (!s_psxBoot.valid || s_psxBoot.code.empty()) return;
    if (s_psxBoot.taddr + s_psxBoot.code.size() <= sizeof(ram)) {
        memset(ram, 0, sizeof(ram));
        memcpy(ram + s_psxBoot.taddr, s_psxBoot.code.data(), s_psxBoot.code.size());
    }
    pc = s_psxBoot.entry;
    npc = s_psxBoot.entry + 4;
    r[28] = s_psxBoot.gp;
    r[29] = s_psxBoot.sp;
}

bool Psx::LoadExe(const char* path, std::string& err)
{
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) { err = "打不开文件"; return false; }
    fseek(f, 0, SEEK_END);
    const long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz < 0x800) { fclose(f); err = "头不足 0x800 字节"; return false; }
    std::vector<u8> buf((size_t)fsz);
    const size_t got = fread(buf.data(), 1, (size_t)fsz, f);
    fclose(f);
    return LoadExeBuffer(buf.data(), got, err);
}

// ============================================================================
// R1007: 0x1F801000 段寄存器直通（本轮只有 GPU）
//   GP0 写 0x1F801810、GP1 写 0x1F801814（本轮 GP1 只保存命令字）
//   读 0x1F801810 = GPUREAD（占位 0）；读 0x1F801814 = GPUSTAT
// ============================================================================
// File-static 1KB Scratchpad (0x1F800000-0x1F8003FF) & 128KB Memory Card + SIO0 state.
// Kept out of `struct Psx` so SaveFullState layout remains 100% backward-compatible.
namespace {
constexpr size_t kPsxMemCardSize = 128u * 1024u;
constexpr u32 kPsxMcSectors = 1024u;
u8   s_psxScratch[1024] = {};
u8   s_psxMc[kPsxMemCardSize] = {};
bool s_psxMcInit = false;
bool s_psxMcDirty = false;
u16  s_sioMode = 0;
u16  s_sioCtrl = 0;
u16  s_sioBaud = 0x0088u;
int  s_sioDev = 0;       // 0=idle/pad-default, 1=pad (0x01), 2=memcard (0x81)
u8   s_mcCmd = 0;        // 0x52=Read, 0x57=Write, 0x53=GetID
int  s_mcStep = 0;
u8   s_mcFlag = 0x08u;   // bit3 = directory not read/freshly inserted; cleared after write
u16  s_mcSector = 0;
u8   s_mcMsb = 0;
u8   s_mcLsb = 0;
u8   s_mcXor = 0;
u8   s_mcBuf[128] = {};
u8   s_sioRx = 0xFFu;
bool s_sioRxPending = false;
// Step 3: DualShock 模拟摇杆（0x73 9 字节协议）静态扩展
bool s_dsAnalog = false;
bool s_dsConfig = false;
u8   s_padCmd   = 0x42u;
u8   s_analogLX = 0x80u, s_analogLY = 0x80u, s_analogRX = 0x80u, s_analogRY = 0x80u;

// Step 3: PS1 MDEC 硬件视频解码器（0x1F801820/0x1F801824 + DMA0/DMA1）静态扩展
struct PsxMdecState {
    u8  lumaQt[64] = {};
    u8  chromaQt[64] = {};
    int16_t scaleTbl[64] = {};
    u32 cmd = 0;            // 0=idle, 1=decode, 2=quant, 3=scale
    u32 remWords = 0;
    u32 depth = 2;          // 2=15bpp, 3=24bpp
    bool signedOut = false;
    bool setBit15 = false;
    bool qtHasChroma = false;
    std::vector<u16> inHalfs;
    std::vector<u32> outFifo;
    size_t outPos = 0;

    void Reset() {
        cmd = 0; remWords = 0; depth = 2; signedOut = false; setBit15 = false; qtHasChroma = false;
        inHalfs.clear(); outFifo.clear(); outPos = 0;
        for (int i = 0; i < 64; ++i) { lumaQt[i] = 16; chromaQt[i] = 16; }
        // 标准 MDEC 1D IDCT 缩放表近似初值（可由 Cmd 3 SetScaleTable 覆盖）
        static const int16_t kDefScale[64] = {
            23170, 23170, 23170, 23170, 23170, 23170, 23170, 23170,
            32138, 27245, 18204,  6392, -6392,-18204,-27245,-32138,
            30273, 12539,-12539,-30273,-30273,-12539, 12539, 30273,
            27245, -6392,-32138,-18204, 18204, 32138,  6392,-27245,
            23170,-23170,-23170, 23170, 23170,-23170,-23170, 23170,
            18204,-32138,  6392, 27245,-27245, -6392, 32138,-18204,
            12539,-30273, 30273,-12539,-12539, 30273,-30273, 12539,
             6392,-18204, 27245,-32138, 32138,-27245, 18204, -6392,
        };
        std::memcpy(scaleTbl, kDefScale, sizeof(scaleTbl));
    }
};
PsxMdecState s_mdec;
bool s_mdecInit = false;

void EnsureMdecInit()
{
    if (!s_mdecInit) { s_mdecInit = true; s_mdec.Reset(); }
}

static inline int ClampInt(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static bool MdecDecodeBlock(const std::vector<u16>& src, size_t& pos, const u8 qt[64], int out64[64])
{
    static const u8 kZigZag[64] = {
         0,  1,  8, 16,  9,  2,  3, 10,
        17, 24, 32, 25, 18, 11,  4,  5,
        12, 19, 26, 33, 40, 48, 41, 34,
        27, 20, 13,  6,  7, 14, 21, 28,
        35, 42, 49, 56, 57, 50, 43, 36,
        29, 22, 15, 23, 30, 37, 44, 51,
        58, 59, 52, 45, 38, 31, 39, 46,
        53, 60, 61, 54, 47, 55, 62, 63
    };
    while (pos < src.size() && src[pos] == 0xFE00u) pos++;
    if (pos >= src.size()) return false;

    int blk[64] = {};
    const u16 hdr = src[pos++];
    const int qScale = (hdr >> 10) & 0x3F;
    const int dc = ((int)(hdr & 0x3FFu) << 22) >> 22; // 10-bit signed
    blk[0] = ClampInt(dc * (int)qt[0], -1024, 1023);

    int k = 0;
    while (pos < src.size()) {
        const u16 rle = src[pos++];
        if (rle == 0xFE00u) break;
        k += ((rle >> 10) & 0x3F) + 1;
        if (k >= 64) break;
        const int ac = ((int)(rle & 0x3FFu) << 22) >> 22;
        const int val = (qScale == 0) ? (ac * 2) : ((ac * (int)qt[k] * qScale + 4) / 8);
        blk[kZigZag[k]] = ClampInt(val, -1024, 1023);
    }

    // 两趟可分离 8×8 2D IDCT（直接采用 MDEC scaleTbl）
    int tmp[64] = {};
    for (int x = 0; x < 8; ++x) {
        for (int y = 0; y < 8; ++y) {
            int64_t sum = 0;
            for (int u = 0; u < 8; ++u) sum += (int64_t)blk[u * 8 + x] * (int64_t)s_mdec.scaleTbl[u * 8 + y];
            tmp[y * 8 + x] = (int)((sum + (1 << 15)) >> 16);
        }
    }
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            int64_t sum = 0;
            for (int u = 0; u < 8; ++u) sum += (int64_t)tmp[y * 8 + u] * (int64_t)s_mdec.scaleTbl[u * 8 + x];
            out64[y * 8 + x] = ClampInt((int)((sum + (1 << 15)) >> 16), -128, 127);
        }
    }
    return true;
}

static void MdecRunDecodeBuffer()
{
    size_t pos = 0;
    std::vector<u8> bytes;
    while (pos < s_mdec.inHalfs.size()) {
        int cr[64] = {}, cb[64] = {}, yBlk[4][64] = {};
        if (!MdecDecodeBlock(s_mdec.inHalfs, pos, s_mdec.chromaQt, cr)) break;
        if (!MdecDecodeBlock(s_mdec.inHalfs, pos, s_mdec.chromaQt, cb)) break;
        for (int b = 0; b < 4; ++b) {
            if (!MdecDecodeBlock(s_mdec.inHalfs, pos, s_mdec.lumaQt, yBlk[b])) break;
        }
        // 16×16 宏块 YCbCr -> RGB15 / RGB24 输出
        for (int py = 0; py < 16; ++py) {
            for (int px = 0; px < 16; ++px) {
                const int sub = ((py >> 3) << 1) | (px >> 3);
                const int Y  = yBlk[sub][(py & 7) * 8 + (px & 7)];
                const int Cr = cr[(py >> 1) * 8 + (px >> 1)];
                const int Cb = cb[(py >> 1) * 8 + (px >> 1)];
                int R = ClampInt(Y + ((359 * Cr) >> 8), -128, 127);
                int G = ClampInt(Y - ((88 * Cb + 183 * Cr) >> 8), -128, 127);
                int B = ClampInt(Y + ((454 * Cb) >> 8), -128, 127);
                if (!s_mdec.signedOut) { R += 128; G += 128; B += 128; }
                const u8 r8 = (u8)ClampInt(R, 0, 255);
                const u8 g8 = (u8)ClampInt(G, 0, 255);
                const u8 b8 = (u8)ClampInt(B, 0, 255);
                if (s_mdec.depth == 2u) {
                    const u16 c15 = (u16)(((r8 >> 3) & 31u) | (((g8 >> 3) & 31u) << 5) | (((b8 >> 3) & 31u) << 10) |
                                          (s_mdec.setBit15 ? 0x8000u : 0u));
                    bytes.push_back((u8)(c15 & 0xFFu));
                    bytes.push_back((u8)(c15 >> 8));
                } else {
                    bytes.push_back(r8);
                    bytes.push_back(g8);
                    bytes.push_back(b8);
                }
            }
        }
    }
    s_mdec.outFifo.clear();
    s_mdec.outPos = 0;
    for (size_t i = 0; i + 3 < bytes.size(); i += 4) {
        const u32 w = (u32)bytes[i] | ((u32)bytes[i + 1] << 8) | ((u32)bytes[i + 2] << 16) | ((u32)bytes[i + 3] << 24);
        s_mdec.outFifo.push_back(w);
    }
}

void EnsurePsxMemCardFormatted()
{
    if (s_psxMcInit) return;
    s_psxMcInit = true;
    std::memset(s_psxMc, 0, sizeof(s_psxMc));
    // Standard PS1 Memory Card header sector 0 ("MC" + XOR checksum) and empty directory entries
    s_psxMc[0] = 'M'; s_psxMc[1] = 'C'; s_psxMc[127] = 0x0Eu;
    for (int f = 1; f <= 15; ++f) {
        u8* e = &s_psxMc[f * 128];
        e[0] = 0xA0u; e[8] = 0xFFu; e[9] = 0xFFu; e[127] = 0xA0u;
    }
    for (int b = 16; b <= 35; ++b) {
        u8* e = &s_psxMc[b * 128];
        e[0] = 0xFFu; e[1] = 0xFFu; e[2] = 0xFFu; e[3] = 0xFFu;
        e[8] = 0xFFu; e[9] = 0xFFu;
    }
}
}  // namespace

u8   Psx::ScratchRd8(u32 off)  { return s_psxScratch[off & 0x3FFu]; }
u16  Psx::ScratchRd16(u32 off) {
    const u32 o = off & 0x3FFu;
    return (u16)s_psxScratch[o] | ((u16)s_psxScratch[(o + 1u) & 0x3FFu] << 8);
}
u32  Psx::ScratchRd32(u32 off) {
    const u32 o = off & 0x3FCu;
    return (u32)s_psxScratch[o] | ((u32)s_psxScratch[o + 1u] << 8) |
           ((u32)s_psxScratch[o + 2u] << 16) | ((u32)s_psxScratch[o + 3u] << 24);
}
void Psx::ScratchWr8(u32 off, u8 v) { s_psxScratch[off & 0x3FFu] = v; }
void Psx::ScratchWr16(u32 off, u16 v) {
    const u32 o = off & 0x3FFu;
    s_psxScratch[o] = (u8)(v & 0xFFu);
    s_psxScratch[(o + 1u) & 0x3FFu] = (u8)(v >> 8);
}
void Psx::ScratchWr32(u32 off, u32 v) {
    const u32 o = off & 0x3FCu;
    s_psxScratch[o] = (u8)(v & 0xFFu);
    s_psxScratch[o + 1u] = (u8)((v >> 8) & 0xFFu);
    s_psxScratch[o + 2u] = (u8)((v >> 16) & 0xFFu);
    s_psxScratch[o + 3u] = (u8)((v >> 24) & 0xFFu);
}

void Psx::SioResetState()
{
    std::memset(s_psxScratch, 0, sizeof(s_psxScratch));
    s_sioMode = 0; s_sioCtrl = 0; s_sioBaud = 0x0088u;
    s_sioDev = 0; s_mcCmd = 0; s_mcStep = 0; s_sioRx = 0xFFu; s_sioRxPending = false;
    s_dsAnalog = false; s_dsConfig = false; s_padCmd = 0x42u;
    s_analogLX = s_analogLY = s_analogRX = s_analogRY = 0x80u;
    s_mdecInit = true;
    s_mdec.Reset();
}

void Psx::SetDualShockMode(bool enable) { s_dsAnalog = enable; }
bool Psx::GetDualShockMode() { return s_dsAnalog; }
void Psx::SetAnalogSticks(u8 lx, u8 ly, u8 rx, u8 ry)
{
    s_analogLX = lx; s_analogLY = ly; s_analogRX = rx; s_analogRY = ry;
}

u32 Psx::MdecReadData()
{
    EnsureMdecInit();
    if (s_mdec.outPos < s_mdec.outFifo.size()) return s_mdec.outFifo[s_mdec.outPos++];
    return 0u;
}

u32 Psx::MdecReadStat()
{
    EnsureMdecInit();
    const bool outEmpty = (s_mdec.outPos >= s_mdec.outFifo.size());
    const bool busy     = (s_mdec.remWords > 0u);
    const u32 remField  = (s_mdec.remWords > 0u) ? ((s_mdec.remWords - 1u) & 0xFFFFu) : 0xFFFFu;
    return (outEmpty ? (1u << 31) : 0u) | (busy ? (1u << 27) : 0u) |
           ((s_mdec.depth & 3u) << 25) | (s_mdec.signedOut ? (1u << 24) : 0u) |
           (s_mdec.setBit15 ? (1u << 23) : 0u) | remField;
}

void Psx::MdecWriteCtrl(u32 v)
{
    EnsureMdecInit();
    if (v & 0x80000000u) s_mdec.Reset();
}

void Psx::MdecWriteCmd(u32 v)
{
    EnsureMdecInit();
    if (s_mdec.remWords == 0u) {
        const u32 op = (v >> 29) & 7u;
        s_mdec.depth     = (v >> 27) & 3u;
        s_mdec.signedOut = ((v >> 26) & 1u) != 0u;
        s_mdec.setBit15  = ((v >> 25) & 1u) != 0u;
        if (op == 1u) { // Decode Macroblock
            s_mdec.cmd = 1u;
            s_mdec.remWords = v & 0xFFFFu;
            s_mdec.inHalfs.clear();
            s_mdec.inHalfs.reserve((size_t)s_mdec.remWords * 2u);
        } else if (op == 2u) { // Set Quant Table
            s_mdec.cmd = 2u;
            s_mdec.qtHasChroma = (v & 1u) != 0u;
            s_mdec.remWords = s_mdec.qtHasChroma ? 32u : 16u;
        } else if (op == 3u) { // Set Scale Table
            s_mdec.cmd = 3u;
            s_mdec.remWords = 32u;
        }
        return;
    }

    if (s_mdec.cmd == 1u) {
        s_mdec.inHalfs.push_back((u16)(v & 0xFFFFu));
        s_mdec.inHalfs.push_back((u16)(v >> 16));
        if (--s_mdec.remWords == 0u) {
            MdecRunDecodeBuffer();
            s_mdec.cmd = 0u;
        }
    } else if (s_mdec.cmd == 2u) {
        const u32 total = s_mdec.qtHasChroma ? 32u : 16u;
        const u32 idx = total - s_mdec.remWords;
        for (u32 b = 0; b < 4u; ++b) {
            const u8 byte = (u8)((v >> (b * 8u)) & 0xFFu);
            const u32 pos = idx * 4u + b;
            if (pos < 64u) s_mdec.lumaQt[pos] = byte;
            else if (pos < 128u) s_mdec.chromaQt[pos - 64u] = byte;
        }
        if (--s_mdec.remWords == 0u) s_mdec.cmd = 0u;
    } else if (s_mdec.cmd == 3u) {
        const u32 idx = 32u - s_mdec.remWords;
        if (idx * 2u + 1u < 64u) {
            s_mdec.scaleTbl[idx * 2u + 0u] = (int16_t)(v & 0xFFFFu);
            s_mdec.scaleTbl[idx * 2u + 1u] = (int16_t)(v >> 16);
        }
        if (--s_mdec.remWords == 0u) s_mdec.cmd = 0u;
    }
}

void Psx::MemCardClear()
{
    s_psxMcInit = false;
    EnsurePsxMemCardFormatted();
    s_psxMcDirty = false;
    s_mcFlag = 0x08u;
}
bool Psx::MemCardDirty() { return s_psxMcDirty; }
void Psx::MemCardClearDirty() { s_psxMcDirty = false; }
void Psx::MemCardExport(std::vector<u8>& out)
{
    EnsurePsxMemCardFormatted();
    out.assign(s_psxMc, s_psxMc + kPsxMemCardSize);
}
bool Psx::MemCardImport(const std::vector<u8>& in)
{
    if (in.empty()) return false;
    EnsurePsxMemCardFormatted();
    const size_t n = (in.size() < kPsxMemCardSize) ? in.size() : kPsxMemCardSize;
    std::memcpy(s_psxMc, in.data(), n);
    s_psxMcDirty = false;
    s_mcFlag = 0x08u;
    return true;
}

u8 Psx::SioDataRd()
{
    if (s_sioDev == 2 || s_sioRxPending) {
        s_sioRxPending = false;
        return s_sioRx;
    }
    if (s_dsAnalog) {
        // DualShock 模拟模式 (0x73)：9 字节标准应答 [FF, 73, 5A, padLo, padHi, RX, RY, LX, LY]
        switch (joyStep) {
        case 0: joyStep++; return 0xFFu;
        case 1: joyStep++; return s_dsConfig ? 0xF3u : 0x73u;
        case 2: joyStep++; return 0x5Au;
        case 3: joyStep++; return (u8)(padLo & 0xFFu);
        case 4: joyStep++; return (u8)(padHi & 0xFFu);
        case 5: joyStep++; return s_analogRX;
        case 6: joyStep++; return s_analogRY;
        case 7: joyStep++; return s_analogLX;
        case 8: joyStep = 0; return s_analogLY;
        default: joyStep = 0; return 0xFFu;
        }
    }
    switch (joyStep) {
    case 0: joyStep++; return 0xFF;
    case 1: joyStep++; return 0x41;                // 数字手柄 ID 低
    case 2: joyStep++; return 0x5A;                // 数字手柄 ID 高
    case 3: joyStep++; return (u8)(padLo & 0xFF);  // 按键低（低有效）
    case 4: joyStep = 0; return (u8)(padHi & 0xFF);
    default: joyStep = 0; return 0xFF;
    }
}

void Psx::SioDataWr(u8 v)
{
    EnsurePsxMemCardFormatted();
    if (s_sioDev == 0) {
        if (v == 0x81u) {
            s_sioDev = 2;
            s_mcCmd = 0;
            s_mcStep = 0;
            s_sioRx = 0xFFu;
            s_sioRxPending = true;
            return;
        }
        // Standard controller address (0x01) or DualShock config commands (0x43/0x44)
        if (v == 0x01u) {
            joyStep = 0;
            s_padCmd = 0x42u;
        } else if (joyStep == 1 && (v == 0x42u || v == 0x43u || v == 0x44u)) {
            s_padCmd = v;
        } else if (joyStep == 3) {
            if (s_padCmd == 0x43u) s_dsConfig = (v != 0u);
            else if (s_padCmd == 0x44u && s_dsConfig) s_dsAnalog = (v != 0u);
        } else if (joyStep == 0) {
            joyStep = 0;
        }
        s_sioDev = 0;
        s_sioRxPending = false;
        return;
    }
    if (s_sioDev == 2) {
        // PS1 Memory Card protocol (address 0x81)
        if (s_mcStep == 0) {
            s_mcCmd = v;
            s_mcStep = 1;
            s_sioRx = s_mcFlag;
            s_sioRxPending = true;
            if (v != 0x52u && v != 0x57u && v != 0x53u) {
                s_sioDev = 0;
                s_sioRx = 0xFFu;
            }
            return;
        }
        if (s_mcCmd == 0x53u) {  // GetID
            static const u8 kIdSeq[] = { 0x5Au, 0x5Du, 0x5Cu, 0x5Du, 0x04u, 0x00u, 0x00u, 0x80u };
            const int idx = s_mcStep - 1;
            if (idx >= 0 && idx < 8) {
                s_sioRx = kIdSeq[idx];
                s_mcStep++;
                if (s_mcStep > 8) s_sioDev = 0;
            } else {
                s_sioRx = 0xFFu;
                s_sioDev = 0;
            }
            s_sioRxPending = true;
            return;
        }
        if (s_mcCmd == 0x52u) {  // Read 128-byte sector
            if (s_mcStep == 1)      { s_sioRx = 0x5Au; }
            else if (s_mcStep == 2) { s_sioRx = 0x5Du; }
            else if (s_mcStep == 3) { s_mcMsb = v; s_sioRx = 0x00u; }
            else if (s_mcStep == 4) { s_mcLsb = v; s_mcSector = (u16)(((u16)s_mcMsb << 8) | s_mcLsb); s_sioRx = 0x5Cu; }
            else if (s_mcStep == 5) { s_sioRx = 0x5Du; }
            else if (s_mcStep == 6) { s_sioRx = s_mcMsb; s_mcXor = (u8)(s_mcMsb ^ s_mcLsb); }
            else if (s_mcStep == 7) { s_sioRx = s_mcLsb; }
            else if (s_mcStep >= 8 && s_mcStep < 136) {
                const int bIdx = s_mcStep - 8;
                const u8 b = (s_mcSector < kPsxMcSectors) ? s_psxMc[(size_t)s_mcSector * 128u + (size_t)bIdx] : 0xFFu;
                s_mcXor ^= b;
                s_sioRx = b;
            } else if (s_mcStep == 136) {
                s_sioRx = s_mcXor;
            } else {
                s_sioRx = (s_mcSector < kPsxMcSectors) ? 0x47u : 0xFFu;
                s_sioDev = 0;
            }
            s_mcStep++;
            s_sioRxPending = true;
            return;
        }
        if (s_mcCmd == 0x57u) {  // Write 128-byte sector
            if (s_mcStep == 1)      { s_sioRx = 0x5Au; }
            else if (s_mcStep == 2) { s_sioRx = 0x5Du; }
            else if (s_mcStep == 3) { s_mcMsb = v; s_sioRx = 0x00u; }
            else if (s_mcStep == 4) { s_mcLsb = v; s_mcSector = (u16)(((u16)s_mcMsb << 8) | s_mcLsb); s_mcXor = (u8)(s_mcMsb ^ s_mcLsb); s_sioRx = 0x00u; }
            else if (s_mcStep >= 5 && s_mcStep < 133) {
                const int bIdx = s_mcStep - 5;
                s_mcBuf[bIdx] = v;
                s_mcXor ^= v;
                s_sioRx = 0x00u;
            } else if (s_mcStep == 133) {
                s_mcBuf[0] = s_mcBuf[0]; // checksum received in v
                const bool chkOk = (v == s_mcXor);
                if (chkOk && s_mcSector < kPsxMcSectors) {
                    std::memcpy(&s_psxMc[(size_t)s_mcSector * 128u], s_mcBuf, 128u);
                    s_psxMcDirty = true;
                    s_mcFlag = 0x00u;
                }
                s_sioRx = 0x5Cu;
                s_mcXor = chkOk ? 1u : 0u;
            } else if (s_mcStep == 134) {
                s_sioRx = 0x5Du;
            } else {
                s_sioRx = (s_mcSector >= kPsxMcSectors) ? 0xFFu : (s_mcXor ? 0x47u : 0x4Eu);
                s_sioDev = 0;
            }
            s_mcStep++;
            s_sioRxPending = true;
            return;
        }
    }
}

u32 Psx::IoRd(u32 a)
{
    // R1022: DMA 通道寄存器回读
    if (a >= 0x1F801080u && a < 0x1F801100u) {
        const u32 off = a - 0x1F801080u;
        const int ch = (int)(off / 0x10);
        const u32 reg = off % 0x10;
        if (ch < 7) {
            if (reg == 0) return dmaMadr[ch];
            if (reg == 4) return dmaBcr[ch];
            if (reg == 8) return dmaChcr[ch];
        }
    }
    if (a == 0x1F801070u) return istat;
    if (a == 0x1F801074u) return imask;
    if (a >= 0x1F801100u && a < 0x1F801130u) {
        const int t = (int)((a - 0x1F801100u) / 0x10);
        const u32 r = (a - 0x1F801100u) % 0x10;
        if (t < 3) { if (r == 0) return timers[t].counter; if (r == 4) return timers[t].mode; if (r == 8) return timers[t].target; }
    }
    // SIO0 controller & memory card registers
    if (a == 0x1F801040u) return (u32)JoyDataRd();
    if (a == 0x1F801044u) return 0x0005u | (s_sioDev == 2 ? 0x0080u : 0u);  // TX ready + RX non-empty + ACK
    if (a == 0x1F801048u) return (u32)s_sioMode;
    if (a == 0x1F80104Au) return (u32)s_sioCtrl;
    if (a == 0x1F80104Eu) return (u32)s_sioBaud;
    if (a >= 0x1F801800u && a < 0x1F801804u) return g_cd.RegRd(a - 0x1F801800u);   // R1031
    if (a == 0x1F801DAAu) return g_spu.cnt;      // R1027: SPUCNT
    if (a == 0x1F801DAEu) return g_spu.stat;     // SPUSTAT
    if (a == 0x1F8010F0u) return dpcr;
    if (a == 0x1F8010F4u) return dicr;
    if (a == 0x1F801810u) return g_gpu.ReadGpuRead();       // R1871: GPUREAD（支持 GP0 0xC0 读回）
    if (a == 0x1F801814u) return 0x14802000u;             // GPUSTAT 的 DMA/就绪位
    if (a == 0x1F801820u) return MdecReadData();          // Step 3: MDEC0 数据输出口
    if (a == 0x1F801824u) return MdecReadStat();          // Step 3: MDEC1 状态寄存器
    return 0;
}

void Psx::IoWr(u32 a, u32 v)
{
    if (a == 0x1F801810u) {
        // R1021/R1871: 仅在空闲命令边界且低 24 位非零时走旧快捷链表 DMA；
        // 标准 GP0(0xA0000000) 及 VRAM 上传像素流直通 g_gpu.Gp0()
        if (!g_gpu.IsVramWriteActive() && g_gpu.n == 0 &&
            (v >> 24) == 0xA0u && (v & 0x00FFFFFFu) != 0u) {
            GpuDmaList(v & 0xFFFFFCu);
            return;
        }
        g_gpu.Gp0(v);
        return;
    }   // GP0
    if (a == 0x1F801814u) {
        g_gpu.gp1 = v;
        // R1116: GP1(0x08) 的 bit4 选择 24bit 显示（已核实）；
        //        3 字节在 VRAM 中的排列未核实，故只记录不渲染（见 tools/ref/psx_gpu_ref.md）
        if (((v >> 24) & 0xFFu) == 0x08u) g_gpu.displayDepth24 = (v >> 4) & 0x01u;
        return;
    }   // GP1
    if (a == 0x1F801820u) { MdecWriteCmd(v); return; }    // Step 3: MDEC0 命令/数据入口
    if (a == 0x1F801824u) { MdecWriteCtrl(v); return; }   // Step 3: MDEC1 复位/控制口

    // R1022: DMA 通道寄存器写入；CHCR 的 bit24 是启动位
    if (a >= 0x1F801080u && a < 0x1F801100u) {
        const u32 off = a - 0x1F801080u;
        const int ch = (int)(off / 0x10);
        const u32 reg = off % 0x10;
        if (ch < 7) {
            if (reg == 0) { dmaMadr[ch] = v & 0x00FFFFFFu; return; }
            if (reg == 4) { dmaBcr[ch] = v; return; }
            if (reg == 8) {
                dmaChcr[ch] = v;
                if (v & 0x01000000u) DmaStart(ch);
                return;
            }
        }
        return;
    }
    // R1023: I_STAT 写 1 清标志；I_MASK 直接覆盖
    if (a == 0x1F801070u) { istat &= ~v; return; }
    if (a == 0x1F801074u) { imask = v; return; }
    if (a >= 0x1F801100u && a < 0x1F801130u) {
        const int t = (int)((a - 0x1F801100u) / 0x10);
        const u32 r = (a - 0x1F801100u) % 0x10;
        if (t < 3) {
            if (r == 0) { timers[t].counter = v; return; }
            if (r == 4) { timers[t].mode = v; return; }
            if (r == 8) { timers[t].target = v; return; }
        }
    }
    if (a == 0x1F801040u) { JoyDataWr((u8)(v & 0xFF)); return; }
    if (a == 0x1F801048u) { s_sioMode = (u16)(v & 0xFFFFu); return; }
    if (a == 0x1F80104Au) {
        s_sioCtrl = (u16)(v & 0xFFFFu);
        if ((s_sioCtrl & 0x0040u) || !(s_sioCtrl & 0x0002u)) {
            // Reset or deselect JOYn: terminate current SIO0 packet cleanly
            s_sioDev = 0; s_mcStep = 0; s_mcCmd = 0; s_sioRxPending = false; joyStep = 0;
        }
        return;
    }
    if (a == 0x1F80104Eu) { s_sioBaud = (u16)(v & 0xFFFFu); return; }
    if (a >= 0x1F801800u && a < 0x1F801804u) { g_cd.RegWr(a - 0x1F801800u, (u8)(v & 0xFF)); return; }   // R1031: CD-ROM
    // R1113: SPU 传输寄存器 —— 客机把 ADPCM 数据搬进声音 RAM 的正规路径
    //   0x1F801DA6 = 传输地址（以 8 字节为单位）
    //   0x1F801DA8 = 传输数据（写一个字，地址自动 +2）
    if (a == 0x1F801DA6u) { g_spu.transferAddr = (v & 0xFFFFu) * 8u; return; }
    if (a == 0x1F801DA8u) {
        const u32 t = g_spu.transferAddr & 0x7FFFFu;
        g_spu.ram[t] = (u8)(v & 0xFF);
        g_spu.ram[(t + 1) & 0x7FFFFu] = (u8)((v >> 8) & 0xFF);
        g_spu.transferAddr = (g_spu.transferAddr + 2u) & 0x7FFFFu;
        return;
    }
    if (a == 0x1F801DAAu) { g_spu.cnt = v; return; }   // SPUCNT
    if (a >= 0x1F801C00u && a < 0x1F801E00u) { g_spu.RegWr(a - 0x1F801C00u, v); return; }   // R1029: 声部寄存器
    if (a == 0x1F801DAAu) { g_spu.cnt = v & 0xFFFFu; return; }
    if (a == 0x1F801DAEu) { g_spu.stat = v & 0xFFFFu; return; }
    if (a == 0x1F8010F0u) { dpcr = v; return; }
    if (a == 0x1F8010F4u) { dicr = v; return; }
}

// ============================================================================
// R1021: GPU 链表 DMA
//   每个节点：bits 24-31 = 后续命令字数，bits 0-23 = 下一个节点地址
//   结束标记：0xFFFFFF；这里额外加节点上限，避免坏链表把模拟器拖死
// ============================================================================
int Psx::GpuDmaList(u32 addr)
{
    int nodes = 0;
    while (nodes < 10000) {
        if (addr == 0xFFFFFFu || addr == 0xFFFFFEu) break;   // 结束标记
        const u32 header = Rd(addr);
        const u32 count = (header >> 24) & 0xFF;
        const u32 next = header & 0xFFFFFFu;
        for (u32 i = 0; i < count; i++) g_gpu.Gp0(Rd(addr + 4 + i * 4));
        nodes++;
        if (next == 0xFFFFFFu || next == 0xFFFFFEu) break;   // 本节点是最后一段
        addr = next & 0xFFFFFCu;
    }
    g_gpu.FlushDeferred();   // R1036
    return nodes;
}

// ============================================================================
// R1022: 启动一个 DMA 通道
//   本轮只实现通道 2（GPU）：同步模式 2 = 链表，模式 0/1 = 按 BCR 逐字搬
// ============================================================================
void Psx::DmaStart(int ch)
{
    if (ch == 0) {
        // Step 3: DMA 通道 0（RAM -> MDECin）
        const u32 madr = dmaMadr[ch] & 0x001FFFFCu;
        const u32 bs = dmaBcr[ch] & 0xFFFFu;
        const u32 ba = (dmaBcr[ch] >> 16) & 0xFFFFu;
        const u32 words = std::min<u32>((bs ? bs : 1u) * (ba ? ba : 1u), 65536u);
        for (u32 i = 0; i < words; ++i) MdecWriteCmd(Rd((madr + i * 4u) & 0x001FFFFCu));
        dmaChcr[ch] &= ~0x01000000u;
        return;
    }
    if (ch == 1) {
        // Step 3: DMA 通道 1（MDECout -> RAM）
        const u32 madr = dmaMadr[ch] & 0x001FFFFCu;
        const u32 bs = dmaBcr[ch] & 0xFFFFu;
        const u32 ba = (dmaBcr[ch] >> 16) & 0xFFFFu;
        const u32 words = std::min<u32>((bs ? bs : 1u) * (ba ? ba : 1u), 65536u);
        for (u32 i = 0; i < words; ++i) {
            const u32 w = MdecReadData();
            const u32 o = (madr + i * 4u) & 0x001FFFFCu;
            ram[o] = (u8)(w & 0xFFu); ram[o + 1] = (u8)((w >> 8) & 0xFFu);
            ram[o + 2] = (u8)((w >> 16) & 0xFFu); ram[o + 3] = (u8)((w >> 24) & 0xFFu);
        }
        dmaChcr[ch] &= ~0x01000000u;
        return;
    }
    if (ch == 3) {
        // R1866: DMA 通道 3（CDROM -> PS1 主存 2MB RAM）
        const u32 madr = dmaMadr[ch] & 0x001FFFFCu;
        const u32 sync = (dmaChcr[ch] >> 9) & 3u;
        const u32 lo = dmaBcr[ch] & 0xFFFFu;
        const u32 hi = (dmaBcr[ch] >> 16) & 0xFFFFu;
        u32 words = (sync == 0u) ? (lo ? lo : 512u) : ((lo ? lo : 1u) * (hi ? hi : 1u));
        if (words > 65536u) words = 65536u;
        u32 addr = madr;
        for (u32 i = 0; i < words; ++i) {
            const u32 w = Cd::ReadDataWord();
            const u32 o = addr & 0x001FFFFCu;
            ram[o]     = (u8)(w & 0xFFu);
            ram[o + 1] = (u8)((w >> 8) & 0xFFu);
            ram[o + 2] = (u8)((w >> 16) & 0xFFu);
            ram[o + 3] = (u8)((w >> 24) & 0xFFu);
            addr += 4u;
        }
        dmaChcr[ch] &= ~0x01000000u;
        return;
    }
    if (ch != 2) return;                       // 其余通道先只记录寄存器
    const u32 madr = dmaMadr[ch] & 0x00FFFFFCu;
    const u32 sync = (dmaChcr[ch] >> 9) & 3;
    if (sync == 2) {
        GpuDmaList(madr);                      // R1022b: sync=2 才是链表模式
    } else {
        const u32 blocks = dmaBcr[ch] & 0xFFFF;
        const u32 words = (dmaBcr[ch] >> 16) & 0xFFFF;
        u32 addr = madr;
        for (u32 b = 0; b < (blocks ? blocks : 1); b++)
            for (u32 i = 0; i < words; i++, addr += 4) g_gpu.Gp0(Rd(addr));
    }
    dmaChcr[ch] &= ~0x01000000u;               // 传输完成后启动位自清
}

// ============================================================================
// R1023: 中断 → 异常
//   SR(COP0[12]) 的 bit0 = IEc；命中后 PC 跳到 0x80000080 的通用异常向量，
//   EPC 记录被打断的地址，CAUSE 低 5 位填异常码 0（中断），并清掉挂起标志。
// ============================================================================
void Psx::CheckIrq()
{
    if (!IrqPending()) return;
    if ((cop0[12] & 0x1u) == 0) return;          // 中断总开关（IEc）关着

    // R1132: CPU 侧屏蔽位 —— SR 的 bit8–15 与 Cause 的 IP 位（bit8–15）相与。
    //   之前只查 IEc，等于假设 SR 屏蔽位全开，是不完整模型。
    const u32 ctrl = istat & imask;                 // 控制器允许的源
    const u32 cpuMask = (cop0[12] >> 8) & 0xFFu;    // SR 屏蔽位
    const u32 ips = (cop0[13] >> 8) & 0xFFu;        // Cause 里挂起的源
    const u32 taken = ctrl & cpuMask & ips;
    if (taken == 0u) return;                        // 屏蔽位没开 → 不进异常

    cop0[14] = pc;                                // EPC
    cop0[13] = (cop0[13] & ~0x7Cu);               // ExcCode = 0（中断）
    pc = 0x80000080u;
    npc = pc + 4;
    // 只清**真正被服务**的位（原来清 ~imask，会连带清掉没被服务的源）
    istat &= ~taken;
    cop0[13] &= ~(taken << 8);
    exceptions++;
}

// ============================================================================
// R1866: Cue Sheet 解析 + ISO9660 文件提取 + SYSTEM.CNF 启动项解析
// ============================================================================
bool Psx::ParseCuePrimaryFile(const char* cuePath, std::string& outBinPath, std::string& err)
{
    outBinPath.clear();
    if (!cuePath || !cuePath[0]) { err = ".cue 路径为空"; return false; }
    FILE* f = FileOpenUTF8(cuePath, "rb");
    if (!f) { err = "打不开 .cue 描述文件"; return false; }
    fseek(f, 0, SEEK_END);
    const long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 256 * 1024) { fclose(f); err = ".cue 文件体积异常"; return false; }
    std::string txt((size_t)sz, '\0');
    const size_t got = fread(&txt[0], 1, (size_t)sz, f);
    fclose(f);
    txt.resize(got);

    std::string refFile;
    size_t pos = 0;
    while (pos < txt.size()) {
        size_t eol = txt.find('\n', pos);
        if (eol == std::string::npos) eol = txt.size();
        std::string line = txt.substr(pos, eol - pos);
        pos = eol + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t s = 0;
        while (s < line.size() && (line[s] == ' ' || line[s] == '\t')) ++s;
        if (s + 5u <= line.size() && UpperAscii(line.substr(s, 5u)) == "FILE ") {
            size_t p = s + 5u;
            while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) ++p;
            if (p < line.size() && line[p] == '"') {
                const size_t q = line.find('"', p + 1u);
                if (q != std::string::npos && q > p + 1u) {
                    refFile = line.substr(p + 1u, q - p - 1u);
                    break;
                }
            } else if (p < line.size()) {
                size_t sp = line.find_first_of(" \t", p);
                refFile = (sp == std::string::npos) ? line.substr(p) : line.substr(p, sp - p);
                if (!refFile.empty()) break;
            }
        }
    }
    if (refFile.empty()) { err = ".cue 缺少有效的 FILE 轨道声明"; return false; }

    std::replace(refFile.begin(), refFile.end(), '\\', '/');
    // 绝对路径直接使用，否则相对 .cue 所在目录拼接
    const bool isAbs = (refFile.size() >= 2 && refFile[1] == ':') || (!refFile.empty() && (refFile[0] == '/' || refFile[0] == '\\'));
    if (isAbs) {
        outBinPath = refFile;
    } else {
        std::string dir(cuePath);
        const size_t slash = dir.find_last_of("/\\");
        if (slash != std::string::npos) outBinPath = dir.substr(0, slash + 1u) + refFile;
        else outBinPath = refFile;
    }
    return true;
}

bool Psx::ExtractIso9660File(const u8* iso, size_t isoSize, const std::string& pathInIso, std::vector<u8>& out)
{
    out.clear();
    if (!iso || isoSize < 17u * 2048u || pathInIso.empty()) return false;
    const u8* pvd = iso + 16u * 2048u;
    if (pvd[0] != 1u || memcmp(pvd + 1, "CD001", 5) != 0) return false;

    const u8* rootRec = pvd + 156u;
    if (rootRec[0] < 34u) return false;
    u32 curLba  = RdLE32Iso(rootRec + 2u);
    u32 curSize = RdLE32Iso(rootRec + 10u);

    // 拆分路径段（忽略前导/重复分隔符）
    std::vector<std::string> segs;
    size_t p = 0;
    while (p < pathInIso.size()) {
        while (p < pathInIso.size() && (pathInIso[p] == '/' || pathInIso[p] == '\\')) ++p;
        if (p >= pathInIso.size()) break;
        size_t q = pathInIso.find_first_of("/\\", p);
        if (q == std::string::npos) q = pathInIso.size();
        std::string seg = StripIsoVer(pathInIso.substr(p, q - p));
        if (!seg.empty()) segs.push_back(seg);
        p = q;
    }
    if (segs.empty() || segs.size() > 12u) return false;

    for (size_t depth = 0; depth < segs.size(); ++depth) {
        const bool wantDir = (depth + 1u < segs.size());
        const u64 dirOff = (u64)curLba * 2048ull;
        if (curSize == 0 || dirOff >= isoSize) return false;
        const size_t dirAvail = (size_t)std::min<u64>(curSize, isoSize - dirOff);
        const u8* dirBase = iso + (size_t)dirOff;

        bool found = false;
        size_t pos = 0;
        while (pos < dirAvail) {
            const u8 recLen = dirBase[pos];
            if (recLen == 0u) {
                // ISO9660 规范：遇到 0 跳到下一个 2048B 扇区边界
                const size_t nextSec = ((pos / 2048u) + 1u) * 2048u;
                if (nextSec <= pos) break;
                pos = nextSec;
                continue;
            }
            if (recLen < 33u || pos + recLen > dirAvail) break;
            const u8 flags = dirBase[pos + 25u];
            const u8 nameLen = dirBase[pos + 32u];
            if (33u + (size_t)nameLen <= recLen && nameLen > 0u) {
                const bool isDir = (flags & 0x02u) != 0u;
                std::string nm((const char*)(dirBase + pos + 33u), (size_t)nameLen);
                if (StripIsoVer(nm) == segs[depth] && isDir == wantDir) {
                    curLba  = RdLE32Iso(dirBase + pos + 2u);
                    curSize = RdLE32Iso(dirBase + pos + 10u);
                    found = true;
                    break;
                }
            }
            pos += recLen;
        }
        if (!found) return false;
    }

    const u64 fileOff = (u64)curLba * 2048ull;
    if (curSize == 0u || fileOff >= isoSize || curSize > isoSize - fileOff || curSize > 64u * 1024u * 1024u) {
        return false;
    }
    out.assign(iso + (size_t)fileOff, iso + (size_t)fileOff + curSize);
    return true;
}

bool Psx::ParseSystemCnfBootPath(const u8* data, size_t size, std::string& outBootPath)
{
    outBootPath.clear();
    if (!data || size == 0) return false;
    std::string txt((const char*)data, std::min<size_t>(size, 8192u));
    size_t pos = 0;
    while (pos < txt.size()) {
        size_t eol = txt.find('\n', pos);
        if (eol == std::string::npos) eol = txt.size();
        std::string line = txt.substr(pos, eol - pos);
        pos = eol + 1;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        while (!key.empty() && std::isspace((unsigned char)key.front())) key.erase(key.begin());
        while (!key.empty() && std::isspace((unsigned char)key.back())) key.pop_back();
        if (UpperAscii(key) != "BOOT") continue;
        std::string val = line.substr(eq + 1u);
        while (!val.empty() && std::isspace((unsigned char)val.front())) val.erase(val.begin());
        while (!val.empty() && std::isspace((unsigned char)val.back())) val.pop_back();
        const std::string up = UpperAscii(val);
        if (up.rfind("CDROM0:", 0) == 0) val = val.substr(7u);
        else if (up.rfind("CDROM:", 0) == 0) val = val.substr(6u);
        while (!val.empty() && (val.front() == '\\' || val.front() == '/')) val.erase(val.begin());
        const size_t sc = val.find(';');
        if (sc != std::string::npos) val.resize(sc);
        while (!val.empty() && std::isspace((unsigned char)val.back())) val.pop_back();
        if (!val.empty()) {
            outBootPath = val;
            return true;
        }
    }
    return false;
}

// ============================================================================
// R1032 / R1864 / R1866: 装一张 .iso / 2352B .bin / .cue 镜像到 CD-ROM 并自动引导主程序
// ============================================================================
bool Psx::LoadCdImage(const char* path, std::string& err)
{
    std::string imgPath = path ? std::string(path) : std::string();
    if (HasExtCI(imgPath.c_str(), ".cue")) {
        std::string resolved;
        if (!ParseCuePrimaryFile(imgPath.c_str(), resolved, err)) return false;
        imgPath = resolved;
    }
    FILE* f = FileOpenUTF8(imgPath.c_str(), "rb");
    if (!f) { err = "打不开镜像"; return false; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); err = "镜像为空"; return false; }
    std::vector<u8> buf((size_t)size);
    const size_t got = fread(buf.data(), 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { err = "读取不完整"; return false; }
    // R1864: 自动识别 2352B 原始 CD-ROM .bin 镜像（12B Sync 头 00 FF*10 00），提取纯 2048B ISO 扇区给 CD-ROM 驱动
    static const u8 kCdSync12[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    if (buf.size() >= 2352u && (buf.size() % 2352u) == 0u && memcmp(buf.data(), kCdSync12, 12) == 0) {
        const size_t nsec = buf.size() / 2352u;
        std::vector<u8> iso;
        iso.reserve(nsec * 2048u);
        for (size_t s = 0; s < nsec; ++s) {
            const u8* sec = buf.data() + s * 2352u;
            const size_t off = (sec[15] == 2u) ? 24u : 16u;
            iso.insert(iso.end(), sec + off, sec + off + 2048u);
        }
        buf.swap(iso);
    }
    g_cd.Reset();
    g_cd.SetImage(buf.data(), buf.size());
    s_psxBoot.valid = false;

    // R1866: 自动探测 ISO9660 SYSTEM.CNF / PSX.EXE 并直接热引导主程序（无 ISO9660 的合成测试盘静默跳过保兼容）
    std::vector<u8> sysCnf, exeBuf;
    std::string bootPath;
    if (ExtractIso9660File(buf.data(), buf.size(), "SYSTEM.CNF", sysCnf) &&
        ParseSystemCnfBootPath(sysCnf.data(), sysCnf.size(), bootPath) &&
        ExtractIso9660File(buf.data(), buf.size(), bootPath, exeBuf)) {
        std::string exeErr;
        if (LoadExeBuffer(exeBuf.data(), exeBuf.size(), exeErr)) {
            LOGI("PS1 ISO9660 自动引导成功: %s (PC=%08X, %u B)", bootPath.c_str(), pc, (unsigned)exeBuf.size());
        }
    } else if (ExtractIso9660File(buf.data(), buf.size(), "PSX.EXE", exeBuf)) {
        std::string exeErr;
        if (LoadExeBuffer(exeBuf.data(), exeBuf.size(), exeErr)) {
            LOGI("PS1 ISO9660 自动引导成功: PSX.EXE (PC=%08X, %u B)", pc, (unsigned)exeBuf.size());
        }
    }
    return true;
}

// R1869: 运行中无缝热换碟（保留 CPU/RAM/GPU/SPU 全部运行状态，仅替换 CD-ROM 光盘扇区镜像）
bool Psx::SwapCdImage(const char* path, std::string& err)
{
    std::string imgPath = path ? std::string(path) : std::string();
    if (HasExtCI(imgPath.c_str(), ".cue")) {
        std::string resolved;
        if (!ParseCuePrimaryFile(imgPath.c_str(), resolved, err)) return false;
        imgPath = resolved;
    }
    FILE* f = FileOpenUTF8(imgPath.c_str(), "rb");
    if (!f) { err = "换碟失败：打不开镜像 " + imgPath; return false; }
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0) { fclose(f); err = "换碟失败：镜像为空"; return false; }
    std::vector<u8> buf((size_t)size);
    const size_t got = fread(buf.data(), 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) { err = "换碟失败：读取不完整"; return false; }
    static const u8 kCdSync12[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    const bool raw = buf.size() >= 2352u && memcmp(buf.data(), kCdSync12, 12) == 0;
    if (buf.size() % (raw ? 2352u : 2048u) != 0u) {
        err = "换碟失败：镜像含不完整扇区";
        return false;
    }
    if (raw) {
        const size_t nsec = buf.size() / 2352u;
        std::vector<u8> iso;
        iso.reserve(nsec * 2048u);
        for (size_t s = 0; s < nsec; ++s) {
            const u8* sec = buf.data() + s * 2352u;
            const size_t off = (sec[15] == 2u) ? 24u : 16u;
            iso.insert(iso.end(), sec + off, sec + off + 2048u);
        }
        buf.swap(iso);
    }
    g_cd.Reset();
    g_cd.SetImage(buf.data(), buf.size());
    LOGI("PS1 运行中热换碟成功: %s (%zu 扇区)", imgPath.c_str(), buf.size() / 2048u);
    return true;
}

// ============================================================================
// R1058: 状态序列化
// ============================================================================
size_t Psx::SaveState(std::vector<u8>& out) const
{
    out.clear();
    out.reserve(4 + 4 + 128 + 16 + 128 + sizeof(ram));
    auto put32 = [&](u32 v) {
        out.push_back((u8)(v & 0xFF)); out.push_back((u8)((v >> 8) & 0xFF));
        out.push_back((u8)((v >> 16) & 0xFF)); out.push_back((u8)((v >> 24) & 0xFF));
    };
    put32(kStateMagic);
    put32(1);                                     // 版本
    for (int i = 0; i < 32; i++) put32(r[i]);
    put32(pc); put32(npc); put32(hi); put32(lo);
    for (int i = 0; i < 32; i++) put32(cop0[i]);
    out.insert(out.end(), ram, ram + sizeof(ram));
    return out.size();
}

bool Psx::LoadState(const std::vector<u8>& in)
{
    if (in.size() != 4 + 4 + 128 + 16 + 128 + sizeof(ram)) return false;
    size_t p = 0;
    auto get32 = [&]() -> u32 {
        const u32 v = (u32)in[p] | ((u32)in[p + 1] << 8) | ((u32)in[p + 2] << 16) | ((u32)in[p + 3] << 24);
        p += 4;
        return v;
    };
    if (get32() != kStateMagic) return false;
    if (get32() != 1) return false;
    for (int i = 0; i < 32; i++) r[i] = get32();
    pc = get32(); npc = get32(); hi = get32(); lo = get32();
    for (int i = 0; i < 32; i++) cop0[i] = get32();
    for (size_t i = 0; i < sizeof(ram); i++) ram[i] = in[p + i];
    return true;
}

// ============================================================================
// R1059: 全量存档（CPU + GPU 帧缓冲 + SPU 声部）
// ============================================================================
size_t Psx::SaveFullState(std::vector<u8>& out) const
{
    if (PsxGetGpuScale() == 2) PsxSyncHiResTo1x();
    SaveState(out);
    // GPU：帧缓冲原样拷贝
    for (int i = 0; i < 320 * 240; i++) {
        const u16 px = g_gpu.fb[i];
        out.push_back((u8)(px & 0xFF));
        out.push_back((u8)((px >> 8) & 0xFF));
    }
    // SPU：每个声部 16 字节（状态 + 地址 + 位置 + 包络 + 音量 + 音高 + 循环 + 保留）
    for (int v = 0; v < 24; v++) {
        const Spu::Voice& o = g_spu.voices[v];
        out.push_back(o.on ? 1 : 0);
        out.push_back((u8)(o.envPhase & 0xFF));
        out.push_back((u8)(o.env & 0xFF));
        out.push_back((u8)((o.env >> 8) & 0xFF));
        out.push_back((u8)(o.addr & 0xFF));
        out.push_back((u8)((o.addr >> 8) & 0xFF));
        out.push_back((u8)((o.addr >> 16) & 0xFF));
        out.push_back(0);
        out.push_back((u8)(o.volL & 0xFF));
        out.push_back((u8)((o.volL >> 8) & 0xFF));
        out.push_back((u8)(o.volR & 0xFF));
        out.push_back((u8)((o.volR >> 8) & 0xFF));
        out.push_back((u8)(o.pitch & 0xFF));
        out.push_back((u8)((o.pitch >> 8) & 0xFF));
        out.push_back((u8)(o.repeatAddr & 0xFF));
        out.push_back((u8)((o.repeatAddr >> 8) & 0xFF));
    }
    // R1072: SPU 声音 RAM（512KB）—— 少了它恢复后声部只能解码出 0
    out.insert(out.end(), g_spu.ram, g_spu.ram + 512u * 1024u);
    return out.size();
}

bool Psx::LoadFullState(const std::vector<u8>& in)
{
    const size_t cpuSize = 4u + 4u + 128u + 16u + 128u + 2u * 1024u * 1024u;
    if (in.size() != cpuSize + kFullTailSize) return false;
    std::vector<u8> cpu(in.begin(), in.begin() + (long)cpuSize);
    if (!LoadState(cpu)) return false;
    size_t p = cpuSize;
    for (int i = 0; i < 320 * 240; i++) {
        g_gpu.fb[i] = (u16)((u16)in[p] | ((u16)in[p + 1] << 8));
        p += 2;
    }
    for (int v = 0; v < 24; v++) {
        Spu::Voice& o = g_spu.voices[v];
        o.on = (in[p] != 0);
        o.envPhase = in[p + 1];
        o.env = (int)((u16)in[p + 2] | ((u16)in[p + 3] << 8));
        o.addr = (u32)in[p + 4] | ((u32)in[p + 5] << 8) | ((u32)in[p + 6] << 16);
        o.volL = (u16)((u16)in[p + 8] | ((u16)in[p + 9] << 8));
        o.volR = (u16)((u16)in[p + 10] | ((u16)in[p + 11] << 8));
        o.pitch = (u16)((u16)in[p + 12] | ((u16)in[p + 13] << 8));
        o.repeatAddr = (u32)((u16)in[p + 14] | ((u16)in[p + 15] << 8));
        p += 16;
    }
    for (size_t i = 0; i < 512u * 1024u; i++) g_spu.ram[i] = in[p + i];
    if (PsxGetGpuScale() == 2) PsxSync1xToHiRes();
    return true;
}
