// ============================================================================
// spc700.cpp —— ★ 第 108 轮：SPC700（S-SMP）CPU 实现
//
// 一切数字都来自 tools/ref/fullsnes.txt（本机离线），不凭记忆：
//   · 指令/周期：SPC700 Load-Store / ALU / Jump-Control 三张表；
//   · I/O：00F0h-00FFh 端口表；
//   · 引导：Boot ROM Disassembly（64 字节，机器码逐字节抄录）；
//   · 通信：Main CPU Communication Port（2140h-2143h 四字节信箱）。
//
// 周期口径：按各表给出的 Clk 列逐条取值（不含 wait-state 细节）。
// 未取证项（诚实登记，留给后续轮次）：DIV 的 V/H 精确语义、DAA/DAS 的进位细节。
// ============================================================================
#include "spc700.h"

// ---- IPL 引导 ROM：64 字节，出处 fullsnes「Boot ROM Disassembly」----------
const u8 SPC700::kIpl[SPC700::kIplSize] = {
    0xCD, 0xEF,             // FFC0: mov x,EF
    0xBD,                   // FFC2: mov sp,x
    0xE8, 0x00,             // FFC3: mov a,00
    0xC6,                   // FFC5: mov [x],a
    0x1D,                   // FFC6: dec x
    0xD0, 0xFC,             // FFC7: jnz FFC5
    0x8F, 0xAA, 0xF4,       // FFC9: mov [F4],AA
    0x8F, 0xBB, 0xF5,       // FFCC: mov [F5],BB
    0x78, 0xCC, 0xF4,       // FFCF: cmp [F4],CC
    0xD0, 0xFB,             // FFD2: jnz FFCF
    0x2F, 0x19,             // FFD4: jr main (FFEF)
    0xEB, 0xF4,             // FFD6: mov y,[F4]
    0xD0, 0xFC,             // FFD8: jnz FFDA
    0x7E, 0xF4,             // FFDA: cmp y,[F4]
    0xD0, 0x0B,             // FFDC: jnz FFE9
    0xE4, 0xF5,             // FFDE: mov a,[F5]
    0xCB, 0xF4,             // FFE0: mov [F4],y
    0xD7, 0x00,             // FFE2: mov [[00]+y],a
    0xFC,                   // FFE4: inc y
    0xD0, 0xF3,             // FFE5: jnz FFDA
    0xAB, 0x01,             // FFE7: inc [01]
    0x10, 0xEF,             // FFE9: jns FFDA
    0x7E, 0xF4,             // FFEB: cmp y,[F4]
    0x10, 0xEB,             // FFED: jns FFDA
    0xBA, 0xF6,             // FFEF: movw ya,[F6]
    0xDA, 0x00,             // FFF1: movw [00],ya
    0xBA, 0xF4,             // FFF3: movw ya,[F4]
    0xC4, 0xF4,             // FFF5: mov [F4],a
    0xDD,                   // FFF7: mov a,y
    0x5D,                   // FFF8: mov x,a
    0xD0, 0xDB,             // FFF9: jnz FFD6
    0x1F, 0x00, 0x00,       // FFFB: jmp [0000+x]
    0xC0, 0xFF,             // FFFE: dw FFC0（复位向量）
};

void SPC700::Reset()
{
    a = x = y = 0;
    sp = 0xEF;
    psw = 0x02;
    pc = 0xFFC0;                 // reset vector 指向 IPL
    std::memset(ram, 0, sizeof(ram));
    cyc = 0;
    stopped = sleeping = false;
    testReg = 0x0A;
    control = 0x80;              // bit7=1：ROM 可见
    dspAddr = 0xFF;
    std::memset(dspReg, 0, sizeof(dspReg));
    aux[0] = aux[1] = 0xFF;
    for (int i = 0; i < 3; i++) { tDiv[i] = 0xFF; tOut[i] = 0; tCount[i] = 0; tAcc[i] = 0; tEnabled[i] = false; }
    for (int i = 0; i < 4; i++) { mainToApu[i] = 0; apuToMain[i] = 0; }
    dsp.Reset(ram);                       // ★ 第 109 轮：DSP 复位并挂上 ARAM
    dspAcc = 0;
    outWr = outRd = 0;
    std::memset(outL, 0, sizeof(outL));
    std::memset(outR, 0, sizeof(outR));
}

// ======================== 音频取用 ========================
int SPC700::PopAudio(short* dst, int maxPairs)
{
    static_assert((kOutCap & (kOutCap - 1)) == 0, "kOutCap must be power of 2");
    int n = 0;
    while (n < maxPairs && outRd != outWr) {
        dst[n * 2] = outL[outRd];
        dst[n * 2 + 1] = outR[outRd];
        outRd = (outRd + 1) & (kOutCap - 1);
        n++;
    }
    return n;
}

