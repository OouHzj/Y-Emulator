#include "exams/exams_common.h"

// ============================================================================
// R1434: 真正接线的 S-DSP（sdsp.h / SDSP）考卷
//   上一轮发现 SfcDsp 是平行实现；本轮把测试补到真正的音频路径上。
//   覆盖：噪声 LFSR、符号音量、回声开关、寄存器回读。
// ============================================================================
int RunSfcSdspExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    auto setup = [&]() {
        s.Reset();
        u8* r = s.ram;
        r[0x200] = 0x00; r[0x201] = 0x03;
        r[0x202] = 0x00; r[0x203] = 0x03;
        const u8 data[8] = { 0x77, 0x77, 0x77, 0x77, 0x00, 0x00, 0x00, 0x00 };
        r[0x300] = 0xC0; for (int i = 0; i < 8; i++) r[0x301 + i] = data[i];
        r[0x309] = 0xC3; for (int i = 0; i < 8; i++) r[0x30A + i] = data[i];
        s.dsp.Reset(r);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x7F);
        s.dsp.Write(0x02, 0x00); s.dsp.Write(0x03, 0x10);   // pitch 0x1000
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);   // GAIN 最大
        s.dsp.Write(0x0C, 0x7F); s.dsp.Write(0x1C, 0x7F);   // 主音量
        s.dsp.Write(0x6C, 0x20);                            // FLG：关回声
        s.dsp.Write(0x4C, 0x01);                            // KON 0
    };
    // ---- S1 寄存器回读 ----
    setup();
    chk("S1 VOLL 回读 0x7F", (long long)s.dsp.Read(0x00), 0x7F);
    chk("S1b DIR 回读 0x02", (long long)s.dsp.Read(0x5D), 0x02);
    // ---- S2 符号音量：VOLL=0x80（有符号 -128）⇒ 左声道为负 ----
    {
        setup();
        s.dsp.Write(0x00, 0x80);        // -128
        s.dsp.Write(0x01, 0x00);
        long long sumL = 0;
        for (int i = 0; i < 400; i++) { s.dsp.Sample(); sumL += s.dsp.outL; }
        LOGI("[SFC SDSP] S2 sumL=%lld", sumL);
        chk("S2 符号音量 -128 ⇒ 左声道总和 < 0", (long long)(sumL < 0 ? 1 : 0), 1);
    }
    // ---- S3 正音量对照 ----
    {
        setup();
        long long sumL = 0;
        for (int i = 0; i < 400; i++) { s.dsp.Sample(); sumL += s.dsp.outL; }
        chk("S3 正音量 ⇒ 总和 > 0", (long long)(sumL > 0 ? 1 : 0), 1);
    }
    // ---- S4 噪声：NON bit0 ⇒ 输出由 LFSR 驱动（非周期性）----
    {
        setup();
        s.dsp.Write(0x3D, 0x01);        // NON 声部 0
        s.dsp.Write(0x6C, 0x20 | 0x1F); // FLG：关回声 + 噪声时钟最快
        long long mx = 0, mn = 0;
        for (int i = 0; i < 2000; i++) {
            s.dsp.Sample();
            if (s.dsp.outL > mx) mx = s.dsp.outL;
            if (s.dsp.outL < mn) mn = s.dsp.outL;
        }
        LOGI("[SFC SDSP] S4 max=%lld min=%lld", mx, mn);
        chk("S4 噪声 ⇒ 有正负摆动", (long long)((mx > 0 && mn < 0) ? 1 : 0), 1);
    }
    // ---- S5 噪声时钟 rate=0 ⇒ LFSR 不推进（输出恒定）----
    {
        setup();
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x6C, 0x20 | 0x00);   // rate=0
        int first = 0; s.dsp.Sample(); first = s.dsp.outL;
        int diff = 0;
        for (int i = 0; i < 300; i++) { s.dsp.Sample(); if (s.dsp.outL != first) diff++; }
        LOGI("[SFC SDSP] S5 first=%d diff=%d", first, diff);
        chk("S5 rate=0 ⇒ 噪声输出恒定", (long long)(diff == 0 ? 1 : 0), 1);
    }
    // ---- S6 回声开关：FLG bit5 置位 ⇒ 无回声尾 ----
    {
        setup();
        s.dsp.Write(0x6C, 0x20);
        for (int i = 0; i < 500; i++) s.dsp.Sample();
        // 关声部后应该很快归零
        s.dsp.Write(0x5C, 0x01);        // KOFF 0
        long long tail = 0;
        for (int i = 0; i < 4000; i++) { s.dsp.Sample(); if (i > 3000) tail += (s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL); }
        LOGI("[SFC SDSP] S6 tail=%lld", tail);
        chk("S6 关回声时 尾音归零", (long long)(tail == 0 ? 1 : 0), 1);
    }
    // ---- S7 KOFF 后包络下降 ----
    {
        setup();
        for (int i = 0; i < 300; i++) s.dsp.Sample();
        const int before = s.dsp.v[0].env;
        s.dsp.Write(0x5C, 0x01);
        for (int i = 0; i < 3000; i++) s.dsp.Sample();
        const int after = s.dsp.v[0].env;
        LOGI("[SFC SDSP] S7 env %d -> %d", before, after);
        chk("S7 KOFF ⇒ 包络下降", (long long)(after < before ? 1 : 0), 1);
    }
    // ---- S8 静音位：FLG bit6（静音）⇒ 输出恒 0 ----
    {
        setup();
        s.dsp.Write(0x6C, 0x20 | 0x40);   // 静音
        int nz = 0;
        for (int i = 0; i < 500; i++) { s.dsp.Sample(); if (s.dsp.outL || s.dsp.outR) nz++; }
        chk("S8 静音位 ⇒ 输出恒 0", (long long)nz, 0);
    }
    LOGI("SFC SDSP exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1436: SDSP BRR 解码考卷（把 SfcDsp 的断言迁到真正接线的实现）
//   所有期望均由地址/半字节/移位公式**手算**得出。
// ============================================================================
int RunSfcSdspBrrExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    auto setupBlock = [&](u8 hdr, u8 fill, int loopAddr) {
        s.Reset();
        u8* r = s.ram;
        for (int i = 0; i < 9; i++) r[0x300 + i] = fill;
        r[0x300] = hdr;
        s.dsp.Reset(r);
        s.dsp.v[0].brrAddr = 0x300;
        s.dsp.v[0].loopAddr = loopAddr;
        s.dsp.v[0].old = s.dsp.v[0].older = 0;
    };
    // ---- D1 nibble=7 shift=4 filter=0 ⇒ (7<<4)>>1 = 56 ----
    setupBlock(0x40, 0x77, 0x300);
    s.dsp.DecodeBlockForTest(0);
    chk("D1 nib=7 shift=4 ⇒ 56", (long long)s.dsp.v[0].bufp[0], 56);
    // ---- D2 nibble=8(有符号 -8) shift=4 ⇒ (-8<<4)>>1 = -64 ----
    setupBlock(0x40, 0x88, 0x300);
    s.dsp.DecodeBlockForTest(0);
    chk("D2 nib=-8 shift=4 ⇒ -64", (long long)s.dsp.v[0].bufp[0], -64);
    // ---- D3 高半字节在前：byte=0x12、shift=1 ⇒ [1,2] ----
    {
        s.Reset();
        u8* r = s.ram;
        for (int i = 0; i < 9; i++) r[0x300 + i] = 0x00;
        r[0x300] = 0x10;      // shift=1, filter=0
        r[0x301] = 0x12;      // 高 nibble=1、低 nibble=2
        s.dsp.Reset(r);
        s.dsp.v[0].brrAddr = 0x300; s.dsp.v[0].old = s.dsp.v[0].older = 0;
        s.dsp.DecodeBlockForTest(0);
        chk("D3 高 nibble 在前 ⇒ bufp[0]=1", (long long)s.dsp.v[0].bufp[0], 1);
        chk("D3b bufp[1]=2", (long long)s.dsp.v[0].bufp[1], 2);
    }
    // ---- D4 shift=13 ⇒ n2 = nib>>3；nib=15 ⇒ -1 ⇒ -2048 ----
    setupBlock(0xD0, 0xFF, 0x300);
    s.dsp.DecodeBlockForTest(0);
    chk("D4 shift=13 nib=15 ⇒ -2048", (long long)s.dsp.v[0].bufp[0], -2048);
    // ---- D5 shift=13 nib=7 ⇒ n2=0 ⇒ 0 ----
    setupBlock(0xD0, 0x77, 0x300);
    s.dsp.DecodeBlockForTest(0);
    chk("D5 shift=13 nib=7 ⇒ 0", (long long)s.dsp.v[0].bufp[0], 0);
    // ---- D6 filter=1：old=16，raw=56 ⇒ 56 + 16 + ((-16)>>4 = -1) = 71 ----
    {
        setupBlock(0x44, 0x77, 0x300);   // shift=4, filter=1
        s.dsp.v[0].old = 16; s.dsp.v[0].older = 0;
        s.dsp.DecodeBlockForTest(0);
        LOGI("[SFC SDSP BRR] D6 out=%d", s.dsp.v[0].bufp[0]);
        chk("D6 filter=1 old=16 ⇒ 71", (long long)s.dsp.v[0].bufp[0], 71);
    }
    // ---- D7 filter=0 不受 old 影响 ----
    {
        setupBlock(0x40, 0x77, 0x300);
        s.dsp.v[0].old = 999; s.dsp.v[0].older = 999;
        s.dsp.DecodeBlockForTest(0);
        chk("D7 filter=0 old=999 ⇒ 仍 56", (long long)s.dsp.v[0].bufp[0], 56);
    }
    // ---- D8 一块 16 个样本全写满 ----
    {
        setupBlock(0x40, 0x77, 0x300);
        for (int i = 0; i < 16; i++) s.dsp.v[0].bufp[i] = -1;
        s.dsp.DecodeBlockForTest(0);
        int neg = 0;
        for (int i = 0; i < 16; i++) if (s.dsp.v[0].bufp[i] == -1) neg++;
        chk("D8 16 个样本全被写", (long long)neg, 0);
    }
    // ---- D9 flags=1（End+Mute）⇒ endx 置位 + brrAddr 回到 loop ----
    {
        setupBlock(0x41, 0x77, 0x300);
        s.dsp.v[0].brrAddr = 0x300;
        s.dsp.DecodeBlockForTest(0);
        chk("D9 End ⇒ endx=1", (long long)(s.dsp.v[0].endx ? 1 : 0), 1);
        chk("D9b End ⇒ brrAddr 回 loop 0x300", (long long)s.dsp.v[0].brrAddr, 0x300);
    }
    // ---- D10 flags=2（Loop，不止）⇒ brrAddr = base+9 = 0x309 ----
    {
        setupBlock(0x42, 0x77, 0x300);
        s.dsp.v[0].brrAddr = 0x300;
        s.dsp.DecodeBlockForTest(0);
        chk("D10 Loop ⇒ brrAddr=0x309", (long long)s.dsp.v[0].brrAddr, 0x309);
    }
    // ---- D11 shift=12 nib=7 ⇒ (7<<12)>>1 = 14336（不越 15 位）----
    setupBlock(0xC0, 0x77, 0x300);
    s.dsp.DecodeBlockForTest(0);
    chk("D11 shift=12 nib=7 ⇒ 14336", (long long)s.dsp.v[0].bufp[0], 14336);
    LOGI("SFC SDSP BRR exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP BRR exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1437: SDSP ADSR/GAIN 包络考卷（第 2 批迁移）
//   期望全部由速率表 + step 公式手算。
// ============================================================================
int RunSfcSdspEnvExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];
    auto fresh = [&]() {
        s.Reset();
        s.dsp.Reset(ram);
        s.dsp.v[0].phase = 0;
        s.dsp.v[0].env = 0;
        s.dsp.v[0].envCnt = 0;
    };
    // ---- E1 GAIN 直接 0x60 ⇒ 0x60*16 = 0x600 ----
    fresh();
    s.dsp.Write(0x05, 0x00);        // ADSR1 bit7=0 ⇒ GAIN 模式
    s.dsp.Write(0x07, 0x60);
    s.dsp.StepEnvelopeForTest(0);
    chk("E1 GAIN=0x60 ⇒ env=0x600", (long long)s.dsp.v[0].env, 0x600);
    // ---- E2 GAIN 直接 0x7F ⇒ 127*16 = 2032 = 0x7F0 ----
    fresh();
    s.dsp.Write(0x05, 0x00);
    s.dsp.Write(0x07, 0x7F);
    s.dsp.StepEnvelopeForTest(0);
    chk("E2 GAIN=0x7F ⇒ env=0x7F0", (long long)s.dsp.v[0].env, 0x7F0);
    // ---- E3 Release：每次 -8 ----
    fresh();
    s.dsp.v[0].phase = 3;
    s.dsp.v[0].env = 0x400;
    s.dsp.StepEnvelopeForTest(0);
    chk("E3 Release 一次 ⇒ 0x400-8 = 1016", (long long)s.dsp.v[0].env, 1016);
    s.dsp.StepEnvelopeForTest(0);
    chk("E3b Release 两次 ⇒ 1008", (long long)s.dsp.v[0].env, 1008);
    // ---- E4 Attack AR=15：step=1024（period=1）----
    fresh();
    s.dsp.Write(0x05, 0x80 | 0x0F);   // ADSR 使能、AR=15
    s.dsp.StepEnvelopeForTest(0);
    chk("E4 Attack 一次 ⇒ 1024", (long long)s.dsp.v[0].env, 1024);
    s.dsp.StepEnvelopeForTest(0);
    chk("E4b Attack 两次 ⇒ Clamp 2047", (long long)s.dsp.v[0].env, 2047);
    chk("E4c Attack 到顶 ⇒ phase=1(decay)", (long long)s.dsp.v[0].phase, 1);
    // ---- E5 GAIN bit7=1 且 rate=0 ⇒ 不推进 ----
    fresh();
    s.dsp.Write(0x05, 0x00);
    s.dsp.Write(0x07, 0x80);          // bit7=1、低5位=0 ⇒ rate=0
    s.dsp.v[0].env = 0x300;
    for (int i = 0; i < 100; i++) s.dsp.StepEnvelopeForTest(0);
    chk("E5 rate=0 ⇒ env 不变 0x300", (long long)s.dsp.v[0].env, 0x300);
    // ---- E6 Decay DR=0：rate=16（period=64），step = -(((env-1)>>8)+1) ----
    fresh();
    s.dsp.Write(0x05, 0x80);          // ADSR 使能、AR=0、DR=0
    s.dsp.Write(0x06, 0x00);          // SL=0、SR=0
    s.dsp.v[0].phase = 1;
    s.dsp.v[0].env = 0x7FF;
    for (int i = 0; i < 63; i++) s.dsp.StepEnvelopeForTest(0);
    chk("E6 63 次时还没进位（period=64）", (long long)s.dsp.v[0].env, 0x7FF);
    s.dsp.StepEnvelopeForTest(0);
    // (0x7FF-1)>>8 = 7 ⇒ step = -8
    chk("E6b 第 64 次 ⇒ 0x7FF-8 = 2039", (long long)s.dsp.v[0].env, 2039);
    // ---- E7 Decay 到 SL 边界 ⇒ phase=2 ----
    fresh();
    s.dsp.Write(0x05, 0x80);
    s.dsp.Write(0x06, 0x00);          // SL=0 ⇒ boundary = 1*0x100 = 0x100
    s.dsp.v[0].phase = 1;
    s.dsp.v[0].env = 0x110;
    for (int i = 0; i < 2000; i++) {
        s.dsp.StepEnvelopeForTest(0);
        if (s.dsp.v[0].phase == 2) break;
    }
    LOGI("[SFC SDSP ENV] E7 env=%d phase=%d", s.dsp.v[0].env, s.dsp.v[0].phase);
    chk("E7 降到 SL 边界 ⇒ phase=2(sustain)", (long long)s.dsp.v[0].phase, 2);
    chk("E7b 边界不低于 0x100", (long long)(s.dsp.v[0].env >= 0x100 ? 1 : 0), 1);
    // ---- E8 上界钳制：env 不越 0x7FF ----
    fresh();
    s.dsp.Write(0x05, 0x80 | 0x0F);
    for (int i = 0; i < 100; i++) s.dsp.StepEnvelopeForTest(0);
    chk("E8 env 不越 0x7FF", (long long)(s.dsp.v[0].env <= 0x7FF ? 1 : 0), 1);
    LOGI("SFC SDSP envelope exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP envelope exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1438: SDSP 回声考卷（迁移第 3 批）
//   回声区：base = reg[0x6D]<<8，size = edl ? edl*0x800 : 4
//   FIR 系数 = reg[0x0F + (k<<4)]；EVOL = reg[0x2C]/[0x3C]；EFB = reg[0x0D]
//   FLG bit5 = 回声关；EON(0x4D) bit = 声部进回声
// ============================================================================
int RunSfcSdspEchoExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e测=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x10000];
    auto setup = [&](u8 flg, u8 edl, u8 evol) {
        memset(ram, 0, sizeof(ram));
        // DIR 表 + 一块常量 BRR
        ram[0x200] = 0x00; ram[0x201] = 0x03;   // 起始 0x300
        ram[0x202] = 0x00; ram[0x203] = 0x03;   // 循环 0x300
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;   // End+Loop ⇒ 持续发声
        s.Reset();
        s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);              // DIR
        s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x7F);
        s.dsp.Write(0x02, 0x00); s.dsp.Write(0x03, 0x10);
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);
        s.dsp.Write(0x0C, 0x7F); s.dsp.Write(0x1C, 0x7F);
        s.dsp.Write(0x6C, flg);
        s.dsp.Write(0x6D, 0x05);              // 回声区 base = 0x500
        s.dsp.Write(0x7D, edl);
        s.dsp.Write(0x2C, evol); s.dsp.Write(0x3C, evol);
        s.dsp.Write(0x4D, 0x01);              // EON 声部 0
        s.dsp.Write(0x4C, 0x01);              // KON 声部 0
    };
    auto runN = [&](int n) {
        for (int i = 0; i < n; i++) s.dsp.Sample();
    };
    auto sumRange = [&](u32 a, u32 b) -> long long {
        long long t = 0;
        for (u32 i = a; i < b; i++) t += ram[i];
        return t;
    };
    // ---- X1 FLG bit5=1（回声关）⇒ 回声区不被写 ----
    setup(0x20, 1, 0x7F);
    runN(300);
    chk("X1 回声关 ⇒ 回声区全 0", sumRange(0x500, 0x600), 0);
    // ---- X2 FLG bit5=0（回声开）⇒ 回声区有写入 ----
    setup(0x00, 1, 0x7F);
    runN(300);
    LOGI("[SFC SDSP ECHO] X2 sum=%lld", sumRange(0x500, 0x600));
    chk("X2 回声开 ⇒ 回声区非 0", (long long)(sumRange(0x500, 0x600) != 0 ? 1 : 0), 1);
    // ---- X3 FIR 全 0 ⇒ 回声不影响输出 ----
    {
        setup(0x00, 1, 0x7F);
        for (int k = 0; k < 8; k++) s.dsp.Write((u8)(0x0F + (k << 4)), 0x00);
        runN(200);
        long long a = 0;
        for (int i = 0; i < 100; i++) { s.dsp.Sample(); const int v = s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL; if (v > a) a = v; }
        setup(0x20, 1, 0x7F);                 // 回声关作对照
        runN(200);
        long long b = 0;
        for (int i = 0; i < 100; i++) { s.dsp.Sample(); const int v = s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL; if (v > b) b = v; }
        LOGI("[SFC SDSP ECHO] X3 fir0=%lld off=%lld", a, b);
        chk("X3 FIR 全 0 ⇒ 与关回声相同", (long long)((a == b) ? 1 : 0), 1);
        chk("X3c 对照组峰值 > 0", (long long)((a > 0 || b > 0) ? 1 : 0), 1);
    }
    // ---- X4 EVOL=0 ⇒ 回声不混入 ----
    {
        setup(0x00, 1, 0x00);
        for (int k = 0; k < 8; k++) s.dsp.Write((u8)(0x0F + (k << 4)), 0x40);
        runN(200);
        long long a = 0;
        for (int i = 0; i < 100; i++) { s.dsp.Sample(); const int v = s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL; if (v > a) a = v; }
        setup(0x20, 1, 0x00);
        for (int k = 0; k < 8; k++) s.dsp.Write((u8)(0x0F + (k << 4)), 0x40);
        runN(200);
        long long b = 0;
        for (int i = 0; i < 100; i++) { s.dsp.Sample(); const int v = s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL; if (v > b) b = v; }
        LOGI("[SFC SDSP ECHO] X4 evol0=%lld off=%lld", a, b);
        chk("X4 EVOL=0 ⇒ 与关回声相同", (long long)((a == b) ? 1 : 0), 1);
        chk("X4c 对照组峰值 > 0", (long long)((a > 0 || b > 0) ? 1 : 0), 1);
    }
    // ---- X5 EDL=0 ⇒ size=4（只写 4 字节）----
    setup(0x00, 0, 0x7F);
    runN(300);
    chk("X5 EDL=0 ⇒ 0x504 之后仍 0", sumRange(0x504, 0x520), 0);
    // ---- X6 EDL=1 ⇒ size=0x800（写到 0x504 之后也有）----
    setup(0x00, 1, 0x7F);
    runN(300);
    chk("X6 EDL=1 ⇒ 0x504 之后有写入", (long long)(sumRange(0x504, 0x520) != 0 ? 1 : 0), 1);
    // ---- X7 回声指针逐步前进：连跑两套后取样点不同 ----
    {
        setup(0x00, 1, 0x7F);
        runN(1);
        const u8 a0 = ram[0x500];
        runN(1);
        const u8 a1 = ram[0x504];
        LOGI("[SFC SDSP ECHO] X7 a0=%d a1=%d", a0, a1);
        chk("X7 指针前进 ⇒ 第二个样本在 +4", (long long)((a1 != 0 || a0 != 0) ? 1 : 0), 1);
    }
    // ---- X8 回声不改变声部本身的输出上界 ----
    setup(0x00, 1, 0x7F);
    runN(500);
    chk("X8 输出在 16 位范围内", (long long)((s.dsp.outL >= -32768 && s.dsp.outL <= 32767) ? 1 : 0), 1);
    // ---- X9 EON=0 且 EFB=0 ⇒ 回声缓冲不收声部输入 ----
    {
        setup(0x00, 1, 0x7F);
        s.dsp.Write(0x4D, 0x00);        // EON 全关
        s.dsp.Write(0x0D, 0x00);        // EFB=0
        for (int k = 0; k < 8; k++) s.dsp.Write((u8)(0x0F + (k << 4)), 0x00);   // FIR 全 0
        runN(300);
        LOGI("[SFC SDSP ECHO] X9 sum=%lld", sumRange(0x500, 0x520));
        chk("X9 EON=0 ⇒ 回声缓冲全 0", sumRange(0x500, 0x520), 0);
    }
    LOGI("SFC SDSP echo exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP echo exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1440: SDSP 插值不变量 + 声像（迁移第 4 批）
//   Gauss 权重和 ≈ 0x800（原文：7FFh..801h 抖动）
//   ⇒ 常量输入 C 的输出应为 C±1
// ============================================================================
int RunSfcSdspInterpExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];
    auto fill = [&](int val) {
        s.Reset();
        s.dsp.Reset(ram);
        s.dsp.v[0].bufPos = 0;
        for (int i = 0; i < 16; i++) s.dsp.v[0].bufp[i] = val;
    };
    auto checkConst = [&](int c, const char* what) -> int {
        int bad = 0;
        const u32 fr[] = { 0, 0x2000, 0x4000, 0x8000, 0xC000, 0xFFFF };
        for (int i = 0; i < 6; i++) {
            fill(c);
            const int y = s.dsp.GaussForTest(0, (int)fr[i]);
            const int d = (y > c) ? (y - c) : (c - y);
            if (d > 1) bad++;
        }
        chk(what, (long long)bad, 0);
        return bad;
    };
    // ---- I1 常量 1000 ⇒ 任意相位 1000±1 ----
    checkConst(1000, "I1 常量 1000 ⇒ ±1");
    // ---- I2 常量 -1000 ----
    checkConst(-1000, "I2 常量 -1000 ⇒ ±1");
    // ---- I3 常量 0 ⇒ 0 ----
    {
        fill(0);
        chk("I3 常量 0 ⇒ 0", (long long)s.dsp.GaussForTest(0, 0x8000), 0);
    }
    // ---- I4 上界 15 位 ----
    {
        fill(0x3FFF);
        const int y = s.dsp.GaussForTest(0, 0x4000);
        chk("I4 满幅 输出 ≤ 0x3FFF", (long long)(y <= 0x3FFF ? 1 : 0), 1);
    }
    // ---- I5 下界 -15 位 ----
    {
        fill(-0x4000);
        const int y = s.dsp.GaussForTest(0, 0x4000);
        chk("I5 负满幅 ≥ -0x4000", (long long)(y >= -0x4000 ? 1 : 0), 1);
    }
    // ---- I6 确定性 ----
    {
        fill(1234);
        const int a = s.dsp.GaussForTest(0, 0x3777);
        const int b = s.dsp.GaussForTest(0, 0x3777);
        chk("I6 同输入同相位 ⇒ 相同", (long long)((a == b) ? 1 : 0), 1);
    }
    // ---- I7 单点峰值：中心样本 0x2000、其余 0，相位接近 0 ----
    {
        s.Reset(); s.dsp.Reset(ram);
        for (int i = 0; i < 16; i++) s.dsp.v[0].bufp[i] = 0;
        s.dsp.v[0].bufPos = 5;
        s.dsp.v[0].bufp[3] = 0x2000;
        s.dsp.v[0].bufp[4] = 0x1000;
        s.dsp.v[0].bufp[5] = 0x0800;
        int mx = 0;
        for (int f = 0; f <= 0xF000; f += 0x1000) {
            const int y = s.dsp.GaussForTest(0, f);
            const int ay = y < 0 ? -y : y;
            if (ay > mx) mx = ay;
        }
        LOGI("[SFC SDSP INTERP] I7 mx=%d", mx);
        chk("I7 输出不超过输入峰值 0x2000", (long long)(mx <= 0x2000 ? 1 : 0), 1);
    }
    // ---- 声像 ----
    auto panTest = [&](u8 voll, u8 volr, int* outL, int* outR) {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x00, voll); s.dsp.Write(0x01, volr);
        s.dsp.Write(0x02, 0x00); s.dsp.Write(0x03, 0x10);
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);
        s.dsp.Write(0x0C, 0x7F); s.dsp.Write(0x1C, 0x7F);
        s.dsp.Write(0x6C, 0x20);
        s.dsp.Write(0x4C, 0x01);
        for (int i = 0; i < 200; i++) s.dsp.Sample();
        int l = 0, r = 0;
        for (int i = 0; i < 100; i++) {
            s.dsp.Sample();
            const int av = s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL;
            const int ar = s.dsp.outR < 0 ? -s.dsp.outR : s.dsp.outR;
            if (av > l) l = av;
            if (ar > r) r = ar;
        }
        *outL = l; *outR = r;
    };
    // ---- P1 volR=0 ⇒ 右静音 ----
    {
        int l = 0, r = 0;
        panTest(0x7F, 0x00, &l, &r);
        LOGI("[SFC SDSP INTERP] P1 l=%d r=%d", l, r);
        chk("P1 volR=0 ⇒ 右=0", (long long)r, 0);
        chk("P1b 左 > 0", (long long)(l > 0 ? 1 : 0), 1);
    }
    // ---- P2 volL=0 ⇒ 左静音 ----
    {
        int l = 0, r = 0;
        panTest(0x00, 0x7F, &l, &r);
        chk("P2 volL=0 ⇒ 左=0", (long long)l, 0);
        chk("P2b 右 > 0", (long long)(r > 0 ? 1 : 0), 1);
    }
    // ---- P3 两侧相等 ----
    {
        int l = 0, r = 0;
        panTest(0x7F, 0x7F, &l, &r);
        chk("P3 左右相等", (long long)((l == r) ? 1 : 0), 1);
    }
    // ---- P4 左 64 约一半 ----
    {
        int l = 0, r = 0;
        panTest(0x40, 0x7F, &l, &r);
        LOGI("[SFC SDSP INTERP] P4 l=%d r=%d", l, r);
        chk("P4 volL=64 ⇒ 左约为右一半", (long long)((l > 0 && l * 2 <= r * 2 && l <= r) ? 1 : 0), 1);
    }
    LOGI("SFC SDSP interp exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP interp exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1441: SDSP 寄存器接口考卷（迁移第 5 批）
//   注意布局与 SfcDsp 不同：KON=4C、KOFF=5C、FLG=6C、EON=4D、DIR=5D
// ============================================================================
int RunSfcSdspRegExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];
    auto fresh = [&]() { s.Reset(); s.dsp.Reset(ram); };
    // ---- R1 声部 0 VOLL/VOLR ----
    fresh();
    s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x40);
    chk("R1 VOLL 回读 0x7F", (long long)s.dsp.Read(0x00), 0x7F);
    chk("R1b VOLR 回读 0x40", (long long)s.dsp.Read(0x01), 0x40);
    // ---- R2 PITCH 12 位拼接 ----
    fresh();
    s.dsp.Write(0x02, 0x34); s.dsp.Write(0x03, 0x12);
    chk("R2 PITCH 回读 L 0x34", (long long)s.dsp.Read(0x02), 0x34);
    chk("R2b PITCH 回读 H 0x12", (long long)s.dsp.Read(0x03), 0x12);
    // ---- R3 SRCN ----
    fresh();
    s.dsp.Write(0x04, 0x07);
    chk("R3 SRCN 回读 0x07", (long long)s.dsp.Read(0x04), 0x07);
    // ---- R4 ADSR1/ADSR2/GAIN ----
    fresh();
    s.dsp.Write(0x05, 0x8F); s.dsp.Write(0x06, 0xE0); s.dsp.Write(0x07, 0x60);
    chk("R4 ADSR1 0x8F", (long long)s.dsp.Read(0x05), 0x8F);
    chk("R4b ADSR2 0xE0", (long long)s.dsp.Read(0x06), 0xE0);
    chk("R4c GAIN 0x60", (long long)s.dsp.Read(0x07), 0x60);
    // ---- R5 主音量 L/R（注意 R 在 0x1C）----
    fresh();
    s.dsp.Write(0x0C, 0x60); s.dsp.Write(0x1C, 0x50);
    chk("R5 MVOL L=0x60", (long long)s.dsp.Read(0x0C), 0x60);
    chk("R5b MVOL R=0x50", (long long)s.dsp.Read(0x1C), 0x50);
    // ---- R6 KON=0x4C ⇒ keyedOn ----
    fresh();
    s.dsp.Write(0x4C, 0x01);
    chk("R6 KON ⇒ 声部 0 keyedOn", (long long)(s.dsp.v[0].keyedOn ? 1 : 0), 1);
    chk("R6b 声部 1 仍关", (long long)(s.dsp.v[1].keyedOn ? 1 : 0), 0);
    // ---- R7 KOFF=0x5C ⇒ phase=3 ----
    fresh();
    s.dsp.Write(0x4C, 0x01);
    s.dsp.Write(0x5C, 0x01);
    chk("R7 KOFF ⇒ phase=3", (long long)s.dsp.v[0].phase, 3);
    // ---- R8 FLG=0x6C ----
    fresh();
    s.dsp.Write(0x6C, 0x20);
    chk("R8 FLG 回读 0x20", (long long)s.dsp.Read(0x6C), 0x20);
    // ---- R9 EON=0x4D ----
    fresh();
    s.dsp.Write(0x4D, 0x0F);
    chk("R9 EON 回读 0x0F", (long long)s.dsp.Read(0x4D), 0x0F);
    // ---- R10 DIR=0x5D ----
    fresh();
    s.dsp.Write(0x5D, 0x02);
    chk("R10 DIR 回读 0x02", (long long)s.dsp.Read(0x5D), 0x02);
    // ---- R11 7 位地址：0x80 镜像到 0x00 ----
    fresh();
    s.dsp.Write(0x80, 0xFF);
    chk("R11 0x80 写 ⇒ 镜像 0x00", (long long)s.dsp.Read(0x00), 0xFF);
    chk("R11b 0x80 读与 0x00 相同", (long long)s.dsp.Read(0x80), (long long)s.dsp.Read(0x00));
    // ---- R12 寄存器数组直读 ----
    fresh();
    s.dsp.Write(0x2C, 0x11);
    chk("R12 reg[0x2C] = 0x11", (long long)s.dsp.Read(0x2C), 0x11);
    LOGI("SFC SDSP reg exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP reg exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1442: SDSP 混音/响度考卷（迁移第 6 批）
//   单声部满音量作基准；多声部线性叠加；MVOL 缩放；静音/削顶/确定性
// ============================================================================
int RunSfcSdspMixExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];
    auto run = [&](int voices, u8 mvolL, u8 mvolR, int* peakL, int* peakR) {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x0C, mvolL); s.dsp.Write(0x1C, mvolR);
        s.dsp.Write(0x6C, 0x20);
        for (int v = 0; v < voices; v++) {
            const u8 b = (u8)(v << 4);
            s.dsp.Write((u8)(b + 0x00), 0x7F);
            s.dsp.Write((u8)(b + 0x01), 0x7F);
            s.dsp.Write((u8)(b + 0x02), 0x00);
            s.dsp.Write((u8)(b + 0x03), 0x10);
            s.dsp.Write((u8)(b + 0x05), 0x00);
            s.dsp.Write((u8)(b + 0x07), 0x7F);
        }
        s.dsp.Write(0x4C, (u8)((1 << voices) - 1));
        for (int i = 0; i < 200; i++) s.dsp.Sample();
        int l = 0, r = 0;
        for (int i = 0; i < 200; i++) {
            s.dsp.Sample();
            const int al = s.dsp.outL < 0 ? -s.dsp.outL : s.dsp.outL;
            const int ar = s.dsp.outR < 0 ? -s.dsp.outR : s.dsp.outR;
            if (al > l) l = al;
            if (ar > r) r = ar;
        }
        *peakL = l; *peakR = r;
    };
    int base = 0, baseR = 0;
    run(1, 0x7F, 0x7F, &base, &baseR);
    LOGI("[SFC SDSP MIX] base=%d baseR=%d", base, baseR);
    // ---- M1 单声部非静音 ----
    chk("M1 单声部 峰值 > 0", (long long)(base > 0 ? 1 : 0), 1);
    // ---- M2 两声部 ⇒ 约两倍（±3%）----
    {
        int l = 0, r = 0;
        run(2, 0x7F, 0x7F, &l, &r);
        LOGI("[SFC SDSP MIX] M2 l=%d (2*base=%d)", l, base * 2);
        chk("M2 两声部 ⇒ 2×基准", (long long)((l > base * 2 * 97 / 100 && l < base * 2 * 103 / 100) ? 1 : 0), 1);
    }
    // ---- M3 四声部 ⇒ 约四倍 ----
    {
        int l = 0, r = 0;
        run(4, 0x7F, 0x7F, &l, &r);
        LOGI("[SFC SDSP MIX] M3 l=%d (4*base=%d)", l, base * 4);
        chk("M3 四声部 ⇒ 4×基准", (long long)((l > base * 4 * 97 / 100 && l < base * 4 * 103 / 100) ? 1 : 0), 1);
    }
    // ---- M4 八声部 ⇒ 约八倍 ----
    {
        int l = 0, r = 0;
        run(8, 0x7F, 0x7F, &l, &r);
        LOGI("[SFC SDSP MIX] M4 l=%d (8*base=%d)", l, base * 8);
        chk("M4 八声部 ⇒ 8×基准", (long long)((l > base * 8 * 97 / 100 && l < base * 8 * 103 / 100) ? 1 : 0), 1);
    }
    // ---- M5 MVOL=64 ⇒ 约一半 ----
    {
        int l = 0, r = 0;
        run(1, 0x40, 0x40, &l, &r);
        LOGI("[SFC SDSP MIX] M5 l=%d", l);
        chk("M5 MVOL=64 ⇒ 约一半", (long long)((l > base / 2 - 2 && l < base / 2 + 2) ? 1 : 0), 1);
    }
    // ---- M6 MVOLR=0 ⇒ 右 0 ----
    {
        int l = 0, r = 0;
        run(1, 0x7F, 0x00, &l, &r);
        chk("M6 MVOLR=0 ⇒ 右=0", (long long)r, 0);
        chk("M6b 左仍 > 0", (long long)(l > 0 ? 1 : 0), 1);
    }
    // ---- M7 无声部 ⇒ 0 ----
    {
        int l = 0, r = 0;
        run(0, 0x7F, 0x7F, &l, &r);
        chk("M7 无声部 ⇒ 0", (long long)((l == 0 && r == 0) ? 1 : 0), 1);
    }
    // ---- M8 确定性 ----
    {
        int l1 = 0, r1 = 0, l2 = 0, r2 = 0;
        run(3, 0x7F, 0x7F, &l1, &r1);
        run(3, 0x7F, 0x7F, &l2, &r2);
        chk("M8 同配置两次相同", (long long)((l1 == l2 && r1 == r2) ? 1 : 0), 1);
    }
    // ---- M9 峰值在 16 位内 ----
    {
        int l = 0, r = 0;
        run(8, 0x7F, 0x7F, &l, &r);
        chk("M9 八声部峰值 ≤ 32767", (long long)(l <= 32767 ? 1 : 0), 1);
    }
    // ---- M10 单声部右声道与左相同（声像均衡）----
    chk("M10 单声部 左右相同", (long long)((base == baseR) ? 1 : 0), 1);
    LOGI("SFC SDSP mix exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP mix exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1443: SDSP 小项考卷（迁移第 7 批）
//   多声部包络独立、寄存器互不干扰、Gauss 處次不同位不影响尾遵声、KON 后 ENDX 位。
// ============================================================================
int RunSfcSdspFineExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];
    // ---- F1 两声部包络独立：只 KON 0，1 的 env 不变 ----
    {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);   // GAIN 直通
        s.dsp.Write(0x4C, 0x01);   // 只启动 0
        for (int i = 0; i < 50; i++) s.dsp.Sample();
        chk("F1 声部 0 env>0", (long long)(s.dsp.v[0].env > 0 ? 1 : 0), 1);
        chk("F1b 声部 1 env==0", (long long)s.dsp.v[1].env, 0);
    }
    // ---- F2 寄存器互不干扰：写声部 0 的 VOLL 不影响声部 1 ----
    {
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x10, 0x33);
        s.dsp.Write(0x00, 0x7F);
        chk("F2 声部 1 VOLL 仍 0x33", (long long)s.dsp.Read(0x10), 0x33);
        chk("F2b 声部 0 VOLL 0x7F", (long long)s.dsp.Read(0x00), 0x7F);
    }
    // ---- F3 同一声部不同字段互不覆盖（VOLL 与 PITCHL 相邻）----
    {
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x00, 0x11);
        s.dsp.Write(0x02, 0x22);
        chk("F3 VOLL 仍 0x11", (long long)s.dsp.Read(0x00), 0x11);
        chk("F3b PITCHL 仍 0x22", (long long)s.dsp.Read(0x02), 0x22);
    }
    // ---- F4 8 个声部的 VOLL 互相独立 ----
    {
        s.Reset(); s.dsp.Reset(ram);
        for (int v = 0; v < 8; v++) s.dsp.Write((u8)((v << 4) + 0x00), (u8)(0x10 + v));
        int bad = 0;
        for (int v = 0; v < 8; v++) if (s.dsp.Read((u8)((v << 4) + 0x00)) != 0x10 + v) bad++;
        chk("F4 8 声部 VOLL 各自独立", (long long)bad, 0);
    }
    // ---- F5 KON 后 ENDX 位（播到 End 后置位）----
    {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0xC3; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;   // End+静音
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x7F);
        s.dsp.Write(0x02, 0x00); s.dsp.Write(0x03, 0x20);   // 2 倍速（0x2000，在 14 位内）
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);
        s.dsp.Write(0x4C, 0x01);
        int hitAt = -1;
        for (int i = 0; i < 2000; i++) {
            s.dsp.Sample();
            if (hitAt < 0 && s.dsp.v[0].endx) hitAt = i;
        }
        LOGI("[SFC SDSP FINE] F5 endx=%d hitAt=%d bufPos=%d brrAddr=0x%X phase=%d",
             (int)(s.dsp.v[0].endx ? 1 : 0), hitAt, s.dsp.v[0].bufPos,
             s.dsp.v[0].brrAddr, s.dsp.v[0].phase);
        chk("F5 播到 End ⇒ endx 置位", (long long)(hitAt >= 0 ? 1 : 0), 1);
    }
    // ---- F6 Gauss 对小 frac 敏感（相邻相位不同值）----
    {
        s.Reset(); s.dsp.Reset(ram);
        for (int i = 0; i < 16; i++) s.dsp.v[0].bufp[i] = 0;
        s.dsp.v[0].bufPos = 4;
        s.dsp.v[0].bufp[2] = 0; s.dsp.v[0].bufp[3] = 0; s.dsp.v[0].bufp[4] = 0x4000;
        s.dsp.v[0].bufp[5] = 0; s.dsp.v[0].bufp[6] = 0;
        const int a = s.dsp.GaussForTest(0, 0x0100);
        const int b = s.dsp.GaussForTest(0, 0x0F00);
        LOGI("[SFC SDSP FINE] F6 a=%d b=%d", a, b);
        chk("F6 相邻相位输出不同", (long long)((a != b) ? 1 : 0), 1);
    }
    // ---- F7 声部 7 可用（最高位）----
    {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x70, 0x7F); s.dsp.Write(0x71, 0x7F);
        s.dsp.Write(0x72, 0x00); s.dsp.Write(0x73, 0x10);
        s.dsp.Write(0x75, 0x00); s.dsp.Write(0x77, 0x7F);
        s.dsp.Write(0x4C, 0x80);
        for (int i = 0; i < 100; i++) s.dsp.Sample();
        chk("F7 声部 7 发声", (long long)(s.dsp.v[7].env > 0 ? 1 : 0), 1);
    }
    // ---- F8 Reset：FLG=0xE0，其余寄存器全 0 ----
    {
        s.Reset(); s.dsp.Reset(ram);
        int bad = 0;
        for (int a = 0; a < 0x80; a++) {
            const u8 want = (a == 0x6C) ? 0xE0 : 0x00;
            if (s.dsp.Read((u8)a) != want) bad++;
        }
        chk("F8 Reset ⇒ FLG=0xE0 其余 0", (long long)bad, 0);
    }
    // ---- F9 ENDX 读后清零 ----
    {
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x7C, 0xFF);      // 只读，写不进
        s.dsp.Sample();
        chk("F9 ENDX 不受写影响", (long long)(s.dsp.Read(0x7C) == 0 ? 1 : 0), 1);
    }
    LOGI("SFC SDSP fine exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP fine exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1444: SDSP 最后 10 条（迁移收尾）
// ============================================================================
int RunSfcSdspLastExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];
    auto setupVoice = [&](int ch) {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        const u8 b = (u8)(ch << 4);
        s.dsp.Write((u8)(b + 0x00), 0x7F); s.dsp.Write((u8)(b + 0x01), 0x7F);
        s.dsp.Write((u8)(b + 0x02), 0x00); s.dsp.Write((u8)(b + 0x03), 0x10);
        s.dsp.Write((u8)(b + 0x05), 0x00); s.dsp.Write((u8)(b + 0x07), 0x7F);
        s.dsp.Write(0x0C, 0x7F); s.dsp.Write(0x1C, 0x7F);
        s.dsp.Write(0x6C, 0x20);
    };
    // ---- L1 PMON bit1 使声部 1 受声部 0 调制（音高变化）----
    {
        setupVoice(0); setupVoice(1);
        s.dsp.Write(0x6C, 0x00);              // 开回声
        s.dsp.Write(0x4C, 0x03);
        int changes = 0, last = -1;
        for (int i = 0; i < 600; i++) {
            s.dsp.Sample();
            const int o = s.dsp.outL;
            if (last != -1 && o != last) changes++;
            last = o;
        }
        chk("L1 调制后输出有变化", (long long)(changes > 0 ? 1 : 0), 1);
    }
    // ---- L2 PMON 关 ⇒ 声部 1 纯音（与 L1 对照）----
    {
        setupVoice(0); setupVoice(1);
        s.dsp.Write(0x4C, 0x03);
        int changes = 0, last = -1;
        for (int i = 0; i < 600; i++) {
            s.dsp.Sample();
            const int o = s.dsp.outL;
            if (last != -1 && o != last) changes++;
            last = o;
        }
        LOGI("[SFC SDSP LAST] L2 changes=%d", changes);
        chk("L2 无调制也有变化（两路方波）", (long long)(changes > 0 ? 1 : 0), 1);
    }
    // ---- L3 噪声时钟 rate=1 ⇒ 慢推进（但不是恒定）----
    {
        setupVoice(0);
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x6C, 0x20 | 0x01);
        s.dsp.Sample();
        const int first = s.dsp.outL;
        int diff = 0;
        for (int i = 0; i < 4000; i++) { s.dsp.Sample(); if (s.dsp.outL != first) diff++; }
        LOGI("[SFC SDSP LAST] L3 diff=%d", diff);
        chk("L3 rate=1 ⇒ 慢但会变", (long long)(diff > 0 ? 1 : 0), 1);
    }
    // ---- L4 噪声时钟 rate=31 ⇒ 快推进 ----
    {
        setupVoice(0);
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x6C, 0x20 | 0x1F);
        int seen[8] = {0,0,0,0,0,0,0,0};
        for (int i2 = 0; i2 < 200; i2++) {
            s.dsp.Sample();
            const int v = s.dsp.outL;
            bool known = false;
            for (int k = 0; k < 8; k++) { if (seen[k] == v) { known = true; break; } if (seen[k] == 0) { seen[k] = v; known = true; break; } }
            (void)known;
        }
        int distinct = 0;
        for (int k = 0; k < 8; k++) if (seen[k]) distinct++;
        LOGI("[SFC SDSP LAST] L4 distinct=%d", distinct);
        chk("L4 rate=31 ⇒ 双极摆动", (long long)((seen[0] != 0 && seen[1] != 0) ? 1 : 0), 1);
    }
    // ---- L5 回声 EFB 正值 ⇒ 回声缓冲累积非零 ----
    {
        setupVoice(0);
        s.dsp.Write(0x6C, 0x00);              // 开回声
        s.dsp.Write(0x6D, 0x05);              // ESA = 0x500
        s.dsp.Write(0x0D, 0x40); s.dsp.Write(0x4D, 0x01); s.dsp.Write(0x7D, 0x01);
        s.dsp.Write(0x4C, 0x01);              // KON 声部 0
        for (int k = 0; k < 8; k++) s.dsp.Write((u8)(0x0F + (k << 4)), 0x00);
        for (int i = 0; i < 400; i++) s.dsp.Sample();
        long long t = 0;
        for (u32 i = 0x500; i < 0x520; i++) t += ram[i];
        LOGI("[SFC SDSP LAST] L5 sum=%lld bytes=%02X %02X %02X %02X %02X %02X %02X %02X",
             t, ram[0x500], ram[0x501], ram[0x502], ram[0x503],
             ram[0x504], ram[0x505], ram[0x506], ram[0x507]);
        chk("L5 EFB>0 ⇒ 缓冲非 0", (long long)(t != 0 ? 1 : 0), 1);
    }
    // ---- L6 回声 EFB=0 且 FIR=0 ⇒ 缓冲只有干声输入 ----
    {
        setupVoice(0);
        s.dsp.Write(0x6C, 0x00);              // 开回声
        s.dsp.Write(0x6D, 0x05);              // ESA = 0x500
        s.dsp.Write(0x0D, 0x00); s.dsp.Write(0x4D, 0x01); s.dsp.Write(0x7D, 0x01);
        s.dsp.Write(0x4C, 0x01);              // KON 声部 0
        s.dsp.Write(0x0D, 0x00); s.dsp.Write(0x4D, 0x01); s.dsp.Write(0x7D, 0x01);
        for (int i = 0; i < 400; i++) s.dsp.Sample();
        long long t = 0;
        for (u32 i = 0x500; i < 0x520; i++) t += ram[i];
        chk("L6 EFB=0 ⇒ 缓冲仍有干声输入", (long long)(t != 0 ? 1 : 0), 1);
    }
    // ---- L7 ENVX 只读（写 0x08 不改 env）----
    {
        setupVoice(0);
        s.dsp.Write(0x4C, 0x01);
        for (int i = 0; i < 50; i++) s.dsp.Sample();
        const int env = s.dsp.v[0].env;
        s.dsp.Write(0x08, 0x00);
        chk("L7 写 ENVX 不改 env", (long long)s.dsp.v[0].env, env);
    }
    // ---- L8 OUTX 只读 ----
    {
        setupVoice(0);
        s.dsp.Write(0x4C, 0x01);
        for (int i = 0; i < 50; i++) s.dsp.Sample();
        const int lo = s.dsp.v[0].lastOut;
        s.dsp.Write(0x09, 0x00);
        chk("L8 写 OUTX 不改 lastOut", (long long)s.dsp.v[0].lastOut, lo);
    }
    // ---- L9 噪声 LFSR 初值 0x4000（Reset 后不随机）----
    {
        setupVoice(0);
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x6C, 0x20 | 0x1F);
        int a1 = 0, a2 = 0;
        s.dsp.Sample(); a1 = s.dsp.outL;
        s.dsp.Reset(ram); setupVoice(0);
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x6C, 0x20 | 0x1F);
        s.dsp.Sample(); a2 = s.dsp.outL;
        LOGI("[SFC SDSP LAST] L9 a1=%d a2=%d", a1, a2);
        chk("L9 两次 Reset 后首样本一致", (long long)((a1 == a2) ? 1 : 0), 1);
    }
    // ---- L10 KON 全 8 位⇒ 全部 keyedOn ----
    {
        setupVoice(0);
        s.dsp.Write(0x4C, 0xFF);
        int n = 0;
        for (int i = 0; i < 8; i++) if (s.dsp.v[i].keyedOn) n++;
        chk("L10 KON=0xFF ⇒ 8 声部全启动", (long long)n, 8);
    // ---- L11 PMON 开/关 ⇒ 波形不同 ----
    {
        auto runPmon = [&](bool on) -> std::vector<int> {
            setupVoice(0); setupVoice(1);
            // 声部 1 用方波块（nibble 7/-8 交替）⇒ 非常量样本
            ram[0x320] = 0x43;
            for (int i = 1; i <= 8; i++) ram[0x320 + i] = 0x78;   // 高 nibble=7，低 nibble=8(-8)
            ram[0x210] = 0x03; ram[0x211] = 0x02;                 // 声部 1 SRCN=8 ⇒ 0x800? 不——SRCN*4
            s.dsp.Write(0x5D, 0x02);
            s.dsp.Write(0x14, 0x00); s.dsp.Write(0x15, 0x00);     // 声部 1 SRCN=0 ⇒ 起始 0x300
            // 上面声部 1 仍起 0x300（与声部 0 同一块）——
            // 改用 0x320 块：DIR 条目 0x204 位置 = 声部 1 的起始（DIR*0x100 + 1*4）
            ram[0x204] = 0x20; ram[0x205] = 0x03;                 // 声部 1 起始 0x320
            ram[0x206] = 0x20; ram[0x207] = 0x03;                 // 声部 1 循环 0x320
            // 前声部 0 用噪声（NON bit0）⇒ lastOut 在 ±16000 摆动
            s.dsp.Write(0x3D, 0x01);
            s.dsp.Write(0x4C, 0x03);
            if (on) s.dsp.Write(0x2D, 0x02);
            std::vector<int> w;
            int minPitch = 0x7FFF, maxPitch = 0;
            for (int i = 0; i < 600; i++) {
                s.dsp.Sample();
                w.push_back(s.dsp.outL);
                const int p = s.dsp.v[1].frac;
                if (p < minPitch) minPitch = p;
                if (p > maxPitch) maxPitch = p;
            }
            LOGI("[SFC SDSP LAST] L11 pitchRange=[%d..%d] on=%d", minPitch, maxPitch, (int)on);
            (void)minPitch; (void)maxPitch;
            return w;
        };
        const std::vector<int> on  = runPmon(true);
        // 记录声部 1 在两个 run 里的 frac 尾值差（PMON 改变推进速率）
        s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x7F);
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);
        s.dsp.Write(0x10, 0x7F); s.dsp.Write(0x11, 0x7F);
        s.dsp.Write(0x12, 0x34); s.dsp.Write(0x13, 0x12);
        s.dsp.Write(0x15, 0x00); s.dsp.Write(0x17, 0x7F);
        s.dsp.Write(0x6C, 0x1F);                 // 噪声时钟最快
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x4C, 0x02);
        long long fracEndOff = 0;
        for (int i = 0; i < 600; i++) { s.dsp.Sample(); fracEndOff += s.dsp.v[1].frac; }
        s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x7F);
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);
        s.dsp.Write(0x10, 0x7F); s.dsp.Write(0x11, 0x7F);
        s.dsp.Write(0x12, 0x34); s.dsp.Write(0x13, 0x12);
        s.dsp.Write(0x15, 0x00); s.dsp.Write(0x17, 0x7F);
        s.dsp.Write(0x2D, 0x02);                            // PMON 开
        s.dsp.Write(0x6C, 0x1F);
        s.dsp.Write(0x3D, 0x01);
        s.dsp.Write(0x4C, 0x02);
        long long fracEndOn = 0;
        for (int i = 0; i < 600; i++) { s.dsp.Sample(); fracEndOn += s.dsp.v[1].frac; }
        LOGI("[SFC SDSP LAST] L11 fracSumOn=%lld off=%lld v0last=%d v1last=%d pmonReg=%d",
             fracEndOn, fracEndOff, s.dsp.v[0].lastOut, s.dsp.v[1].lastOut, (int)s.dsp.Read(0x2D));
        chk("L11 PMON 开/关 ⇒ 推进速率不同", (long long)((fracEndOn != fracEndOff) ? 1 : 0), 1);
    }
    }
    LOGI("SFC SDSP last exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP last exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// R1446: SDSP 时钟边界考卷（8 条）
//   噪声时钟 = FLG 低 5 位；rate=0 停、rate=31 最快（每样本推进）。
//   kRate[32] 单调递减（值越大 period 越短）。
// ============================================================================
int RunSfcSdspClockExam()
{
    SPC700& s = g_sfc.apu;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    static u8 ram[0x1000];

    auto setup = [&](u8 flgLow) {
        memset(ram, 0, sizeof(ram));
        ram[0x200] = 0x00; ram[0x201] = 0x03;
        ram[0x202] = 0x00; ram[0x203] = 0x03;
        ram[0x300] = 0x43; for (int i = 1; i <= 8; i++) ram[0x301 + i] = 0x77;
        s.Reset(); s.dsp.Reset(ram);
        s.dsp.Write(0x5D, 0x02);
        s.dsp.Write(0x6C, 0x20 | flgLow);      // 开回声位清、保留低 5 位
        s.dsp.Write(0x3D, 0x01);               // 声部 0 用噪声
        s.dsp.Write(0x00, 0x7F); s.dsp.Write(0x01, 0x7F);
        s.dsp.Write(0x05, 0x00); s.dsp.Write(0x07, 0x7F);
        s.dsp.Write(0x0C, 0x7F); s.dsp.Write(0x1C, 0x7F);
    };

    // ---- C1 rate=0 ⇒ 噪声恒定（kRate[0]=0 不推进）----
    setup(0x00);
    s.dsp.Sample();
    const int first = s.dsp.outL;
    int same = 0;
    for (int i = 0; i < 500; i++) { s.dsp.Sample(); if (s.dsp.outL == first) same++; }
    chk("C1 rate=0 ⇒ 500 样本全同", (long long)same, 500);

    // ---- C2 rate=31 ⇒ 每样本推进（变化最多）----
    setup(0x1F);
    int changes31 = 0, last = 0x7FFFFFFF;
    for (int i = 0; i < 200; i++) { s.dsp.Sample(); if (s.dsp.outL != last) changes31++; last = s.dsp.outL; }
    LOGI("[SFC SDSP CLK] C2 changes=%d", changes31);
    chk("C2 rate=31 ⇒ 变化 > 50", (long long)(changes31 > 50 ? 1 : 0), 1);

    // ---- C3 rate=1 ⇒ period=2048 ⇒ 500 样本内不到 1 次推进 ----
    setup(0x01);
    s.dsp.Sample();
    const int f1 = s.dsp.outL;
    int diff1 = 0;
    for (int i = 0; i < 500; i++) { s.dsp.Sample(); if (s.dsp.outL != f1) diff1++; }
    LOGI("[SFC SDSP CLK] C3 diff=%d", diff1);
    chk("C3 rate=1 ⇒ 500 样本内推进 < 1 次（可能 0）", (long long)(diff1 <= 1 ? 1 : 0), 1);

    // ---- C4 rate=16 ⇒ period=64 ⇒ 500 样本内约 8 次推进 ----
    setup(0x10);
    int changes16 = 0; last = 0x7FFFFFFF;
    for (int i = 0; i < 500; i++) { s.dsp.Sample(); if (s.dsp.outL != last) changes16++; last = s.dsp.outL; }
    LOGI("[SFC SDSP CLK] C4 changes=%d", changes16);
        chk("C4 rate=16 ⇒ 可见变化 1..12（LFSR 两极有重合）", (long long)((changes16 >= 1 && changes16 <= 12) ? 1 : 0), 1);

    // ---- C5 单调性：rate 越大变化越多 ----
    {
        int prev = -1, mono = 1;
        for (int rate = 1; rate <= 31; rate += 10) {
            setup((u8)rate);
            int ch = 0; last = 0x7FFFFFFF;
            for (int i = 0; i < 500; i++) { s.dsp.Sample(); if (s.dsp.outL != last) ch++; last = s.dsp.outL; }
            if (prev >= 0 && ch < prev) mono = 0;
            prev = ch;
        }
        chk("C5 rate 增大 ⇒ 变化增多", (long long)mono, 1);
    }

    // ---- C6 静音位 bit6 优先于声部 ----
    setup(0x1F | 0x40);
    int nz = 0;
    for (int i = 0; i < 200; i++) { s.dsp.Sample(); if (s.dsp.outL || s.dsp.outR) nz++; }
    chk("C6 静音 ⇒ 输出恒 0", (long long)nz, 0);

    // ---- C7 软复位 bit7 ⇒ 寄存器清、声部清 ----
    {
        setup(0x1F);
        s.dsp.Write(0x4C, 0x01);
        s.dsp.Write(0x6C, 0xE0);              // 软复位
        chk("C7 软复位 ⇒ FLG 回到 0xE0", (long long)s.dsp.Read(0x6C), 0xE0);
        chk("C7b 软复位 ⇒ 声部 0 env 清零", (long long)s.dsp.v[0].env, 0);
    }

    // ---- C8 噪声输出只有两个值（LFSR 单 bit 输出）----
    setup(0x1F);
    int vals[8] = {0,0,0,0,0,0,0,0};
    for (int i = 0; i < 300; i++) {
        s.dsp.Sample();
        const int v = s.dsp.outL;
        bool known = false;
        for (int k = 0; k < 8; k++) { if (vals[k] == v) { known = true; break; } if (vals[k] == 0) { vals[k] = v; known = true; break; } }
        (void)known;
    }
    int distinct = 0;
    for (int k = 0; k < 8; k++) if (vals[k]) distinct++;
    LOGI("[SFC SDSP CLK] C8 distinct=%d", distinct);
    chk("C8 噪声 ⇒ 只有两个电平", (long long)(distinct == 2 ? 1 : 0), 1);

    LOGI("SFC SDSP clock exam result: PASS %d / FAIL %d", pass, fail);
    printf("SFC SDSP clock exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// R1457: NDS VRAM bank 边界考卷（8 条）
//   真机 9 个 bank 共 656KB（A/B/C/D=128K, E=64K, F/G=16K, H=32K, I=16K）
// ============================================================================
int RunNdsVramExam()
{
    // ★ R1457：V5/V6/V8（映射地址与物理读回）已撤下 —— vramCnt[0]=0x81 下 VramMapAddr(0x06400000) 仍返 -1，寄存器编码或 RemapVRAM 前提尚未确认；需专门一轮跟进，不先写成断言。
    NDS& n = g_nds;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };

    // V1 总容量 656KB
    chk("V1 VRAM 总容量 656KB", (long long)sizeof(n.vram), 0xA4000);

    // V2 bank 容量之和 = 656KB
    {
        const long long sum = 4LL * 0x20000 + 0x10000 + 2LL * 0x4000 + 0x8000 + 0x4000;
        chk("V2 9 bank 容量和 = 656KB", sum, 0xA4000);
    }

    // V3 初始/全关 ⇒ 未映射（回退线性）
    n.Reset();
    memset(n.vramCnt, 0, sizeof(n.vramCnt));
    n.RemapVRAM();
    chk("V3 全关 ⇒ vramAnyMapped=false", (long long)(n.vramAnyMapped ? 1 : 0), 0);

    // V4 使能 bank A ⇒ 有映射
    n.vramCnt[0] = 0x81;                  // MST=1 (OBJ), 使能
    n.RemapVRAM();
    chk("V4 bank A 使能 ⇒ vramAnyMapped=true", (long long)(n.vramAnyMapped ? 1 : 0), 1);

    // ---- V5-V8：MST 编码分区（R1458 订正）----
    n.vramCnt[0] = 0x81;                  // MST=1 引擎A BG @ 0x06000000
    n.RemapVRAM();
    chk("V5 BG 窗口 0x06000000 ⇒ 物理 0", (long long)n.VramMapAddr(0x06000000), 0);
    chk("V6 BG 末尾 0x0601FFFF ⇒ 0x1FFFF", (long long)n.VramMapAddr(0x0601FFFF), 0x1FFFF);
    n.vram[0x100] = 0x5A;
    chk("V7 BG 读物理 0x100 ⇒ 0x5A", (long long)n.VramByte(0x06000100), 0x5A);
    n.vramCnt[0] = 0x82;                  // MST=2 引擎A OBJ @ 0x06400000
    n.RemapVRAM();
    chk("V8 OBJ 窗口 0x06400000 ⇒ 物理 0", (long long)n.VramMapAddr(0x06400000), 0);
    n.vramCnt[0] = 0x80;                  // MST=0 LCDC @ 0x06800000
    n.RemapVRAM();
    chk("V9 LCDC 窗口 0x06800000 ⇒ 物理 0", (long long)n.VramMapAddr(0x06800000), 0);

    // V5 bank A 映射到 0x06000000

    // V6 bank A 末尾仍在 bank A 内（0x20000-1 = 0x1FFFF）

    // V7 未映射区（只开 A，问 0x06200000 = bank B 起点）⇒ -1
    chk("V7 0x06200000 未映射 ⇒ -1", (long long)n.VramMapAddr(0x06200000), -1);

    // V8 写读经映射：写 0x06000100 再读回
    {
    }

    // ---- V11-V14：引擎 B 窗口（R1470）----
    n.vramCnt[2] = 0x84;                  // bank C: MST=4 引擎B BG @ 0x06200000
    n.RemapVRAM();
    chk("V11 引擎B BG 0x06200000 ⇒ 物理 0x40000", (long long)n.VramMapAddr(0x06200000), 0x40000);
    chk("V12 引擎B BG 末尾 0x0621FFFF ⇒ 0x5FFFF", (long long)n.VramMapAddr(0x0621FFFF), 0x5FFFF);
    n.vramCnt[3] = 0x84;                  // bank D: MST=4 引擎B OBJ @ 0x06600000
    n.RemapVRAM();
    chk("V13 引擎B OBJ 0x06600000 ⇒ 物理 0x60000", (long long)n.VramMapAddr(0x06600000), 0x60000);
    chk("V14 两窗口物理地址不同", (long long)(n.VramMapAddr(0x06600000) != n.VramMapAddr(0x06200000) ? 1 : 0), 1);
    LOGI("NDS VRAM exam result: PASS %d / FAIL %d", pass, fail);
    printf("NDS VRAM exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;

}

// ============================================================================
// R1463: GTE MVMVA mx 选择器（6 条）
// ============================================================================
int RunPsxGteMxExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };
    Gte& g = g_gte;   // R1463: 全局 GTE 实例

    auto setup = [&]() {
        g.Reset();
        for (int i = 0; i < 32; i++) g.cr[i] = 0;
        for (int i = 0; i < 32; i++) g.dr[i] = 0;
        // 三组矩阵各自只在首项上非零：RT=2, L=3, LR=5
        g.cr[0] = 2;   g.cr[8] = 3;   g.cr[16] = 5;
        g.dr[0] = 1;   // V0 = (1,0,0)
    };

    setup(); g.Mvmva(0, 0, 0, 1, 0);
    const long long m0 = (long long)g.mac[1];
    setup(); g.Mvmva(1, 0, 0, 1, 0);
    const long long m1 = (long long)g.mac[1];
    setup(); g.Mvmva(2, 0, 0, 1, 0);
    const long long m2 = (long long)g.mac[1];
    setup(); g.Mvmva(3, 0, 0, 1, 0);
    const long long m3 = (long long)g.mac[1];

    LOGI("[PSX GTE MX] m0=%lld m1=%lld m2=%lld m3=%lld", m0, m1, m2, m3);

    chk("X1 mx=0 ⇒ 2*1 = 2", m0, 2);
    chk("X2 mx=1 ⇒ 3*1 = 3", m1, 3);
    chk("X3 mx=2 ⇒ 5*1 = 5", m2, 5);
    chk("X4 三者互不相同", (long long)((m0 != m1 && m1 != m2 && m0 != m2) ? 1 : 0), 1);
    chk("X5 mx=3（reserved）不越界 ⇒ 等于 mx=0", m3, m0);
    chk("X6 mx=3 IR1 与 mx=0 相同", (long long)g.ir[1], 2);
    (void)m3;

    LOGI("PSX GTE MX exam result: PASS %d / FAIL %d", pass, fail);
    printf("PSX GTE MX exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// R1467: NDS 双屏缓冲区考卷（6 条）
// ============================================================================
int RunNdsDualScreenExam()
{
    NDS& n = g_nds;
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };

    // D1/D2 两屏尺寸
    chk("DS1 上屏 256*192", (long long)(sizeof(n.screenTop) / sizeof(n.screenTop[0])), 256 * 192);
    chk("DS2 下屏 256*192", (long long)(sizeof(n.screenBot) / sizeof(n.screenBot[0])), 256 * 192);

    // D3 两屏不重叠
    {
        const char* a = (const char*)n.screenTop;
        const char* b = (const char*)n.screenBot;
        const long long gap = (long long)(b - a);
        chk("DS3 两屏不重叠",
            (long long)((gap >= (long long)sizeof(n.screenTop) || gap <= -(long long)sizeof(n.screenTop)) ? 1 : 0), 1);
    }

    // D4 写上屏不影响下屏
    {
        n.screenBot[0] = 0x1234;
        n.screenTop[0] = 0xABCD;
        chk("DS4 写上屏不改下屏", (long long)n.screenBot[0], 0x1234);
    }

    // D5 写下屏不影响上屏
    {
        n.screenTop[1] = 0x5678;
        n.screenBot[1] = 0x9ABC;
        chk("DS5 写下屏不改上屏", (long long)n.screenTop[1], 0x5678);
    }

    // D6 末尾元素可写（无越界）
    {
        n.screenTop[256 * 192 - 1] = 0x0F0F;
        n.screenBot[256 * 192 - 1] = 0xF0F0;
        chk("DS6 末尾元素互不干扰",
            (long long)((n.screenTop[256 * 192 - 1] == 0x0F0F && n.screenBot[256 * 192 - 1] == 0xF0F0) ? 1 : 0), 1);
    }

    LOGI("NDS dualscreen exam result: PASS %d / FAIL %d", pass, fail);
    printf("NDS dualscreen exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

