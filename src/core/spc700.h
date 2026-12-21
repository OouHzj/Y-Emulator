// ============================================================================
// spc700.h —— ★ 第 108 轮：SFC 的 APU 主 CPU（Sony SPC700 / S-SMP）
//
// 规格出处 = tools/ref/fullsnes.txt（本机离线，1.28MB）：
//   · 「SNES APU SPC700 CPU Overview / Load-Store / ALU / Jump-Control」四张指令表；
//   · 「SPC700 I/O Ports」（00F0h-00FFh）；
//   · 「SNES APU Main CPU Communication Port」（2140h-2143h 四字节双向信箱）；
//   · 「Boot ROM Disassembly」—— 连 64 字节 IPL 的机器码都给了（FFC0h-FFFFh）。
//
// 本轮（R108）只做 CPU + ARAM + I/O + 三个定时器 + IPL 引导握手；
// DSP（BRR/ADSR/回声/噪声）= R109，本轮 DSPADDR/DSPDATA 只做寄存器存储。
// ============================================================================
#pragma once
#include "../common.h"
#include "sdsp.h"            // ★ 第 109 轮：S-DSP 八声道
#include <cstring>

class SPC700 {
public:
    // ---------------- 寄存器 ----------------
    u8  a = 0, x = 0, y = 0, sp = 0xEF, psw = 0x02;
    u16 pc = 0xFFC0;
    u8  ram[0x10000] = {};      // 64KB ARAM
    u64 cyc = 0;                // 累计时钟（1.024MHz 基准）
    bool stopped = false;       // STOP（FFh）—— SNES 上没有唤醒源
    bool sleeping = false;      // SLEEP（EFh）
    // ★ 第 120 轮：差分对拍用的"纯 RAM 模式"——绕开 00F0-00FF 的 I/O 端口映射。
    //   否则随机用例的有效地址一旦落进端口区，C++ 读到端口、Python 读到 RAM，
    //   两边比的根本不是同一个东西（这正是首轮 15 条分歧的主因）。
    bool ramTestMode = false;

    // ---------------- I/O 端口（00F0h-00FFh）----------------
    u8  testReg = 0x0A;         // F0 TEST（软件不该改）
    u8  control = 0x80;         // F1 CONTROL：bit0-2 定时器使能 / bit7 ROM 使能
    u8  dspAddr = 0xFF;         // F2 DSPADDR
    u8  dspReg[0x80] = {};      // DSP 寄存器（R109 解释，本轮仅存储）
    u8  aux[2] = { 0xFF, 0xFF };// F8/F9 AUXIO（SNES 上未接）
    u8  tDiv[3] = { 0xFF, 0xFF, 0xFF };   // FA/FB/FC 分频
    u8  tOut[3] = {};                      // FD/FE/FF 输出（读后清零）
    int tCount[3] = {};                    // 分频计数（int：分频 00h=256 时 u8 会先自己回绕）
    int tAcc[3] = {};                      // 时钟残差（Tick 用）
    bool tEnabled[3] = { false, false, false };

    // ---------------- 与主 CPU 的四字节信箱 ----------------
    // 主 CPU 写 $2140-43 ⇒ mainToApu；SPC 写 F4-F7 ⇒ apuToMain（主 CPU 读 $2140-43）
    u8  mainToApu[4] = {};
    u8  apuToMain[4] = {};

    // ---------------- IPL 引导 ROM（64 字节）----------------
    static const int kIplSize = 64;
    static const u8  kIpl[kIplSize];

    // ---------------- DSP 与音频输出（★ 第 109 轮）----------------
    SDSP dsp;
    int  dspAcc = 0;                       // 32 时钟 = 1 个 32kHz 样本
    static const int kSampleRate = 32000;
    static const int kOutCap = 8192;       // 立体声样本环
    s16  outL[kOutCap] = {}, outR[kOutCap] = {};
    int  outWr = 0, outRd = 0;
    int  PopAudio(short* dst, int maxPairs);

    // ---------------- API ----------------
    void Reset();
    void Step();                     // 执行一条指令（含 I/O 副作用）
    void Tick(int cycles);           // 只推进定时器（DSP 节拍）
    int  Run(int cycles);            // 跑到累计 cycles，返回实际时钟数

    u8   Rd(u16 adr);
    void Wr(u16 adr, u8 v);

    bool Flag(u8 f) const { return (psw & f) != 0; }
    void SetFlag(u8 f, bool on) { if (on) psw |= f; else psw &= (u8)~f; }

    static const u8 FN = 0x80, FV = 0x40, FP = 0x20, FB = 0x10,
                      FH = 0x08, FI = 0x04, FZ = 0x02, FC = 0x01;

private:
    void SetNZ(u8 v) { psw = (u8)((psw & ~(FN | FZ)) | (v & FN) | (v ? 0 : FZ)); }
    void SetNZ16(u16 v) { psw = (u8)((psw & ~(FN | FZ)) | ((v >> 8) & FN) | (v ? 0 : FZ)); }
    u16  Dp(u8 aa) const { return (u16)(((psw & FP) ? 0x100 : 0) | aa); }
    u8   Fetch8() { u8 v = Rd(pc); pc++; return v; }
    u16  Fetch16() { u8 lo = Fetch8(); u8 hi = Fetch8(); return (u16)(lo | (hi << 8)); }
    void Push(u8 v) { Wr((u16)(0x100 | sp), v); sp--; }
    u8   Pop() { sp++; return Rd((u16)(0x100 | sp)); }
    void Push16(u16 v) { Push((u8)(v >> 8)); Push((u8)v); }
    u16  Pop16() { u8 lo = Pop(); u8 hi = Pop(); return (u16)(lo | (hi << 8)); }

    void AluOp(int kind, u8 v);   // 0=OR 1=AND 2=EOR 3=CMP 4=ADC 5=SBC
    u8   ShiftOp(int kind, u8 v); // 0=ASL 1=ROL 2=LSR 3=ROR 4=DEC 5=INC
};
