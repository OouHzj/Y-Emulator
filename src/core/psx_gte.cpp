// ============================================================================
// R1001: GTE 实现 —— RTPS 的矩阵/平移段
//   MAC1 = (TRX<<12) + RT11*VX + RT12*VY + RT13*VZ
//   IR1  = MAC1 >> shift，饱和到 s16 并置 FLAG
// ============================================================================
#include "psx_gte.h"

Gte g_gte;

void Gte::RtpsMatrix(int base)
{
    s16 vx, vy, vz;
    GetVec(base, vx, vy, vz);
    const int sh = Shift();

    mac[1] = ((s64)(s16)cr[9] << 12) + (s64)(s16)cr[0] * vx + (s64)(s16)cr[1] * vy + (s64)(s16)cr[2] * vz;
    mac[2] = ((s64)(s16)cr[10] << 12) + (s64)(s16)cr[3] * vx + (s64)(s16)cr[4] * vy + (s64)(s16)cr[5] * vz;
    mac[3] = ((s64)(s16)cr[11] << 12) + (s64)(s16)cr[6] * vx + (s64)(s16)cr[7] * vy + (s64)(s16)cr[8] * vz;

    ir[1] = SatIR(mac[1] >> sh);
    ir[2] = SatIR(mac[2] >> sh);
    ir[3] = SatIR(mac[3] >> sh);

    // 结果回写数据寄存器（真 GTE 的 IR1..3 也映射到 dr[9..11] 的低 16 位）
    dr[9] = (u32)(u16)(s16)ir[1] | ((u32)(u16)(s16)ir[2] << 16);
    dr[10] = (u32)(u16)(s16)ir[3];
}

void Gte::RtptMatrix()
{
    RtpsMatrix(0);
    RtpsMatrix(2);
    RtpsMatrix(4);
}

// ============================================================================
// R1002: RTPS 投影除法段
//   MAC0 = (H * 0x20000) / IR3        —— 除零时饱和并置 FLAG bit17
//   IR0  = MAC0 >> 12（饱和）
//   SX2  = IR1 * IR0 + OFX            —— SX = SX2 >> 16
//   SY2  = IR2 * IR0 + OFY            —— SY = SY2 >> 16
// ============================================================================
void Gte::Proj()
{
    const s32 H = (s32)(cr[26] & 0xFFFF);   // R1002b: H 是 u16，不能按有符号取
    const s32 OFX = cr[24];
    const s32 OFY = cr[25];

    const s64 num = (s64)H * 0x20000;
    if (ir[3] == 0) {
        mac[0] = (num >= 0) ? (s64)0x7FFFFFFF : -(s64)0x80000000;
        flag |= 0x00020000u;   // 除零溢出标志
    } else {
        mac[0] = num / (s64)ir[3];
    }
    ir[0] = SatIR(mac[0] >> 12);

    const s64 sx2 = (s64)ir[1] * (s64)ir[0] + (s64)OFX;
    const s64 sy2 = (s64)ir[2] * (s64)ir[0] + (s64)OFY;
    s32 sx = (s32)(sx2 >> 16);
    s32 sy = (s32)(sy2 >> 16);
    if (sx < -1024) { sx = -1024; flag |= 0x00010000u; }
    if (sx > 1023) { sx = 1023; flag |= 0x00010000u; }
    if (sy < -1024) { sy = -1024; flag |= 0x00004000u; }
    if (sy > 1023) { sy = 1023; flag |= 0x00004000u; }

    dr[12] = (u32)(u16)(s16)sx | ((u32)(u16)(s16)sy << 16);
}

// ============================================================================
// R1003: NCLIP —— 屏幕坐标叉积，符号即三角形的绕向
//   SX0..SY2 分别取自 dr[12]（SXYP）、dr[13]（SXYP2）、dr[14]（SXYP3）
// ============================================================================
static inline s32 SxOf(s32 v) { return (s32)(s16)(v & 0xFFFF); }
static inline s32 SyOf(s32 v) { return (s32)(s16)((v >> 16) & 0xFFFF); }

