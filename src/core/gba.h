// ============================================================================
// gba.h —— ★ 第 75 轮起：自研 **GBA 核心**（多机种第二核；复用 ARM7TDMI 解释器）
//
// 规格出处（本轮逐条核对过，勿凭记忆改动）：
//   · IO 寄存器偏移/宽度：GBATEK「LCD I/O Registers」表（本机留存 PDF 抽取件，见 docs/GBA.md §引用）
//       000h DISPCNT / 002h (未用·Green Swap) / **004h DISPSTAT** / 006h VCOUNT
//       008h-00Eh BG0-3CNT / 010h-01Eh BG0-3 HOFS,VOFS / 020h-02Eh BG2 仿射 / 030h-03Eh BG3 仿射
//       040h WIN0H / 042h WIN1H / 044h WIN0V / 046h WIN1V / 048h WININ / 04Ah WINOUT
//       04Ch MOSAIC / 050h BLDCNT / 052h BLDALPHA / 054h BLDY
//       080h-088h 音效控制 / 090h-0A6h WAVE_RAM·FIFO
//       **0B0h DMA0SAD / 0B4h DAD / 0B8h CNT_L / 0BAh CNT_H，步进 0x0C**（不是 0x10！）
//       **100h TM0CNT_L / 102h TM0CNT_H，步进 0x04**
//       130h KEYINPUT / 132h KEYCNT / 200h IE / 202h IF / 204h WAITCNT / 208h IME / 300h HALTCNT
//   · 定时器 CNT_H 位：**bit0-1 分频 (0=F/1, 1=F/64, 2=F/256, 3=F/1024)、bit2 count-up(级联)、
//     bit6 IRQ、bit7 启停**（GBATEK 原文 + Tonc `TM_START=0x80/TM_IRQ=0x40` + gcc-gba 头 三源一致；
//     ★ 与"CGB 的 bit0 使能 + 1/16/64/256"不同，别按 CGB 记忆改）。
//   · DISPSTAT 位：**bit0 VBlank 标志 / bit1 HBlank 标志 / bit2 VCount 标志 /
//     bit3 VBlank IRQ 使能 / bit4 HBlank 使能 / bit5 VCount 使能**（GBATEK 正文与 gbadoc 一致）。
//   · DMA CNT_H 位：0-14 字数(16bit 时 0=4000h)、bit5-6 目的控制、bit7-8 源控制、bit9 重复、
//     bit10 32 位、bit11 GamePak DRQ(仅 DMA3)、bit12-13 启动条件、bit15 使能。
//   · 帧时序：**1232 周期/行、160 可见行 + 68 VBlank = 228 行、280896 周期/帧、59.737Hz、F=16.78MHz**。
//   · 卡带头：000h 入口(ARM B)、004h-09Fh 任天堂 logo(156B，真机 BIOS 校验；本核心 HLE 无 BIOS ⇒ 跳过)、
//     0A0h 12B 标题、0ACh 4B 游戏码。
//   · ★ 第 80 轮起：**完整 GBATEK（GBA 版）已离线落盘 `tools/ref/gbatek_gba.txt`**（501KB，rust-console
//     镜像全文）⇒ 此前"取不到出处"的章节（FLASH/EEPROM 命令、OBJ 一维映射、仿射 BG、位图模式）全部有据可查。
//     本文件引用的原文一律以该文件为准，禁止再凭记忆写数字。
//
// ★ 两处**口径未定**（已显式常量化，见 gba.cpp 的 kIrq*，R76 定案）：
//   1) IE/IF 位号：本机可核到的三个来源（GBATEK-NDS 表 / Tonc / gcc-gba 头）给的都是 **NDS 版**
//      （0=VBlank,1=HBlank,2=VCount,3-6=Timer0-3,7=Serial,8-11=DMA0-3,12=KEY），
//      而 GBA 专属文档常说 1=GBUS、2-5=Timer、7-10=DMA、11=KEY。⇒ 本轮端到端只用**两版一致的 bit0 VBlank**，
//      其余位号做成常量，不用它下结论。
//   2) 周期记账：解释器**每条指令 1 周期**（与 NDS 核心同一口径），故一帧允许 280896 条指令 —— 比真机宽松，
//      不影响"等 VBlank"类程序，但精确定时/音频 FIFO 节奏会有偏差。
//
// 本轮（R75）覆盖面：内存映射 + 取指/执行 + IO 读写 + 定时器(含级联/IRQ) + DMA(4 通道/两种启动/重复/
//   32 位/源目的控制) + KEYINPUT + IE/IF + VBlank/VCount IRQ + HLE BIOS(SWI 0x00-0x0E 常用项) +
//   **视频模式 0**（4 个文本 BG + 优先级合成）。
// 未覆盖（后续轮）：模式 1-5、OBJ/精灵、窗口、混合、马赛克、音效、存档芯片、真实 BIOS 依赖。
// ============================================================================
#pragma once
#include "../common.h"
#include "cpu.h"
#include "cheat.h"
#include "gba_sound.h"
#include <cstring>
#include <string>
#include <vector>

