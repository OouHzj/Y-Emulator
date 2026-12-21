// R1108: 空实现扫描器
//   来历：R1107 发现 LWC2 把自己的值赋给自己，什么也没读。
//   这类缺陷的共性是「指令被识别、不报错、目标寄存器不变」，
//   只有真正依赖它的程序才出错。于是写一个通用扫描器把它们找出来。
//
//   判据的关键：**必须声明期望的观测目标**。
//   第一版用"任意状态变化即通过"，结果空实现的 LWC2 会把 dr[rt] 搬进
//   CPU 寄存器 r[10]，照样算通过 —— 而它的目标本该是 GTE 寄存器。
#include "psx_sweep.h"
#include "../common.h"   // R1211d: CP_UTF8 / SetConsoleOutputCP 垫片
#include "psx.h"
#include "psx_gte.h"
#include <cstdio>
#include <cstring>

extern Gte g_gte;

namespace {

enum { T_REG = 0, T_GTE, T_MEM, T_CTRL, T_HILO, T_COP0, T_HALT };

struct Ent { const char* name; u32 ins; int steps; int tgt; };

const Ent kTable[] = {
    { "sll",  0x00095040u, 1, T_REG }, { "srl",  0x00095042u, 1, T_REG },
    { "sra",  0x00095043u, 1, T_REG }, { "sllv", 0x01695004u, 1, T_REG },
    { "srlv", 0x01695006u, 1, T_REG }, { "srav", 0x01695007u, 1, T_REG },
    { "jr",   0x01000008u, 1, T_CTRL }, { "jalr", 0x0100F809u, 1, T_CTRL },
    { "mfhi", 0x00005010u, 1, T_REG }, { "mthi", 0x01000011u, 1, T_HILO },
    { "mflo", 0x00005012u, 1, T_REG }, { "mtlo", 0x01000013u, 1, T_HILO },
    { "mult", 0x01090018u, 1, T_HILO }, { "multu",0x01090019u, 1, T_HILO },
    { "div",  0x0109001Au, 1, T_HILO }, { "divu", 0x0109001Bu, 1, T_HILO },
    { "add",  0x01095020u, 1, T_REG }, { "addu", 0x01095021u, 1, T_REG },
    { "sub",  0x01095022u, 1, T_REG }, { "subu", 0x01095023u, 1, T_REG },
    { "and",  0x01095024u, 1, T_REG }, { "or",   0x01095025u, 1, T_REG },
    { "xor",  0x01095026u, 1, T_REG }, { "nor",  0x01095027u, 1, T_REG },
    { "slt",  0x0109502Au, 1, T_REG }, { "sltu", 0x0109502Bu, 1, T_REG },
    { "bltz", 0x05000008u, 1, T_CTRL }, { "bgez", 0x05010008u, 1, T_CTRL },
    { "j",    0x08000400u, 1, T_CTRL }, { "jal",  0x0C000400u, 1, T_CTRL },
    { "beq",  0x11090008u, 1, T_CTRL }, { "bne",  0x15090008u, 1, T_CTRL },
    { "blez", 0x19000008u, 1, T_CTRL }, { "bgtz", 0x1D000008u, 1, T_CTRL },
    { "addi", 0x210A1234u, 1, T_REG }, { "addiu",0x250A1234u, 1, T_REG },
    { "slti", 0x290A1234u, 1, T_REG }, { "sltiu",0x2D0A1234u, 1, T_REG },
    { "andi", 0x310A1234u, 1, T_REG }, { "ori",  0x350A1234u, 1, T_REG },
    { "xori", 0x390A1234u, 1, T_REG }, { "lui",  0x3C0A1234u, 1, T_REG },
    { "mfc0", 0x400A0000u, 1, T_REG }, { "mtc0", 0x40895000u, 1, T_COP0 },
    { "mfc2", 0x480A0000u, 1, T_REG }, { "cfc2", 0x484A0000u, 1, T_REG },
    { "mtc2", 0x488A4800u, 1, T_GTE }, { "ctc2", 0x48CA4800u, 1, T_COP0 },
    { "cop1", 0x44000000u, 1, T_HALT },
    // 加载类：2 步（加载延迟），基址 r8=0x1000，imm=0，目标 rt=9
    { "lb",   0x810A0000u, 2, T_REG }, { "lh",   0x850A0000u, 2, T_REG },
    { "lwl",  0x890A0000u, 2, T_REG }, { "lw",   0x8D0A0000u, 2, T_REG },
    { "lbu",  0x910A0000u, 2, T_REG }, { "lhu",  0x950A0000u, 2, T_REG },
    { "lwr",  0x990A0000u, 2, T_REG },
    { "lwc2", 0xC9090000u, 2, T_GTE },     // 目标必须是 GTE，不是 CPU 寄存器
    // 存储类：imm=0 → 地址 0x1000，在窗口内
    { "sb",   0xA10A0000u, 1, T_MEM }, { "sh",   0xA50A0000u, 1, T_MEM },
    { "sw",   0xAD0A0000u, 1, T_MEM }, { "swc2", 0xE90A0000u, 1, T_MEM },
};

}  // namespace