void Gte::Nclip()
{
    const s32 x0 = SxOf(dr[12]), y0 = SyOf(dr[12]);
    const s32 x1 = SxOf(dr[13]), y1 = SyOf(dr[13]);
    const s32 x2 = SxOf(dr[14]), y2 = SyOf(dr[14]);
    mac[0] = (s64)x0 * y1 + (s64)x1 * y2 + (s64)x2 * y0
           - (s64)x0 * y2 - (s64)x1 * y0 - (s64)x2 * y1;
    // FLAG bit31 反映 MAC0 的符号（真 GTE 的行为）
    if (mac[0] < 0) flag |= 0x80000000u; else flag &= ~0x80000000u;
}

// ============================================================================
// R1003: AVSZ3 / AVSZ4 —— 平均 Z 送 OTZ
//   MAC0 = ZSF * (SZ1 + SZ2 + SZ3)    AVSZ3
//   MAC0 = ZSF * (SZ0 + SZ1 + SZ2 + SZ3)  AVSZ4
//   OTZ  = MAC0 >> 12，饱和到 u16
// ============================================================================
void Gte::Avsz3()
{
    const s32 zsf = (s32)(u16)cr[29];
    mac[0] = (s64)zsf * ((s64)(u16)dr[17] + (s64)(u16)dr[18] + (s64)(u16)dr[19]);
    const s64 otz = mac[0] >> 12;
    if (otz > 0xFFFF) { dr[7] = 0xFFFF; flag |= 0x00040000u; }
    else if (otz < 0) { dr[7] = 0; flag |= 0x00040000u; }
    else dr[7] = (u32)otz;
}

void Gte::Avsz4()
{
    const s32 zsf = (s32)(u16)cr[30];
    mac[0] = (s64)zsf * ((s64)(u16)dr[16] + (s64)(u16)dr[17] + (s64)(u16)dr[18] + (s64)(u16)dr[19]);
    const s64 otz = mac[0] >> 12;
    if (otz > 0xFFFF) { dr[7] = 0xFFFF; flag |= 0x00040000u; }
    else if (otz < 0) { dr[7] = 0; flag |= 0x00040000u; }
    else dr[7] = (u32)otz;
}

// ============================================================================
// R1003: SQR —— IR 的平方
// ============================================================================
void Gte::Sqr()
{
    mac[1] = (s64)ir[1] * ir[1] + (s64)ir[0] * ir[0];
    mac[2] = (s64)ir[2] * ir[2];
    mac[3] = (s64)ir[3] * ir[3];
    ir[1] = SatIR(mac[1] >> Shift());
    ir[2] = SatIR(mac[2] >> Shift());
    ir[3] = SatIR(mac[3] >> Shift());
}

// ============================================================================
// R1038: MVMVA
//   MAC1..3 = 平移 + M * V（M 的 9 个系数按 3x3 行优先）
//   IR1..3  = MAC >> (sf ? 0 : 12)，饱和
// ============================================================================
void Gte::Mvmva(int mx, int vx, int tx, int sf, int lm)
{
    static const int kMatrixBase[4] = { 0, 8, 16, 0 };   // ★ R1463：mx=3 为 reserved，归 0（此前 [3] 越界读）
    const int mb = kMatrixBase[mx & 3];

    s32 x = 0, y = 0, z = 0;
    switch (vx & 3) {
    case 0: x = (s16)(dr[0] & 0xFFFF); y = (s16)((dr[0] >> 16) & 0xFFFF); z = (s16)(dr[1] & 0xFFFF); break;
    case 1: x = (s16)(dr[2] & 0xFFFF); y = (s16)((dr[2] >> 16) & 0xFFFF); z = (s16)(dr[3] & 0xFFFF); break;
    case 2: x = (s16)(dr[4] & 0xFFFF); y = (s16)((dr[4] >> 16) & 0xFFFF); z = (s16)(dr[5] & 0xFFFF); break;
    default: x = ir[1]; y = ir[2]; z = ir[3]; break;
    }

    s64 txv = 0, tyv = 0, tzv = 0;
    switch (tx & 3) {
    case 0: txv = (s64)(s16)cr[9] << 12; tyv = (s64)(s16)cr[10] << 12; tzv = (s64)(s16)cr[11] << 12; break;
    case 1: txv = (s64)(s32)cr[13];      tyv = (s64)(s32)cr[14];       tzv = (s64)(s32)cr[15];       break;
    case 2: txv = (s64)(s32)cr[21];      tyv = (s64)(s32)cr[22];       tzv = (s64)(s32)cr[23];       break;
    default: break;
    }

    mac[1] = txv + (s64)(s16)cr[mb + 0] * x + (s64)(s16)cr[mb + 1] * y + (s64)(s16)cr[mb + 2] * z;
    mac[2] = tyv + (s64)(s16)cr[mb + 3] * x + (s64)(s16)cr[mb + 4] * y + (s64)(s16)cr[mb + 5] * z;
    mac[3] = tzv + (s64)(s16)cr[mb + 6] * x + (s64)(s16)cr[mb + 7] * y + (s64)(s16)cr[mb + 8] * z;

    const int sh = sf ? 0 : 12;
    ir[1] = lm ? SatIR(mac[1]) : SatIR(mac[1] >> sh);
    ir[2] = lm ? SatIR(mac[2]) : SatIR(mac[2] >> sh);
    ir[3] = lm ? SatIR(mac[3]) : SatIR(mac[3] >> sh);
}

