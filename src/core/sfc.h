// ============================================================================
// sfc.h —— ★ 第 106 轮：SFC（SNES / Super Famicom）核心（多机种第八核）
//
// 规格 = tools/ref/fullsnes.txt（nocash 1.28MB）：
//   · CPU = Ricoh 5A22（65816 全指令集）@ 3.58MHz（快）/2.68MHz（慢）；24 位总线。
//   · 内存图：00-3F/80-BF:0000-1FFF = WRAM 镜像；2100-21FF = B-Bus（PPU）；
//     4200-43FF = 内部 IO/DMA；7E-7F = WRAM 128K；LoROM 00-3F/80-BF:8000-FFFF；
//     HiROM 40-7D/C0-FF:0000-FFFF；SRAM 70-7D:0000-7FFF（LoROM）/30-3F:6000-7FFF（HiROM）。
//   · PPU：VRAM 64KB（32K 字）、CGRAM 256 色、OAM 544B；BG 模式 0-7（本轮 0-3 + 7），
//     精灵 128 个、主/副屏、亮度；逐扫描线渲染（HDMA 可逐行改寄存器）。
//   · DMA：8 通道 GDMA + HDMA（直接/间接表）。
//   · 手柄：$4016 手动串读 + $4218 自动读（$4200 bit0）。
//   · 时序：262 行 × 1364 master / 6 = 59561 CPU 周期/帧（NTSC 60.09Hz）。
// 本轮（R106）：CPU + 总线 + PPU 基础图层/精灵 + DMA/手柄 + 考卷；SPC700/DSP = R107。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"
#include "spc700.h"          // ★ 第 108 轮：APU 主 CPU（S-SMP）
#include <string>
#include <unordered_map>
#include <vector>

class SFC {
public:
    // ================= 65816 寄存器 =================
    u16 c = 0;              // C = A(低 8)|B(高 8)
    u16 x = 0, y = 0;
    u16 sp = 0x01FF;
    u16 pc = 0;
    u16 d = 0;              // 直接页
    u8  pbr = 0, dbr = 0;   // 程序 bank / 数据 bank
    u8  p = 0x34;           // nvmxdizc（bit5=M、bit4=X）
    bool e = true;          // 仿真模式（复位默认开）
    u64 cyc = 0;
    int frame = 0;
    bool stopped = false, waiting = false;
    bool nmiPending = false, irqPending = false;
    bool nmiFlag = false, irqFlag = false;
    u8  nmitimen = 0;
    static const u8 FC = 0x01, FZ = 0x02, FI = 0x04, FD = 0x08,
                    FX = 0x10, FM = 0x20, FV = 0x40, FN = 0x80;

    // ================= 内存 =================
    std::vector<u8> rom;            // 卡带（原样，无 512B copier 头）
    u8  wram[0x20000] = {};         // 128K @ 7E0000-7FFFFF
    u8  sram[0x40000] = {};         // 电池 SRAM（上限 256K）
    bool hiRom = false;
    int  sramSize = 0x2000;
    std::string romPath, title;

    // ================= PPU =================
    u16 vram[0x8000] = {};          // 32K 字（64KB）
    u16 cgram[0x100] = {};
    u8  oam[0x220] = {};            // 128 项 × 4B + 32B 高位表
    u16 fbSfc[256 * 224] = {};      // RGB565 帧缓冲（常规 256 宽）
    // ★ 第 400 轮：Mode 5/6 的 512 宽输出缓冲。
    //   第一步只做"宽度与几何"：按 256 渲染后**横向复制一倍**填进来；
    //   真正的 BG1(偶列)/BG2(奇列) 子像素配对在 R401。这样窗口/摆屏/截图这条链路
    //   先能按 512 宽跑通，且常规模式仍走原缓冲（渲染闸门哈希不受影响）。
    u16 fbSfcHi[512 * 224] = {};
    int hiResPasses = 0;            // ★ 第 401 轮：hi-res 双通道渲染次数（考卷可断言）
    int interlaceFields = 0;        // ★ 第 402 轮：已输出的隔行场数（考卷可断言）
    // ★ 第 402 轮：隔行（setini bit0）。真机隔行时纵向 448 行，两场交替输出。
    //   这里先做**几何与双场交替**：奇数场写偶数行、偶数场写奇数行，另一场的内容保留上一帧。
    u16 fbSfcI[512 * 448] = {};
    u8  fieldParity = 0;            // 0/1 交替，每帧翻转
    int OutHeight() const { return (setini & 0x01) ? 448 : 224; }
    const u16* CurrentFbEx() const {
        if (OutHeight() == 448) return fbSfcI;
        return (OutWidth() == 512) ? fbSfcHi : fbSfc;
    }
    int OutWidth() const { const int md = bgmode & 7; return (md == 5 || md == 6) ? 512 : 256; }
    const u16* CurrentFb() const { return CurrentFbEx(); }   // R1342: 委托 CurrentFbEx —— 原实现忽略隔行，是个陷阱

