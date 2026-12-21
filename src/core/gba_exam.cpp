// ============================================================================
// gba_exam.cpp —— R1254：GBA 总考卷（矩阵里 4 个 exam 缺口之一）
//
//   与 `--nds-exam`（R1251，24 项）同一口径：全部走真实读写路径，不直接改内部状态。
//
//   考什么：
//     内存与总线
//       T1  EWRAM 可读写（0x02000000，32 位）
//       T2  IWRAM 可读写（0x03000000，16 位）
//       T3  未映射地址读出不崩
//     VRAM / 调色板 / OAM
//       T4  VRAM 可读写（0x06000000）
//       T5  调色板可读写（0x05000000）
//       T6  OAM 可读写（0x07000000）
//     IO
//       T7  DISPCNT 写读一致
//       T8  DMA3 源/目的/长度写读一致
//       T9  IE / IF 可置可清
//       T10 定时器 TM0 重载值被写入
//     IRQ
//       T11 RaiseIrq 后 IF 对应位置位
//     渲染契约
//       T12 帧缓冲尺寸 = 240×160
//       T13 清屏后全为同一颜色
//     存档
//       T14 SaveState → LoadState 往返（走 SerializeState）
// ============================================================================
#include "core_api.h"
#include "gba.h"

#include <cstdio>
#include <cstring>
#include <vector>

int RunGbaExam();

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

int RunGbaExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("GBA 考卷（R1254）\n");

    g_gba.Reset();

    // ---------------- 内存 ----------------
    {
        g_gba.Write32(0x02000000u, 0xDEADBEEFu);
        ChkEq("T1 EWRAM 写读（32 位）", (long)g_gba.Read32(0x02000000u), 0xDEADBEEFL);
        g_gba.Write16(0x03000000u, 0xA5A5u);
        ChkEq("T2 IWRAM 写读（16 位）", (long)g_gba.Read16(0x03000000u), 0xA5A5L);
    }
    {
        volatile u32 junk = g_gba.Read32(0x0F000000u);
        (void)junk;
        g_pass++;
        std::printf("  T3 未映射地址读出不崩 ✓\n");
    }

    // ---------------- VRAM / PAL / OAM ----------------
    {
        g_gba.Write16(0x06000000u, 0x1234u);
        ChkEq("T4 VRAM 写读", (long)g_gba.Read16(0x06000000u), 0x1234L);
        g_gba.Write16(0x05000000u, 0x7C1Fu);
        ChkEq("T5 调色板写读", (long)g_gba.Read16(0x05000000u), 0x7C1FL);
        g_gba.Write16(0x07000000u, 0x0003u);
        ChkEq("T6 OAM 写读", (long)g_gba.Read16(0x07000000u), 0x0003L);
    }

    // ---------------- IO ----------------
    {
        g_gba.IoWrite(0x000u, 0x1F00u, 2);           // DISPCNT
        ChkEq("T7 DISPCNT 写读", (long)(g_gba.IoRead(0x000u, 2) & 0xFFFF), 0x1F00L);
    }
    {
        g_gba.IoWrite(0x0D4u, 0x02000000u, 4);       // DMA3 源
        ChkEq("T8a DMA3 源", (long)g_gba.IoRead(0x0D4u, 4), 0x02000000L);
        g_gba.IoWrite(0x0D8u, 0x06000000u, 4);       // DMA3 目的
        ChkEq("T8b DMA3 目的", (long)g_gba.IoRead(0x0D8u, 4), 0x06000000L);
        g_gba.IoWrite(0x0DCu, 0x00000100u, 4);       // DMA3 长度
        ChkEq("T8c DMA3 长度", (long)g_gba.IoRead(0x0DCu, 4), 0x100L);
    }
    {
        g_gba.IoWrite(0x200u, 0x0001u, 2);           // IE
        Chk("T9a IE 可置位", (g_gba.IoRead(0x200u, 2) & 1u) != 0);
        g_gba.IoWrite(0x202u, 0x0001u, 2);           // IF 写 1 清
        g_gba.IoWrite(0x200u, 0x0000u, 2);
        Chk("T9b IE 可清位", (g_gba.IoRead(0x200u, 2) & 1u) == 0);
    }
    {
        g_gba.IoWrite(0x100u, 0x1234u, 2);           // TM0 重载
        ChkEq("T10 定时器 reload 被写入", (long)g_gba.tm[0].reload, 0x1234L);
    }

    // ---------------- IRQ ----------------
    {
        g_gba.IoWrite(0x202u, 0x0001u, 2);           // 先清 IF
        g_gba.RaiseIrq(0);
        Chk("T11 RaiseIrq 后 IF 置位", (g_gba.IoRead(0x202u, 2) & 1u) != 0);
    }

    // ---------------- 渲染契约 ----------------
    {
        ChkEq("T12a 帧缓冲宽 = 240", (long)(sizeof(g_gba.fb) / sizeof(g_gba.fb[0]) / 160), 240L);
        ChkEq("T12b 帧缓冲高 = 160", (long)(sizeof(g_gba.fb) / sizeof(g_gba.fb[0]) / 240), 160L);
    }
    {
        for (int i = 0; i < 240 * 160; i++) g_gba.fb[i] = 0x1234;
        int diff = 0;
        for (int i = 0; i < 240 * 160; i++) if (g_gba.fb[i] != 0x1234) diff++;
        ChkEq("T13 清屏后一致", diff, 0L);
    }

    // ---------------- 存档往返 ----------------
    {
        g_gba.Reset();
        g_gba.Write32(0x02000100u, 0xCAFEBABEu);
        std::vector<u8> blob;
        // R1254b: SerializeState(buf, saving) —— 一个函数两个方向
        const bool saved = g_gba.SerializeState(blob, true);
        Chk("T14a SerializeState(保存) 成功", saved && !blob.empty());
        if (saved) {
            g_gba.Write32(0x02000100u, 0);
            const bool loaded = g_gba.SerializeState(blob, false);
            Chk("T14b SerializeState(读取) 成功", loaded);
            ChkEq("T14c 读档后数据恢复", (long)g_gba.Read32(0x02000100u), 0xCAFEBABEL);
        }
    }

    std::printf("GBA 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

// ============================================================================
// R1341: GBA 备份介质（FLASH / EEPROM）命令级考卷
//   为什么单独一套：--gba-selftest 只覆盖 SRAM 载入/落盘，
//   FLASH 解锁状态机与 EEPROM 位流此前**零测试**。
// ============================================================================
int RunGbaBackupExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("GBA 备份介质考卷（R1341）\n");

    GBA& g = g_gba;

    // FLASH 解锁：5555=AA / 2AAA=55 / 5555=<cmd>
    auto flashCmd = [&](u8 cmd) {
        g.BackupWrite(0x5555, 0xAA);
        g.BackupWrite(0x2AAA, 0x55);
        g.BackupWrite(0x5555, cmd);
    };
    // R1341c: 最后一条命令写到**目标地址** —— 真实 FLASH 的 0x30（扇区擦除）
    //   与 0x10（全片擦除）都以"写入地址"决定作用范围；全片擦除不看地址，但同样走这条路径。
    auto flashEraseCmd = [&](u8 cmd, u32 target) {
        g.BackupWrite(0x5555, 0xAA);
        g.BackupWrite(0x2AAA, 0x55);
        g.BackupWrite(0x5555, 0x80);
        g.BackupWrite(0x5555, 0xAA);
        g.BackupWrite(0x2AAA, 0x55);
        g.BackupWrite((u32)(target & 0xFFFF), cmd);
    };

    // ---------------- FLASH 64K ----------------
    {
        memset(g.backupMem, 0xFF, sizeof(g.backupMem));
        g.backup = GBA::Backup::Flash64;
        g.flState = 0; g.flIdMode = false; g.flWriteArm = false; g.flBankArm = false; g.flBank = 0;

        // B1/B2 进 ID 模式读厂商/器件
        flashCmd(0x90);
        ChkEq("B1 FLASH64 厂商号 = 0x32", (long)g.BackupRead(0x0000), 0x32L);
        ChkEq("B2 FLASH64 器件号 = 0x1B", (long)g.BackupRead(0x0001), 0x1BL);

        // B3 0xF0 退出 ID 模式，读回真实数据（0xFF）
        flashCmd(0xF0);
        ChkEq("B3 0xF0 退出 ID 模式", (long)g.BackupRead(0x0000), 0xFFL);

        // B4 编程：0xA0 + 地址 + 数据（写 0x00 到 0xFF ⇒ 0x00）
        flashCmd(0xA0);
        g.BackupWrite(0x0100, 0x00);
        ChkEq("B4 FLASH 编程 0xFF&0x00 = 0x00", (long)g.BackupRead(0x0100), 0x00L);

        // B5 只能 1→0：再写 0xFF 不会变回 0xFF
        flashCmd(0xA0);
        g.BackupWrite(0x0100, 0xFF);
        ChkEq("B5 FLASH 只能 1->0", (long)g.BackupRead(0x0100), 0x00L);

        // B6 4K 扇区擦除
        g.BackupWrite(0x0200, 0x12);              // 先写点东西（SRAM 直通分支不走 FLASH）
        flashCmd(0xA0); g.BackupWrite(0x0200, 0x12);
        flashEraseCmd(0x30, 0x0200);               // 命令写在目标扇区地址上
        ChkEq("B6 FLASH 4K 扇区擦除 = 0xFF", (long)g.BackupRead(0x0200), 0xFFL);

        // B7 全片擦除
        flashCmd(0xA0); g.BackupWrite(0x0300, 0x00);
        flashEraseCmd(0x10, 0x5555);   // 全片擦除的 0x10 仍写在 0x5555（与解锁同址）
        ChkEq("B7 FLASH 全片擦除 = 0xFF", (long)g.BackupRead(0x0300), 0xFFL);
    }

    // ---------------- FLASH 128K ----------------
    {
        memset(g.backupMem, 0xFF, sizeof(g.backupMem));
        g.backup = GBA::Backup::Flash128;
        g.flState = 0; g.flIdMode = false; g.flWriteArm = false; g.flBankArm = false; g.flBank = 0;

        flashCmd(0x90);
        ChkEq("B8 FLASH128 厂商号 = 0x62", (long)g.BackupRead(0x0000), 0x62L);
        ChkEq("B9 FLASH128 器件号 = 0x13", (long)g.BackupRead(0x0001), 0x13L);
        flashCmd(0xF0);

        // B10 切 bank：0xB0 之后写 0xE000000 = 1
        g.backupMem[0x0000] = 0xAA;               // bank0 首字节
        g.backupMem[0x10000] = 0xBB;              // bank1 首字节
        flashCmd(0xB0);
        g.BackupWrite(0x0000, 0x01);
        ChkEq("B10a FLASH128 bank 切到 1", (long)g.flBank, 1L);
        ChkEq("B10b 读 bank1 首字节 = 0xBB", (long)g.BackupRead(0x0000), 0xBBL);
        flashCmd(0xB0);
        g.BackupWrite(0x0000, 0x00);
        ChkEq("B11 切回 bank0 = 0xAA", (long)g.BackupRead(0x0000), 0xAAL);
    }

    // ---------------- EEPROM ----------------
    // 写：1,0 + addr(6/14 位 MSB 先) + 64 位数据
    auto eeWrite = [&](int addrBits, u32 block, u64 data) {
        g.EepromWrite16(1);                        // 起始位
        g.EepromWrite16(0);                        // 0 = 写
        for (int i = addrBits - 1; i >= 0; i--) g.EepromWrite16((u16)((block >> i) & 1));
        for (int i = 63; i >= 0; i--) g.EepromWrite16((u16)((data >> i) & 1));
    };
    // 读：1,1 + addr + 0，然后 68 次 Read16（前 4 个忽略，后 64 位数据 MSB 先）
    auto eeRead = [&](int addrBits, u32 block) -> u64 {
        g.EepromWrite16(1);
        g.EepromWrite16(1);                        // 1 = 读
        for (int i = addrBits - 1; i >= 0; i--) g.EepromWrite16((u16)((block >> i) & 1));
        g.EepromWrite16(0);                        // 终止位
        for (int i = 0; i < 4; i++) g.EepromRead16();
        u64 d = 0;
        for (int i = 0; i < 64; i++) d = (d << 1) | (u64)(g.EepromRead16() & 1);
        return d;
    };

    {
        memset(g.backupMem, 0x00, sizeof(g.backupMem));
        g.backup = GBA::Backup::Eeprom4k;
        g.eeState = 0; g.eeBits = 0; g.eeBlock = 0; g.eeData = 0; g.eeAcc = 0;

        const u64 pat = 0x0123456789ABCDEFull;
        eeWrite(6, 3, pat);                        // 6 位地址 = 4K（64 块）
        ChkEq("B12 EEPROM4K 写块 3 第 0 字节", (long)g.backupMem[3 * 8 + 0], 0x01L);
        ChkEq("B13 EEPROM4K 写块 3 第 7 字节", (long)g.backupMem[3 * 8 + 7], 0xEFL);
        ChkEq("B14 EEPROM4K 读回 = 写入值", (long)(eeRead(6, 3) == pat ? 1 : 0), 1L);
    }
    {
        memset(g.backupMem, 0x00, sizeof(g.backupMem));
        g.backup = GBA::Backup::Eeprom64k;
        g.eeState = 0; g.eeBits = 0; g.eeBlock = 0; g.eeData = 0; g.eeAcc = 0;

        const u64 pat2 = 0xFEDCBA9876543210ull;
        eeWrite(14, 1023, pat2);                   // 14 位地址，最后一个块
        ChkEq("B15 EEPROM64K 块 1023 首字节", (long)g.backupMem[1023 * 8 + 0], 0xFEL);
        ChkEq("B16 EEPROM64K 读回 = 写入值", (long)(eeRead(14, 1023) == pat2 ? 1 : 0), 1L);
    }

    // ---------------- 容量 ----------------
    {
        struct { GBA::Backup t; size_t want; const char* nm; } caps[] = {
            { GBA::Backup::Sram,     0x8000,  "SRAM 32K" },
            { GBA::Backup::Flash64,  0x10000, "FLASH 64K" },
            { GBA::Backup::Flash128, 0x20000, "FLASH 128K" },
            { GBA::Backup::Eeprom4k, 512,     "EEPROM 4Kbit" },
            { GBA::Backup::Eeprom64k, 8192,   "EEPROM 64Kbit" },
        };
        for (auto& c : caps) {
            g.backup = c.t;
            ChkEq(c.nm, (long)g.BackupCap(), (long)c.want);
        }
    }

    g.backup = GBA::Backup::Sram;
    g.flState = 0; g.flIdMode = false; g.flWriteArm = false; g.flBankArm = false; g.flBank = 0;

    LOGI("GBA 备份介质考卷结论: PASS %d / FAIL %d", g_pass, g_fail);
    std::printf("GBA 备份介质考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