// GBA 键位（KEYINPUT 低 10 位，**按下 = 0**）
enum : u16 {
    GKEY_A = 0, GKEY_B = 1, GKEY_SELECT = 2, GKEY_START = 3,
    GKEY_RIGHT = 4, GKEY_LEFT = 5, GKEY_UP = 6, GKEY_DOWN = 7,
    GKEY_R = 8, GKEY_L = 9,
};

struct GbaTimer {
    u16 reload = 0;      // TMxCNT_L 的重载值
    u16 cnt = 0;         // 当前计数
    u8  ctrl = 0;        // TMxCNT_H
    u32 frac = 0;        // 分频小数累加器（周期）
};

struct GbaDma {
    u32 sad = 0, dad = 0;
    u32 count = 0;       // CNT_L（字数；0 = 最大值）
    u16 ctl = 0;         // CNT_H
    bool active = false; // 重复模式下保持
};

class GBA {
public:
    // ---- 内存（全部定长数组 ⇒ 零堆分配，符合"运行时内存尽量低"）----
    u8  ewram[0x40000];              // 0x02000000  256 KB
    u8  iwram[0x8000];               // 0x03000000   32 KB（0x02000000+0x20000 亦镜像到 0x03000000 区）
    u8  biosVec[0x4000];             // 0x00000000   HLE：BIOS 区做成可写 RAM，承载异常向量表
    u8  pal[0x400];                  // 0x05000000
    u8  vram[0x18000];               // 0x06000000
    u8  oam[0x400];                  // 0x07000000
    // ★ 第 80 轮：备份介质统一数组（FLASH 128K 满容量；SRAM 只用前 32K、FLASH64 前 64K、EEPROM 前 512B/8K）。
    //   旧的 `sram[0x10000]` 更名扩容 —— 断电保持由 .sav 落盘承担（真机靠电池，模拟器无此约束）。
    u8  backupMem[0x20000];          // 0x0E000000  SRAM/FLASH 窗口（128K FLASH 分两个 64K 窗口）
    u8  io[0x400];                   // 0x04000000   普通存储（特殊寄存器在 switch 里）
    std::vector<u8> rom;             // 0x08000000
    u16 fb[240 * 160];               // 输出帧缓冲（RGB565）

    CPU<GBA> cpu;
    CheatEngine cheat;               // 金手指模块复用（AR 码在 GBA 地址空间同样成立）
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;

    // ---- 时序 ----
    u64 cyc = 0;                     // 累计周期
    u32 lineCyc = 0;
    int   line = 0;                  // 0..227
    bool  frameDone = false;
    u64   frameCount = 0;

    // ---- 中断 ----
    u16 ie = 0, iff = 0;
    u16 ime = 0;                     // 0x208 IME（GBA 原生寄存器，第 77 轮纠正"只有 NDS 有"的误记）：bit0=1 才看 IE
    GbaSound snd;                    // ★ 第 78 轮：音频核（四通道 + FIFO A/B），输出环与 NDS SPU 同形状

    // R1263: 分项计时（诊断用，默认关闭 —— 开着会污染被测对象）
    bool perfDetail = false;
    unsigned long long perfCpuNs = 0;      // cpu.Run 累计
    unsigned long long perfSndNs = 0;      // snd.Tick 累计
    unsigned long long perfRenderNs = 0;   // RenderLine 累计
    void PerfReset() { perfCpuNs = perfSndNs = perfRenderNs = 0; }