    u8  inidisp = 0, obsel = 0, bgmode = 0, mosaic = 0;
    u8  bgsc[4] = {};
    u8  bg12nba = 0, bg34nba = 0;
    u16 bghofs[4] = {}, bgvofs[4] = {};
    u8  scrollLatch[8] = {};
    u8  vmain = 0;
    u16 vramAddr = 0;
    u8  vramLatch = 0;
    u16 vramReadBuf = 0;
    bool vramReadPending = false;
    u8  cgAddr = 0; u16 cgLatch = 0; bool cgLatchHi = false;
    u16 oamAddr = 0; u8 oamLatch = 0; bool oamLatchHi = false;
    u8  tm = 0, ts = 0, tmw = 0, tsw = 0;
    u8  cgwsel = 0, cgadsub = 0, coldata = 0;
    u16 fixedColor = 0;              // ★ 第 110 轮：COLDATA 维护的 15 位固定色（副屏背景）
    u8  setini = 0;
    u8  m7sel = 0;
    u16 m7a = 0, m7b = 0, m7c = 0, m7d = 0;
    s16 m7x = 0, m7y = 0, m7hofs = 0, m7vofs = 0;
    u8  m7latch = 0;
    u8  window[7] = {}; u8 wbglog = 0, wobjlog = 0;   // R1779: $2123..$2129 共 7 字节，修 window[6] 越界覆盖 wbglog
    u8  stat77 = 0, stat78 = 0;
    u32 wramPort = 0;                                 // R1779: 17 位 WRAM 端口（0..0x1FFFF），原 u8 截断
    u8  memsel = 0;
    u16 hCount = 0, vCount = 0;

    // ★ 第 113 轮：H/V 计数定时器中断与光栅锁存
    //   $4207/$4208 = HTIME（9 位）、$4209/$420A = VTIME（9 位）
    //   V 计数 == VTIME 时置 $4211.7（V-IRQ）；VTIME>261 时退化为"每行按 HTIME 触发"（H-IRQ）
    u16 htime = 0, vtime = 0;
    u16 latchedH = 0, latchedV = 0;      // $2137 锁存的值（$213C/$213D 分两次读出）
    bool counterLatched = false;         // $213F bit6
    bool ophctHigh = false;              // $213C/$213D 的读序（低字节先）
    u64  irqTotal = 0;                   // 累计**投递**给 CPU 的 IRQ 次数（考卷用）
    u64  irqHits = 0;                    // 累计**定时器命中**次数（不看 CPU 是否在跑）

    // ================= DMA =================
    struct DmaCh {
        u8  dmap = 0, bbad = 0;
        u16 a1t = 0; u8 a1b = 0;
        u16 das = 0;
        u8  dasb = 0;
        u16 a2a = 0;
        u8  ntrl = 0;
        bool repeat = false;
        bool terminated = false;
    } dma[8];
    u8 mdmaen = 0, hdmaen = 0;

    // ================= 输入 =================
    // padState 位序 = $4218 标准：15=A 14=X 13=L 12=R 11=B 10=Y 9=Sel 8=Start
    //                            7=Up 6=Down 5=Left 4=Right
    u16 padState = 0;
    u16 joy1 = 0, joy2 = 0;
    u16 padState2 = 0;          // ★ 第 144 轮：玩家 2 的串行位（$4218/$4219 侧）
    u16 joySer1 = 0, joySer2 = 0;
    u8  joyStrobe = 0;

    // ================= 乘法/除法 =================
    u8  wrmpya = 0, wrmpyb = 0;
    u16 wrdividend = 0; u8 wrdivisor = 0;
    u16 rddiv = 0, rdmpy = 0;

    // ================= 时序 =================
    static const int kFrameCycles = 59561;   // 262 × 1364 / 6
    static const int kLineCycles  = 227;     // 1364 / 6
    // APU（SPC700 @1.024MHz）与主 CPU 的节拍比：59561 × 1024000/2681116 ≈ 22727
    static const int kSpcCyclesPerFrame = 22727;
    int  curLine = 0;
    bool inVblank = false;
    u64  frameStart = 0;

