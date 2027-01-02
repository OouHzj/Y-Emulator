#pragma once
#include <cstdio>
// ============================================================================
// R991: PS1 (PlayStation) —— R3000A CPU 骨架
//   规格来源：MIPS I 指令集（R3000A）+ PSX-SPX 的异常/CP0 字段说明。
//   本轮范围：寄存器组、分支延迟槽、基础整数指令、2MB 主存直连。
//   未实现（明确记录）：加载延迟槽、CP0 异常跳转、GTE/GPU/SPU/CD。
// ============================================================================
#include <cstdint>
#include <vector>
#include <cstring>
#include <string>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef int32_t  s32;
typedef uint64_t u64;
typedef int64_t  s64;

struct Psx {
    u32 r[32] = {};          // r0 恒为 0
    u32 hi = 0, lo = 0;
    u32 pc = 0;
    u32 npc = 4;             // 下一条（延迟槽用）
    u32 cop0[32] = {};       // CP0 寄存器（只保存，不产生异常）
    u8  ram[2 * 1024 * 1024] = {};
    u64 steps = 0;
    // R1022: DMA 通道寄存器（7 个通道；本轮只让通道 2 真正搬运）
    u32 dmaMadr[7] = {};
    u32 dmaBcr[7] = {};
    u32 dmaChcr[7] = {};
    u32 dpcr = 0x07654321u, dicr = 0;

    // R1023: 中断控制器与定时器
    u32 istat = 0, imask = 0;

    // R1053: SIO0 手柄 —— 按键掩码（1 = 按下），读出来时按低有效回送
    u16 padMask = 0;
    u16 padLo = 0xFFFF;        // 低字节（选择/开始/方向）
    u16 padHi = 0xFFFF;        // 高字节（肩键/四键）
    int joyStep = 0;           // 0=空闲 1..4=回送序号
    void SetPad(u16 mask) {
        padMask = mask;
        padLo = 0xFFFF; padHi = 0xFFFF;
        if (mask & 0x0001) padLo &= (u16)~(1u << 3);   // START
        if (mask & 0x0002) padLo &= (u16)~(1u << 0);   // SELECT
        if (mask & 0x0004) padLo &= (u16)~(1u << 4);   // UP
        if (mask & 0x0008) padLo &= (u16)~(1u << 5);   // RIGHT
        if (mask & 0x0010) padLo &= (u16)~(1u << 6);   // DOWN
        if (mask & 0x0020) padLo &= (u16)~(1u << 7);   // LEFT
        if (mask & 0x0040) padHi &= (u16)~(1u << 6);   // CROSS (A)
        if (mask & 0x0080) padHi &= (u16)~(1u << 5);   // CIRCLE (B)
        if (mask & 0x0100) padHi &= (u16)~(1u << 4);   // TRIANGLE (X)
        if (mask & 0x0200) padHi &= (u16)~(1u << 7);   // SQUARE (Y)
        if (mask & 0x0400) padHi &= (u16)~(1u << 3);   // R1
        if (mask & 0x0800) padHi &= (u16)~(1u << 2);   // L1
    }
    u8 JoyDataRd() {
        return SioDataRd();
    }
    void JoyDataWr(u8 v) { SioDataWr(v); }
    u8 SioDataRd();
    void SioDataWr(u8 v);
    static void SioResetState();
    static u8   ScratchRd8(u32 off);
    static u16  ScratchRd16(u32 off);
    static u32  ScratchRd32(u32 off);
    static void ScratchWr8(u32 off, u8 v);
    static void ScratchWr16(u32 off, u16 v);
    static void ScratchWr32(u32 off, u32 v);
    static void MemCardClear();
    static bool MemCardDirty();
    static void MemCardClearDirty();
    static void MemCardExport(std::vector<u8>& out);
    static bool MemCardImport(const std::vector<u8>& in);
    // Step 3: DualShock 模拟摇杆（0x73 模式）与 MDEC 视频解码器静态扩展接口（零 struct Psx 改动）
    static void SetDualShockMode(bool enable);
    static bool GetDualShockMode();
    static void SetAnalogSticks(u8 lx, u8 ly, u8 rx, u8 ry);
    static u32  MdecReadData();
    static u32  MdecReadStat();
    static void MdecWriteCmd(u32 v);
    static void MdecWriteCtrl(u32 v);
    struct Timer { u32 counter = 0, mode = 0, target = 0; };
    Timer timers[3];
    u32 exceptions = 0;          // 已进入的异常次数（可观测）

    // R1132: 同时置 Cause 的 IP 位（bit 8+n）—— 真机的 CPU 屏蔽层读的是 Cause，不是 I_STAT
    void RaiseIrq(u32 bit) {
        istat |= (1u << (bit & 31));
        if ((bit & 31) < 8) cop0[13] |= (1u << (8 + (bit & 31)));
    }
    bool IrqPending() const { return (istat & imask) != 0; }
    void VBlank() { timers[2].counter++; RaiseIrq(0); }   // 每帧一次
    void CheckIrq();

    // R992: 加载延迟槽 —— LW 的结果在**下一条指令之后**才落到寄存器
    int ldReg = 0;
    u32 ldVal = 0;

    bool halted = false;
    // R1103: 停机原因（0=未停，其余见 kHaltNames）。不留原因的停机等于"静默失败"。
    int haltReason = 0;
    u32 haltPc = 0;
    u32 haltIns = 0;

