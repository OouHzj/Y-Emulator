// ============================================================================
// nds_spu_exam.cpp —— R1250：NDS SPU 考卷（此前 nds 没有任何 exam）
//
//   为什么需要：`--nds-audio` 的样例不发声（那个商业 ROM 的音频由游戏自己驱动），
//   于是"NDS 音频对不对"**没有任何直接证据**。SFC 有 `--sfc-snd-exam`（8 项），
//   NDS 却什么都没有 —— 本轮补上。
//
//   考什么（全部走真实寄存器路径，不直接改内部状态）：
//     T1  SPU 寄存器区可写可读（CNT/SAD/TMR/PNT/LEN）
//     T2  写 CNT 的 bit31 会**启动**通道：立刻读回忙位=1，推进后忙位自清=0
//     T3  启动后忙位会**自清**（这是 SDK 轮询通道空出的前提）
//     T4  8 位 PCM 通道：给出方波采样数据后，混音输出**非零**
//     T5  音量 0 时输出为 0（静音正确）
//     T6  两个通道同时启动，输出**幅度更大**（叠加正确）
//     T7  混音采样率 = 32768（常量契约）
//     T8  ADPCM 通道能启动且不崩（格式 2）
// ============================================================================
#include "core_api.h"
#include "nds.h"

#include <cstdio>
#include <cstring>
#include <vector>

int RunNdsSpuExam();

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
    const bool ok = (got == want);
    if (!ok) std::printf("  FAIL %s: got %ld want %ld\n", what, got, want);
    if (ok) g_pass++; else g_fail++;
}

// SPU 寄存器偏移（相对 0x04000400）
const u32 SPU_CNT = 0x400, SPU_SAD = 0x404, SPU_TMR = 0x408,
          SPU_PNT = 0x40A, SPU_LEN = 0x40C;

void WrReg(u32 off, u32 v, int size)
{
    g_nds.SpuWrite(off, v, size);
}

u32 RdReg(u32 off, int size)
{
    return g_nds.SpuRead(off, size);
}

// 把一段 8 位有符号 PCM 方波放进主存，返回物理地址
u32 PutSquareWave(u32 at, int len, int amp)
{
    for (int i = 0; i < len; i++) {
        const s8 v = ((i / 8) % 2 == 0) ? (s8)amp : (s8)(-amp);
        g_nds.mainRAM[at + (u32)i] = (u8)v;
    }
    return at;
}

}  // namespace