    // ================= APU =================
    SPC700 apu;
    u64 apuTargetCyc = 0;                    // 累积节拍（每帧 += kSpcCyclesPerFrame）

    // ================= 金手指（随骨架；码地址 = 24 位线性）=================
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int cheatApplyFrom = -1;
    // ★ 第 131 轮：内存适配器（惰性创建，见 sfc.cpp）
    struct SfcCheatMem* cheatMem = nullptr;
    ~SFC();

    // ================= API =================
    bool LoadROM(const std::string& path, std::string& err);

    // ★ 第 117 轮：电池 SRAM 持久化（.sav 与 ROM 同名；文件尺寸 = 头里声明的容量）
    bool SaveSRAM(const std::string& path);
    bool LoadSRAM(const std::string& path);
    static std::string DefaultSavPath(const std::string& romPath);

    // ★ 第 118 轮：即时存档（把可变的运行期状态整体序列化；ROM 视为不可变，不入档）
    bool SerializeState(std::vector<u8>& buf, bool saving);
    u64  FrameHash() const;          // 帧缓冲哈希（考卷判定"同状态同画面"）
    void Reset(bool preserveSram = false);
    void RunFrame();                 // 逐行推进 + 渲染
    void Step(int cycles);           // CPU 推进（考卷/单步用）
    void ExecOne();                  // 单条 65816 指令
    void ExecInterrupt();            // NMI/IRQ 投递

    u8   Rd(u32 a);                  // 24 位总线读
    void Wr(u32 a, u8 v);
    u8   IoRd(u16 off);              // System Area 偏移（0000-FFFF）
    void IoWr(u16 off, u8 v);

    u8   Fetch8()  { u8 v = Rd(((u32)pbr << 16) | pc); pc++; return v; }
    u16  Fetch16() { u8 lo = Fetch8(); u8 hi = Fetch8(); return (u16)(lo | (hi << 8)); }
    u32  Fetch24() { u16 lo = Fetch16(); u8 hi = Fetch8(); return (u32)lo | ((u32)hi << 16); }

    // ---- 渲染 ----
    void RenderLine(int y);
    void RenderFrame();
    u16  CgramColor(int idx) const;
    u16  ShadeColor(u16 c, int bright) const;

    // ---- DMA / HDMA ----
    void DmaRun(u8 channels);
    void HdmaLine();
    void HdmaReset();

    // ---- PPU 端口（由 IoWr/IoRd 调用）----
    void PpuWrite(u16 off, u8 v);
    u8   PpuRead(u16 off);

    // ================= 外部单步测试通道（★ 第 107 轮）=================
    // 置真后 Rd/Wr 完全绕开卡带 / PPU / SRAM 映射，改走扁平 24 位稀疏内存，
    // 用于喂 SingleStepTests 65816 的逐指令用例（ram 只给"有意义的地址"，
    // 未列出的地址按 0 处理；测试只比对架构状态与内存，不比对周期）。
    bool cpuTestMode = false;
    std::unordered_map<u32, u8> testMem;
    u8 TestRd(u32 a) const {
        auto it = testMem.find(a & 0xFFFFFF);
        return it == testMem.end() ? 0 : it->second;
    }
    void TestWr(u32 a, u8 v) { testMem[a & 0xFFFFFF] = v; }

    // ---- 65816 内部 ----
    bool m8() const { return e || (p & FM) != 0; }
    bool x8() const { return e || (p & FX) != 0; }
    void SetNZ(u16 v, bool wide);
    void Push8(u8 v);
    u8   Pop8();
    // R324：E 模式下读取地址不绕页的弹出（PLB/RTL 用；PLA 族仍用 Pop8 的绕页语义）
    u8   Pop8Linear();
    // R325：E 模式下压栈不绕页（PEA/PEI/PER 用；BRK/COP/JSR 等仍用 Push8 的绕页语义）
    void Push8Linear(u8 v);
    void Push16Linear(u16 v);
    void Push16(u16 v);
    u16  Pop16();
    u32  Ea(int mode, bool writeOp);
    u16  RdWide(u32 a, bool wide);
    void WrWide(u32 a, u16 v, bool wide);
    void AdcOp(u16 v, bool wide);
    void SbcOp(u16 v, bool wide);
    void CmpOp(u16 a, u16 b, bool wide);
    void DoInterrupt(int kind, bool breakFlag);   // 0=NMI 1=IRQ 2=BRK 3=COP
    void DoBrk(bool isCop) { DoInterrupt(isCop ? 3 : 2, true); }
};
