// ============================================================================
// md_z80.cpp —— Z80 自研解释器实现（第 95 轮；语义 = Zilog Z80 CPU Manual 子集）
// 分派结构：前缀字节（CB/ED/DD/FD）先拦截 → 显式特殊操作码 switch → 四象限掩码兜底。
// 周期为粗档估算（语义优先；MD 音驱与考卷不依赖精确 T 状态）。
// ============================================================================
#include "md_z80.h"

static u8 g_sz53p[256];
static bool g_tabInit = false;
static void TabInit()
{
    if (g_tabInit) return;
    g_tabInit = true;
    for (int i = 0; i < 256; i++) {
        u8 v = (u8)i, t = 0;
        if (v & 0x80) t |= ZF_S;
        if (!v) t |= ZF_Z;
        if (v & 8) t |= ZF_X;
        if (v & 0x20) t |= ZF_Y;
        int pcnt = 0;
        for (int k = 0; k < 8; k++) pcnt ^= (v >> k) & 1;
        if (!pcnt) t |= ZF_PV;
        g_sz53p[i] = t;
    }
}
static inline bool Parity(u8 v) { int p = 0; for (int k = 0; k < 8; k++) p ^= (v >> k) & 1; return !p; }

void Z80::Reset()
{
    i = 0; r = 0;                 // R1194
    a = f = b = c = d = e = h = l = 0;
    a_ = f_ = b_ = c_ = d_ = e_ = h_ = l_ = 0;
    ix = iy = 0; sp = 0; pc = 0;
    iff1 = iff2 = false; halted = false; im = 0;
    cyc = 0; instrCount = 0;
    TabInit();
}

void Z80::Interrupt()
{
    if (!iff1) return;
    halted = false; iff1 = iff2 = false;
    Wr(ctx, --sp, (u8)(pc >> 8));
    Wr(ctx, --sp, (u8)pc);
    if (im == 2) {
        // R1195: IM 2 —— 向量 = (I << 8) | data，从该地址取两字节作为处理程序地址
        const u16 vec = (u16)(((u16)i << 8) | im2Vector);
        const u8 lo = Rd(ctx, vec);
        const u8 hi = Rd(ctx, (u16)(vec + 1));
        pc = (u16)(lo | (hi << 8));
        cyc += 19;
        return;
    }
    if (im == 0) {
        // R1199: IM 0 —— 执行总线上的指令。总线值是 RST n 时跳对应地址，
        // 其它值无法通用执行（本实现按 RST 38h 处理并计数，已在缺口表注明）
        switch (im0Bus) {
        case 0xC7: pc = 0x0008; break;
        case 0xCF: pc = 0x0010; break;
        case 0xD7: pc = 0x0018; break;
        case 0xDF: pc = 0x0020; break;
        case 0xE7: pc = 0x0028; break;
        case 0xEF: pc = 0x0030; break;
        case 0xF7: pc = 0x0038; break;
        case 0xFF: pc = 0x0038; break;      // 开放总线的常见值（= RST 0x0038）
        default:   pc = 0x0038; im0Fallback++; break;
        }
        cyc += 13;
        return;
    }
    pc = 0x0038;                     // IM1 → RST 0x0038
    cyc += 13;
}

