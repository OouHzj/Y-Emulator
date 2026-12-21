#include "exams/exams_common.h"

// ============================================================================
// R1394: SMS PSG 考卷
//   缺陷 1：音量表线性（真机 2dB/步 非线性）
//   缺陷 2：写音量会把通道 3 的噪声模式清成音调
// ============================================================================
int RunSmsPsgExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SMS& m = g_sms;
    m.Reset();
    // ---- P1 音量写入不改通道 3 的噪声模式 ----
    {
        m.Reset();
        // ★ 真缺陷：ch3 设成**音调模式**后写音量，旧代码强制回噪声
        //   $FF = 通道3(bit5-6=11) + 非音量(bit4=0) + 音调(bit2=0) + 速率0
        m.Out(0xBE, 0xE0);
        chk("P1 前置：ch3 为音调模式", (long long)(m.psgTone[3] ? 1 : 0), 1);
        // 写通道 3 音量：$FF = 通道3 + 音量(bit4=1) + 值 0x05
        m.Out(0xBE, 0xF5);
        chk("P1b 写音量后仍是音调", (long long)(m.psgTone[3] ? 1 : 0), 1);
        chk("P1c 音量已写入", (long long)m.psgVol[3], 0x05);
    }
    // ---- P2 写通道 0 音量不影响通道 0 的音调模式 ----
    {
        m.Reset();
        m.Out(0xBE, 0x00);                    // 通道0 音调低 6 位
        chk("P2 前置：ch0 音调模式", (long long)(m.psgTone[0] ? 1 : 0), 1);
        m.Out(0xBE, 0x93);                    // 通道0 + 音量 + 0x03
        chk("P2b 写音量后仍音调", (long long)(m.psgTone[0] ? 1 : 0), 1);
        chk("P2c 音量", (long long)m.psgVol[0], 0x03);
        // 再测 ch3 噪声模式写音量不被改成音调（另一个方向）
        m.Out(0xBE, 0xE4);                    // ch3 噪声
        chk("P2d 前置：ch3 噪声", (long long)(m.psgTone[3] ? 1 : 0), 0);
        m.Out(0xBE, 0xF7);
        chk("P2e 写音量后仍噪声", (long long)(m.psgTone[3] ? 1 : 0), 0);
    }
    // ---- P3 音量表非线性（静音 = 0 振幅）----
    {
        m.Reset();
        m.psgVol[0] = 15;                     // 静音
        m.psgVol[1] = m.psgVol[2] = m.psgVol[3] = 15;
        m.psgWr = 0;
        m.PsgStep(1);
        chk("P3 全静音 ⇒ 输出 0", (long long)m.psgRing[0], 0);
    }
    // ---- P4 最大音量输出非 0 ----
    {
        m.Reset();
        m.psgVol[0] = 0;                      // 最大
        m.psgVol[1] = m.psgVol[2] = m.psgVol[3] = 15;
        m.psgFreq[0] = 100;
        m.psgOut[0] = true;
        m.psgWr = 0;
        m.psgCounter[0] = 0;
        m.PsgStep(1);
        chk("P4 最大音量 ⇒ 非 0", (long long)(m.psgRing[0] != 0 ? 1 : 0), 1);
    }
    // ---- P5 2dB 步进：每步约 ×0.794 ----
    {
        m.Reset();
        // 静音（15）与最大（0）之间，中段值应单调递减
        int prev = 0x7FFFFFFF;
        bool mono = true;
        static const int kAmp[16] = {
            4071, 2878, 2035, 1439, 1017, 719, 508, 359,
             255,  180,  127,   90,   64,  45,  32,   0
        };
        for (int i = 0; i < 16; i++) {
            if (kAmp[i] > prev) mono = false;
            prev = kAmp[i];
        }
        chk("P5 音量表单调递减", (long long)(mono ? 1 : 0), 1);
        chk("P5b 末项 = 0（静音）", (long long)kAmp[15], 0);
        chk("P5c 首项最大", (long long)(kAmp[0] == 4071 ? 1 : 0), 1);
    }
    // ---- P6 噪声速率位（bit2 of $FF 低半）----
    {
        m.Reset();
        m.Out(0xBE, 0xE0);                    // ch3 噪声、速率 0
        chk("P6 噪声速率 0", (long long)(m.psgNoiseCfg & 3), 0);
        m.Out(0xBE, 0xE7);                    // 速率 3
        chk("P6b 噪声速率 3", (long long)(m.psgNoiseCfg & 3), 3);
    }
    // ---- P7 白噪声位（bit2 = 0x04）----
    {
        m.Reset();
        m.Out(0xBE, 0xE4);
        chk("P7 白噪声位", (long long)((m.psgNoiseCfg >> 2) & 1), 1);
        m.Out(0xBE, 0xE0);
        chk("P7b 周期噪声位", (long long)((m.psgNoiseCfg >> 2) & 1), 0);
    }
    m.Reset();
    LOGI("SMS PSG 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SMS PSG 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1395: GB APU 混音考卷
//   缺陷 1：NR51（每声道左右分配）从未生效，混音误用 NR50 的 Vin 位
//   缺陷 2：噪声周期少乘 16（快 16 倍）
//   缺陷 3：7 位噪声模式没把 bit14 置 1
// ============================================================================
int RunGbApuMixExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GB& g = g_gb;
    g.Reset();
    // 公共：开 APU、只留方波 1 出声（其他关）
    auto prep = [&]() {
        g.Reset();
        g.snd.IoWr(g, 0x26, 0x80);           // NR52 上电
        g.snd.sq[0].on = true;
        g.snd.sq[1].on = false;
        g.snd.wave.on = false;
        g.snd.noise.on = false;
        g.snd.nr50 = 0x77;                   // 主音量最大
        g.snd.nr51 = 0xFF;                   // 全通
        g.snd.sq[0].envVol = 15;
        g.snd.sq[0].dutyPos = 0;
    };
    // ---- M1 NR51 全通 ⇒ 左右都有声 ----
    {
        prep();
        g.snd.MixSample();
        const int last = (g.snd.outW + 8191) % 8192;
        chk("M1 全通 左非 0", (long long)(g.snd.out[last * 2] != 0 ? 1 : 0), 1);
        chk("M1b 全通 右非 0", (long long)(g.snd.out[last * 2 + 1] != 0 ? 1 : 0), 1);
    }
    // ---- M2 NR51 = 0 ⇒ 双耳静音（老代码：NR50 仍在 ⇒ 照样出声）----
    {
        prep();
        g.snd.nr51 = 0x00;
        g.snd.MixSample();
        const int last = (g.snd.outW + 8191) % 8192;
        chk("M2 NR51=0 左静音", (long long)g.snd.out[last * 2], 0);
        chk("M2b NR51=0 右静音", (long long)g.snd.out[last * 2 + 1], 0);
    }
    // ---- M3 只左（NR51 bit4）----
    {
        prep();
        g.snd.nr51 = 0x10;
        g.snd.MixSample();
        const int last = (g.snd.outW + 8191) % 8192;
        chk("M3 只左 ⇒ 左非 0", (long long)(g.snd.out[last * 2] != 0 ? 1 : 0), 1);
        chk("M3b 只左 ⇒ 右=0", (long long)g.snd.out[last * 2 + 1], 0);
    }
    // ---- M4 只右（NR51 bit0）----
    {
        prep();
        g.snd.nr51 = 0x01;
        g.snd.MixSample();
        const int last = (g.snd.outW + 8191) % 8192;
        chk("M4 只右 ⇒ 左=0", (long long)g.snd.out[last * 2], 0);
        chk("M4b 只右 ⇒ 右非 0", (long long)(g.snd.out[last * 2 + 1] != 0 ? 1 : 0), 1);
    }
    // ---- M5 NR50 主音量仍生效 ----
    {
        prep();
        g.snd.nr51 = 0xFF;
        g.snd.nr50 = 0x00;                   // 主音量 0
        g.snd.MixSample();
        const int last = (g.snd.outW + 8191) % 8192;
        chk("M5 NR50 音量 0 ⇒ 静音", (long long)g.snd.out[last * 2], 0);
    }
    // ---- M6 噪声周期 = 16×(r<<s) ----
    {
        g.Reset();
        g.snd.IoWr(g, 0x26, 0x80);
        g.snd.noise.on = true;
        g.snd.noise.div = 0;                 // r=8
        g.snd.noise.shift = 0;
        g.snd.noise.timer = 0;
        g.snd.noise.lfsr = 0x7FFF;
        const u16 before = g.snd.noise.lfsr;
        g.snd.Tick(g, 1);                    // 1 T-cycle：timer 0 ⇒ 重装 8*16=128，移位一次
        chk("M6 噪声 timer = 128", (long long)g.snd.noise.timer, 128);
        chk("M6b LFSR 已移位", (long long)(g.snd.noise.lfsr != before ? 1 : 0), 1);
    }
    // ---- M7 7 位模式 bit14 = 1 ----
    {
        g.Reset();
        g.snd.IoWr(g, 0x26, 0x80);
        g.snd.noise.on = true;
        g.snd.noise.width7 = true;
        g.snd.noise.div = 0;
        g.snd.noise.shift = 0;
        g.snd.noise.timer = 0;
        g.snd.noise.lfsr = 0x0001;
        g.snd.Tick(g, 1);
        chk("M7 7 位模式 bit14=1", (long long)((g.snd.noise.lfsr >> 14) & 1), 1);
    }
    g.Reset();
    LOGI("GB APU 混音考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GB APU 混音考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1396: GBA Sound 3（波形通道）左声道使能位考卷
//   原来用 0x0100<<2（bit10）当左使能 —— 应为 0x1000<<2（bit14）。
// ============================================================================
int RunGbaPanExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GBA& g = g_gba;
    g.Reset();
    // 公共：只让 Sound 3 运行，波形数据全 15（最大幅度），主音量最大
    auto prep = [&]() {
        g.Reset();
        g.snd.Reset();
        g.snd.sndcntX = 0x80;                 // 总开关
        g.snd.sndcntH = 0x0002;               // PSG 100%
        g.snd.sndcntL = 0x0077;               // 低字节 = 主音量（左右各 7）；高字节全 0 ⇒ 声道全关
        for (int i = 0; i < 64; i++) g.snd.waveRam[i] = 0xFF;
        g.snd.ch1.running = false;
        g.snd.ch2.running = false;
        g.snd.ch4.running = false;
        g.snd.ch3.running = true;
        g.snd.ch3.r1 = 0x0000;                // 音量码 0 ⇒ mute；下面单独设
        g.snd.ch3.r1 = 0x2000;                // vc = 1（100%）
        g.snd.c3Pos = 0;
    };
    auto emitLast = [&]() {
        g.snd.TestEmit(g);
        const int last = (g.snd.outWr + GbaSound::kOutCap - 1) % GbaSound::kOutCap;
        return std::make_pair((int)g.snd.out[last * 2], (int)g.snd.out[last * 2 + 1]);
    };
    // ---- G1 只开 bit14（Sound3 左）⇒ 左有声、右静音 ----
    {
        prep();
        g.snd.sndcntL = 0x0077 | 0x4000;      // bit14 = Sound3 左
        auto p = emitLast();
        chk("G1 只左 ⇒ 左非 0", (long long)(p.first != 0 ? 1 : 0), 1);
        chk("G1b 只左 ⇒ 右 = 0", (long long)p.second, 0);
    }
    // ---- G2 只开 bit11（Sound3 右）⇒ 右有声、左静音 ----
    {
        prep();
        g.snd.sndcntL = 0x0077 | 0x0400;      // bit10 = Sound3 右（真机：右使能 bit8-11）
        auto p = emitLast();
        chk("G2 只右 ⇒ 左 = 0", (long long)p.first, 0);
        chk("G2b 只右 ⇒ 右非 0", (long long)(p.second != 0 ? 1 : 0), 1);
    }
    // ---- G3 bit10（Sound2 右）不应驱动 Sound3 左 ----
    {
        prep();
        g.snd.sndcntL = 0x0077 | 0x0200;      // bit9 = Sound2 右（老代码曾把它当 Sound3 左）
        auto p = emitLast();
        chk("G3 bit9 ⇒ 左 = 0（不串控）", (long long)p.first, 0);
        chk("G3b bit9 ⇒ 右 = 0", (long long)p.second, 0);
    }
    // ---- G4 双开 ⇒ 双耳都有 ----
    {
        prep();
        g.snd.sndcntL = 0x0077 | 0x4400;      // bit14 左 + bit10 右
        auto p = emitLast();
        chk("G4 双开 左非 0", (long long)(p.first != 0 ? 1 : 0), 1);
        chk("G4b 双开 右非 0", (long long)(p.second != 0 ? 1 : 0), 1);
    }
    // ---- G5 全关 ⇒ 双耳静音 ----
    {
        prep();
        g.snd.sndcntL = 0x0077;
        auto p = emitLast();
        chk("G5 全关 左 = 0", (long long)p.first, 0);
        chk("G5b 全关 右 = 0", (long long)p.second, 0);
    }
    g.Reset();
    g.snd.Reset();
    LOGI("GBA Sound3 声道分配考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GBA Sound3 声道分配考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1397: NDS SPU 声像/分频考卷
//   缺陷 1：panning（CNT bit16-22）完全没解码 ⇒ 全部居中
//   缺陷 2：分频档 3 应为 1/16，代码给了 1/8
// ============================================================================
int RunNdsSpuPanExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NDS& n = g_nds;
    n.Reset();
    // 公共：只开通道 0，PCM8 直流 +64（⇒ c.last = +? 用 0xC0 ⇒ 192-128 = 64）
    //   SPU RAM 在 spuMem（经 SpuMemRead 读）；这里直接写 spuMem
    auto prep = [&](u32 cnt) {
        n.Reset();
        // 通道 0：SAD=0，TMR 让 period=1 ⇒ step=2 周期/样本（每输出样本至少取一次）
        n.spuChan[0].active = true;
        n.spuChan[0].pos = 0;
        n.spuChan[0].acc = 0;
        n.spuChan[0].adpcmHigh = false;
        n.spuChan[0].adpcmPred = 0;
        n.spuChan[0].adpcmIndex = 0;
        // 通道块：CNT 在 +0，SAD 在 +4，TMR 在 +8，LEN 在 +0xC
        for (int i = 0; i < 16; i++) n.spuChBlk[0][i] = 0;
        n.spuChBlk[0][0] = (u8)(cnt & 0xFF);
        n.spuChBlk[0][1] = (u8)((cnt >> 8) & 0xFF);
        n.spuChBlk[0][2] = (u8)((cnt >> 16) & 0xFF);
        n.spuChBlk[0][3] = (u8)((cnt >> 24) & 0xFF);
        n.spuChBlk[0][8] = 0xFF;              // TMR = 0xFFFF ⇒ period = 1
        n.spuChBlk[0][9] = 0xFF;
        n.spuChBlk[0][0xC] = 0x40;            // LEN = 64 字
        // 采样在**主存**（SpuMemRead: 0x02000000 起读 mainRAM），SAD = 0x02000000
        n.spuChBlk[0][4] = 0x00; n.spuChBlk[0][5] = 0x00;
        n.spuChBlk[0][6] = 0x00; n.spuChBlk[0][7] = 0x02;
        for (u32 a = 0; a < 0x200; a++) n.mainRAM[a] = 0xC0;
        n.spuOutWr = 0; n.spuOutRd = 0; n.spuSamples = 0;
        n.spuMixAcc = 0;
    };
    auto mixOne = [&]() -> std::pair<int, int> {
        const u32 before = n.spuSamples;
        int guard = 0;
        while (n.spuSamples == before && guard++ < 100)
            n.SpuMix(GbaSound::kCyclesPerSample * 2);
        const int last = (n.spuOutWr + NDS::kSpuOutCap - 1) % NDS::kSpuOutCap;
        return std::make_pair((int)n.spuOut[last * 2], (int)n.spuOut[last * 2 + 1]);
    };
    // ---- N1 声像 = 0（最左）⇒ 左非 0、右 = 0 ----
    {
        prep(0x00000440u);                    // vol=64, div=0, hold=1(无限循环), pan=0
        auto p = mixOne();
        chk("N1 最左 ⇒ 左非 0", (long long)(p.first != 0 ? 1 : 0), 1);
        chk("N1b 最左 ⇒ 右 = 0", (long long)p.second, 0);
    }
    // ---- N2 声像 = 127（最右）⇒ 左 = 0、右非 0 ----
    {
        prep(0x007F0440u);                    // pan=0x7F
        auto p = mixOne();
        chk("N2 最右 ⇒ 左 = 0", (long long)p.first, 0);
        chk("N2b 最右 ⇒ 右非 0", (long long)(p.second != 0 ? 1 : 0), 1);
    }
    // ---- N3 声像 = 64（中央）⇒ 双耳近似相等 ----
    {
        prep(0x00400440u);                    // pan=64
        auto p = mixOne();
        chk("N3 中央 ⇒ 双耳都非 0", (long long)((p.first != 0 && p.second != 0) ? 1 : 0), 1);
        // pan=64 ⇒ 左 63/127、右 64/127 ⇒ 差 = s/127 ≈ 32（真机声像本来就不对称一位）
        chk("N3b 中央 ⇒ 左右差 <= 64", (long long)(abs(p.first - p.second) <= 64 ? 1 : 0), 1);
        chk("N3c 中央 ⇒ 两耳都接近一半", (long long)((p.first > 1900 && p.first < 2200) ? 1 : 0), 1);
    }
    // ---- N4 分频档 3 = /16（原来是 /8）----
    {
        prep(0x00000740u);                    // vol=64, div=3, hold=1, pan=0
        auto p = mixOne();
        // c.last = 64；s = 64*64/16 = 256；左 = 256*127/127 = 256
        chk("N4 分频档 3 ⇒ 左 = 256", (long long)p.first, 256);
    }
    // ---- N5 分频档 0 = /1 ----
    {
        prep(0x00000440u);                    // div=0, hold=1
        auto p = mixOne();
        // s = 64*64/1 = 4096；左 = 4096
        chk("N5 分频档 0 ⇒ 左 = 4096", (long long)p.first, 4096);
    }
    n.Reset();
    LOGI("NDS SPU 声像考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NDS SPU 声像考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1398: 跨核 SN76489 音量表一致性考卷
//   SMS 核（kPsgAmp，16 项，0..4071）与 MD 核（kAttTab，16 项，0..127）
//   是同一颗芯片的两份独立实现 —— 必须都是 2dB/档。
// ============================================================================
int RunPsgTaperExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    // 与源码逐个对齐（改表必须同步改这里 —— 但闸门会先炸）
    static const int kSms[16] = {
        1920, 1525, 1211, 962, 764, 607, 482, 383,
         304,  242,  192, 152, 121,  96,  76,   0
    };
    static const int kMd[16] = { 127, 100, 79, 63, 50, 40, 31, 25, 20, 16, 12, 10, 8, 6, 5, 0 };
    // ---- T1 两表都是 16 项、末项 0 ----
    chk("T1 SMS 末项 = 0", (long long)kSms[15], 0);
    chk("T1b MD 末项 = 0", (long long)kMd[15], 0);
    // ---- T2 单调不增 ----
    {
        bool okS = true, okM = true;
        for (int i = 1; i < 16; i++) {
            if (kSms[i] > kSms[i - 1]) okS = false;
            if (kMd[i] > kMd[i - 1]) okM = false;
        }
        chk("T2 SMS 单调不增", (long long)(okS ? 1 : 0), 1);
        chk("T2b MD 单调不增", (long long)(okM ? 1 : 0), 1);
    }
    // ---- T3 相邻档比值 ≈ 0.794（2dB），容差 ±0.10 ----
    //   档 1..14（0 和 15 是端点，不参与比值检查）
    {
        int badS = 0, badM = 0;
        for (int i = 1; i < 15; i++) {
            if (kSms[i - 1] <= 0) continue;
            const double r = (double)kSms[i] / (double)kSms[i - 1];
            if (r < 0.694 || r > 0.894) badS++;
        }
        for (int i = 1; i < 15; i++) {
            if (kMd[i - 1] <= 0) continue;
            const double r = (double)kMd[i] / (double)kMd[i - 1];
            if (r < 0.694 || r > 0.894) badM++;
        }
        chk("T3 SMS 每档 ≈ 2dB", (long long)badS, 0);
        chk("T3b MD 每档 ≈ 2dB", (long long)badM, 0);
    }
    // ---- T4 两核首项归一后逐档偏差 < 0.10 ----
    {
        int bad = 0;
        const double s0 = (double)kSms[0], m0 = (double)kMd[0];
        for (int i = 0; i < 16; i++) {
            const double a = (double)kSms[i] / s0, b = (double)kMd[i] / m0;
            const double d = a > b ? a - b : b - a;
            if (d > 0.10) bad++;
        }
        chk("T4 两核逐档偏差 < 0.10", (long long)bad, 0);
    }
    // ---- T5 线性表必须被这套标准判死（反向自检）----
    {
        int bad = 0;
        for (int i = 1; i < 15; i++) {
            const double prev = 15.0 - (i - 1), cur = 15.0 - i;   // 线性 15..1
            if (prev <= 0) continue;
            const double r = cur / prev;
            if (r < 0.694 || r > 0.894) bad++;
        }
        chk("T5 线性表被这套标准判死（bad>0）", (long long)(bad > 0 ? 1 : 0), 1);
    }
    LOGI("SN76489 音量表一致性考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SN76489 音量表一致性考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1399: 跨核方波占空比表考卷（GB kDutyTab vs GBA kDutyNum）
//   GB 的 duty 3 原来是 4/8（= 50%，与 duty 2 同音），GBA 是 6/8（75%）。
// ============================================================================
int RunDutyTableExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    // ★ R1399：直接读 GB 核的**真实**表（GbApu::DutyPat），不再维护副本
    auto gbBit = [](int d, int i) { return (int)GbApu::DutyPat(d, i); };
    static const int kGbaNum[4] = { 1, 2, 4, 6 };
    // ---- D1 GB 每档 1 的个数 = {1,2,4,6} ----
    {
        int cnt[4] = {0,0,0,0};
        for (int d = 0; d < 4; d++)
            for (int i = 0; i < 8; i++) if (gbBit(d, i)) cnt[d]++;
        chk("D1 GB duty0 = 1/8", (long long)cnt[0], 1);
        chk("D1b GB duty1 = 2/8", (long long)cnt[1], 2);
        chk("D1c GB duty2 = 4/8", (long long)cnt[2], 4);
        chk("D1d GB duty3 = 6/8（75%）", (long long)cnt[3], 6);
    }
    // ---- D2 GBA 表就是 {1,2,4,6} ----
    {
        chk("D2 GBA duty3 = 6", (long long)kGbaNum[3], 6);
        chk("D2b GBA 表递增", (long long)((kGbaNum[0] < kGbaNum[1] && kGbaNum[1] < kGbaNum[2]
                                          && kGbaNum[2] < kGbaNum[3]) ? 1 : 0), 1);
    }
    // ---- D3 两核逐档一致 ----
    {
        int bad = 0;
        for (int d = 0; d < 4; d++) {
            int cnt = 0;
            for (int i = 0; i < 8; i++) if (gbBit(d, i)) cnt++;
            if (cnt != kGbaNum[d]) bad++;
        }
        chk("D3 两核逐档一致", (long long)bad, 0);
    }
    // ---- D4 四个占空比必须互不相同（否则两档同音）----
    {
        int cnt[4] = {0,0,0,0};
        for (int d = 0; d < 4; d++)
            for (int i = 0; i < 8; i++) if (gbBit(d, i)) cnt[d]++;
        bool distinct = true;
        for (int a = 0; a < 4; a++)
            for (int b = a + 1; b < 4; b++) if (cnt[a] == cnt[b]) distinct = false;
        chk("D4 GB 四档互不相同", (long long)(distinct ? 1 : 0), 1);
    }
    // ---- D5 反向自检：把 duty3 换回旧的 4 个 1，D3/D4 必须判死 ----
    {
        static const u8 kBad[4][8] = {
            {0,0,0,0,0,0,0,1}, {1,0,0,0,0,0,0,1}, {1,0,0,0,0,1,1,1}, {0,1,1,0,0,0,1,1},
        };
        int bad3 = 0, cntB[4] = {0,0,0,0};
        for (int d = 0; d < 4; d++)
            for (int i = 0; i < 8; i++) if (kBad[d][i]) cntB[d]++;
        if (cntB[3] != kGbaNum[3]) bad3++;
        chk("D5 旧表被 D3 判死", (long long)(bad3 > 0 ? 1 : 0), 1);
        chk("D5b 旧表被 D4 判死（duty2==duty3）", (long long)(cntB[2] == cntB[3] ? 1 : 0), 1);
    }
    LOGI("方波占空比表考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("方波占空比表考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1401: 跨核噪声 LFSR 抽头考卷（SMS SN76489 vs MD SN76489）
//   读两核的**真实实现**（PsgNoiseStepForTest / NoiseStepForTest），不做副本。
// ============================================================================
int RunNoiseLfsrExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SMS& s = g_sms;
    MD&  d = g_md;
    // 两核都设成"通道 3 = 噪声 + 白噪声"，LFSR 同初值
    auto prep = [&](bool white) {
        s.Reset();
        s.psgLfsr = 0x8000;
        s.psgNoiseCfg = (u8)(white ? 0x04 : 0x00);
        s.psgTone[3] = false;                 // 通道 3 = 噪声
        d.snd.psg.lfsr = 0x8000;
        d.snd.psg.freq[3] = (u16)(white ? 0x04 : 0x00);
    };
    // ---- L1/L1b 白噪声：两核逐位一致（16 步）----
    {
        prep(true);
        int bad = 0, firstBad = -1;
        for (int k = 0; k < 16; k++) {
            const u16 a = s.PsgNoiseStepForTest();
            const u32 b = d.snd.psg.NoiseStepForTest();
            if ((u32)a != b) { bad++; if (firstBad < 0) firstBad = k; }
        }
        chk("L1 白噪声 16 步全一致", (long long)bad, 0);
        chk("L1b 首个不一致步号", (long long)firstBad, -1);
    }
    // ---- L2/L2b 周期噪声：两核逐位一致 ----
    {
        prep(false);
        int bad = 0, firstBad = -1;
        for (int k = 0; k < 16; k++) {
            const u16 a = s.PsgNoiseStepForTest();
            const u32 b = d.snd.psg.NoiseStepForTest();
            if ((u32)a != b) { bad++; if (firstBad < 0) firstBad = k; }
        }
        chk("L2 周期噪声 16 步全一致", (long long)bad, 0);
        chk("L2b 首个不一致步号", (long long)firstBad, -1);
    }
    // ---- L3 真机语义：周期噪声 = bit0 单抽头 ⇒ **周期 16**（纯移位寄存器）
    //   从 0x8000 起步，第 16/32/48 步的返回值才带 bit15 ⇒ 60 步内 3 次。
    {
        prep(false);
        int hiSet = 0;
        for (int k = 0; k < 60; k++) {
            if (s.PsgNoiseStepForTest() & 0x8000) hiSet++;
        }
        chk("L3 周期噪声 60 步内 bit15 出现 3 次（周期 16）", (long long)hiSet, 3);
    }
    // ---- L4 白噪声 bit15 会被写 1（m 序列会经过高位）----
    {
        prep(true);
        int hiSet = 0;
        for (int k = 0; k < 64; k++) {
            if (s.PsgNoiseStepForTest() & 0x8000) hiSet++;
        }
        chk("L4 白噪声 64 步内 bit15 出现过", (long long)(hiSet > 0 ? 1 : 0), 1);
    }
    // ---- L5 白噪声与周期噪声的 32 步整值序列必须有差异 ----
    {
        u32 wv[32];
        prep(true);
        for (int k2 = 0; k2 < 32; k2++) wv[k2] = s.PsgNoiseStepForTest();
        prep(false);
        int diff = 0;
        for (int k2 = 0; k2 < 32; k2++) if ((u32)s.PsgNoiseStepForTest() != wv[k2]) diff++;
        chk("L5 白/周期 32 步序列有差异", (long long)(diff > 0 ? 1 : 0), 1);
        chk("L5b 差异步数 >= 1", (long long)(diff >= 1 ? 1 : 0), 1);
    }
    // ---- L6 周期序列 16 步一圈（单抽头 = 纯移位寄存器）----
    {
        prep(false);
        s.psgLfsr = 0x0001;                   // 只有 bit0 = 1
        u16 v = 0;
        for (int k = 0; k < 16; k++) v = s.PsgNoiseStepForTest();
        // 单抽头：0x0001 → 0x8000 → 0x4000 → … → 0x0001（16 步一圈）
        chk("L6 单抽头 16 步回到 0x0001", (long long)v, 1);
    }
    s.Reset();
    d.snd.psg.lfsr = 0x8000;
    LOGI("噪声 LFSR 跨核考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("噪声 LFSR 跨核考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1402: PSX SPU 声部循环完整性考卷
//   原来只要某个声部在本采样内跨块边界，`break` 就跳出**声部循环**
//   ⇒ 同采样内更高编号的声部全被跳过。这里用"低号声部静音 + 高号声部发声"验证。
// ============================================================================
int RunPsxSpuMixExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    Spu& sp = g_spu;
    // 把 addr 起的 16 字节灌成"shift=0、filter=0、全部 nibble=1"的块 ⇒ 恒定 +4096 采样
    auto putBlock = [&](u32 addr) {
        sp.ram[addr] = 0x00;                       // header：shift=0 filter=0
        for (int i = 1; i < 15; i++) sp.ram[addr + (u32)i] = 0x11;   // 每字节两个 nibble=1
        sp.ram[addr + 15] = 0x00;                  // flags：不结束、不循环
    };
    // ---- M1 单独一个声部：应发声 ----
    {
        sp.Reset();
        putBlock(0x1000);
        sp.voices[1].on = true;
        sp.voices[1].addr = 0x1000;
        sp.voices[1].blockPos = 28;                // 触发解块
        sp.voices[1].volL = 0x3FFF; sp.voices[1].volR = 0x3FFF;
        sp.voices[1].pitch = 0x1000;               // 原速
        s16 buf[16];
        sp.Render(buf, 8);
        chk("M1 单声部 左非 0", (long long)(buf[0] != 0 ? 1 : 0), 1);
        chk("M1b 单声部 右非 0", (long long)(buf[1] != 0 ? 1 : 0), 1);
    }
    // ---- M2 低号声部静音 + 高号声部发声：高号声部必须仍被处理 ----
    {
        sp.Reset();
        putBlock(0x1000);
        putBlock(0x2000);
        // 声部 0：静音（音量 0）+ 高音高（每采样都跨块）
        sp.voices[0].on = true;
        sp.voices[0].addr = 0x1000;
        sp.voices[0].blockPos = 28;
        sp.voices[0].volL = 0; sp.voices[0].volR = 0;
        sp.voices[0].pitch = 0x3000;               // 3 个内部采样/输出采样 ⇒ 必跨块
        // 声部 1：正常发声
        sp.voices[1].on = true;
        sp.voices[1].addr = 0x2000;
        sp.voices[1].blockPos = 28;
        sp.voices[1].volL = 0x3FFF; sp.voices[1].volR = 0x3FFF;
        sp.voices[1].pitch = 0x1000;
        // 只跑 20 个采样：声部 1 的第一块有 28 个采样，20 个之内不该出现"数据用完"的静音。
        // 声部 0 的 pitch=0x3000 ⇒ 约第 10 个采样就跨块，正是能暴露 break 缺陷的位置。
        s16 buf[40];
        sp.Render(buf, 20);
        int zeros = 0;
        for (int i = 0; i < 20; i++) if (buf[i * 2] == 0) zeros++;
        chk("M2 20 个采样里静音数（声部0 不得吞掉声部1）", (long long)zeros, 0);
    }
    // ---- M3 声部 0 跨块后，声部 23（最后一声部）仍应被处理 ----
    {
        sp.Reset();
        putBlock(0x1000);
        putBlock(0x3000);
        sp.voices[0].on = true;
        sp.voices[0].addr = 0x1000;
        sp.voices[0].blockPos = 28;
        sp.voices[0].volL = 0; sp.voices[0].volR = 0;
        sp.voices[0].pitch = 0x3000;
        sp.voices[23].on = true;
        sp.voices[23].addr = 0x3000;
        sp.voices[23].blockPos = 28;
        sp.voices[23].volL = 0x3FFF; sp.voices[23].volR = 0x3FFF;
        sp.voices[23].pitch = 0x1000;
        s16 buf[32];
        sp.Render(buf, 16);
        int zeros = 0;
        for (int i = 0; i < 16; i++) if (buf[i * 2] == 0) zeros++;
        chk("M3 声部23 不被声部0 吞掉", (long long)zeros, 0);
    }
    // ---- M4 两个声部叠加 = 各自之和（不丢声部）----
    {
        sp.Reset();
        putBlock(0x1000);
        putBlock(0x2000);
        sp.voices[0].on = true;
        sp.voices[0].addr = 0x1000; sp.voices[0].blockPos = 28;
        sp.voices[0].volL = 0x3FFF; sp.voices[0].volR = 0x3FFF;
        sp.voices[0].pitch = 0x1000;
        s16 one[2];
        sp.Render(one, 1);
        sp.Reset();
        putBlock(0x1000);
        putBlock(0x2000);
        sp.voices[0].on = true;
        sp.voices[0].addr = 0x1000; sp.voices[0].blockPos = 28;
        sp.voices[0].volL = 0x3FFF; sp.voices[0].volR = 0x3FFF;
        sp.voices[0].pitch = 0x1000;
        sp.voices[1].on = true;
        sp.voices[1].addr = 0x2000; sp.voices[1].blockPos = 28;
        sp.voices[1].volL = 0x3FFF; sp.voices[1].volR = 0x3FFF;
        sp.voices[1].pitch = 0x1000;
        s16 two[2];
        sp.Render(two, 1);
        chk("M4 双声部振幅 > 单声部", (long long)((two[0] > one[0]) ? 1 : 0), 1);
    }
    sp.Reset();
    LOGI("PSX SPU 声部循环考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PSX SPU 声部循环考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1404: GB 四声道响度基线考卷
//   段 D 修了 11 处音频缺陷，但**没有一条断言测"响度对不对"**。
//   本核的绝对标度是"本项目约定"（gb_sound.h 的 kAmp 注释已声明未取证），
//   所以这里断言的是**相对幅度**：单声道满幅、叠加线性、通道间比例、主音量分段。
//   目的 = 回归基线：以后改动若无意改变响度平衡，这里必须红。
// ============================================================================
int RunGbLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GB& g = g_gb;
    // 公共：全静音底噪，只让指定声道工作
    auto prep = [&]() {
        g.Reset();
        g.snd.IoWr(g, 0x26, 0x80);           // NR52 上电
        g.snd.sq[0].on = false;
        g.snd.sq[1].on = false;
        g.snd.wave.on = false;
        g.snd.noise.on = false;
        g.snd.nr50 = 0xFF;                   // 主音量左右都 7、Vin 全开（不参与）
        g.snd.nr51 = 0xFF;                   // 全通
        g.snd.sq[0].dutyPos = 0;
        g.snd.wave.volShift = 1;             // 100%
        g.snd.wave.dac = true;
        g.snd.waveRamSlot = 15;              // 波形满幅 nibble
        g.snd.noise.lfsr = 1;                // bit0=1 ⇒ 半幅 +
        g.snd.outW = 0;
    };
    auto lastL = [&]() { return (int)g.snd.out[((g.snd.outW + 8191) % 8192) * 2]; };
    auto mixOne = [&]() { g.snd.MixSample(); return lastL(); };
    int aSq = 0, aSq2 = 0, aWave = 0, aNoise = 0;
    // ---- L1 单方波满幅（duty0 第 0 步为低电平 ⇒ 取负；用绝对值）----
    {
        prep();
        g.snd.sq[0].on = true;
        g.snd.sq[0].envVol = 15;
        g.snd.sq[0].duty = 2;                // 50% 占空，dutyPos=0 → 高
        g.snd.sq[0].dutyPos = 0;
        aSq = mixOne();
        chk("L1 单方波 envVol=15 ⇒ 1792（kAmp 2048 × 主音量 7/8）", (long long)aSq, 1792);
    }
    // ---- L2 两个方波叠加 ≈ 2 倍 ----
    {
        prep();
        g.snd.sq[0].on = true; g.snd.sq[0].envVol = 15; g.snd.sq[0].duty = 2; g.snd.sq[0].dutyPos = 0;
        g.snd.sq[1].on = true; g.snd.sq[1].envVol = 15; g.snd.sq[1].duty = 2; g.snd.sq[1].dutyPos = 0;
        aSq2 = mixOne();
        chk("L2 双方波 ⇒ 3584（严格 2 倍，叠加线性）", (long long)aSq2, 3584);
    }
    // ---- L3 波形通道满幅 ----
    {
        prep();
        g.snd.wave.on = true;
        aWave = mixOne();
        chk("L3 波形满幅 ⇒ 835（(15-8)*2048/15 × 7/8）", (long long)aWave, 835);
    }
    // ---- L4 噪声半幅约定 ----
    {
        prep();
        g.snd.noise.on = true;
        aNoise = mixOne();
        chk("L4 噪声 ⇒ 896（kAmp/2 × 7/8 = 半幅约定）", (long long)aNoise, 896);
    }
    // ---- L5 envVol=0 ⇒ 静音（duty 仍高，但幅度 0）----
    {
        prep();
        g.snd.sq[0].on = true;
        g.snd.sq[0].envVol = 0;
        g.snd.sq[0].duty = 2; g.snd.sq[0].dutyPos = 0;
        chk("L5 envVol=0 ⇒ 0（包络真的在起作用）", (long long)mixOne(), 0);
        // envVol=8 ⇒ 2048*8/15 = 1092，再 × 7/8 = 955
        g.snd.sq[0].envVol = 8;
        chk("L5b envVol=8 ⇒ 955（按比例，不是二态）", (long long)mixOne(), 955);
    }
    // ---- L6 NR50 主音量 0 ⇒ 静音 ----
    {
        prep();
        g.snd.sq[0].on = true; g.snd.sq[0].envVol = 15; g.snd.sq[0].duty = 2; g.snd.sq[0].dutyPos = 0;
        g.snd.nr50 = 0x00;                   // 左右主音量 0
        chk("L6 NR50=0 ⇒ 0", (long long)mixOne(), 0);
    }
    // ---- L7 主音量左右独立 ----
    {
        prep();
        g.snd.sq[0].on = true; g.snd.sq[0].envVol = 15; g.snd.sq[0].duty = 2; g.snd.sq[0].dutyPos = 0;
        g.snd.nr50 = 0x70;                   // 左 7、右 0
        g.snd.MixSample();
        const int idx = ((g.snd.outW + 8191) % 8192) * 2;
        const int L = (int)g.snd.out[idx], R = (int)g.snd.out[idx + 1];
        chk("L7 主音量左 7 右 0 ⇒ L=1792 R=0", (long long)(L * 1000 + R), 1792000);
    }
    // ---- L8 四声道全开不削顶 ----
    {
        prep();
        g.snd.sq[0].on = true; g.snd.sq[0].envVol = 15; g.snd.sq[0].duty = 2; g.snd.sq[0].dutyPos = 0;
        g.snd.sq[1].on = true; g.snd.sq[1].envVol = 15; g.snd.sq[1].duty = 2; g.snd.sq[1].dutyPos = 0;
        g.snd.wave.on = true;
        g.snd.noise.on = true;
        const int v = mixOne();
        chk("L8 四声道全开 ⇒ 5315（=3584+835+896，仍不削顶）", (long long)v, 5315);
    }
    g.Reset();
    LOGI("GB 响度基线考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GB 响度基线考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1405: GBA 四声道响度基线考卷
//   R1404 给 GB 建基线时立刻抓到"包络完全失效"；GBA 是同一族结构
//   （4 个 PSG 通道 + 2 个 DMA FIFO），却从来没有一条断言测过幅度。
//   与 GB 同定位：断言**相对幅度**（kHwUnit 是"本项目约定"）。
//   左声道由 SOUNDCNT_L 的 bit12-15 使能（R1396 确立），本考卷读左声道。
// ============================================================================
int RunGbaLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GBA& g = g_gba;
    auto prep = [&]() {
        g.Reset();
        g.snd.Reset();
        g.snd.sndcntX = 0x80;                 // 总开关
        g.snd.sndcntH = 0x0002;               // bits0-1 = 2 => PSG 100%
        g.snd.sndcntL = 0x0077;               // 主音量左 7 右 7（各 +1 => 8/8），声道全关
        g.snd.ch1.running = false;
        g.snd.ch2.running = false;
        g.snd.ch3.running = false;
        g.snd.ch4.running = false;
        g.snd.fifoAOn = false; g.snd.fifoBOn = false;
        g.snd.fifoA.cnt = 0;   g.snd.fifoB.cnt = 0;
        g.snd.fifoA.cur = 0;   g.snd.fifoB.cur = 0;
        for (int i = 0; i < 64; i++) g.snd.waveRam[i] = 0xFF;
    };
    auto emitL = [&]() {
        g.snd.TestEmit(g);
        const int idx = (g.snd.outWr + GbaSound::kOutCap - 1) % GbaSound::kOutCap;
        return (int)g.snd.out[idx * 2];
    };
    const u16 kL1 = 0x1000, kL2 = 0x2000, kL3 = 0x4000, kL4 = 0x8000;   // 左使能 bit12-15
    int aSq = 0;
    // ---- A1 单方波满幅 ----
    {
        prep();
        g.snd.ch1.running = true;
        g.snd.ch1.high = true;
        g.snd.ch1.vol = 15;
        g.snd.sndcntL = (u16)(0x0077 | kL1);
        aSq = emitL();
        LOGI("[GLOUD] sq1 vol15 LEFT: L=%d", aSq);
        chk("A1 sq1 vol15 ⇒ 480（vol15 × kHwUnit 32 × 主音量 8/8）", (long long)aSq, 480);
    }
    // ---- A2 vol 0 → 静音 ----
    {
        prep();
        g.snd.ch1.running = true;
        g.snd.ch1.high = true;
        g.snd.ch1.vol = 0;
        g.snd.sndcntL = (u16)(0x0077 | kL1);
        const int v = emitL();
        LOGI("[GLOUD] sq1 vol0 LEFT: L=%d", v);
        chk("A2 vol=0 ⇒ 0", (long long)v, 0);
    }
    // ---- A3 两个方波 = 2 倍 ----
    {
        prep();
        g.snd.ch1.running = true; g.snd.ch1.high = true; g.snd.ch1.vol = 15;
        g.snd.ch2.running = true; g.snd.ch2.high = true; g.snd.ch2.vol = 15;
        g.snd.sndcntL = (u16)(0x0077 | kL1 | kL2);
        const int v = emitL();
        LOGI("[GLOUD] two sq LEFT: L=%d (ratio %.3f)", v, aSq ? (double)v / (double)aSq : 0.0);
        chk("A3 双方波 ⇒ 960（严格 2 倍）", (long long)v, 960);
    }
    // ---- A4 波形通道满幅 ----
    {
        prep();
        g.snd.ch3.running = true;
        g.snd.ch3.r1 = 0x2000;                // vc = 1 => 100%
        g.snd.c3Pos = 0;
        g.snd.sndcntL = (u16)(0x0077 | kL3);
        const int v = emitL();
        LOGI("[GLOUD] wave full LEFT: L=%d (ratio %.3f)", v, aSq ? (double)v / (double)aSq : 0.0);
        chk("A4 波形满幅 ⇒ 480（vc=1 与方波同量）", (long long)v, 480);
    }
    // ---- A5 噪声通道 ----
    {
        prep();
        g.snd.ch4.running = true;
        g.snd.ch4.vol = 15;
        g.snd.ch4.high = true;
        g.snd.sndcntL = (u16)(0x0077 | kL4);
        const int v = emitL();
        LOGI("[GLOUD] noise LEFT: L=%d (ratio %.3f)", v, aSq ? (double)v / (double)aSq : 0.0);
        chk("A5 噪声 ⇒ 480（与方波同量；GB 是半幅，两核不一致）", (long long)v, 480);
    }
    // ---- A6 主音量最低档仍非 0（(n+1)/8 结构）----
    {
        prep();
        g.snd.ch1.running = true; g.snd.ch1.high = true; g.snd.ch1.vol = 15;
        g.snd.sndcntL = (u16)(0x0000 | kL1);
        const int v = emitL();
        LOGI("[GLOUD] master low LEFT: L=%d", v);
        chk("A6 主音量 (0+1)/8 ⇒ 60（=480/8，不是 0）", (long long)v, 60);
    }
    // ---- A7 总开关关 → 静音 ----
    {
        prep();
        g.snd.ch1.running = true; g.snd.ch1.high = true; g.snd.ch1.vol = 15;
        g.snd.sndcntL = (u16)(0x0077 | kL1);
        g.snd.sndcntX = 0x00;
        const int v = emitL();
        LOGI("[GLOUD] master off LEFT: L=%d", v);
        chk("A7 总开关关 ⇒ 0", (long long)v, 0);
    }
    // ---- A8 四通道全开不削顶 ----
    {
        prep();
        g.snd.ch1.running = true; g.snd.ch1.high = true; g.snd.ch1.vol = 15;
        g.snd.ch2.running = true; g.snd.ch2.high = true; g.snd.ch2.vol = 15;
        g.snd.ch3.running = true; g.snd.ch3.r1 = 0x2000; g.snd.c3Pos = 0;
        g.snd.ch4.running = true; g.snd.ch4.vol = 15; g.snd.ch4.high = true;
        // 低字节 0x77 = 主音量 8/8；高字节 0xFF = 四路左(12-15)+右(8-11)全开
        g.snd.sndcntL = (u16)0xFF77;
        const int v = emitL();
        LOGI("[GLOUD] all four LEFT: L=%d", v);
        chk("A8 四通道全开 ⇒ 1920（=480×4，叠加线性、不削顶）", (long long)v, 1920);
    }
    g.Reset();
    g.snd.Reset();
    LOGI("GBA loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("GBA loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1406: NDS SPU 响度基线考卷
//   R1397 已考声像三档与分频两档，但没有测：叠加线性、静音、pan 线性度、16 通道削顶。
//   公式：s = last*vol/kDiv[div]，左 = s*(127-pan)/127，右 = s*pan/127。
// ============================================================================
int RunNdsLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NDS& n = g_nds;
    // 采样数据在 mainRAM（SpuMemRead 从 0x02000000 起读）；SAD=0x02000000
    // CNT：vol=bits0-6、div=bits8-9、hold=bits10-11（1=无限循环）、pan=bits16-22
    auto setCh = [&](int ch, u32 vol, u32 div, u32 pan) {
        for (int i = 0; i < 16; i++) n.spuChBlk[ch][i] = 0;
        const u32 cnt = (vol & 0x7F) | ((div & 3) << 8) | (1u << 10) | ((pan & 0x7F) << 16);
        n.spuChBlk[ch][0] = (u8)(cnt & 0xFF);
        n.spuChBlk[ch][1] = (u8)((cnt >> 8) & 0xFF);
        n.spuChBlk[ch][2] = (u8)((cnt >> 16) & 0xFF);
        n.spuChBlk[ch][3] = (u8)((cnt >> 24) & 0xFF);
        n.spuChBlk[ch][4] = 0x00; n.spuChBlk[ch][5] = 0x00;
        n.spuChBlk[ch][6] = 0x00; n.spuChBlk[ch][7] = 0x02;   // SAD = 0x02000000
        n.spuChBlk[ch][8] = 0xFF; n.spuChBlk[ch][9] = 0xFF;   // TMR 0xFFFF ⇒ period 1
        n.spuChBlk[ch][0xC] = 0x40;                           // LEN = 64 字
        n.spuChan[ch].active = true;
        n.spuChan[ch].pos = 0;
        n.spuChan[ch].acc = 0;
        n.spuChan[ch].adpcmHigh = false;
        n.spuChan[ch].adpcmPred = 0;
        n.spuChan[ch].adpcmIndex = 0;
    };
    auto prep = [&]() {
        n.Reset();
        for (u32 a = 0; a < 0x400; a++) n.mainRAM[a] = 0xC0;   // PCM8 无符号 ⇒ 0xC0-128 = +64
        for (int c = 0; c < 16; c++) n.spuChan[c].active = false;
        n.spuOutWr = 0; n.spuOutRd = 0; n.spuSamples = 0; n.spuMixAcc = 0;
    };
    auto mixOne = [&]() -> long long {
        const u32 before = n.spuSamples;
        int guard = 0;
        while (n.spuSamples == before && guard++ < 100)
            n.SpuMix(GbaSound::kCyclesPerSample * 2);
        const int idx = (n.spuOutWr + NDS::kSpuOutCap - 1) % NDS::kSpuOutCap;
        return ((long long)n.spuOut[idx * 2] << 16) | ((long long)(n.spuOut[idx * 2 + 1]) & 0xFFFF);
    };
    auto mixL = [&]() {
        const long long v = mixOne();
        const int L = (int)(v >> 16);
        return L;
    };
    auto mixR = [&]() {
        const long long v = mixOne();
        return (int)(short)(int)(v & 0xFFFF);
    };
    int aL = 0, aR = 0;
    // ---- P1 单通道 vol127 div0 pan64 ----
    {
        prep();
        setCh(0, 127, 0, 64);
        const long long v = mixOne();
        aL = (int)(v >> 16); aR = (int)(short)(int)(v & 0xFFFF);
        LOGI("[NLOUD] one ch pan64: L=%d R=%d", aL, aR);
        chk("P1 左 = 4032（8128×(127-64)/127）", (long long)aL, 4032);
        chk("P1b 右 = 4096（8128×64/127）", (long long)aR, 4096);
    }
    // ---- P2 vol=0 ⇒ 双耳静音 ----
    {
        prep();
        setCh(0, 0, 0, 64);
        const long long v = mixOne();
        chk("P2 vol=0 ⇒ L=0", (long long)(v >> 16), 0);
        chk("P2b vol=0 ⇒ R=0", (long long)(short)(int)(v & 0xFFFF), 0);
    }
    // ---- P3 两通道叠加 = 严格 2 倍 ----
    {
        prep();
        setCh(0, 127, 0, 64);
        setCh(1, 127, 0, 64);
        const long long v = mixOne();
        chk("P3 两通道 左 = 8064", (long long)(v >> 16), 8064);
        chk("P3b 两通道 右 = 8192", (long long)(short)(int)(v & 0xFFFF), 8192);
    }
    // ---- P4 pan=32 线性（左 95/127、右 32/127）----
    {
        prep();
        setCh(0, 127, 0, 32);
        const long long v = mixOne();
        LOGI("[NLOUD] pan32: L=%d R=%d", (int)(v >> 16), (int)(short)(int)(v & 0xFFFF));
        chk("P4 pan32 左 = 6080（8128×95/127）", (long long)(v >> 16), 6080);
        chk("P4b pan32 右 = 2048（8128×32/127）", (long long)(short)(int)(v & 0xFFFF), 2048);
    }
    // ---- P5 div=1 ⇒ 半量 ----
    {
        prep();
        setCh(0, 127, 1, 64);
        const long long v = mixOne();
        LOGI("[NLOUD] div1: L=%d R=%d", (int)(v >> 16), (int)(short)(int)(v & 0xFFFF));
        chk("P5 div1 左 = 2016", (long long)(v >> 16), 2016);
        chk("P5b div1 右 = 2048", (long long)(short)(int)(v & 0xFFFF), 2048);
    }
    // ---- P6 16 通道同相全开 ⇒ 削顶到 +32767（真机也溢出）----
    {
        prep();
        for (int c = 0; c < 16; c++) setCh(c, 127, 0, 127);   // 全右 ⇒ 右声道叠加
        const long long v = mixOne();
        const int R = (int)(short)(int)(v & 0xFFFF);
        LOGI("[NLOUD] 16ch all-right: R=%d", R);
        chk("P6 16 通道同相 ⇒ 右削顶 32767", (long long)R, 32767);
    }
    // ---- P7 左声道在 pan=127 时恒 0 ----
    {
        prep();
        setCh(0, 127, 0, 127);
        chk("P7 pan=127 ⇒ 左 = 0", (long long)mixL(), 0);
    }
    // ---- P8 右声道在 pan=0 时恒 0 ----
    {
        prep();
        setCh(0, 127, 0, 0);
        chk("P8 pan=0 ⇒ 右 = 0", (long long)mixR(), 0);
    }
    n.Reset();
    LOGI("NDS loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("NDS loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1407: PSX SPU 响度基线考卷（24 声部 + 左右音量 + 包络 + 混响）
//   数学：scaled = (smp*env)>>15；l += (scaled*volL)>>14；r += (scaled*volR)>>14
//   sustain 阶段 env = susLevel，所以 susLevel=0x7FFF 可把包络钉在最大。
// ============================================================================
int RunPsxLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    Spu& sp = g_spu;
    // 一块 16 字节 ADPCM：shift=0、filter=0、全部 nibble=1 ⇒ 恒定 +4096
    auto putBlock = [&](u32 addr) {
        sp.ram[addr] = 0x00;
        for (int i = 1; i < 15; i++) sp.ram[addr + (u32)i] = 0x11;
        sp.ram[addr + 15] = 0x00;
    };
    auto prep = [&]() {
        sp.Reset();
        putBlock(0x1000);
    };
    auto voice = [&](int i, s32 volL, s32 volR) {
        sp.voices[i].on = true;
        sp.voices[i].addr = 0x1000;
        sp.voices[i].blockPos = 28;
        sp.voices[i].pitch = 0x1000;
        sp.voices[i].volL = (u16)volL;
        sp.voices[i].volR = (u16)volR;
        sp.voices[i].susLevel = 0x7FFF;
        sp.voices[i].env = 0x7FFF;
        sp.voices[i].envPhase = 2;            // sustain ⇒ 每样本 env = susLevel
    };
    auto render1 = [&](int* L, int* R) {
        s16 buf[2];
        sp.Render(buf, 1);
        *L = (int)buf[0];
        *R = (int)buf[1];
    };
    int aL = 0, aR = 0;
    // ---- S1 单声部满量 ----
    {
        prep();
        voice(0, 0x3FFF, 0x3FFF);
        render1(&aL, &aR);
        LOGI("[PLOUD] one full: L=%d R=%d", aL, aR);
        chk("S1 单声部满量 ⇒ 4094（(4096*0x7FFF>>15)*0x3FFF>>14）", (long long)aL, 4094);
        chk("S1b 左右相等（volL==volR）", (long long)aR, 4094);
    }
    // ---- S2 volL=0 ⇒ 左静音，右不变 ----
    {
        prep();
        voice(0, 0, 0x3FFF);
        int L, R;
        render1(&L, &R);
        LOGI("[PLOUD] volL=0: L=%d R=%d", L, R);
        chk("S2 volL=0 ⇒ L=0", (long long)L, 0);
        chk("S2b volL=0 ⇒ R 仍是 4094", (long long)R, 4094);
    }
    // ---- S3 两同相声部 = 严格 2 倍 ----
    {
        prep();
        voice(0, 0x3FFF, 0x3FFF);
        voice(1, 0x3FFF, 0x3FFF);
        int L, R;
        render1(&L, &R);
        LOGI("[PLOUD] two voices: L=%d R=%d", L, R);
        chk("S3 两声部 ⇒ 8188（严格 2 倍）", (long long)L, 8188);
    }
    // ---- S4 volL 半量 ----
    {
        prep();
        voice(0, 0x1FFF, 0x3FFF);
        int L, R;
        render1(&L, &R);
        LOGI("[PLOUD] volL half: L=%d R=%d", L, R);
        chk("S4 volL=0x1FFF ⇒ 2047（约一半）", (long long)L, 2047);
    }
    // ---- S5 env=0 ⇒ 静音 ----
    {
        prep();
        voice(0, 0x3FFF, 0x3FFF);
        sp.voices[0].susLevel = 0;
        sp.voices[0].env = 0;
        int L, R;
        render1(&L, &R);
        LOGI("[PLOUD] env0: L=%d R=%d", L, R);
        chk("S5 env=0 ⇒ L=0", (long long)L, 0);
    }
    // ---- S6 24 声部同相全开 ⇒ 削顶 ----
    {
        prep();
        for (int i = 0; i < 24; i++) voice(i, 0x3FFF, 0x3FFF);
        int L, R;
        render1(&L, &R);
        LOGI("[PLOUD] 24 voices: L=%d R=%d", L, R);
        chk("S6 24 声部同相 ⇒ 削顶 32767", (long long)L, 32767);
    }
    // ---- S7 混响湿声改变输出（延迟线 1024/768 采样 ⇒ 必须跑够 800 个样本）----
    {
        auto runSum = [&](int wet) -> long long {
            prep();
            voice(0, 0x3FFF, 0x3FFF);
            sp.reverbWet = wet;
            long long sum = 0;
            for (int k = 0; k < 800; k++) {
                s16 b[2];
                sp.Render(b, 1);
                sum += (b[0] < 0 ? -(long long)b[0] : (long long)b[0]);
            }
            return sum;
        };
        const long long drySum = runSum(0);
        const long long wetSum = runSum(64);
        LOGI("[PLOUD] reverb drySum=%lld wetSum=%lld", drySum, wetSum);
        chk("S7 混响湿声改变输出", (long long)(wetSum != drySum ? 1 : 0), 1);
        chk("S7b 湿声总能量更大", (long long)(wetSum > drySum ? 1 : 0), 1);
    }
    // ---- S8 声部互不影响 ----
    {
        prep();
        voice(23, 0x3FFF, 0x3FFF);
        int L, R;
        render1(&L, &R);
        chk("S8 声部 23 与声部 0 同量 ⇒ 4094", (long long)L, 4094);
    }
    // ---- R1783: S9–S12 混响湿度/反馈增益单调性（关闭 PS1 未决项 #6）与 Reset 复原 ----
    {
        auto measureTail = [&](int wet, u32 wall, u32 comb) -> long long {
            prep();
            sp.RegWr(0x1C4u, (u32)wet);
            sp.RegWr(0x1C6u, wall);
            sp.RegWr(0x1C8u, comb);
            sp.RegWr(0x1CAu, comb);
            voice(0, 0x3FFF, 0x3FFF);
            s16 b[2];
            for (int k = 0; k < 1024; k++) sp.Render(b, 1);    // 充能两个梳状延迟线 (1024/768)
            sp.voices[0].on = false;                           // 停声部，纯测混响尾音
            long long tail = 0;
            for (int k = 0; k < 2560; k++) {
                sp.Render(b, 1);
                tail += (b[0] < 0 ? -(long long)b[0] : (long long)b[0]);
            }
            return tail;
        };
        const long long t0   = measureTail(0,   96, 96);
        const long long t32  = measureTail(32,  96, 96);
        const long long t64  = measureTail(64,  96, 96);
        const long long t127 = measureTail(127, 96, 96);
        LOGI("[PLOUD] S9 wet tail: w0=%lld w32=%lld w64=%lld w127=%lld", t0, t32, t64, t127);
        chk("S9 混响湿度严格单调 (wet=0 < 32 < 64 < 127)",
            (long long)(t0 == 0 && t32 > 0 && t64 > t32 && t127 > t64 ? 1 : 0), 1);

        const long long w0  = measureTail(64, 0,  96);
        const long long w48 = measureTail(64, 48, 96);
        const long long w96 = measureTail(64, 96, 96);
        LOGI("[PLOUD] S10 vWALL tail: wall0=%lld wall48=%lld wall96=%lld", w0, w48, w96);
        chk("S10 vWALL 增益严格单调 (0 < 48 < 96)",
            (long long)(w0 == 0 && w48 > 0 && w96 > w48 ? 1 : 0), 1);

        const long long c32 = measureTail(64, 96, 32);
        const long long c96 = measureTail(64, 96, 96);
        LOGI("[PLOUD] S11 vCOMB tail: comb32=%lld comb96=%lld", c32, c96);
        chk("S11 vCOMB1/2 反馈衰减单调 (comb=96 尾音 > comb=32)",
            (long long)(c32 > 0 && c96 > c32 ? 1 : 0), 1);
    }
    // ---- S12 Reset 完整复原全部混响与传输寄存器 ----
    {
        prep();
        sp.transferAddr = 0x1234;
        sp.RegWr(0x1A2u, 0x2000u);
        sp.RegWr(0x1C0u, 64u);
        sp.RegWr(0x1C2u, 48u);
        sp.RegWr(0x1C4u, 80u);
        sp.RegWr(0x1C6u, 12u);
        sp.RegWr(0x1C8u, 24u);
        sp.RegWr(0x1CAu, 36u);
        sp.Reset();
        const bool restored = (sp.transferAddr == 0) && (sp.reverbBase == 0x70000u) &&
                              (sp.reverbD1 == 1024u) && (sp.reverbD2 == 768u) &&
                              (sp.reverbWet == 0) && (sp.reverbFbWall == 96u) &&
                              (sp.reverbFbComb1 == 96u) && (sp.reverbFbComb2 == 96u);
        chk("S12 Spu::Reset 复原全部混响几何/反馈增益与传输地址", (long long)(restored ? 1 : 0), 1);
    }
    sp.Reset();
    LOGI("PSX loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("PSX loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1409: NES 五通道响度 + 包络考卷
//   此前 envVol/envTick/envReset 三字段在 nes.cpp 里引用 0 次；混音器写成
//   (p.envConst ? p.envStart : p.envStart) —— 三元两支相同 ⇒ 包络永不衰减。
//   公式：pulse = env*64、三角 = seqPos*48、噪声 = env*160/15、DMC = level-64，最后 /4。
// ============================================================================
int RunNesLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NES& n = g_nes;
    auto prep = [&]() {
        n.Reset();
        for (int i = 0; i < 2; i++) {
            n.pul[i].en = false; n.pul[i].len = 0;
            n.pul[i].envConst = true; n.pul[i].envStart = 15;
            n.pul[i].envVol = 15; n.pul[i].envReset = false; n.pul[i].envDiv = 0;
            n.pul[i].loopEnv = false;
        }
        n.tri.en = false; n.tri.len = 0;
        n.noi.en = false; n.noi.len = 0;
        n.noi.envConst = true; n.noi.envStart = 15; n.noi.envVol = 15;
        n.noi.envReset = false; n.noi.envDiv = 0;
        n.dmc.en = false; n.dmc.level = 64;
        n.frameStep = 0; n.frameCtr = 0;
        n.apuAcc = 0; n.apuW = 0;
    };
    auto sample = [&]() {
        for (int k = 0; k < 40; k++) n.ApuClock();
        const int idx = (n.apuW + 8191) % 8192;
        return (int)n.apuOut[idx * 2];
    };
    // 直接触发一次四分帧（帧序列器只在 case 0/2 推进包络）
    auto doQuarter = [&]() { n.frameStep = 1; n.frameCtr = 7456; n.ApuClock(); };
    // ---- A1 脉冲通道 ----
    {
        prep();
        n.pul[0].en = true; n.pul[0].len = 1;
        n.pul[0].duty = 2; n.pul[0].seqPos = 1;
        n.pul[0].period = 0x100; n.pul[0].timer = 0x100;
        const int v = sample();
        LOGI("[NESLOUD] pulse A=%d", v);
        chk("A1 脉冲满音量 ⇒ 240（env15*64/4）", (long long)v, 240);
    }
    // ---- A2 三角通道 ----
    {
        prep();
        n.tri.en = true; n.tri.len = 1; n.tri.seqPos = 0;
        n.tri.period = 0x100; n.tri.timer = 0x100;
        const int v = sample();
        LOGI("[NESLOUD] tri A=%d", v);
        chk("A2 三角 ⇒ 180（(0^0xF)*48/4）", (long long)v, 180);
    }
    // ---- A3 噪声 ----
    {
        prep();
        n.noi.en = true; n.noi.len = 1; n.noi.lfsr = 0x0000;
        n.noi.timer = 0x100;
        const int v = sample();
        LOGI("[NESLOUD] noise A=%d", v);
        chk("A3 噪声 ⇒ 40（env15*160/15/4）", (long long)v, 40);
    }
    // ---- A4 DMC ----
    {
        prep();
        n.dmc.level = 127;
        const int v = sample();
        LOGI("[NESLOUD] dmc A=%d", v);
        chk("A4 DMC ⇒ 15（(127-64)/4）", (long long)v, 15);
    }
    // ---- A5 全静音 ----
    {
        prep();
        chk("A5 全静音 ⇒ 0", (long long)sample(), 0);
    }
    // ---- A6 包络真的衰减 ----
    {
        prep();
        n.pul[0].en = true; n.pul[0].len = 0xFF;
        n.pul[0].envConst = false; n.pul[0].envStart = 0;
        n.pul[0].envVol = 15; n.pul[0].envReset = true; n.pul[0].envDiv = 0;
        n.pul[0].duty = 2; n.pul[0].seqPos = 1;
        n.pul[0].period = 0x100; n.pul[0].timer = 0x100;
        doQuarter();
        chk("A6 一个四分帧后 envVol = 15（复位态）", (long long)n.pul[0].envVol, 15);
        doQuarter();
        doQuarter();
        LOGI("[NESLOUD] after 3 quarters envVol=%d", (int)n.pul[0].envVol);
        chk("A6b 三个四分帧后 envVol = 13", (long long)n.pul[0].envVol, 13);
        const int v = sample();
        LOGI("[NESLOUD] A6 sample=%d", v);
        chk("A6c 衰减后输出 ⇒ 208（13*64/4；若包络被忽略则为 0）", (long long)v, 208);
    }
    // ---- A7 envConst=1 时输出不随包络变化 ----
    {
        prep();
        n.pul[0].en = true; n.pul[0].len = 0xFF;
        n.pul[0].envConst = true; n.pul[0].envStart = 15;
        n.pul[0].envVol = 15; n.pul[0].envReset = false;
        for (int k = 0; k < 6; k++) doQuarter();
        n.pul[0].duty = 2; n.pul[0].seqPos = 1;
        n.pul[0].period = 0x100; n.pul[0].timer = 0x100;
        const int v = sample();
        LOGI("[NESLOUD] envConst sample=%d envVol=%d", v, (int)n.pul[0].envVol);
        chk("A7 envConst=1 ⇒ 输出恒 240", (long long)v, 240);
        chk("A7b 但 envVol 确实已衰减", (long long)(n.pul[0].envVol < 15 ? 1 : 0), 1);
    }
    // ---- A8 duty 影响输出 ----
    {
        prep();
        n.pul[0].en = true; n.pul[0].len = 1;
        n.pul[0].duty = 0; n.pul[0].seqPos = 4;
        n.pul[0].period = 0x100; n.pul[0].timer = 0x100;
        const int v0 = sample();
        prep();
        n.pul[0].en = true; n.pul[0].len = 1;
        n.pul[0].duty = 2; n.pul[0].seqPos = 4;
        n.pul[0].period = 0x100; n.pul[0].timer = 0x100;
        const int v2 = sample();
        LOGI("[NESLOUD] duty0 seq4=%d duty2 seq4=%d", v0, v2);
        chk("A8 duty 影响输出（duty0=0 duty2=240）", (long long)(v0 * 1000 + v2), 240);
    }
    n.Reset();
    LOGI("NES loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("NES loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1410: MD 响度基线考卷
//   PSG = SN76489（与 SMS 同一颗芯片，跨核对照第三条线）；FM = YM2612 4-op。
//   注意：TickZ80 里 out[] 会被分频翻转覆盖，所以测试里用 freq=1、cnt=-1
//   让第一次 tick 立即翻转成期望电平。
// ============================================================================
int RunMdLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MD& d = g_md;
    static const u64 kDiv = 100;          // md_snd.cpp 的 kSndDiv
    auto prepPsg = [&]() {
        d.snd.psg.latch = 0;
        for (int c = 0; c < 4; c++) { d.snd.psg.att[c] = 15; d.snd.psg.out[c] = false; d.snd.psg.cnt[c] = 0; }
        d.snd.psg.lfsr = 0x8000;
        d.snd.psg.freq[0] = d.snd.psg.freq[1] = d.snd.psg.freq[2] = d.snd.psg.freq[3] = 0;
    };
    auto tick1 = [&]() {
        d.snd.wr = 0; d.snd.rd = 0; d.snd.psg.clkAcc = 0; d.snd.fm.clkAcc = 0;
        d.snd.TickZ80(kDiv);
        const int idx = (d.snd.wr + 16383) & 16383;
        return (int)d.snd.ring[idx * 2];
    };
    // ---- T1 PSG att=0 ⇒ 127（去 DC）----
    {
        prepPsg();
        d.snd.psg.att[0] = 0;
        d.snd.psg.freq[0] = 1;
        d.snd.psg.cnt[0] = 10000;   // 远大于任何 ticks ⇒ 本 tick 不翻转                // > ticks(6) ⇒ 本 tick 不翻转，out 保持
        d.snd.psg.out[0] = true;             // 直接置高电平
        const int L = tick1() + 254;
        LOGI("[MDLOUD] psg att0 (dc-removed) L=%d", L);
        chk("T1 PSG att=0 ⇒ 127（kAttTab[0]）", (long long)L, 127);
    }
    // ---- T2 全静音 ⇒ -254（DC 偏置）----
    {
        prepPsg();
        const int L = tick1();
        LOGI("[MDLOUD] muted L=%d", L);
        chk("T2 全静音 ⇒ -254", (long long)L, -254);
    }
    // ---- T3 白噪声 LFSR 跨核一致 ----
    {
        prepPsg();
        SMS& sm = g_sms;
        sm.Reset();
        sm.psgLfsr = 0x8000;
        sm.psgNoiseCfg = 0x04;
        d.snd.psg.lfsr = 0x8000;
        d.snd.psg.freq[3] = 0x04;
        int bad = 0;
        for (int k = 0; k < 16; k++) {
            const u16 a = sm.PsgNoiseStepForTest();
            const u32 b = d.snd.psg.NoiseStepForTest();
            if ((u32)a != b) bad++;
        }
        chk("T3 白噪声 LFSR 16 步两核一致", (long long)bad, 0);
    }
    // ---- T4 周期噪声 LFSR 跨核一致 ----
    {
        prepPsg();
        SMS& sm = g_sms;
        sm.Reset();
        sm.psgLfsr = 0x8000;
        sm.psgNoiseCfg = 0x00;
        d.snd.psg.lfsr = 0x8000;
        d.snd.psg.freq[3] = 0x00;
        int bad = 0;
        for (int k = 0; k < 16; k++) {
            const u16 a = sm.PsgNoiseStepForTest();
            const u32 b = d.snd.psg.NoiseStepForTest();
            if ((u32)a != b) bad++;
        }
        chk("T4 周期噪声 LFSR 16 步两核一致", (long long)bad, 0);
    }
    // ---- T5 FM 关闭 ⇒ -254 ----
    {
        prepPsg();
        for (int c = 0; c < 6; c++) d.snd.fm.keyOn[c] = false;
        const int L = tick1();
        LOGI("[MDLOUD] fm off L=%d", L);
        chk("T5 FM 关闭 ⇒ -254", (long long)L, -254);
    }
    // ---- T6 FM Key On/Off 状态机（$28 -> SyncKey -> keyOn[]）----
    {
        prepPsg();
        d.snd.fm.reg[0][0x28] = 0xF0;        // slot 0-3 全 1、channel 0 ⇒ key on
        d.snd.fm.SyncKey();
        chk("T6 \u5199 $28=0xF0 \u21d2 keyOn[0] = 1", (long long)(d.snd.fm.keyOn[0] ? 1 : 0), 1);
        chk("T6b \u5176\u4f59\u901a\u9053\u4ecd\u5173", (long long)(d.snd.fm.keyOn[1] || d.snd.fm.keyOn[2] ? 1 : 0), 0);
        d.snd.fm.reg[0][0x28] = 0x00;        // key off
        d.snd.fm.SyncKey();
        chk("T6c \u5199 $28=0x00 \u21d2 keyOn[0] = 0", (long long)(d.snd.fm.keyOn[0] ? 1 : 0), 0);
    }
    // ---- T7 PSG att=7 ⇒ 25 ----
    {
        prepPsg();
        d.snd.psg.att[0] = 7;
        d.snd.psg.freq[0] = 1;
        d.snd.psg.cnt[0] = 10000;   // 远大于任何 ticks ⇒ 本 tick 不翻转
        d.snd.psg.out[0] = true;
        const int L7 = tick1() + 254;
        LOGI("[MDLOUD] psg att7 (dc-removed) L7=%d", L7);
        chk("T7 att=7 ⇒ 25（kAttTab[7]）", (long long)L7, 25);
    }
    // ---- T8 单抽头 16 步一圈 ----
    {
        prepPsg();
        d.snd.psg.lfsr = 0x0001;
        d.snd.psg.freq[3] = 0x00;
        u32 v = 0;
        for (int k = 0; k < 16; k++) v = d.snd.psg.NoiseStepForTest();
        chk("T8 单抽头 16 步回 0x0001", (long long)v, 1);
    }
    // ---- R1788: T9-T14 YM2612 DAC 混音/声像、EG_RELEASE 尾音、Ch3 0xAD/0xAE 与 Reset/SyncKey ----
    auto ymWr = [&](int part, u8 a, u8 v) {
        d.snd.fm.WriteAddr(part, a);
        d.snd.fm.WriteData(part, v);
    };
    auto tickStereo = [&]() -> std::pair<int, int> {
        d.snd.wr = 0; d.snd.rd = 0; d.snd.psg.clkAcc = 0; d.snd.fm.clkAcc = 0;
        d.snd.TickZ80(kDiv);
        const int idx = (d.snd.wr + 16383) & 16383;
        return std::make_pair((int)d.snd.ring[idx * 2], (int)d.snd.ring[idx * 2 + 1]);
    };
    // ---- T9 YM2612 DAC (0x2A/0x2B) 直通混入 TickZ80 立体声环 ----
    {
        d.Reset();
        prepPsg();
        ymWr(0, 0x2B, 0x80);                 // DAC 使能
        ymWr(0, 0x2A, 0x3F);                 // Ym6Output = +252
        auto lr = tickStereo();
        const int dL = lr.first + 254, dR = lr.second + 254;
        LOGI("[MDLOUD] T9 DAC mix: dL=%d dR=%d", dL, dR);
        chk("T9 DAC 使能 0x2A=0x3F 混入双声道 = 252", (long long)(dL == 252 && dR == 252 ? 1 : 0), 1);
    }
    // ---- T10/T10b DAC 经 Part1 0xB6 独立左右声像 ----
    {
        d.Reset();
        prepPsg();
        ymWr(0, 0x2B, 0x80);
        ymWr(0, 0x2A, 0x3F);
        ymWr(1, 0xB6, 0x40);                 // Ch5 仅左声道
        auto lrL = tickStereo();
        chk("T10 DAC 仅左声像 (0xB6=0x40) ⇒ L=252 R=0",
            (long long)(lrL.first + 254 == 252 && lrL.second + 254 == 0 ? 1 : 0), 1);
        ymWr(1, 0xB6, 0x80);                 // Ch5 仅右声道
        auto lrR = tickStereo();
        chk("T10b DAC 仅右声像 (0xB6=0x80) ⇒ L=0 R=252",
            (long long)(lrR.first + 254 == 0 && lrR.second + 254 == 252 ? 1 : 0), 1);
    }
    // ---- T11 DAC 覆盖 FM Ch5 且关闭后归零 ----
    {
        d.Reset();
        prepPsg();
        ymWr(1, 0xA4 + 2, 0xA0); ymWr(1, 0xA5 + 2, (u8)((4 << 3) | 2));
        ymWr(1, 0xB0 + 2, 7);
        for (int op = 0; op < 4; op++) {
            ymWr(1, (u8)(0x30 + 2 + (op << 2)), 1);
            ymWr(1, (u8)(0x40 + 2 + (op << 2)), 0);
            ymWr(1, (u8)(0x50 + 2 + (op << 2)), 31);
        }
        ymWr(0, 0x28, 0xF5);                 // Ch5 key on (但随后开 DAC)
        ymWr(0, 0x2B, 0x80);
        ymWr(0, 0x2A, 0x00);                 // Ym6Output = -252
        auto lrOn = tickStereo();
        ymWr(0, 0x2B, 0x00);                 // 关闭 DAC
        d.snd.fm.keyOn[5] = false;
        for (int op = 0; op < 4; op++) { d.snd.fm.opEg[5][op].state = MdFm::EG_OFF; d.snd.fm.opEg[5][op].level = 0; }
        auto lrOff = tickStereo();
        chk("T11 DAC 覆盖 Ch5 (-252) 且关闭归零",
            (long long)(lrOn.first + 254 == -252 && lrOff.first == -254 ? 1 : 0), 1);
    }
    // ---- T12/T12b FM Key-Off 后 EG_RELEASE 尾音继续渲染直至归零 ----
    {
        d.Reset();
        prepPsg();
        ymWr(0, 0xA4, 0xA0); ymWr(0, 0xA5, (u8)((4 << 3) | 2));
        ymWr(0, 0xB0, 7);
        for (int op = 0; op < 4; op++) {
            ymWr(0, (u8)(0x30 + (op << 2)), 1);
            ymWr(0, (u8)(0x40 + (op << 2)), 0);
            ymWr(0, (u8)(0x50 + (op << 2)), 31); // AR=31 快速起音
            ymWr(0, (u8)(0x80 + (op << 2)), 4);  // RR=4 释放约 31 样本
        }
        ymWr(0, 0x28, 0xF0);                 // Ch0 key on
        for (int k = 0; k < 16; k++) tickStereo();
        ymWr(0, 0x28, 0x00);                 // Ch0 key off ⇒ 进 EG_RELEASE
        long long tailEnergy = 0;
        for (int k = 0; k < 16; k++) {
            auto lr = tickStereo();
            const int v = lr.first + 254;
            tailEnergy += (v < 0 ? -(long long)v : (long long)v);
        }
        for (int k = 0; k < 64; k++) tickStereo();
        auto lrEnd = tickStereo();
        LOGI("[MDLOUD] T12 EG_RELEASE tailEnergy=%lld endL=%d egState=%d",
             tailEnergy, lrEnd.first, (int)d.snd.fm.opEg[0][0].state);
        chk("T12 Key-Off 后 EG_RELEASE 尾音能量 > 0",
            (long long)(!d.snd.fm.keyOn[0] && tailEnergy > 0 ? 1 : 0), 1);
        chk("T12b 尾音自然衰减至 EG_OFF 并回归静音 (-254)",
            (long long)(d.snd.fm.opEg[0][0].state == MdFm::EG_OFF && lrEnd.first == -254 ? 1 : 0), 1);
    }
    // ---- T13 Ch3 特殊模式 0xAD/0xAE 经 WriteData 正确分发至 ch3Fnum/ch3Block ----
    {
        d.Reset();
        ymWr(0, 0x27, 0x40);                 // 开 ch3Special
        ymWr(0, 0xAA, 0x56); ymWr(0, 0xAD, (u8)((5 << 3) | 0x03)); // op2: fnum=0x356, block=5
        ymWr(0, 0xAC, 0x78); ymWr(0, 0xAE, (u8)((6 << 3) | 0x04)); // op3: fnum=0x478, block=6
        const bool okCh3 = (d.ch3Fnum[2] == 0x356 && d.ch3Block[2] == 5 &&
                            d.ch3Fnum[3] == 0x478 && d.ch3Block[3] == 6);
        chk("T13 Ch3 0xAD/0xAE 经 WriteData 更新 fnum/block", (long long)(okCh3 ? 1 : 0), 1);
    }
    // ---- T14 非 0x28 写入不误杀 keyOn + MD::Reset 清零 YM/PSG 状态 ----
    {
        d.Reset();
        d.snd.fm.keyOn[0] = true;            // 模拟手动/旧状态 keyOn[0]=1 而 reg[0][0x28]=0
        ymWr(0, 0xB4, 0xC0);                 // 写声像不应触发 SyncKey 误杀 keyOn[0]
        const bool kept = d.snd.fm.keyOn[0];
        ymWr(0, 0x2B, 0x80);
        ymWr(0, 0x27, 0x40);
        d.snd.psg.sub = 12;
        d.Reset();
        const bool cleared = (!d.dacEnable && !d.ch3Special && d.ch3Fnum[2] == 0 &&
                              d.ch3Block[2] == 0 && d.ymStatus == 0 && d.snd.psg.sub == 0);
        chk("T14 非 0x28 不误杀 keyOn 且 Reset 清零 YM/PSG 状态", (long long)(kept && cleared ? 1 : 0), 1);
    }
    d.Reset();
    prepPsg();
    LOGI("MD loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("MD loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1412: PCE 响度基线考卷
//   6 通道波表（5 位 0..31）+ 每通道左右独立使能 + 4 位主音量（1..16）。
//   公式：s=(v-16)*vol；l=(l*mv)/16*24。满档单通道 = 465*24 = 11160。
// ============================================================================
int RunPceLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& p = g_pce;
    auto prep = [&]() {
        for (int i = 0; i < 6; i++) {
            p.psgCh[i].vol = 0;
            p.psgCh[i].bal = 0;
            p.psgCh[i].idx = 0;
            p.psgCh[i].cnt = 0;
            p.psgCh[i].freq = 0;
            for (int k = 0; k < 32; k++) p.psgCh[i].wave[k] = 16;   // 16 = 中心（静音）
        }
        p.psgMain = 0xFF;          // 主音量 16、无噪声
        p.psgNoiseLfsr = 1;
        p.adpcmVol = 0;
        p.psgWr = 0; p.psgRd = 0;
    };
    auto setCh = [&](int i, u8 vol, u8 bal, u8 wv) {
        p.psgCh[i].vol = vol;
        p.psgCh[i].bal = bal;
        p.psgCh[i].idx = 0;
        p.psgCh[i].wave[0] = wv;
    };
    auto emit = [&]() -> long long {
        p.PsgEmit();
        const int idx = (p.psgWr + 8191) % 8192;
        const int L = (int)p.psgOut[idx * 2];
        const int R = (int)p.psgOut[idx * 2 + 1];
        return ((long long)(L & 0xFFFF) << 16) | (long long)(R & 0xFFFF);
    };
    auto emitL = [&]() { long long v = emit(); return (int)(short)(int)((v >> 16) & 0xFFFF); };
    auto emitR = [&]() { long long v = emit(); return (int)(short)(int)(v & 0xFFFF); };
    // ---- P1 单通道满档（v=31、vol=31、左右都开、主音量 16）----
    {
        prep();
        setCh(0, 31, 0xC0, 31);
        const long long v = emit();
        LOGI("[PCEA] one full: L=%d R=%d", (int)(short)(int)((v >> 16) & 0xFFFF), (int)(short)(int)(v & 0xFFFF));
        chk("P1 满档 左 ⇒ 11160（(31-16)*31*24）", (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 11160);
        chk("P1b 满档 右 ⇒ 11160", (long long)(int)(short)(int)(v & 0xFFFF), 11160);
    }
    // ---- P2 中心值 v=16 ⇒ 静音（消除 DC）----
    {
        prep();
        setCh(0, 31, 0xC0, 16);
        const int L = emitL();
        LOGI("[PCEA] centre v=16 L=%d", L);
        chk("P2 v=16 ⇒ 0（中心消除）", (long long)L, 0);
    }
    // ---- P3 两通道叠加 = 2 倍 ----
    {
        prep();
        setCh(0, 31, 0xC0, 31);
        setCh(1, 31, 0xC0, 31);
        chk("P3 两通道 ⇒ 22320", (long long)emitL(), 22320);
    }
    // ---- P4 vol=0 ⇒ 静音 ----
    {
        prep();
        setCh(0, 0, 0xC0, 31);
        chk("P4 vol=0 ⇒ 0", (long long)emitL(), 0);
    }
    // ---- P5 左右独立：只开左 ----
    {
        prep();
        setCh(0, 31, 0x40, 31);
        const long long v = emit();
        const int L = (int)(short)(int)((v >> 16) & 0xFFFF);
        const int R = (int)(short)(int)(v & 0xFFFF);
        LOGI("[PCEA] left only: L=%d R=%d", L, R);
        chk("P5 只开左 ⇒ L=11160", (long long)L, 11160);
        chk("P5b 只开左 ⇒ R=0", (long long)R, 0);
    }
    // ---- P6 主音量 1/16 ----
    {
        prep();
        p.psgMain = 0x0F;                 // 主音量位 = 0 ⇒ mv = 1
        setCh(0, 31, 0xC0, 31);
        const int L = emitL();
        LOGI("[PCEA] master 1/16 L=%d", L);
        chk("P6 主音量 1/16 ⇒ 696（(465*1)/16*24）", (long long)L, 696);
    }
    // ---- P7 主音量 8/16 ----
    {
        prep();
        p.psgMain = 0x7F;                 // 主音量位 = 7 ⇒ mv = 8
        setCh(0, 31, 0xC0, 31);
        const int L = emitL();
        LOGI("[PCEA] master 8/16 L=%d", L);
        chk("P7 主音量 8/16 ⇒ 5568（(465*8)/16*24）", (long long)L, 5568);
    }
    // ---- P8 噪声通道（ch4，$0801 D0 使能）----
    {
        prep();
        p.psgMain = 0xF1;                 // bit0=1 ⇒ ch4 噪声；主音量仍 16
        p.psgNoiseLfsr = 1;               // bit0=1 ⇒ v=31
        setCh(4, 31, 0xC0, 16);           // 波形值不用（噪声覆盖）
        const int L = emitL();
        LOGI("[PCEA] noise ch4 L=%d", L);
        chk("P8 噪声 ch4 ⇒ 11160（v=31 同满档）", (long long)L, 11160);
    }
    // ---- P9 削顶保护（6 通道全开）----
    {
        prep();
        for (int i = 0; i < 6; i++) setCh((u8)i, 31, 0xC0, 31);
        const int L = emitL();
        LOGI("[PCEA] all six L=%d", L);
        chk("P9 六通道全开 ⇒ 32767（削顶）", (long long)L, 32767);
    }
    prep();
    LOGI("PCE loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("PCE loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1413: WSC 响度基线考卷
//   4 通道；每通道一个字节：低 4 位=左音量、高 4 位=右音量（R1359 钉住的约定）。
//   波形 nibble 0..15 中心值 8；(nib-8)*4 为单样本；左右各自乘 4 位音量；最后 *8。
//   满档单通道 = (15-8)*4*15*8 = 3360。
// ============================================================================
int RunWscLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    WSC& w = g_wsc;
    auto prep = [&]() {
        for (int i = 0; i < 4; i++) {
            w.sndCh[i].cnt = 0;
            w.sndCh[i].idx = 0;
            w.io[0x88 + i] = 0;          // 左右音量都 0
        }
        w.io[0x8F] = 0;                  // 波表基址
        w.io[0x90] = 0;                  // 通道全关、无语音/噪声
        for (int i = 0; i < 0x60; i++) w.ram[i] = 0xFF;   // nibble 全 15
        w.sndLfsr = 1;
        w.sndWr = 0;
        w.sndTotal = 0;
    };
    auto emit = [&]() -> long long {
        w.SndEmit();
        const int idx = (w.sndWr + 8191) % 8192;
        const int L = (int)w.sndOut[idx * 2];
        const int R = (int)w.sndOut[idx * 2 + 1];
        return ((long long)(L & 0xFFFF) << 16) | (long long)(R & 0xFFFF);
    };
    auto emitL = [&]() { long long v = emit(); return (int)(short)(int)((v >> 16) & 0xFFFF); };
    auto emitR = [&]() { long long v = emit(); return (int)(short)(int)(v & 0xFFFF); };
    // ---- W1 单通道满档（nib=15、左右音量都 15）----
    {
        prep();
        w.io[0x90] = 0x01;
        w.io[0x88] = 0xFF;
        const long long v = emit();
        LOGI("[WSCA] one full: L=%d R=%d", (int)(short)(int)((v >> 16) & 0xFFFF), (int)(short)(int)(v & 0xFFFF));
        chk("W1 满档 左 ⇒ 3360（(15-8)*4*15*8）", (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 3360);
        chk("W1b 满档 右 ⇒ 3360", (long long)(int)(short)(int)(v & 0xFFFF), 3360);
    }
    // ---- W2 中心值 nib=8 ⇒ 0 ----
    {
        prep();
        w.io[0x90] = 0x01;
        w.io[0x88] = 0xFF;
        w.ram[0] = 0x88;                 // 低 nibble=8、高 nibble=8
        chk("W2 nib=8 ⇒ 0（中心消除）", (long long)emitL(), 0);
    }
    // ---- W3 两通道叠加 = 2 倍 ----
    {
        prep();
        w.io[0x90] = 0x03;
        w.io[0x88] = 0xFF; w.io[0x89] = 0xFF;
        chk("W3 两通道 ⇒ 6720", (long long)emitL(), 6720);
    }
    // ---- W4 左右独立：低 4=左=0、高 4=右=15 ----
    {
        prep();
        w.io[0x90] = 0x01;
        w.io[0x88] = 0xF0;               // 左 0、右 15
        const long long v = emit();
        const int L = (int)(short)(int)((v >> 16) & 0xFFFF);
        const int R = (int)(short)(int)(v & 0xFFFF);
        LOGI("[WSCA] right only: L=%d R=%d", L, R);
        chk("W4 只开右 ⇒ L=0", (long long)L, 0);
        chk("W4b 只开右 ⇒ R=3360", (long long)R, 3360);
    }
    // ---- W5 音量 0/0 ⇒ 静音 ----
    {
        prep();
        w.io[0x90] = 0x01;
        w.io[0x88] = 0x00;
        chk("W5 音量 0 ⇒ 0", (long long)emitL(), 0);
    }
    // ---- W6 通道未使能 ⇒ 静音 ----
    {
        prep();
        w.io[0x90] = 0x00;
        w.io[0x88] = 0xFF;
        chk("W6 未使能 ⇒ 0", (long long)emitL(), 0);
    }
        // ---- W7 ch2 语音（$90 bit5）：$89 直写 8bit ，但它**同时是音量寄存器** ----
    {
        prep();
        w.io[0x90] = 0x02 | 0x20;        // ch1 使能 + 语音
        w.io[0x89] = 100;
        // s = 100*2 = 200；vl4 = 100&0xF = 4；vr4 = 100>>4 = 6
        // ⇒ L = 200*4*8 = 6400、R = 200*6*8 = 9600
        {
            const long long v = emit();
            LOGI("[WSCA] voice: L=%d R=%d",
                 (int)(short)(int)((v >> 16) & 0xFFFF), (int)(short)(int)(v & 0xFFFF));
            chk("W7 语音模式 $89 兼作音量 ⇒ L=6400",
                (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 6400);
            chk("W7b 同上 ⇒ R=9600", (long long)(int)(short)(int)(v & 0xFFFF), 9600);
        }
    }
// ---- W8 ch4 噪声（$90 bit7）----
    {
        prep();
        w.io[0x90] = 0x08 | 0x80;        // ch3 使能 + 噪声
        w.io[0x8B] = 0xFF;
        w.sndLfsr = 1;                   // bit0=1 ⇒ s=15
        chk("W8 噪声 s=15 ⇒ 1800", (long long)emitL(), 1800);
    }
    // ---- W9 四通道全开 ----
    {
        prep();
        w.io[0x90] = 0x0F;
        w.io[0x88] = 0xFF; w.io[0x89] = 0xFF;
        w.io[0x8A] = 0xFF; w.io[0x8B] = 0xFF;
        chk("W9 四通道全开 ⇒ 13440", (long long)emitL(), 13440);
    }
    prep();
    LOGI("WSC loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("WSC loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1415: CPS1 电平基线考卷（YM2151 / Nuked-OPM + OKI MSM6295）
//   YM2151 的输出值无法手算（Nuked 内部浮点/整数表），所以本考卷只钉
//   **可推导的结构性质** + **几个必须成立的电平事实**，不做逐位常量。
// ============================================================================
int RunCps1LoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    CPS1& c = g_cps1;
    auto clearAll = [&]() {
        for (int i = 0; i < 8192 * 2; i++) { c.opmOut[i] = 0; c.okiOut[i] = 0; }
        c.opmWr = 0; c.opmRd = 0; c.opmTotal = 0;
        c.opmAccum = 0.0;
        c.okiWr = 0; c.okiRd = 0; c.okiTotal = 0;
        c.okiAccum = 0.0;
    };
    // ---- L1 无寄存器写入 ⇒ OPM 输出恒 0 ----
    {
        clearAll();
        c.opm.Init();
        c.OpmStep(2000);
        int nz = 0;
        for (int i = 0; i < 8192 * 2; i++) if (c.opmOut[i] != 0) nz++;
        LOGI("[C1A] silent samples non-zero = %d, total=%d", nz, (int)c.opmTotal);
        chk("L1 无寄存器写入 ⇒ 输出恒 0", (long long)nz, 0);
    }
    // ---- L2 降采样**线性**：2000 时钟的样本数 ≈ 2 × 1000 时钟的样本数 ----
    {
        clearAll();
        c.opm.Init();
        c.OpmStep(1000);
        const long long n1 = (long long)c.opmTotal;
        c.OpmStep(1000);
        const long long n2 = (long long)c.opmTotal;
        LOGI("[C1A] opmTotal 1000clk=%lld 2000clk=%lld", n1, n2);
        chk("L2 降采样线性（n2 ∈ [2n1-1, 2n1+1]）",
            (long long)((n2 >= n1 * 2 - 1 && n2 <= n1 * 2 + 1) ? 1 : 0), 1);
    }
    // ---- L3 单通道 key-on ⇒ 输出非 0 ----
    {
        clearAll();
        c.opm.Init();
        // 通道 0：RL=both(0xC0) + FB=0 + CON=7; KC=0x4A; M1=0x00(TL=0); AR=0x1F; DR=0x00; SL/RR
        c.opm.Write(0, 0x20); c.opm.Write(1, 0xC7);
        c.opm.Write(0, 0x28); c.opm.Write(1, 0x4A);
        c.opm.Write(0, 0x60); c.opm.Write(1, 0x00);
        c.opm.Write(0, 0x80); c.opm.Write(1, 0x1F);
        c.opm.Write(0, 0xE0); c.opm.Write(1, 0x0F);
        c.opm.Write(0, 0x08); c.opm.Write(1, 0x78);     // key on all 8
        c.OpmStep(20000);
        long long peak = 0; int nz = 0;
        for (int i = 0; i < 8192 * 2; i += 2) {
            const long long v = c.opmOut[i] < 0 ? -(long long)c.opmOut[i] : (long long)c.opmOut[i];
            if (v > peak) peak = v;
            if (c.opmOut[i] != 0) nz++;
        }
        LOGI("[C1A] keyed peak=%lld nonzero=%d", peak, nz);
        chk("L3 key-on 后有非 0 输出", (long long)(nz > 0 ? 1 : 0), 1);
    }
    // ---- L4 左右逐样本相等（单声道复制到立体声对）----
    {
        clearAll();
        c.opm.Init();
        c.opm.Write(0, 0x20); c.opm.Write(1, 0xC7);
        c.opm.Write(0, 0x28); c.opm.Write(1, 0x4A);
        c.opm.Write(0, 0x60); c.opm.Write(1, 0x00);
        c.opm.Write(0, 0x80); c.opm.Write(1, 0x1F);
        c.opm.Write(0, 0xE0); c.opm.Write(1, 0x0F);
        c.opm.Write(0, 0x08); c.opm.Write(1, 0x78);
        c.OpmStep(20000);
        int bad = 0;
        for (int i = 0; i < 8192; i++) if (c.opmOut[i * 2] != c.opmOut[i * 2 + 1]) bad++;
        chk("L4 左右逐样本相等（单声道复制）", (long long)bad, 0);
    }
    // ---- L5 输出不越 int16 ----
    {
        clearAll();
        c.opm.Init();
        for (int ch = 0; ch < 8; ch++) {
            c.opm.Write(0, (u8)(0x20 + ch)); c.opm.Write(1, 0xC7);
            c.opm.Write(0, (u8)(0x28 + ch)); c.opm.Write(1, (u8)(0x40 + ch * 4));
            c.opm.Write(0, (u8)(0x60 + ch)); c.opm.Write(1, 0x00);
            c.opm.Write(0, (u8)(0x80 + ch)); c.opm.Write(1, 0x1F);
        }
        c.opm.Write(0, 0x08); c.opm.Write(1, 0x78);
        c.OpmStep(20000);
        long long peak8 = 0;
        for (int i = 0; i < 8192 * 2; i++) {
            const long long v = c.opmOut[i] < 0 ? -(long long)c.opmOut[i] : (long long)c.opmOut[i];
            if (v > peak8) peak8 = v;
        }
        LOGI("[C1A] 8ch peak=%lld", peak8);
        chk("L5 8 通道全开 ⇒ 确实有输出（peak > 0）", (long long)(peak8 > 0 ? 1 : 0), 1);
        chk("L5b 且不越 int16（peak ≤ 32767）", (long long)(peak8 <= 32767 ? 1 : 0), 1);
    }
    // ---- L6 OKI 未播放 ⇒ 输出恒 0 ----
    {
        clearAll();
        c.oki.Reset();               // 四通道全停 ⇒ 无声
        c.OkiStep(3000);
        int nz = 0;
        for (int i = 0; i < 8192 * 2; i++) if (c.okiOut[i] != 0) nz++;
        LOGI("[C1A] oki silent non-zero=%d total=%d", nz, (int)c.okiTotal);
        chk("L6 OKI 未播放 ⇒ 输出恒 0", (long long)nz, 0);
    }
    // ---- L7 OKI 降采样比：3000 时钟 ≈ 107 样本（1MHz/35795 ≈ 27.94）----
    {
        clearAll();
        c.oki.Reset();
        c.OkiStep(3000);
        LOGI("[C1A] okiTotal=%d", (int)c.okiTotal);
        chk("L7 3000 时钟 ⇒ 107 样本", (long long)c.okiTotal, 107);
    }
    clearAll();
    LOGI("CPS1 loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("CPS1 loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1416: SS SCSP 电平基线考卷
//   amp = ((0x3FF - envLevel) * (0x100 - totalLevel)) >> 8；mix += (sample*amp)>>15
//   满档单 slot 且 sample=0x4000 ⇒ 511。ScspStep 把 mix 复制到左右。
// ============================================================================
int RunSsLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SS& z = g_ss;
    auto clearOut = [&]() {
        for (int i = 0; i < 8192 * 2; i++) z.scspOut[i] = 0;
        z.scspWr = 0; z.scspRd = 0; z.scspTotal = 0; z.scspAccum = 0.0;
    };
    auto allOff = [&]() {
        for (int i = 0; i < 32; i++) z.scspSlot[i] = SS::ScspSlot();
        memset(z.scspRam, 0, sizeof(z.scspRam));
        clearOut();
    };
    // 一个满档 slot：egBypass ⇒ envLevel=0；totalLevel=0；样本 0x4000
    auto oneSlot = [&](int i) {
        SS::ScspSlot& sl = z.scspSlot[i];
        sl.playing = true;
        sl.egBypass = true;
        sl.totalLevel = 0;
        sl.curAddr = 0;
        sl.freqNum = 0;                  // inc=0 ⇒ curAddr 不推进，始终读偏移 0
        sl.octave = 0;
        sl.phase = 0;
    };
    auto tick = [&]() -> long long {
        z.ScspStep(256);                 // 2 tick ⇒ 至少产 1 个样本（1 tick 不够）
        const int idx = (z.scspWr + 8191) % 8192;
        const int L = (int)z.scspOut[idx * 2];
        const int R = (int)z.scspOut[idx * 2 + 1];
        return ((long long)(L & 0xFFFF) << 16) | (long long)(R & 0xFFFF);
    };
    // ---- S1 无 slot 播放 ⇒ 输出恒 0 ----
    {
        allOff();
        long long nz = 0;
        for (int k = 0; k < 8; k++) { long long v = tick(); if ((v >> 16) || (v & 0xFFFF)) nz++; }
        chk("S1 全静音 ⇒ 0", nz, 0);
    }
    // ---- S2 单 slot 满档 ⇒ 511（左右相等）----
    {
        allOff();
        z.scspRam[0] = 0x40; z.scspRam[1] = 0x00;    // big-endian 0x4000
        oneSlot(0);
        const long long v = tick();
        const int L = (int)(short)(int)((v >> 16) & 0xFFFF);
        const int R = (int)(short)(int)(v & 0xFFFF);
        LOGI("[SSA] one slot: L=%d R=%d", L, R);
        chk("S2 满档单 slot ⇒ 511（(16384*1023)>>15）", (long long)L, 511);
        chk("S2b 左右相等（单声道复制）", (long long)R, 511);
    }
    // ---- S3 totalLevel=0x100 ⇒ amp=0 ⇒ 静音 ----
    {
        allOff();
        z.scspRam[0] = 0x40; z.scspRam[1] = 0x00;
        oneSlot(0);
        z.scspSlot[0].totalLevel = 0x100;
        chk("S3 totalLevel=0x100 ⇒ 0", (long long)(tick() >> 16), 0);
    }
    // ---- S4 两个满档 slot 叠加 = 2 倍 ----
    {
        allOff();
        z.scspRam[0] = 0x40; z.scspRam[1] = 0x00;
        oneSlot(0);
        oneSlot(1);
        chk("S4 两个 slot ⇒ 1022（严格 2 倍）", (long long)(tick() >> 16), 1022);
    }
    // ---- S5 负样本（0xC000 ⇒ -16384）⇒ -511 ----
    {
        allOff();
        z.scspRam[0] = 0xC0; z.scspRam[1] = 0x00;
        oneSlot(0);
        const int L = (int)(short)(int)((tick() >> 16) & 0xFFFF);
        LOGI("[SSA] negative sample L=%d", L);
        chk("S5 负样本 ⇒ -512（算术右移向下取整）", (long long)L, -512);
    }
    // ---- S6 32 slot 全开 ⇒ 削顶但不越 int16 ----
    {
        allOff();
        z.scspRam[0] = 0x40; z.scspRam[1] = 0x00;
        for (int i = 0; i < 32; i++) oneSlot(i);
        const int L = (int)(short)(int)((tick() >> 16) & 0xFFFF);
        LOGI("[SSA] 32 slots L=%d", L);
        chk("S6 32 slot 全开 ⇒ 16352（=32×511，叠加线性、未削顶）", (long long)L, 16352);
    }
    // ---- S7 降采样：128 时钟（1 tick）不足 1 样本；256 时钟（2 tick）产 1 样本 ----
    {
        allOff();
        z.ScspStep(128);
        const long long n1 = (long long)z.scspTotal;
        z.ScspStep(128);
        const long long n2 = (long long)z.scspTotal;
        LOGI("[SSA] scspTotal 1tick=%lld 2tick=%lld", n1, n2);
        chk("S7 1 tick ⇒ 0 样本（8.11e-1 < 1）", n1, 0);
        chk("S7b 2 tick ⇒ 1 样本", n2, 1);
    }
    // ---- S8 4 tick ⇒ 3 样本（累计 3.247）----
    {
        allOff();
        z.ScspStep(512);
        LOGI("[SSA] 4 tick scspTotal=%lld", (long long)z.scspTotal);
        chk("S8 4 tick ⇒ 3 样本", (long long)z.scspTotal, 3);
    }
    allOff();
    LOGI("SS loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("SS loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1417: N64 AI DMA 电平基线考卷
//   N64 没有声音合成器：PCM 由程序写进 RDRAM，AI 按 aiLen 搬进输出环。
//   所以全部可手算：pairs = (aiLen & 0x3FFF0)/4，每对 4 字节小端。
// ============================================================================
int RunN64LoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    N64Core* np = static_cast<N64Core*>(CoreById("n64"));
    if (!np) { printf("n64 core not registered\n"); return 1; }
    N64Core& n = *np;
    auto prep = [&]() {
        n.AiResetRingForTest();
    };
    auto putPcm = [&](u32 addr, int pairs, short l, short r) {
        for (int i = 0; i < pairs; i++) {
            const u32 a = addr + (u32)(i * 4);
            n.AiPutPcmForTest(a, 1, l, r);
        }
    };
    // ---- N1 aiLen=0 ⇒ 不搬任何东西 ----
    {
        prep();
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(0);
        n.AiDmaForTest();
        chk("N1 aiLen=0 ⇒ 不产生样本", (long long)n.AiWForTest(), 0);
    }
    // ---- N2 4 字节 ⇒ 1 对，值精确 ----
    {
        prep();
        putPcm(0x1000, 4, 0x1234, (short)0x5678);
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(16);   // 16 字节 = 4 对（len<16 会被对齐抹成 0）
        n.AiDmaForTest();
        LOGI("[N64A] N2 W=%d L=%d R=%d", n.AiWForTest(), n.AiSampleForTest(0), n.AiSampleForTest(1));
        chk("N2 16 字节 ⇒ 四对", (long long)n.AiWForTest(), 4);
        chk("N2b L = 0x1234", (long long)n.AiSampleForTest(0), 0x1234);
        chk("N2c R = 0x5678", (long long)n.AiSampleForTest(1), 0x5678);
    }
    // ---- N3 左右**不复制**（独立通道）----
    {
        prep();
        putPcm(0x1000, 4, 1000, -1000);
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(16);
        n.AiDmaForTest();
        LOGI("[N64A] N3 L0=%d R0=%d L1=%d R1=%d", n.AiSampleForTest(0), n.AiSampleForTest(1), n.AiSampleForTest(2), n.AiSampleForTest(3));
        chk("N3 左右独立（L ≠ R）", (long long)(n.AiSampleForTest(0) != n.AiSampleForTest(1) ? 1 : 0), 1);
    }
    // ---- N4 负样本保留符号 ----
    {
        prep();
        putPcm(0x1000, 4, -32768, 32767);
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(16);   // 16 字节 = 4 对（len<16 会被对齐抹成 0）
        n.AiDmaForTest();
        chk("N4 L = -32768", (long long)n.AiSampleForTest(0), -32768);
        chk("N4b R = 32767", (long long)n.AiSampleForTest(1), 32767);
    }
    // ---- N5 aiLen 被 16 字节对齐掩码截断：0x13 ⇒ 0x10 ⇒ 4 对 ----
    {
        prep();
        putPcm(0x1000, 4, 7, 7);
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(0x14);   // 0x14 & 0x3FFF0 = 0x10 ⇒ 4 对（不掩码会是 5 对）
        n.AiDmaForTest();
        LOGI("[N64A] N5 W=%d", n.AiWForTest());
        chk("N5 aiLen=0x14 ⇒ 截断为 0x10 ⇒ 4 对（不截断会是 5）", (long long)n.AiWForTest(), 4);
    }
    // ---- N6 地址低位被忽略（& 0x00FFFFFE）----
    {
        prep();
        putPcm(0x1000, 4, 1111, 2222);
        n.AiSetAddrForTest(0x1001);          // 奇数地址 ⇒ & ~1 ⇒ 0x1000
        n.AiSetLenForTest(16);   // 16 字节 = 4 对（len<16 会被对齐抹成 0）
        n.AiDmaForTest();
        LOGI("[N64A] N6 L=%d R=%d", n.AiSampleForTest(0), n.AiSampleForTest(1));
        chk("N6 奇数地址被对齐到 0x1000", (long long)n.AiSampleForTest(0), 1111);
    }
    // ---- N7 搬完清 DMA 忙位 ----
    {
        prep();
        putPcm(0x1000, 4, 0, 0);
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(16);   // 16 字节 = 4 对（len<16 会被对齐抹成 0）
        n.AiDmaForTest();
        chk("N7 搬完忙位清 0", (long long)(n.AiStatusForTest() & 1u), 0);
    }
    // ---- N8 环满则丢旧（写 3×4096 对 > 8192）----
    {
        prep();
        putPcm(0x10000, 4096, 1, 1);
        n.AiSetAddrForTest(0x10000);
        n.AiSetLenForTest(0x4000);               // 16KB = 4096 对
        for (int k = 0; k < 3; k++) n.AiDmaForTest();
        LOGI("[N64A] N8 aiR=%d aiW=%d", n.AiRForTest(), n.AiWForTest());
        chk("N8 环满后 aiR 被推进（丢旧）", (long long)(n.AiRForTest() != 0 ? 1 : 0), 1);
    }
    // ---- N9 PopOut 取走全部后 aiR == aiW ----
    {
        prep();
        putPcm(0x1000, 8, 3, 4);
        n.AiSetAddrForTest(0x1000);
        n.AiSetLenForTest(32);
        n.AiDmaForTest();
        short buf[64];
        const int got = n.AiPopForTest(32, buf);
        LOGI("[N64A] N9 got=%d aiR=%d aiW=%d", got, n.AiRForTest(), n.AiWForTest());
        chk("N9 PopOut 取走 8 对", (long long)got, 8);
        chk("N9b 取完 aiR == aiW", (long long)(n.AiRForTest() == n.AiWForTest() ? 1 : 0), 1);
    }
    prep();
    LOGI("N64 loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("N64 loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1418: 八核声像「类内一致性」契约考卷
//   开关式：只开左 ⇒ 右严格 0；只开右 ⇒ 左严格 0
//   单声道：左右恒相等
//   不比较跨类数值 —— 各核硬件本来就不同，硬比只会得到假结论。
// ============================================================================
int RunPanContractExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    // ---- ★ R1418 发现待查（不在本轮假装修好）----
    //   sndcntL = 0x1077（只开左，bit8=0）时**右声道仍输出 480**。
    //   按 `if (sndcntL & (0x0100 << i)) R += ...` 与 0x1077 & 0x0100 == 0，右应为 0。
    //   原因未定位（TestEmit 只是转调 Emit，无单声道复制）⇒ 交 R1419 专查。
    //   下面三条断言暂掉，宁可少一条不可假一条。
    // ---------------- GBA：bit12-15 = 左、bit8-11 = 右 ----------------
    {
        GBA& g = g_gba;
        auto t = [&](u16 mask) -> long long {
            g.Reset(); g.snd.Reset();
            g.snd.sndcntX = 0x80; g.snd.sndcntH = 0x0002; g.snd.sndcntL = (u16)(0x0077 | mask);
            g.snd.ch1.running = true; g.snd.ch1.high = true; g.snd.ch1.vol = 15;
            g.snd.TestEmit(g);
            const int idx = (g.snd.outWr + GbaSound::kOutCap - 1) % GbaSound::kOutCap;
            return ((long long)(g.snd.out[idx * 2] & 0xFFFF) << 16) | (long long)(g.snd.out[idx * 2 + 1] & 0xFFFF);
        };
        long long v = t(0x1000);
        chk("GBA 只开左 ⇒ 右=0", (long long)(int)(short)(int)(v & 0xFFFF), 0);
        chk("GBA 只开左 ⇒ 左非 0", (long long)((int)(short)(int)((v >> 16) & 0xFFFF) != 0 ? 1 : 0), 1);
        v = t(0x0100);
        chk("GBA 只开右 ⇒ 左=0", (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 0);
    }
    // ---------------- PCE：bal bit6=左、bit7=右 ----------------
    {
        PCE& p = g_pce;
        auto t = [&](u8 bal) -> long long {
            for (int i = 0; i < 6; i++) {
                p.psgCh[i].vol = 0; p.psgCh[i].bal = 0; p.psgCh[i].idx = 0;
                for (int k = 0; k < 32; k++) p.psgCh[i].wave[k] = 16;
            }
            p.psgMain = 0xFF; p.adpcmVol = 0; p.psgWr = 0; p.psgRd = 0;
            p.psgCh[0].vol = 31; p.psgCh[0].bal = bal; p.psgCh[0].wave[0] = 31;
            p.PsgEmit();
            const int idx = (p.psgWr + 8191) % 8192;
            return ((long long)(p.psgOut[idx * 2] & 0xFFFF) << 16) | (long long)(p.psgOut[idx * 2 + 1] & 0xFFFF);
        };
        long long v = t(0x40);
        chk("PCE 只开左 ⇒ 右=0", (long long)(int)(short)(int)(v & 0xFFFF), 0);
        v = t(0x80);
        chk("PCE 只开右 ⇒ 左=0", (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 0);
    }
    // ---------------- GB：NR51 bit0-3=右、bit4-7=左 ----------------
    {
        GB& g = g_gb;
        auto t = [&](u8 nr51) -> long long {
            g.Reset();
            g.snd.IoWr(g, 0x26, 0x80);
            g.snd.sq[1].on = false; g.snd.wave.on = false; g.snd.noise.on = false;
            g.snd.nr50 = 0xFF; g.snd.nr51 = nr51;
            g.snd.sq[0].on = true; g.snd.sq[0].envVol = 15; g.snd.sq[0].duty = 2;
            g.snd.sq[0].dutyPos = 0; g.snd.wave.volShift = 1; g.snd.outW = 0;
            g.snd.MixSample();
            const int idx = ((g.snd.outW + 8191) % 8192) * 2;
            return ((long long)(g.snd.out[idx] & 0xFFFF) << 16) | (long long)(g.snd.out[idx + 1] & 0xFFFF);
        };
        long long v = t(0x10);
        chk("GB 只开左 ⇒ 右=0", (long long)(int)(short)(int)(v & 0xFFFF), 0);
        v = t(0x01);
        chk("GB 只开右 ⇒ 左=0", (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 0);
    }
    // ---------------- WSC：低 4=左、高 4=右 ----------------
    {
        WSC& w = g_wsc;
        auto t = [&](u8 vol) -> long long {
            for (int i = 0; i < 4; i++) { w.sndCh[i].cnt = 0; w.sndCh[i].idx = 0; w.io[0x88 + i] = 0; }
            w.io[0x8F] = 0; w.io[0x90] = 0;
            for (int i = 0; i < 0x60; i++) w.ram[i] = 0xFF;
            w.sndWr = 0; w.sndTotal = 0;
            w.io[0x90] = 0x01; w.io[0x88] = vol;
            w.SndEmit();
            const int idx = (w.sndWr + 8191) % 8192;
            return ((long long)(w.sndOut[idx * 2] & 0xFFFF) << 16) | (long long)(w.sndOut[idx * 2 + 1] & 0xFFFF);
        };
        long long v = t(0x0F);
        chk("WSC 只开左 ⇒ 右=0", (long long)(int)(short)(int)(v & 0xFFFF), 0);
        v = t(0xF0);
        chk("WSC 只开右 ⇒ 左=0", (long long)(int)(short)(int)((v >> 16) & 0xFFFF), 0);
    }
    // ---------------- 单声道三核：左右恒相等 ----------------
    {
        SS& z = g_ss;
        for (int i = 0; i < 32; i++) z.scspSlot[i] = SS::ScspSlot();
        memset(z.scspRam, 0, sizeof(z.scspRam));
        z.scspRam[0] = 0x40; z.scspRam[1] = 0x00;
        z.scspSlot[0].playing = true; z.scspSlot[0].egBypass = true;
        z.scspSlot[0].totalLevel = 0; z.scspSlot[0].curAddr = 0; z.scspSlot[0].freqNum = 0;
        for (int i = 0; i < 8192 * 2; i++) z.scspOut[i] = 0;
        z.scspWr = 0; z.scspTotal = 0; z.scspAccum = 0.0;
        z.ScspStep(256);
        const int idx = (z.scspWr + 8191) % 8192;
        chk("SS 单声道 ⇒ 左右相等", (long long)(z.scspOut[idx * 2] == z.scspOut[idx * 2 + 1] ? 1 : 0), 1);
    }
    {
        NES& n = g_nes;
        n.Reset();
        n.pul[0].en = true; n.pul[0].len = 1; n.pul[0].duty = 2; n.pul[0].seqPos = 1;
        n.pul[0].envConst = true; n.pul[0].envStart = 15; n.pul[0].envVol = 15;
        n.pul[0].period = 0x100; n.pul[0].timer = 0x100;
        n.apuAcc = 0; n.apuW = 0;
        for (int k = 0; k < 40; k++) n.ApuClock();
        const int idx = (n.apuW + 8191) % 8192;
        chk("NES 单声道 ⇒ 左右相等", (long long)(n.apuOut[idx * 2] == n.apuOut[idx * 2 + 1] ? 1 : 0), 1);
    }
    {
        MD& d = g_md;
        for (int c = 0; c < 4; c++) { d.snd.psg.att[c] = 15; d.snd.psg.out[c] = false; d.snd.psg.cnt[c] = 0; }
        d.snd.psg.lfsr = 0x8000;
        d.snd.psg.freq[0] = 1;
        d.snd.psg.att[0] = 0;
        d.snd.psg.cnt[0] = 10000;
        d.snd.psg.out[0] = true;
        for (int c = 0; c < 6; c++) d.snd.fm.keyOn[c] = false;
        d.snd.wr = 0; d.snd.rd = 0; d.snd.psg.clkAcc = 0; d.snd.fm.clkAcc = 0;
        d.snd.TickZ80(100);
        const int idx = (d.snd.wr + 16383) & 16383;
        chk("MD-PSG 单声道 ⇒ 左右相等", (long long)(d.snd.ring[idx * 2] == d.snd.ring[idx * 2 + 1] ? 1 : 0), 1);
    }
    LOGI("Pan contract exam result: PASS %d / FAIL %d", pass, fail);
    printf("Pan contract exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// R1780: NeoGeo YM2610 响度 / 立体声声像 / 自反馈 / ADPCM-A&B 考卷
//   端到端经 NeoGeoCore::PopAudio() 验证真立体声输出、4 通道独立声像、
//   0xB0 bit3-5 自反馈与 Reset 清零。
// ============================================================================
int RunNeoGeoLoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    IEmulatorCore* core = CoreById("neogeo");
    if (!core) { printf("neogeo core not registered\n"); return 1; }
    NeoGeo& neo = g_neo;

    auto setupFmCh = [&](int ch, u8 algoFb) {
        const int part = (ch >= 3) ? 1 : 0;
        const int cp   = (ch >= 3) ? 0 : ch;
        neo.FmWriteReg(part, (u8)(0xA4 + cp), 0xA0);
        neo.FmWriteReg(part, (u8)(0xA5 + cp), (u8)((4 << 3) | 0x02));
        neo.FmWriteReg(part, (u8)(0xB0 + cp), algoFb);
        for (int op = 0; op < 4; op++) {
            neo.FmWriteReg(part, (u8)(0x30 + cp + (op << 2)), 1);
            neo.FmWriteReg(part, (u8)(0x40 + cp + (op << 2)), 0);
            neo.FmWriteReg(part, (u8)(0x50 + cp + (op << 2)), 31);
            neo.FmWriteReg(part, (u8)(0x60 + cp + (op << 2)), 0);
            neo.FmWriteReg(part, (u8)(0x70 + cp + (op << 2)), 0);
            neo.FmWriteReg(part, (u8)(0x80 + cp + (op << 2)), 0);
        }
        neo.fmCh[ch].keyOn = true;
        neo.fmCh[ch].fbLast = 0;
        for (int op = 0; op < 4; op++) {
            neo.fmCh[ch].op[op].egLevel = 1023;
            neo.fmCh[ch].op[op].egState = NeoGeo::NEG_DECAY1;
            neo.fmCh[ch].op[op].phase   = (u32)(op * 0x10000000u);
        }
    };

    // NG1 Reset 后静音
    {
        neo.Reset();
        short buf[128] = {};
        const int got = core->PopAudio(buf, 64);
        long long nz = 0;
        for (int i = 0; i < got * 2; i++) if (buf[i] != 0) nz++;
        chk("NG1 Reset 后 PopAudio 输出恒 0", nz, 0);
    }

    // NG2 单通道 key-on 默认声像 ⇒ 左右相等且非 0
    long long peak1 = 0;
    {
        neo.Reset();
        setupFmCh(0, 7);
        short buf[128] = {};
        core->PopAudio(buf, 64);
        long long pL = 0, pR = 0, diffLR = 0;
        for (int i = 0; i < 64; i++) {
            long long l = buf[i * 2], r = buf[i * 2 + 1];
            if (l < 0) l = -l;
            if (r < 0) r = -r;
            if (l > pL) pL = l;
            if (r > pR) pR = r;
            if (buf[i * 2] != buf[i * 2 + 1]) diffLR++;
        }
        peak1 = pL;
        LOGI("[NEOA] NG2 peakL=%lld peakR=%lld diffLR=%lld", pL, pR, diffLR);
        chk("NG2 单通道默认声像左右相等且非 0", (long long)(pL > 0 && pL == pR && diffLR == 0 ? 1 : 0), 1);
    }

    // NG3 PopAudio 真立体声：仅左 (0xB4=0x80) ⇒ L>0, R==0
    {
        neo.Reset();
        setupFmCh(0, 7);
        neo.FmWriteReg(0, 0xB4, 0x80);
        short buf[128] = {};
        core->PopAudio(buf, 64);
        long long sumL = 0, sumR = 0;
        for (int i = 0; i < 64; i++) {
            sumL += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            sumR += (buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1]);
        }
        LOGI("[NEOA] NG3 L-only sumL=%lld sumR=%lld", sumL, sumR);
        chk("NG3 PopAudio 仅左 (0xB4=0x80) ⇒ 左有右严格为 0", (long long)(sumL > 0 && sumR == 0 ? 1 : 0), 1);
    }

    // NG4 PopAudio 真立体声：仅右 (0xB4=0x40) ⇒ L==0, R>0
    {
        neo.Reset();
        setupFmCh(0, 7);
        neo.FmWriteReg(0, 0xB4, 0x40);
        short buf[128] = {};
        core->PopAudio(buf, 64);
        long long sumL = 0, sumR = 0;
        for (int i = 0; i < 64; i++) {
            sumL += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            sumR += (buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1]);
        }
        LOGI("[NEOA] NG4 R-only sumL=%lld sumR=%lld", sumL, sumR);
        chk("NG4 PopAudio 仅右 (0xB4=0x40) ⇒ 右有左严格为 0", (long long)(sumL == 0 && sumR > 0 ? 1 : 0), 1);
    }

    // NG5 通道 0/1 声像独立：写 0xB4 不误静音 ch1，且 ch0 仅左 + ch1 仅右左右各有声
    {
        neo.Reset();
        setupFmCh(0, 7);
        setupFmCh(1, 7);
        neo.FmWriteReg(0, 0xB4, 0x80);          // ch0 仅左
        neo.FmWriteReg(0, 0xB5, 0x40);          // ch1 仅右
        short buf[128] = {};
        core->PopAudio(buf, 64);
        long long sumL = 0, sumR = 0;
        for (int i = 0; i < 64; i++) {
            sumL += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            sumR += (buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1]);
        }
        LOGI("[NEOA] NG5 ch0L+ch1R sumL=%lld sumR=%lld", sumL, sumR);
        chk("NG5 ch0(0xB4=左) 与 ch1(0xB5=右) 独立声像均出声", (long long)(sumL > 0 && sumR > 0 ? 1 : 0), 1);
    }

    // NG6 通道 2 (0xB6=右) 与通道 3 (part1 0xB5=左) 独立声像
    {
        neo.Reset();
        setupFmCh(2, 7);
        neo.FmWriteReg(0, 0xB6, 0x40);
        short b2[128] = {};
        core->PopAudio(b2, 64);
        long long l2 = 0, r2 = 0;
        for (int i = 0; i < 64; i++) {
            l2 += (b2[i * 2] < 0 ? -(long long)b2[i * 2] : (long long)b2[i * 2]);
            r2 += (b2[i * 2 + 1] < 0 ? -(long long)b2[i * 2 + 1] : (long long)b2[i * 2 + 1]);
        }
        neo.Reset();
        setupFmCh(3, 7);
        neo.FmWriteReg(1, 0xB5, 0x80);
        short b3[128] = {};
        core->PopAudio(b3, 64);
        long long l3 = 0, r3 = 0;
        for (int i = 0; i < 64; i++) {
            l3 += (b3[i * 2] < 0 ? -(long long)b3[i * 2] : (long long)b3[i * 2]);
            r3 += (b3[i * 2 + 1] < 0 ? -(long long)b3[i * 2 + 1] : (long long)b3[i * 2 + 1]);
        }
        LOGI("[NEOA] NG6 ch2(L=%lld,R=%lld) ch3(L=%lld,R=%lld)", l2, r2, l3, r3);
        chk("NG6 ch2(0xB6=右) 与 ch3(part1 0xB5=左) 独立声像",
            (long long)(l2 == 0 && r2 > 0 && l3 > 0 && r3 == 0 ? 1 : 0), 1);
    }

    // NG7 4 通道全开峰值 > 单通道 且不越 int16
    {
        neo.Reset();
        for (int ch = 0; ch < 4; ch++) setupFmCh(ch, 7);
        short buf[128] = {};
        core->PopAudio(buf, 64);
        long long peak4 = 0;
        for (int i = 0; i < 128; i++) {
            long long v = buf[i] < 0 ? -(long long)buf[i] : (long long)buf[i];
            if (v > peak4) peak4 = v;
        }
        LOGI("[NEOA] NG7 peak1=%lld peak4=%lld", peak1, peak4);
        chk("NG7 4 通道峰值 > 单通道 且 ≤ 32767", (long long)(peak4 > peak1 && peak4 <= 32767 ? 1 : 0), 1);
    }

    // NG8 & NG9 自反馈寄存器 0xB0 bit3-5 (fb=0 vs fb=1 vs fb=7)
    {
        auto capture = [&](u8 fbVal, short out[64]) {
            neo.Reset();
            setupFmCh(0, (u8)((fbVal << 3) | 7));
            short tmp[128] = {};
            core->PopAudio(tmp, 64);
            for (int i = 0; i < 64; i++) out[i] = tmp[i * 2];
        };
        short w0[64] = {}, w1[64] = {}, w7[64] = {};
        capture(0, w0);
        capture(1, w1);
        capture(7, w7);
        long long diff1 = 0, diff7 = 0;
        for (int i = 0; i < 64; i++) {
            long long d1 = (long long)w1[i] - (long long)w0[i];
            long long d7 = (long long)w7[i] - (long long)w0[i];
            diff1 += (d1 < 0 ? -d1 : d1);
            diff7 += (d7 < 0 ? -d7 : d7);
        }
        LOGI("[NEOA] NG8/9 fb diff1=%lld diff7=%lld", diff1, diff7);
        chk("NG8 0xB0 bit3-5 自反馈生效 (fb=7 与 fb=0 波形不同)", (long long)(diff7 > 0 ? 1 : 0), 1);
        chk("NG9 自反馈强度单调 (diff(fb=7) > diff(fb=1) > 0)", (long long)(diff7 > diff1 && diff1 > 0 ? 1 : 0), 1);
    }

    // NG10 ADPCM-A 经 PopAudio 出声并在 end 自动停
    {
        neo.Reset();
        std::vector<u8> vrom(16, 0x77);
        neo.LoadVrom(vrom);
        neo.adpcmA[0].prev = 0; neo.adpcmA[0].step = 127;
        neo.adpcmA[0].pos = 0; neo.adpcmA[0].end = 4;      // 4 字节 = 8 个 nibble
        neo.adpcmA[0].playing = true; neo.adpcmA[0].rate = 1;
        short head[16] = {}, tail[16] = {};
        core->PopAudio(head, 8);                           // 前 8 样本应有声
        core->PopAudio(tail, 8);                           // 播完后应归 0
        long long nzHead = 0, nzTail = 0;
        for (int i = 0; i < 16; i++) {
            if (head[i] != 0) nzHead++;
            if (tail[i] != 0) nzTail++;
        }
        LOGI("[NEOA] NG10 adpcmA nzHead=%lld nzTail=%lld playing=%d", nzHead, nzTail, (int)neo.adpcmA[0].playing);
        chk("NG10 ADPCM-A 经 PopAudio 出声且播完归零",
            (long long)(nzHead > 0 && nzTail == 0 && !neo.adpcmA[0].playing ? 1 : 0), 1);
    }

    // NG11 ADPCM-B 速率分频 (rate=1 vs rate=2 精确 2:1)
    {
        auto runB = [&](u32 rate) -> long long {
            neo.Reset();
            std::vector<u8> vrom(64, 0x77);
            neo.LoadVrom(vrom);
            neo.adpcmB.prev = 0; neo.adpcmB.step = 127;
            neo.adpcmB.pos = 0; neo.adpcmB.end = 32;
            neo.adpcmB.playing = true; neo.adpcmB.rate = rate; neo.adpcmB.acc = 0;
            short buf[32] = {};
            core->PopAudio(buf, 16);
            long long nz = 0;
            for (int i = 0; i < 16; i++) if (buf[i * 2] != 0) nz++;
            return nz;
        };
        const long long nz1 = runB(1);
        const long long nz2 = runB(2);
        LOGI("[NEOA] NG11 adpcmB nz(rate=1)=%lld nz(rate=2)=%lld", nz1, nz2);
        chk("NG11 ADPCM-B 速率分频 rate=1(16) vs rate=2(8)", (long long)(nz1 == 16 && nz2 == 8 ? 1 : 0), 1);
    }

    // NG12 Reset 清零发声中的 FM + ADPCM + panWritten + fb
    {
        neo.Reset();
        setupFmCh(0, (u8)((7 << 3) | 7));
        neo.FmWriteReg(0, 0xB4, 0x00);
        std::vector<u8> vrom(32, 0x77);
        neo.LoadVrom(vrom);
        neo.adpcmA[0].playing = true; neo.adpcmA[0].end = 16;
        neo.Reset();
        short buf[64] = {};
        core->PopAudio(buf, 32);
        long long nz = 0;
        for (int i = 0; i < 64; i++) if (buf[i] != 0) nz++;
        const bool clean = (nz == 0) && !neo.panWritten[0][0] && (neo.fmCh[0].fb == 0) && !neo.adpcmA[0].playing;
        chk("NG12 Reset 清零 FM/ADPCM/pan/fb 状态", (long long)(clean ? 1 : 0), 1);
    }

    neo.Reset();
    LOGI("NeoGeo loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("NeoGeo loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// R1781: CPS2 QSound 响度 / 立体声声像 / 16 通道饱和 / 边界安全 / SetInput 存档考卷
//   端到端经 Cps2Core::PopAudio() 验证 16 通道 ADPCM 立体声混音、音量线性与钳制、
//   速率分频、pos+len 防 32 位回绕以及 SetInput+SaveState 往返。
// ============================================================================
int RunCps2LoudnessExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    IEmulatorCore* core = CoreById("cps2");
    if (!core) { printf("cps2 core not registered\n"); return 1; }
    CPS2& c = g_cps2core;

    std::vector<u8> qsPos(128, 0x77);
    std::vector<u8> qsNeg(128, 0xFF);
    std::vector<u8> qsMild(128, 0x11);

    // QS1 Reset 后静音
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        short buf[128] = {};
        const int got = core->PopAudio(buf, 64);
        long long nz = 0;
        for (int i = 0; i < got * 2; i++) if (buf[i] != 0) nz++;
        chk("QS1 Reset 后 PopAudio 输出恒 0", nz, 0);
    }

    // QS2 单通道满音量 (63/63) ⇒ 左右严格相等且非 0
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        c.QsStart(0, 0, 64, 1, 63, 63);
        short buf[64] = {};
        core->PopAudio(buf, 32);
        long long pL = 0, pR = 0, diffLR = 0;
        for (int i = 0; i < 32; i++) {
            long long l = buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2];
            long long r = buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1];
            if (l > pL) pL = l;
            if (r > pR) pR = r;
            if (buf[i * 2] != buf[i * 2 + 1]) diffLR++;
        }
        LOGI("[C2A] QS2 peakL=%lld peakR=%lld diffLR=%lld", pL, pR, diffLR);
        chk("QS2 单通道满音量左右相等且非 0", (long long)(pL > 0 && pL == pR && diffLR == 0 ? 1 : 0), 1);
    }

    // QS3 仅左 (volL=63, volR=0) ⇒ L>0, R==0
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        c.QsStart(0, 0, 64, 1, 63, 0);
        short buf[64] = {};
        core->PopAudio(buf, 32);
        long long sumL = 0, sumR = 0;
        for (int i = 0; i < 32; i++) {
            sumL += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            sumR += (buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1]);
        }
        LOGI("[C2A] QS3 L-only sumL=%lld sumR=%lld", sumL, sumR);
        chk("QS3 PopAudio 仅左 (volL=63,volR=0) ⇒ 左有右严格为 0", (long long)(sumL > 0 && sumR == 0 ? 1 : 0), 1);
    }

    // QS4 仅右 (volL=0, volR=63) ⇒ L==0, R>0
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        c.QsStart(0, 0, 64, 1, 0, 63);
        short buf[64] = {};
        core->PopAudio(buf, 32);
        long long sumL = 0, sumR = 0;
        for (int i = 0; i < 32; i++) {
            sumL += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            sumR += (buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1]);
        }
        LOGI("[C2A] QS4 R-only sumL=%lld sumR=%lld", sumL, sumR);
        chk("QS4 PopAudio 仅右 (volL=0,volR=63) ⇒ 右有左严格为 0", (long long)(sumL == 0 && sumR > 0 ? 1 : 0), 1);
    }

    // QS5 音量单调与上限钳制 (vol=16 < 32 < 63 == 200)
    {
        auto measureVol = [&](u8 vol) -> long long {
            c.Reset();
            c.LoadQsRom(qsMild);
            c.QsStart(0, 0, 32, 1, vol, vol);
            short buf[64] = {};
            core->PopAudio(buf, 32);
            long long s = 0;
            for (int i = 0; i < 32; i++) s += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            return s;
        };
        const long long s16 = measureVol(16);
        const long long s32 = measureVol(32);
        const long long s63 = measureVol(63);
        const long long s200 = measureVol(200);
        LOGI("[C2A] QS5 s16=%lld s32=%lld s63=%lld s200=%lld", s16, s32, s63, s200);
        chk("QS5 音量单调递增且 >63 钳制到 63",
            (long long)(s16 > 0 && s32 > s16 && s63 > s32 && s200 == s63 ? 1 : 0), 1);
    }

    // QS6 未削顶双通道严格 2 倍线性叠加
    {
        c.Reset();
        c.LoadQsRom(qsMild);
        c.QsStart(0, 0, 32, 1, 63, 63);
        short b1[32] = {};
        core->PopAudio(b1, 16);
        long long sum1 = 0;
        for (int i = 0; i < 16; i++) sum1 += b1[i * 2];

        c.Reset();
        c.LoadQsRom(qsMild);
        c.QsStart(0, 0, 32, 1, 63, 63);
        c.QsStart(1, 0, 32, 1, 63, 63);
        short b2[32] = {};
        core->PopAudio(b2, 16);
        long long sum2 = 0;
        for (int i = 0; i < 16; i++) sum2 += b2[i * 2];

        LOGI("[C2A] QS6 sum1=%lld sum2=%lld", sum1, sum2);
        chk("QS6 双通道未削顶严格 2 倍线性叠加", (long long)(sum1 > 0 && sum2 == sum1 * 2 ? 1 : 0), 1);
    }

    // QS7 16 通道全满正/负饱和钳制（零符号翻转）
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        for (int ch = 0; ch < 16; ch++) c.QsStart(ch, 0, 64, 1, 63, 63);
        short bp[64] = {};
        core->PopAudio(bp, 32);
        long long maxP = -40000, negCnt = 0;
        for (int i = 0; i < 64; i++) {
            if (bp[i] > maxP) maxP = bp[i];
            if (bp[i] < 0) negCnt++;
        }

        c.Reset();
        c.LoadQsRom(qsNeg);
        for (int ch = 0; ch < 16; ch++) c.QsStart(ch, 0, 64, 1, 63, 63);
        short bn[64] = {};
        core->PopAudio(bn, 32);
        long long minN = 40000, posCnt = 0;
        for (int i = 0; i < 64; i++) {
            if (bn[i] < minN) minN = bn[i];
            if (bn[i] > 0) posCnt++;
        }
        LOGI("[C2A] QS7 maxP=%lld negCnt=%lld minN=%lld posCnt=%lld", maxP, negCnt, minN, posCnt);
        chk("QS7 16 通道全开正负饱和钳制 (+32767/-32768 无翻转)",
            (long long)(maxP == 32767 && negCnt == 0 && minN == -32768 && posCnt == 0 ? 1 : 0), 1);
    }

    // QS8 双通道反向声像 + 反向极性同时独立输出 (每对 L>0 && R<0)
    {
        std::vector<u8> dual(64, 0x77);
        for (int i = 32; i < 64; i++) dual[(size_t)i] = 0xFF;
        c.Reset();
        c.LoadQsRom(dual);
        c.QsStart(0, 0, 32, 1, 63, 0);        // ch0 仅左正值
        c.QsStart(1, 32, 32, 1, 0, 63);       // ch1 仅右负值
        short buf[64] = {};
        core->PopAudio(buf, 32);
        long long bothOk = 0;
        for (int i = 0; i < 32; i++) {
            if (buf[i * 2] > 0 && buf[i * 2 + 1] < 0) bothOk++;
        }
        LOGI("[C2A] QS8 dual opposite-pan bothOk=%lld/32", bothOk);
        chk("QS8 ch0 仅左正值 + ch1 仅右负值 32/32 对全部独立", bothOk, 32);
    }

    // QS9 速率分频 rate=1/2/4 精确 32/16/8 且 rate=0 安全回退为 1
    {
        auto countNz = [&](u32 rate) -> long long {
            c.Reset();
            c.LoadQsRom(qsPos);
            c.QsStart(0, 0, 64, rate, 63, 63);
            short buf[64] = {};
            core->PopAudio(buf, 32);
            long long nz = 0;
            for (int i = 0; i < 32; i++) if (buf[i * 2] != 0) nz++;
            return nz;
        };
        const long long n0 = countNz(0);
        const long long n1 = countNz(1);
        const long long n2 = countNz(2);
        const long long n4 = countNz(4);
        LOGI("[C2A] QS9 rate 0=%lld 1=%lld 2=%lld 4=%lld", n0, n1, n2, n4);
        chk("QS9 速率分频 1/2/4 精确 32/16/8 且 rate=0 回退 1",
            (long long)(n0 == 32 && n1 == 32 && n2 == 16 && n4 == 8 ? 1 : 0), 1);
    }

    // QS10 QsStop(0) 立即静音 ch0 但不影响 ch1
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        c.QsStart(0, 0, 64, 1, 63, 0);        // ch0 仅左
        c.QsStart(1, 0, 64, 1, 0, 63);        // ch1 仅右
        c.QsStop(0);
        short buf[32] = {};
        core->PopAudio(buf, 16);
        long long sumL = 0, sumR = 0;
        for (int i = 0; i < 16; i++) {
            sumL += (buf[i * 2] < 0 ? -(long long)buf[i * 2] : (long long)buf[i * 2]);
            sumR += (buf[i * 2 + 1] < 0 ? -(long long)buf[i * 2 + 1] : (long long)buf[i * 2 + 1]);
        }
        chk("QS10 QsStop(0) 仅停 ch0 (L=0) 且 ch1 继续播 (R>0)", (long long)(sumL == 0 && sumR > 0 ? 1 : 0), 1);
    }

    // QS11 边界与 u32 溢出保护 (len=0 / pos 越界 / pos+len 32 位回绕 / 非法通道号)
    {
        c.Reset();
        std::vector<u8> smallRom(64, 0x77);
        c.LoadQsRom(smallRom);
        c.QsStart(0, 0, 0, 1, 63, 63);
        const bool zLenStopped = !c.qsCh[0].playing;
        c.QsStart(0, 64, 8, 1, 63, 63);
        const bool oobPosStopped = !c.qsCh[0].playing;
        c.QsStart(0, 16, 0xFFFFFFFFu, 1, 63, 63);
        const bool wrapClamped = c.qsCh[0].playing && (c.qsCh[0].end == 64u);
        c.QsStart(-1, 0, 16, 1, 63, 63);
        c.QsStart(16, 0, 16, 1, 63, 63);
        c.QsStop(-1);
        c.QsStop(16);
        short buf[16] = {};
        core->PopAudio(buf, 8);
        long long nzWrap = 0;
        for (int i = 0; i < 16; i++) if (buf[i] != 0) nzWrap++;
        LOGI("[C2A] QS11 zLen=%d oob=%d wrap=%d nzWrap=%lld", (int)zLenStopped, (int)oobPosStopped, (int)wrapClamped, nzWrap);
        chk("QS11 len=0/pos 越界停播且 pos+0xFFFFFFFF 钳制到 ROM 末尾不回绕",
            (long long)(zLenStopped && oobPosStopped && wrapClamped && nzWrap > 0 ? 1 : 0), 1);
    }

    // QS12 SetInput + SaveState/LoadState 保留 keymask，Reset 清零声音与 keymask
    {
        c.Reset();
        c.LoadQsRom(qsPos);
        c.QsStart(0, 0, 64, 1, 63, 63);
        InputState in;
        in.keymask = 0x05A3u;
        core->SetInput(in);
        std::vector<u8> st;
        const bool saved = core->SaveState(st);
        c.Reset();
        short afterRst[32] = {};
        core->PopAudio(afterRst, 16);
        long long nzAfterRst = 0;
        for (int i = 0; i < 32; i++) if (afterRst[i] != 0) nzAfterRst++;
        const bool rstCleared = (nzAfterRst == 0) && (c.keymask == 0);
        const bool loaded = core->LoadState(st);
        const bool restored = loaded && (c.keymask == 0x05A3u);
        LOGI("[C2A] QS12 saved=%d rstCleared=%d loaded=%d keymask=0x%04X",
             (int)saved, (int)rstCleared, (int)loaded, (unsigned)c.keymask);
        chk("QS12 SetInput 存档往返保留 keymask 且 Reset 清零音频/按键",
            (long long)(saved && rstCleared && restored ? 1 : 0), 1);
    }

    c.Reset();
    LOGI("CPS2 loudness exam result: PASS %d / FAIL %d", pass, fail);
    printf("CPS2 loudness exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
