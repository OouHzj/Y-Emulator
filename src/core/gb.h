// ============================================================================
// gb.h —— ★ 第 83 轮起：自研 **GB/GBC 核心**（多机种第三核）
//
// 规格出处（全部已离线，禁止凭记忆写数字）：
//   · tools/ref/pandocs.txt   —— Pan Docs 全文（内存映射/寄存器/PPU/APU/MBC/中断/CGB）
//   · tools/ref/pastraiser.txt —— SM83 全 opcode 表（助记符/周期/标志）
//
// 本轮（R83）覆盖面：SM83 指令集全量 + 内存映射 + ROM 头解析 + MBC0/1/3(ROM 区) + DIV/TIMA 定时器
//   + KEY + IE/IF + VBlank/Timer IRQ + HALT/STOP + 自检夹具（tools/gbtest.py）。
// 后续轮：PPU(R84)、APU(R85)、MBC 存档/RTC(R86)、CGB 彩色(R87)、集成(R88)。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"                // ★ 第 103 轮：金手指流水线（与 NDS/GBA 共用 CheatEngine）
#include "gb_sound.h"
#include <string>
#include <vector>

class GB {
public:
    // ---- 内存（定长数组 ⇒ 零堆分配）----
    u8  rom0[0x4000];               // 0x0000-0x3FFF  ROM bank 0（载入时切前 16K）
    u8  romN[0x4000];               // 0x4000-0x7FFF  ROM bank N（可切换）
    u8  vram[0x4000];               // 0x8000-0x9FFF  ★CGB 2 bank（DMG 只用前 16K）
    u8  eram[0x8000];               // 0xA000-0xBFFF  外部 RAM（MBC；最大 32K 先备足）
    u8  wram[0x8000];               // 0xC000-0xDFFF  ★CGB 8 bank（bank1-7 切换 + bank0 镜像）
    u8  oam[0xA0];                  // 0xFE00-0xFE9F
    u8  io[0x80];                   // 0xFF00-0xFF7F
    u8  hram[0x7F];                 // 0xFF80-0xFFFE
    u8  ie = 0;                     // 0xFFFF
    std::vector<u8> rom;            // 原始 ROM 文件（换 bank 用）

    // ---- CPU（SM83：A F B C D E H L + SP PC；无 ISR/USR 之类）----
    u8  a = 0, f = 0, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0;
    u16 sp = 0, pc = 0x100;         // 复位 PC = 0x100（Pan Docs「The cartridge header」）
    bool ime = true;                // 中断总开关（DI/EI；EI 延迟一指令生效）
    int  eiDelay = 0;
    bool halted = false, stoped = false;
    u64 cyc = 0;                    // T 周期（4.194304 MHz）
    u64 instrCount = 0;

    // ---- 定时器（Pan Docs「Timer and Divider Registers」）----
    u16 divCnt = 0;                 // DIV 分频（16384 Hz ⇒ 每 256 T 溢出写 DIV）
    u32 lineT = 0;                  // ★ 行内 T 累计（必须跨 TickTimer 调用累计 ⇒ 成员；局部变量每调用清零 ⇒ 行永不推进）
    u8  tima = 0, tma = 0, tac = 0;

    // ---- 中断 / 帧同步 ----
    u8  iff = 0;                    // IF @0xFF0F：bit0 VBlank bit1 STAT bit2 Timer bit3 Serial bit4 Joypad
    int line = 0;                   // 当前行（PPU R84 之前只推进计数供 VBlank IRQ）
    int frameLines = 154;
    bool frameDone = false;
    u64 frameCount = 0;

    // ---- 卡带（Pan Docs「Memory Bank Controllers」）----
    int  mbc = 0;                   // 0=无 1=MBC1 3=MBC3（先支持这三种，覆盖绝大多数游戏）
    u16 romBank = 1;                // R1340: MBC5 需要 9 位（512 bank / 8MB），原来 u8 会截断
    u8  ramBank = 0;
    bool ramEnable = false;
    bool mbc1Mode = false;          // 0=ROM banking 1=RAM banking
    int  romBanks = 2, ramBanks = 0;

    // ---- 按键（P1 @FF00：按下 = 0，4+4 矩阵）----
    u8  keys = 0x0F, btns = 0x0F, keySel = 0x10; // keys=方向组(bit4=0)，btns=A/B/Sel/Start(bit5=0)
    // ---- MBC3 RTC（第 86 轮；规格 = pandocs「MBC3」）----
    u8  rtcLatch[5] = {0};          // 锁存（秒/分/时/日低/日高）
    bool rtcLatched = false;
    u64  rtcT = 0;                  // 累计 T（秒 = rtcT / 4194304）

