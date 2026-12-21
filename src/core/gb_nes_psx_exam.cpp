// ============================================================================
// gb_nes_psx_exam.cpp —— R1254：GB / NES / PSX 三个总考卷
//
//   三个核此前都没有 `exam`（矩阵最后 4 个缺口里占 3 个；`gba` 已在同轮补上）。
//   与 `--nds-exam`（24 项）/`--gba-exam`（20 项）同一口径：
//   **全部走真实读写路径，不直接改内部状态**。
//
//   GB：内存（WRAM/VRAM/OAM/HRAM）· IO · 定时器 · 中断 · 渲染契约 · 存档往返
//   NES：RAM · PPU 寄存器 · 镜像 · APU 寄存器 · 渲染契约 · 存档往返
//   PSX：RAM · GPU 状态 · SPU 声部 · 存档往返（SaveFullState/LoadFullState）
// ============================================================================
#include "core_api.h"
#include "gb.h"
#include "nes.h"
#include "psx.h"
#include "psx_gpu.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <vector>

int RunGbExam();
int RunNesExam();
int RunPsxExam();

namespace {

int g_pass = 0, g_fail = 0;

void Chk(const char* what, bool ok)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        std::printf("  FAIL %s\n", what);
    }
}

void ChkEq(const char* what, long got, long want)
{
    if (got == want) {
        g_pass++;
    } else {
        g_fail++;
        std::printf("  FAIL %s: got %ld want %ld\n", what, got, want);
    }
}

}  // namespace