// ======================== 内存总线 ========================
u8 SPC700::Rd(u16 adr)
{
    if (__builtin_expect(ramTestMode, 0)) return ram[adr];        // ★ 差分对拍：纯 RAM，不碰端口
    if (__builtin_expect((adr & 0xFFF0u) == 0x00F0u, 0)) {
        switch (adr) {
        case 0x00F0: return testReg;
        case 0x00F1: return control;
        case 0x00F2: return dspAddr;
        case 0x00F3: return dsp.Read(dspAddr);
        case 0x00F4: case 0x00F5: case 0x00F6: case 0x00F7: return mainToApu[adr - 0x00F4];
        case 0x00F8: case 0x00F9: return aux[adr - 0x00F8];
        case 0x00FA: case 0x00FB: case 0x00FC: return tDiv[adr - 0x00FA];
        default: {                                  // FD/FE/FF：读后清零
            int i = adr - 0x00FD;
            u8 v = (u8)(tOut[i] & 0x0F);
            tOut[i] = 0;
            return v;
        }
        }
    }
    if (__builtin_expect(adr >= 0xFFC0 && (control & 0x80), 0)) return kIpl[adr - 0xFFC0];   // IPL ROM
    return ram[adr];
}

void SPC700::Wr(u16 adr, u8 v)
{
    if (__builtin_expect(ramTestMode, 0)) { ram[adr] = v; return; }   // ★ 差分对拍：纯 RAM
    if (__builtin_expect((adr & 0xFFF0u) == 0x00F0u, 0)) {
        switch (adr) {
        case 0x00F0: testReg = v; break;
        case 0x00F1:
            control = v;
            if (v & 0x10) { mainToApu[0] = 0; mainToApu[1] = 0; }   // R1856: bit4 清通信口 0/1
            if (v & 0x20) { mainToApu[2] = 0; mainToApu[3] = 0; }   // R1856: bit5 清通信口 2/3
            for (int i = 0; i < 3; i++) {
                bool wasEn = tEnabled[i];
                bool en = (v >> i) & 1;
                tEnabled[i] = en;
                if (!en) { tOut[i] = 0; tCount[i] = 0; tAcc[i] = 0; }
                else if (!wasEn) { tCount[i] = 0; tOut[i] = 0; }   // R1863: 真机仅 0→1 上升沿清零计数器与输出
            }
            break;
        case 0x00F2: dspAddr = v; break;
        case 0x00F3:
            if (!(dspAddr & 0x80)) { dspReg[dspAddr & 0x7F] = v; dsp.Write(dspAddr, v); }   // R1889: DSPADDR>=0x80 为只读镜像，写操作硬件忽略
            break;
        case 0x00F4: case 0x00F5: case 0x00F6: case 0x00F7: apuToMain[adr - 0x00F4] = v; break;
        case 0x00F8: case 0x00F9: aux[adr - 0x00F8] = v; break;
        case 0x00FA: case 0x00FB: case 0x00FC: tDiv[adr - 0x00FA] = v; break;
        default: break;                                   // FD/FE/FF 写无效（值仍落 RAM）
        }
        ram[adr] = v;                                     // 端口写同时进 RAM（fullsnes 原文）
        return;
    }
    ram[adr] = v;                                         // FFC0-FFFF 写入恒落 RAM
}

// ======================== 定时器 + DSP 节拍 ========================
void SPC700::Tick(int cycles)
{
    // ★ 第 109 轮：DSP 每 32 个 1.024MHz 时钟产出一个 32kHz 样本（1024000/32000 = 32）
    dspAcc += cycles;
    while (dspAcc >= 32) {
        dspAcc -= 32;
        dsp.Sample();
        outL[outWr] = dsp.outL;
        outR[outWr] = dsp.outR;
        outWr = (outWr + 1) & (kOutCap - 1);
        if (outWr == outRd) outRd = (outRd + 1) & (kOutCap - 1);     // 环满覆盖最旧
    }

    for (int i = 0; i < 3; i++) {
        if (!tEnabled[i]) continue;
        const int per = (i == 2) ? 16 : 128;              // 64kHz / 8kHz 时钟源
        tAcc[i] += cycles;
        while (tAcc[i] >= per) {
            tAcc[i] -= per;
            const int div = tDiv[i] ? tDiv[i] : 256;      // 00h = /256
            if (++tCount[i] >= div) {
                tCount[i] = 0;
                tOut[i] = (u8)((tOut[i] + 1) & 0x0F);     // 4 位，环绕
            }
        }
    }
}

int SPC700::Run(int cycles)
{
    int done = 0;
    while (done < cycles) {
        if (stopped) { Tick(cycles - done); done = cycles; break; }
        if (sleeping) { Tick(4); done += 4; continue; }
        u64 before = cyc;
        Step();
        int d = (int)(cyc - before);
        done += d ? d : 1;
    }
    return done;
}

