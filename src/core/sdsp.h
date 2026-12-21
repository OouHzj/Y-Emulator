// ============================================================================
// sdsp.h —— ★ 第 109 轮：SFC 的 S-DSP（8 声道采样音源）
//
// 规格 = tools/ref/fullsnes.txt「SNES APU DSP ...」六节：
//   · BRR 采样格式（9 字节块 = 1 头字节 + 8 数据字节 = 16 个 4bit 半字节，
//     头字节 = 移位(bit7-4) / 滤波器(bit3-2) / 循环标志(bit1-0)）；
//   · 音高：x2/x3 组成 14 位，1000h = 32000Hz（即每输出样本前进 pitch/1000h 个样本）；
//   · ADSR/GAIN：Attack/Decay/Sustain + 四种 GAIN 模式，速率表 = 1/3/5 SHL n；
//   · 音量：x0/x1 每声道 8 位有符号，0C/1C 主音量；
//   · 控制：4C/5C/6C/7C（KON/KOFF/FLG/ENDX），FLG 低 5 位 = 噪声时钟；
//   · 回声：0D/2C/3C/4D-7D/7D（EFB/EVOL/FIR/EDL）。
//
// 本轮做了**插值简化**：真机用 4 点高斯插值，这里用线性插值（音准正确、音色偏亮）。
// 诚实登记在 r109 报告里；要更高保真再补高斯系数表。
// ============================================================================
#pragma once
#include "../common.h"

class SDSP {
public:
    // ---------------- 寄存器文件 ----------------
    u8 reg[0x80] = {};

    // ---------------- 每声道状态 ----------------
    struct Voice {
        int  brrAddr = 0;        // 当前 BRR 块地址
        int  brrNext = 0;        // 下一块地址（块尾预取）
        int  loopAddr = 0;       // 循环地址
        int  bufp[16] = {};      // 解码后的 16 个样本（一块 9 字节 = 16 个半字节）
        int  bufPos = 0;         // 下一个样本索引（0..15）
        int  cur = 0;            // 当前样本（15 位）
        int  old = 0, older = 0; // 滤波器历史
        int  frac = 0;           // 音高小数累加（12 位）
        int  env = 0;            // 包络 11 位
        int  phase = 0;          // 0=attack 1=decay 2=sustain 3=release 4=gain
        int  envCnt = 0;         // 包络分频计数
        bool keyedOn = false;
        bool endx = false;
        int  lastOut = 0;        // 送进混音的 15 位样本
    } v[8];

    // ---------------- 全局 ----------------
    u8*  aram = nullptr;         // APU 64KB
    int  noiseLfsr = 0x4000;     // 15 位 LFSR
    int  noiseCnt = 0;
    int  noiseLevel = 0;
    int  echoPtr = 0;
    int  echoHist[8][2] = {};    // 8 抽头 FIR 历史（L/R）
    int  echoIdx = 0;

    // 输出（每个 32kHz 样本一对）
    s16 outL = 0, outR = 0;

    void Reset(u8* aramPtr);
    void Write(u8 addr, u8 val);       // 由 SPC700 的 F2/F3 调用
    u8   Read(u8 addr);
    void Sample();                     // 产生一个 32kHz 立体声样本

    // ★ R1436：测试钩子（DecodeBlock 保持 private，不改生产路径）
    void DecodeBlockForTest(int ch) { DecodeBlock(ch); }
    void StepEnvelopeForTest(int ch) { StepEnvelope(ch); }   // ★ R1437
    int  GaussForTest(int ch, int frac) { return Gauss(ch, frac); }   // ★ R1440

private:
    void DecodeBlock(int ch);          // 解码一个 9 字节 BRR 块
    void StepEnvelope(int ch);
    int  Gauss(int ch, int frac);      // 线性插值（见文件头说明）
};
