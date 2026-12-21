// ============================================================================
// wsc.h —— ★ 第 104 轮：WSC（WonderSwan Color）核心（多机种第七核）
//
// 规格 = tools/ref/wstech24.txt（v2.4 原始技术文档）+ tools/ref/wsc_memmap.md（WSdev）：
//   · CPU = NEC V30MZ（80186 兼容）@ 3.072MHz，x86 段式：线性 20 位 = 段×16+偏移。
//   · 线性 16 段×64KB：段0=RAM(WSC 64KB)、段1=SRAM($C1 bank)、段2/3=ROM bank($C2/$C3，初值=末)、
//     段4-F=ROM（bank=(($C0&0xF)<<4)|段号）。
//   · RAM 布局：$2000-3FFF=4 色图块、$4000-7FFF/$8000-BFFF=16 色图块 bank0/1、
//     $FE00-FFFF=调色板（16 组×16 色 BGR444：bit0-3 蓝/4-7 绿/8-11 红）。
//   · 显示 224x144（28x18 瓦片）；$00 显示控制、$01 背景色、$07=?fff?bbb 图基（fff/bbb<<12）、
//     $04 精灵表基（<<9）、$10-13 滚动、$14 LCD bit0、$60 模式（bit7=16/4 色、bit6=彩色、bit5=packed）。
//   · 图条目：bit0-8 瓦片/9-12 调色板/13 bank/14 H 翻/15 V 翻；精灵 4B：word0（调色板 9-11 恒+8）+Y+X。
//   · 时序：HBlank=256 周期、帧=159 行 ⇒ 40704 周期 @ 3.072MHz（75.47Hz）。
//   · 按键 $B5：写 bit4-6 选组（$10/$20/$40），读 bit0-3 正逻辑（1=按下）；
//     光标=上右下左、按钮 bit1=START/bit2=A/bit3=B。
//   · 中断：$B0 向量基、$B2 使能、$B6 应答；bit6=VBlank（向量 = IVT[$B0+6] 远地址）。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"
#include <string>
#include <vector>

class WSC {
public:
    // ---- V30MZ 寄存器（x86 实模式；WSC 游戏常把段当 64KB 页用）----
    union { struct { u8 al, ah; }; u16 ax; };
    union { struct { u8 cl, ch; }; u16 cx; };
    union { struct { u8 dl, dh; }; u16 dx; };
    union { struct { u8 bl, bh; }; u16 bx; };
    u16 sp = 0xFFFE, bp = 0, si = 0, di = 0;
    u16 ip = 0;
    u16 flags = 0;
    u16 cs = 0, ds = 0, ss = 0, es = 0;
    u64 cyc = 0;
    int frame = 0;
    bool halted = false;
    // x86 FLAGS 位
    static const u16 FC = 0x0001, FP = 0x0004, FA = 0x0010, FZ = 0x0040, FS = 0x0080,
                         FT = 0x0100, FI = 0x0200, FD = 0x0400, FO = 0x0800;