    GbaTimer tm[4];
    GbaDma   dma[4];
    u16 keyInput = 0x3FF;            // 按下 = 0
    u16 keyCnt = 0;
    u16 dispstat = 0, dispcnt = 0;
    u16 vCountLatch = 0;
    // ★ 第 81 轮：仿射 BG（模式 1/2）内部参考点（GBATEK「Internal Reference Point Registers」：
    //   VBlank 期间把 BG2X/BG2Y（BG3 同）拷进内部寄存器，之后**每条扫描线结束**加 dmx/dmy（=PB/PD），
    //   27 位符号回绕）。写寄存器在非 VBlank 时"当行立即生效"的边沿行为未实现（夹具都在 VBlank 写）。
    s32 affX[2] = {0, 0}, affY[2] = {0, 0};

    std::string romPath, title, gameCode;
    // ---- 存档芯片（第 80 轮）：SRAM 直通 + FLASH 64K/128K + EEPROM 4K/64K ----
    //   ★ 命令序列 / 位流格式 / 器件 ID 全部照 `tools/ref/gbatek_gba.txt`「GBA Cart Backup」三章原文实现，
    //     不猜（第 79 轮因取不到出处而留白的部分，本轮全部补上）。
    //   类型定稿顺序：CLI `--gba-backup` 显式指定 > ROM 里的 ID 串（EEPROM_V/SRAM_V/FLASH_V/FLASH512_V/FLASH1M_V，
    //   GBATEK「GBA Cart Backup IDs」：任天堂工具链自动插入，字对齐、长度为 4 的倍数）> 默认 SRAM 直通。
    enum class Backup { Sram, Flash64, Flash128, Eeprom4k, Eeprom64k };
    Backup backup = Backup::Sram;
    Backup backupAuto = Backup::Sram;     // ROM ID 串探测结果（供 CLI=auto 时采用）
    bool   backupForced = false;          // CLI 是否显式指定
    // FLASH 状态机（全部只认 8 位写 —— 硬件数据总线就是 8 位，32 位写会被对齐折叠）
    int   flState = 0;                    // 0 空闲｜1 已收 AA@5555｜2 已收 55@2AAA｜3 擦除前导 AA｜4 擦除前导 55
    bool  flIdMode = false;               // 90h 进 / F0h 出；ID 读 [E000000]=厂商 [E000001]=器件
    bool  flWriteArm = false;             // A0h 后的下一个字节写 = 编程（新值 = 旧值 & 写值，闪存只能 1→0）
    bool  flBankArm = false;              // B0h 后的下一个 [E000000] 写 = 选 64K 窗口号
    u8    flBank = 0;                     // 128K FLASH 的当前 64K 窗口（64K/SRAM 恒 0）
    // EEPROM 位流状态机（0x0D000000-0x0DFFFFFF，16 位访问，只看 bit0）
    int   eeState = 0;                    // 0 空闲｜1 已收命令首bit｜2 收地址｜3 写数据｜4 读出(4忽略+64数据)
    u32   eeBits = 0;                     // 当前阶段已收/已服务位数
    u32   eeAcc = 0;                      // 累加器（命令第2位 / 地址 / 数据）
    u32   eeBlock = 0;                    // 已锁存的 64 位块号
    u64   eeData = 0;                     // 读出暂存 / 写入拼装
    std::string savPath;
    bool  savEnabled = true, savDirty = false;
    u32   savWrites = 0;
    size_t BackupCap() const;             // 类型 ⇒ 容量（亦 = .sav 文件尺寸）
    const char* BackupName() const;       // 诊断用
    bool  SaveLoadFile(const std::string& path);      // 最多读取 BackupCap() 字节，写回保留超出的部分
    bool  SaveFlushFile(const std::string& path, bool force = false);
    struct GbaCheatMem* cheatMem = nullptr;      // CheatEngine 的内存适配器（new/delete 在 gba.cpp）
    u32 lastSwi = 0xFFFFFFFF;                    // 最近一次 SWI 号（自检/诊断用）
    u64 swiCount[16] = {};
    u64 dmaCount = 0, irqTaken = 0;
    bool logIoUnknown = false;

    ~GBA();

