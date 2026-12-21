// ============================================================================
// zx.h —— R1181：ZX Spectrum 48K 最小核（Z80 + ULA 位图）
//
// 规格出处：docs/ZX_CHECKLIST.md（R1170 建立）
// 已实现：内存图 + ULA 位图 + 属性 + 边框 + 蜂鸣器 + 键盘半行
//   内存：ROM 0x0000–0x3FFF（16KB） / RAM 0x4000–0xFFFF（48KB）
//   位图：0x4000，属性 0x5800
//   端口：0xFE 写 = 边框(bit0-2) + 蜂鸣器(bit4)；读 = 键盘半行（A8–A15 选行）
//   R1186 50Hz 帧中断（IM 1/2/0）· R1187 闪烁 bit7 · R1188 逐扫描线光栅化
//   R1189/R1196 争用（可见期插等待）· R1190 .tap · R1191 .sna
//   R1194/R1202 .z80（v1 + v2/v3 + RLE）· R1201 像素级多色（32 段 x 4 T-state）
// 仍未做（见 docs/ZX.md 缺口表）：128K 的 0x7FFD 分页、AY-3-8912、
//   每 T-state 的精确时序、商业游戏可玩性
// ============================================================================
#pragma once
#include "../common.h"
#include "md_z80.h"
#include <string>
#include <vector>

class ZX {
public:
    // 输出画面：320×240（边框 + 居中的 256×192 ULA 区）
    static const int kW = 320;
    static const int kH = 240;
    static const int kUlaX = 32;        // ULA 区左上角
    static const int kUlaY = 24;

    std::vector<u8> rom;                // 16KB
    u8 ram[0xC000] = {};                // 0x4000–0xFFFF
    u16 fb[kW * kH] = {};

    u8 border = 0;                      // 端口 0xFE 低 3 位
    u8 beeper = 0;                      // 端口 0xFE bit4
    u8 kbMatrix[8] = {};                // 每行 5 位，1 = 按下
    u16 kbAddrHigh = 0xFFFF;            // 最近一次读端口的高 8 位
    u8 flashPhase = 0;                  // R1187: 闪烁相位（每 16 帧翻转，渲染时交换墨/纸）
    int frame = 0;
    int irqCount = 0;               // R1186: 已发出的帧中断数
    static const int kLines = 312;      // R1188: 每帧扫描线数
    static const int kLineCycles = 224; // R1188: 每行 T-state（69888 / 312）
    static const int kVisibleCycles = 128;  // R1196: 每行可见期 T-state
    static const int kWaitsPerLine = 96;    // R1189: 整行争用上限（R1196 起改用 kWaitPerAccess，此项保留）
    static const int kWaitPerAccess = 6;    // R1196: 可见期内一次争用访问的等待
    int contendedAccess = 0;                // R1189: 本行是否有争用访问
    long contendedTotal = 0;                // R1189: 累计等待周期
    int  linePos = 0;                      // R1196: 本行已跑过的 T-state

    Z80 z80;
    long z80CyclesPerFrame = 69888;     // 3.5MHz / 50Hz

    ZX()
    {
        z80.ctx = this;
        z80.Rd = &ZX::RdStub;
        z80.Wr = &ZX::WrStub;
        z80.In = &ZX::InStub;
        z80.Out = &ZX::OutStub;
        z80.In16 = &ZX::In16Stub;       // R1205: 16 位端口（区分 0x7FFD / 0xBFFD / 0xFFFD）
        z80.Out16 = &ZX::Out16Stub;
    }

    static u8 RdStub(void* c, u16 a) { return ((ZX*)c)->Rd(a); }
    static void WrStub(void* c, u16 a, u8 v) { ((ZX*)c)->Wr(a, v); }
    static u8 InStub(void* c, u8 p) { return ((ZX*)c)->In(p); }
    static void OutStub(void* c, u8 p, u8 v) { ((ZX*)c)->Out(p, v); }