    // ---- 内存 ----
    std::vector<u8> rom;             // 卡带 ROM（64KB bank 粒度）
    u8  ram[0x10000] = {};           // 段 0：64KB 内部 RAM（含图块/调色板约定区）
    u8  sram[0x40000] = {};          // 段 1 窗（$C1 选 64KB bank；上限 256KB 常见，留 512KB 保险）→ 保守 0x40000
    // R827: SRAM 落盘（256KB，路径为窄字符）
    bool WscSaveSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) return false;
        const size_t n = std::fwrite(sram, 1, sizeof(sram), f);
        std::fclose(f);
        return n == sizeof(sram);
    }
    // R833: 由 ROM 路径推导存档路径（换扩展名为 .sav）
    static std::string WscSramPathFor(const std::string& romPath) {
        const size_t dot = romPath.find_last_of('.');
        const size_t sep = romPath.find_last_of("/\\");
        if (dot == std::string::npos || (sep != std::string::npos && dot < sep)) return romPath + ".sav";
        return romPath.substr(0, dot) + ".sav";
    }
    bool WscAutoLoadSram(const std::string& romPath) { return WscLoadSram(WscSramPathFor(romPath)); }
    bool WscSaveSramFor(const std::string& romPath) { return WscSaveSram(WscSramPathFor(romPath)); }
    bool WscLoadSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        const size_t n = std::fread(sram, 1, sizeof(sram), f);
        std::fclose(f);
        return n == sizeof(sram);
    }
    u16 fbWsc[224 * 144] = {};       // 帧缓冲（RGB565）
    // ★ R1353：横竖屏。$60 bit0 = 0 → 224×144 横屏；= 1 → 144×224 竖屏。
    //   fbWsc 保持 224×144 大小（竖屏时只用左上 144×224 的区域，转置写入）。
    bool Portrait() const { return (io[0x60] & 0x01) != 0; }
    int OutW() const { return Portrait() ? 144 : 224; }
    int OutH() const { return Portrait() ? 224 : 144; }

    // ---- IO 端口（$00-$FF；初值依 wstech24 §10）----
    u8 io[0x100] = {};
    // 按键状态（正逻辑：1=按下）——由外壳/考卷注入
    // 光标组（$B5 写 $10 后读 bit0-3）：bit0 上/1 右/2 下/3 左
    u8 keyCursorV = 0, keyCursorH = 0, keyButtons = 0;

    std::string romPath, title;
    bool colorMode = true;

    // ================= ★ 第 105 轮：声音 4 通道（wstech24 §5）=================
    // 波表 = 4bit×32 样本（16 字节，低/高半字节）；步进率 = 3072000/((2048-N)×32) Hz（N=11bit）。
    // 波表基址 = 口 $8F << 6（64 字节对齐）。音量 $88-$8B = 左/右各 4bit。
    // $90：bit0-3=ch1-4 开、bit5=ch2 语音（8bit PCM 经 $89 直写）、bit6=ch3 扫频、bit7=ch4 噪声。
    // 噪声 LFSR 15bit（口 $92/$93）。输出环与 PCE 同型（35795Hz 立体声对）。
    struct SndCh {
        int  cnt = 0;               // 时钟分频计数（每 (2048-N)*32 时钟步进一次样本）
        int  idx = 0;               // 0-31
    };
    SndCh sndCh[4];
    u32 sndLfsr = 1;
    double sndAccum = 0;            // 降采样累加（每 85.86 时钟出一样本）
    short sndOut[8192 * 2] = {};
    int sndWr = 0, sndRd = 0;
    long sndTotal = 0;
    static const int kSndRate = 35795;

    void SndStep(int clocks);       // 声音时钟 = CPU 时钟（3.072MHz）
    void SndEmit();
    u8   SndWaveNibble(int ch, int i) const;   // 通道 ch 的波表样本 i（4bit）

    bool LoadROM(const std::string& path, std::string& err);
    // ★ 第 129 轮：逐核即时存档（实现见 state_simple.cpp；ROM 不入档，只校验尺寸）
    bool SerializeState(std::vector<u8>& buf, bool saving);
    void Reset();
    void RunFrame();                 // 40704 周期 + 整帧渲染
    void Step(int cycles);           // CPU 推进（考卷/单步用）
    // 20 位线性总线（段×16+偏移已在调用方完成或用 Lin）
    u8   Rd20(u32 a);                // 线性 20 位读（经段路由）
    void Wr20(u32 a, u8 v);
    u8   SegRd(u16 seg, u16 off)        { return Rd20(((u32)seg << 4) + off); }
    void SegWr(u16 seg, u16 off, u8 v)  { Wr20(((u32)seg << 4) + off, v); }
    u8   Fetch8()  { u8 v = SegRd(cs, ip); ip++; return v; }
    u16  Fetch16() { u8 lo = Fetch8(); u8 hi = Fetch8(); return (u16)(lo | (hi << 8)); }   // ★ 必须显式序列化（单表达式双 Fetch8 求值序未指定）
    u8   IoRd(u8 port);
    void IoWr(u8 port, u8 v);
    void Interrupt(int srcBit);      // 硬件中断（经 $B2 使能 → IVT[$B0+src]）

    // ================= ★ R1365：其余中断源（原来只有 VBlank bit6）=================
    //   真机 8 个源：bit0/1 串口、bit2 按键、bit3 音源、bit4 定时器、
    //   bit5 行比较、bit6 VBlank、bit7 HBlank
    int  timerAcc = 0;               // 定时器累加（CPU 周期）
    int  timerDiv  = 1;              // $A2 bit0-2 分频
    int  lastLine  = -1;             // 上一行的行号（用于行比较触发）
    bool lineCompareFired = false;   // 本行是否已触发过
    void TimerStep(int cycles);      // 定时器推进（可能触发 bit4）
    void LineStep(int cycles);       // 行比较推进（可能触发 bit5）
    void KeyIntCheck();              // 按键中断检查（bit2）
    void RenderFrame();

    // ---- 金手指（★ 第 104 轮随骨架；码地址 = 20 位线性）----
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;
    // ★ 第 131 轮：内存适配器（惰性创建，见 wsc.cpp）
    struct WscCheatMem* cheatMem = nullptr;
    ~WSC();
};