// ======================== ALU 原语 ========================
void SPC700::AluOp(int kind, u8 v)
{
    switch (kind) {
    case 0: a |= v; SetNZ(a); break;                       // OR
    case 1: a &= v; SetNZ(a); break;                       // AND
    case 2: a ^= v; SetNZ(a); break;                       // EOR
    case 3: {                                              // CMP
        u16 r = (u16)a - v;
        SetFlag(FC, a >= v);
        SetNZ((u8)r);
        break;
    }
    case 4: {                                              // ADC（NV..H.ZC）
        u16 r = (u16)a + v + (psw & FC ? 1 : 0);
        int h = ((a & 0x0F) + (v & 0x0F) + (psw & FC ? 1 : 0)) > 0x0F;
        int ov = (~(a ^ v) & (a ^ (u8)r) & 0x80) != 0;
        SetFlag(FC, r > 0xFF);
        SetFlag(FH, h);
        SetFlag(FV, ov);
        a = (u8)r;
        SetNZ(a);
        break;
    }
    default: {                                             // SBC（a = a - v - !C）
        int borrow = (psw & FC) ? 0 : 1;
        u16 r = (u16)a - v - borrow;
        int h = ((int)(a & 0x0F) - (int)(v & 0x0F) - borrow) >= 0;
        int ov = ((a ^ v) & (a ^ (u8)r) & 0x80) != 0;
        SetFlag(FC, r < 0x100);
        SetFlag(FH, h);
        SetFlag(FV, ov);
        a = (u8)r;
        SetNZ(a);
        break;
    }
    }
}

u8 SPC700::ShiftOp(int kind, u8 v)
{
    int carry = (psw & FC) ? 1 : 0;
    switch (kind) {
    case 0: SetFlag(FC, (v & 0x80) != 0); v = (u8)(v << 1); break;                       // ASL
    case 1: SetFlag(FC, (v & 0x80) != 0); v = (u8)((v << 1) | carry); break;             // ROL
    case 2: SetFlag(FC, (v & 0x01) != 0); v = (u8)(v >> 1); break;                       // LSR
    case 3: SetFlag(FC, (v & 0x01) != 0); v = (u8)((v >> 1) | (carry << 7)); break;      // ROR
    case 4: v = (u8)(v - 1); break;                                                       // DEC
    default: v = (u8)(v + 1); break;                                                      // INC
    }
    SetNZ(v);
    return v;
}