    // ---- BusT 契约（R1818: 热路径全部内联，零除法直访常用 RAM/ROM；零新增字段，保 save-field-probe）----
    inline u8   Read8 (u32 a);
    inline u16  Read16(u32 a);
    inline u32  Read32(u32 a);
    inline void Write8 (u32 a, u8 v);
    inline void Write16(u32 a, u16 v);
    inline void Write32(u32 a, u32 v);
    inline u32  IRQLine();           // bit0=可投递, bit1=有事件（可唤醒 Halt）
    inline bool CanFastIdleSpin() const { return false; }
    bool SWI(u32 num);               // HLE BIOS；返回 true = 停机
    void OnUndefined(u32 op, bool thumb);
    void PostException(u32 vecOfs, CPU<GBA>& c);   // 总线侧异常钩子（CPU 已把 PC 指向向量）
    inline void Tick(u32 cycles);    // 每条指令推进（停机时由 RunFrame 批量推进）

    // ---- 慢路径（冷分支外置，避免膨胀内联体）----
    u8   Read8Slow (u32 a);
    u16  Read16Slow(u32 a);
    u32  Read32Slow(u32 a);
    void Write8Slow (u32 a, u8 v);
    void Write16Slow(u32 a, u16 v);
    void Write32Slow(u32 a, u32 v);
    void TickTimers(u32 cycles);
    void TickSndAndLineSlow(u32 cycles);
    void TickLineSlow();

    // ---- 生命周期 ----
    bool LoadROM(const std::string& path, std::string& err);
    // ★ 第 130 轮：逐核即时存档（实现见 state_simple.cpp；ROM 不入档，只校验尺寸）
    bool SerializeState(std::vector<u8>& buf, bool saving);
    void Reset();
    void RunFrame();
    void RenderLine(int y);          // 模式 0：4 个文本 BG 按优先级合成到 fb 第 y 行
    void SetKeys(u16 releasedMask) { keyInput = (u16)(0x3FF & ~releasedMask); CheckKeyIrq(); }

    // ---- 内部 ----
    u32  IoRead (u32 off, int size);
    void IoWrite(u32 off, u32 v, int size);
    u8   BackupRead(u32 off);                     // 0x0E 区读（FLASH ID 模式 / 数据）
    void BackupWrite(u32 off, u8 v);              // 0x0E 区写（FLASH 命令状态机 / SRAM 直通）
    u16  EepromRead16();                          // 0x0D 区 16 位读（位流：忽略位/数据位/就绪）
    void EepromWrite16(u16 v);                    // 0x0D 区 16 位写（位流：命令/地址/数据）
    void RaiseIrq(int bit);
    void LineEnd();
    void RunDma(int n);
    void CheckKeyIrq();
    bool DmaReady(int n) const;
    void FifoDrq(int which);         // 音频 FIFO 要求补数据：which = 1 ⇒ DMA 通道 1（Sound A），2 ⇒ 通道 2（Sound B）

    // R1869: 16KB 真机 GBA BIOS 静态热挂载（零新增 class GBA 字段）
    static bool LoadBiosBuffer(const u8* data, size_t size);
    static bool LoadBiosFile(const char* path);
    static void ClearBios();
    static bool HasBios();
};

// R1857: 1x 原速 120Hz 硬件 2D PPU 子帧运动插值（文件静态态，零新增 struct GBA 字段）
void GbaSetInterpEnabled(bool on);
void GbaResetInterpState();
int  GbaRenderInterpHalfFrame(GBA& g, uint16_t* outFb);
// AGB-001 硬件 LCD 色彩校正查表开关（文件静态态，默认关闭以保既有考卷逐位一致）
void GbaSetColorCorrection(bool on);
bool GbaGetColorCorrection();

// ============================================================================
// R1818: GBA 总线 / IRQ / Tick 内联热路径（零除法、零跨 TU 调用、100% 语义等价）
// ============================================================================
inline u8 GBA::Read8(u32 a)
{
    const u32 hi = a >> 24;
    if (__builtin_expect(hi >= 0x08u && hi <= 0x0Du, 1)) {
        const size_t sz = rom.size();
        if (__builtin_expect(sz != 0, 1)) {
            const u32 o = a & 0x1FFFFFFu;
            if (__builtin_expect((size_t)o < sz, 1)) return rom[o];
            return rom[o % sz];
        }
        return 0;
    }
    if (hi == 0x03u) return iwram[a & 0x7FFFu];
    if (hi == 0x02u) return ewram[a & 0x3FFFFu];
    if (hi == 0x06u) {
        u32 o = a & 0x1FFFFFu;
        if (__builtin_expect(o >= sizeof(vram), 0)) o %= sizeof(vram);
        return vram[o];
    }
    if (hi == 0x05u) return pal[a & 0x3FFu];
    if (hi == 0x07u) return oam[a & 0x3FFu];
    if (hi <= 0x01u) return biosVec[a & 0x3FFFu];
    return Read8Slow(a);
}