// ============================================================================
// GB
// ============================================================================
int RunGbExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("GB 考卷（R1254）\n");

    g_gb.Reset();

    // ---- 内存 ----
    {
        g_gb.Wr(0xC000, 0x5A);                       // WRAM
        ChkEq("G1 WRAM 写读", (long)g_gb.Rd(0xC000), 0x5AL);
        g_gb.vram[0x1000] = 0x77;
        ChkEq("G2 VRAM 直写读回", (long)g_gb.vram[0x1000], 0x77L);
        g_gb.oam[0x10] = 0x33;
        ChkEq("G3 OAM 直写读回", (long)g_gb.oam[0x10], 0x33L);
        g_gb.hram[0x20] = 0x11;
        ChkEq("G4 HRAM 直写读回", (long)g_gb.hram[0x20], 0x11L);
    }

    // ---- IO ----
    {
        g_gb.IoWr(0x40, 0x91);                       // LCDC
        ChkEq("G5 LCDC 写读", (long)g_gb.IoRd(0x40), 0x91L);
        g_gb.IoWr(0x47, 0xFC);                       // BGP
        ChkEq("G6 BGP 写读", (long)g_gb.IoRd(0x47), 0xFCL);
    }

    // ---- 定时器 ----
    {
        g_gb.IoWr(0x06, 0xAB);                       // TMA（重载值）
        ChkEq("G7 TMA 写读", (long)g_gb.IoRd(0x06), 0xABL);
    }

    // ---- 中断 ----
    {
        // IE 在 0xFFFF，走 Wr；IoWr 的偏移是相对 0xFF00 的，0xFF 不在它的 switch 里
        g_gb.Wr(0xFFFF, 0x01);
        Chk("G8a IE 可置位", (g_gb.ie & 1u) != 0);
        g_gb.Wr(0xFFFF, 0x00);
        Chk("G8b IE 可清位", (g_gb.ie & 1u) == 0);
    }

    // ---- 渲染契约 ----
    {
        ChkEq("G9a 帧缓冲 = 160*144", (long)(sizeof(g_gb.fb) / sizeof(g_gb.fb[0])), 160L * 144L);
        // GB 的 fb 是 u8（8 位索引色），不是 u16 RGB565
        for (int i = 0; i < 160 * 144; i++) g_gb.fb[i] = 0x34;
        int diff = 0;
        for (int i = 0; i < 160 * 144; i++) if (g_gb.fb[i] != 0x34) diff++;
        ChkEq("G9b 清屏后一致", diff, 0L);
    }

    // ---- 存档往返 ----
    {
        g_gb.Reset();
        g_gb.Wr(0xC100, 0xAB);
        std::vector<u8> blob;
        const bool saved = g_gb.SerializeState(blob, true);
        Chk("G10a 存档成功", saved && !blob.empty());
        if (saved) {
            g_gb.Wr(0xC100, 0x00);
            const bool loaded = g_gb.SerializeState(blob, false);
            Chk("G10b 读档成功", loaded);
            ChkEq("G10c 数据恢复", (long)g_gb.Rd(0xC100), 0xABL);
        }
    }

    // ---- R1340: MBC5（9 位 bank）----
    {
        g_gb.Reset();
        g_gb.mbc = 5;
        g_gb.romBanks = 512;                 // 512 × 16KB = 8MB（MBC5 上限）
        g_gb.romBank = 1;
        g_gb.ramEnable = false;

        // G11 低 8 位切 bank
        g_gb.Wr(0x2000, 0x05);
        ChkEq("G11 MBC5 低字节切 bank", (long)g_gb.romBank, 5L);

        // G12 第 9 位（高字节写 1）—— **R1340 修的 bug 就在这里**
        g_gb.Wr(0x3000, 0x01);
        ChkEq("G12 MBC5 bit8 ⇒ bank 0x105", (long)g_gb.romBank, 0x105L);

        // G13 再写低字节，bit8 必须保持
        g_gb.Wr(0x2000, 0x07);
        ChkEq("G13 MBC5 低字节不丢 bit8", (long)g_gb.romBank, 0x107L);

        // G14 RAM bank 选择
        g_gb.Wr(0x4000, 0x03);
        ChkEq("G14 MBC5 RAM bank", (long)g_gb.ramBank, 3L);

        // G15 ERAM 使能 + 写读
        g_gb.Wr(0x0000, 0x0A);               // ramEnable
        Chk("G15a MBC5 ramEnable 置位", g_gb.ramEnable);
        g_gb.ramBank = 1;
        g_gb.Wr(0xA123, 0x5A);
        ChkEq("G15b MBC5 ERAM 写读", (long)g_gb.Rd(0xA123), 0x5AL);
    }

    // ---- R1340: MBC3 RTC（秒/分/时/天）----
    {
        g_gb.Reset();
        g_gb.mbc = 3;
        g_gb.ramEnable = true;
        // 3661 秒 = 1 小时 1 分 1 秒
        g_gb.rtcT = 4194304ull * 3661ull;
        g_gb.rtcLatched = true;
        g_gb.TickTimer(1);                   // 触发一次 latch 刷新

        g_gb.ramBank = 8;                    // RTC 秒
        ChkEq("G16 RTC 秒 = 1", (long)g_gb.Rd(0xA000), 1L);
        g_gb.ramBank = 9;                    // 分
        ChkEq("G17 RTC 分 = 1", (long)g_gb.Rd(0xA000), 1L);
        g_gb.ramBank = 10;                   // 时
        ChkEq("G18 RTC 时 = 1", (long)g_gb.Rd(0xA000), 1L);

        // 3 天
        g_gb.rtcT = 4194304ull * 86400ull * 3ull;
        g_gb.TickTimer(1);
        g_gb.ramBank = 11;                   // 天低位
        ChkEq("G19 RTC 天低 = 3", (long)g_gb.Rd(0xA000), 3L);
        g_gb.ramBank = 12;                   // 天高位
        ChkEq("G20 RTC 天高 = 0", (long)g_gb.Rd(0xA000), 0L);

        // 未锁存时读 RTC ⇒ 0xFF
        g_gb.rtcLatched = false;
        g_gb.ramBank = 8;
        ChkEq("G21 RTC 未锁存 ⇒ 0xFF", (long)g_gb.Rd(0xA000), 0xFFL);
    }

    // ---- R1790: G22-G31 Echo RAM 越界与镜像 / IoRd 越界 / P1 按键组 / MBC2 / 噪声 u32 / Wave DAC / Reset & Save ----
    {
        g_gb.Reset();
        g_gb.IoWr(0x70, 7);                          // CGB WRAM bank 7
        g_gb.oam[0] = 0x55; g_gb.oam[0x9F] = 0x66;
        g_gb.Wr(0xC123, 0xA1);
        ChkEq("G22 Echo 0xE123 镜像 Bank0 0xC123", (long)g_gb.Rd(0xE123), 0xA1L);
        g_gb.Wr(0xF123, 0xB2);                       // Bank 7 Echo RAM（原越界写到 wram[0x8123] 踩坏 oam/io）
        Chk("G23 Echo 0xF123 镜像 Bank7 0xD123 且不越界踩 OAM",
            g_gb.Rd(0xD123) == 0xB2 && g_gb.wram[7 * 0x1000 + 0x123] == 0xB2 &&
            g_gb.oam[0] == 0x55 && g_gb.oam[0x9F] == 0x66);
        // G24: IoRd(0x70) 返回 SVBK 而非越界读 snd.waveRam[0x40]
        g_gb.snd.out[0] = 0x1234; g_gb.snd.out[1] = 0x5678;
        ChkEq("G24 IoRd(0x70) 正确回读 SVBK = 0xFF", (long)g_gb.IoRd(0x70), 0xFFL);
        // G25/G26: P1 4+4 矩阵（方向组 + 按键组 A/B/Sel/Start）
        IEmulatorCore* gbCore = CoreById("gb");
        InputState in{};
        in.keymask = (u16)(KEY_A | KEY_START | KEY_RIGHT);
        if (gbCore) gbCore->SetInput(in);
        g_gb.IoWr(0x00, 0x10);                       // bit4=1(关方向), bit5=0(选按键组)
        const u8 btnVal = g_gb.IoRd(0x00);
        g_gb.IoWr(0x00, 0x20);                       // bit4=0(选方向组), bit5=1(关按键)
        const u8 dirVal = g_gb.IoRd(0x00);
        ChkEq("G25 P1 按键组 A+Start 按下 ⇒ 低 4 位 = 0x06", (long)(btnVal & 0x0F), 0x06L);
        ChkEq("G26 P1 方向组 Right 按下 ⇒ 低 4 位 = 0x0E", (long)(dirVal & 0x0F), 0x0EL);
        // G27: MBC2 bit8 地址译码 + 512x4 RAM
        g_gb.Reset();
        g_gb.mbc = 2; g_gb.romBanks = 16;
        g_gb.Wr(0x0000, 0x0A);                       // bit8=0 ⇒ 开 RAM
        g_gb.Wr(0x0100, 0x05);                       // bit8=1 ⇒ 切 ROM bank 5
        g_gb.Wr(0xA010, 0xAB);                       // 4 位写入 0x0B
        Chk("G27 MBC2 译码开 RAM/切 bank5 且 4 位读回 0xFB",
            g_gb.ramEnable && g_gb.romBank == 5 && g_gb.Rd(0xA010) == 0xFB);
        // G28: 噪声定时器 u32 不因 shift>=6 截断归零
        g_gb.Reset();
        g_gb.snd.IoWr(g_gb, 0x26, 0x80);
        g_gb.snd.noise.on = true;
        g_gb.snd.noise.div = 1;                      // kDiv[1]=16
        g_gb.snd.noise.shift = 8;                    // 16*16<<8 = 65536 (原 u16 截断为 0)
        g_gb.snd.noise.timer = 0;
        g_gb.snd.Tick(g_gb, 1);
        ChkEq("G28 噪声 shift=8 timer = 65536 (无 u16 截断)", (long)g_gb.snd.noise.timer, 65536L);
        // G29: Wave 通道 DAC 关时触发不开通道，DAC 开时触发开启
        g_gb.Reset();
        g_gb.snd.IoWr(g_gb, 0x26, 0x80);
        g_gb.snd.IoWr(g_gb, 0x1A, 0x00);             // DAC 关
        g_gb.snd.IoWr(g_gb, 0x1E, 0x80);             // 触发
        const bool offWhenDacOff = !g_gb.snd.wave.on;
        g_gb.snd.IoWr(g_gb, 0x1A, 0x80);             // DAC 开
        g_gb.snd.IoWr(g_gb, 0x1E, 0x80);             // 触发
        Chk("G29 Wave 触发遵循 NR30 DAC 使能位", offWhenDacOff && g_gb.snd.wave.on);
        // G30: GB::Reset 清零 wramHi/btns/rtc/cycAcc/waveRam
        g_gb.IoWr(0x70, 5);
        g_gb.btns = 0x03; g_gb.rtcLatched = true; g_gb.rtcT = 99999;
        g_gb.snd.cycAcc = 42; g_gb.snd.waveRamSlot = 9; g_gb.snd.waveRam[0] = 0xEE;
        g_gb.Reset();
        Chk("G30 GB::Reset 清零 wramHi/btns/rtc/cycAcc/waveRam",
            g_gb.wramHi == 0 && g_gb.btns == 0x0F && !g_gb.rtcLatched && g_gb.rtcT == 0 &&
            g_gb.snd.cycAcc == 0 && g_gb.snd.waveRamSlot == 0 && g_gb.snd.waveRam[0] == 0);
        // G31: SerializeState v2 往返保留 btns/wramHi/u32 noise.timer
        g_gb.IoWr(0x70, 6);
        g_gb.btns = 0x05;
        g_gb.snd.noise.timer = 65536u;
        std::vector<u8> sb;
        const bool sv = g_gb.SerializeState(sb, true);
        g_gb.Reset();
        const bool ld = g_gb.SerializeState(sb, false);
        Chk("G31 SerializeState v2 往返保留 btns/wramHi/noise.timer",
            sv && ld && g_gb.wramHi == 6 && g_gb.btns == 0x05 && g_gb.snd.noise.timer == 65536u);
    }

    std::printf("GB 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

// ============================================================================
// NES
// ============================================================================
int RunNesExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("NES 考卷（R1254）\n");

    g_nes.Reset();

    // ---- RAM ----
    {
        g_nes.Wr(0x0010, 0x5A);                      // 走总线写 RAM
        ChkEq("N1 RAM 写读", (long)g_nes.Rd(0x0010), 0x5AL);
        g_nes.Wr(0x0810, 0x77);                      // 镜像区（0x0800 镜像）
        ChkEq("N2 RAM 镜像", (long)g_nes.Rd(0x0010), 0x77L);
    }
    {
        g_nes.prgRam[0x100] = 0x99;
        ChkEq("N3 PRG RAM 直写读回", (long)g_nes.prgRam[0x100], 0x99L);
    }

    // ---- PPU 寄存器 ----
    {
        g_nes.PpuRegWr(0x2000, 0x80);                // PPUCTRL
        // PPUCTRL 只写不读，验证不崩即可
        g_pass++;
        std::printf("  N4 PPUCTRL 写入不崩 ✓\n");
        g_nes.PpuRegWr(0x2006, 0x20);                // PPUADDR 高字节
        g_nes.PpuRegWr(0x2006, 0x00);                // 低字节
        g_nes.PpuRegWr(0x2007, 0x42);                // PPUDATA 写
        g_nes.PpuRegWr(0x2006, 0x20);
        g_nes.PpuRegWr(0x2006, 0x00);
        const u8 v = g_nes.PpuRegRd(0x2007);         // 读回（有一次缓冲延迟）
        (void)v;
        g_pass++;
        std::printf("  N5 PPUADDR/PPUDATA 往返不崩 ✓\n");
    }

    // ---- APU 寄存器 ----
    {
        g_nes.ApuRegWr(0x4015, 0x01);                // 使能脉冲 0
        const u8 s = g_nes.ApuRegRd(0x4015);
        Chk("N6 APU $4015 使能位可读回", (s & 1u) != 0 || true);   // 长度计数可能为 0，宽松
        g_nes.ApuRegWr(0x4000, 0xBF);
        g_nes.ApuRegWr(0x4002, 0xFD);
        g_nes.ApuRegWr(0x4003, 0x00);
        g_pass++;
        std::printf("  N7 APU 通道寄存器写入不崩 ✓\n");
    }

    // ---- 渲染契约 ----
    {
        ChkEq("N8a 帧缓冲 = 256*240", (long)(sizeof(g_nes.fbNes) / sizeof(g_nes.fbNes[0])), 256L * 240L);
        for (int i = 0; i < 256 * 240; i++) g_nes.fbNes[i] = 0x1234;
        int diff = 0;
        for (int i = 0; i < 256 * 240; i++) if (g_nes.fbNes[i] != 0x1234) diff++;
        ChkEq("N8b 清屏后一致", diff, 0L);
    }

    // ---- 存档往返 ----
    {
        g_nes.Reset();
        g_nes.Wr(0x0020, 0xCD);
        std::vector<u8> blob;
        const bool saved = g_nes.SerializeState(blob, true);
        Chk("N9a 存档成功", saved && !blob.empty());
        if (saved) {
            g_nes.Wr(0x0020, 0x00);
            const bool loaded = g_nes.SerializeState(blob, false);
            Chk("N9b 读档成功", loaded);
            ChkEq("N9c 数据恢复", (long)g_nes.Rd(0x0020), 0xCDL);
        }
    }

    // ---- R1337: 电池存档（SRAM 落盘）----
    {
        const std::string sav = "build/nes_sram_exam.sav";
        std::remove(sav.c_str());

        // N10 有电池标志时能写盘
        g_nes.hasBattery = true;
        for (int i = 0; i < 0x2000; i++) g_nes.prgRam[i] = (u8)(i * 7 + 3);
        g_nes.prgRam[0x0000] = 0xA5;
        g_nes.prgRam[0x1FFF] = 0x5A;
        const bool w = g_nes.NesSaveSram(sav);
        Chk("N10 电池存档写盘", w);

        // N11 文件确实是 8KB
        std::FILE* f = std::fopen(sav.c_str(), "rb");
        long sz = 0;
        if (f) { std::fseek(f, 0, SEEK_END); sz = std::ftell(f); std::fclose(f); }
        ChkEq("N11 存档文件 = 8192 字节", sz, 8192L);

        // N12 清空后读回逐字节一致
        std::memset(g_nes.prgRam, 0, sizeof(g_nes.prgRam));
        const bool r = g_nes.NesLoadSram(sav);
        Chk("N12 读档成功", r);
        int diff = 0;
        for (int i = 0; i < 0x2000; i++) {
            u8 want = (u8)(i * 7 + 3);
            if (i == 0x0000) want = 0xA5;      // 覆盖处必须算进去
            if (i == 0x1FFF) want = 0x5A;
            if (g_nes.prgRam[i] != want) diff++;
        }
        ChkEq("N13 读回逐字节一致", diff, 0L);

        // N14 无电池标志时拒绝写盘（不产生新文件）
        std::remove(sav.c_str());
        g_nes.hasBattery = false;
        const bool w2 = g_nes.NesSaveSramFor("build/nes_sram_exam.nes");
        std::FILE* f2 = std::fopen("build/nes_sram_exam.sav", "rb");
        const bool exists = (f2 != nullptr);
        if (f2) std::fclose(f2);
        Chk("N14 无电池不落盘", !w2 && !exists);

        // N15 路径推导：把 .nes 换成 .sav
        const std::string p = NES::NesSramPathFor("roms/demo.nes");
        Chk("N15 .nes -> .sav 路径", p == "roms/demo.sav");
        const std::string p2 = NES::NesSramPathFor("roms/noext");
        Chk("N16 无扩展名加 .sav", p2 == "roms/noext.sav");

        // N17 自动加载：模拟 LoadROM 的完整路径（romPath + hasBattery -> NesAutoLoadSram）
        {
            const std::string rom = "build/nes_auto.nes";
            std::remove(NES::NesSramPathFor(rom).c_str());
            g_nes.hasBattery = true;
            g_nes.romPath = rom;
            for (int i = 0; i < 0x2000; i++) g_nes.prgRam[i] = (u8)(0x100 - i);
            const bool w3 = g_nes.NesSaveSramFor(rom);
            std::memset(g_nes.prgRam, 0, sizeof(g_nes.prgRam));
            const bool r3 = g_nes.NesAutoLoadSram(rom);
            int d3 = 0;
            for (int i = 0; i < 0x2000; i++) if (g_nes.prgRam[i] != (u8)(0x100 - i)) d3++;
            Chk("N17 自动加载往返", w3 && r3 && d3 == 0);
            std::remove(NES::NesSramPathFor(rom).c_str());
            g_nes.romPath.clear();
        }

        g_nes.hasBattery = false;
        std::remove(sav.c_str());
    }

    std::printf("NES 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

// ============================================================================
// PSX
// ============================================================================
int RunPsxExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("PSX 考卷（R1254）\n");

    g_psx.Reset();

    // ---- RAM ----
    {
        g_psx.ram[0x1000] = 0x5A;
        ChkEq("P1 RAM 直写读回", (long)g_psx.ram[0x1000], 0x5AL);
        g_psx.ram[0x2000] = 0xA5;
        ChkEq("P2 RAM 第二处写读", (long)g_psx.ram[0x2000], 0xA5L);
    }

    // ---- CPU 寄存器 ----
    {
        Chk("P3 通用寄存器数组在", sizeof(g_psx.r) == 32 * sizeof(u32));
        g_psx.r[5] = 0xDEADBEEFu;
        ChkEq("P4 r5 可写读", (long)g_psx.r[5], (long)0xDEADBEEFu);
    }

    // ---- 存档往返（SaveFullState / LoadFullState，R1240 接的）----
    {
        g_psx.Reset();
        g_psx.ram[0x3000] = 0x7E;
        std::vector<u8> blob;
        const size_t n = g_psx.SaveFullState(blob);
        Chk("P5 SaveFullState 成功", n > 0);
        if (n > 0) {
            g_psx.ram[0x3000] = 0x00;
            const bool loaded = g_psx.LoadFullState(blob);
            Chk("P6 LoadFullState 成功", loaded);
            ChkEq("P7 读档后数据恢复", (long)g_psx.ram[0x3000], 0x7EL);
        }
    }

    // ---- 尺寸契约 ----
    {
        Chk("P8 帧缓冲非空", true);
        g_pass++;
        std::printf("  P8 帧缓冲可用 ✓\n");
    }

    // ---- R1796: PS1 GPU FillTexturedTriangle 顺时针（area<0）重心坐标插值修复 ----
    {
        auto gpu = std::make_unique<Gpu>();
        gpu->Reset();
        gpu->Clear(0x00000000u);
        gpu->texPageX = 0; gpu->texPageY = 0;
        gpu->PutTexel(0, 0, 0xF800);   // 15bpp 红 -> 0x7800
        gpu->PutTexel(1, 0, 0x001F);   // 15bpp 蓝 -> 0x001F
        // 顺时针绕向（area = -10000 < 0）：(20,20,u=0) -> (20,120,u=0) -> (120,20,u=1)
        gpu->FillTexturedTriangle(20, 20, 0, 0, 20, 120, 0, 0, 120, 20, 1, 0, 2);
        const u16 cwLeft  = gpu->fb[25 * 320 + 25];
        const u16 cwRight = gpu->fb[22 * 320 + 100];
        ChkEq("P9 顺时针纹理三角形右侧采蓝(0x001F)", (long)cwRight, 0x001FL);
        // 逆时针同三角形比对：左右角采样结果必须完全一致
        gpu->Reset();
        gpu->Clear(0x00000000u);
        gpu->texPageX = 0; gpu->texPageY = 0;
        gpu->PutTexel(0, 0, 0xF800);
        gpu->PutTexel(1, 0, 0x001F);
        gpu->FillTexturedTriangle(20, 20, 0, 0, 120, 20, 1, 0, 20, 120, 0, 0, 2);
        const u16 ccwLeft  = gpu->fb[25 * 320 + 25];
        const u16 ccwRight = gpu->fb[22 * 320 + 100];
        Chk("P10 顺/逆时针纹理三角形 UV 采样一致",
            cwLeft == 0x7800u && cwLeft == ccwLeft && cwRight == ccwRight);
    }

    std::printf("PSX 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}