// ============================================================================
// R1087: GPF / GPL
//   GPF: MACi = IR0 * IRi     GPL: MACi = IR0 * MACi（用旧 MAC）
//   sf=0 时结果右移 12；lm=1 时不移位直接饱和
// ============================================================================
void Gte::Gpf(int sf, int lm)
{
    const s64 in1 = ir[1], in2 = ir[2], in3 = ir[3];
    mac[1] = (s64)ir[0] * in1;
    mac[2] = (s64)ir[0] * in2;
    mac[3] = (s64)ir[0] * in3;
    const int sh = sf ? 0 : 12;
    ir[1] = lm ? SatIR(mac[1]) : SatIR(mac[1] >> sh);
    ir[2] = lm ? SatIR(mac[2]) : SatIR(mac[2] >> sh);
    ir[3] = lm ? SatIR(mac[3]) : SatIR(mac[3] >> sh);
}

void Gte::Gpl(int sf, int lm)
{
    const s64 in1 = mac[1], in2 = mac[2], in3 = mac[3];
    mac[1] = (s64)ir[0] * in1;
    mac[2] = (s64)ir[0] * in2;
    mac[3] = (s64)ir[0] * in3;
    const int sh = sf ? 0 : 12;
    ir[1] = lm ? SatIR(mac[1]) : SatIR(mac[1] >> sh);
    ir[2] = lm ? SatIR(mac[2]) : SatIR(mac[2] >> sh);
    ir[3] = lm ? SatIR(mac[3]) : SatIR(mac[3] >> sh);
}

// ============================================================================
// R1088: OP —— 右手系叉积 IR × V0
//   MAC1 = IR2*Vz - IR3*Vy
//   MAC2 = IR3*Vx - IR1*Vz
//   MAC3 = IR1*Vy - IR2*Vx
//   符号约定是**本文自定**的；真机 D 向量的寄存器来源未核实。
// ============================================================================
void Gte::Op(int sf, int lm)
{
    const s64 x = (s16)(dr[0] & 0xFFFF);
    const s64 y = (s16)((dr[0] >> 16) & 0xFFFF);
    const s64 z = (s16)(dr[1] & 0xFFFF);
    const s64 i1 = ir[1], i2 = ir[2], i3 = ir[3];
    mac[1] = i2 * z - i3 * y;
    mac[2] = i3 * x - i1 * z;
    mac[3] = i1 * y - i2 * x;
    const int sh = sf ? 0 : 12;
    ir[1] = lm ? SatIR(mac[1]) : SatIR(mac[1] >> sh);
    ir[2] = lm ? SatIR(mac[2]) : SatIR(mac[2] >> sh);
    ir[3] = lm ? SatIR(mac[3]) : SatIR(mac[3] >> sh);
}