inline u16 GBA::Read16(u32 a)
{
    a &= ~1u;
    const u32 hi = a >> 24;
    if (__builtin_expect(hi >= 0x08u && hi <= 0x0Cu, 1)) {
        const size_t sz = rom.size();
        const u32 o = a & 0x1FFFFFFu;
        if (__builtin_expect((size_t)o + 2u <= sz, 1)) {
            u16 v; memcpy(&v, rom.data() + o, 2); return v;
        }
        return Read16Slow(a);
    }
    if (hi == 0x03u) { u16 v; memcpy(&v, iwram + (a & 0x7FFFu), 2); return v; }
    if (hi == 0x02u) { u16 v; memcpy(&v, ewram + (a & 0x3FFFFu), 2); return v; }
    if (hi == 0x04u) return (u16)IoRead(a & 0x3FEu, 2);
    if (hi == 0x06u) {
        const u32 o = a & 0x1FFFFFu;
        if (__builtin_expect(o + 2u <= sizeof(vram), 1)) {
            u16 v; memcpy(&v, vram + o, 2); return v;
        }
        return Read16Slow(a);
    }
    if (hi == 0x05u) { u16 v; memcpy(&v, pal + (a & 0x3FFu), 2); return v; }
    if (hi == 0x07u) { u16 v; memcpy(&v, oam + (a & 0x3FFu), 2); return v; }
    if (hi <= 0x01u) { u16 v; memcpy(&v, biosVec + (a & 0x3FFFu), 2); return v; }
    return Read16Slow(a);
}

inline u32 GBA::Read32(u32 a)
{
    a &= ~3u;
    const u32 hi = a >> 24;
    if (__builtin_expect(hi >= 0x08u && hi <= 0x0Du, 1)) {
        const size_t sz = rom.size();
        const u32 o = a & 0x1FFFFFFu;
        if (__builtin_expect((size_t)o + 4u <= sz, 1)) {
            u32 v; memcpy(&v, rom.data() + o, 4); return v;
        }
        return Read32Slow(a);
    }
    if (hi == 0x03u) { u32 v; memcpy(&v, iwram + (a & 0x7FFFu), 4); return v; }
    if (hi == 0x02u) { u32 v; memcpy(&v, ewram + (a & 0x3FFFFu), 4); return v; }
    if (hi == 0x04u) return IoRead(a & 0x3FCu, 4);
    if (hi == 0x06u) {
        const u32 o = a & 0x1FFFFFu;
        if (__builtin_expect(o + 4u <= sizeof(vram), 1)) {
            u32 v; memcpy(&v, vram + o, 4); return v;
        }
        return Read32Slow(a);
    }
    if (hi == 0x05u) { u32 v; memcpy(&v, pal + (a & 0x3FFu), 4); return v; }
    if (hi == 0x07u) { u32 v; memcpy(&v, oam + (a & 0x3FFu), 4); return v; }
    if (hi <= 0x01u) { u32 v; memcpy(&v, biosVec + (a & 0x3FFFu), 4); return v; }
    return Read32Slow(a);
}

inline void GBA::Write8(u32 a, u8 v)
{
    const u32 hi = a >> 24;
    if (hi == 0x03u) { iwram[a & 0x7FFFu] = v; return; }
    if (hi == 0x02u) { ewram[a & 0x3FFFFu] = v; return; }
    if (hi == 0x06u) {
        u32 o = a & 0x1FFFFFu;
        if (__builtin_expect(o >= sizeof(vram), 0)) o %= sizeof(vram);
        vram[o] = v;
        return;
    }
    if (hi == 0x05u) { pal[a & 0x3FFu] = v; return; }
    if (hi == 0x07u) { oam[a & 0x3FFu] = v; return; }
    if (hi <= 0x01u) { biosVec[a & 0x3FFFu] = v; return; }
    Write8Slow(a, v);
}

