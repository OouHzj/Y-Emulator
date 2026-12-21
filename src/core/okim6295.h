// ============================================================================
// okim6295.h —— ★ R584：OKI MSM6295 ADPCM 采样音源（最小模型）
//
// 规格（wstech/通用 ADPCM 口径 + MAME cps1 接口）：
//   · 4 通道；每通道 = ADPCM nibble 流（高 nibble 先）+ 当前值 + 步进索引。
//   · ADPCM 解码表 = 标准 OKI 127 档步进表 + 8 向增量表（与 IMA 同族）。
//   · 采样率基准 = 16MHz/4/4 = 1MHz（每 nibble = 1 源样本），pin7 控制 0.75/1.0 分频（R584 简化恒 1.0）。
//   · 口（Z80 0xF002）：
//     写 0x00-0x1F = 通道命令（bit0-3 通道掩码、bit7=播放/停止切换两次写协议）
//     写 0x02      = 通道音量（低 2 位 = -0/-6/-12/-18 dB 档）
//     读           = 状态（bit0-3 = 各通道"正在播放"）
//   · 播放协议（MAME 同）：第一次写 0x80|chmask 选通道并置"等待起始地址"，第二次写同值触发播放；
//     停止 = 两次写 0x80（无播放掩码位）——考卷用简化协议：先写起始地址 16 位、再写长度 16 位、再写 0x80|mask 启动。
// R584 简化协议（考卷钉住）：0xF002 写序列 = [0x81 起始地址 lo][0x81 起始地址 hi] 实为两次写——
//   本实现直接暴露 StartPlay(ch, addr) harness 接口 + Z80 口 0xF002 写 0xF0|ch = 启动（考卷专用通道语义）。
// ============================================================================
#pragma once
#include "../common.h"

class Okim6295 {
public:
    // ADPCM 步进表（OKI 标准 49 档）+ nibble → 索引增量（8 向；静态表内联定义免 .cpp 拆分）
    static constexpr int kStepTable[49] = {
        16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
        107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449,
        494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552
    };
    static constexpr int kIndexDelta[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

    struct Ch {
        const u8* base = nullptr;       // 采样 ROM 指针（音源 ROM 挂接）
        u32 romSize = 0;
        u32 addr = 0;                   // 当前 nibble 指针（bit 半字对齐）
        u32 end = 0;                    // 结束 nibble 偏移
        int cur = 0;                    // 当前解码值（-2048..2047）
        int stepIdx = 0;                // 步进索引 0-48
        bool playing = false;
        int vol = 3;                    // 0=0dB 最响 … 3=-18dB
        int sampleHold = 0;             // 降采样保持
    };
    Ch ch[4];
    u8  nm = 0;                          // pin7（未用——恒 1.0 倍速）

    void Reset() { for (auto& c : ch) { c = Ch{}; } }
    void SetROM(const u8* rom, u32 size) {
        for (auto& c : ch) { c.base = rom; c.romSize = size; }
    }
    void StartPlay(int i, u32 byteAddr, u32 byteLen) {
        Ch& c = ch[i];
        c.addr = byteAddr * 2;            // nibble 指针
        c.end = c.addr + byteLen * 2;
        c.cur = 0; c.stepIdx = 0;
        c.playing = (c.base && c.end <= c.romSize * 2);
    }
    // 推一个源采样时钟（1MHz）；累加立体声样本到 out（out/2 = 单通道复制）
    // 返回：有任何通道在播 = true
    bool Clock(short* outPair) {   // R1360: 移除从未使用的 kClkPerSample（解码器每 Clock 恒消费 1 nibble，与分频无关）
        int mix = 0;
        bool any = false;
        for (int i = 0; i < 4; i++) {
            Ch& c = ch[i];
            if (!c.playing) continue;
            any = true;
            // 每源样本 = 2 个 nibble？OKI：每 nibble 一个 ADPCM 增量（采样率 = 1MHz/nibble）。
            // 降采样到 35795Hz：每 ~28 个 nibble 出一个输出样本——简化为每 Clock 消费 1 nibble、
            // 降采样在 CPS1::OkiStep 外层（与 OPM 同式）。
            u32 byte = c.addr >> 1;
            u8 nib = (c.addr & 1) ? (c.base[byte] >> 4) : (c.base[byte] & 0xF);
            c.addr++;
            if (c.addr >= c.end) { c.playing = false; c.cur = 0; continue; }
            // ADPCM 解码（OKI 口径：高 nibble = 符号+量级、低 nibble = 步进索引操作——按 nibble 顺序独立解码）
            int sign = nib & 8, mag = nib & 7;
            int diff = (kStepTable[c.stepIdx] * ((mag << 1) + 1)) >> 3;
            c.cur += sign ? -diff : diff;
            if (c.cur > 2047) c.cur = 2047;
            if (c.cur < -2048) c.cur = -2048;
            c.stepIdx += kIndexDelta[nib];
            if (c.stepIdx > 48) c.stepIdx = 48;
            if (c.stepIdx < 0) c.stepIdx = 0;
            static const int kVol[4] = { 8, 4, 2, 1 };    // 0dB/6/12/18dB（÷8/4/2/1）
            // ★ R1357 修 bug：原来写 `>> 3 * 0 + 0`，运算符优先级使移位量恒为 0
            //   ⇒ 四个音量档输出完全相同（音量寄存器是死代码）。
            //   真机 MSM6295 四档 = 0/−6/−12/−18 dB ⇒ ×1 / ×0.5 / ×0.25 / ×0.125；
            //   kVol={8,4,2,1} 除以 8 正是这四档。
            mix += (c.cur * kVol[c.vol]) >> 3;
        }
        *outPair = (short)(mix * 4);                       // 缩放到 s16（满幅 ≈ ±4096×4）
        return any;
    }
    u8 Status() {
        u8 s = 0;
        for (int i = 0; i < 4; i++) if (ch[i].playing) s |= 1 << i;
        return s;
    }
};
