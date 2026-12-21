// ============================================================================
// msx.h —— R1142：MSX1 最小核（Z80 + TMS9918 文本模式）
//
// 规格出处：docs/MSX.md（本轮建立）
// 本轮范围：内存图 + VDP 端口协议 + **文本模式 40×24 渲染** + 键盘矩阵 + 帧推进
//   内存图：ROM 0x0000–0x7FFF（卡带槽），RAM 0xC000–0xFFFF（8KB 镜像 4 次）
//   VDP 端口：0x98 数据 / 0x99 控制；键盘 PPI：0xA8 选行 / 0xA9 读列
// 未做（明确记录，见 docs/MSX.md）：图形模式（SCREEN 2/3）、精灵、PSG、磁盘
// ============================================================================
#pragma once
#include "../common.h"
#include "md_z80.h"
#include <string>
#include <vector>

class MSX {
public:
    static const int kW = 256;          // 输出画面宽（文本模式 240 居中）
    static const int kH = 192;

    std::vector<u8> rom;
    u8 ram[0x10000] = {};               // 0xC000–0xFFFF 用低 8KB 镜像
    u8 vram[0x4000] = {};
    u8 vdpRegs[24] = {};            // R1161: MSX VDP 有 R0–R23
    u16 vdpAddr = 0;
    u8  vdpLatch = 0;
    bool vdpLatchFull = false;
    u8  status = 0;                     // bit7 vblank / bit6 hblank / bit5 collision
    u16 fb[kW * kH] = {};
    int frame = 0;

    // 键盘矩阵：8 行 × 8 列，低有效
    u8 kbRow = 0;
    u8 kbMatrix[11] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };   // R1154: 11 行
    u8 ppiPortC = 0;                // R1154: 端口 C 低 3 位 = 行 8–10 选择
    u8 ppiCtrl = 0;                 // R1165: PPI 控制寄存器（0xAB），只锁存不解释模式位
    u8 padRow0 = 0xFF;                  // 行 8 = 方向键 + 空格
    u8 padRow1 = 0xFF;                  // 行 8 第二组
    u8 ppiPortA = 0;

    Z80 z80;
    long z80CyclesPerFrame = 59736;     // 60Hz 下约 3.58MHz 的每帧周期

    MSX() { z80.ctx = this; z80.Rd = &MSX::RdStub; z80.Wr = &MSX::WrStub; z80.In = &MSX::InStub; z80.Out = &MSX::OutStub; }

    static u8 RdStub(void* c, u16 a) { return ((MSX*)c)->Rd(a); }
    static void WrStub(void* c, u16 a, u8 v) { ((MSX*)c)->Wr(a, v); }
    static u8 InStub(void* c, u8 p) { return ((MSX*)c)->In(p); }
    static void OutStub(void* c, u8 p, u8 v) { ((MSX*)c)->Out(p, v); }

    void Reset();
    bool LoadROM(const std::string& path, std::string& err);
    void RunFrame();

    // ★ R1368：VBlank 中断（IE0 = R1 bit5）。抽出来便于考卷单独驱动。
    void VdpIrqTick();
    void RenderFrame();
    void BuildTextFont();               // 把 5×7 字库铺进 VRAM 的图案表（供样例用）
    void RenderSprites();               // R1144: 精灵层（叠加在背景上）
    void ApplyFineScroll();             // R1161: R18 细横向滚动

    // ---- R1152: WD2793 磁盘控制器（最小模型）----
    u8  wdTrack = 0;
    u8  wdSector = 1;
    u8  wdData = 0;
    u8  wdStatus = 0x80;        // 无盘 → NOT READY
    u8  wdCmd = 0;
    bool wdBusy = false;

    // ---- R1145: PSG（AY-3-8910）----
    u8  psgRegs[16] = {};
    u8  psgAddr = 0;
    double psgPhase[3] = { 0, 0, 0 };     // 0..1 相位
    double psgNoisePhase = 0;
    u32 psgLfsr = 1;
    int psgEnvPos = 0;
    double psgEnvPhase = 0.0;       // R1175: 包络分频相位
    int psgEnvDir = 1;
    int psgEnvShape = 0;
    // 输出环（立体声对，交错）
    short psgRing[8192] = {};
    unsigned psgWr = 0, psgRd = 0;

    static const int kPsgRate = 35795;
    void PsgWrite(u8 reg, u8 val);
    void PsgStep(int samples);
    double PsgToneHz(int ch) const;
    int PsgLevel(int ch) const;

    u8 Rd(u16 a);
    void Wr(u16 a, u8 v);
    u8 In(u8 port);
    void Out(u8 port, u8 v);

    void VdpData(u8 v);
    void VdpCtrl(u8 v);
    void SetPad(u16 keymask);

    // R1142: 存档（RAM 64KB + VRAM 16KB + VDP 寄存器 + Z80 全寄存器）
    bool SaveState(std::vector<u8>& out) const;
    bool LoadState(const std::vector<u8>& in);
};
