// ============================================================================
// ss.h —— ★ R573：SS（世嘉土星）核心（多机种第十一核）
//
// 规格出处（全部已落盘 tools/ref/，R572-R573 定案）：
//   · 内存图 = Mednafen ss.cpp（tools/ref/ss_mednafen.cpp）——三处历史冲突全定案：
//     0x00000000-000FFFFF BIOS | 0x00100000-0017FFFF SMPC | 0x00200000-003FFFFF WorkRAM-L(1MB)
//     0x05A00000-05AFFFFF SCSP RAM | 0x05B00000 SCSP 寄存器 | 0x05C00000-05C7FFFF VDP1 VRAM(512K)
//     0x05C80000 VDP1 FB | 0x05D00000 VDP1 寄存器 | 0x05E00000-05EFFFFF VDP2 VRAM(512K)
//     0x05F00000 VDP2 CRAM | 0x05F80000 VDP2 寄存器 | 0x05FE0000 SCU | 0x06000000-07FFFFFF WorkRAM-H(1MB)
//   · SH-2 指令编码 = Mednafen sh7095_idecodetab（65536 项分派表反解，
//     tools/ref/ss_encodings.txt；锚点 NOP=0009/MOV#=E000/BRA=A000 与 Hitachi 手册一致）。
//   · CPU = 双 SH-2(28.6MHz)；复位：PC=[0x00000000]、SP(R15)=[0x00000004]（大端）。
// 本轮（R573）：主 SH-2 子集 + 总线 + 考卷；从 SH-2/SCU DMA/VDP = 后续轮。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"
#include <string>
#include <vector>

class SS {
public:
    // ---- ★ R585：SH-2 核状态抽离（主/从共用 Step 解释器）----
    struct Sh2 {
        u32 r[16] = {};          // R0-R15（R15=SP）
        u32 pc = 0;
        u32 sr = 0x000000F0;     // T=bit0、S=bit1；IPR=bits4-7
        u32 gbr = 0, vbr = 0;
        u32 mach = 0, macl = 0;
        u64 cyc = 0;
        bool halted = false;
        u32 delayPc = 0xFFFFFFFF;
        u32 irqLevel = 0;        // 当前 IRL（SCU SetIRL 语义：向量取数即清）
        u8  irqVec = 0;          // SCU 待取向量（0x40+源）
        bool irqVecPend = false; // 有待取向量（IRL>0）
        u16 rteSr = 0; bool rtePend = false;   // RTE 恢复对（延迟槽后生效，按核）
        void Reset(u32 pcInit, u32 spInit) {
            memset(r, 0, sizeof(r));
            pc = pcInit; r[15] = spInit; sr = 0x000000F0;
            gbr = vbr = mach = macl = 0;
            cyc = 0; halted = false; delayPc = 0xFFFFFFFF;
            irqLevel = 0; irqVec = 0; irqVecPend = false;
            rteSr = 0; rtePend = false;
        }
    };
    Sh2 master, slave;           // ★ R585：双核
    bool slaveEnable = false;    // 真机上电/复位默认从 SH-2 关闭（待 SMPC SSHON 开启；R1797 修正避免 RunFrame 双核重跑主复位程序踩 SCU DMA）
    // 兼容旧引用（R573-R582 考卷直接用 m.r/pc 等 → 指到主核）
    u32 (&r)[16] = master.r;
    u32& pc = master.pc;
    u32& sr = master.sr;
    u32& gbr = master.gbr;
    u32& vbr = master.vbr;
    u32& mach = master.mach;
    u32& macl = master.macl;
    u64& cyc = master.cyc;
    bool& halted = master.halted;
    u32& delayPc = master.delayPc;
    int frame = 0;
    static const u32 FT = 1, FS = 2;    // SR 的 T/S 位

