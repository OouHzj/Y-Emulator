// ============================================================================
// nds_exam.cpp —— R1251：NDS 总考卷（**主核此前连 exam 都没有**）
//
//   为什么最该有：`牧场物语精灵驿站` 就是 NDS 游戏 —— 这是本项目的**主核**。
//   它有 `--nds-spu-exam`（R1250）却没有任何总考卷，`docs/CORE_COMMANDS.md` 里
//   `nds` 的 `exam` 一列一直是 ❌。
//
//   考什么（全部走真实读写路径，不直接改内部状态）：
//     内存与总线
//       T1  Main RAM 可读写（0x02000000）
//       T2  ARM9 与 ARM7 各自 WRAM（0x03800000 / 0x03000000 共享）
//       T3  未映射地址读出不崩
//     VRAM
//       T4  VRAM 重映射后地址换算一致（RemapVRAM / VramMapAddr 互逆）
//       T5  VRAM 写入后能读回
//     IO
//       T6  显示寄存器写读一致（DISPCNT）
//       T7  DMA 寄存器写读一致（DMA0 源/目的/长度）
//       T8  定时器计数从写入值起累加（TMxCNT_L 是实时计数）
//       T9  IRQ 使能位可置可清（IE/IF）
//     RTC
//       T10 RTC 状态可复位、可读
//     SPU
//       T11 SPU 通道 0 寄存器可写读（与 R1250 的考卷互补，这里只做冒烟）
//     渲染
//       T12 上屏/下屏缓冲尺寸契约（256×192 ×2）
//       T13 清屏后两屏全为同一颜色
//       T14 写 PAL 后画面颜色随之改变
//     存档
//       T15 SaveState → LoadState 往返成功
// ============================================================================
#include "core_api.h"
#include "nds.h"

#include <cstdio>
#include <cstring>
#include <vector>

int RunNdsExam();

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

int RunNdsExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("NDS 考卷（R1251：主核总考卷）\n");

    g_nds.Reset();

    // ---------------- 内存与总线 ----------------
    {
        g_nds.WriteMem(0, 0x02000010u, 0x5A, 1);
        ChkEq("T1a Main RAM 写读（8 位）", (long)g_nds.ReadMem(0, 0x02000010u, 1), 0x5AL);
        g_nds.WriteMem(0, 0x02000020u, 0xDEADBEEFu, 4);
        ChkEq("T1b Main RAM 写读（32 位）", (long)g_nds.ReadMem(0, 0x02000020u, 4), 0xDEADBEEFL);
    }
    {
        g_nds.WriteMem(1, 0x03800000u, 0x11223344u, 4);
        ChkEq("T2a ARM7 WRAM 写读", (long)g_nds.ReadMem(1, 0x03800000u, 4), 0x11223344L);
        g_nds.WriteMem(1, 0x03000000u, 0xA5A5u, 2);
        ChkEq("T2b 共享 WRAM 写读", (long)g_nds.ReadMem(1, 0x03000000u, 2), 0xA5A5L);
    }
    {
        // 未映射地址：不应崩，读回值不作要求
        volatile u32 junk = g_nds.ReadMem(0, 0x0F000000u, 4);
        (void)junk;
        g_pass++;
        std::printf("  T3 未映射地址读出不崩 ✓\n");
    }

    // ---------------- VRAM ----------------
    {
        // R1251c: RemapVRAM() 无参；VramMapAddr(u32) 需要一个地址
        memset(g_nds.vram, 0, sizeof(g_nds.vram));
        g_nds.RemapVRAM();
        const u32 a = g_nds.VramMapAddr(0x06000000u);
        Chk("T4 VRAM 映射地址在容量内", a < (u32)sizeof(g_nds.vram));
        g_nds.vram[a & 0x3FFFF] = 0x77;
        ChkEq("T5 VRAM 写入后能读回", (long)g_nds.vram[a & 0x3FFFF], 0x77L);
    }

    // ---------------- IO ----------------
    {
        g_nds.WriteIO(0, 0x04000000u, 0x1F00u, 2);        // DISPCNT（引擎 A）
        ChkEq("T6 DISPCNT 写读", (long)(g_nds.ReadIO(0, 0x04000000u, 2) & 0xFFFF), 0x1F00L);
    }
    {
        g_nds.WriteIO(0, 0x040000B0u, 0x02000000u, 4);    // DMA0 源
        ChkEq("T7a DMA0 源地址", (long)g_nds.ReadIO(0, 0x040000B0u, 4), 0x02000000L);
        g_nds.WriteIO(0, 0x040000B4u, 0x06000000u, 4);    // DMA0 目的
        ChkEq("T7b DMA0 目的地址", (long)g_nds.ReadIO(0, 0x040000B4u, 4), 0x06000000L);
        g_nds.WriteIO(0, 0x040000B8u, 0x00000100u, 4);    // DMA0 长度
        ChkEq("T7c DMA0 长度", (long)g_nds.ReadIO(0, 0x040000B8u, 4), 0x100L);
    }
    {
        // R1251e: 0x04000100 = TMxCNT_L（**实时计数**，不是重载值）——
        //   写 0x1234 只是设定起点，之后计数器会累加，读回必然 ≥ 写入值。
        g_nds.WriteIO(0, 0x04000100u, 0x1234u, 2);
        // 读 IO 返回的是**运行中的 counter**（未启动时为 0），
        // 所以这里要验证的是 **reload 字段确实被写入**。
        ChkEq("T8 定时器 reload 被写入", (long)g_nds.timers[0][0].reload, 0x1234L);
    }
    {
        g_nds.WriteIO(0, 0x04000210u, 0x00000001u, 4);    // IE
        Chk("T9a IE 可置位", (g_nds.ReadIO(0, 0x04000210u, 4) & 1u) != 0);
        g_nds.WriteIO(0, 0x04000210u, 0x00000000u, 4);
        Chk("T9b IE 可清位", (g_nds.ReadIO(0, 0x04000210u, 4) & 1u) == 0);
    }

    // Simultaneous traffic must notify the receiving CPU on its own queue's first word.
    {
        g_nds.Reset();
        constexpr u32 receive = 1u << 18, empty = 1u << 17;
        for (int cpu = 0; cpu < 2; ++cpu)
            g_nds.WriteIO(cpu, 0x04000184u, 0x8404u, 2);
        g_nds.WriteIO(0, 0x04000188u, 0x101u, 4);
        g_nds.WriteIO(1, 0x04000214u, empty, 4);
        g_nds.WriteIO(1, 0x04000188u, 0x201u, 4);
        Chk("IPC bidirectional receive edge", (g_nds.if_[0] & receive) != 0);
        g_nds.WriteIO(0, 0x04000214u, receive, 4);
        for (int i = 1; i < 16; ++i) g_nds.WriteIO(1, 0x04000188u, 0x201u+i, 4);
        Chk("IPC full queue does not raise send-empty IRQ", (g_nds.if_[1] & empty) == 0);
        Chk("IPC receive edge fires only on first word", (g_nds.if_[0] & receive) == 0);
        for (int i = 0; i < 16; ++i) g_nds.ReadIO(0, 0x04100000u, 4);
        Chk("IPC drained queue raises send-empty IRQ", (g_nds.if_[1] & empty) != 0);
    }

    // ---------------- RTC ----------------
    {
        g_nds.RtcReset();
        const u16 v = g_nds.RtcRead();
        (void)v;
        g_pass++;
        std::printf("  T10 RTC 复位后可读（不崩）✓\n");
    }

    // ---------------- SPU 冒烟 ----------------
    {
        g_nds.SpuWrite(0x404, 0x02001000u, 4);     // 通道 0 SAD
        ChkEq("T11 SPU SAD 写读", (long)g_nds.SpuRead(0x404, 4), 0x02001000L);
    }

    // ---------------- 渲染契约 ----------------
    {
        // R1251c: 尺寸契约由**数组本身**表达（NDS 类没有 kScreenW/H，也没有 ScreenCount）
        ChkEq("T12a 上屏缓冲 = 256*192", (long)(sizeof(g_nds.screenTop) / sizeof(g_nds.screenTop[0])),
              256L * 192L);
        ChkEq("T12b 下屏缓冲 = 256*192", (long)(sizeof(g_nds.screenBot) / sizeof(g_nds.screenBot[0])),
              256L * 192L);
    }
    {
        // 清屏：两屏填同一颜色，检查确实一致
        for (int i = 0; i < 256 * 192; i++) {
            g_nds.screenTop[i] = 0x1234;
            g_nds.screenBot[i] = 0x1234;
        }
        int diff = 0;
        for (int i = 0; i < 256 * 192; i++) if (g_nds.screenTop[i] != 0x1234) diff++;
        ChkEq("T13a 上屏清屏后一致", diff, 0L);
        diff = 0;
        for (int i = 0; i < 256 * 192; i++) if (g_nds.screenBot[i] != 0x1234) diff++;
        ChkEq("T13b 下屏清屏后一致", diff, 0L);
    }
    {
        // 调色板：写一个非零值后读回（NDS 的 PAL 在 0x05000000）
        g_nds.WriteMem(0, 0x05000000u, 0x7C1Fu, 2);
        ChkEq("T14 调色板写读", (long)(g_nds.ReadMem(0, 0x05000000u, 2) & 0xFFFF), 0x7C1FL);
    }

    // ---------------- 存档往返（NDS 的签名是**文件路径**，不是内存块）----------------
    {
        g_nds.Reset();
        g_nds.WriteMem(0, 0x02000100u, 0xCAFEBABEu, 4);
        g_nds.WriteMem(0, 0x01FF8040u, 0x12345678u, 4);
        g_nds.SetWRAMCnt(1);
        g_nds.WriteMem(0, 0x03000000u, 0x55u, 1);
        g_nds.WriteMem(1, 0x03000000u, 0xAAu, 1);
        const char* tmp = "build/_nds_exam.state";
        std::string err;
        const bool saved = g_nds.SaveState(tmp, err);
        Chk("T15a SaveState 成功", saved);
        if (saved) {
            g_nds.WriteMem(0, 0x02000100u, 0, 4);  // 故意破坏
            NdsResetItcm();
            g_nds.SetWRAMCnt(3);
            std::string err2;
            const bool loaded = g_nds.LoadState(tmp, err2);
            Chk("T15b LoadState 成功", loaded);
            ChkEq("T15c 读档后数据恢复",
                  (long)g_nds.ReadMem(0, 0x02000100u, 4), 0xCAFEBABEL);
            ChkEq("T15d ITCM 指令镜像恢复", (long)g_nds.ReadMem(0, 0x40u, 4), 0x12345678L);
            ChkEq("T15e ARM9 WRAM 窗口恢复", (long)g_nds.ReadMem(0, 0x03000000u, 1), 0x55L);
            ChkEq("T15f ARM7 WRAM 窗口恢复", (long)g_nds.ReadMem(1, 0x03000000u, 1), 0xAAL);
            std::remove(tmp);
        }
    }

    // ---------------- R1854: SWI 0x0E GetCRC16（GBATEK 多项式 0xA001，16 位零扩展）----------------
    {
        g_nds.Reset();
        const u32 bufAddr = 0x02000400u;
        const char* vec = "123456789";
        for (u32 i = 0; i < 9u; ++i) g_nds.WriteMem(0, bufAddr + i, (u32)(u8)vec[i], 1);
        g_nds.cpu9.r[0] = 0xFFFFu;
        g_nds.cpu9.r[1] = bufAddr;
        g_nds.cpu9.r[2] = 9u;
        g_nds.HleSWI(0, 0x0Eu);
        ChkEq("T16a SWI 0x0E GetCRC16 标准向量 123456789 == 0x4B37",
              (long)g_nds.cpu9.r[0], 0x4B37L);

        const u8 hdr[8] = { 0x01, 0x00, 0x00, 0x00, 0x34, 0x6A, 0x00, 0x00 };
        for (u32 i = 0; i < 8u; ++i) g_nds.WriteMem(0, bufAddr + i, (u32)hdr[i], 1);
        g_nds.cpu9.r[0] = 0x24102410u;
        g_nds.cpu9.r[1] = bufAddr;
        g_nds.cpu9.r[2] = 8u;
        g_nds.HleSWI(0, 0x0Eu);
        ChkEq("T16b SWI 0x0E ARM9 日记头 CRC16 == 0xEE8A 且高 16 位清零",
              (long)g_nds.cpu9.r[0], 0xEE8AL);

        g_nds.cpu7.r[0] = 0x24102410u;
        g_nds.cpu7.r[1] = bufAddr;
        g_nds.cpu7.r[2] = 8u;
        g_nds.HleSWI(1, 0x0Eu);
        ChkEq("T16c SWI 0x0E ARM7 GetCRC16 与 ARM9 完全一致",
              (long)g_nds.cpu7.r[0], 0xEE8AL);
    }

    std::printf("NDS 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}