    // ---- PPU（第 84 轮；规格 = pandocs「LCD Control/PPU」章）----
    u8  lcdc = 0x91, stat = 0x85;
    u8  scy = 0, scx = 0, lyc = 0;
    u8  bgp = 0xFC, obp0 = 0x00, obp1 = 0x00;
    u8  wy = 0, wx = 0;
    u8  fb[160 * 144];              // 灰度档（DMG 路径）
    u16 fbC[160 * 144];             // ★ 第 87 轮：真彩帧缓冲（RGB555，DMG 模式由 BGP 灰度换算）
    bool cgb = false;               // CGB 模式（头 0x143 bit7 或 --gb-cgb）
    u8  vramHi = 0;                 // VBK：当前 VRAM bank
    u8  wramHi = 0;                 // SVBK：当前 WRAM bank（0 视作 1）
    // CGB 调色板 RAM（pandocs「CGB Palettes」）：8 组 × 4 色 × 2 字节 = 64 字节；索引寄存器 bit7 = 自动增量
    u8  bgPalRam[64], obPalRam[64];
    u8  bgPalIdx = 0, obPalIdx = 0;
    int winLine = 0;                // 窗口内部行计数器（帧内递增）

    GbApu snd;                      // ★ 第 85 轮：APU
    // ---- 存档（第 86 轮）：ERAM .sav 双向（文件尺寸 = ramBanks×8K；无 RAM ⇒ 不落盘）----
    std::string savPath;
    bool  savEnabled = true, savDirty = false;
    u32   savWrites = 0;
    bool  SaveLoadFile(const std::string& path);
    bool  SaveFlushFile(const std::string& path, bool force = false);
    size_t RamBytes() const {
        // The header can declare more banks than the core currently maps.
        if (ramBanks <= 0) return 0;
        return (size_t)ramBanks > sizeof(eram) / 0x2000 ? sizeof(eram) : (size_t)ramBanks * 0x2000;
    }
    // ★ 第 130 轮：逐核即时存档（实现见 state_simple.cpp；ROM 不入档，只校验尺寸）
    bool  SerializeState(std::vector<u8>& buf, bool saving);
    std::string romPath, title;
    u16  crc32Hi = 0;               // 头 0x14E-0x14F（global checksum 高位，自检对照用）
    u64 lastSwi = 0;

    // ---- 生命周期 ----
    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();                // 跑到下一帧尾（154 行 × 456 T）
    ~GB();                          // ★ 第 103 轮：释放金手指适配器
    // ---- 金手指（★ 第 103 轮：CheatEngine 复用；码地址 = GB 16 位总线）----
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;                 // >=0 表示从该帧起每帧应用已启用条目
    struct GbCheatMem* cheatMem = nullptr;    // 惰性创建（gb.cpp）
    // ---- 总线 ----
    u8   Rd(u16 a);
    void Wr(u16 a, u8 v);
    u16  Rd16(u16 a)          { return (u16)(Rd(a) | (Rd((u16)(a + 1)) << 8)); }
    void Wr16(u16 a, u16 v)   { Wr(a, (u8)v); Wr((u16)(a + 1), (u8)(v >> 8)); }
    // ---- CPU ----
    void Step();                    // 执行一条指令（含取操作数）
    void InterruptCheck();          // IME && (IE&IF) ⇒ 进中断（5 周期推栈 + 跳 0x40+8n）

    // ---- 内部 ----
    void MapRomBank(u16 bank);      // R1340: u8 -> u16（MBC5 9 位）
    void TickTimer(u32 t);
    void RaiseIrq(int bit)          { iff |= (u8)(1 << bit); }
    u8   IoRd(u8 off);
    void IoWr(u8 off, u8 v);
    void RenderLine(int y);         // ★ 第 84 轮：一行 BG+窗口+OBJ ⇒ fb（灰度档 0-3）
};

// 文件静态 CGB-001 LCD 色彩校正与零拷贝 bank 同步钩子（零新增 class GB 字段）
void GbSetColorCorrection(bool on);
bool GbGetColorCorrection();
void GbConvertFbTo565(const u16* src555, u16* dst565, int count, bool isCgb);
void GbSyncRomNForSave(GB& g);
void GbInvalidateRomNCache(const GB& g);