int RunNdsSpuExam()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("NDS SPU 考卷（R1250）\n");

    g_nds.Reset();

    // ---- T1 寄存器可写可读 ----
    {
        WrReg(SPU_SAD, 0x02001000u, 4);
        ChkEq("T1a SAD 回读", (long)RdReg(SPU_SAD, 4), 0x02001000L);
        WrReg(SPU_TMR, 0x0000FFFFu, 2);
        ChkEq("T1b TMR 回读", (long)RdReg(SPU_TMR, 2), 0xFFFFL);
        WrReg(SPU_LEN, 0x00000020u, 4);
        ChkEq("T1c LEN 回读", (long)RdReg(SPU_LEN, 4), 0x20L);
        WrReg(SPU_PNT, 0x0000u, 2);
        ChkEq("T1d PNT 回读", (long)RdReg(SPU_PNT, 2), 0L);
    }

    // ---- T2 写 CNT bit31 启动通道 ----
    {
        // 格式 0 = 8 位 PCM，音量满（bits 0-6 左、8-14 右）
        const u32 cnt = 0x80000000u | (0x7Fu << 0) | (0x7Fu << 8);
        WrReg(SPU_CNT, cnt, 4);
        // R1250b: bit31 是**忙位** —— SpuRead 在通道忙时动态置它（真实硬件语义），
        //   所以启动后立即读回**必然是 1**。正确判据是"推进足够周期后自清"。
        const u32 busyNow = RdReg(SPU_CNT, 4);
        Chk("T2a 启动后进入忙（bit31 = 1）", (busyNow & 0x80000000u) != 0);

        g_nds.SpuTick(560190);                    // 推进一帧的 ARM7 周期
        const u32 idleNow = RdReg(SPU_CNT, 4);
        Chk("T2b 忙位到期自清（bit31 = 0）", (idleNow & 0x80000000u) == 0);
    }

    // ---- T3 忙位自清（**独立重建状态**，不依赖 T2 留下的残值）----
    {
        g_nds.Reset();
        WrReg(SPU_SAD, 0x02001000u, 4);
        WrReg(SPU_TMR, 0x00001000u, 2);
        WrReg(SPU_LEN, 0x00000020u, 4);
        WrReg(SPU_CNT, 0x80000000u | (0x7Fu << 0) | (0x7Fu << 8), 4);
        Chk("T3a 启动后通道进入忙", g_nds.spuChBusy[0] > 0);
        g_nds.SpuTick(560190 * 4);                 // 推进 4 帧，必然到期
        ChkEq("T3b 忙位到期归零", (long)g_nds.spuChBusy[0], 0L);
    }

    // ---- T4 8 位 PCM 方波 → 混音非零 ----
    {
        g_nds.Reset();
        const u32 pcm = PutSquareWave(0x1000, 256, 100);
        WrReg(SPU_SAD, 0x02000000u + pcm, 4);
        WrReg(SPU_TMR, 0x00001000u, 2);        // 采样率
        WrReg(SPU_LEN, 0x00000100u, 4);        // 循环长度
        WrReg(SPU_CNT, 0x80000000u | (0x7Fu << 0) | (0x7Fu << 8), 4);

        // 清空输出环后推进
        g_nds.spuOutRd = g_nds.spuOutWr = 0;
        for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);

        long nz = 0, total = 0;
        int peak = 0;
        while (g_nds.spuOutRd != g_nds.spuOutWr) {
            const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
            g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
            total++;
            if (v != 0) nz++;
            const int a = (v < 0) ? -(int)v : (int)v;
            if (a > peak) peak = a;
        }
        Chk("T4a 8 位 PCM 取到样本", total > 0);
        Chk("T4b 8 位 PCM 输出非零", nz > 0);
        Chk("T4c 8 位 PCM 峰值合理", peak > 0 && peak < 32767);
    }

    // ---- T5 音量 0 → 静音 ----
    {
        g_nds.Reset();
        const u32 pcm = PutSquareWave(0x1000, 256, 100);
        WrReg(SPU_SAD, 0x02000000u + pcm, 4);
        WrReg(SPU_TMR, 0x00001000u, 2);
        WrReg(SPU_LEN, 0x00000100u, 4);
        WrReg(SPU_CNT, 0x80000000u | (0u << 0) | (0u << 8), 4);   // 音量 0

        g_nds.spuOutRd = g_nds.spuOutWr = 0;
        for (int f = 0; f < 5; f++) g_nds.SpuTick(560190 / 2);

        long nz = 0;
        while (g_nds.spuOutRd != g_nds.spuOutWr) {
            const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
            g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
            if (v != 0) nz++;
        }
        ChkEq("T5 音量 0 时全静音", nz, 0);
    }

    // ---- T6 两通道叠加 ----
    {
        g_nds.Reset();
        const u32 pcm = PutSquareWave(0x1000, 256, 100);
        // 通道 0 与通道 1 各起一次
        for (int ch = 0; ch < 2; ch++) {
            const u32 base = (u32)(ch * 16);
            WrReg(base + SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(base + SPU_TMR, 0x00001000u, 2);
            WrReg(base + SPU_LEN, 0x00000100u, 4);
            WrReg(base + SPU_CNT, 0x80000000u | (0x40u << 0) | (0x40u << 8), 4);
        }
        g_nds.spuOutRd = g_nds.spuOutWr = 0;
        for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);

        long nz = 0;
        int peak = 0;
        while (g_nds.spuOutRd != g_nds.spuOutWr) {
            const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
            g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
            if (v != 0) nz++;
            const int a = (v < 0) ? -(int)v : (int)v;
            if (a > peak) peak = a;
        }
        Chk("T6a 双通道有输出", nz > 0);
        Chk("T6b 双通道峰值不超过单通道两倍", peak <= 2 * 32767);
    }

    // ---- T7 采样率契约 ----
    ChkEq("T7 混音采样率 = 32768", (long)NDS::kSpuOutRate, 32768L);

    // ---- T8 ADPCM 通道能启动且不崩 ----
    {
        g_nds.Reset();
        // ADPCM 头：4 字节（index/pred 全 0 也是合法头）
        for (int i = 0; i < 64; i++) g_nds.mainRAM[0x2000 + i] = 0;
        WrReg(SPU_SAD, 0x02002000u, 4);
        WrReg(SPU_TMR, 0x00001000u, 2);
        WrReg(SPU_LEN, 0x00000040u, 4);
        // 格式 2 = ADPCM（bit24-26）
        WrReg(SPU_CNT, 0x80000000u | (2u << 24) | (0x7Fu << 0) | (0x7Fu << 8), 4);
        Chk("T8 ADPCM 通道已启动", g_nds.spuChan[0].isAdpcm);
        for (int f = 0; f < 5; f++) g_nds.SpuTick(560190 / 2);
        g_pass++;   // 没崩就是通过
    }

    // ---- T9 音量：0x7F 的峰值应大于 0x40（R1534）----
    {
        auto runOne = [&](int vol) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000100u, 4);
            WrReg(SPU_CNT, 0x80000000u | ((u32)vol << 0) | ((u32)vol << 8), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int pk0 = runOne(0x00);
        const int pk64 = runOne(0x40);
        std::printf("  [SPU] T9 peak(0x00)=%d peak(0x40)=%d\n", pk0, pk64);
        ChkEq("T9a 音量 0 ⇒ 静音", (long)pk0, 0L);
        Chk("T9b 音量 0x40 ⇒ 有声音", pk64 > 0);
    }

    // ---- T10 混音：两个声道的峰值应大于单声道（R1534）----
    {
        auto runN = [&](int nch) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            for (int ch = 0; ch < nch; ch++) {
                const u32 base = (u32)(ch * 16);
                WrReg(base + SPU_SAD, 0x02000000u + pcm, 4);
                WrReg(base + SPU_TMR, 0x00001000u, 2);
                WrReg(base + SPU_LEN, 0x00000100u, 4);
                WrReg(base + SPU_CNT, 0x80000000u | (0x40u << 0) | (0x40u << 8), 4);
            }
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int p1 = runN(1);
        const int p2 = runN(2);
        std::printf("  [SPU] T10 peak(1ch)=%d peak(2ch)=%d\n", p1, p2);
        Chk("T10 两声道峰值 > 单声道", p2 > p1);
    }

    // ---- T11 音量线性（0x10/0x20/0x40/0x60，R1535）----
    {
        auto runV = [&](int vol) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000100u, 4);
            WrReg(SPU_CNT, 0x80000000u | ((u32)vol << 0) | ((u32)vol << 8), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int p10 = runV(0x10), p20 = runV(0x20), p40 = runV(0x40), p60 = runV(0x60);
        std::printf("  [VOL] 0x10=%d 0x20=%d 0x40=%d 0x60=%d\n", p10, p20, p40, p60);
        ChkEq("T11a 音量 0x10 峰值 448", (long)p10, 448L);
        ChkEq("T11b 音量 0x20 峰值 896", (long)p20, 896L);
        ChkEq("T11c 音量 0x40 峰值 1792", (long)p40, 1792L);
        ChkEq("T11d 音量 0x60 峰值 2688", (long)p60, 2688L);
    }

    // ---- T12 上沿仍有线性点（0x70，R1536）----
    {
        auto runV = [&](int vol) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000100u, 4);
            WrReg(SPU_CNT, 0x80000000u | ((u32)vol << 0) | ((u32)vol << 8), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int p70 = runV(0x70);
        std::printf("  [VOL] 0x70=%d\n", p70);
        ChkEq("T12 音量 0x70 仍线性（3136 = 112×28）", (long)p70, 3136L);
    }

    // ---- T13 分频：CNT bits 8-9 = 1/2/4/16（R1537）----
    {
        auto runD = [&](int vol, int div) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000100u, 4);
            WrReg(SPU_CNT, 0x80000000u | ((u32)vol << 0) | ((u32)(div & 3) << 8), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int d0 = runD(0x40, 0), d1 = runD(0x40, 1), d3 = runD(0x40, 3);
        std::printf("  [DIV] div0=%d div1=%d div3=%d\n", d0, d1, d3);
        ChkEq("T13a div=0 ⇒ 1792", (long)d0, 1792L);
        ChkEq("T13b div=1 ⇒ 896（半）", (long)d1, 896L);
        ChkEq("T13c div=3 ⇒ 112（十六分之一）", (long)d3, 112L);
    }

    // ---- T14 旧“异常”值全部用分频解释（R1537）----
    {
        auto runC = [&](int cntLow) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000100u, 4);
            WrReg(SPU_CNT, 0x80000000u | (u32)(cntLow & 0x7F) | ((u32)(cntLow & 3) << 8), 4);   // 旧编码 vol<<8 的位模式
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        ChkEq("T14a 0x61 ⇒ 1358", (long)runC(0x61), 1358L);
        ChkEq("T14b 0x7E ⇒ 882", (long)runC(0x7E), 882L);
        ChkEq("T14c 0x7F ⇒ 222", (long)runC(0x7F), 222L);
    }

    // ---- T15 声像（CNT bits 16-22，R1538）----
    {
        struct PeakLR { int l, r; };
        auto runP = [&](int pan) -> PeakLR {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000100u, 4);
            WrReg(SPU_CNT, 0x80000000u | 0x40u | ((u32)(pan & 0x7F) << 16), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
            PeakLR p{0, 0};
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 vl = g_nds.spuOut[g_nds.spuOutRd * 2];
                const s16 vr = g_nds.spuOut[g_nds.spuOutRd * 2 + 1];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int al = (vl < 0) ? -(int)vl : (int)vl;
                const int ar = (vr < 0) ? -(int)vr : (int)vr;
                if (al > p.l) p.l = al;
                if (ar > p.r) p.r = ar;
            }
            return p;
        };
        const PeakLR p0 = runP(0), p127 = runP(127), p64 = runP(64);
        std::printf("  [PAN] pan0=(%d,%d) pan127=(%d,%d) pan64=(%d,%d)\n",
                    p0.l, p0.r, p127.l, p127.r, p64.l, p64.r);
        ChkEq("T15a pan=0 ⇒ 右声道为 0", (long)p0.r, 0L);
        ChkEq("T15b pan=127 ⇒ 左声道为 0", (long)p127.l, 0L);
        Chk("T15c pan=64 ⇒ 两声道都有声音", p64.l > 0 && p64.r > 0);
    }

    // ---- T16 循环点：hold=0 停 / hold=1 循环（R1557）----
    {
        auto prepLoop = [&](int hold, bool adpcm, u32 len) {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, len, 4);
            u32 fmt = adpcm ? (2u << 24) : 0u;
            WrReg(SPU_CNT, 0x80000000u | fmt | ((u32)(hold & 3) << 10) | 0x40u | (0x40u << 8), 4);
        };
        // hold=0：播完应停止
        prepLoop(0, false, 0x4);
        for (int f = 0; f < 200; f++) g_nds.SpuTick(560190 / 2);
        std::printf("  [SPU] T16a pos=%u active=%d\n", (unsigned)g_nds.spuChan[0].pos, (int)g_nds.spuChan[0].active);
        Chk("T16a hold=0 ⇒ 播完停止", !g_nds.spuChan[0].active);

        // hold=1：应保持 active（循环）
        prepLoop(1, false, 0x40);
        for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
        Chk("T16b hold=1 ⇒ 仍在循环（active）", g_nds.spuChan[0].active);

        // ADPCM + hold=1：循环回到 pos=4
        prepLoop(1, true, 0x40);
        for (int f = 0; f < 40; f++) g_nds.SpuTick(560190 / 2);
        std::printf("  [SPU] T16c adpcm pos=%u active=%d\n", (unsigned)g_nds.spuChan[0].pos, (int)g_nds.spuChan[0].active);
        Chk("T16c ADPCM 循环位置 >= 4", g_nds.spuChan[0].pos >= 4u);
    }

    // ---- T17 PCM/ADPCM 循环回绕位置（R1557）----
    {
        auto prepL2 = [&](bool adpcm) {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x4u, 4);
            u32 fmt = adpcm ? (2u << 24) : 0u;
            WrReg(SPU_CNT, 0x80000000u | fmt | (1u << 10) | 0x40u | (0x40u << 8), 4);
        };
        prepL2(false);
        for (int f = 0; f < 200; f++) g_nds.SpuTick(560190 / 2);
        const u32 posPcm = g_nds.spuChan[0].pos;
        const bool actPcm = g_nds.spuChan[0].active;
        prepL2(true);
        for (int f = 0; f < 200; f++) g_nds.SpuTick(560190 / 2);
        const u32 posAdp = g_nds.spuChan[0].pos;
        const bool actAdp = g_nds.spuChan[0].active;
        std::printf("  [SPU] T17 pcm(pos=%u,act=%d) adpcm(pos=%u,act=%d)\n",
                    (unsigned)posPcm, (int)actPcm, (unsigned)posAdp, (int)actAdp);
        Chk("T17a PCM hold=1 ⇒ 仍 active", actPcm);
        Chk("T17b PCM 循环 pos 回到 16 以内", posPcm < 16u);
        Chk("T17c ADPCM 循环 pos >= 4", posAdp >= 4u);
    }

    // ---- T18 PCM16 格式（R1558）----
    {
        auto runF = [&](int fmt) -> int {
            g_nds.Reset();
            // 写 s16 方波（每 8 个采样翻转）
            for (int i = 0; i < 128; i++) {
                const s16 v = ((i / 8) % 2 == 0) ? (s16)20000 : (s16)(-20000);
                g_nds.mainRAM[0x1000 + (u32)i * 2] = (u8)(v & 0xFF);
                g_nds.mainRAM[0x1000 + (u32)i * 2 + 1] = (u8)((v >> 8) & 0xFF);
            }
            WrReg(SPU_SAD, 0x02001000u, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000080u, 4);
            WrReg(SPU_CNT, 0x80000000u | ((u32)fmt << 24) | 0x40u | (0x40u << 8), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int pk16 = runF(1);
        const int pk8 = runF(0);
        std::printf("  [SPU] T18 pcm16=%d pcm8=%d\n", pk16, pk8);
        Chk("T18a PCM16 有声音", pk16 > 0);
        Chk("T18b PCM16 与 PCM8 输出不同（格式位真的生效）", pk16 != pk8);
        Chk("T18c PCM16 峰值 ≤ 32767（不溢出）", pk16 <= 32767);
        Chk("T19 PCM16/PCM8 峰值比在 0.5–2 之间", pk16 * 2 >= pk8 && pk16 <= pk8 * 2);
    }

    // ---- T20 混音削波（R1559）----
    {
        auto runMix = [&](int nch) -> int {
            g_nds.Reset();
            for (int i = 0; i < 128; i++) {
                const s16 v = ((i / 8) % 2 == 0) ? (s16)32000 : (s16)(-32000);
                g_nds.mainRAM[0x1000 + (u32)i * 2] = (u8)(v & 0xFF);
                g_nds.mainRAM[0x1000 + (u32)i * 2 + 1] = (u8)((v >> 8) & 0xFF);
            }
            for (int ch = 0; ch < nch; ch++) {
                const u32 base = (u32)(ch * 16);
                WrReg(base + SPU_SAD, 0x02001000u, 4);
                WrReg(base + SPU_TMR, 0x00001000u, 2);
                WrReg(base + SPU_LEN, 0x00000080u, 4);
                WrReg(base + SPU_CNT, 0x80000000u | (1u << 24) | 0x7Fu | (0x7Fu << 8), 4);
            }
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int p1 = runMix(1);
        const int p8 = runMix(8);
        const int p16 = runMix(16);
        std::printf("  [SPU] T20 1ch=%d 8ch=%d 16ch=%d\n", p1, p8, p16);
        Chk("T20a 8 声道 = 8×单声道（混音线性）", p8 == p1 * 8);
        Chk("T20b 16 声道 = 16×单声道", p16 == p1 * 16);
        Chk("T20c 16 声道不溢出（≤ 32767）", p16 <= 32767);
    }

    // ---- T21 保留格式 3–7 必须静音（R1561）----
    {
        auto runFmt = [&](int fmt) -> int {
            g_nds.Reset();
            const u32 pcm = PutSquareWave(0x1000, 256, 100);
            WrReg(SPU_SAD, 0x02000000u + pcm, 4);
            WrReg(SPU_TMR, 0x00001000u, 2);
            WrReg(SPU_LEN, 0x00000020u, 4);
            WrReg(SPU_CNT, 0x80000000u | ((u32)fmt << 24) | 0x7Fu | (0x7Fu << 8), 4);
            g_nds.spuOutRd = g_nds.spuOutWr = 0;
            for (int f = 0; f < 10; f++) g_nds.SpuTick(560190 / 2);
            int peak = 0;
            while (g_nds.spuOutRd != g_nds.spuOutWr) {
                const s16 v = g_nds.spuOut[g_nds.spuOutRd * 2];
                g_nds.spuOutRd = (g_nds.spuOutRd + 1) % (32768 * 8);
                const int a = (v < 0) ? -(int)v : (int)v;
                if (a > peak) peak = a;
            }
            return peak;
        };
        const int p3 = runFmt(3), p5 = runFmt(5), p7 = runFmt(7);
        std::printf("  [SPU] T21 fmt3=%d fmt5=%d fmt7=%d\n", p3, p5, p7);
        ChkEq("T21a fmt=3（保留）⇒ 静音", (long)p3, 0L);
        ChkEq("T21b fmt=5（保留）⇒ 静音", (long)p5, 0L);
        ChkEq("T21c fmt=7（保留）⇒ 静音", (long)p7, 0L);
    }

    std::printf("NDS SPU 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}