    // ---- 内存（大端）----
    std::vector<u8> bios;             // 512K+（考卷把代码放这；LoadROM 载入即 BIOS）
    u8  wramL[0x100000] = {};         // 1MB WorkRAM-L
    u8  wramH[0x100000] = {};         // 1MB WorkRAM-H（0x06000000 镜像 0x07FFFFFF）
    u8  vdp1Vram[0x80000] = {};       // 512K
    u8  vdp1Fb[0x80000] = {};
    u8  vdp2Vram[0x80000] = {};       // 512K
    u8  vdp2Cram[0x1000] = {};        // 4K 色彩 RAM（RGB555 1024/2048 字）
    // ---- VDP2 寄存器（0x05F80000+，16 位大端；★ R574 渲染考卷用**文档化简化模型**）----
    //   真实位：TVMD=0x00（bit0 显示开）、BGON=0x20（bit0 NBG0）、SCXN0=0x70、SCYN0=0x71。
    //   ★ 简化位（考卷专用，避开真实 0xE0=BKTA 区）：0xF0=NBG0 名称表基（字地址）、
    //     0xF1=图块基（字地址）、0xF2=色深（4/8bpp）。真实 CHCTA/PNCN0/MP 链 = R575+。
    u16 vdp2Regs[0x100] = {};

    // ---- ★ R576：SCU DMA（level-0 直接模式；Mednafen scu.inc 定案）----
    // 寄存器（0x25FE0000+，32 位大端）：0x00=源址 0x04=目的址 0x08=字节数（L0 20 位）
    //   0x0C bit8=读址步进 0x0F（1=增）bit0-2=写址档（0:+4/字、2:+2、3:+4、4:+8、5:+16、6:+32、7:+64）
    //   0x10 bit0=启动；0x14 bit16=读址更新 bit8=写址更新（0=固定目的）
    struct ScuDma {
        u32 src = 0, dst = 0, count = 0;
        bool readAdd = true;        // 0x0C bit8
        u8  writeAdd = 0;           // 0x0C bits0-2（档位）
        bool writeUpdate = true;    // 0x14 bit8
        bool go = false;
    } dma[3];    // ★ R1385：SCU 有 3 个 DMA 通道（原来只有通道 0）
    void ScuDmaRun(int ch);         // ★ R1385：按通道搬运（原来只有通道 0）
    // ---- ★ R582：SCU 中断最小集（VBlank-in；Mednafen 定案）----
    // IMS（0x25FE00A0 16 位写）= 屏蔽（复位 0xBFFF）；IST（0x00A4 写）= 清对应 pending 位。
    // 内部级表 bit0（VBlank-in）= 0xF；向量 = 0x40 + 位号。SH-2 接受条件：级别 > SR IPR。
    // 接受动作（sh7095 Exception）：R15-=4 压 SR、R15-=4 压 PC、PC=[VBR+vec*4]、SR IPR=级别；
    // 向量取数后 IMS 抬回 0xBFFF、清 pending 位。
    u32 scuPending = 0;

    // ================= ★ R1370：SCU 中断源补齐 =================
    //   原来只有 bit0（VBlank-in）会置位，其余 13 个源从未触发。
    u32 scuTimer0Reload = 0;         // T0C 低 8 位（单位：行）
    u32 scuTimer1Reload = 0;         // T1S 低 8 位
    int scuTimer0Acc = 0;
    int scuTimer1Acc = 0;
    int scuScanline = 0;             // 当前扫描线 0..262
    u64 scuIrqCount[16] = {};        // 各源触发次数（考卷/诊断用）
    void ScuIrqRaise(int bit) { scuPending |= (1u << bit); scuIrqCount[bit]++; }
    void ScuClearPending(u32 bits) { scuPending &= ~bits; }   // IST 写 1 清位
    void ScuLineTick();              // 每扫描线推进（HBlank + Timer）
    u16 scuMask = 0xBFFF;
    // rte 对已移入 Sh2（★ R585：按核）
    u8  scspRam[0x80000] = {};        // 512K 声音 RAM
    u16 fbSs[320 * 224] = {};         // 帧缓冲（R574+ 接 VDP）

    std::string romPath, title;

    bool LoadROM(const std::string& path, std::string& err);