int RunPsxSweep()
{
    SetConsoleOutputCP(CP_UTF8);
    const int n = (int)(sizeof(kTable) / sizeof(kTable[0]));
    int suspicious = 0;
    for (int e = 0; e < n; e++) {
        g_psx.Reset();
        memset(g_psx.ram, 0, sizeof(g_psx.ram));
        g_gte.Reset();
        for (int i = 1; i < 32; i++) g_psx.r[i] = 0x10000000u + (u32)i;
        g_psx.r[8] = 0x1000u;
        g_psx.hi = 0x11111111u; g_psx.lo = 0x22222222u;
        for (int i = 0; i < 32; i++) {
            g_psx.cop0[i] = 0x33330000u + (u32)i;
            g_gte.dr[i] = 0x44440000u + (u32)i;
            g_gte.cr[i] = 0x55550000u + (u32)i;
        }
        g_psx.ram[0x1000] = 0x5A; g_psx.ram[0x1001] = 0x5B;
        g_psx.ram[0x1004] = 0xA5;

        const u32 r9b = g_psx.r[9], r10b = g_psx.r[10];
        const u32 dr9b = (u32)g_gte.dr[9], cr9b = (u32)g_gte.cr[9], cr10b = (u32)g_gte.cr[10];
        const u32 cop0b = g_psx.cop0[10];   // mtc0 的 rd=10
        const u32 m0 = g_psx.Rd(0x1000), m1 = g_psx.Rd(0x1004);
        const u32 hib = g_psx.hi, lob = g_psx.lo;
        const bool haltb = g_psx.halted;

        g_psx.LoadProgram(&kTable[e].ins, 1, 0x2000);
        g_psx.pc = 0x2000u; g_psx.npc = 0x2004u;
        g_psx.Run((u32)kTable[e].steps);

        bool ok = false;
        const char* what = "?";
        switch (kTable[e].tgt) {
        case T_REG:  ok = (g_psx.r[9] != r9b) || (g_psx.r[10] != r10b); what = "r9/r10"; break;
        case T_GTE:  ok = ((u32)g_gte.dr[9] != dr9b);    what = "dr9"; break;
        case T_MEM:  ok = (g_psx.Rd(0x1000) != m0) || (g_psx.Rd(0x1004) != m1); what = "mem"; break;
        case T_CTRL: ok = (g_psx.npc != 0x2004u + 4u * (u32)(kTable[e].steps - 1)); what = "npc"; break;
        case T_HILO: ok = (g_psx.hi != hib) || (g_psx.lo != lob); what = "hi/lo"; break;
        case T_COP0: ok = (g_psx.cop0[10] != cop0b) ||
                          ((u32)g_gte.cr[10] != cr10b) || ((u32)g_gte.cr[9] != cr9b);
                     what = "cop0/cr"; break;
        default:     ok = (g_psx.halted != haltb);       what = "halted"; break;
        }
        if (!ok) {
            suspicious++;
            printf("SWEEP 可疑: %-8s ins=%08X 目标 %s 未变化（执行 %d 步）\n",
                   kTable[e].name, kTable[e].ins, what, kTable[e].steps);
        }
    }
    printf("SWEEP scanned=%d suspicious=%d\n", n, suspicious);

    // ---- R1109: 双指令组合（单指令扫描抓不到"两条配合才正确"的缺陷）----
    struct Pair { const char* name; u32 a; u32 b; int steps; int reg; u32 want;
                  u32 r9init; u32 r10init; };
    // 内存 0x1000: 11 22 33 44 | 0x1004: 55 66 77 88（小端 word(0x1000)=0x44332211）
    // mfhi/mflo 的 rd=9 → 0x00004810 / 0x00004812
    const Pair pairs[] = {
        // 小端非对齐读 4 字节：lwr rt,1(r8) + lwl rt,4(r8) → 0x55443322
        { "lwr+lwl",  0x99090001u, 0x89090004u, 4, 9, 0x55443322u, 0, 0 },
        // 反过来（先 lwl 后 lwr）读的是对齐字 0x1000
        { "lwl+lwr",  0x89090000u, 0x99090000u, 4, 9, 0x44332211u, 0, 0 },
        // 6 * 7 = 42：HI=0，LO=42
        { "mult+mfhi",0x012A0018u, 0x00004810u, 2, 9, 0x00000000u, 6, 7 },
        { "mult+mflo",0x012A0018u, 0x00004812u, 2, 9, 0x0000002Au, 6, 7 },
        // 42 / 5 = 8 余 2
        { "div+mflo", 0x012A001Au, 0x00004812u, 2, 9, 0x00000008u, 42, 5 },
        { "div+mfhi", 0x012A001Au, 0x00004810u, 2, 9, 0x00000002u, 42, 5 },
        // sw r9,0(r8) 后 lw r10,0(r8)
        { "sw+lw",    0xAD090000u, 0x8D0A0000u, 3, 10, 0xAABBCCDDu, 0xAABBCCDDu, 0 },
        { "lui+ori",  0x3C091234u, 0x35295678u, 2, 9, 0x12345678u, 0, 0 },
        // cop0[12] 往返：mtc0 r9,cop0[12]（rd=12）+ mfc0 r10,cop0[12]
        { "mtc0+mfc0",0x40896000u, 0x400A6000u, 2, 10, 0xAABBCCDDu, 0xAABBCCDDu, 0 },
        // mthi r9 后 mfhi → r9（rd=9）
        { "mthi+mfhi",0x01200011u, 0x00004810u, 2, 9, 0xAABBCCDDu, 0xAABBCCDDu, 0 },
    };
    const int np = (int)(sizeof(pairs) / sizeof(pairs[0]));
    int badPair = 0;
    for (int p = 0; p < np; p++) {
        g_psx.Reset();
        memset(g_psx.ram, 0, sizeof(g_psx.ram));
        g_gte.Reset();
        for (int i = 1; i < 32; i++) g_psx.r[i] = 0x10000000u + (u32)i;
        g_psx.r[8] = 0x1000u;
        g_psx.ram[0x1000] = 0x11; g_psx.ram[0x1001] = 0x22;
        g_psx.ram[0x1002] = 0x33; g_psx.ram[0x1003] = 0x44;
        g_psx.ram[0x1004] = 0x55; g_psx.ram[0x1005] = 0x66;
        g_psx.ram[0x1006] = 0x77; g_psx.ram[0x1007] = 0x88;
        g_psx.cop0[12] = 0xDEAD0000u;

        const u32 code[3] = { pairs[p].a, pairs[p].b, 0x00000000u };
        g_psx.LoadProgram(code, 3, 0x3000);
        for (int i = 1; i < 32; i++) g_psx.r[i] = 0x10000000u + (u32)i;
        g_psx.r[8] = 0x1000u;
        if (pairs[p].r9init)  g_psx.r[9] = pairs[p].r9init;
        if (pairs[p].r10init) g_psx.r[10] = pairs[p].r10init;
        g_psx.cop0[12] = 0xDEAD0000u;
        g_psx.pc = 0x3000u; g_psx.npc = 0x3004u;
        g_psx.Run((u32)pairs[p].steps);

        const u32 got = g_psx.r[pairs[p].reg];
        if (got != pairs[p].want) {
            badPair++;
            printf("SWEEP 组合失败: %-10s r%d=%08X want=%08X\n",
                   pairs[p].name, pairs[p].reg, got, pairs[p].want);
        }
    }
    printf("SWEEP pairs=%d bad=%d\n", np, badPair);
    return (suspicious || badPair) ? 2 : 0;
}