    void Reset() {
        for (int i = 0; i < 32; i++) { r[i] = 0; cop0[i] = 0; }
        hi = lo = 0; pc = 0; npc = 4; steps = 0; halted = false; haltReason = 0; haltPc = 0; haltIns = 0;
        ldReg = 0; ldVal = 0;
        for (int i = 0; i < 7; i++) { dmaMadr[i] = dmaBcr[i] = dmaChcr[i] = 0; }
        dpcr = 0x07654321u; dicr = 0;
        istat = imask = 0; exceptions = 0;
        padMask = 0; padLo = padHi = 0xFFFF; joyStep = 0;
        SioResetState();
        for (int i = 0; i < 3; i++) { timers[i].counter = timers[i].mode = timers[i].target = 0; }
    }

    // 32 位地址仅直连主存低 2MB（其余返回 0 / 丢弃）
    // R1026: KSEG0/KSEG1（0x8000_0000 起）映射到物理地址的低 512MB
    static u32 PhysAddr(u32 a) { return a & 0x1FFFFFFFu; }

    u32 Rd(u32 a) {
        a = PhysAddr(a);
        if (__builtin_expect(a < sizeof(ram), 1)) {
            u32 v;
            std::memcpy(&v, ram + (a & ~3u), 4);
            return v;
        }
        if (a >= 0x1F800000u && a < 0x1F800400u) return ScratchRd32(a - 0x1F800000u);
        if (a >= 0x1F801000u && a < 0x1F802000u) return IoRd(a);   // R1007
        if (a >= 0x1FC00000u && a < 0x1FC80000u) return BiosRd32(a - 0x1FC00000u);   // R1864: 512KB BIOS ROM
        return 0;
    }
    static u8  BiosRd8(u32 off);
    static u16 BiosRd16(u32 off);
    static u32 BiosRd32(u32 off);
    void Wr(u32 a, u32 v) {
        a = PhysAddr(a);
        if (__builtin_expect(a < sizeof(ram), 1)) {
            std::memcpy(ram + (a & ~3u), &v, 4);
            return;
        }
        if (a >= 0x1F800000u && a < 0x1F800400u) { ScratchWr32(a - 0x1F800000u, v); return; }
        if (a >= 0x1F801000u && a < 0x1F802000u) { IoWr(a, v); return; }   // R1007
    }

    u32 Fetch(u32 a) { return Rd(a); }

    // R1007: 0x1F801000 段的寄存器直通（目前只有 GPU）
    u32 IoRd(u32 a);

    // R1021: GPU 链表 DMA —— 沿 RAM 里的链表把命令喂给 GP0
    int GpuDmaList(u32 addr);
    void DmaStart(int ch);
    void IoWr(u32 a, u32 v);


    // R1012: 画面统一由 Gpu::fb 提供，这里不再保留第二块帧缓冲
    bool LoadExe(const char* path, std::string& err);
    bool LoadExeBuffer(const u8* data, size_t size, std::string& err);   // R1866: 内存 PS-X EXE 装载（供 ISO9660/SYSTEM.CNF 自动热引导）
    bool LoadCdImage(const char* path, std::string& err);                // R1032/R1864/R1866: 装 .iso / 2352B .bin / .cue 并自动引导主程序
    bool SwapCdImage(const char* path, std::string& err);                // R1869: 运行中无缝热换碟（保留 CPU/RAM/GPU/SPU 状态）
    void RestoreBootState();                                             // R1866: Reset() 后恢复已装载 EXE/光盘主程序入口（防清零黑屏）

    // R1866: Cue Sheet 解析 + ISO9660 文件系统提取 + SYSTEM.CNF 启动项解析（零新增 struct Psx 字段）
    static bool ParseCuePrimaryFile(const char* cuePath, std::string& outBinPath, std::string& err);
    static bool ExtractIso9660File(const u8* iso, size_t isoSize, const std::string& pathInIso, std::vector<u8>& out);
    static bool ParseSystemCnfBootPath(const u8* data, size_t size, std::string& outBootPath);

    // R1864: 512KB 真实 PS1 BIOS 外部加载接口（存于 psx.cpp 静态区，零新增 struct Psx 成员）
    static bool LoadBiosFile(const char* path);
    static bool HasBios();
    static void ClearBios();

    // R1058: 状态序列化（CPU 侧）。返回写入字节数；容量不足返回 0。
    //   布局：magic(4) ver(4) | r[32](128) pc(4) npc(4) hi(4) lo(4) | cop0[32](128) | ram(2MB)
    static const u32 kStateMagic = 0x50535831u;   // 'PSX1'
    size_t SaveState(std::vector<u8>& out) const;

    // R1059: 全量存档 —— CPU 段 + GPU 帧缓冲(320×240×2) + SPU 声部(24×16 字节)
    // R1072: 加上 SPU 的 512KB 声音 RAM
    static const size_t kFullTailSize = 320u * 240u * 2u + 24u * 16u + 512u * 1024u;
    size_t SaveFullState(std::vector<u8>& out) const;
    bool LoadFullState(const std::vector<u8>& in);
    bool LoadState(const std::vector<u8>& in);
    void Step();
    void Run(u32 n) { for (u32 i = 0; i < n && !halted; i++) Step(); }
    void RunFrameSteps(int budget);

    // 考卷用：把指令序列写进 RAM
    void LoadProgram(const u32* code, int n, u32 at = 0) {
        for (int i = 0; i < n; i++) Wr(at + (u32)i * 4, code[i]);
    }
};

// R1103: 停机原因代号（与 --psx-status 的输出一致）
enum {
    kHaltNone = 0,
    kHaltOpcode = 1,      // 未实现的主操作码
    kHaltSpecial = 2,     // 未实现的 SPECIAL 功能号
    kHaltCop0 = 3,        // 未实现的 COP0 指令
    kHaltCop2Cmd = 4,     // 未实现的 GTE 命令
    kHaltCop2Mv = 5,      // 未实现的 COP2 搬运
    kHaltCop1 = 6,        // COP1（FPU）：本项目不做浮点，遇到即停机
};
extern const char* const kHaltNames[7];

extern Psx g_psx;