inline void GBA::Write16(u32 a, u16 v)
{
    a &= ~1u;
    const u32 hi = a >> 24;
    if (hi == 0x03u) { memcpy(iwram + (a & 0x7FFFu), &v, 2); return; }
    if (hi == 0x02u) { memcpy(ewram + (a & 0x3FFFFu), &v, 2); return; }
    if (hi == 0x04u) { IoWrite(a & 0x3FEu, v, 2); return; }
    if (hi == 0x06u) {
        const u32 o = a & 0x1FFFFFu;
        if (__builtin_expect(o + 2u <= sizeof(vram), 1)) { memcpy(vram + o, &v, 2); return; }
        Write16Slow(a, v);
        return;
    }
    if (hi == 0x05u) { memcpy(pal + (a & 0x3FFu), &v, 2); return; }
    if (hi == 0x07u) { memcpy(oam + (a & 0x3FFu), &v, 2); return; }
    if (hi <= 0x01u) { memcpy(biosVec + (a & 0x3FFFu), &v, 2); return; }
    Write16Slow(a, v);
}

inline void GBA::Write32(u32 a, u32 v)
{
    a &= ~3u;
    const u32 hi = a >> 24;
    if (hi == 0x03u) { memcpy(iwram + (a & 0x7FFFu), &v, 4); return; }
    if (hi == 0x02u) { memcpy(ewram + (a & 0x3FFFFu), &v, 4); return; }
    if (hi == 0x04u) { IoWrite(a & 0x3FCu, v, 4); return; }
    if (hi == 0x06u) {
        const u32 o = a & 0x1FFFFFu;
        if (__builtin_expect(o + 4u <= sizeof(vram), 1)) { memcpy(vram + o, &v, 4); return; }
        Write32Slow(a, v);
        return;
    }
    if (hi == 0x05u) { memcpy(pal + (a & 0x3FFu), &v, 4); return; }
    if (hi == 0x07u) { memcpy(oam + (a & 0x3FFu), &v, 4); return; }
    if (hi <= 0x01u) { memcpy(biosVec + (a & 0x3FFFu), &v, 4); return; }
    Write32Slow(a, v);
}

inline u32 GBA::IRQLine()
{
    const u32 x = (u32)(ie & iff) & 0x3FFFu;
    return __builtin_expect(!x, 1) ? 0u : ((ime & 1u) ? 3u : 2u);
}

inline void GBA::Tick(u32 cycles)
{
    if (__builtin_expect(!cycles, 0)) return;
    cyc += cycles;
    const u8 anyTm = (tm[0].ctrl | tm[1].ctrl | tm[2].ctrl | tm[3].ctrl) & 0x80u;
    if (__builtin_expect(anyTm != 0, 0)) {
        // 快路径：仅 Timer0/1 启动且均为 F/1 不级联、无溢出（覆盖绝大多数 GBA 音频/游戏热循环）
        if (__builtin_expect(((tm[2].ctrl | tm[3].ctrl) & 0x80u) == 0 &&
                             ((tm[0].ctrl & 0x80u) == 0 || (tm[0].ctrl & 0x87u) == 0x80u) &&
                             ((tm[1].ctrl & 0x80u) == 0 || (tm[1].ctrl & 0x87u) == 0x80u), 1)) {
            const bool t0on = (tm[0].ctrl & 0x80u) != 0;
            const bool t1on = (tm[1].ctrl & 0x80u) != 0;
            const bool t0ok = !t0on || ((u32)tm[0].cnt + cycles <= 0xFFFFu);
            const bool t1ok = !t1on || ((u32)tm[1].cnt + cycles <= 0xFFFFu);
            if (__builtin_expect(t0ok && t1ok, 1)) {
                if (t0on) tm[0].cnt = (u16)(tm[0].cnt + cycles);
                if (t1on) tm[1].cnt = (u16)(tm[1].cnt + cycles);
            } else {
                TickTimers(cycles);
            }
        } else {
            TickTimers(cycles);
        }
    }
    lineCyc += cycles;
    if (__builtin_expect(perfDetail, 0)) {
        TickSndAndLineSlow(cycles);
        return;
    }
    snd.sampleAcc += cycles;
    if (__builtin_expect(snd.sampleAcc >= GbaSound::kCyclesPerSample, 0)) {
        snd.Tick(*this, 0);
    }
    if (__builtin_expect(lineCyc >= 1232u, 0)) {
        TickLineSlow();
    }
}