    void RenderFrame();               // ★ R574：VDP2 NBG0 4bpp（Mednafen 位序）
    void RenderRbg0();                // ★ R592：VDP2 RBG0 旋转背景（参数链 + 仿射坐标，8bpp 位图）
    void Vdp1Exec();                  // ★ R586：VDP1 命令表渲染（NormalSpr/LocalCoord/END）
    u16  Vdp2Color(int idx) const;    // CRAM RGB555 → RGB565
    // ---- ★ R589：SCSP 32 slot（寄存器偏移按 Mednafen scsp.inc 真表校正）----
    //   A<0x400：slot=(A>>5)&0x1F，word=(A>>1)&0xF，16 位大端
    //   word0 b12 KeyExecute | b11 KeyBit | b10-9 SBCTL | b8-7 SourceControl
    //         b6-5 LoopMode | b4 WF8Bit | b3-0 StartAddr[19:16]
    //   word1 StartAddr[15:0]  word2 LoopStart(字)  word3 LoopEnd(字)
    //   word4 AR[4:0] AttackHold[5] D1R[10:6] D2R[15:11]
    //   word5 RR[4:0] DecayLevel[9:5] KRS[13:10] AttackLoopLink[14] EGBypass[15]
    //   word6 TotalLevel[7:0] SoundDirect[8] StackWriteInhibit[9]
    //   word8 FreqNum[10:0] Octave[14:11] ShortWave[15]
    //   音高：(FreqNum<<Octave)/0x400 采样/44100Hz tick → 16.16 相位步进
    //   包络：0..0x3FF 线性（0=满音量）；EGBypass=1 时恒 0（真机是 dB 指数表，见 ss_notes 口径）
    struct ScspSlot {
        bool keyBit = false, keyExec = false, wf8 = false, egBypass = false;
        int sourceControl = 0, loopMode = 0, sbxor = 0;
        u32 startAddr = 0, curAddr = 0;      // startAddr 20 位字地址；curAddr 字节地址
        u16 loopStart = 0, loopEnd = 0;      // 单位：16 位字
        int ar = 0, d1r = 0, d2r = 0, rr = 0, decayLevel = 0, krs = 0;
        int totalLevel = 0, soundDirect = 0;
        int freqNum = 0, octave = 0;
        u32 phase = 0;                        // 16.16 定点（采样内相位）
        int envLevel = 0x3FF, envPhase = 3;   // 0=attack 1=decay1 2=decay2 3=release
        bool playing = false;
    };
    ScspSlot scspSlot[32];
    u16 scspRegs[0x1000] = {};
    short scspOut[8192 * 2] = {};
    int scspWr = 0, scspRd = 0;
    long scspTotal = 0;
    double scspAccum = 0;
    int  ScspMixTick();                   // 推进 1 个 44100Hz tick，返回混音样本
    void ScspStep(int clocks);            // 5.6448MHz 时钟；128 clk = 1 tick
    // ★ R595：手柄状态（SMPC 未接入，先存内部布局：b0-3 上/下/左/右、b4-6 A/B/C、b7 Start、b8-10 X/Y/Z、b11 L、b12 R）
    u16 pad = 0;
    void SetPad(u16 v) { pad = v; }
    // ★ R595：存档状态（CPU 双核 + WRAM + VDP + SCSP 参数 + 手柄；SCSP RAM 也存）
    bool SerializeState(std::vector<u8>& io, bool save);
    void Reset();
    void RunFrame();
    void Step(int cycles);
    void StepCpu(Sh2& cpu, int cycles);   // ★ R585：指定核推进（Step=主核兼容壳）
    // 32 位总线（大端字节序）
    u8   Rd8(u32 a);
    u16  Rd16(u32 a);
    u32  Rd32(u32 a);
    void Wr8(u32 a, u8 v);
    void Wr16(u32 a, u16 v);
    void Wr32(u32 a, u32 v);
    // 取指（16 位定长）
    u16  Fetch16() { u16 v = Rd16(pc); pc += 2; return v; }

    // ---- 金手指（码地址 = 32 位总线）----
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;

    // ---- R1868: Saturn 光盘热引导 (IP.BIN / ISO9660 / .cue / .chd) 与 512KB 真机 BIOS 热挂载（零新增实例字段）----
    struct IpInfo {
        std::string title;
        u32 ipSize = 0;
        u32 firstReadSize = 0;
        u32 firstReadAddr = 0x06004000u;
    };
    static bool LoadBiosBuffer(const u8* data, size_t size);
    static bool LoadBiosFile(const char* path);
    static void ClearBios();
    static bool HasBios();
    static bool ParseIpHeader(const u8* lba0, size_t size, IpInfo& out);
    static bool ExtractIsoFirstBootFile(const u8* iso2048, size_t isoSize, std::vector<u8>& outBin, std::string& outName);
    void RestoreBootState();
    bool SwapDiscImage(const char* path, std::string& err);              // R1869: 运行中无缝热换碟（保留 SH-2/WRAM/VDP/SCSP 状态）
};