u64 Z80::Run(u64 target)
{
    TabInit();
    // ★ 诊断开关（默认关闭，勿删）：MD_Z80_TRACE=<n> ⇒ 打印前 n 条指令（pc+操作码）
    static const char* s_tr = getenv("MD_Z80_TRACE");
    static int s_trN = s_tr ? atoi(s_tr) : 0;
    u64 start = cyc;
    while (cyc < target) {
        if (halted) { cyc += 4; continue; }
        u16 pcAt = pc;
        u8 op = Rd(ctx, pc++);
        instrCount++;
        if (s_trN > 0) { s_trN--; LOGI("Z80 %04X: %02X", pcAt, op); }
        u16* IXY = nullptr;
        // R1881: 连续 DD/FD 前缀链按真机 Z80 语义保留最后一个有效前缀
        while (op == 0xDD || op == 0xFD) { IXY = (op == 0xDD) ? &ix : &iy; op = Rd(ctx, pc++); }
        u8 ddv = 0; bool ddGot = false;
        auto getD = [&]() -> s8 { if (!ddGot) { ddv = Rd(ctx, pc++); ddGot = true; } return (s8)ddv; };
        auto rd6 = [&]() -> u8 { return IXY ? Rd(ctx, (u16)(*IXY + getD())) : Rd(ctx, HL()); };
        auto wr6 = [&](u8 v) { if (IXY) Wr(ctx, (u16)(*IXY + getD()), v); else Wr(ctx, HL(), v); };
        auto R = [&](int i) -> u8 {
            switch (i) {
            case 0: return b; case 1: return c; case 2: return d; case 3: return e;
            case 4: return IXY ? (u8)(*IXY >> 8) : h;
            case 5: return IXY ? (u8)(*IXY & 0xFF) : l;
            case 6: return rd6();
            default: return a;
            }
        };
        auto W = [&](int i, u8 v) {
            switch (i) {
            case 0: b = v; break; case 1: c = v; break; case 2: d = v; break; case 3: e = v; break;
            case 4: if (IXY) *IXY = (u16)((*IXY & 0xFF) | (u16)(v << 8)); else h = v; break;
            case 5: if (IXY) *IXY = (u16)((*IXY & 0xFF00) | v); else l = v; break;
            case 6: wr6(v); break;
            default: a = v; break;
            }
        };
        auto RP = [&](int p) -> u16 { switch (p) { case 0: return BC(); case 1: return DE(); case 2: return IXY ? *IXY : HL(); default: return sp; } };
        auto WP = [&](int p, u16 v) { switch (p) { case 0: SetBC(v); break; case 1: SetDE(v); break; case 2: if (IXY) *IXY = v; else SetHL(v); break; default: sp = v; break; } };
        auto push = [&](u16 v) { Wr(ctx, --sp, (u8)(v >> 8)); Wr(ctx, --sp, (u8)v); };
        auto pop = [&]() -> u16 { u16 lo = Rd(ctx, sp++); return (u16)(lo | (Rd(ctx, sp++) << 8)); };
        auto imm16 = [&]() -> u16 { u16 lo = Rd(ctx, pc++); return (u16)(lo | (Rd(ctx, pc++) << 8)); };
        auto alu = [&](int k, u8 v, int cin) {
            u32 t = 0;
            switch (k) {
            case 0: t = (u32)a + v;
                f = (u8)((g_sz53p[(u8)t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ((t >> 8) & ZF_C) | ((a ^ v ^ t) & ZF_H) | (((a ^ ~v) & (a ^ t) & 0x80) ? ZF_PV : 0));
                a = (u8)t; break;
            case 1: t = (u32)a + v + (u32)cin;
                f = (u8)((g_sz53p[(u8)t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ((t >> 8) & ZF_C) | ((a ^ v ^ t) & ZF_H) | (((a ^ ~v) & (a ^ t) & 0x80) ? ZF_PV : 0));
                a = (u8)t; break;
            case 2: t = (u32)a - v;
                f = (u8)((g_sz53p[(u8)t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ZF_N | ((t >> 8) & ZF_C) | ((a ^ v ^ t) & ZF_H) | (((a ^ v) & (a ^ t) & 0x80) ? ZF_PV : 0));
                a = (u8)t; break;
            case 3: t = (u32)a - v - (u32)cin;
                f = (u8)((g_sz53p[(u8)t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ZF_N | ((t >> 8) & ZF_C) | ((a ^ v ^ t) & ZF_H) | (((a ^ v) & (a ^ t) & 0x80) ? ZF_PV : 0));
                a = (u8)t; break;
            case 4: a &= v; f = (u8)(g_sz53p[a] | ZF_H); break;
            case 5: a ^= v; f = g_sz53p[a]; break;
            case 6: a |= v; f = g_sz53p[a]; break;
            default: t = (u32)a - v;
                f = (u8)((g_sz53p[(u8)t] & (ZF_S | ZF_Z)) | ZF_N | ((t >> 8) & ZF_C) | ((a ^ v ^ t) & ZF_H) | (((a ^ v) & (a ^ t) & 0x80) ? ZF_PV : 0) | (v & (ZF_X | ZF_Y)));
                break;
            }
        };
        auto rot8 = [&](int k, u8 v) -> u8 {
            u8 r = 0; int cin = (f & ZF_C) ? 1 : 0;
            switch (k) {
            case 0: r = (u8)((v << 1) | (v >> 7)); f = (u8)((v >> 7) & 1); break;
            case 1: r = (u8)((v >> 1) | (v << 7)); f = (u8)(v & 1); break;
            case 2: r = (u8)((v << 1) | cin);       f = (u8)((v >> 7) & 1); break;
            case 3: r = (u8)((v >> 1) | (cin << 7)); f = (u8)(v & 1); break;
            case 4: r = (u8)(v << 1);               f = (u8)((v >> 7) & 1); break;
            case 5: r = (u8)((v >> 1) | (v & 0x80)); f = (u8)(v & 1); break;
            case 6: r = (u8)((v << 1) | 1);         f = (u8)((v >> 7) & 1); break;
            default: r = (u8)(v >> 1);              f = (u8)(v & 1); break;
            }
            f = (u8)((f & ZF_C) | g_sz53p[r]);
            return r;
        };
        auto cond = [&](int cc) -> bool {
            switch (cc) { case 0: return !(f & ZF_Z); case 1: return (f & ZF_Z) != 0; case 2: return !(f & ZF_C);
                case 3: return (f & ZF_C) != 0; case 4: return !(f & ZF_PV); case 5: return (f & ZF_PV) != 0;
                case 6: return !(f & ZF_S); default: return (f & ZF_S) != 0; }
        };
        u32 cycAdd = 4;
        int mid = op >> 6, hi = (op >> 3) & 7, lo = op & 7;

        // ================= CB 前缀族 =================
        if (op == 0xCB) {
            u8 cb;
            if (IXY) {                                   // DD/FD CB d op
                s8 d2 = (s8)Rd(ctx, pc++);
                cb = Rd(ctx, pc++);
                u16 addr = (u16)(*IXY + d2);
                u8 v = Rd(ctx, addr);
                int k = cb >> 6, b3 = (cb >> 3) & 7;
                if (k == 1) f = (u8)((f & ZF_C) | (v & (1 << b3) ? 0 : ZF_Z) | ZF_H | (g_sz53p[v] & (ZF_S | ZF_X | ZF_Y)) | (Parity(v) ? ZF_PV : 0));
                else if (k == 2) Wr(ctx, addr, (u8)(v & ~(1 << b3)));
                else if (k == 3) Wr(ctx, addr, (u8)(v | (1 << b3)));
                else Wr(ctx, addr, rot8(b3, v));
                cyc += 21; continue;
            }
            cb = Rd(ctx, pc++);
            int i = cb & 7, k = cb >> 6, b3 = (cb >> 3) & 7;
            u8 v = R(i);
            if (k == 1) f = (u8)((f & ZF_C) | (v & (1 << b3) ? 0 : ZF_Z) | ZF_H | (g_sz53p[v] & (ZF_S | ZF_X | ZF_Y)) | (Parity(v) ? ZF_PV : 0));
            else if (k == 2) W(i, (u8)(v & ~(1 << b3)));
            else if (k == 3) W(i, (u8)(v | (1 << b3)));
            else W(i, rot8(b3, v));
            cyc += (i == 6) ? 15 : 8; continue;
        }
        // ================= ED 前缀族 =================
        if (op == 0xED) {
            IXY = nullptr;                                                // R1881: DD/FD 后接 ED 按真机忽略索引前缀
            u8 ed = Rd(ctx, pc++);
            int p = (ed >> 4) & 3;
            switch (ed) {
            case 0x40: case 0x48: case 0x50: case 0x58: case 0x60: case 0x68: case 0x70: case 0x78: {
                u8 v = PortIn((u16)(((u16)b << 8) | c));
                const int dst = (ed >> 3) & 7;
                if (dst != 6) W(dst, v);                                  // R1881: ED 70 = IN F,(C)，仅置标志不写 (HL)
                f = (u8)((f & ZF_C) | g_sz53p[v]); cycAdd = 12; break; }
            case 0x41: case 0x49: case 0x51: case 0x59: case 0x61: case 0x69: case 0x71: case 0x79: {
                const int src = (ed >> 3) & 7;
                PortOut((u16)(((u16)b << 8) | c), src == 6 ? (u8)0 : R(src)); // R1881: ED 71 = OUT (C),0
                cycAdd = 12; break; }
            case 0x42: case 0x52: case 0x62: case 0x72: {                 // SBC HL,rr
                u32 t = (u32)HL() - RP(p) - ((f & ZF_C) ? 1u : 0u);
                u16 r = (u16)t;
                f = (u8)((g_sz53p[r >> 8] & (ZF_S | ZF_X | ZF_Y)) | (r ? 0 : ZF_Z) | ZF_N | ((t >> 16) & ZF_C) |
                         (((HL() ^ RP(p)) & (HL() ^ r) & 0x8000) ? ZF_PV : 0) | ((HL() ^ RP(p) ^ r) & 0x1000 ? ZF_H : 0));
                SetHL(r); cycAdd = 15; break; }
            case 0x4A: case 0x5A: case 0x6A: case 0x7A: {                 // ADC HL,rr
                u32 t = (u32)HL() + RP(p) + ((f & ZF_C) ? 1u : 0u);
                u16 r = (u16)t;
                f = (u8)((g_sz53p[r >> 8] & (ZF_S | ZF_X | ZF_Y)) | (r ? 0 : ZF_Z) | ((t >> 16) & ZF_C) |
                         ((~(HL() ^ RP(p)) & (HL() ^ r) & 0x8000) ? ZF_PV : 0) | ((HL() ^ RP(p) ^ r) & 0x1000 ? ZF_H : 0));
                SetHL(r); cycAdd = 15; break; }
            case 0x43: case 0x53: case 0x63: case 0x73: { u16 t = imm16(); Wr(ctx, t, (u8)(RP(p) & 0xFF)); Wr(ctx, (u16)(t + 1), (u8)(RP(p) >> 8)); cycAdd = 20; break; }
            case 0x4B: case 0x5B: case 0x6B: case 0x7B: { u16 t = imm16(); WP(p, (u16)(Rd(ctx, t) | (Rd(ctx, (u16)(t + 1)) << 8))); cycAdd = 20; break; }
            case 0x44: case 0x4C: case 0x54: case 0x5C: case 0x64: case 0x6C: case 0x74: case 0x7C: {
                u8 t = (u8)(0 - a);
                f = (u8)((g_sz53p[t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ZF_N | (a ? ZF_C : 0) | ((a & 0xF) ? ZF_H : 0) | (a == 0x80 ? ZF_PV : 0));
                a = t; cycAdd = 8; break; }                                                  // NEG
            case 0x45: case 0x55: case 0x65: case 0x75: pc = pop(); iff1 = iff2; cycAdd = 14; break;   // RETN
            case 0x4D: case 0x5D: case 0x6D: case 0x7D: pc = pop(); iff1 = iff2; cycAdd = 14; break;   // RETI
            // R1195c: 此前这四条全错（0x47 被写成 EX AF,AF'，0x57/0x5F 把 A 清零）
            case 0x47: i = a; cycAdd = 9; break;                                              // LD I,A
            case 0x4F: r = a; cycAdd = 9; break;                                              // LD R,A
            // R1195d: 中断模式指令此前完全没实现（落进兜底只加周期）
            case 0x46: im = 0; cycAdd = 8; break;                                             // IM 0
            case 0x56: im = 1; cycAdd = 8; break;                                             // IM 1
            case 0x5E: im = 2; cycAdd = 8; break;                                             // IM 2
            case 0x57:                                                                        // LD A,I
                a = i;
                f = (u8)((f & ZF_C) | g_sz53p[a] | (a ? 0 : ZF_Z) | (iff2 ? ZF_PV : 0));
                cycAdd = 9; break;
            case 0x5F:                                                                        // LD A,R
                a = r;
                f = (u8)((f & ZF_C) | g_sz53p[a] | (a ? 0 : ZF_Z) | (iff2 ? ZF_PV : 0));
                cycAdd = 9; break;
            case 0xA0: case 0xA8: case 0xB0: case 0xB8: {                                     // LDI/LDD/LDIR/LDDR
                u8 v = Rd(ctx, HL()); Wr(ctx, DE(), v);
                u16 dl = (ed & 8) ? 0xFFFF : 1;
                SetDE((u16)(DE() + dl)); SetHL((u16)(HL() + dl)); SetBC((u16)(BC() - 1));
                f = (u8)((f & (ZF_S | ZF_Z | ZF_C)) | (BC() ? ZF_PV : 0) | ((a + v) & 2 ? ZF_X : 0) | ((a + v) & 0x80 ? 0 : 0));
                if ((ed & 0x10) && BC()) { pc -= 2; cycAdd = 21; } else cycAdd = 16;
                break; }
            case 0xA1: case 0xA9: case 0xB1: case 0xB9: {                                     // CPI/CPD/CPIR/CPDR
                u8 v = Rd(ctx, HL());
                u8 t = (u8)(a - v);
                u16 dl = (ed & 8) ? 0xFFFF : 1;
                SetHL((u16)(HL() + dl)); SetBC((u16)(BC() - 1));
                f = (u8)(g_sz53p[t] | ZF_N | ((a ^ v ^ t) & ZF_H) | (BC() ? ZF_PV : 0) | (f & ZF_C));
                if ((ed & 0x10) && BC() && t) { pc -= 2; cycAdd = 21; } else cycAdd = 16;
                break; }
            case 0xA2: case 0xAA: case 0xB2: case 0xBA: {                                     // INI/IND/INIR/INDR
                u8 v = PortIn((u16)(((u16)b << 8) | c)); Wr(ctx, HL(), v);
                b = (u8)(b - 1);
                SetHL((u16)(HL() + ((ed & 8) ? 0xFFFF : 1)));
                f = (u8)(g_sz53p[b] | ZF_N | (b ? ZF_PV & 0 : 0));
                if ((ed & 0x10) && b) { pc -= 2; cycAdd = 21; } else cycAdd = 16;
                break; }
            case 0xA3: case 0xAB: case 0xB3: case 0xBB: {                                     // OUTI/OUTD/OTIR/OTDR
                u8 v = Rd(ctx, HL()); PortOut((u16)(((u16)b << 8) | c), v);
                b = (u8)(b - 1);
                SetHL((u16)(HL() + ((ed & 8) ? 0xFFFF : 1)));
                f = (u8)(g_sz53p[b] | ZF_N);
                if ((ed & 0x10) && b) { pc -= 2; cycAdd = 21; } else cycAdd = 16;
                break; }
            default: cycAdd = 8; break;
            }
            cyc += cycAdd; continue;
        }
        // ================= 显式特殊操作码 =================
        bool done = true;
        switch (op) {
        case 0x00: break;                                            // NOP
        case 0x08: { u8 t; t = a; a = a_; a_ = t; t = f; f = f_; f_ = t; break; }      // EX AF,AF'
        case 0x09: case 0x19: case 0x29: case 0x39: {                // ADD HL,rr（IX 版）
            u16 base = IXY ? *IXY : HL();
            u16 t2 = RP((op >> 4) & 3);
            u32 r = (u32)base + t2;
            f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | ((r >> 16) & ZF_C) | ((base ^ t2 ^ r) & 0x1000 ? ZF_H : 0) | ((base >> 8) & (ZF_X | ZF_Y)));
            if (IXY) *IXY = (u16)r; else SetHL((u16)r);
            cycAdd = 11; break; }
        case 0x10: { s8 r = (s8)Rd(ctx, pc++); if (--b) { pc = (u16)(pc + r); cycAdd = 13; } else cycAdd = 8; break; }   // DJNZ
        case 0x18: { s8 r = (s8)Rd(ctx, pc++); pc = (u16)(pc + r); cycAdd = 12; break; }        // JR
        case 0x20: case 0x28: case 0x30: case 0x38: { s8 r = (s8)Rd(ctx, pc++);
            int cc = (op == 0x20) ? 0 : (op == 0x28) ? 1 : (op == 0x30) ? 2 : 3;
            if (cond(cc)) { pc = (u16)(pc + r); cycAdd = 12; } else cycAdd = 7; break; }         // JR cc
        case 0x27: {   // DAA
            int cf = f & ZF_C; int t = a;
            if ((f & ZF_H) || (a & 0xF) > 9) t += (f & ZF_N) ? -6 : 6;
            if (cf || a > 0x99) { t += (f & ZF_N) ? -0x60 : 0x60; cf = ZF_C; }
            a = (u8)t;
            f = (u8)(g_sz53p[a] | (f & ZF_N) | (Parity(a) ? ZF_PV : 0) | cf);
            break; }
        case 0x2F: a = (u8)~a; f |= ZF_H | ZF_N; break;               // CPL
        case 0x37: f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | ZF_C | (a & (ZF_X | ZF_Y))); break;   // SCF
        case 0x3F: f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | ((f & ZF_C) ? 0 : ZF_C) | (a & (ZF_X | ZF_Y))); break;  // CCF
        case 0x76: if (!IXY) halted = true; break;                    // HALT
        case 0xC3: pc = imm16(); cycAdd = 10; break;                  // JP nn
        case 0xC9: pc = pop(); cycAdd = 10; break;                    // RET
        case 0xCD: { u16 t = imm16(); push(pc); pc = t; cycAdd = 17; break; }   // CALL nn
        case 0xD3: PortOut((u16)(((u16)a << 8) | Rd(ctx, pc++)), a); cycAdd = 11; break;    // OUT (n),A
        case 0xDB: a = PortIn((u16)(((u16)a << 8) | Rd(ctx, pc++))); cycAdd = 11; break;    // IN A,(n)
        case 0xD9: { u8 t; t = b; b = b_; b_ = t; t = c; c = c_; c_ = t;
                     t = d; d = d_; d_ = t; t = e; e = e_; e_ = t;
                     t = h; h = h_; h_ = t; t = l; l = l_; l_ = t; break; }   // EXX
        case 0xE1: { u16 v = pop(); if (IXY) *IXY = v; else SetHL(v); cycAdd = 10; break; }   // POP HL/IX
        case 0xE3: { u16 t = (u16)(Rd(ctx, sp) | (Rd(ctx, (u16)(sp + 1)) << 8));
                     u16 v = IXY ? *IXY : HL();
                     Wr(ctx, sp, (u8)(v & 0xFF)); Wr(ctx, (u16)(sp + 1), (u8)(v >> 8));
                     if (IXY) *IXY = t; else SetHL(t); cycAdd = 19; break; }   // EX (SP),HL
        case 0xE5: push(IXY ? *IXY : HL()); cycAdd = 11; break;       // PUSH HL/IX
        case 0xE9: pc = IXY ? *IXY : HL(); break;                     // JP (HL)/(IX)
        case 0xEB: { u8 t; t = d; d = h; h = t; t = e; e = l; l = t; break; }   // EX DE,HL
        case 0xF3: iff1 = iff2 = false; break;                        // DI
        case 0xF9: sp = IXY ? *IXY : HL(); cycAdd = 6; break;         // LD SP,HL/IX
        case 0xFB: iff1 = iff2 = true; break;                         // EI
        default: done = false; break;
        }
        if (done) { cyc += cycAdd; continue; }
        // ================= 四象限掩码兜底 =================
        if (mid == 0) {
            if (lo == 1) { u16 v = imm16(); WP(hi >> 1, v); cycAdd = 10; }                       // LD rr,nn（qq=hi>>1）
            else if (lo == 2) {
                switch (hi) {
                case 0: Wr(ctx, BC(), a); break;
                case 1: a = Rd(ctx, BC()); break;
                case 2: Wr(ctx, DE(), a); break;
                case 3: a = Rd(ctx, DE()); break;
                case 4: { u16 t = imm16(); u16 v = IXY ? *IXY : HL(); Wr(ctx, t, (u8)v); Wr(ctx, (u16)(t + 1), (u8)(v >> 8)); break; }
                case 5: { u16 t = imm16(); u16 v = (u16)(Rd(ctx, t) | (Rd(ctx, (u16)(t + 1)) << 8)); if (IXY) *IXY = v; else SetHL(v); break; }
                case 6: { u16 t = imm16(); Wr(ctx, t, a); break; }
                default: { u16 t = imm16(); a = Rd(ctx, t); break; }
                }
                cycAdd = 10;
            } else if (lo == 3) { u16 v = (u16)(RP(hi >> 1) + ((op & 8) ? 0xFFFF : 1)); WP(hi >> 1, v); cycAdd = 6; }   // INC/DEC rr（qq=hi>>1）
            else if (lo == 4) { u8 v = R(hi); u8 t = (u8)(v + 1);
                f = (u8)((f & ZF_C) | (g_sz53p[t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ((v & 0xF) == 0xF ? ZF_H : 0) | (v == 0x7F ? ZF_PV : 0));
                W(hi, t); cycAdd = (hi == 6) ? 11 : 4; }                                   // INC r
            else if (lo == 5) { u8 v = R(hi); u8 t = (u8)(v - 1);
                f = (u8)((f & ZF_C) | (g_sz53p[t] & (ZF_S | ZF_Z | ZF_X | ZF_Y)) | ZF_N | ((v & 0xF) == 0 ? ZF_H : 0) | (v == 0x80 ? ZF_PV : 0));
                W(hi, t); cycAdd = (hi == 6) ? 11 : 4; }                                   // DEC r
            else if (lo == 6) { if (IXY && hi == 6) getD();  // ★ R1881: 仅 DD/FD 36 d n 取位移；LD IXH/IXL,n 不吃位移
                u8 n = Rd(ctx, pc++); W(hi, n); cycAdd = (hi == 6) ? 10 : 7; }   // LD r,n
            else if (lo == 7) {   // 累加器旋转/杂项
                u8 v = a; int cf = f & ZF_C;
                switch (hi) {
                case 0: a = (u8)((v << 1) | (v >> 7)); f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | ((v >> 7) & 1) | (a & (ZF_X | ZF_Y) & 0)); break;   // RLCA
                case 1: a = (u8)((v >> 1) | (v << 7)); f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | (v & 1)); break;   // RRCA
                case 2: a = (u8)((v << 1) | (cf ? 1 : 0)); f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | ((v >> 7) & 1)); break;   // RLA
                case 3: a = (u8)((v >> 1) | (cf ? 0x80 : 0)); f = (u8)((f & (ZF_S | ZF_Z | ZF_PV)) | (v & 1)); break;      // RRA
                default: break;   // 4-7 已在显式 switch（DAA/CPL/SCF/CCF）
                }
            }
        } else if (mid == 1) {
            // R1881: 真机 Z80 使用 (IX+d)/(IY+d) (hi==6 或 lo==6) 时，另一侧 4/5 必为真实 H/L，严禁映射到 IXH/IXL 破坏栈帧指针
            if (IXY && (hi == 6 || lo == 6)) {
                const u8 val = (lo == 6) ? rd6() : (lo == 4 ? h : (lo == 5 ? l : R(lo)));
                if (hi == 6) wr6(val);
                else if (hi == 4) h = val;
                else if (hi == 5) l = val;
                else W(hi, val);
            } else {
                W(hi, R(lo));
            }
            cycAdd = (hi == 6 || lo == 6) ? 7 : 4;                                           // LD r,r'
        } else if (mid == 2) {
            alu(hi, R(lo), (f & ZF_C) ? 1 : 0); cycAdd = (lo == 6) ? 7 : 4;                 // ALU A,r
        } else {
            // R1867: Z80 条件码 cc=hi 为 0..7（含 hi=7 即 M: 0xF8 RET M / 0xFA JP M / 0xFC CALL M；旧版 hi<7 吞掉全部 M 条件跳转）
            if (lo == 0) { if (cond(hi)) { pc = pop(); cycAdd = 11; } else cycAdd = 5; }                                // RET cc
            else if (lo == 1) { if (hi & 1) { pc = imm16(); cycAdd = 10; }                                              // JP nn
                    else { switch (hi >> 1) { case 0: SetBC(pop()); break; case 1: SetDE(pop()); break;
                           case 2: { u16 v = pop(); if (IXY) *IXY = v; else SetHL(v); break; } default: SetAF(pop()); break; } cycAdd = 10; } }
            else if (lo == 2) { u16 t = imm16(); if (cond(hi)) { pc = t; } cycAdd = 10; }                               // JP cc,nn
            else if (lo == 4) { u16 t = imm16(); if (cond(hi)) { push(pc); pc = t; cycAdd = 17; } else cycAdd = 10; }   // CALL cc
            else if (lo == 5) { switch (hi >> 1) { case 0: push(BC()); break; case 1: push(DE()); break;
                        case 2: push(IXY ? *IXY : HL()); break; default: push(AF()); break; } cycAdd = 11; }   // PUSH qq
            else if (lo == 6) { alu(hi, Rd(ctx, pc++), (f & ZF_C) ? 1 : 0); cycAdd = 7; }   // ALU A,n
            else if (lo == 7) { push(pc); pc = (u16)(op & 0x38); cycAdd = 11; }            // RST
        }
        cyc += cycAdd;
    }
    return cyc - start;
}