    void Reset();
    bool LoadROM(const std::string& path, std::string& err);
    bool LoadTAP(const std::string& path, std::string& err);   // R1190
    bool LoadSNA(const std::string& path, std::string& err);   // R1191
    bool LoadZ80(const std::string& path, std::string& err);   // R1194
    int  tapBlocks = 0;                 // R1190: 已装载的 TAP 块数
    int  tapBytes = 0;                  // R1190: 已装载的数据字节数
    u16  tapEntry = 0;                  // R1190: 数据块起始地址（装载后 PC 指向它）
    int  z80Version = 0;                // R1202: 已装载的 .z80 版本（1/2/3）
    // R1204: 128K 分页 —— 页 0/5/2 复用 ram，其余 5 页在 extBank
    u8   extBank[5][0x4000] = {};       // 页 1 / 3 / 4 / 6 / 7
    int  bankAtC000 = 0;                // 端口 0x7FFD bit0-2（默认 0）
    bool pagingLocked = false;          // 端口 0x7FFD bit5（置位后不可再改）
    int  screenBank = 5;                // 端口 0x7FFD bit3：5 或 7
    int  romSel = 0;                    // 端口 0x7FFD bit4
    static int BankSlot(int bank)       // 页号 → extBank 下标（-1 表示在 ram 里）
    {
        switch (bank) {
        case 1: return 0;
        case 3: return 1;
        case 4: return 2;
        case 6: return 3;
        case 7: return 4;
        default: return -1;             // 0 / 2 / 5 在 ram 里
        }
    }
    u8* BankPtr(int bank);              // 页号 → 16KB 指针
    void Out7FFD(u8 v);                  // R1204: 端口 0x7FFD（128K 分页）
    // R1205: 16 位端口（三个 0xFD 端口靠高字节区分）
    static u8 In16Stub(void* c, u16 a) { return ((ZX*)c)->In16(a); }
    static void Out16Stub(void* c, u16 a, u8 v) { ((ZX*)c)->Out16(a, v); }
    u8   In16(u16 addr);
    void Out16(u16 addr, u8 v);
    int  lastPortAddr = -1;             // R1205: 最近一次访问的端口地址（诊断/考卷用）

    // R1206: AY-3-8912
    u8   ayReg[16] = {};                // 16 个寄存器
    int  aySel = 0;                     // 当前选中的寄存器
    int  ayClockAcc = 0;                // 时钟累加器（CPU 2 周期 = AY 1 拍）
    int  ayToneCnt[3] = {};             // 三个声道的音调计数器
    int  ayToneOut[3] = {};             // 三个声道的方波输出（0/1）
    int  ayNoiseCnt = 0;                // 噪声计数器
    int  ayNoiseOut = 0;                // 噪声输出（0/1）
    u32  ayLfsr = 1;                    // 17 位 LFSR
    int  ayEnvPos = 0;                  // 包络位置（0-15）
    int  ayEnvStep = 0;                 // 包络内步进计数
    int  ayEnvVol = 0;                  // 包络当前音量（0-15）
    bool ayEnvHold = false;             // 包络是否已停在末端
    int  ayLevel = 0;                   // 混合后的输出电平（0-3*15）
    void AyStep(int cpuCycles);         // R1206: 推进 AY
    int  AyChannelVol(int ch);          // R1206: 某声道的有效音量

    // R1207: 音频环（与 MSX 的 psgRing 同构）
    static const int kAyRate = 32768;    // 采样率
    short ayRing[4096 * 2] = {};         // 交错立体声
    int   ayRd = 0, ayWr = 0;            // 环形读写指针
    long  audioAcc = 0;                  // 采样时刻累加器
    int   audioPushed = 0;               // 已推入的样本对（诊断）
    void PushAudioSample();              // R1207: 采一次样
    void RunFrame();
    void RenderFrame();
    void RenderScanline(int line);   // R1188: 光栅化单行（line 0–311）
    void RenderChunk(int line, int chunk);   // R1201: 渲染一行中的 8 像素（chunk 0–31）
    static const int kChunksPerLine = 32;    // R1201: 每行 32 段 x 8 像素
    static const int kCyclesPerChunk = 4;    // R1201: 128 可见期 / 32 段
    void SetKeys(u16 keymask);       // NDS 掩码 → 键盘矩阵（T7 起使用）

    u8   Rd(u16 a);
    void Wr(u16 a, u8 v);
    u8   In(u8 port);
    u8   ReadPortFE(u16 addr);      // R1181: 按完整 16 位地址读（A8–A15 选半行）
    void Out(u8 port, u8 v);

    // 位图地址：第三区交错的经典公式（docs/ZX_CHECKLIST.md 一、）
    static u16 BitmapAddr(int x, int y)
    {
        return (u16)(0x4000 + ((y & 0xC0) << 5) + ((y & 0x07) << 8) + ((y & 0x38) << 2) + x);
    }
    static u16 AttrAddr(int x, int y)
    {
        return (u16)(0x5800 + (y >> 3) * 32 + (x >> 3));
    }

    // ---- 存档 ----
    bool SaveState(std::vector<u8>& out) const;
    bool LoadState(const std::vector<u8>& in);
    static const int kSaveVersion = 6;   // R1206: v6 追加 AY 状态
};
