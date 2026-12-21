#pragma once
// ============================================================================
// R1001: PS1 GTE（几何变换引擎）—— 定点基础 + RTPS 的矩阵/平移段
//   规格：PSX-SPX 的 GTE 章节（MAC1..3 累加、IR 饱和、sf 移位位）
//   本轮范围：控制/数据寄存器、44 位 MAC、IR1..3 饱和、RTPS 的 MVMVA 段
//   未实现（明确记录）：投影除法（MAC0/UNR/H）、NCLIP/AVSZ/SQR 等其余命令
// ============================================================================
#include <cstdint>

typedef int8_t   s8;
typedef uint8_t  u8;
typedef int16_t  s16;
typedef uint16_t u16;
typedef int32_t  s32;
typedef uint32_t u32;
typedef int64_t  s64;

struct Gte {
    s32 dr[32] = {};      // 数据寄存器 v0..v2 / SXYP / SXYP2 …
    s32 cr[32] = {};      // 控制寄存器 RT11..RT33 / TRX..TRZ / H / DQA …
    s64 mac[4] = {};      // MAC0..MAC3
    s32 ir[4] = {};       // IR0..IR3
    u32 flag = 0;         // 饱和/溢出标志（bit30/31 = 负/正溢出）

    void Reset() {
        for (int i = 0; i < 32; i++) { dr[i] = 0; cr[i] = 0; }
        for (int i = 0; i < 4; i++) { mac[i] = 0; ir[i] = 0; }
        flag = 0;
    }

    // 饱和到 s16 并记录标志（真 GTE 的 IR 饱和行为）
    s32 SatIR(s64 v) {
        if (v > 32767) { flag |= 0x40000000u; return 32767; }
        if (v < -32768) { flag |= 0x80000000u; return -32768; }
        return (s32)v;
    }

    // IR 限幅（复位时不清标志，方便连续命令累积）
    s32 SatIR_NoFlag(s64 v) {
        if (v > 32767) return 32767;
        if (v < -32768) return -32768;
        return (s32)v;
    }

    void SetV0(s16 x, s16 y, s16 z) {
        dr[0] = (u32)(u16)x | ((u32)(u16)y << 16);
        dr[1] = (u32)(u16)z;
    }
    void SetV1(s16 x, s16 y, s16 z) {
        dr[2] = (u32)(u16)x | ((u32)(u16)y << 16);
        dr[3] = (u32)(u16)z;
    }
    void SetV2(s16 x, s16 y, s16 z) {
        dr[4] = (u32)(u16)x | ((u32)(u16)y << 16);
        dr[5] = (u32)(u16)z;
    }

    // 输入向量（数据寄存器里的 s16 三元组）
    void GetVec(int base, s16& x, s16& y, s16& z) const {
        x = (s16)(dr[base] & 0xFFFF);
        y = (s16)((dr[base] >> 16) & 0xFFFF);
        z = (s16)(dr[base + 1] & 0xFFFF);
    }

    // sf = FLAG 的 bit19：0 = 结果右移 12 位，1 = 不移
    int Shift() const { return (flag & 0x80000u) ? 0 : 12; }

    // RTPS 的矩阵 + 平移段：MAC1..3 = TR<<12 + RT * V
    void RtpsMatrix(int base);
    void RtptMatrix();     // 连续处理 V0/V1/V2（只算矩阵段）

    // R1038: MVMVA —— 通用矩阵×向量+平移
    //   mx: 0=RT(cr0..8) 1=L(cr8..16) 2=LR(cr16..24)
    //   vx: 0=V0 1=V1 2=V2 3=IR
    //   tx: 0=TR(cr9..11) 1=BK(cr13..15) 2=FC(cr21..23) 3=无
    //   注：L/LR 的寄存器序号取自常见资料，尚未与硬件逐位核对（见 PSX_NOTES）。
    void Mvmva(int mx, int vx, int tx, int sf, int lm);

    // R1087: GPF / GPL —— 用 IR0 作系数分别缩放 IR 或 MAC
    void Gpf(int sf, int lm);
    void Op(int sf, int lm);   // R1088: 外积 IR × V0（符号约定见 ref 文档）
    void Gpl(int sf, int lm);
    // R1002: 投影除法段 —— MAC0 = H*0x20000/IR3，IR0 由它右移 12 得到，
    //         SX = (IR1*IR0 + OFX) >> 16，SY 同理；结果打包进 dr[12]（SXYP）
    void Proj();
    // R1003: RTPS 全流程（矩阵段 + 投影段）
    void Rtps(int base) { RtpsMatrix(base); Proj(); }
    // R1003: 屏幕坐标叉积 —— MAC0 = 三角形有向面积的两倍
    void Nclip();
    // R1003: 平均 Z（OTZ 为 u16 饱和结果）
    void Avsz3();
    void Avsz4();
    // R1003: 平方 —— MAC1..3 = IR1..3 的平方（MAC1 另加 IR0^2）
    void Sqr();
};

extern Gte g_gte;