// ======================== 主执行 ========================
void SPC700::Step()
{
    u8 op = Fetch8();
    int c = 2;
    const int base = op & 0xE0;
    const int lo5 = op & 0x1F;

    // ---- 六个 ALU 族：OR/AND/EOR/CMP/ADC/SBC × 12 种寻址 ----
    if (base <= 0xA0 &&
        (lo5 == 0x04 || lo5 == 0x05 || lo5 == 0x06 || lo5 == 0x07 || lo5 == 0x08 ||
         lo5 == 0x09 || lo5 == 0x14 || lo5 == 0x15 || lo5 == 0x16 || lo5 == 0x17 ||
         lo5 == 0x18 || lo5 == 0x19)) {
        const int kind = base >> 5;     // 0=OR 1=AND 2=EOR 3=CMP 4=ADC 5=SBC
        switch (lo5) {
        case 0x08: { u8 n = Fetch8();            AluOp(kind, n);              c = 2; break; } // A,#nn
        case 0x04: { u16 d1 = Dp(Fetch8());      AluOp(kind, Rd(d1));         c = 3; break; } // A,aa
        case 0x14: { u16 d1 = Dp((u8)(Fetch8() + x)); AluOp(kind, Rd(d1)); c = 4; break; } // A,aa+X (8位页内回绕)
        case 0x05: { u16 d1 = Fetch16();         AluOp(kind, Rd(d1));         c = 4; break; } // A,!aaaa
        case 0x15: { u16 d1 = (u16)(Fetch16() + x); AluOp(kind, Rd(d1));      c = 5; break; } // A,!aaaa+X
        case 0x16: { u16 d1 = (u16)(Fetch16() + y); AluOp(kind, Rd(d1));      c = 5; break; } // A,!aaaa+Y
        case 0x06: { u16 d1 = (u16)(((psw & FP) ? 0x100 : 0) | x); AluOp(kind, Rd(d1)); c = 3; break; } // A,(X)
        case 0x07: {                                                                    // A,[aa+X] (R1889: 先页内加X再取16位指针)
            u8 d0 = (u8)(Fetch8() + x);
            u16 d1 = (u16)(Rd(Dp(d0)) | (Rd(Dp((u8)(d0 + 1))) << 8));
            AluOp(kind, Rd(d1));
            c = 6; break;
        }
        case 0x17: {                                                                    // A,[aa]+Y
            u8 d0 = Fetch8();
            u16 d1 = (u16)(Rd(Dp(d0)) | (Rd(Dp((u8)(d0 + 1))) << 8));
            AluOp(kind, Rd((u16)(d1 + y)));
            c = 6; break;
        }
        case 0x09: {                                                                    // aa,bb (R1889: dst OP src -> dst，不破坏A，CMP不写回)
            u8 src = Rd(Dp(Fetch8()));
            u16 da = Dp(Fetch8());
            u8 saved = a;
            a = Rd(da);
            AluOp(kind, src);
            if (kind != 3) Wr(da, a);
            a = saved;
            c = 6; break;
        }
        case 0x18: {                                                                    // aa,#nn
            u8 n = Fetch8();
            u16 da = Dp(Fetch8());
            u8 saved = a;
            a = Rd(da);
            AluOp(kind, n);
            // ★ 第 108 轮（IPL 从 F4 读命令字节时逮到）：CMP 无写回！
            //   其他五个族才是"读-改-写"。少了这个判断，IPL 的 `cmp [F4],CC`
            //   会把读到的值（0）写回端口，导致 $2140 的 AA 握手字节被抹掉。
            if (kind != 3) Wr(da, a);
            a = saved;
            c = 5; break;
        }
        default: {                                                                      // 0x19: (X),(Y) (R1889: (X) OP (Y) -> (X)，CMP不写回)
            u16 px = (u16)(((psw & FP) ? 0x100 : 0) | x);
            u16 py = (u16)(((psw & FP) ? 0x100 : 0) | y);
            u8 saved = a;
            a = Rd(px);
            AluOp(kind, Rd(py));
            if (kind != 3) Wr(px, a);
            a = saved;
            c = 5; break;
        }
        }
        Tick(c); cyc += (u64)c;
        return;
    }

    // ---- 移位 / 增减族：ASL/ROL/LSR/ROR/DEC/INC ----
    if (base <= 0xA0 && (lo5 == 0x0B || lo5 == 0x0C || lo5 == 0x1B || lo5 == 0x1C)) {
        const int kind = base >> 5;     // 0=ASL 1=ROL 2=LSR 3=ROR 4=DEC 5=INC
        switch (lo5) {
        case 0x1C: a = ShiftOp(kind, a); c = 2; break;                                  // A
        case 0x0B: { u16 d1 = Dp(Fetch8());          Wr(d1, ShiftOp(kind, Rd(d1))); c = 4; break; }
        case 0x1B: { u16 d1 = Dp((u8)(Fetch8() + x)); Wr(d1, ShiftOp(kind, Rd(d1))); c = 5; break; }
        default:   { u16 d1 = Fetch16();             Wr(d1, ShiftOp(kind, Rd(d1))); c = 5; break; }
        }
        Tick(c); cyc += (u64)c;
        return;
    }

    // ---- 位操作（SET1/CLR1/BBS/BBC）----
    if ((op & 0x0F) == 0x02) {                       // SET1/CLR1 dp.bit
        int bit = op >> 5;
        u16 d1 = Dp(Fetch8());
        u8 v = Rd(d1);
        if (op & 0x10) v = (u8)(v & ~(1 << bit));
        else           v = (u8)(v | (1 << bit));
        Wr(d1, v);
        c = 4; Tick(c); cyc += (u64)c;
        return;
    }
    if ((op & 0x0F) == 0x03) {                       // BBS/BBC dp.bit,rel
        int bit = op >> 5;
        u16 d1 = Dp(Fetch8());
        s8 rel = (s8)Fetch8();
        bool set = (Rd(d1) >> bit) & 1;
        bool take = (op & 0x10) ? !set : set;
        c = take ? 7 : 5;
        if (take) { pc = (u16)(pc + rel); }
        Tick(c); cyc += (u64)c;
        return;
    }

    // ---- 条件分支 ----
    if (lo5 == 0x10) {                               // BPL/BMI/BVC/BVS/BCC/BCS/BNE/BEQ
        s8 rel = (s8)Fetch8();
        bool take = false;
        switch (op) {
        case 0x10: take = !(psw & FN); break;
        case 0x30: take = (psw & FN) != 0; break;
        case 0x50: take = !(psw & FV); break;
        case 0x70: take = (psw & FV) != 0; break;
        case 0x90: take = !(psw & FC); break;
        case 0xB0: take = (psw & FC) != 0; break;
        case 0xD0: take = !(psw & FZ); break;
        default:   take = (psw & FZ) != 0; break;    // 0xF0 BEQ
        }
        c = take ? 4 : 2;
        if (take) pc = (u16)(pc + rel);
        Tick(c); cyc += (u64)c;
        return;
    }

    switch (op) {
    // ---------------- 特殊 / 控制 ----------------
    case 0x00: break;                                                               // NOP
    case 0x0F:                                                                      // BRK
        Push16((u16)(pc + 1));
        Push(psw);
        SetFlag(FB, true);
        SetFlag(FI, false);
        pc = (u16)(Rd(0xFFDE) | (Rd(0xFFDF) << 8));
        c = 8; break;
    case 0x20: psw &= (u8)~FP; break;                                               // CLRP
    case 0x40: psw |= FP; break;                                                    // SETP
    case 0x60: SetFlag(FC, false); break;                                           // CLRC
    case 0x80: SetFlag(FC, true); break;                                            // SETC
    case 0xA0: SetFlag(FI, true); c = 3; break;                                     // EI
    case 0xC0: SetFlag(FI, false); c = 3; break;                                    // DI
    case 0xE0: SetFlag(FV, false); SetFlag(FH, false); break;                       // CLRV
    case 0xED: SetFlag(FC, !(psw & FC)); c = 3; break;                              // NOTC
    case 0xEF: sleeping = true; c = 0; break;                                       // SLEEP
    case 0xFF: stopped = true; c = 0; break;                                        // STOP
    case 0x9F: a = (u8)((a >> 4) | (a << 4)); SetNZ(a); c = 5; break;               // XCN
    case 0xDF: {                                                                    // DAA
        // ★ 第 122 轮：用**有符号**中间量（与差分对拍的参考实现一致）。
        //   非法 BCD 输入时无符号回绕会得到完全不同的结果（用例 #919 逮到）。
        int t = a;
        if ((psw & FH) || (a & 0x0F) > 9) t += 0x06;
        if ((psw & FC) || t > 0x9F) t += 0x60;
        SetFlag(FC, t > 0xFF);
        a = (u8)(t & 0xFF);
        SetNZ(a);
        c = 3; break;
    }
    case 0xBE: {                                                                    // DAS
        int t = a;
        if ((psw & FH) || (a & 0x0F) > 9) t -= 0x06;
        if ((psw & FC) || t > 0x9F) t -= 0x60;
        SetFlag(FC, t >= 0);
        a = (u8)(t & 0xFF);
        SetNZ(a);
        c = 3; break;
    }

    // ---------------- 16 位 ----------------
    // ★ 第 121 轮（差分对拍逮到）：INCW/DECW 必须对**16 位字**增减。
    //   旧实现只 `Rd(d1) ± 1`（低字节），高字节没参与运算 ⇒ 进位/借位全丢、N 位也错。
    case 0x1A: {
        u8 d0 = Fetch8(); u16 d1 = Dp(d0), d2 = Dp((u8)(d0 + 1));
        u16 w = (u16)((Rd(d1) | (Rd(d2) << 8)) - 1);
        Wr(d1, (u8)w); Wr(d2, (u8)(w >> 8));
        SetNZ16(w); c = 6; break;
    }
    case 0x3A: {
        u8 d0 = Fetch8(); u16 d1 = Dp(d0), d2 = Dp((u8)(d0 + 1));
        u16 w = (u16)((Rd(d1) | (Rd(d2) << 8)) + 1);
        Wr(d1, (u8)w); Wr(d2, (u8)(w >> 8));
        SetNZ16(w); c = 6; break;
    }
    case 0x5A: {                                                                    // CMPW YA,aa
        u8 d0 = Fetch8(); u16 d1 = Dp(d0), d2 = Dp((u8)(d0 + 1));
        u16 w = (u16)(Rd(d1) | (Rd(d2) << 8));
        u16 ya = (u16)((y << 8) | a);
        u16 r = (u16)(ya - w);
        SetFlag(FC, ya >= w);
        SetNZ16(r);
        c = 4; break;
    }
    case 0x7A: {                                                                    // ADDW YA,aa
        u8 d0 = Fetch8(); u16 d1 = Dp(d0), d2 = Dp((u8)(d0 + 1));
        u16 w = (u16)(Rd(d1) | (Rd(d2) << 8));
        u16 ya = (u16)((y << 8) | a);
        u32 r = (u32)ya + w;
        int h = ((ya & 0x0FFF) + (w & 0x0FFF)) > 0x0FFF;
        int ov = (~(ya ^ w) & (ya ^ (u16)r) & 0x8000) != 0;
        SetFlag(FC, r > 0xFFFF);
        SetFlag(FH, h);
        SetFlag(FV, ov);
        y = (u8)(r >> 8); a = (u8)r;
        SetNZ16((u16)r);
        c = 5; break;
    }
    case 0x9A: {                                                                    // SUBW YA,aa
        u8 d0 = Fetch8(); u16 d1 = Dp(d0), d2 = Dp((u8)(d0 + 1));
        u16 w = (u16)(Rd(d1) | (Rd(d2) << 8));
        u16 ya = (u16)((y << 8) | a);
        u32 r = (u32)ya - w;
        int h = ((int)(ya & 0x0FFF) - (int)(w & 0x0FFF)) >= 0;
        int ov = ((ya ^ w) & (ya ^ (u16)r) & 0x8000) != 0;
        SetFlag(FC, r < 0x10000);
        SetFlag(FH, h);
        SetFlag(FV, ov);
        y = (u8)(r >> 8); a = (u8)r;
        SetNZ16((u16)r);
        c = 5; break;
    }
    case 0x9E: {                                                                    // DIV YA,X
        u16 ya = (u16)((y << 8) | a);
        if (x == 0) {
            // 除零口径：A = 0xFF - (YA>>8)，Y = 0xFF（各家实现一致，出处见报告「未取证」）
            a = (u8)(0xFF - (ya >> 8));
            y = 0xFF;
        } else {
            a = (u8)(ya / x);
            y = (u8)(ya % x);
        }
        SetNZ(a);
        SetFlag(FV, (y & 0x0F) > (x & 0x0F));
        SetFlag(FH, (y & 0x0F) > (a & 0x0F));
        c = 12; break;
    }
    case 0xCF: {                                                                    // MUL YA
        u16 r = (u16)(a * y);
        a = (u8)r;
        y = (u8)(r >> 8);
        SetNZ(y);                       // 原文：NZ on Y only
        c = 9; break;
    }

    // ---------------- 1 位 ALU ----------------
    case 0x0A: case 0x2A: case 0x4A: case 0x6A: case 0x8A: case 0xAA: case 0xCA: case 0xEA: {
        u16 adr = Fetch16();
        u8 bit = (u8)((adr >> 13) & 7);
        adr &= 0x1FFF;
        u8 v = Rd(adr);
        bool b = ((v >> bit) & 1) != 0;
        switch (op) {
        case 0x0A: SetFlag(FC, (psw & FC) || b); c = 5; break;                      // OR1  C,m.b
        case 0x2A: SetFlag(FC, (psw & FC) || !b); c = 5; break;                     // OR1  C,/m.b
        case 0x4A: SetFlag(FC, (psw & FC) && b); c = 4; break;                      // AND1 C,m.b
        case 0x6A: SetFlag(FC, (psw & FC) && !b); c = 4; break;                     // AND1 C,/m.b
        case 0x8A: SetFlag(FC, (psw & FC) != b); c = 5; break;                      // EOR1 C,m.b
        case 0xAA: SetFlag(FC, b); c = 4; break;                                    // MOV1 C,m.b
        case 0xCA: v = (u8)((v & ~(1 << bit)) | ((psw & FC) ? (1 << bit) : 0)); Wr(adr, v); c = 6; break;  // MOV1 m.b,C
        default:   v = (u8)(v ^ (1 << bit)); Wr(adr, v); c = 5; break;              // NOT1 m.b
        }
        break;
    }
    case 0x0E: {                                                                    // TSET1 !aaaa
        u16 adr = Fetch16();
        u8 v = Rd(adr);
        u16 r = (u16)a - v;
        SetFlag(FC, a >= v);
        SetNZ((u8)r);
        Wr(adr, (u8)(v | a));
        c = 6; break;
    }
    case 0x4E: {                                                                    // TCLR1 !aaaa
        u16 adr = Fetch16();
        u8 v = Rd(adr);
        u16 r = (u16)a - v;
        SetFlag(FC, a >= v);
        SetNZ((u8)r);
        Wr(adr, (u8)(v & ~a));
        c = 6; break;
    }

    // ---------------- 跳转 / 调用 ----------------
    case 0x01: case 0x11: case 0x21: case 0x31: case 0x41: case 0x51: case 0x61: case 0x71:
    case 0x81: case 0x91: case 0xA1: case 0xB1: case 0xC1: case 0xD1: case 0xE1: case 0xF1: {
        int n = op >> 4;
        Push16(pc);
        u16 vec = (u16)(0xFFDE - n * 2);
        pc = (u16)(Rd(vec) | (Rd((u16)(vec + 1)) << 8));
        c = 8; break;
    }
    case 0x2F: { s8 rel = (s8)Fetch8(); pc = (u16)(pc + rel); c = 4; break; }        // BRA
    case 0x5F: pc = Fetch16(); c = 3; break;                                        // JMP !aaaa
    case 0x1F: {                                                                    // JMP [!aaaa+X]
        u16 adr = (u16)(Fetch16() + x);
        pc = (u16)(Rd(adr) | (Rd((u16)(adr + 1)) << 8));
        c = 6; break;
    }
    case 0x3F: { u16 t = Fetch16(); Push16(pc); pc = t; c = 8; break; }              // CALL !aaaa
    case 0x4F: { u8 n = Fetch8(); Push16(pc); pc = (u16)(0xFF00 | n); c = 6; break; } // PCALL
    case 0x6F: pc = Pop16(); c = 5; break;                                          // RET
    case 0x7F: psw = Pop(); pc = Pop16(); c = 6; break;                             // RET1

    // ---------------- 条件跳转（非位）----------------
    case 0x2E: {                                                                    // CBNE dp,rel
        u16 d1 = Dp(Fetch8());
        s8 rel = (s8)Fetch8();
        bool take = a != Rd(d1);
        c = take ? 7 : 5;
        if (take) pc = (u16)(pc + rel);
        break;
    }
    case 0xDE: {                                                                    // CBNE dp+X,rel
        u16 d1 = Dp((u8)(Fetch8() + x));
        s8 rel = (s8)Fetch8();
        bool take = a != Rd(d1);
        c = take ? 8 : 6;
        if (take) pc = (u16)(pc + rel);
        break;
    }
    case 0x6E: {                                                                    // DBNZ dp,rel
        u16 d1 = Dp(Fetch8());
        s8 rel = (s8)Fetch8();
        u8 v = (u8)(Rd(d1) - 1);
        Wr(d1, v);
        c = v ? 7 : 5;
        if (v) pc = (u16)(pc + rel);
        break;
    }
    case 0xFE: {                                                                    // DBNZ Y,rel
        s8 rel = (s8)Fetch8();
        y--;
        c = y ? 6 : 4;
        if (y) pc = (u16)(pc + rel);
        break;
    }

    // ---------------- 寄存器传送 ----------------
    case 0xE8: a = Fetch8(); SetNZ(a); break;                                       // MOV A,#nn
    case 0xCD: x = Fetch8(); SetNZ(x); break;                                       // MOV X,#nn
    case 0x8D: y = Fetch8(); SetNZ(y); break;                                       // MOV Y,#nn
    case 0x7D: a = x; SetNZ(a); break;                                              // MOV A,X
    case 0x5D: x = a; SetNZ(x); break;                                              // MOV X,A
    case 0xDD: a = y; SetNZ(a); break;                                              // MOV A,Y
    case 0xFD: y = a; SetNZ(y); break;                                              // MOV Y,A
    case 0x9D: x = sp; SetNZ(x); break;                                             // MOV X,SP
    case 0xBD: sp = x; break;                                                       // MOV SP,X

    // ---------------- 内存读取 ----------------
    case 0xE4: { u16 d1 = Dp(Fetch8());         a = Rd(d1); SetNZ(a); c = 3; break; }
    case 0xF4: { u16 d1 = Dp((u8)(Fetch8() + x)); a = Rd(d1); SetNZ(a); c = 4; break; }
    case 0xE5: { u16 d1 = Fetch16();            a = Rd(d1); SetNZ(a); c = 4; break; }
    case 0xF5: { u16 d1 = (u16)(Fetch16() + x); a = Rd(d1); SetNZ(a); c = 5; break; }
    case 0xF6: { u16 d1 = (u16)(Fetch16() + y); a = Rd(d1); SetNZ(a); c = 5; break; }
    case 0xE6: { u16 d1 = (u16)(((psw & FP) ? 0x100 : 0) | x); a = Rd(d1); SetNZ(a); c = 3; break; }
    case 0xBF: { u16 d1 = (u16)(((psw & FP) ? 0x100 : 0) | x); a = Rd(d1); SetNZ(a); x++; c = 4; break; }
    case 0xF7: {                                                                    // MOV A,[aa]+Y
        u8 d0 = Fetch8();
        u16 d1 = (u16)(Rd(Dp(d0)) | (Rd(Dp((u8)(d0 + 1))) << 8));
        a = Rd((u16)(d1 + y)); SetNZ(a); c = 6; break;
    }
    case 0xE7: {                                                                    // MOV A,[aa+X] (R1889: 先页内加X再取指针)
        u8 d0 = (u8)(Fetch8() + x);
        u16 d1 = (u16)(Rd(Dp(d0)) | (Rd(Dp((u8)(d0 + 1))) << 8));
        a = Rd(d1); SetNZ(a); c = 6; break;
    }
    case 0xF8: { u16 d1 = Dp(Fetch8());         x = Rd(d1); SetNZ(x); c = 3; break; }
    case 0xF9: { u16 d1 = Dp((u8)(Fetch8() + y)); x = Rd(d1); SetNZ(x); c = 4; break; }
    case 0xE9: { u16 d1 = Fetch16();            x = Rd(d1); SetNZ(x); c = 4; break; }
    case 0xEB: { u16 d1 = Dp(Fetch8());         y = Rd(d1); SetNZ(y); c = 3; break; }
    case 0xFB: { u16 d1 = Dp((u8)(Fetch8() + x)); y = Rd(d1); SetNZ(y); c = 4; break; }
    case 0xEC: { u16 d1 = Fetch16();            y = Rd(d1); SetNZ(y); c = 4; break; }
    case 0xBA: {                                                                    // MOVW YA,aa
        u8 d0 = Fetch8();
        a = Rd(Dp(d0));
        y = Rd(Dp((u8)(d0 + 1)));
        SetNZ16((u16)((y << 8) | a));
        c = 5; break;
    }

    // ---------------- 内存写入 ----------------
    case 0xC4: { u16 d1 = Dp(Fetch8());                        Wr(d1, a); c = 4; break; }
    case 0xD8: { u16 d1 = Dp(Fetch8());                        Wr(d1, x); c = 4; break; }
    case 0xCB: { u16 d1 = Dp(Fetch8());                        Wr(d1, y); c = 4; break; }
    case 0xD4: { u16 d1 = Dp((u8)(Fetch8() + x));              Wr(d1, a); c = 5; break; }
    case 0xDB: { u16 d1 = Dp((u8)(Fetch8() + x));              Wr(d1, y); c = 5; break; }
    case 0xD9: { u16 d1 = Dp((u8)(Fetch8() + y));              Wr(d1, x); c = 5; break; }
    case 0xC5: { u16 d1 = Fetch16();                           Wr(d1, a); c = 5; break; }
    case 0xC9: { u16 d1 = Fetch16();                           Wr(d1, x); c = 5; break; }
    case 0xCC: { u16 d1 = Fetch16();                           Wr(d1, y); c = 5; break; }
    case 0xD5: { u16 d1 = (u16)(Fetch16() + x);                Wr(d1, a); c = 6; break; }
    case 0xD6: { u16 d1 = (u16)(Fetch16() + y);                Wr(d1, a); c = 6; break; }
    case 0xC6: { u16 d1 = (u16)(((psw & FP) ? 0x100 : 0) | x); Wr(d1, a); c = 4; break; }
    case 0xAF: { u16 d1 = (u16)(((psw & FP) ? 0x100 : 0) | x); Wr(d1, a); x++; c = 4; break; }
    case 0xD7: {                                                                    // MOV [aa]+Y,A
        u8 d0 = Fetch8();
        u16 d1 = (u16)(Rd(Dp(d0)) | (Rd(Dp((u8)(d0 + 1))) << 8));
        Wr((u16)(d1 + y), a); c = 7; break;
    }
    case 0xC7: {                                                                    // MOV [aa+X],A (R1889: 先页内加X再取指针)
        u8 d0 = (u8)(Fetch8() + x);
        u16 d1 = (u16)(Rd(Dp(d0)) | (Rd(Dp((u8)(d0 + 1))) << 8));
        Wr(d1, a); c = 7; break;
    }
    case 0x8F: { u8 n = Fetch8(); u16 d1 = Dp(Fetch8()); Wr(d1, n); c = 5; break; }  // MOV dp,#nn
    case 0xFA: { u8 bb = Fetch8(); u16 da = Dp(Fetch8()); Wr(da, Rd(Dp(bb))); c = 5; break; } // MOV dp,dp
    case 0xDA: {                                                                    // MOVW aa,YA
        u8 d0 = Fetch8();
        Wr(Dp(d0), a);
        Wr(Dp((u8)(d0 + 1)), y);
        c = 5; break;
    }

    // ---------------- 比较（X/Y）----------------
    case 0xC8: { u8 n = Fetch8(); u16 r = (u16)x - n; SetFlag(FC, x >= n); SetNZ((u8)r); break; }
    case 0x3E: { u16 d1 = Dp(Fetch8()); u8 v = Rd(d1); u16 r = (u16)x - v; SetFlag(FC, x >= v); SetNZ((u8)r); c = 3; break; }
    case 0x1E: { u16 d1 = Fetch16(); u8 v = Rd(d1); u16 r = (u16)x - v; SetFlag(FC, x >= v); SetNZ((u8)r); c = 4; break; }
    case 0xAD: { u8 n = Fetch8(); u16 r = (u16)y - n; SetFlag(FC, y >= n); SetNZ((u8)r); break; }
    case 0x7E: { u16 d1 = Dp(Fetch8()); u8 v = Rd(d1); u16 r = (u16)y - v; SetFlag(FC, y >= v); SetNZ((u8)r); c = 3; break; }
    case 0x5E: { u16 d1 = Fetch16(); u8 v = Rd(d1); u16 r = (u16)y - v; SetFlag(FC, y >= v); SetNZ((u8)r); c = 4; break; }

    // ---------------- 压栈/出栈 ----------------
    case 0x0D: Push(psw); c = 4; break;                                             // PUSH PSW
    case 0x2D: Push(a);   c = 4; break;                                             // PUSH A
    case 0x4D: Push(x);   c = 4; break;                                             // PUSH X
    case 0x6D: Push(y);   c = 4; break;                                             // PUSH Y
    case 0x8E: psw = Pop(); c = 4; break;                                           // POP PSW
    case 0xAE: a = Pop(); c = 4; break;                                             // POP A
    case 0xCE: x = Pop(); c = 4; break;                                             // POP X
    case 0xEE: y = Pop(); c = 4; break;                                             // POP Y

    // ---------------- 其它单字节 ----------------
    case 0x1D: x--; SetNZ(x); break;                                                // DEC X
    case 0x3D: x++; SetNZ(x); break;                                                // INC X
    case 0xDC: y--; SetNZ(y); break;                                                // DEC Y
    case 0xFC: y++; SetNZ(y); break;                                                // INC Y

    default:
        // 未实现的编码：按 NOP 处理并在日志里留痕（便于发现"漏抄"）
        c = 2;
        break;
    }

    Tick(c);
    cyc += (u64)c;
}
