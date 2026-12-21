#pragma once
// ============================================================================
// R1027: PS1 SPU —— 最小通路
//   规格：PSX-SPX 的 SPU 章节（ADPCM block 布局与四个预测滤波器）
//   本轮：512KB 声音 RAM、SPUCNT/SPUSTAT、ADPCM 单块解码（28 采样）
//   未实现（明确记录）：24 声部的音高/包络、混响、CD 音源、定时中断
// ============================================================================
#include <cstdint>
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int16_t  s16;
typedef int32_t  s32;

struct Spu {
    u8  ram[512 * 1024] = {};
    u32 cnt = 0;
    u32 transferAddr = 0;   // R1113: 声音 RAM 传输地址       // 0x1F801DAA
    u32 stat = 0;      // 0x1F801DAE

    // R1028: 声部（只实现音量/音高/包络/循环，不做混响与插值）
    struct Voice {
        bool on = false;
        u32 addr = 0;          // 当前块在声音 RAM 的地址
        u32 startAddr = 0;     // R1029: 起始地址（KON 时从这里开始）
        u32 repeatAddr = 0;    // R1041: 循环地址（寄存器 0xE）
        u16 pitch = 0x1000;    // 0x1000 = 原速
        u16 volL = 0x3FFF, volR = 0x3FFF;
        s16 prev1 = 0, prev2 = 0;
        s16 block[28] = {};
        int blockPos = 28;     // 28 = 需要解下一块
        int frac = 0;          // 音高的小数累加
        int env = 0;           // 当前包络电平（0..0x7FFF）
        int envPhase = 0;      // 0=attack 1=decay 2=sustain 3=release
        int attack = 0x7FFF, decay = 0x1000, sustain = 0x4000;
        // R1067: 包络速率（由 ADSR1/ADSR2 的 shift 字段解出，非逐位精确）
        int rateA = 0x1000, rateD = 0x0800, rateR = 0x1000;
        int susLevel = 0x4000;
        // R1133: 0x4000>>13 = 2，旧代码 `>=13 ? 1` 把这一档跳过了（4 直接到 1）。
        static int ShiftToRate(u32 shift) { return (shift >= 14) ? 1 : (int)(0x4000u >> shift); }
    };
    Voice voices[24];
    u32 mixSamples = 0;

    // R1048: 混响最小通路 —— 两个反馈梳状滤波器（延迟线放在声音 RAM 的工作区）
    u32 reverbBase = 0x70000;      // 工作区基址（RAM 高段，避开 512KB 末尾）
    u32 reverbD1 = 1024;           // 梳状 1 延迟（单位：采样）
    u32 reverbD2 = 768;            // 梳状 2 延迟
    int reverbWet = 0;             // 0 = 关；0..127 = 湿声比例
    // R1118: 三个增益寄存器（本项目约定：fb = 值/128；默认 96 对应原 3/4 反馈）
    u32 reverbFbWall = 96;         // 0x1C6 vWALL
    u32 reverbFbComb1 = 96;        // 0x1C8 vCOMB1
    u32 reverbFbComb2 = 96;        // 0x1CA vCOMB2
    u32 revPos1 = 0, revPos2 = 0;

    s16 RamS16(u32 byteOff) const {
        const u32 o = byteOff & 0x7FFFF;
        return (s16)((u16)ram[o] | ((u16)ram[(o + 1) & 0x7FFFF] << 8));
    }
    void SetRamS16(u32 byteOff, s16 v) {
        const u32 o = byteOff & 0x7FFFF;
        ram[o] = (u8)((u16)v & 0xFF);
        ram[(o + 1) & 0x7FFFF] = (u8)(((u16)v >> 8) & 0xFF);
    }

    void NoteOn(int v, u32 addr);
    void NoteOff(int v);
    void Render(s16* out, int frames);   // 交错立体声
    void RegWr(u32 off, u32 v);         // R1029: 0x1F801C00 段寄存器写入

    void Reset() {
        for (int i = 0; i < (int)sizeof(ram); i++) ram[i] = 0;
        cnt = stat = 0;
        transferAddr = 0;
        mixSamples = 0;
        reverbBase = 0x70000;
        reverbD1 = 1024;
        reverbD2 = 768;
        reverbWet = 0;
        reverbFbWall = 96;
        reverbFbComb1 = 96;
        reverbFbComb2 = 96;
        revPos1 = revPos2 = 0;
        for (int i = 0; i < 24; i++) voices[i] = Voice();
    }

    static s16 Clamp16(s32 v) { return (s16)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v)); }

    // 解一块 16 字节 ADPCM：1 字节头（shift 低 4 位、filter 高 4 位）+ 14 字节 = 28 个 4bit 采样
    void DecodeBlock(const u8* in, s16* out28, s16& prev1, s16& prev2) const;
};

extern Spu g_spu;
