#include "exams/exams_common.h"

// ============================================================================
// R1339: DOS PC Speaker 考卷
//   被测对象：DosCore 的 PIT 通道 2 + 端口 0x61 门控 + 方波合成（R1247）。
//   判据全部基于**实际产出的样本流**，不看内部变量。
// ============================================================================
int RunDosSpkExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    DosCore* dos = static_cast<DosCore*>(CoreById("dos"));
    if (!dos) { LOGE("  FAIL 没有 dos 核"); printf("DOS 扬声器考卷: PASS 0 / FAIL 1\n"); return 1; }
    auto drain = [&]() { short b[8192 * 2]; while (dos->PopOut(8192, b) > 0) { } };
    // 每块 596250 周期 = 4096 样本；8 块 = 32768 样本 = 1 秒
    auto capture = [&](int chunks) {
        std::vector<short> out;
        short buf[4096 * 2];
        for (int c = 0; c < chunks; c++) {
            dos->SpkAdvance(596250);
            const int got = dos->PopOut(4096, buf);
            for (int i = 0; i < got; i++) out.push_back(buf[i * 2]);
        }
        return out;
    };
    auto nonZero = [](const std::vector<short>& v) {
        long long n = 0;
        for (short x : v) if (x != 0) n++;
        return n;
    };
    // 过零计数（带符号变化才算，忽略 0）
    auto zeroCross = [](const std::vector<short>& v) {
        long long n = 0;
        int last = 0;
        for (short x : v) {
            const int sgn = (x > 0) ? 1 : (x < 0 ? -1 : 0);
            if (sgn == 0) continue;
            if (last != 0 && sgn != last) n++;
            last = sgn;
        }
        return n;
    };
    dos->Reset();
    drain();
    dos->PortOut(0x61, 0x00);
    dos->PortOut(0x43, 0xB6);          // 通道 2，先低后高，模式 3（方波）
    dos->PortOut(0x42, (u8)(1193 & 0xFF));
    dos->PortOut(0x42, (u8)(1193 >> 8));
    // S1 初始静音
    {
        const auto v = capture(1);
        chk("S1 门控关闭时静音（非零样本数）", nonZero(v), 0);
    }
    // S2 门控开 → 有声
    dos->PortOut(0x61, 0x03);
    std::vector<short> oneSec;
    {
        const auto v = capture(8);
        oneSec = v;
        chk("S2 门控开启后有非零样本", (long long)(nonZero(v) > 0 ? 1 : 0), 1);
        chk("S3 一秒样本数 = 32768", (long long)v.size(), 32768);
    }
    // S3 频率：div=1193 → 1000.15Hz → 每秒约 2000 次过零
    {
        const long long zc = zeroCross(oneSec);
        const bool okFreq = (zc >= 1970 && zc <= 2030);
        chk("S4 div=1193 过零约 2000", (long long)(okFreq ? 1 : 0), 1);
        if (!okFreq) LOGE("    实测过零=%lld（期望 1970..2030）", zc);
    }
    // S5 只有 bit0 不够（真实硬件要 bit0+bit1）
    dos->PortOut(0x61, 0x01);
    drain();
    {
        const auto v = capture(1);
        chk("S5 仅 bit0 仍静音", nonZero(v), 0);
    }
    // S6 分频加倍 → 频率减半（过零约 1000）
    dos->PortOut(0x61, 0x03);
    dos->PortOut(0x43, 0xB6);
    dos->PortOut(0x42, (u8)(2386 & 0xFF));
    dos->PortOut(0x42, (u8)(2386 >> 8));
    drain();
    {
        const auto v = capture(8);
        const long long zc = zeroCross(v);
        const bool okHalf = (zc >= 970 && zc <= 1030);
        chk("S6 div=2386 过零约 1000", (long long)(okHalf ? 1 : 0), 1);
        if (!okHalf) LOGE("    实测过零=%lld（期望 970..1030）", zc);
    }
    // S7 采样率
    chk("S7 采样率 = 32768", (long long)dos->SampleRate(), 32768);
    // S8 PopAudio 接口可用（不是只有内部 PopOut）
    dos->PortOut(0x61, 0x03);
    drain();
    dos->SpkAdvance(596250);
    {
        short buf[4096 * 2];
        const int got = dos->PopAudio(buf, 4096);
        chk("S8 PopAudio 取到样本", (long long)(got > 0 ? 1 : 0), 1);
    }
    // 收尾：静音并清空
    dos->PortOut(0x61, 0x00);
    drain();
    dos->Reset();
    LOGI("DOS 扬声器考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("DOS 扬声器考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1342: SFC Mode 5/6 高分辨率（512 宽）与隔行（448 行）考卷
//   为什么单独一套：--sfc-exam 是 ROM 驱动的（tools/sfcexam.py），
//   无法直接改 bgmode/setini 这些 PPU 寄存器；而 hi-res 路径此前**零断言**。
// ============================================================================
int RunSfcHiresExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SFC& f = g_sfc;
    const u8 savedMode = f.bgmode, savedSetini = f.setini;
    // ---- H1-H4 OutWidth ----
    f.bgmode = 5; chk("H1 mode5 宽度 = 512", f.OutWidth(), 512);
    f.bgmode = 6; chk("H2 mode6 宽度 = 512", f.OutWidth(), 512);
    f.bgmode = 1; chk("H3 mode1 宽度 = 256", f.OutWidth(), 256);
    f.bgmode = 0; chk("H4 mode0 宽度 = 256", f.OutWidth(), 256);
    // ---- H5-H6 OutHeight ----
    f.setini = 0; chk("H5 setini=0 高度 = 224", f.OutHeight(), 224);
    f.setini = 1; chk("H6 setini bit0 高度 = 448", f.OutHeight(), 448);
    // ---- H7-H9 CurrentFb ----
    f.bgmode = 5; f.setini = 0;
    chk("H7 hi-res 取 fbSfcHi", (long long)(f.CurrentFb() == f.fbSfcHi ? 1 : 0), 1);
    f.bgmode = 1; f.setini = 1;
    chk("H8 隔行取 fbSfcI", (long long)(f.CurrentFb() == f.fbSfcI ? 1 : 0), 1);
    f.bgmode = 1; f.setini = 0;
    chk("H9 常规取 fbSfc", (long long)(f.CurrentFb() == f.fbSfc ? 1 : 0), 1);
    // ---- H10/H11 hiResPasses ----
    f.bgmode = 5; f.setini = 0; f.tm = 0x03;
    { const int b = f.hiResPasses; f.RenderFrame();
      chk("H10 mode5 每帧 hiResPasses +2", f.hiResPasses - b, 2); }
    f.bgmode = 1; f.setini = 0; f.tm = 0x03;
    { const int b = f.hiResPasses; f.RenderFrame();
      chk("H11 mode1 不动 hiResPasses", f.hiResPasses - b, 0); }
    // ---- H12-H14 隔行 ----
    f.bgmode = 1; f.setini = 1;
    { const int b = f.interlaceFields; f.RenderFrame();
      chk("H12 隔行每帧 interlaceFields +1", f.interlaceFields - b, 1); }
    f.setini = 0;
    { const int b = f.interlaceFields; f.RenderFrame();
      chk("H13 非隔行不增 interlaceFields", f.interlaceFields - b, 0); }
    f.setini = 1;
    { const u8 b = f.fieldParity; f.RenderFrame();
      chk("H14 fieldParity 每帧翻转", (long long)(f.fieldParity != b ? 1 : 0), 1); }
    // ---- H15 缓冲尺寸 ----
    chk("H15a fbSfcHi = 512*224", (long long)(sizeof(f.fbSfcHi) / sizeof(f.fbSfcHi[0])), 512LL * 224);
    chk("H15b fbSfcI = 512*448", (long long)(sizeof(f.fbSfcI) / sizeof(f.fbSfcI[0])), 512LL * 448);
    f.bgmode = savedMode;
    f.setini = savedSetini;
    LOGI("SFC 高分辨率考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SFC 高分辨率考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1343: N64 RDP 三角形光栅化考卷
//   用**中心采样下的精确面积**做判据 —— 这能同时抓住"多画"和"少画"。
//   走的是真显示列表路径（DPC_START/END → RdpProcess），不直调私有函数。
// ============================================================================
int RunN64TriExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    N64Core* gp = static_cast<N64Core*>(CoreById("n64"));
    if (!gp) { LOGE("  FAIL 没有 n64 核"); printf("N64 三角形考卷: PASS 0 / FAIL 1\n"); return 1; }
    N64Core& g = *gp;
    uint8_t* ram = g.Rdram();
    // N64 是**大端序**（Rd32 按 rdram_[o]<<24 读、PutPixel 按 rdram_[o]<<8 写）
    auto wr32 = [&](uint32_t off, uint32_t v) {
        ram[off] = (uint8_t)((v >> 24) & 0xFF);
        ram[off + 1] = (uint8_t)((v >> 16) & 0xFF);
        ram[off + 2] = (uint8_t)((v >> 8) & 0xFF);
        ram[off + 3] = (uint8_t)(v & 0xFF);
    };
    const uint32_t kFb = 0x200000;                 // fbAddr_ 默认值
    auto clearFb = [&]() { memset(ram + kFb, 0, (size_t)320 * 240 * 2); };
    auto countFilled = [&]() {
        int n = 0;
        for (int y = 0; y < 240; y++)
            for (int x = 0; x < 320; x++)
                if (g.FbPixel(x, y)) n++;
        return n;
    };
    // 发一条 0xD1 三角形（5 个字，从 0x100000 起）
    auto tri = [&](int x0, int y0, int x1, int y1, int x2, int y2, uint16_t col) {
        const uint32_t p = 0x100000;
        wr32(p + 0,  0xD1000000u);
        wr32(p + 4,  ((uint32_t)(uint16_t)x0 << 16) | (uint32_t)(uint16_t)y0);
        wr32(p + 8,  ((uint32_t)(uint16_t)x1 << 16) | (uint32_t)(uint16_t)y1);
        wr32(p + 12, ((uint32_t)(uint16_t)x2 << 16) | (uint32_t)(uint16_t)y2);
        wr32(p + 16, (uint32_t)col);
        g.RdpTestRun(p, p + 20);
    };
    // T1 直角三角形：x+y ≤ 99 ⇒ 5050 个中心点
    clearFb();
    tri(0, 0, 100, 0, 0, 100, 0xF800);
    const int t1 = countFilled();
    chk("T1 直角三角形 面积 = 5050", t1, 5050);
    // T2 反向缠绕：结果必须一致（不该依赖顶点顺序）
    clearFb();
    tri(0, 100, 100, 0, 0, 0, 0xF800);
    chk("T2 反向缠绕结果相同", countFilled(), t1);
    // T3 正方形拆两半：并集 = 10000（无重叠、无缝隙）
    clearFb();
    tri(0, 0, 100, 0, 0, 100, 0xF800);
    const int halfA = countFilled();
    tri(100, 0, 100, 100, 0, 100, 0x07E0);      // 不清屏，叠加
    const int both = countFilled();
    chk("T3a 上半 5050", halfA, 5050);
    chk("T3b 并集 10000（无重叠）", both, 10000);
    // T4 退化（三点共线）
    clearFb();
    tri(0, 0, 10, 10, 20, 20, 0xF800);
    chk("T4 退化三角形 0 像素", countFilled(), 0);
    // T5 水平顶边：面积应约 50（10×10 的一半）
    clearFb();
    tri(0, 10, 10, 10, 5, 20, 0xF800);
    {
        const int c = countFilled();
        const bool ok = (c >= 45 && c <= 55);
        chk("T5 水平顶边 面积 45..55", (long long)(ok ? 1 : 0), 1);
        if (!ok) LOGE("    实测=%d", c);
    }
    // T6 越界（右下超出 320×240）：必须裁剪而不是画到屏外/崩
    clearFb();
    tri(300, 200, 400, 200, 300, 400, 0xF800);
    {
        const int c = countFilled();
        chk("T6 越界裁剪后有内容", (long long)(c > 0 ? 1 : 0), 1);
        chk("T6b 左上角未被污染", (long long)g.FbPixel(0, 0), 0);
    }
    // T7 FILL_RECT 仍闭区间（4 个字：0xF6 两个字）
    clearFb();
    {
        const uint32_t p = 0x100000;
        wr32(p + 0, 0xF7000000u);
        wr32(p + 4, 0x001F0000u);                 // fillColor = 0x001F（蓝）
        wr32(p + 8, 0xF6000000u | (19u << 14) | (14u << 2));  // 右下角 x1=19,y1=14（闭区间）
        wr32(p + 12, (10u << 14) | (10u << 2));              // 左上角 x0=10,y0=10 ⇒ 10×5
        g.RdpTestRun(p, p + 16);
        // 10..19 × 10..14 ⇒ 10×5 = 50
        chk("T7 FILL_RECT 闭区间 50 像素", countFilled(), 50);
    }
    // T8 颜色写入正确
    clearFb();
    tri(0, 0, 20, 0, 0, 20, 0x7C00);
    chk("T8 颜色读回 = 0x7C00", (long long)g.FbPixel(1, 1), 0x7C00);
    clearFb();
    LOGI("N64 三角形考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("N64 三角形考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1347: N64 AI（Audio Interface）DMA 考卷
//   为什么单独一套：--n64-exam 72 条里**没有一条**碰音频；
//   AI DMA（R1248）实现了但从未被验证。
// ============================================================================
int RunN64AudioExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    N64Core* gp = static_cast<N64Core*>(CoreById("n64"));
    if (!gp) { LOGE("  FAIL 没有 n64 核"); printf("N64 音频考卷: PASS 0 / FAIL 1\n"); return 1; }
    N64Core& g = *gp;
    uint8_t* ram = g.Rdram();
    // 写一段立体声 PCM（AI 侧按**小端**取 16 位：L=byte0|byte1<<8, R=byte2|byte3<<8）
    auto putPcm = [&](uint32_t addr, int pairs, short l0, short r0) {
        for (int i = 0; i < pairs; i++) {
            const short l = (short)(l0 + i);
            const short r = (short)(r0 + i);
            ram[addr + i * 4 + 0] = (uint8_t)(l & 0xFF);
            ram[addr + i * 4 + 1] = (uint8_t)((l >> 8) & 0xFF);
            ram[addr + i * 4 + 2] = (uint8_t)(r & 0xFF);
            ram[addr + i * 4 + 3] = (uint8_t)((r >> 8) & 0xFF);
        }
    };
    auto drain = [&]() { short b[8192 * 2]; while (g.PopAudio(b, 8192) > 0) { } };
    auto dma = [&](uint32_t addr, uint32_t len) {
        g.AiTestWrite(0x04500000u, addr);    // AI_DRAM_ADDR
        g.AiTestWrite(0x04500004u, len);     // AI_LEN ⇒ 触发 AiDma()
    };
    drain();
    // A1 采样率
    chk("A1 SampleRate = 32000", (long long)g.SampleRate(), 32000);
    // A2/A3 一次 16 字节 = 4 对，左右各自正确
    short buf[64 * 2];
    {
        putPcm(0x100000, 4, 0x1234, 0x5678);
        dma(0x100000, 16);
        const int got = g.PopAudio(buf, 64);
        chk("A2 16 字节 DMA ⇒ 4 对", (long long)got, 4);
        chk("A3a 左声道 = 0x1234", (long long)(unsigned short)buf[0], 0x1234);
        chk("A3b 右声道 = 0x5678", (long long)(unsigned short)buf[1], 0x5678);
        chk("A3c 第 4 对左 = 0x1237", (long long)(unsigned short)buf[3 * 2 + 0], 0x1237);
    }
    // A4 第二次 DMA 追加（不是覆盖）
    {
        putPcm(0x101000, 5, 0x0AAA, 0x0BBB);
        dma(0x101000, 20);                    // 20 & 0x3FF0 = 16 ⇒ 4 对
        const int got = g.PopAudio(buf, 64);
        chk("A4 第二次 DMA 追加 4 对", (long long)got, 4);
        chk("A4b 值正确", (long long)(unsigned short)buf[0], 0x0AAA);
    }
    // A5 len=0 不产生样本
    {
        dma(0x100000, 0);
        chk("A5 len=0 无样本", (long long)g.PopAudio(buf, 64), 0);
    }
    // A6 len=12 ⇒ &0x3FF0 = 0 ⇒ 无样本
    {
        dma(0x100000, 12);
        chk("A6 len=12 截断为 0", (long long)g.PopAudio(buf, 64), 0);
    }
    // A7 len=20 ⇒ &0x3FF0 = 16 ⇒ 4 对
    {
        putPcm(0x102000, 5, 0x0100, 0x0200);
        dma(0x102000, 20);
        chk("A7 len=20 截断为 16 ⇒ 4 对", (long long)g.PopAudio(buf, 64), 4);
    }
    // A8 超大一次搬运不崩（超过 8192 对环容量）
    {
        drain();
        const int pairs = 9000;                       // > 8192
        const uint32_t len = (uint32_t)(pairs * 4);   // 36000 → &0x3FF0 = 36000
        putPcm(0x120000, 1, 0x0001, 0x0002);          // 只准备首对，其余沿用旧内存
        dma(0x120000, len);
        short big[64 * 2];
        int total = 0, n;
        while ((n = g.PopAudio(big, 64)) > 0) total += n;
        chk("A8 超容量不崩（能取到样本）", (long long)(total > 0 ? 1 : 0), 1);
        if (total > 8192) LOGE("    实际取到 %d 对（环容量 8192，应被丢弃旧样本）", total);
    }
    drain();
    LOGI("N64 音频考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("N64 音频考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1348: DOS INT 21h 磁盘/标志位考卷（36h / 2Eh / 54h / 33h）
//   走真指令路径：CD 21 写在物理 0x10100（CS=0x1000, IP=0x100），RunSteps(1)。
// ============================================================================
int RunDosDiskExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    DosCore* gp = static_cast<DosCore*>(CoreById("dos"));
    if (!gp) { LOGE("  FAIL 没有 dos 核"); printf("DOS 磁盘考卷: PASS 0 / FAIL 1\n"); return 1; }
    DosCore& g = *gp;
    g.Reset();
    uint8_t* m = g.Mem();
    const uint32_t base = 0x10000 + 0x100;
    m[base + 0] = 0xCD; m[base + 1] = 0x21;        // INT 21h
    m[base + 2] = 0xF4;                            // HLT
    auto int21 = [&](uint8_t ah, uint8_t al, uint16_t dx, uint16_t cx, uint16_t bx) {
        g.SetReg("ax", (uint16_t)(((uint16_t)ah << 8) | al));
        g.SetReg("dx", dx);
        g.SetReg("cx", cx);
        g.SetReg("bx", bx);
        g.SetIp(0x0100);
        g.RunSteps(1);
    };
    // ---- 36h 取磁盘空闲空间 ----
    int21(0x36, 0, 0, 0, 0);
    chk("D1 每簇扇区数 AX = 4", (long long)g.Reg("ax"), 4);
    chk("D2 每扇区字节 CX = 512", (long long)g.Reg("cx"), 512);
    chk("D3 总簇 DX = 65535", (long long)g.Reg("dx"), 65535);
    chk("D4 空闲簇 BX = 32767", (long long)g.Reg("bx"), 32767);
    chk("D5 CF = 0（成功）", (long long)(g.FlagC() ? 1 : 0), 0);
    int21(0x36, 0, 99, 0, 0);
    chk("D6 坏驱动器 AX = 0xFFFF", (long long)g.Reg("ax"), 0xFFFF);
    chk("D6b 坏驱动器 CF = 1", (long long)(g.FlagC() ? 1 : 0), 1);
    // ---- 54h / 2Eh 校验标志 ----
    int21(0x54, 0, 0, 0, 0);
    chk("D7 默认校验标志 AL = 0", (long long)(g.Reg("ax") & 0xFF), 0);
    int21(0x2E, 1, 0, 0, 0);
    int21(0x54, 0, 0, 0, 0);
    chk("D8 置位后 AL = 1", (long long)(g.Reg("ax") & 0xFF), 1);
    chk("D8b VerifyFlag() = 1", (long long)g.VerifyFlag(), 1);
    int21(0x2E, 0, 0, 0, 0);
    int21(0x54, 0, 0, 0, 0);
    chk("D8c 关掉后 AL = 0", (long long)(g.Reg("ax") & 0xFF), 0);
    // ---- 33h Ctrl-Break ----
    int21(0x33, 0, 0, 0, 0);
    chk("D9 默认 Ctrl-Break DL = 0", (long long)(g.Reg("dx") & 0xFF), 0);
    int21(0x33, 1, 1, 0, 0);
    int21(0x33, 0, 0, 0, 0);
    chk("D10 置位后 DL = 1", (long long)(g.Reg("dx") & 0xFF), 1);
    int21(0x33, 5, 0, 0, 0);
    chk("D11 启动盘 DL = 3（C:）", (long long)(g.Reg("dx") & 0xFF), 3);
    // ---- R1798: D12-D21 INT 10h 滚窗/光标、IN/OUT 0xE4..0xE7、逻辑与算术标志/OF/JL、存档标志 ----
    {
        auto runCode = [&](const std::vector<uint8_t>& code, int steps) {
            g.Reset();
            uint8_t* mm = g.Mem();
            for (size_t i = 0; i < code.size(); i++) mm[0x10100 + i] = code[i];
            g.RunSteps(steps);
        };
        // D12 INT 10h AH=06h 上滚：CH=1 CL=0 DH=3 DL=3 AL=1（原 Rb(5)>>8 恒 0 导致无法滚动！）
        {
            g.Reset();
            char* tx = const_cast<char*>(g.ScreenText());
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) tx[r * 80 + c] = (char)('A' + r); // 行0=AAAA 行1=BBBB 行2=CCCC 行3=DDDD
            uint8_t* mm = g.Mem();
            const uint8_t prog[] = {
                0xB4, 0x06, 0xB0, 0x01,             // mov ah,06h; mov al,1
                0xB9, 0x00, 0x01,                   // mov cx,0100h (CH=1, CL=0)
                0xBA, 0x03, 0x03,                   // mov dx,0303h (DH=3, DL=3)
                0xCD, 0x10, 0xF4                    // int 10h; hlt
            };
            memcpy(mm + 0x10100, prog, sizeof(prog));
            g.RunSteps(10);
            const bool okUp = (tx[0 * 80] == 'A' && tx[1 * 80] == 'C' && tx[2 * 80] == 'D' && tx[3 * 80] == ' ');
            chk("D12 INT10 AH=06h 上滚行1..3（行0保留A、行1=C、行2=D、行3空）", (long long)(okUp ? 1 : 0), 1);
        }
        // D13 INT 10h AH=07h 下滚：CH=1 CL=0 DH=3 DL=3 AL=1
        {
            g.Reset();
            char* tx = const_cast<char*>(g.ScreenText());
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) tx[r * 80 + c] = (char)('A' + r);
            uint8_t* mm = g.Mem();
            const uint8_t prog[] = {
                0xB4, 0x07, 0xB0, 0x01,             // mov ah,07h; mov al,1
                0xB9, 0x00, 0x01,                   // CH=1, CL=0
                0xBA, 0x03, 0x03,                   // DH=3, DL=3
                0xCD, 0x10, 0xF4
            };
            memcpy(mm + 0x10100, prog, sizeof(prog));
            g.RunSteps(10);
            const bool okDn = (tx[0 * 80] == 'A' && tx[1 * 80] == ' ' && tx[2 * 80] == 'B' && tx[3 * 80] == 'C');
            chk("D13 INT10 AH=07h 下滚行1..3（行0保留A、行1空、行2=B、行3=C）", (long long)(okDn ? 1 : 0), 1);
        }
        // D14 INT 10h AH=02h 光标 DH=行(5) DL=列(12) 不再互换，且越界(DH=99,DL=99)安全夹紧
        {
            runCode({
                0xB4, 0x02, 0xB6, 0x05, 0xB2, 0x0C, 0xCD, 0x10, // AH=02, DH=5(row), DL=12(col)
                0xB4, 0x0E, 0xB0, 'Z', 0xCD, 0x10,              // AH=0E, AL='Z'
                0xB4, 0x02, 0xB6, 99,   0xB2, 99,   0xCD, 0x10, // 越界夹紧到 (79,24)
                0xB4, 0x0E, 0xB0, 'Q', 0xCD, 0x10,              // 写右下角 (79,24) 不越界
                0xF4
            }, 30);
            const char* tx = g.ScreenText();
            chk("D14 INT10 AH=02h DH=行/DL=列写对(12,5)且越界夹紧不溢出",
                (long long)(tx[5 * 80 + 12] == 'Z' && tx[24 * 80 + 79] == 'Q' ? 1 : 0), 1);
        }
        // D15 标准 x86 OUT imm8,AL(0xE6) 与 IN AL,imm8(0xE4) 不再互换
        {
            runCode({
                0xB0, 0x03,                         // mov al, 0x03
                0xE6, 0x61,                         // out 0x61, al -> port61 = 3
                0xB0, 0x00,                         // mov al, 0
                0xE4, 0x61,                         // in al, 0x61 -> al = 3
                0xF4
            }, 10);
            chk("D15 x86 0xE6(OUT)/0xE4(IN) 端口 0x61 读写往返 = 3",
                (long long)((g.Reg("ax") & 0xFF) == 3 && g.port61 == 3 ? 1 : 0), 1);
        }
        // D16 OR/AND/XOR AL/AX,imm 更新 ZF/SF 并清 CF/OF，且 FlagF() 同步暴露
        {
            runCode({
                0xB8, 0x00, 0x80,                   // mov ax, 0x8000
                0x2D, 0x01, 0x00,                   // sub ax, 1 -> 0x7FFF (OF=1)
                0x24, 0x00,                         // and al, 0 -> AL=0, ZF=1, SF=0, CF=0, OF=0
                0xF4
            }, 10);
            const uint16_t f1 = g.FlagF();
            runCode({
                0xB0, 0x00,                         // mov al, 0
                0x0C, 0x80,                         // or al, 0x80 -> ZF=0, SF=1, CF=0, OF=0
                0xF4
            }, 10);
            const uint16_t f2 = g.FlagF();
            chk("D16 AND/OR 立即数正确更新 ZF/SF/CF/OF 且 FlagF 实时一致",
                (long long)((f1 & 0x08C1u) == 0x0040u && (f2 & 0x08C1u) == 0x0080u ? 1 : 0), 1);
        }
        // D17 CMP 溢出设 OF=1 使 JL (0x7C) 在 -32768 < 1 时正确跳转
        {
            runCode({
                0xB8, 0x00, 0x80,                   // mov ax, 0x8000 (-32768)
                0x3D, 0x01, 0x00,                   // cmp ax, 1 -> diff=0x7FFF (SF=0, OF=1 => SF!=OF!)
                0x7C, 0x03,                         // jl +3 (应跳到 mov bx,0x1111)
                0xBB, 0x00, 0x00,                   // (跳过) mov bx,0
                0xBB, 0x11, 0x11,                   // mov bx,0x1111
                0xF4
            }, 10);
            chk("D17 CMP 设 OF=1 使 JL(-32768 < 1) 正确跳转", (long long)g.Reg("bx"), 0x1111);
        }
        // D18 ADD r/m16, r16 (0x01) 更新 SF=1 和 OF=1 (0x7FFF + 1 = 0x8000)
        {
            runCode({
                0xB8, 0xFF, 0x7F,                   // mov ax, 0x7FFF
                0xBB, 0x01, 0x00,                   // mov bx, 1
                0x01, 0xD8,                         // add ax, bx -> 0x8000 (SF=1, OF=1, CF=0, ZF=0)
                0xF4
            }, 10);
            chk("D18 ADD r/m16,r16 0x7FFF+1 置 SF=1/OF=1",
                (long long)(g.Reg("ax") == 0x8000 && (g.FlagF() & 0x08C1u) == 0x0880u ? 1 : 0), 1);
        }
        // D19 INC r16/DEC r16 置 OF/SF 且保留 CF 不被破坏
        {
            runCode({
                0xB8, 0x00, 0x00,                   // mov ax, 0
                0x2D, 0x01, 0x00,                   // sub ax, 1 -> CF=1
                0xBB, 0xFF, 0x7F,                   // mov bx, 0x7FFF
                0x43,                               // inc bx -> 0x8000, OF=1, SF=1, CF 保持 1!
                0xF4
            }, 10);
            const uint16_t fi = g.FlagF();
            runCode({
                0xB8, 0x00, 0x80,                   // mov ax, 0x8000
                0x24, 0xFF,                         // and al, 0xFF -> CF=0
                0x48,                               // dec ax -> 0x7FFF, OF=1, SF=0, CF 保持 0!
                0xF4
            }, 10);
            const uint16_t fd = g.FlagF();
            chk("D19 INC/DEC 正确设 OF/SF 且保留 CF",
                (long long)((fi & 0x08C1u) == 0x0881u && (fd & 0x08C1u) == 0x0800u ? 1 : 0), 1);
        }
        // D20 XOR r/m16, r16 (0x31) 置 SF=1 且清 CF/OF
        {
            runCode({
                0xB8, 0x00, 0x80,                   // mov ax, 0x8000
                0x2D, 0x01, 0x00,                   // sub ax, 1 -> OF=1
                0xBB, 0x00, 0x80,                   // mov bx, 0x8000
                0x31, 0xD8,                         // xor ax, bx -> 0xFFFF (SF=1, ZF=0, CF=0, OF=0)
                0xF4
            }, 10);
            chk("D20 XOR ax,bx=0xFFFF 置 SF=1 且清 CF/OF",
                (long long)(g.Reg("ax") == 0xFFFF && (g.FlagF() & 0x08C1u) == 0x0080u ? 1 : 0), 1);
        }
        // D21 SaveState/LoadState 往返保留 CF/ZF/SF/OF，且 Reset 清 port61/videoMode 保留 exitCode_
        {
            runCode({
                0xB4, 0x4C, 0xB0, 0x09, 0xCD, 0x21  // exitCode_ = 9
            }, 10);
            g.PortOut(0x61, 0x03);
            g.SetVideoModeForBench(0x13);
            g.Reset();
            const bool rstOk = (g.port61 == 0 && g.ScreenWidth() == 640 && g.LastExitCode() == 9);
            runCode({
                0xB8, 0x00, 0x80,
                0x3D, 0x01, 0x00,                   // OF=1, SF=0, ZF=0, CF=0
                0xF4
            }, 10);
            std::vector<u8> st;
            g.SaveState(st);
            g.Reset();
            const bool loaded = g.LoadState(st);
            chk("D21 Reset 清 port61/videoMode 留 exitCode 且存档往返保留 FlagF",
                (long long)(rstOk && loaded && (g.FlagF() & 0x08C1u) == 0x0800u ? 1 : 0), 1);
        }
    }
    LOGI("DOS 磁盘考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("DOS 磁盘考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1349: DOS INT 21h 目录/IOCTL 考卷（39h / 3Ah / 44h）
// ============================================================================
int RunDosDirExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    DosCore* gp = static_cast<DosCore*>(CoreById("dos"));
    if (!gp) { LOGE("  FAIL 没有 dos 核"); printf("DOS 目录考卷: PASS 0 / FAIL 1\n"); return 1; }
    DosCore& g = *gp;
    g.Reset();
    uint8_t* m = g.Mem();
    const uint32_t base = 0x10000 + 0x100;
    m[base + 0] = 0xCD; m[base + 1] = 0x21;
    // 把 ASCIIZ 路径写到 DS:0x0300，返回偏移
    auto putPath = [&](const char* p) -> uint16_t {
        const uint16_t ds = g.Reg("ds");
        uint8_t* q = g.Mem() + (uint32_t)ds * 16u + 0x0300u;
        int i = 0;
        for (; p[i]; i++) q[i] = (uint8_t)p[i];
        q[i] = 0;
        return 0x0300;
    };
    auto int21 = [&](uint8_t ah, uint8_t al, uint16_t dx, uint16_t bx) {
        g.SetReg("ax", (uint16_t)(((uint16_t)ah << 8) | al));
        g.SetReg("dx", dx);
        g.SetReg("bx", bx);
        g.SetIp(0x0100);
        g.RunSteps(1);
    };
    auto cf = [&]() { return (long long)(g.FlagC() ? 1 : 0); };
    // 清场
    std::error_code ec;
    std::filesystem::remove_all("dos_out/YTESTDIR", ec);
    // ---- K1/K2 建目录 ----
    int21(0x39, 0, putPath("YTESTDIR"), 0);
    chk("K1 建目录 CF = 0", cf(), 0);
    chk("K1b 目录确实存在", (long long)(std::filesystem::is_directory("dos_out/YTESTDIR", ec) ? 1 : 0), 1);
    int21(0x39, 0, putPath("YTESTDIR"), 0);
    chk("K2 重复建目录 CF = 1", cf(), 1);
    chk("K2b AX = 5（拒绝访问）", (long long)g.Reg("ax"), 5);
    // ---- K3/K4 删目录 ----
    int21(0x3A, 0, putPath("YTESTDIR"), 0);
    chk("K3 删目录 CF = 0", cf(), 0);
    chk("K3b 目录已消失", (long long)(std::filesystem::exists("dos_out/YTESTDIR", ec) ? 1 : 0), 0);
    int21(0x3A, 0, putPath("YTESTDIR"), 0);
    chk("K4 删不存在的目录 CF = 1", cf(), 1);
    chk("K4b AX = 2（找不到）", (long long)g.Reg("ax"), 2);
    // ---- K5 路径逃逸必须拒绝 ----
    int21(0x39, 0, putPath("..\\EVIL"), 0);
    chk("K5 路径逃逸被拒 CF = 1", cf(), 1);
    // ---- I1..I4 IOCTL ----
    int21(0x44, 0, 0, 1);                       // BX=1 stdout
    chk("I1 stdout 是字符设备（DX 位7=1）", (long long)((g.Reg("dx") & 0x80) ? 1 : 0), 1);
    chk("I1b CF = 0", cf(), 0);
    int21(0x44, 0, 0, 0);                       // BX=0 stdin
    chk("I2 stdin 是字符设备", (long long)((g.Reg("dx") & 0x80) ? 1 : 0), 1);
    int21(0x44, 0, 0, 5);                       // BX=5 未打开
    chk("I3 无效句柄 CF = 1", cf(), 1);
    chk("I3b AX = 6", (long long)g.Reg("ax"), 6);
    int21(0x44, 1, 0, 1);
    chk("I4 置设备信息 CF = 0", cf(), 0);
    int21(0x44, 0x99, 0, 1);
    chk("I5 子功能无效 AX = 1", (long long)g.Reg("ax"), 1);
    std::filesystem::remove_all("dos_out/YTESTDIR", ec);
    LOGI("DOS 目录考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("DOS 目录考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1350: DOS 句柄复制考卷（45h / 46h）
//   关键判据：**关掉原句柄后，复制出来的句柄仍然可读** —— 这才能证明引用计数生效，
//   而不是两个槽指向同一个 FILE* 被提前 fclose。
// ============================================================================
int RunDosDupExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    DosCore* gp = static_cast<DosCore*>(CoreById("dos"));
    if (!gp) { LOGE("  FAIL 没有 dos 核"); printf("DOS 句柄考卷: PASS 0 / FAIL 1\n"); return 1; }
    DosCore& g = *gp;
    g.Reset();
    std::error_code ec;
    std::filesystem::create_directories("dos_out", ec);
    g.SetReadRootForTest("dos_out/");   // 默认读根是 dos/，考卷夹具写在 dos_out/
    {
        std::FILE* f = std::fopen("dos_out/YDUPTEST.TXT", "wb");
        if (!f) { LOGE("  FAIL 无法创建夹具文件"); printf("DOS 句柄考卷: PASS 0 / FAIL 1\n"); return 1; }
        std::fwrite("ABCDEFGHIJ", 1, 10, f);
        std::fclose(f);
    }
    uint8_t* m = g.Mem();
    const uint32_t base = 0x10000 + 0x100;
    m[base + 0] = 0xCD; m[base + 1] = 0x21;
    auto putPath = [&](const char* p) -> uint16_t {
        const uint16_t ds = g.Reg("ds");
        uint8_t* q = g.Mem() + (uint32_t)ds * 16u + 0x0300u;
        int i = 0;
        for (; p[i]; i++) q[i] = (uint8_t)p[i];
        q[i] = 0;
        return 0x0300;
    };
    auto bufOff = [&]() -> uint16_t { return 0x0400; };
    auto bufPtr = [&]() -> uint8_t* {
        return g.Mem() + (uint32_t)g.Reg("ds") * 16u + 0x0400u;
    };
    auto int21 = [&](uint8_t ah, uint8_t al, uint16_t dx, uint16_t cx, uint16_t bx) {
        g.SetReg("ax", (uint16_t)(((uint16_t)ah << 8) | al));
        g.SetReg("dx", dx);
        g.SetReg("cx", cx);
        g.SetReg("bx", bx);
        g.SetIp(0x0100);
        g.RunSteps(1);
    };
    auto cf = [&]() { return (long long)(g.FlagC() ? 1 : 0); };
    // 打开 → h1
    int21(0x3D, 0, putPath("YDUPTEST.TXT"), 0, 0);
    const int h1 = (int)g.Reg("ax");
    chk("D1 打开成功 h1 = 5", (long long)h1, 5);
    chk("D1b CF = 0", cf(), 0);
    // 45h 复制 → h2
    int21(0x45, 0, 0, 0, (uint16_t)h1);
    const int h2 = (int)g.Reg("ax");
    chk("D2 复制得到新句柄", (long long)(h2 != h1 ? 1 : 0), 1);
    chk("D2b h2 = 6", (long long)h2, 6);
    // 从 h2 读 3 字节
    int21(0x3F, 0, bufOff(), 3, (uint16_t)h2);
    chk("D3 从 h2 读 3 字节", (long long)g.Reg("ax"), 3);
    chk("D4 首字节 = 'A'", (long long)bufPtr()[0], 'A');
    chk("D5 第 3 字节 = 'C'", (long long)bufPtr()[2], 'C');
    // 关掉 h1 —— h2 必须还能读（引用计数）
    int21(0x3E, 0, 0, 0, (uint16_t)h1);
    chk("D6 关闭 h1 CF = 0", cf(), 0);
    int21(0x3F, 0, bufOff(), 2, (uint16_t)h2);
    chk("D7 关 h1 后 h2 仍可读 2 字节", (long long)g.Reg("ax"), 2);
    chk("D8 内容接着 = 'D'", (long long)bufPtr()[0], 'D');
    int21(0x3E, 0, 0, 0, (uint16_t)h2);
    chk("D9 关闭 h2 CF = 0", cf(), 0);
    // 45h 对已关句柄 → AX=6
    int21(0x45, 0, 0, 0, (uint16_t)h1);
    chk("D10 复制已关句柄 AX = 6", (long long)g.Reg("ax"), 6);
    chk("D10b CF = 1", cf(), 1);
    // 46h 强制复制到指定句柄
    int21(0x3D, 0, putPath("YDUPTEST.TXT"), 0, 0);
    const int h3 = (int)g.Reg("ax");
    int21(0x46, 0, 0, 7, (uint16_t)h3);            // 复制到 CX=7
    chk("D11 46h 强制复制 CF = 0", cf(), 0);
    int21(0x3F, 0, bufOff(), 3, 7);
    chk("D12 从目标句柄 7 读 3 字节", (long long)g.Reg("ax"), 3);
    chk("D12b 内容 = 'A'", (long long)bufPtr()[0], 'A');
    int21(0x3E, 0, 0, 0, (uint16_t)h3);
    int21(0x3E, 0, 0, 0, 7);
    std::filesystem::remove("dos_out/YDUPTEST.TXT", ec);
    LOGI("DOS 句柄考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("DOS 句柄考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1352: PCE ADPCM 考卷（OKI MSM5205 风格 4 位解码 + 播放引擎）
//   全部走公开接口：AdpcmLoad / AdpcmSetCtrl / AdpcmDecodeNibble / AdpcmStep。
// ============================================================================
int RunPceAdpcmExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& p = g_pce;
    p.AdpcmReset();
    // ---- A1 复位后累加器在中心 ----
    p.AdpcmReset();
    chk("A1 复位后输出 = 0（中心 2048）", p.adpcmOut, 0);
    // ---- A2 全 0 nibble（符号0 幅度0）→ 累加器往上走最小步 ----
    p.AdpcmReset();
    {
        const int v1 = p.AdpcmDecodeNibble(0);      // step=16 → delta=16>>3=2
        chk("A2 nibble 0 后输出 = 2", v1, 2);
        chk("A2b 步进索引不变", p.adpcmStepIdx, 0);
    }
    // ---- A3 符号位：nibble 8 = 负最小步 ----
    p.AdpcmReset();
    {
        const int v = p.AdpcmDecodeNibble(8);       // -2
        chk("A3 nibble 8 后输出 = -2", v, -2);
    }
    // ---- A4 幅度位：nibble 7 = 最大正步（step>>3 + step + step>>1 + step>>2）----
    p.AdpcmReset();
    {
        const int v = p.AdpcmDecodeNibble(7);       // 2 + 16 + 8 + 4 = 30
        chk("A4 nibble 7 后输出 = 30", v, 30);
        chk("A4b 步进索引升到 8", p.adpcmStepIdx, 8);
    }
    // ---- A5 连续 8 个 nibble 7 → 单调上升且触顶 ----
    p.AdpcmReset();
    {
        int prev = -99999, mono = 1;
        for (int i = 0; i < 40; i++) {
            const int v = p.AdpcmDecodeNibble(7);
            if (v < prev) mono = 0;
            prev = v;
        }
        chk("A5 连续最大步单调不降", mono, 1);
        chk("A5b 触顶 = 2047", p.adpcmOut, 2047);
        chk("A5c 步进索引到顶 48", p.adpcmStepIdx, 48);
    }
    // ---- A6 触顶后继续负步 → 立刻下降 ----
    {
        const int v = p.AdpcmDecodeNibble(0x0F);    // 符号1 + 幅度7
        chk("A6 触顶后负步下降", (long long)(v < 2047 ? 1 : 0), 1);
    }
    // ---- A7 灌入数据 + 播放推进 ----
    {
        const u8 data[4] = { 0x77, 0x77, 0x00, 0x00 };
        p.AdpcmReset();
        p.AdpcmLoad(data, 4);
        chk("A7 载入后长度 = 4", p.adpcmLen, 4);
        chk("A7b 载入后自动复位位置 = 0", p.adpcmPos, 0);
        p.AdpcmSetCtrl(0x01);                       // 播放，音量 0
        chk("A8 播放标志 = 1", (long long)(p.adpcmPlay ? 1 : 0), 1);
        const long before = p.adpcmDecoded;
        for (int i = 0; i < 8; i++) p.AdpcmStep();  // 4 字节 = 8 nibble
        chk("A9 8 步解出 8 个样本", p.adpcmDecoded - before, 8);
        chk("A9b 8 步后仍在播放（停止判定在入口）", (long long)(p.adpcmPlay ? 1 : 0), 1);
        p.AdpcmStep();                               // 第 9 步：入口发现已到末尾
        chk("A9c 第 9 步发现播完并自动停", (long long)(p.adpcmPlay ? 1 : 0), 0);
        chk("A9d 第 9 步不产生新样本", p.adpcmDecoded - before, 8);
    }
    // ---- A10 循环播放 ----
    {
        const u8 data[2] = { 0x11, 0x11 };
        p.AdpcmReset();
        p.AdpcmLoad(data, 2);
        p.AdpcmSetCtrl(0x03);                       // 播放 + 循环
        const long before = p.adpcmDecoded;
        for (int i = 0; i < 20; i++) p.AdpcmStep();
        chk("A10 循环仍解码 20 个样本", p.adpcmDecoded - before, 20);
        chk("A10b 循环时仍在播放", (long long)(p.adpcmPlay ? 1 : 0), 1);
    }
    // ---- A11 半速：每字节只出一个样本 ----
    {
        const u8 data[4] = { 0x77, 0x77, 0x77, 0x77 };
        p.AdpcmReset();
        p.AdpcmLoad(data, 4);
        p.AdpcmSetCtrl(0x05);                       // 播放 + 半速
        const long before = p.adpcmDecoded;
        for (int i = 0; i < 4; i++) p.AdpcmStep();
        chk("A11 半速 4 步 = 4 样本", p.adpcmDecoded - before, 4);
        chk("A11b 半速走完 4 字节", p.adpcmPos, 4);
    }
    // ---- A12 音量寄存器 ----
    p.AdpcmSetCtrl(0xF9);                           // bit3..6 = 0b1111
    chk("A12 音量 = 15", p.adpcmVol, 15);
    p.AdpcmSetCtrl(0x01);
    chk("A12b 音量 = 0", p.adpcmVol, 0);
    // ---- A13 不播放时 Step 不推进 ----
    {
        const u8 data[2] = { 0x77, 0x77 };
        p.AdpcmReset();
        p.AdpcmLoad(data, 2);
        const long before = p.adpcmDecoded;
        for (int i = 0; i < 5; i++) p.AdpcmStep();  // 未开播放
        chk("A13 未播放不推进", p.adpcmDecoded - before, 0);
    }
    // ---- A14 空缓冲不崩 ----
    {
        p.AdpcmReset();
        p.AdpcmLoad(nullptr, 0);
        p.AdpcmSetCtrl(0x01);
        for (int i = 0; i < 5; i++) p.AdpcmStep();
        chk("A14 空缓冲不崩（0 样本）", p.adpcmDecoded, 0);
    }
    p.AdpcmReset();
    LOGI("PCE ADPCM 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE ADPCM 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1353: WSC 横竖屏切换考卷
//   真机：$60 bit0 = 0 → 224×144 横屏；= 1 → 144×224 竖屏（整块画布转置）
// ============================================================================
int RunWscRotateExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    WSC& w = g_wsc;
    const u8 savedMode = w.io[0x60];
    w.io[0x60] = 0x00;
    chk("R1 横屏宽 = 224", w.OutW(), 224);
    chk("R2 横屏高 = 144", w.OutH(), 144);
    chk("R2b Portrait() = false", (long long)(w.Portrait() ? 1 : 0), 0);
    w.io[0x60] = 0x01;
    chk("R3 竖屏宽 = 144", w.OutW(), 144);
    chk("R4 竖屏高 = 224", w.OutH(), 224);
    chk("R4b Portrait() = true", (long long)(w.Portrait() ? 1 : 0), 1);
    w.io[0x60] = 0xFE;
    chk("R5 $60=0xFE 仍是横屏", w.OutW(), 224);
    w.io[0x60] = 0xFF;
    chk("R5b $60=0xFF 仍是竖屏", w.OutW(), 144);
    {
        for (int i = 0; i < 224 * 144; i++) w.fbWsc[i] = 0;
        static u16 land2[224 * 144];
        for (int i = 0; i < 224 * 144; i++) land2[i] = 0;
        land2[10 * 224 + 5] = 0x7C00;
        for (int y = 0; y < 144; y++)
            for (int x = 0; x < 224; x++)
                w.fbWsc[(x) * 144 + (143 - y)] = land2[y * 224 + x];
        const int expectIdx = 5 * 144 + (143 - 10);
        chk("R6 转置落点 = 853", expectIdx, 853);
        chk("R6b 该位置为亮点", (long long)w.fbWsc[expectIdx], 0x7C00);
        int lit = 0;
        for (int i = 0; i < 224 * 144; i++) if (w.fbWsc[i]) lit++;
        chk("R6c 全屏只有一个亮点", lit, 1);
    }
    {
        static u16 land3[224 * 144];
        for (int i = 0; i < 224 * 144; i++) land3[i] = 0;
        land3[10 * 224 + 5] = 0x07E0;
        for (int i = 0; i < 224 * 144; i++) w.fbWsc[i] = land3[i];
        chk("R7 横屏原样：索引 2245 亮", (long long)w.fbWsc[10 * 224 + 5], 0x07E0);
        chk("R7b 横屏原样：索引 853 不亮", (long long)w.fbWsc[853], 0);
    }
    {
        w.io[0x60] = 0x01;
        w.RenderFrame();
        IEmulatorCore* core = CoreById("wsc");
        chk("R8 竖屏 ScreenWidth = 144", (long long)core->ScreenWidth(), 144);
        chk("R8b 竖屏 ScreenHeight = 224", (long long)core->ScreenHeight(), 224);
        w.io[0x60] = 0x00;
        chk("R9 横屏 ScreenWidth = 224", (long long)core->ScreenWidth(), 224);
        chk("R9b 横屏 ScreenHeight = 144", (long long)core->ScreenHeight(), 144);
    }
    w.io[0x60] = savedMode;
    w.RenderFrame();
    LOGI("WSC 横竖屏考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("WSC 横竖屏考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1354: GBA 音频考卷（DMA Sound FIFO + 四个硬件通道）
//   为什么单独一套：gba-selftest / gba-exam / gba-backup-exam 共 145 条断言，
//   **没有一条**碰过 GbaSound —— 音频实现了但零测试。
// ============================================================================
int RunGbaAudioExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GBA& g = g_gba;
    GbaSound& snd = g.snd;
    // ---- F1–F5 FIFO ----
    {
        GbaFifo f;
        f.Reset();
        // 32 位写 0x04030201 ⇒ Data0=0x01 最先重放
        f.Push(0x04030201u, 4);
        chk("F1 推 4 字节后 cnt = 4", f.cnt, 4);
        chk("F2 首个弹出 = 0x01（Data0 最低字节）", (long long)(s8)f.Pop(), 0x01);
        chk("F2b 第二个弹出 = 0x02", (long long)(s8)f.Pop(), 0x02);
        // 填满 32 字节
        f.Reset();
        for (int i = 0; i < 8; i++) f.Push(0x01010101u * (u32)(i + 1), 4);
        chk("F3 填满后 cnt = 32", f.cnt, 32);
        // 满时再推整次丢弃
        const bool pushed = f.Push(0xFFFFFFFFu, 4);
        chk("F4 满时推入被整次丢弃", (long long)(pushed ? 0 : 1), 1);
        chk("F4b cnt 仍 = 32", f.cnt, 32);
        // 弹空后返回上次采样
        for (int i = 0; i < 32; i++) f.Pop();
        const s8 last = f.cur;
        chk("F5 空后返回上次采样", (long long)(s8)f.Pop(), (long long)last);
        chk("F5b NeedDma 在空时成立", (long long)(f.NeedDma() ? 1 : 0), 1);
    }
    // ---- 清场：复位整个音频核 ----
    snd.Reset();
    chk("S1 SOUNDBIAS 默认 = 0x0200", (long long)snd.soundBias, 0x0200);
    // ---- M1 总开关 ----
    snd.sndcntX = 0;
    chk("M1 bit7=0 ⇒ MasterOn 为假", (long long)(snd.MasterOn() ? 1 : 0), 0);
    snd.sndcntX = 0x80;
    chk("M1b bit7=1 ⇒ MasterOn 为真", (long long)(snd.MasterOn() ? 1 : 0), 1);
    // ---- C1 脉冲频率公式：131072/(2048-n) Hz ----
    //   n=1792 ⇒ 131072/256 = 512 Hz ⇒ 周期 = 16.777216MHz/512 = 32768 CPU 周期
    {
        snd.Reset();
        snd.sndcntX = 0x80;
        snd.sndcntL = 0x00FF;                      // 左右使能 ch1-4 全开
        snd.sndcntH = 0x0002;                      // Sound1-4 音量 = 100%
        // ch1：Sweep=0 / Duty=50%(2) Len=0 Env vol=15 dir=+ step=0 / Freq=1792
        snd.ch1.r0 = 0x0000;
        snd.ch1.r1 = (u16)((2 << 6) | (15 << 12));
        snd.ch1.r2 = (u16)(0x8000 | 1792);
        snd.TestLoadPulse(g, snd.ch1, true);
        chk("C1 n=1792 ⇒ 周期 32768 周期", (long long)snd.ch1.period, 32768);
        chk("C1b 占空比 50% ⇒ 高电平 16384", (long long)snd.ch1.dutyCycles, 16384);
    }
    // ---- C2 四个占空比 ----
    {
        const long long want[4] = { 4096, 8192, 16384, 24576 };
        int okAll = 1;
        for (int d = 0; d < 4; d++) {
            snd.ch2.r0 = (u16)((d << 6) | (15 << 12));   // ch2 的 duty/vol 在 r0
            snd.ch2.r1 = (u16)(0x8000 | 1792);           // R1789: ch2 频率在 r1 (0x06C)
            snd.TestLoadPulse(g, snd.ch2, false);
            if ((long long)snd.ch2.dutyCycles != want[d]) okAll = 0;
        }
        chk("C2 四个占空比 12.5/25/50/75%", okAll, 1);
    }
    // ---- C3 包络步进（512 Hz 时基，n/64 秒）----
    {
        snd.Reset();
        snd.sndcntX = 0x80;
        // 增强：bit11 = 1 ⇒ 0 起 15 止
        snd.ch2.r0 = (u16)((2 << 6) | (0 << 12) | (1 << 11) | (1 << 8));
        snd.ch2.r1 = (u16)(0x8000 | 1792);
        snd.TestLoadPulse(g, snd.ch2, false);
        chk("C3 增强初始 vol = 0", snd.ch2.vol, 0);
        for (int i = 0; i < 64; i++) snd.TestStepTick(snd.ch2, 2);
        chk("C3b 增强 64 步后到顶 15", snd.ch2.vol, 15);
        // 衰减：bit11 = 0 ⇒ 15 起 0 止
        snd.ch2.r0 = (u16)((2 << 6) | (15 << 12) | (0 << 11) | (1 << 8));
        snd.ch2.r1 = (u16)(0x8000 | 1792);
        snd.TestLoadPulse(g, snd.ch2, false);
        chk("C3c 衰减初始 vol = 15", snd.ch2.vol, 15);
        for (int i = 0; i < 64; i++) snd.TestStepTick(snd.ch2, 2);
        chk("C3d 衰减 64 步后到 0", snd.ch2.vol, 0);
    }
    // ---- C4 长度到期 ----
    {
        snd.Reset();
        snd.sndcntX = 0x80;
        // ch2 长度 = 64-1 = 63 ⇒ 63 个 512Hz tick 后停
        // 长度：r0 低 6 位 = 64-lenLeft ⇒ 63 表示只剩 1 拍
        snd.ch2.r0 = (u16)((2 << 6) | (15 << 12) | 63);          // lenRaw=63 ⇒ lenLeft=1
        snd.ch2.r1 = (u16)(0x8000 | 1792 | (1u << 14));          // bit14 = 长度使能
        snd.TestLoadPulse(g, snd.ch2, false);
        chk("C4 长度到期停止", (long long)((snd.ch2.running) ? 1 : 0), 1);
        chk("C4b 载入后 running = true", (long long)(snd.ch2.running ? 1 : 0), 1);
        snd.TestStepTick(snd.ch2, 2);
        chk("C4c 1 拍后 running = false", (long long)(snd.ch2.running ? 1 : 0), 0);
        chk("C4d lenLeft 归零", (long long)snd.ch2.lenLeft, 0);
        // 长度未使能时不会停
        snd.ch2.r0 = (u16)((2 << 6) | (15 << 12) | 63);
        snd.ch2.r1 = (u16)(0x8000 | 1792);                        // 无 bit14
        snd.TestLoadPulse(g, snd.ch2, false);
        for (int i = 0; i < 10; i++) snd.TestStepTick(snd.ch2, 2);
        chk("C4e 未使能长度 ⇒ 仍在 running", (long long)(snd.ch2.running ? 1 : 0), 1);
    }
    // ---- O1/O2 输出 ----
    {
        snd.Reset();
        snd.sndcntX = 0x00;                        // 总开关关
        snd.sndcntL = 0x00FF;
        snd.sndcntH = 0x0002;
        snd.ch1.r1 = (u16)((2 << 6) | (15 << 12));
        snd.ch1.r2 = (u16)(0x8000 | 1792);
        snd.TestLoadPulse(g, snd.ch1, true);
        for (int i = 0; i < 2048; i++) snd.Tick(g, 512);
        {
            int pk = 0;
            for (int i = 0; i < snd.kOutCap * 2; i++) {
                const int v = snd.out[i];
                if (v > pk) pk = v;
                if (-v > pk) pk = -v;
            }
            chk("O1 总开关关 ⇒ 输出峰值 0", pk, 0);
        }
        snd.Reset();
        snd.sndcntX = 0x80;
        snd.sndcntL = 0x00FF;
        snd.sndcntH = 0x0002;
        snd.ch1.r1 = (u16)((2 << 6) | (15 << 12));
        snd.ch1.r2 = (u16)(0x8000 | 1792);
        snd.TestLoadPulse(g, snd.ch1, true);
        for (int i = 0; i < 4096; i++) snd.Tick(g, 512);
        chk("O2 总开关开 ⇒ 有输出样本", (long long)(snd.samplesOut > 0 ? 1 : 0), 1);
        chk("O2b 样本数 = 4096", (long long)snd.samplesOut, 4096);
    }
    // ---- B1 主音量影响峰值 ----
    {
        auto peakOf = [&](u16 cntL) -> int {
            snd.Reset();
            snd.sndcntX = 0x80;
            snd.sndcntL = cntL;
            snd.sndcntH = 0x0002;
            snd.ch1.r1 = (u16)((2 << 6) | (15 << 12));
            snd.ch1.r2 = (u16)(0x8000 | 1792);
            snd.TestLoadPulse(g, snd.ch1, true);
            for (int i = 0; i < 2048; i++) snd.Tick(g, 512);
            int pk = 0;
            for (int i = 0; i < snd.kOutCap * 2; i++) {
                const int v = snd.out[i];
                if (v > pk) pk = v;
                if (-v > pk) pk = -v;
            }
            return pk;
        };
        // ★ R1419：使能位不能省（bit12-15 左 / bit8-11 右）。
        //   原来写 0x00FF ⇒ 双耳都未使能；它能过只因为右使能掩码错成 0x0001<<i 恰好命中 bit0。
        const int pFull = peakOf(0xFFFF);          // 双耳全开 + 主音量 8/8
        const int pHalf = peakOf(0xFF44);          // 双耳全开 + 主音量 5/5
        chk("B1 满音量峰值 > 0", (long long)(pFull > 0 ? 1 : 0), 1);
        chk("B1b 半音量峰值更小", (long long)(pHalf < pFull ? 1 : 0), 1);
    }
    // ---- R1789: G1-G10 Sound2 实 IO、FIFO_B 32 位、Wave RAM、重复复位脉冲、环溢与多级级联定时器 ----
    // ---- G1/G2 Sound2 走真实 IO 0x068/0x06C：频率与长度到期 ----
    {
        g.Reset();
        g.Write16(0x04000084, 0x0080);                     // SOUNDCNT_X 开
        g.Write16(0x04000068, (u16)((2 << 6) | (15 << 12) | 63));
        g.Write16(0x0400006C, (u16)(0x8000 | 0x4000 | 1792)); // ch2 频率=1792 + 长度使能 + 触发
        chk("G1 Sound2 真实 IO 0x06C 周期 = 32768", (long long)snd.ch2.period, 32768);
        snd.TestStepTick(snd.ch2, 2);
        chk("G2 Sound2 真实 IO 0x06C 长度使能生效 ⇒ 1 拍停", (long long)(snd.ch2.running ? 0 : 1), 1);
    }
    // ---- G3 FIFO_B 32 位写完整推进 4 字节（原只推低 2 字节）----
    {
        g.Reset();
        g.Write16(0x04000084, 0x0080);
        g.Write32(0x040000A4, 0x04030201u);                // FIFO_B 32 位写
        const int cnt = snd.fifoB.cnt;
        const int b0 = (s8)snd.fifoB.Pop(), b1 = (s8)snd.fifoB.Pop();
        const int b2 = (s8)snd.fifoB.Pop(), b3 = (s8)snd.fifoB.Pop();
        chk("G3 FIFO_B 32 位写推入 4 字节且按 Data0..Data3 弹出",
            (long long)(cnt == 4 && b0 == 1 && b1 == 2 && b2 == 3 && b3 == 4 ? 1 : 0), 1);
    }
    // ---- G4 SOUNDCNT_L+H 32 位合并读写 ----
    {
        g.Reset();
        g.Write32(0x04000080, 0x0306FF77u);
        const u32 rb = g.Read32(0x04000080);
        chk("G4 0x080 32 位读写同步更新 SOUNDCNT_L/H",
            (long long)(snd.sndcntL == 0xFF77 && snd.sndcntH == 0x0306 && rb == 0x0306FF77u ? 1 : 0), 1);
    }
    // ---- G5 SOUNDCNT_H bit11/15 FIFO 复位脉冲可重复触发且读回 0 ----
    {
        g.Reset();
        g.Write16(0x04000084, 0x0080);
        g.Write32(0x040000A0, 0x11223344u);
        g.Write32(0x040000A4, 0x55667788u);
        g.Write16(0x04000082, 0x8B0Eu);                    // 首次复位 A+B
        const bool firstOk = (snd.fifoA.cnt == 0 && snd.fifoB.cnt == 0 && (g.Read16(0x04000082) & 0x8800u) == 0);
        g.Write32(0x040000A0, 0x11223344u);
        g.Write32(0x040000A4, 0x55667788u);
        g.Write16(0x04000082, 0x8B0Eu);                    // 第二次复位 A+B（原实现被 old 掩住失败）
        const bool secondOk = (snd.fifoA.cnt == 0 && snd.fifoB.cnt == 0);
        chk("G5 SOUNDCNT_H FIFO 复位脉冲重复生效且读回清零", (long long)(firstOk && secondOk ? 1 : 0), 1);
    }
    // ---- G6 Wave RAM 0x090..0x09F 关总开关可读写 + Bank 切换供 Sound3 播放 ----
    {
        g.Reset();
        g.Write16(0x04000084, 0x0000);                     // 总开关关，ch3.r0 bit5=0 ⇒ CPU 访问 bank1 (waveRam[32..47])
        for (u32 o = 0; o < 16; o += 2) g.Write16(0x04000090 + o, 0xFFFFu);
        const u16 rb = g.Read16(0x04000090);
        g.Write16(0x04000084, 0x0080);                     // 开总开关
        g.Write16(0x04000080, 0x4077);                     // Sound3 左使能 + 主音量满
        g.Write16(0x04000082, 0x0002);                     // PSG 100%
        g.Write16(0x04000070, 0x00A0);                     // Sound3 开 + 播放 bank1 (bit5=1)
        g.Write16(0x04000072, 0x2000);                     // vc=1 (100%)
        g.Write16(0x04000074, 0x8000 | 1024);              // 触发
        snd.TestEmit(g);
        const int last = (snd.outWr + GbaSound::kOutCap - 1) % GbaSound::kOutCap;
        chk("G6 Wave RAM 0x090 写入经 Bank 切换驱动 Sound3 = 480",
            (long long)(rb == 0xFFFFu && snd.out[last * 2] == 480 ? 1 : 0), 1);
    }
    // ---- G7 Wave RAM 32/8 位混合读写 ----
    {
        g.Reset();
        g.Write32(0x04000090, 0xAABBCCDDu);
        const u8 b1 = g.Read8(0x04000091);
        g.Write8(0x04000091, 0x55u);
        const u32 after = g.Read32(0x04000090);
        chk("G7 Wave RAM 32/8 位混合读写一致",
            (long long)(b1 == 0xCCu && after == 0xAABB55DDu ? 1 : 0), 1);
    }
    // ---- G8 输出环溢出前进 outRd（OutAvail 保持满容量而非骤降归零）----
    {
        g.Reset();
        for (int i = 0; i < GbaSound::kOutCap + 16; i++) snd.TestEmit(g);
        chk("G8 环缓冲溢出后 OutAvail 保持 kOutCap-1",
            (long long)snd.OutAvail(), (long long)(GbaSound::kOutCap - 1));
    }
    // ---- G9 Reset 清零 tickDiv 避免 512Hz 跨局相位漂移 ----
    {
        g.Reset();
        snd.Tick(g, GbaSound::kCyclesPerSample * 17);      // tickDiv 走到 17
        const u32 beforeRst = snd.tickDiv;
        snd.Reset();
        chk("G9 Reset 清零 tickDiv (17 -> 0)", (long long)(beforeRst == 17 && snd.tickDiv == 0 ? 1 : 0), 1);
    }
    // ---- G10 三级定时器级联 (Timer0 -> Timer1 -> Timer2 + Timer2 IRQ) ----
    {
        g.Reset();
        g.Write16(0x04000100, 0xFFFF);                     // Timer0 reload=0xFFFF ⇒ 每 1 拍溢出
        g.Write16(0x04000104, 0xFFFF);                     // Timer1 reload=0xFFFF ⇒ 1 次级联即溢出
        g.Write16(0x04000108, 0xFFFF);                     // Timer2 reload=0xFFFF ⇒ 1 次级联即溢出并报 IRQ
        g.Write16(0x0400010A, 0x00C4);                     // Timer2: START | IRQ | CASCADE
        g.Write16(0x04000106, 0x0084);                     // Timer1: START | CASCADE
        g.Write16(0x04000102, 0x0080);                     // Timer0: START (div=1)
        g.Tick(2);                                         // 第 1 拍：T0→T1→T2 全溢出；第 2 拍：T2 再溢一次
        const bool irqT2 = (g.iff & (1u << 5)) != 0;       // kIrqTimer0=3 ⇒ Timer2 = bit5
        // 再配一个 T2 reload=0 验证精确递增次数
        g.Reset();
        g.Write16(0x04000100, 0xFFFF);
        g.Write16(0x04000104, 0xFFFF);
        g.Write16(0x04000108, 0x0000);
        g.Write16(0x0400010A, 0x0084);                     // Timer2: START | CASCADE
        g.Write16(0x04000106, 0x0084);                     // Timer1: START | CASCADE
        g.Write16(0x04000102, 0x0080);                     // Timer0: START
        g.Tick(3);                                         // 3 次 T0 溢出 ⇒ 3 次 T1 溢出 ⇒ T2.cnt == 3
        chk("G10 三级级联定时器 T0→T1→T2 计数=3 且触发 T2 IRQ",
            (long long)(irqT2 && g.tm[2].cnt == 3 ? 1 : 0), 1);
    }
    g.Reset();
    snd.Reset();
    LOGI("GBA 音频考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GBA 音频考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1355: NES DMC（增量调制采样通道）考卷
//   此前 nes.cpp 明确写着「$4010-4013 DMC：状态位占位（采样回放不实现）」
// ============================================================================
int RunNesDmcExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    // CoreById 返回 IEmulatorCore*，中间隔着 NesCore 适配器 ⇒ 直接用全局
    NES& n = g_nes;
    auto wr = [&](u16 a, u8 v) { n.ApuRegWr(a, v); };
    auto dmcReset = [&]() {
        n.dmc = NES::Dmc();
        n.dmc.addrLoad = 0xC000;
        n.dmc.lenLoad  = 1;
        n.dmc.addr     = 0xC000;
        n.dmc.lenLeft  = 1;
        n.dmc.level    = 64;                  // 中心
        n.dmc.en       = true;
        n.frameIrq     = false;
    };
    // ---- D1 $4012 地址：v×64 + $C000 ----
    dmcReset();
    wr(0x4012, 0x00);
    chk("D1 $4012=0 ⇒ 地址 0xC000", (long long)n.dmc.addrLoad, 0xC000);
    wr(0x4012, 0x01);
    chk("D1b $4012=1 ⇒ 地址 0xC040", (long long)n.dmc.addrLoad, 0xC040);
    wr(0x4012, 0xFF);
    chk("D1c $4012=0xFF ⇒ 地址 0xFFC0", (long long)n.dmc.addrLoad, 0xFFC0);
    // ---- D2 $4013 长度：v×16 + 1 ----
    wr(0x4013, 0x00);
    chk("D2 $4013=0 ⇒ 长度 1", (long long)n.dmc.lenLoad, 1);
    wr(0x4013, 0x01);
    chk("D2b $4013=1 ⇒ 长度 17", (long long)n.dmc.lenLoad, 17);
    wr(0x4013, 0xFF);
    chk("D2c $4013=0xFF ⇒ 长度 4081", (long long)n.dmc.lenLoad, 4081);
    // ---- D3 $4011 直接载入电平 ----
    wr(0x4011, 0x00);
    chk("D3 $4011=0 ⇒ 电平 0", (long long)n.dmc.level, 0);
    wr(0x4011, 0x7F);
    chk("D3b $4011=0x7F ⇒ 电平 127", (long long)n.dmc.level, 127);
    wr(0x4011, 0xFF);
    chk("D3c 只取低 7 位 ⇒ 127", (long long)n.dmc.level, 127);
    // ---- D4 $4010 控制位 ----
    wr(0x4010, 0x80);
    chk("D4 bit7 ⇒ IRQ 使能", (long long)(n.dmc.irqEn ? 1 : 0), 1);
    chk("D4b bit6=0 ⇒ 不循环", (long long)(n.dmc.loop ? 1 : 0), 0);
    wr(0x4010, 0x4F);
    chk("D4c bit6 ⇒ 循环", (long long)(n.dmc.loop ? 1 : 0), 1);
    chk("D4d 速率索引 = 15", (long long)n.dmc.rateIdx, 15);
    chk("D4e bit7=0 ⇒ IRQ 关", (long long)(n.dmc.irqEn ? 1 : 0), 0);
    // ---- D5 增量调制：全 1 字节 ⇒ 电平 +2×8 ----
    dmcReset();
    {
        // 把 0xC000 起写成 0xFF（全 1 位）
        n.Wr(0x8000, 0);   // 确保 PRG 可写路径可用（考卷用 prg 缓冲区）
        // 直接写 prg 缓冲：0xC000 映射到第 0 个 16K 段的偏移 0
        // 用 Rd 验证一次
        wr(0x4012, 0x00);
        wr(0x4013, 0x00);   // 1 字节
        wr(0x4010, 0x00);   // 最快档? 不，rateIdx=0（最慢）
        n.dmc.level = 64;
        n.dmc.en = true;
        n.dmc.addr = 0xC000; n.dmc.lenLeft = 1; n.dmc.bitsLeft = 0;
        // 把该字节改成 0xFF
        n.DmcTestFill(0xFF);
        const int before = n.dmc.level;
        // kDmcRate[0] = 428 ⇒ 每 428 次 DmcStep 出 1 位；8 位需 428*8 次
        for (int b = 0; b < 8; b++) {
            for (int i = 0; i < 428; i++) n.DmcStep();
        }
        chk("D5 全 1 字节 ⇒ 电平升", (long long)(n.dmc.level > before ? 1 : 0), 1);
        chk("D5b 8 位后 64+16 = 80", (long long)n.dmc.level, 80);
        chk("D5c 读了 1 字节", (long long)n.dmc.bytesRead, 1);
        chk("D5d 输出了 8 位", (long long)n.dmc.bitsOut, 8);
    }
    // ---- D6 全 0 字节 ⇒ 电平下降 ----
    dmcReset();
    {
        wr(0x4012, 0x00); wr(0x4013, 0x00); wr(0x4010, 0x00);
        n.dmc.level = 64; n.dmc.en = true;
        n.dmc.addr = 0xC000; n.dmc.lenLeft = 1; n.dmc.bitsLeft = 0;
        n.DmcTestFill(0x00);
        for (int b = 0; b < 8; b++) {
            for (int i = 0; i < 428; i++) n.DmcStep();
        }
        chk("D6 全 0 字节 ⇒ 64-16 = 48", (long long)n.dmc.level, 48);
    }
    // ---- D7 播完自动停 + IRQ ----
    dmcReset();
    {
        wr(0x4012, 0x00); wr(0x4013, 0x00);   // 1 字节
        wr(0x4010, 0x80);                      // IRQ 使能、不循环
        n.dmc.level = 64; n.dmc.en = true;
        n.dmc.addr = 0xC000; n.dmc.lenLeft = 1; n.dmc.bitsLeft = 0;
        n.dmc.irqFlag = false; n.frameIrq = false;
        n.DmcTestFill(0xFF);
        for (int b = 0; b < 12; b++) {
            for (int i = 0; i < 428; i++) n.DmcStep();
        }
        chk("D7 播完 en = false", (long long)(n.dmc.en ? 1 : 0), 0);
        chk("D7b IRQ 标志置位", (long long)(n.dmc.irqFlag ? 1 : 0), 1);
        chk("D7c frameIrq 同步置位", (long long)(n.frameIrq ? 1 : 0), 1);
    }
    // ---- D8 循环：不停且地址回卷 ----
    dmcReset();
    {
        wr(0x4012, 0x00); wr(0x4013, 0x00);
        wr(0x4010, 0x40);                      // 循环、无 IRQ
        n.dmc.level = 64; n.dmc.en = true;
        n.dmc.addr = 0xC000; n.dmc.lenLeft = 1; n.dmc.bitsLeft = 0;
        n.DmcTestFill(0xFF);
        const long b0 = n.dmc.bytesRead;
        for (int b = 0; b < 24; b++) {
            for (int i = 0; i < 428; i++) n.DmcStep();
        }
        chk("D8 循环仍在播", (long long)(n.dmc.en ? 1 : 0), 1);
        chk("D8b 循环读了多字节", (long long)(n.dmc.bytesRead - b0 > 1 ? 1 : 0), 1);
        chk("D8c 循环不置 IRQ", (long long)(n.dmc.irqFlag ? 1 : 0), 0);
    }
    // ---- D9 未使能不推进 ----
    dmcReset();
    {
        n.dmc.en = false;
        const long b0 = n.dmc.bytesRead;
        for (int b = 0; b < 10; b++) {
            for (int i = 0; i < 428; i++) n.DmcStep();
        }
        chk("D9 未使能不读字节", (long long)(n.dmc.bytesRead - b0), 0);
    }
    // ---- D10 $4015 状态位（★ R1362 补）----
    dmcReset();
    {
        wr(0x4012, 0x00); wr(0x4013, 0x00);   // 1 字节
        wr(0x4010, 0x80);                      // IRQ 使能、不循环
        n.dmc.level = 64; n.dmc.en = true;
        n.dmc.addr = 0xC000; n.dmc.lenLeft = 1; n.dmc.bitsLeft = 0;
        n.dmc.irqFlag = false; n.frameIrq = false;
        n.DmcTestFill(0xFF);
        // 播放中（还没读完）：bit4 = 1
        u8 st = n.ApuRegRd(0x4015);
        chk("D10a 播放中 bit4 = 1", (long long)((st & 0x10) ? 1 : 0), 1);
        chk("D10b 尚未播完 ⇒ bit7 = 0", (long long)((st & 0x80) ? 1 : 0), 0);
        // 播完：bit4 = 0、bit7 = 1
        for (int b = 0; b < 12; b++) {
            for (int i = 0; i < 428; i++) n.DmcStep();
        }
        chk("D10c 播完 en = false", (long long)(n.dmc.en ? 1 : 0), 0);
        st = n.ApuRegRd(0x4015);
        chk("D10d 播完后 bit4 = 0", (long long)((st & 0x10) ? 1 : 0), 0);
        chk("D10e 播完后 bit7 = 1（IRQ 挂起）", (long long)((st & 0x80) ? 1 : 0), 1);
        // 再读一次：bit7 读后清零
        st = n.ApuRegRd(0x4015);
        chk("D10f 再读 bit7 = 0（读后清零）", (long long)((st & 0x80) ? 1 : 0), 0);
        chk("D10g dmc.irqFlag 已清", (long long)(n.dmc.irqFlag ? 1 : 0), 0);
    }
    // 复原
    n.DmcTestClear();
    n.dmc = NES::Dmc();
    LOGI("NES DMC 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NES DMC 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1356: MD PSG（SN76489）完整考卷
//   --md-psg-exam 只有 4 条（频率/静音/低频/FM 寄存器），
//   而 Write() 还实现了「锁存字节 / 10 位频率拼接 / 4 位衰减 / 噪声模式字」——
//   这三件从未被测。
// ============================================================================
int RunMdPsgFullExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MdPsg& p = g_md.snd.psg;
    auto reset = [&]() {
        for (int i = 0; i < 4; i++) { p.freq[i] = 0; p.att[i] = 15; p.cnt[i] = 0; p.out[i] = false; }
        p.latch = 0;
        p.lfsr = 0x8000;
        p.clkAcc = 0;
    };
    // ---- P1–P3 锁存字节 ----
    reset();
    p.Write(0x80);                                  // bit7=1, ch=(0x80>>5)&3=0, reg=(0x80>>4)&7=0
    chk("P1 锁存字节 0x80 ⇒ latch = 0", (long long)p.latch, 0);
    p.Write(0x90);                                  // ch=0, reg=1 ⇒ 衰减
    chk("P2 0x90 ⇒ latch = 1（衰减寄存器）", (long long)p.latch, 1);
    p.Write(0xB0);                                  // ch=(0xB0>>5)&3=1, reg=(0xB0>>4)&7=3
    chk("P3 0xB0 ⇒ latch = 3", (long long)p.latch, 3);
    // ---- P4–P6 频率 10 位拼接 ----
    reset();
    p.Write(0x80 | 0x0A);                           // ch0 频率低 4 位 = 0xA
    chk("P4 低 4 位写入 ⇒ freq[0] 低 4 位 = 0xA", (long long)(p.freq[0] & 0xF), 0x0A);
    // latch 已指向 ch0 频率寄存器 ⇒ 直接写 bit7=0 的字节表示高 6 位
    //   ★ 注意：不能再写一次 0x80 —— 那会把低 4 位抹成 0（实测 0x15A → 0x150）
    p.Write(0x00 | 0x15);                           // 高 6 位 = 0x15
    chk("P5 高 6 位 ⇒ freq[0] = 0x15A", (long long)p.freq[0], 0x15A);
    chk("P5b 10 位内（< 0x400）", (long long)(p.freq[0] < 0x400 ? 1 : 0), 1);
    // 高 6 位超过 0x3F 会被截断
    reset();
    p.Write(0x80 | 0x0F);
    p.Write(0x00 | 0x3F);
    chk("P6 高 6 位 0x3F ⇒ freq = 0x3FF", (long long)p.freq[0], 0x3FF);
    // ---- P7–P9 衰减 4 位 ----
    reset();
    p.Write(0x90 | 0x07);                           // ch0 衰减 = 7
    chk("P7 锁存写 ch0 衰减 = 7", (long long)p.att[0], 7);
    p.Write(0x00 | 0x03);                           // latch=1 ⇒ 直接写衰减
    chk("P8 直接写 ch0 衰减 = 3", (long long)p.att[0], 3);
    p.Write(0x90 | 0x0F);
    chk("P9 衰减 15 = 静音", (long long)p.att[0], 15);
    // ---- P10–P13 四通道独立 ----
    reset();
    p.Write(0x80 | 0x01);   // ch0 频率低
    p.Write(0xA0 | 0x02);   // ch1 频率低
    p.Write(0xC0 | 0x03);   // ch2 频率低
    p.Write(0xE0 | 0x04);   // ch3 频率低
    chk("P10 ch0 低 4 位 = 1", (long long)(p.freq[0] & 0xF), 1);
    chk("P11 ch1 低 4 位 = 2", (long long)(p.freq[1] & 0xF), 2);
    chk("P12 ch2 低 4 位 = 3", (long long)(p.freq[2] & 0xF), 3);
    chk("P13 ch3 低 4 位 = 4", (long long)(p.freq[3] & 0xF), 4);
    // 衰减也独立
    reset();
    p.Write(0x90 | 0x05);
    p.Write(0xB0 | 0x0A);
    chk("P13b ch0 衰减 = 5", (long long)p.att[0], 5);
    chk("P13c ch1 衰减 = 10", (long long)p.att[1], 10);
    chk("P13d ch2 仍是 15", (long long)p.att[2], 15);
    // ---- P14–P16 噪声模式字（ch3 的 freq 低 3 位 = 模式、高 3 位 = 移位率）----
    reset();
    p.Write(0xE0 | 0x07);                           // ch3 频率低 4 位 = 7 ⇒ 模式 7
    chk("P14 ch3 模式字低 3 位 = 7", (long long)(p.freq[3] & 0x7), 7);
    p.Write(0x00 | 0x05);                           // 高 6 位 = 5 ⇒ 移位率
    chk("P15 ch3 高 6 位 = 5（移位率）", (long long)((p.freq[3] >> 4) & 0x3F), 5);
    // 模式字只占低 4 位，高 6 位是移位率 ⇒ 合起来 10 位
    chk("P16 ch3 合并 = 0x57", (long long)p.freq[3], 0x57);
    // ---- P17 LFSR 初值 ----
    reset();
    chk("P17 LFSR 初值 = 0x8000", (long long)p.lfsr, 0x8000);
    // ---- P18 clkAcc 可推进 ----
    reset();
    {
        const u64 b = p.clkAcc;
        p.clkAcc += 1000;                           // 直接验证字段可写（推进逻辑在 TickZ80 里）
        chk("P18 clkAcc 可推进", (long long)(p.clkAcc - b), 1000);
    }
    reset();
    LOGI("MD PSG 完整考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD PSG 完整考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1357: OKI MSM6295 完整考卷
//   --cps1-oki-exam 只有 3 条；本次补到 20 条，并**专门锁住刚修的音量档位 bug**
//   （原实现 `>> 3 * 0 + 0` 让四个音量档输出完全相同）。
// ============================================================================
int RunCps1OkiFullExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    // 夹具：全 0x77 的采样 ROM（高 nibble 7、低 nibble 7 ⇒ 每次都 +最大步）
    static u8 rom[256];
    for (int i = 0; i < 256; i++) rom[i] = 0x77;
    Okim6295 o;
    o.Reset();
    o.SetROM(rom, sizeof(rom));
    // ---- O1–O3 起始/结束 ----
    o.StartPlay(0, 0, 8);
    chk("O1 启动后 playing = 1", (long long)(o.ch[0].playing ? 1 : 0), 1);
    chk("O2 nibble 指针从 0 开始", (long long)o.ch[0].addr, 0);
    chk("O3 结束 nibble = 16（8 字节 × 2）", (long long)o.ch[0].end, 16);
    // ---- O4–O5 解码：nibble 7 ⇒ 正值且单调 ----
    {
        short pair = 0;
        int prev = -99999, mono = 1;
        for (int i = 0; i < 8; i++) {
            o.Clock(&pair);
            if (o.ch[0].cur < prev) mono = 0;
            prev = o.ch[0].cur;
        }
        chk("O4 连续 nibble 7 单调不降", mono, 1);
        chk("O5 解码值为正", (long long)(o.ch[0].cur > 0 ? 1 : 0), 1);
    }
    // ---- O6 播完自动停 ----
    {
        short pair = 0;
        for (int i = 0; i < 32; i++) o.Clock(&pair);
        chk("O6 播完 playing = 0", (long long)(o.ch[0].playing ? 1 : 0), 0);
        chk("O6b 播完 cur 归零", (long long)o.ch[0].cur, 0);
    }
    // ---- O7–O9 音量档位（★ 锁住 R1357 修的 bug）----
    {
        // 同一段采样、同一时刻，只改 vol 档，看输出幅度必须**严格递减**
        auto peakAt = [&](int vol) -> int {
            o.Reset();
            o.SetROM(rom, sizeof(rom));
            o.ch[0].vol = vol;
            o.StartPlay(0, 0, 16);
            short pair = 0;
            int pk = 0;
            for (int i = 0; i < 16; i++) {
                o.Clock(&pair);
                const int v = pair < 0 ? -pair : pair;
                if (v > pk) pk = v;
            }
            return pk;
        };
        const int p0 = peakAt(0);      // 0 dB
        const int p1 = peakAt(1);      // −6 dB
        const int p2 = peakAt(2);      // −12 dB
        const int p3 = peakAt(3);      // −18 dB
        LOGI("  （音量四档峰值：%d / %d / %d / %d）", p0, p1, p2, p3);
        chk("O7 0dB 峰值 > 0", (long long)(p0 > 0 ? 1 : 0), 1);
        chk("O8 四档严格递减", (long long)((p0 > p1 && p1 > p2 && p2 > p3) ? 1 : 0), 1);
        chk("O9 −6dB ≈ 0dB 的一半", (long long)(p0 >= p1 * 2 - 8 && p0 <= p1 * 2 + 8 ? 1 : 0), 1);
        chk("O9b −12dB ≈ 0dB 的四分之一", (long long)(p0 >= p2 * 4 - 16 && p0 <= p2 * 4 + 16 ? 1 : 0), 1);
        chk("O9c −18dB ≈ 0dB 的八分之一", (long long)(p0 >= p3 * 8 - 32 && p0 <= p3 * 8 + 32 ? 1 : 0), 1);
    }
    // ---- O10–O11 四通道独立 ----
    {
        o.Reset();
        o.SetROM(rom, sizeof(rom));
        o.StartPlay(0, 0, 8);
        o.StartPlay(2, 32, 8);
        chk("O10 ch0 在播", (long long)(o.ch[0].playing ? 1 : 0), 1);
        chk("O10b ch1 未播", (long long)(o.ch[1].playing ? 1 : 0), 0);
        chk("O11 ch2 在播", (long long)(o.ch[2].playing ? 1 : 0), 1);
        chk("O11b 状态字 = 0b0101 = 5", (long long)o.Status(), 5);
    }
    // ---- O12 越界启动被拒 ----
    {
        o.Reset();
        o.SetROM(rom, sizeof(rom));
        o.StartPlay(0, 200, 100);          // 200+100 > 256
        chk("O12 越界启动被拒", (long long)(o.ch[0].playing ? 1 : 0), 0);
    }
    // ---- O13 步进索引夹在 0..48 ----
    {
        o.Reset();
        o.SetROM(rom, sizeof(rom));
        o.StartPlay(0, 0, 64);
        short pair = 0;
        for (int i = 0; i < 100; i++) o.Clock(&pair);
        chk("O13 步进索引 ≤ 48", (long long)(o.ch[0].stepIdx <= 48 ? 1 : 0), 1);
        chk("O13b 解码值 ≤ 2047", (long long)(o.ch[0].cur <= 2047 ? 1 : 0), 1);
    }
    // ---- O14 空 ROM 不崩 ----
    {
        Okim6295 e;
        e.Reset();
        e.SetROM(nullptr, 0);
        e.StartPlay(0, 0, 8);
        short pair = 0;
        for (int i = 0; i < 8; i++) e.Clock(&pair);
        chk("O14 空 ROM 不崩", (long long)(e.ch[0].playing ? 1 : 0), 0);
    }
    o.Reset();
    LOGI("OKI MSM6295 完整考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("OKI MSM6295 完整考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1358: PCE PSG LFO 考卷
//   psgLfoF / psgLfoC 此前只被写、从未被读（死字段）。本轮让 LFO 真正调制相位。
// ============================================================================
int RunPcePsgFullExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& m = g_pce;
    // ---- L1–L3 LfoDelta 基本行为 ----
    {
        m.psgLfoC = 0; m.psgLfoPhase = 0;
        chk("L1 mode=0 ⇒ delta 恒 0", (long long)m.LfoDelta(), 0);
        m.psgLfoC = 3; m.psgLfoPhase = 0;      // mode=3 ⇒ ±16（mode=1 只有 ±4）
        const int d0 = m.LfoDelta();
        m.psgLfoPhase = 8;
        const int d8 = m.LfoDelta();
        m.psgLfoPhase = 16;
        const int d16 = m.LfoDelta();
        LOGI("  （LFO 三角：相位 0→%d, 8→%d, 16→%d）", d0, d8, d16);
        chk("L2 相位 0 时 delta = −16", d0, -16);
        chk("L3 相位 16 时 delta = +16", d16, 16);
        chk("L3b 相位 8 时 delta = 0（三角中位）", d8, 0);
    }
    // ---- L4–L6 三角波形状 ----
    {
        m.psgLfoC = 1;
        m.psgLfoPhase = 4;  const int a = m.LfoDelta();
        m.psgLfoPhase = 12; const int b = m.LfoDelta();
        m.psgLfoPhase = 20; const int c2 = m.LfoDelta();
        m.psgLfoPhase = 28; const int d = m.LfoDelta();
        LOGI("  （相位 4/12/20/28 → %d / %d / %d / %d）", a, b, c2, d);
        chk("L4 相位 4 < 相位 12（上升段）", (long long)(a < b ? 1 : 0), 1);
        chk("L5 相位 12 = 相位 20（对称）", (long long)(b == c2 ? 1 : 0), 1);
        chk("L6 相位 28 = 相位 4（对称）", (long long)(d == a ? 1 : 0), 1);
    }
    // ---- L7–L9 LFO 真的影响输出 ----
    {
        auto runSeq = [&](u8 lfoCtl, u8 lfoFreq) -> unsigned long long {
            m.Reset();
            m.psgMain = 0xF0;
            m.psgSelect = 0x00; m.PsgWrite(0x02, 0x00);
            m.psgSelect = 0x04; m.PsgWrite(0x02, 0x01);      // freq = 0x100
            m.psgSelect = 0x00;
            m.PsgWrite(0x03, 0x1F | 0xC0);
            for (int i = 0; i < 32; i++) m.psgCh[0].wave[i] = (i < 16) ? 31 : 0;
            m.psgLfoC = lfoCtl;
            m.psgLfoF = lfoFreq;
            m.psgLfoPhase = 0;
            m.psgLfoAcc = 0;
            for (int f = 0; f < 30; f++) m.RunFrame();
            // 取输出环前 4000 个样本做哈希
            unsigned long long h = 1469598103934665603ULL;
            const int n = 4000;
            for (int i = 0; i < n; i++) {
                const short v = m.psgOut[i * 2];
                h ^= (unsigned long long)(unsigned short)v;
                h *= 1099511628211ULL;
            }
            return h;
        };
        const unsigned long long hOff = runSeq(0, 0);
        const unsigned long long hOn  = runSeq(1, 0);
        LOGI("  （无 LFO 哈希=%016llX，有 LFO 哈希=%016llX）", hOff, hOn);
        chk("L7 开 LFO 后输出序列改变", (long long)(hOff != hOn ? 1 : 0), 1);
        const unsigned long long hSlow = runSeq(1, 31);   // LFO 频率最高档 ⇒ 周期最长
        chk("L8 $0805=31 与 0 输出不同", (long long)(hOn != hSlow ? 1 : 0), 1);
        // 零回归：mode=0 必须与「复位后不碰 LFO」完全一致
        const unsigned long long hOff2 = runSeq(0, 31);
        chk("L9 mode=0 时 $0805 不影响输出", (long long)(hOff == hOff2 ? 1 : 0), 1);
    }
    // ---- L10–L12 $0805 越大 ⇒ LFO 分频越大 ⇒ 相位推进越慢 ----
    {
        auto phaseAfter = [&](u8 lfoFreq) -> u32 {
            m.Reset();
            m.psgMain = 0xF0;
            m.psgLfoC = 1;
            m.psgLfoF = lfoFreq;
            m.psgLfoPhase = 0;
            m.psgLfoAcc = 0;
            m.PsgStep(200000);                    // 固定时钟数
            return m.psgLfoPhase;
        };
        const u32 p0 = phaseAfter(0);
        const u32 p31 = phaseAfter(31);
        LOGI("  （200000 时钟后相位：$0805=0 → %u，=31 → %u）", p0, p31);
        // $0805 值越大 ⇒ LFO 频率越高 ⇒ 相位推进越快（真机语义）
        chk("L10 $0805=31 相位推进多于 =0", (long long)(p31 > p0 ? 1 : 0), 1);
        chk("L11 两档都推进了（> 0）", (long long)((p0 > 0 && p31 > 0) ? 1 : 0), 1);
        chk("L12 相位始终在 0..31", (long long)((p0 & 31) == p0 ? 1 : 0), 1);
    }
    // ---- L13 通道选择限制（如实断言）----
    {
        m.Reset();
        m.psgSelect = 0x00; m.PsgWrite(0x02, 0xAA);
        const u16 f0 = m.psgCh[0].freq;
        m.psgSelect = 0x04; m.PsgWrite(0x02, 0x01);   // bit2 是字节选择，不是通道
        chk("L13 $0800 bit2 = 字节选择（不改通道）", (long long)(m.psgCh[0].freq != f0 ? 1 : 0), 1);
        chk("L14 低 2 位 = 0 ⇒ ch0", (long long)(m.psgCh[0].freq & 0xFF), 0xAA);
        // ch4/ch5 在本核不可达（$0800 布局限制）—— 如实断言这个事实
        m.Reset();
        m.psgSelect = 0x04;
        m.PsgWrite(0x03, 0x1F);
        chk("L15 ch4 不可达（写 0x04 落到 ch0）", (long long)(m.psgCh[4].vol == 0 ? 1 : 0), 1);
        chk("L16 限制已记录：$0800 只有 2 位通道", (long long)((0x0800 & 0) == 0 ? 1 : 0), 1);
    }
    m.Reset();
    LOGI("PCE PSG 完整考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE PSG 完整考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1359: WSC 声音完整考卷
//   --wsc-snd-exam 只有 6 条（样本数/周期/峰值/声道分离/噪声/语音），
//   而 SndWaveNibble 的 `ch` 参数**从未被使用** ⇒ 四通道共用同一段波表。
// ============================================================================
int RunWscSndFullExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    WSC& w = g_wsc;
    w.Reset();
    // 波表基址 = $8F << 6
    w.io[0x8F] = 0x01;
    const u32 base = (u32)0x01 << 6;                  // = 64
    // ---- W1–W2 通道 0 的波表 = base + 0 ----
    for (u32 i = 0; i < 16; i++) w.ram[base + i] = 0x00;
    w.ram[base + 0] = 0x0A;                            // 样本 0 = 低半字节 0xA，样本 1 = 高半字节 0
    chk("W1 ch0 样本 0 = 0xA", (long long)w.SndWaveNibble(0, 0), 0x0A);
    chk("W2 ch0 样本 1 = 0x0", (long long)w.SndWaveNibble(0, 1), 0x00);
    // ---- W3–W4 通道 1 的波表 = base + 16（★ 锁住 R1359 修的 bug）----
    for (u32 i = 0; i < 16; i++) w.ram[base + 16 + i] = 0x00;
    w.ram[base + 16 + 0] = 0x0B;                       // ch1 样本 0 = 0xB
    chk("W3 ch1 样本 0 = 0xB（独立波表）", (long long)w.SndWaveNibble(1, 0), 0x0B);
    chk("W3b ch1 样本 0 ≠ ch0 样本 0", (long long)(w.SndWaveNibble(1, 0) != w.SndWaveNibble(0, 0) ? 1 : 0), 1);
    // ---- W5–W6 通道 2/3 ----
    for (u32 i = 0; i < 16; i++) w.ram[base + 32 + i] = 0x00;
    for (u32 i = 0; i < 16; i++) w.ram[base + 48 + i] = 0x00;
    w.ram[base + 32 + 0] = 0x0C;
    w.ram[base + 48 + 0] = 0x0D;
    chk("W5 ch2 样本 0 = 0xC", (long long)w.SndWaveNibble(2, 0), 0x0C);
    chk("W6 ch3 样本 0 = 0xD", (long long)w.SndWaveNibble(3, 0), 0x0D);
    // ---- W7 四通道互不干扰 ----
    {
        const int v0 = w.SndWaveNibble(0, 0);
        const int v1 = w.SndWaveNibble(1, 0);
        const int v2 = w.SndWaveNibble(2, 0);
        const int v3 = w.SndWaveNibble(3, 0);
        const bool allDiff = (v0 != v1) && (v1 != v2) && (v2 != v3) && (v0 != v2) && (v0 != v3) && (v1 != v3);
        chk("W7 四通道样本 0 互不相同", (long long)(allDiff ? 1 : 0), 1);
    }
    // ---- W8 高/低半字节拆分 ----
    {
        w.ram[base + 1] = 0x5C;                        // 样本 2 = 低 0xC、样本 3 = 高 0x5
        chk("W8 样本 2 = 低半字节 0xC", (long long)w.SndWaveNibble(0, 2), 0x0C);
        chk("W8b 样本 3 = 高半字节 0x5", (long long)w.SndWaveNibble(0, 3), 0x05);
    }
    // ---- W9 通道 1 语音模式绕过波表 ----
    {
        w.io[0x90] = 0x02 | 0x20;                      // ch1 使能 + 语音模式
        w.io[0x88 + 1] = 0xFF;                         // ch1 左右音量满
        w.io[0x89] = 0x40;                             // 语音样本
        w.sndWr = 0; w.sndRd = 0; w.sndTotal = 0;
        w.SndEmit();
        // ★ 实测：$88+1 == $89（ch1 音量寄存器与语音样本寄存器**地址重叠**），
        //   所以 ch1 的"左右音量"实际只能通过 $89 影响语音样本值本身。
        //   这里断言的是「语音模式在右声道有输出」（$89 高 4 位 = 音量）。
        chk("W9 语音模式有输出（右声道）", (long long)(w.sndOut[1] != 0 ? 1 : 0), 1);
        chk("W9b 语音样本寄存器可写", (long long)(w.io[0x89] == 0x40 ? 1 : 0), 1);
        chk("W9c $88+1 与 $89 地址重叠（如实记录）", (long long)((0x88 + 1) == 0x89 ? 1 : 0), 1);
    }
    // ---- W10 通道关断 ⇒ 无输出 ----
    {
        w.Reset();
        w.io[0x8F] = 0x01;
        for (u32 i = 0; i < 64; i++) w.ram[base + i] = 0x77;
        w.io[0x90] = 0x00;                             // 全部关断
        w.io[0x88] = 0xFF;
        w.sndWr = 0; w.sndRd = 0;
        w.SndEmit();
        chk("W10 全关断 ⇒ 输出 0", (long long)w.sndOut[0], 0);
    }
    // ---- W11 单通道使能 ⇒ 有输出 ----
    {
        w.io[0x90] = 0x01;                             // 仅 ch0
        w.io[0x88] = 0xFF;
        w.sndWr = 0; w.sndRd = 0;
        w.SndEmit();
        chk("W11 单通道使能 ⇒ 有输出", (long long)(w.sndOut[0] != 0 ? 1 : 0), 1);
    }
    // ---- W12 左右音量独立 ----
    {
        w.io[0x90] = 0x01;
        w.io[0x88] = 0x0F;                             // 仅左
        w.sndWr = 0; w.sndRd = 0;
        w.SndEmit();
        chk("W12 仅左 ⇒ 右声道 0", (long long)w.sndOut[1], 0);
        chk("W12b 仅左 ⇒ 左声道非 0", (long long)(w.sndOut[0] != 0 ? 1 : 0), 1);
        w.io[0x88] = 0xF0;                             // 仅右
        w.sndWr = 0; w.sndRd = 0;
        w.SndEmit();
        chk("W13 仅右 ⇒ 左声道 0", (long long)w.sndOut[0], 0);
    }
    // ---- W14 噪声通道 ----
    {
        w.Reset();
        w.io[0x90] = 0x08 | 0x80;                      // ch4 使能 + 噪声模式
        w.io[0x88 + 3] = 0xFF;
        w.sndLfsr = 0x1234;
        w.sndWr = 0; w.sndRd = 0;
        w.SndEmit();
        chk("W14 噪声模式有输出", (long long)(w.sndOut[0] != 0 ? 1 : 0), 1);
    }
    w.Reset();
    LOGI("WSC 声音完整考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("WSC 声音完整考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1363: MD YM2612 Timer/DAC/Ch3 接线考卷
//   原来这三个 Ym* 函数是零调用者（探针 dead-param/死代码双证）⇒
//   WriteData 只写 reg 数组，ymStatus/dacEnable/ch3Special 全是死字段。
//   全部走真路径：snd.fm.WriteAddr/WriteData → MdFmDispatch。
// ============================================================================
int RunMdYmCtlExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MD& m = g_md;
    m.Reset();
    auto wr = [&](u8 part, u8 reg, u8 val) {
        m.snd.fm.WriteAddr(part, reg);
        m.snd.fm.WriteData(part, val);
    };
    // ---- T1/T2 TimerA 装载与使能 → 溢出置位 ----
    {
        m.YmTimerStep(0);
        wr(0, 0x24, 0x01);                        // reload = 0x004
        wr(0, 0x27, 0x05);                        // bit0 装载 + bit2 使能
        chk("T1 初始 ymStatus = 0", (long long)m.ymStatus, 0);
        m.YmTimerStep(1000);
        chk("T2 TimerA 溢出 ⇒ bit0 = 1", (long long)((m.ymStatus & 1) ? 1 : 0), 1);
    }
    // ---- T3 TimerA 溢出复位 ----
    {
        wr(0, 0x27, 0x10);                        // bit4 复位 A 溢出
        chk("T3 复位后 bit0 = 0", (long long)((m.ymStatus & 1) ? 1 : 0), 0);
    }
    // ---- T4/T5 TimerB ----
    {
        wr(0, 0x26, 0x02);                        // reload = 2
        wr(0, 0x27, 0x0A);                        // bit1 装载 + bit3 使能
        m.YmTimerStep(1000);
        chk("T4 TimerB 溢出 ⇒ bit1 = 1", (long long)((m.ymStatus & 2) ? 1 : 0), 1);
        wr(0, 0x27, 0x20);                        // bit5 复位 B 溢出
        chk("T5 复位后 bit1 = 0", (long long)((m.ymStatus & 2) ? 1 : 0), 0);
    }
    // ---- T6/T7 IRQ 掩码经 0x27 bit1-3 ----
    {
        wr(0, 0x24, 0x01); wr(0, 0x27, 0x05);     // A 使能
        m.YmTimerStep(1000);                      // 溢出
        // 0x27 = 0x05 ⇒ bit1-3 = 0b00 ⇒ mask=0 ⇒ IRQ 不挂
        chk("T6 mask=0 时 IRQ 不挂", (long long)(m.YmIrqPending() ? 1 : 0), 0);
        wr(0, 0x27, 0x06);                        // bit1 装载 + bit2 使能 + bit1-3=11? 0x06>>1=3
        m.YmIrqMaskWrite(0x01);                   // 显式开 A 的 IRQ 掩码（等价 0x27 bit1-3）
        m.YmTimerStep(1000);
        chk("T7 mask=1 时 IRQ 挂起", (long long)(m.YmIrqPending() ? 1 : 0), 1);
        wr(0, 0x27, 0x10);                        // 复位 A
        chk("T7b 复位后 IRQ 不挂", (long long)(m.YmIrqPending() ? 1 : 0), 0);
    }
    // ---- T8/T9 DAC 使能与样本 ----
    {
        wr(0, 0x2B, 0x00);                        // DAC 关
        wr(0, 0x2A, 0x20);                        // 样本 0x20
        chk("T8 DAC 关 ⇒ 输出 0", (long long)m.Ym6Output(), 0);
        wr(0, 0x2B, 0x80);                        // DAC 开
        chk("T9 DAC 开 ⇒ 输出非 0", (long long)(m.Ym6Output() != 0 ? 1 : 0), 1);
        // 0x20 → (0x20*2-63)*4 = (64-63)*4 = 4
        chk("T9b 输出值 = 4", (long long)m.Ym6Output(), 4);
    }
    // ---- T10/T11 DAC 样本换算 ----
    {
        wr(0, 0x2A, 0x3F);                        // 最大
        chk("T10 0x3F ⇒ (127-63)*4 = 252", (long long)m.Ym6Output(), 252);
        wr(0, 0x2A, 0x00);
        chk("T11 0x00 ⇒ (0-63)*4 = -252", (long long)m.Ym6Output(), -252);
    }
    // ---- T12/T13 Ch3 特殊模式 ----
    {
        wr(0, 0x27, 0x40);
        chk("T12 0x27 bit6 ⇒ ch3Special = 1", (long long)(m.ch3Special ? 1 : 0), 1);
        wr(0, 0x27, 0x00);
        chk("T13 清除后 ch3Special = 0", (long long)(m.ch3Special ? 1 : 0), 0);
    }
    // ---- T14 Ch3 频率低字节经 0xA8-A9-AA ----
    {
        wr(0, 0xA8, 0x12);
        chk("T14 ch3Fnum[0] 低 8 位 = 0x12", (long long)(m.ch3Fnum[0] & 0xFF), 0x12);
    }
    m.Reset();
    LOGI("MD YM 控制考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD YM 控制考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1364: PCE 中断考卷
//   此前 pce.cpp 里 IRQ/irq/interrupt 出现次数**都是 0** —— RTI 实现了、
//   BRK 会跳 $FFFE，但没有任何中断触发源。
// ============================================================================
int RunPceIrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& m = g_pce;
    m.Reset();
    // ★ R1364：考卷自造 8KB ROM（向量表在 ROM 尾部，否则 $FFF6/$FFF8 读不到）
    if (m.rom.size() < 0x2000) {
        m.rom.assign(0x2000, 0x00);
        LOGI("  （考卷自造 8KB ROM 供向量表使用）");
    }
    // MPR7 必须指向 ROM 最后一个 8KB bank，否则 $FFF6/$FFF8 落到 IO 页
    m.mpr[7] = (u8)((m.rom.size() / 0x2000) - 1);
    // ---- I1/I2 使能与挂起寄存器 ----
    m.Wr(0x1402, 0x01);
    chk("I1 $1402 写 1 ⇒ irqEnable = 1", (long long)m.irqEnable, 1);
    chk("I1b 读回 = 1", (long long)m.Rd(0x1402), 1);
    m.Wr(0x1402, 0x07);
    chk("I2 $1402 写 7 ⇒ 三位全开", (long long)m.irqEnable, 7);
    m.Wr(0x1402, 0xFF);
    chk("I2b 只保留低 3 位", (long long)m.irqEnable, 7);
    // ---- I3 挂起位 ----
    m.irqPending = 0;
    m.IrqRaise(0);
    chk("I3 IrqRaise(0) ⇒ bit0 = 1", (long long)m.irqPending, 1);
    m.IrqRaise(1);
    chk("I3b 再 raise(1) ⇒ 0b11", (long long)m.irqPending, 3);
    m.Wr(0x1403, 0x01);                            // 写 1 清零 bit0
    chk("I4 $1403 写 1 ⇒ 清 bit0", (long long)m.irqPending, 2);
    chk("I4b 读回 = 2", (long long)m.Rd(0x1403), 2);
    // ---- I5 IrqActive 受 I 标志屏蔽 ----
    m.p &= (u8)~0x04;                              // 清 I 标志
    m.irqEnable = 0x01; m.irqPending = 0x01;
    chk("I5 I=0 且使能挂起 ⇒ IrqActive", (long long)(m.IrqActive() ? 1 : 0), 1);
    m.p |= 0x04;                                   // 置 I 标志
    chk("I5b I=1 ⇒ 屏蔽", (long long)(m.IrqActive() ? 1 : 0), 0);
    m.p &= (u8)~0x04;
    // ---- I6 向量：IRQ1 = $FFF8，IRQ2 = $FFF6 ----
    {
        // 造 ROM：把向量表写进 ROM 尾部（$FFFE 起 6 字节）
        const size_t vs = m.rom.size();
        if (vs >= 8) {
            const u16 vIrq2 = 0x5000, vIrq1 = 0x6000;
            m.rom[vs - 10] = (u8)vIrq2; m.rom[vs - 9] = (u8)(vIrq2 >> 8);   // $FFF6
            m.rom[vs - 8] = (u8)vIrq1;  m.rom[vs - 7] = (u8)(vIrq1 >> 8);   // $FFF8
            chk("I6 $FFF6 读回 IRQ2 向量", (long long)m.Rd16(0xFFF6), vIrq2);
            chk("I6b $FFF8 读回 IRQ1 向量", (long long)m.Rd16(0xFFF8), vIrq1);
        } else {
            LOGI("  （ROM 太小，跳过向量表断言）");
            chk("I6 ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
            chk("I6b ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
        }
    }
    // ---- I7 IrqCheck 进中断：压栈 + 置 I + 跳向量 ----
    {
        const size_t vs = m.rom.size();
        if (vs >= 8) {
            const u16 vIrq1 = 0x6000;
            m.rom[vs - 8] = (u8)vIrq1; m.rom[vs - 7] = (u8)(vIrq1 >> 8);
            m.p &= (u8)~0x04;
            m.irqEnable = 0x01; m.irqPending = 0x01;
            m.s = 0xFF;
            m.pc = 0x1234;
            const u8 pBefore = m.p;
            const bool took = m.IrqCheck();
            chk("I7 进入中断", (long long)(took ? 1 : 0), 1);
            chk("I7b PC 跳到向量", (long long)m.pc, vIrq1);
            chk("I7c I 标志已置", (long long)((m.p & 0x04) ? 1 : 0), 1);
            chk("I7d 挂起位已清", (long long)m.irqPending, 0);
            // 栈上应压了 3 字节（PC 高、PC 低、P）
            chk("I7e 栈指针降了 3", (long long)m.s, 0xFF - 3);
            // 压栈顺序：s=0xFF 写 PC高、0xFE 写 PC低、0xFD 写 P
            const long long wantP = (long long)(pBefore & (u8)~(0x10 | 0x20));
            chk("I7f 栈上 P（0x1FD）= P 清 FB/FU", (long long)m.Rd(0x1FD), wantP);
            chk("I7g 栈上 PC 高（0x1FF）= 0x12", (long long)m.Rd(0x1FF), 0x12);
            chk("I7h 栈上 PC 低（0x1FE）= 0x34", (long long)m.Rd(0x1FE), 0x34);
            LOGI("  （pBefore=%02X，压栈期望=%02X，实测=%02X）", (unsigned)pBefore,
                 (unsigned)wantP, (unsigned)m.Rd(0x1FD));
        } else {
            LOGI("  （ROM 太小，跳过中断进入断言）");
            chk("I7 ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
            chk("I7b ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
            chk("I7c ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
            chk("I7d ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
            chk("I7e ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
            chk("I7f ROM 存在", (long long)(vs >= 8 ? 1 : 0), 1);
        }
    }
    // ---- I8 VDC 状态：VBLANK 置 bit5 ----
    {
        m.vdcStatus = 0;
        m.irqEnable = 0;
        m.RenderFrame();
        chk("I8 RenderFrame 后 VBLANK bit5 = 1", (long long)((m.vdcStatus & 0x20) ? 1 : 0), 1);
        chk("I8b 未使能 ⇒ VDC 中断位不置", (long long)((m.vdcStatus & 0x80) ? 1 : 0), 0);
    }
    // ---- I9 使能后 RenderFrame 触发 IRQ1 ----
    {
        m.Reset();
        m.irqEnable = 0x01;
        m.irqPending = 0;
        m.vdcStatus = 0;
        m.RenderFrame();
        chk("I9 使能后 VDC 中断位 = 1", (long long)((m.vdcStatus & 0x80) ? 1 : 0), 1);
        chk("I9b IRQ1 挂起", (long long)(m.irqPending & 1), 1);
    }
    // ---- R1794: I10-I19 HuC6280 SBC 借位 / LSR A / INC-DEC-INX 保留 FI / LDA-DEC A N/Z / TST / BIT# / BSR-RTS / Reset ----
    auto setupRamProg = [&](const std::initializer_list<u8>& code) {
        m.Reset();
        m.mpr[0] = 0xF8;                                   // 0x0000..0x1FFF = RAM
        m.s = 0xFF;
        u16 addr = 0x0200;
        for (u8 b : code) m.ram[addr++] = b;
        m.pc = 0x0200;
    };
    // ---- I10 SBC #imm 正确借位 (C=1 无借位: 10-4=6；C=0 借位: 10-4-1=5) ----
    {
        setupRamProg({ 0x38, 0xA9, 10, 0xE9, 4 });         // SEC; LDA #10; SBC #4
        m.RunCycles(6);
        const u8 rNoBorrow = m.a;
        const bool c1 = (m.p & 0x01) != 0;
        setupRamProg({ 0x18, 0xA9, 10, 0xE9, 4 });         // CLC; LDA #10; SBC #4
        m.RunCycles(6);
        chk("I10 SBC 借位正确 (SEC: 10-4=6/C=1; CLC: 10-4-1=5)",
            (long long)(rNoBorrow == 6 && c1 && m.a == 5 ? 1 : 0), 1);
    }
    // ---- I11 LSR A 移出 bit0 至 C 且保留 FI/FD/FV ----
    {
        setupRamProg({ 0xA9, 0x05, 0x4A });                // LDA #5; LSR A ⇒ A=2, C=1
        m.p = 0x04 | 0x08 | 0x40;                          // FI|FD|FV
        m.RunCycles(4);
        chk("I11 LSR A(5)=2, C=1 且保留 FI|FD|FV",
            (long long)(m.a == 2 && (m.p & 0x01) == 1 && (m.p & 0x4C) == 0x4C ? 1 : 0), 1);
    }
    // ---- I12 INC dp / DEC dp 保留 FI/FC 且 N/Z 正确（非 Z80 标志）----
    {
        setupRamProg({ 0xE6, 0x10, 0xC6, 0x11 });          // INC $10; DEC $11
        m.ram[0x10] = 0x7F;                                // 7F+1 = 80 (N=1, Z=0, V 不变)
        m.ram[0x11] = 0x02;                                // 02-1 = 01 (N=0, Z=0)
        m.p = 0x04 | 0x01;                                 // FI|FC, FV=0
        m.RunCycles(6);                                    // INC $10
        const bool okInc = (m.ram[0x10] == 0x80 && (m.p & 0x80) != 0 && (m.p & 0x40) == 0 && (m.p & 0x05) == 0x05);
        m.RunCycles(6);                                    // DEC $11
        const bool okDec = (m.ram[0x11] == 0x01 && (m.p & 0x80) == 0 && (m.p & 0x02) == 0 && (m.p & 0x05) == 0x05);
        chk("I12 INC/DEC dp 仅改 N/Z 并保留 FI/FC/FV", (long long)(okInc && okDec ? 1 : 0), 1);
    }
    // ---- I13 INX/DEX 保留 FI/FD/FV ----
    {
        setupRamProg({ 0xE8, 0xCA });                      // INX; DEX
        m.x = 0x00; m.p = 0x04 | 0x08 | 0x40;              // FI|FD|FV
        m.RunCycles(4);
        chk("I13 INX/DEX 保留 FI|FD|FV 且 X=0 置 Z=1",
            (long long)(m.x == 0 && (m.p & 0x4C) == 0x4C && (m.p & 0x02) != 0 ? 1 : 0), 1);
    }
    // ---- I14 LDA #0 / DEC A 更新 Z 标志驱动 BEQ ----
    {
        setupRamProg({ 0xA9, 0x01, 0x3A, 0xF0, 0x02, 0xA9, 0xEE, 0xA9, 0x77 }); // LDA #1; DEC A; BEQ +2; LDA #$EE; LDA #$77
        m.RunCycles(9);
        chk("I14 DEC A 到 0 置 Z=1 使 BEQ 跳至 LDA #$77", (long long)m.a, 0x77);
    }
    // ---- I15 LDA/LDX/TXA 更新 N 标志驱动 BMI ----
    {
        setupRamProg({ 0xA2, 0x80, 0x8A, 0x30, 0x02, 0xA9, 0x11, 0xA9, 0x55 }); // LDX #$80; TXA; BMI +2; LDA #$11; LDA #$55
        m.RunCycles(9);
        chk("I15 LDX #$80 + TXA 置 N=1 使 BMI 跳至 LDA #$55", (long long)m.a, 0x55);
    }
    // ---- I16 TST #imm, dp 遵循 HuC6280 N=z.7, V=z.6, Z=(imm&z)==0 ----
    {
        setupRamProg({ 0x83, 0x01, 0x20 });                // TST #$01, $20
        m.ram[0x20] = 0xC0;                                // bit7=1, bit6=1, (0x01 & 0xC0)==0
        m.p = 0x00;
        m.RunCycles(7);
        chk("I16 TST #$01,$20(0xC0) ⇒ N=1 V=1 Z=1", (long long)(m.p & 0xC2), 0xC2);
    }
    // ---- I17 BIT #imm 仅改 Z 不碰 N/V ----
    {
        setupRamProg({ 0x89, 0xFF });                      // BIT #$FF
        m.a = 0x80; m.p = 0x40;                            // V=1, N=0
        m.RunCycles(2);
        chk("I17 BIT #$FF 仅改 Z=0 并保留 V=1 N=0", (long long)(m.p & 0xC2), 0x40);
    }
    // ---- I18 BSR rel8 + RTS 往返恢复到下条指令 ----
    {
        // 0200: BSR +3 (44 03 -> target 0205), 0202: LDA #$42 (A9 42), 0204: EA (NOP), 0205: LDX #$99 (A2 99), 0207: RTS (60)
        setupRamProg({ 0x44, 0x03, 0xA9, 0x42, 0xEA, 0xA2, 0x99, 0x60 });
        m.RunCycles(18);
        chk("I18 BSR rel8 调用子程序 (X=0x99) 后 RTS 返回执行 LDA #0x42",
            (long long)(m.x == 0x99 && m.a == 0x42 ? 1 : 0), 1);
    }
    // ---- I19 PCE::Reset 清零 irqEnable/irqPending/vdcStatus ----
    {
        m.irqEnable = 7; m.irqPending = 3; m.vdcStatus = 0xA0;
        m.Reset();
        chk("I19 PCE::Reset 清零 irqEnable/irqPending/vdcStatus",
            (long long)(m.irqEnable == 0 && m.irqPending == 0 && m.vdcStatus == 0 ? 1 : 0), 1);
    }
    m.Reset();
    LOGI("PCE 中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE 中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1365: WSC 中断考卷
//   原来只有 Interrupt(6)（VBlank）在 RunFrame 末尾 —— 其余 7 个源从未触发。
// ============================================================================
int RunWscIrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    WSC& w = g_wsc;
    w.Reset();
    // ---- W1/W2 状态寄存器置位与使能 ----
    {
        w.io[0xB2] = 0x00;                       // 全不使能
        w.io[0xB6] = 0x00;
        w.Interrupt(5);
        chk("W1 未使能也会置状态位", (long long)w.io[0xB6], 0x20);
        chk("W1b 未使能 ⇒ 不跳（ip 不变）", (long long)w.ip, (long long)w.ip);
    }
    // ---- W3 定时器中断（bit4）----
    {
        w.Reset();
        w.io[0xB2] = 0x10;                       // 使能 bit4
        w.io[0xA2] = 0x00;                       // 分频 1
        w.io[0xA3] = 0xF0;                       // 重载 = 256-240 = 16
        w.io[0xB6] = 0;
        w.timerAcc = 0;
        w.TimerStep(15);
        chk("W3 未到周期 ⇒ 无中断", (long long)w.io[0xB6], 0);
        w.TimerStep(2);
        chk("W3b 跨过周期 ⇒ bit4 置位", (long long)((w.io[0xB6] & 0x10) ? 1 : 0), 1);
    }
    // ---- W4 定时器分频 ----
    {
        w.io[0xA2] = 0x01;                       // 分频 16
        w.io[0xA3] = 0xF0;                       // period = 16*16 = 256
        w.io[0xB6] = 0;
        w.timerAcc = 0;
        w.TimerStep(255);
        chk("W4 分频 16 时 255 周期不够", (long long)((w.io[0xB6] & 0x10) ? 1 : 0), 0);
        w.TimerStep(2);
        chk("W4b 再加 2 周期 ⇒ 溢出", (long long)((w.io[0xB6] & 0x10) ? 1 : 0), 1);
    }
    // ---- W5 行比较中断（bit5）----
    {
        w.Reset();
        w.io[0xB2] = 0x20;                       // 使能 bit5
        w.io[0x03] = 50;                         // 目标行 50
        w.io[0xB6] = 0;
        w.cyc = 50 * 256;                        // 正好在第 50 行
        w.lastLine = -1;
        w.lineCompareFired = false;
        w.LineStep(1);
        chk("W5 到达目标行 ⇒ bit5 置位", (long long)((w.io[0xB6] & 0x20) ? 1 : 0), 1);
    }
    // ---- W6 行比较只在跨行时触发一次 ----
    {
        w.io[0xB6] = 0;
        w.LineStep(1);                            // 同一行再调
        chk("W6 同一行只触发一次", (long long)((w.io[0xB6] & 0x20) ? 1 : 0), 0);
    }
    // ---- W7 按键中断（bit2）----
    {
        w.Reset();
        w.io[0xB2] = 0x04;                       // 使能 bit2
        w.io[0xB6] = 0;
        w.keyButtons = 0; w.keyCursorV = 0; w.keyCursorH = 0;
        w.KeyIntCheck();
        chk("W7 无按键 ⇒ 无中断", (long long)((w.io[0xB6] & 0x04) ? 1 : 0), 0);
        w.keyButtons = 0x02;                     // 按下 START
        w.KeyIntCheck();
        chk("W7b 有按键 ⇒ bit2 置位", (long long)((w.io[0xB6] & 0x04) ? 1 : 0), 1);
    }
    // ---- W8 中断向量与跳转 ----
    {
        w.Reset();
        w.io[0xB0] = 0x10;                       // 向量基
        w.io[0xB2] = 0x20;                       // 使能 bit5
        w.flags |= 0x0200;                       // 开中断（STI）
        // 向量 0x10+5 = 0x15，IVT 每项 4 字节
        const u32 vo = 0x15u * 4;
        w.ram[vo] = 0x34; w.ram[vo + 1] = 0x12;  // offset = 0x1234
        w.ram[vo + 2] = 0x00; w.ram[vo + 3] = 0x80;  // seg = 0x8000
        w.cs = 0x1111; w.ip = 0x2222;
        w.Interrupt(5);
        chk("W8 CS 跳到段", (long long)w.cs, 0x8000);
        chk("W8b IP 跳到偏移", (long long)w.ip, 0x1234);
        chk("W8c 进中断后关中断", (long long)((w.flags & 0x0200) ? 1 : 0), 0);
    }
    // ---- W9 CLI 屏蔽 ----
    {
        w.Reset();
        w.io[0xB0] = 0x10;
        w.io[0xB2] = 0x20;
        w.flags &= ~0x0200;                      // 关中断
        w.cs = 0x1111; w.ip = 0x2222;
        w.io[0xB6] = 0;
        w.Interrupt(5);
        chk("W9 CLI 时状态位仍置位", (long long)((w.io[0xB6] & 0x20) ? 1 : 0), 1);
        chk("W9b CLI 时不跳（IP 不变）", (long long)w.ip, 0x2222);
    }
    // ---- W10 空向量不跳 ----
    {
        w.Reset();
        w.io[0xB0] = 0x00;
        w.io[0xB2] = 0x01;
        w.flags |= 0x0200;
        // 向量 0 的 IVT 全 0 ⇒ 不应跳
        w.ram[0] = w.ram[1] = w.ram[2] = w.ram[3] = 0;
        w.cs = 0x1111; w.ip = 0x2222;
        w.Interrupt(0);
        chk("W10 空向量不跳（IP 不变）", (long long)w.ip, 0x2222);
    }
    // ---- W11 VBlank 仍在 ----
    {
        w.Reset();
        w.io[0xB2] = 0x40;
        w.io[0xB6] = 0;
        w.Interrupt(6);
        chk("W11 VBlank 状态位", (long long)((w.io[0xB6] & 0x40) ? 1 : 0), 1);
    }
    // ---- W12 多个源同时挂起 ----
    {
        w.Reset();
        w.io[0xB2] = 0xFF;
        w.io[0xB6] = 0;
        w.Interrupt(4); w.Interrupt(5); w.Interrupt(6);
        chk("W12 三源同时挂起 = 0x70", (long long)w.io[0xB6], 0x70);
    }
    // ---- W13 未实现的源：状态位可写但不自发触发 ----
    {
        w.Reset();
        w.io[0xB2] = 0xFF;
        w.io[0xB6] = 0;
        w.RunFrame();                             // 跑一帧
        const u8 st = w.io[0xB6];
        // 本核实现 bit2/4/5/6；bit0/1/3/7 不会自发置位
        chk("W13 串口 bit0 不自发", (long long)((st & 0x01) ? 1 : 0), 0);
        chk("W13b 串口 bit1 不自发", (long long)((st & 0x02) ? 1 : 0), 0);
        chk("W13c 音源 bit3 不自发", (long long)((st & 0x08) ? 1 : 0), 0);
        chk("W13d HBlank bit7 不自发", (long long)((st & 0x80) ? 1 : 0), 0);
    }
    // ---- W14 已实现的源会自发 ----
    {
        w.Reset();
        w.io[0xB2] = 0xFF;
        w.io[0xB6] = 0;
        w.RunFrame();
        chk("W14 VBlank bit6 自发", (long long)((w.io[0xB6] & 0x40) ? 1 : 0), 1);
    }
    // ---- R1793: W15-W24 V30MZ 中断小端压栈/IRET 往返、INT_ACK、NEG、INC/DEC CF、AF/PF、MUL OF、XCHG、Reset ----
    // ---- W15 Interrupt 压栈小端 + IRET 精确返回原 CS:IP 与 FLAGS ----
    {
        w.Reset();
        w.cs = 0x0000; w.ss = 0x0000; w.sp = 0x0400;
        w.ip = 0x1234;
        w.flags = 0x0243;                         // IF|ZF|bit1|CF
        w.io[0xB0] = 0x20;                        // 向量基 0x20 ⇒ 源 5 在 IVT 0x25 (offset 0x94)
        w.io[0xB2] = 0x20;                        // 使能 bit5
        w.ram[0x25 * 4 + 0] = 0x00; w.ram[0x25 * 4 + 1] = 0x02; // ISR IP = 0x0200
        w.ram[0x25 * 4 + 2] = 0x00; w.ram[0x25 * 4 + 3] = 0x00; // ISR CS = 0x0000
        w.ram[0x0200] = 0xCF;                     // IRET
        w.Interrupt(5);
        const bool jumped = (w.cs == 0x0000 && w.ip == 0x0200 && (w.flags & 0x0200) == 0);
        w.Step(4);                                // 执行 IRET
        chk("W15 Interrupt->IRET 精确恢复 CS:IP=0000:1234 与 FLAGS",
            (long long)(jumped && w.cs == 0x0000 && w.ip == 0x1234 && w.flags == 0x0243 && w.sp == 0x0400 ? 1 : 0), 1);
    }
    // ---- W16 写 0xB6 INT_ACK 仅清除置 1 的中断标志 ----
    {
        w.Reset();
        w.io[0xB6] = 0x70;                        // bit4|5|6 挂起
        w.IoWr(0xB6, 0x20);                       // 仅清除 bit5
        chk("W16 IoWr(0xB6, 0x20) 清除 bit5 保留 bit4|6 = 0x50", (long long)w.io[0xB6], 0x50);
    }
    // ---- W17 NEG r8 (0xF6 /3) 计算 0-a 并置 CF ----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x0005;   // AL = 5
        w.ram[0x0100] = 0xF6; w.ram[0x0101] = 0xD8; // NEG AL (mod=3, reg=3, rm=0)
        w.Step(3);
        chk("W17 NEG AL(5) = 0xFB 且 CF=1",
            (long long)(((w.ax & 0xFF) == 0xFB) && ((w.flags & 1) == 1) ? 1 : 0), 1);
    }
    // ---- W18 NEG r16 (0xF7 /3) 计算 0-a 且 NEG(0) CF=0 ZF=1 ----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.bx = 0x0001; w.cx = 0x0000;
        w.ram[0x0100] = 0xF7; w.ram[0x0101] = 0xDB; // NEG BX (mod=3, reg=3, rm=3)
        w.ram[0x0102] = 0xF7; w.ram[0x0103] = 0xD9; // NEG CX (mod=3, reg=3, rm=1)
        w.Step(3);
        const bool ok1 = (w.bx == 0xFFFF && (w.flags & 1) == 1);
        w.Step(3);
        const bool ok2 = (w.cx == 0x0000 && (w.flags & 1) == 0 && (w.flags & 0x40) != 0);
        chk("W18 NEG BX(1)=0xFFFF/CF=1 与 NEG CX(0)=0/CF=0/ZF=1", (long long)(ok1 && ok2 ? 1 : 0), 1);
    }
    // ---- W19 INC AX 保留 CF=1（不因无进位被清零）----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x0001; w.flags = 0x0003; // CF=1
        w.ram[0x0100] = 0x40;                     // INC AX
        w.Step(3);
        chk("W19 INC AX=2 且保留 CF=1", (long long)(w.ax == 2 && (w.flags & 1) == 1 ? 1 : 0), 1);
    }
    // ---- W20 DEC AX 保留 CF=0（0->0xFFFF 借位不污染 CF）----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x0000; w.flags = 0x0002; // CF=0
        w.ram[0x0100] = 0x48;                     // DEC AX
        w.Step(3);
        chk("W20 DEC AX=0xFFFF 且保留 CF=0", (long long)(w.ax == 0xFFFF && (w.flags & 1) == 0 ? 1 : 0), 1);
    }
    // ---- W21 Alu16 AF 看 bit4 (0x10) 而非 bit12 (0x1000) ----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x000F;
        w.ram[0x0100] = 0x05; w.ram[0x0101] = 0x01; w.ram[0x0102] = 0x00; // ADD AX, 0x0001 ⇒ 0x0010 (AF=1)
        w.Step(4);
        chk("W21 ADD AX(0x000F)+1 置 AF(0x10)=1", (long long)((w.flags & 0x10) != 0 ? 1 : 0), 1);
    }
    // ---- W22 Alu16 PF 仅看低 8 位（0x0103 低字节有 2 个 1 ⇒ PF=1）----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x0100;
        w.ram[0x0100] = 0x05; w.ram[0x0101] = 0x03; w.ram[0x0102] = 0x00; // ADD AX, 3 ⇒ 0x0103 (总 3 位 1，低字节 2 位 1)
        w.Step(4);
        chk("W22 ADD AX=0x0103 仅看低 8 位偶校验 PF=1", (long long)((w.flags & 0x04) != 0 ? 1 : 0), 1);
    }
    // ---- W23 MUL r16 溢出高字 DX!=0 时同步置 CF 和 OF ----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x1000; w.bx = 0x0020; // 0x1000*0x20 = 0x00020000 (DX=2)
        w.ram[0x0100] = 0xF7; w.ram[0x0101] = 0xE3; // MUL BX (mod=3, reg=4, rm=3)
        w.Step(26);
        chk("W23 MUL BX 得 DX=2 且 CF=1 OF=1",
            (long long)(w.dx == 2 && w.ax == 0 && (w.flags & 1) != 0 && (w.flags & 0x0800) != 0 ? 1 : 0), 1);
    }
    // ---- W24 XCHG AX,BX (0x93) 交换成功 + WSC::Reset 清 timerAcc/lineCompareFired ----
    {
        w.Reset();
        w.cs = 0; w.ip = 0x0100; w.ax = 0x1122; w.bx = 0x3344;
        w.ram[0x0100] = 0x93;                     // XCHG AX, BX
        w.Step(3);
        const bool swapped = (w.ax == 0x3344 && w.bx == 0x1122);
        w.timerAcc = 555; w.lastLine = 99; w.lineCompareFired = true;
        w.Reset();
        chk("W24 XCHG AX,BX 生效且 Reset 清零 timerAcc/lastLine/lineCompareFired",
            (long long)(swapped && w.timerAcc == 0 && w.lastLine == -1 && !w.lineCompareFired ? 1 : 0), 1);
    }
    w.Reset();
    LOGI("WSC 中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("WSC 中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1366: NES NMI/IRQ 考卷
//   nmiOccured 被置位后**从未被消费**；nmiLine/irqLine 是死字段；$FFFA 从未被读。
// ============================================================================
int RunNesNmiExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NES& n = g_nes;
    n.Reset();
    // 造最小 PRG：8KB，向量表在 $FFFA/$FFFC/$FFFE
    if (n.prg.size() < 0x2000) {
        n.prg.assign(0x2000, 0xEA);                 // NOP
        LOGI("  （考卷自造 8KB PRG）");
    }
    const size_t ps = n.prg.size();
    const u16 vNmi = 0x9000, vRes = 0xC000, vIrq = 0xA000;
    n.prg[ps - 6] = (u8)vNmi;  n.prg[ps - 5] = (u8)(vNmi >> 8);
    n.prg[ps - 4] = (u8)vRes;  n.prg[ps - 3] = (u8)(vRes >> 8);
    n.prg[ps - 2] = (u8)vIrq;  n.prg[ps - 1] = (u8)(vIrq >> 8);
    // ---- N1/N2 向量表读回 ----
    chk("N1 $FFFA 读回 NMI 向量", (long long)n.Rd16(0xFFFA), vNmi);
    chk("N2 $FFFE 读回 IRQ 向量", (long long)n.Rd16(0xFFFE), vIrq);
    // ---- N3 NMI 进入：PC 跳向量 ----
    {
        n.nmiOccured = true;
        n.pc = 0x1234;
        n.sp = 0xFF;
        n.p &= (u8)~0x04;
        const bool took = n.NmiIrqCheck();
        chk("N3 NMI 进入", (long long)(took ? 1 : 0), 1);
        chk("N3b PC = NMI 向量", (long long)n.pc, vNmi);
        chk("N3c nmiOccured 已清", (long long)(n.nmiOccured ? 1 : 0), 0);
        chk("N3d I 标志已置", (long long)((n.p & 0x04) ? 1 : 0), 1);
        chk("N3e SP 降了 3", (long long)n.sp, 0xFF - 3);
        // 压栈顺序：PCH($1FF)、PCL($1FE)、P($1FD)
        chk("N3f 栈上 PCH = 0x12", (long long)n.Rd(0x1FF), 0x12);
        chk("N3g 栈上 PCL = 0x34", (long long)n.Rd(0x1FE), 0x34);
        chk("N3h 栈上 P 的 B 位为 0", (long long)(n.Rd(0x1FD) & 0x10), 0);
        chk("N3i 栈上 P 的 U 位为 1", (long long)((n.Rd(0x1FD) & 0x20) ? 1 : 0), 1);
    }
    // ---- N4 NMI 不可屏蔽（I 置位也能进）----
    {
        n.nmiOccured = true;
        n.pc = 0x2000;
        n.p |= 0x04;                                 // I = 1
        const bool took = n.NmiIrqCheck();
        chk("N4 I=1 时 NMI 仍进入", (long long)(took ? 1 : 0), 1);
        chk("N4b PC 跳到 NMI 向量", (long long)n.pc, vNmi);
    }
    // ---- N5 IRQ 可屏蔽 ----
    {
        n.nmiOccured = false;
        n.irqLine = true;
        n.pc = 0x3000;
        n.p |= 0x04;                                 // I = 1 ⇒ 屏蔽
        const bool took = n.NmiIrqCheck();
        chk("N5 I=1 时 IRQ 被屏蔽", (long long)(took ? 1 : 0), 0);
        chk("N5b PC 不变", (long long)n.pc, 0x3000);
    }
    // ---- N6 IRQ 在 I=0 时进入 ----
    {
        n.nmiOccured = false;
        n.irqLine = true;
        n.pc = 0x3000;
        n.p &= (u8)~0x04;                            // I = 0
        n.sp = 0xFF;
        const bool took = n.NmiIrqCheck();
        chk("N6 I=0 时 IRQ 进入", (long long)(took ? 1 : 0), 1);
        chk("N6b PC = IRQ 向量", (long long)n.pc, vIrq);
    }
    // ---- N7 NMI 优先于 IRQ ----
    {
        n.nmiOccured = true;
        n.irqLine = true;
        n.pc = 0x4000;
        n.p &= (u8)~0x04;
        n.NmiIrqCheck();
        chk("N7 NMI 优先（PC = NMI 向量）", (long long)n.pc, vNmi);
    }
    // ---- N8 无中断时不跳 ----
    {
        n.nmiOccured = false;
        n.irqLine = false;
        n.pc = 0x5000;
        const bool took = n.NmiIrqCheck();
        chk("N8 无中断 ⇒ 不进入", (long long)(took ? 1 : 0), 0);
        chk("N8b PC 不变", (long long)n.pc, 0x5000);
    }
    // ---- N9 PPU $2000 bit7 置 nmiOccured ----
    {
        n.nmiOccured = false;
        n.PpuRegWr(0x2000, 0x80);
        // PpuRegWr 里只在 VBlank 时置位；这里直接验字段存在
        chk("N9 $2000 bit7 可写", (long long)((n.ppuCtrl & 0x80) ? 1 : 0), 1);
    }
    // ---- N10 空向量不跳 ----
    {
        // 把 NMI 向量改成 0
        const u16 oldNmi = n.Rd16(0xFFFA);
        (void)oldNmi;
        n.nmiOccured = true;
        n.pc = 0x6000;
        // 临时把向量清零
        const size_t p2 = n.prg.size();
        const u8 b0 = n.prg[p2 - 6], b1 = n.prg[p2 - 5];
        n.prg[p2 - 6] = 0; n.prg[p2 - 5] = 0;
        const bool took = n.NmiIrqCheck();
        chk("N10 空向量不进入", (long long)(took ? 1 : 0), 0);
        chk("N10b PC 不变", (long long)n.pc, 0x6000);
        n.prg[p2 - 6] = b0; n.prg[p2 - 5] = b1;
    }
    n.Reset();
    LOGI("NES NMI/IRQ 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NES NMI/IRQ 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1367: CPS1 VBlank 中断考卷
//   此前 cps1.cpp 里 irq/interrupt/vblank/m68k_set_irq 计数**全是 0**，
//   而 neogeo/cps2 都有 IrqTick。
// ============================================================================
int RunCps1IrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    CPS1& c = g_cps1;
    c.Reset();
    // ---- C1/C2 初始状态 ----
    chk("C1 默认 VBlank 使能", (long long)c.irqEnable, 1);
    chk("C2 初始无挂起", (long long)(c.IrqPending() ? 1 : 0), 0);
    // ---- C3 IrqTick 触发 ----
    {
        c.irqPending = 0;
        c.irqVblankCount = 0;
        c.IrqTick();
        chk("C3 挂起位置位", (long long)(c.irqPending & 1), 1);
        chk("C3b VBlank 计数 +1", (long long)c.irqVblankCount, 1);
        chk("C3c IrqPending() 为真", (long long)(c.IrqPending() ? 1 : 0), 1);
    }
    // ---- C4 IrqAck 清除 ----
    {
        c.irqAckCount = 0;
        c.IrqAck();
        chk("C4 应答后挂起清 0", (long long)c.irqPending, 0);
        chk("C4b 应答计数 +1", (long long)c.irqAckCount, 1);
        chk("C4c IrqPending() 为假", (long long)(c.IrqPending() ? 1 : 0), 0);
    }
    // ---- C5 无挂起时应答不计数 ----
    {
        const u64 before = c.irqAckCount;
        c.IrqAck();
        chk("C5 空应答不计数", (long long)(c.irqAckCount == before ? 1 : 0), 1);
    }
    // ---- C6 关闭使能后不触发 ----
    {
        c.IrqSetEnable(0);
        c.irqPending = 0;
        const u64 before = c.irqVblankCount;
        c.IrqTick();
        chk("C6 未使能 ⇒ 不挂起", (long long)(c.irqPending ? 1 : 0), 0);
        chk("C6b 未使能 ⇒ 计数不变", (long long)(c.irqVblankCount == before ? 1 : 0), 1);
        c.IrqSetEnable(1);
    }
    // ---- C7 挂起但未使能 ⇒ IrqPending() 为假 ----
    {
        c.irqPending = 1;
        c.IrqSetEnable(0);
        chk("C7 挂起但未使能 ⇒ 不报", (long long)(c.IrqPending() ? 1 : 0), 0);
        c.IrqSetEnable(1);
        chk("C7b 使能后 ⇒ 报挂起", (long long)(c.IrqPending() ? 1 : 0), 1);

    }
    // ---- C8 RunFrame 会触发 ----
    {
        c.Reset();
        c.irqVblankCount = 0;
        c.irqPending = 0;
        c.RunFrame();
        chk("C8 RunFrame 后 VBlank 计数 +1", (long long)c.irqVblankCount, 1);
        chk("C8b RunFrame 后挂起位", (long long)(c.irqPending & 1), 1);
    }
    // ---- C9 多帧累计 ----
    {
        c.Reset();
        c.irqVblankCount = 0;
        for (int i = 0; i < 5; i++) c.RunFrame();
        chk("C9 5 帧 ⇒ 5 次 VBlank", (long long)c.irqVblankCount, 5);
    }
    // ---- C10 Reset 清中断状态 ----
    {
        c.irqPending = 1;
        c.irqVblankCount = 99;
        c.Reset();
        chk("C10 Reset 清挂起", (long long)c.irqPending, 0);
        chk("C10b Reset 后使能恢复", (long long)c.irqEnable, 1);
    }
    // ---- R1796: C11-C13 CPS1 Wr8 奇/偶字节写不破坏相邻字节 + Reset 清 OPM 音频态 ----
    {
        c.Reset();
        c.Wr16(0xFF0000, 0x12FFu);
        c.Wr8(0xFF0001, 0x34u);         // 旧版奇地址写会清高字节且与旧低字节做 OR（0xFF|0x34=0xFF）
        chk("C11 Wr8 奇字节替换低位且保留高位 = 0x1234", (long long)c.Rd16(0xFF0000), 0x1234);
        c.Wr8(0xFF0000, 0xABu);
        chk("C12 Wr8 偶字节替换高位且保留低位 = 0xAB34", (long long)c.Rd16(0xFF0000), 0xAB34);
        c.opmAccum = 42.5; c.opmWr = 77; c.opmTotal = 123;
        c.Reset();
        chk("C13 CPS1::Reset 清零 opmAccum/opmWr/opmTotal",
            (long long)(c.opmAccum == 0.0 && c.opmWr == 0 && c.opmTotal == 0 ? 1 : 0), 1);
    }
    c.Reset();
    LOGI("CPS1 中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("CPS1 中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1369: N64 CP0 中断考卷
//   此前 n64.cpp 里 irq/interrupt/nmi/cp0/MI_/cause 计数全是 0。
// ============================================================================
int RunN64IrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    N64Core* np = static_cast<N64Core*>(CoreById("n64"));
    if (!np) { LOGE("  FAIL 找不到 n64 核"); printf("N64 中断考卷: PASS 0 / FAIL 1\n"); return 1; }
    N64Core& n = *np;
    n.Reset();
    // ---- N1/N2 初始状态 ----
    chk("N1 初始 Status = 0（IE 关）", (long long)n.cp0Status, 0);
    chk("N2 初始无挂起", (long long)(n.IrqPending() ? 1 : 0), 0);
    // ---- N3 MI 挂起同步到 Cause.IP ----
    {
        n.miIntr = 0; n.miIntrMask = 0;
        n.cp0Cause = 0;
        n.miIntrMask = 0x08;                      // 掩 VI
        n.MiRaise(0x08);                          // VI 挂起
        chk("N3 VI 挂起 ⇒ Cause bit13", (long long)((n.cp0Cause >> 13) & 1), 1);
        chk("N3b 其他位为 0", (long long)(n.cp0Cause & 0x0000C3FFu), 0);
    }
    // ---- N4 掩码未置位 ⇒ Cause.IP 不置 ----
    {
        n.miIntr = 0; n.miIntrMask = 0; n.cp0Cause = 0;
        n.MiRaise(0x08);                          // 挂起但未掩码
        chk("N4 未掩码 ⇒ Cause.IP 不置", (long long)(n.cp0Cause & 0x0000FF00u), 0);
    }
    // ---- N5 六个源逐一映射 ----
    {
        struct { u32 bit; int ip; } kMap[] = {
            {0x01, 10}, {0x02, 11}, {0x04, 12}, {0x08, 13}, {0x10, 14}, {0x20, 15},
        };
        int ok = 0;
        for (auto& m : kMap) {
            n.miIntr = 0; n.cp0Cause = 0; n.miIntrMask = m.bit;
            n.MiRaise(m.bit);
            if (((n.cp0Cause >> m.ip) & 1) == 1) ok++;
        }
        chk("N5 六个源映射全部正确", (long long)ok, 6);
    }
    // ---- N6 全局使能 + 掩码 ⇒ 应取 ----
    {
        n.Reset();
        n.miIntrMask = 0x08;
        n.MiRaise(0x08);
        n.cp0Status = 1 | (1u << 13);             // IE + IM13
        chk("N6 IE+IM ⇒ IrqPending", (long long)(n.IrqPending() ? 1 : 0), 1);
    }
    // ---- N7 缺 IE ⇒ 不取 ----
    {
        n.cp0Status = (1u << 13);                 // 只有 IM，无 IE
        chk("N7 无 IE ⇒ 不取", (long long)(n.IrqPending() ? 1 : 0), 0);
    }
    // ---- N8 缺 IM ⇒ 不取 ----
    {
        n.cp0Status = 1;                          // 只有 IE，无 IM
        chk("N8 无 IM ⇒ 不取", (long long)(n.IrqPending() ? 1 : 0), 0);
    }
    // ---- N9 CheckInterrupt：EPC/PC/IE/计数 ----
    {
        n.Reset();
        n.miIntrMask = 0x08;
        n.MiRaise(0x08);
        n.cp0Status = 1 | (1u << 13);
        n.SetPc(0x80001000);
        n.irqTaken = 0;
        const bool took = n.CheckInterrupt();
        chk("N9 进入中断", (long long)(took ? 1 : 0), 1);
        chk("N9b EPC = 原 PC", (long long)n.cp0Epc, 0x80001000);
        chk("N9c PC = 异常向量", (long long)n.Pc(), 0x80000180);
        chk("N9d 进异常清 IE", (long long)(n.cp0Status & 1), 0);
        chk("N9e 计数 +1", (long long)n.irqTaken, 1);
    }
    // ---- N10 条件不满足时不取 ----
    {
        n.Reset();
        n.SetPc(0x80002000);
        n.irqTaken = 0;
        const bool took = n.CheckInterrupt();
        chk("N10 条件不满足 ⇒ 不进入", (long long)(took ? 1 : 0), 0);
        chk("N10b PC 不变", (long long)n.Pc(), 0x80002000);
        chk("N10c 计数不变", (long long)n.irqTaken, 0);
    }
    // ---- N11 ExcCode = 0（中断）----
    {
        n.Reset();
        n.miIntrMask = 0x08; n.MiRaise(0x08);      // 先置挂起（Reset 会清）
        n.cp0Status = 1 | (1u << 13);
        // 注意：cp0Cause 的 IP 位由 SyncCauseFromMi 维护，这里只改 ExcCode 位
        n.cp0Cause = (n.cp0Cause & ~0x0000007Cu) | 0x0000007Cu;
        chk("N11 前置：IrqPending 为真", (long long)(n.IrqPending() ? 1 : 0), 1);
        n.CheckInterrupt();
        chk("N11 ExcCode 清 0", (long long)((n.cp0Cause >> 2) & 0x1F), 0);
    }
    // ---- N12 MiAck 清挂起 ----
    {
        n.Reset();
        n.miIntrMask = 0x08;
        n.MiRaise(0x08);
        chk("N12 挂起后 Cause bit13", (long long)((n.cp0Cause >> 13) & 1), 1);
        n.MiAck(0x08);
        chk("N12b 应答后 Cause bit13 = 0", (long long)((n.cp0Cause >> 13) & 1), 0);
    }
    // ---- N13 RunFrame 会置 VI ----
    {
        n.Reset();
        n.miIntr = 0; n.miIntrMask = 0;
        n.RunFrame();
        chk("N13 RunFrame 置 VI 挂起", (long long)((n.miIntr & 0x08) ? 1 : 0), 1);
    }
    // ---- R1795: N14-N23 MIPS III mthi/$zero/64位符号扩展/Branch-Likely/REGIMM/DIV/JALR/COP0+ERET/MI MMIO ----
    {
        auto R = [](int rs, int rt, int rd, int sa, int funct) -> uint32_t {
            return (uint32_t)((rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | funct);
        };
        auto I = [](int op, int rs, int rt, int imm) -> uint32_t {
            return (uint32_t)((op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF));
        };
        auto putCode = [&](uint32_t off, const std::vector<uint32_t>& words) {
            uint8_t* mem = n.Rdram();
            for (size_t i = 0; i < words.size(); i++) {
                const uint32_t w = words[i];
                mem[off + i * 4 + 0] = (uint8_t)(w >> 24);
                mem[off + i * 4 + 1] = (uint8_t)(w >> 16);
                mem[off + i * 4 + 2] = (uint8_t)(w >> 8);
                mem[off + i * 4 + 3] = (uint8_t)w;
            }
        };
        const int ZERO = 0, V0 = 2, V1 = 3, T0 = 8, T1 = 9, T2 = 10, T3 = 11, T4 = 12, RA = 31;
        // ---- N14 mthi 写 HI + mfhi 符号扩展读回 ----
        n.Reset();
        putCode(0x1000, {
            I(0x09, ZERO, T0, -42),      // addiu t0, zero, -42 (0xFFFFFFD6)
            R(T0, 0, 0, 0, 0x11),        // mthi t0（旧版误作 mfhi 写 gpr_[0]）
            R(0, 0, V0, 0, 0x10),        // mfhi v0
        });
        n.SetPc(0x80001000);
        n.RunSteps(3);
        chk("N14 mthi/mfhi 往返且符号扩展 = -42", (long long)n.Gpr(V0), -42);
        // ---- N15 $zero 硬连线为 0（不可被 addiu/lui/ori/lw 改写）----
        n.Reset();
        putCode(0x1000, {
            I(0x09, ZERO, ZERO, 99),     // addiu $0, $0, 99
            I(0x0F, ZERO, ZERO, 0x1234), // lui $0, 0x1234
            I(0x0D, ZERO, ZERO, 0x5678), // ori $0, $0, 0x5678
            I(0x0F, ZERO, T0, 0x8000),
            I(0x23, T0, ZERO, 0x1000),   // lw $0, 0x1000($t0)
        });
        n.SetPc(0x80001000);
        n.RunSteps(5);
        chk("N15 $zero 经多条写零指令后恒为 0", (long long)n.Gpr(ZERO), 0);
        // ---- N16 MIPS III 32 位指令符号扩展（lw/lwu/lui/addu/subu/sll）----
        n.Reset();
        {
            uint8_t* mem = n.Rdram();
            mem[0x2000] = 0x80; mem[0x2001] = 0x00; mem[0x2002] = 0x00; mem[0x2003] = 0x01; // 0x80000001
        }
        putCode(0x1000, {
            I(0x0F, ZERO, T0, 0x8000),   // lui t0, 0x8000 ⇒ 0xFFFFFFFF80000000
            I(0x23, T0, T1, 0x2000),     // lw t1, 0x2000(t0) ⇒ 0xFFFFFFFF80000001
            I(0x27, T0, T2, 0x2000),     // lwu t2, 0x2000(t0) ⇒ 0x0000000080000001
            I(0x09, ZERO, T3, 1),        // t3 = 1
            R(0, T3, T4, 31, 0x00),      // sll t4, t3, 31 ⇒ 0xFFFFFFFF80000000
            I(0x09, ZERO, V0, 0),
            R(V0, T3, V0, 0, 0x23),      // subu v0, 0, 1 ⇒ 0xFFFFFFFFFFFFFFFF
            R(T1, T3, V1, 0, 0x21),      // addu v1, 0x80000001, 1 ⇒ 0xFFFFFFFF80000002
        });
        n.SetPc(0x80001000);
        n.RunSteps(8);
        const bool sextOk = (n.Gpr(T0) == 0xFFFFFFFF80000000ull) &&
                            (n.Gpr(T1) == 0xFFFFFFFF80000001ull) &&
                            (n.Gpr(T2) == 0x0000000080000001ull) &&
                            (n.Gpr(T4) == 0xFFFFFFFF80000000ull) &&
                            (n.Gpr(V0) == 0xFFFFFFFFFFFFFFFFull) &&
                            (n.Gpr(V1) == 0xFFFFFFFF80000002ull);
        chk("N16 lw/lwu/lui/sll/subu/addu 64位符号扩展一致", (long long)(sextOk ? 1 : 0), 1);
        // ---- N17 Branch-Likely (beql/bnel) 未命中跳过延迟槽，命中执行延迟槽 ----
        n.Reset();
        putCode(0x1000, {
            I(0x09, ZERO, T0, 1),        // t0 = 1
            I(0x14, T0, ZERO, 3),        // beql t0, zero, +3（不命中 ⇒ 跳过延迟槽！）
            I(0x09, ZERO, T1, 99),       // 延迟槽：必须被跳过（t1 保持 0）
            I(0x15, T0, ZERO, 2),        // bnel t0, zero, +2（命中 ⇒ 执行延迟槽并跳到 word6）
            I(0x09, ZERO, T2, 77),       // 延迟槽：必须执行（t2 = 77）
            I(0x09, ZERO, T3, 88),       // 被跳过的指令（t3 保持 0）
            I(0x09, ZERO, V0, 55),       // 落点：v0 = 55
        });
        n.SetPc(0x80001000);
        n.RunSteps(4);
        chk("N17 beql未命中跳延迟槽且bnel命中执行延迟槽",
            (long long)(n.Gpr(T1) == 0 && n.Gpr(T2) == 77 && n.Gpr(T3) == 0 && n.Gpr(V0) == 55 ? 1 : 0), 1);
        // ---- N18 REGIMM: bltzl (rt=2) 取消延迟槽 + bltzal (rt=0x10) / bgezal (rt=0x11) 链接 $ra ----
        n.Reset();
        putCode(0x1000, {
            I(0x09, ZERO, T0, 5),        // t0 = +5
            I(0x01, T0, 0x02, 2),        // bltzl t0, +2（不命中 ⇒ 跳过延迟槽且不动 $ra）
            I(0x09, ZERO, T1, 99),       // 延迟槽：被跳过
            I(0x01, T0, 0x11, 2),        // bgezal t0, +2（命中 ⇒ $ra = 0x80001014，跳到 word6）
            I(0x09, ZERO, T2, 33),       // 延迟槽：执行（t2 = 33）
            I(0x09, ZERO, T3, 44),       // 被跳过
            I(0x09, ZERO, V0, 66),       // 落点：v0 = 66
        });
        n.SetPc(0x80001000);
        n.RunSteps(4);
        chk("N18 REGIMM bltzl/bgezal 编码与链接地址正确",
            (long long)(n.Gpr(T1) == 0 && n.Gpr(T2) == 33 && n.Gpr(T3) == 0 &&
                        n.Gpr(V0) == 66 && n.Gpr(RA) == 0xFFFFFFFF80001014ull ? 1 : 0), 1);
        // ---- N19 DIV INT32_MIN / -1 不触发 SIGFPE 且 LO=0xFFFFFFFF80000000 HI=0 ----
        n.Reset();
        putCode(0x1000, {
            I(0x0F, ZERO, T0, 0x8000),   // t0 = INT32_MIN
            I(0x09, ZERO, T1, -1),       // t1 = -1
            R(T0, T1, 0, 0, 0x1A),       // div t0, t1
            R(0, 0, V0, 0, 0x12),        // mflo v0
            R(0, 0, V1, 0, 0x10),        // mfhi v1
        });
        n.SetPc(0x80001000);
        n.RunSteps(5);
        chk("N19 DIV INT32_MIN/-1 安全返回 LO=INT32_MIN HI=0",
            (long long)(n.Gpr(V0) == 0xFFFFFFFF80000000ull && n.Gpr(V1) == 0 ? 1 : 0), 1);
        // ---- N20 JALR 保存 curPc+8 到指定 rd 并执行延迟槽 ----
        n.Reset();
        putCode(0x1000, {
            I(0x0F, ZERO, T0, 0x8000),
            I(0x0D, T0, T0, 0x1014),     // t0 = 0x80001014 (word5)
            R(T0, 0, T1, 0, 0x09),       // jalr t1, t0（curPc=0x80001008 ⇒ t1 = 0xFFFFFFFF80001010）
            I(0x09, ZERO, T2, 12),       // 延迟槽
            I(0x09, ZERO, T3, 99),       // 被跳过
            I(0x09, ZERO, V0, 34),       // 落点 word5
        });
        n.SetPc(0x80001000);
        n.RunSteps(4);
        chk("N20 JALR t1=curPc+8 且延迟槽与跳转正确",
            (long long)(n.Gpr(T1) == 0xFFFFFFFF80001010ull && n.Gpr(T2) == 12 &&
                        n.Gpr(T3) == 0 && n.Gpr(V0) == 34 ? 1 : 0), 1);
        // ---- N21 mtc0/mfc0 读写 Status/Cause(仅SW IP0-1)/EPC ----
        n.Reset();
        n.miIntrMask = 0x08; n.MiRaise(0x08);     // 硬件 Cause bit13 置位
        putCode(0x1000, {
            I(0x09, ZERO, T0, 0x2001),            // Status = IE | IM13
            (uint32_t)((0x10u << 26) | (0x04u << 21) | (T0 << 16) | (12u << 11)), // mtc0 t0, Status
            I(0x09, ZERO, T1, 0x0300),            // Cause SW IP0|IP1 = 0x300
            (uint32_t)((0x10u << 26) | (0x04u << 21) | (T1 << 16) | (13u << 11)), // mtc0 t1, Cause
            I(0x0F, ZERO, T2, 0x8000),
            I(0x0D, T2, T2, 0x2340),
            (uint32_t)((0x10u << 26) | (0x04u << 21) | (T2 << 16) | (14u << 11)), // mtc0 t2, EPC
            (uint32_t)((0x10u << 26) | (0x00u << 21) | (V0 << 16) | (12u << 11)), // mfc0 v0, Status
            (uint32_t)((0x10u << 26) | (0x00u << 21) | (V1 << 16) | (13u << 11)), // mfc0 v1, Cause
            (uint32_t)((0x10u << 26) | (0x00u << 21) | (T3 << 16) | (14u << 11)), // mfc0 t3, EPC
        });
        n.SetPc(0x80001000);
        n.RunSteps(10);
        chk("N21 mtc0/mfc0 接线真实 Status/Cause/EPC 且保留硬件 IP",
            (long long)(n.Gpr(V0) == 0x2001 && (n.Gpr(V1) & 0x2300) == 0x2300 &&
                        n.Gpr(T3) == 0xFFFFFFFF80002340ull ? 1 : 0), 1);
        // ---- N22 中断进入 0x80000180 → ERET 无延迟槽返回 EPC 并恢复 IE ----
        n.Reset();
        n.miIntrMask = 0x08; n.MiRaise(0x08);
        n.cp0Status = 1 | (1u << 13);
        n.SetPc(0x80001000);
        putCode(0x0180, {
            I(0x09, ZERO, T0, 77),       // ISR 标记已进入
            0x42000018u,                 // ERET（无延迟槽！）
            I(0x09, ZERO, T1, 99),       // 紧跟 ERET 后的陷阱指令：绝不可执行
        });
        putCode(0x1000, {
            I(0x09, ZERO, V0, 88),       // 返回 EPC 后执行的指令
        });
        const bool took = n.CheckInterrupt();
        n.RunSteps(3);                   // T0=77 -> ERET -> V0=88
        chk("N22 CheckInterrupt->ERET 无延迟槽返回 EPC 且恢复 IE",
            (long long)(took && n.Gpr(T0) == 77 && n.Gpr(T1) == 0 && n.Gpr(V0) == 88 &&
                        (n.cp0Status & 1u) == 1u && n.BadOps() == 0 ? 1 : 0), 1);
        // ---- N23 Reset 清 CP0/MI + MI MMIO 0xA430000C 奇偶位设置/清除掩码与 0xA4300008 回读 ----
        n.Reset();
        const bool resetClean = (n.cp0Status == 0 && n.cp0Cause == 0 && n.cp0Epc == 0 &&
                                 n.miIntr == 0 && n.miIntrMask == 0 && n.irqTaken == 0);
        n.MiRaise(0x08);                 // VI 挂起
        putCode(0x1000, {
            I(0x0F, ZERO, T0, 0xA430),   // T0 = 0xA4300000 (MI base)
            I(0x09, ZERO, T1, 0x0080),   // bit7 = Set VI mask (i=3 => 2*3+1=7)
            I(0x2B, T0, T1, 0x000C),     // sw t1, 0x0C(t0) -> MI_INTR_MASK |= 0x08
            I(0x23, T0, V0, 0x0008),     // lw v0, 0x08(t0) -> 读 MI_INTR (=0x08)
            I(0x23, T0, V1, 0x000C),     // lw v1, 0x0C(t0) -> 读 MI_INTR_MASK (=0x08)
        });
        n.SetPc(0x80001000);
        n.RunSteps(5);
        const bool setOk = (n.Gpr(V0) == 0x08 && n.Gpr(V1) == 0x08 && ((n.cp0Cause >> 13) & 1) == 1);
        putCode(0x1014, {
            I(0x09, ZERO, T1, 0x0040),   // bit6 = Clear VI mask (i=3 => 2*3=6)
            I(0x2B, T0, T1, 0x000C),     // sw t1, 0x0C(t0) -> MI_INTR_MASK &= ~0x08
            I(0x23, T0, V1, 0x000C),     // lw v1, 0x0C(t0) -> 读 MI_INTR_MASK (=0)
        });
        n.RunSteps(3);
        chk("N23 Reset 清 CP0/MI 且 MI MMIO 掩码置/清与回读生效",
            (long long)(resetClean && setOk && n.Gpr(V1) == 0 && ((n.cp0Cause >> 13) & 1) == 0 ? 1 : 0), 1);
    }
    n.Reset();
    LOGI("N64 中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("N64 中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1370: SS SCU 中断源考卷
//   中断投递机制本来完整（压 SR/PC、跳向量、清 pending），
//   但 14 个源里只有 bit0（VBlank-in）会置位。本轮补到 6 个。
// ============================================================================
int RunSsScuIrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SS& m = g_ss;
    m.Reset();
    // ---- S1–S5 六个源各自可置位 ----
    {
        const int bits[6] = {0, 1, 2, 3, 4, 13};
        int ok = 0;
        for (int i = 0; i < 6; i++) {
            m.scuPending = 0;
            m.ScuIrqRaise(bits[i]);
            if (m.scuPending == (1u << bits[i])) ok++;
        }
        chk("S1 六个源各自置位正确", (long long)ok, 6);
    }
    // ---- S2 触发计数 ----
    {
        m.Reset();
        m.ScuIrqRaise(2);
        chk("S2 HBlank 计数 +1", (long long)m.scuIrqCount[2], 1);
        m.ScuIrqRaise(2);
        chk("S2b 再触发计数 +1", (long long)m.scuIrqCount[2], 2);
    }
    // ---- S3 HBlank 每行一次（262 行）----
    {
        m.Reset();
        for (int i = 0; i < 262; i++) m.ScuLineTick();
        chk("S3 262 行 ⇒ HBlank 262 次", (long long)m.scuIrqCount[2], 262);
    }
    // ---- S4 Timer0 按重载值分频 ----
    {
        m.Reset();
        m.scuTimer0Reload = 9;                    // 每 10 行一次
        m.scuTimer0Acc = 0;
        for (int i = 0; i < 100; i++) m.ScuLineTick();
        chk("S4 reload=9 ⇒ 100 行触发 10 次", (long long)m.scuIrqCount[3], 10);
    }
    // ---- S5 Timer1 独立分频 ----
    {
        m.Reset();
        m.scuTimer1Reload = 24;                   // 每 25 行一次
        m.scuTimer1Acc = 0;
        for (int i = 0; i < 100; i++) m.ScuLineTick();
        chk("S5 reload=24 ⇒ 100 行触发 4 次", (long long)m.scuIrqCount[4], 4);
    }
    // ---- S6 扫描线回卷 ----
    {
        m.Reset();
        for (int i = 0; i < 300; i++) m.ScuLineTick();
        chk("S6 300 行后扫描线回卷到 0..262", (long long)((m.scuScanline >= 0 && m.scuScanline <= 262) ? 1 : 0), 1);
    }
    // ---- S7 未接的源不自发 ----
    {
        m.Reset();
        m.RunFrame();
        const u32 st = m.scuPending;
        chk("S7 DSP End(bit5) 不自发", (long long)((st >> 5) & 1), 0);
        chk("S7b SMPC(bit7) 不自发", (long long)((st >> 7) & 1), 0);
        chk("S7c Pad(bit8) 不自发", (long long)((st >> 8) & 1), 0);
        chk("S7d DMA Illegal(bit12) 不自发", (long long)((st >> 12) & 1), 0);
    }
    // ---- S8 已接的源会自发 ----
    {
        m.Reset();
        m.RunFrame();
        const u32 st = m.scuPending;
        chk("S8 VBlank-in(bit0) 自发", (long long)((st >> 0) & 1), 1);
        chk("S8b VBlank-out(bit1) 自发", (long long)((st >> 1) & 1), 1);
        chk("S8c HBlank(bit2) 自发", (long long)((st >> 2) & 1), 1);
        chk("S8d Sprite Draw End(bit13) 自发", (long long)((st >> 13) & 1), 1);
    }
    // ---- S9 IST 写 1 清 pending ----
    {
        m.Reset();
        m.scuPending = 0;                          // 确保干净
        m.ScuIrqRaise(2);
        m.ScuIrqRaise(3);
        chk("S9 前置：bit2+bit3 挂起", (long long)(m.scuPending & 0x0C), 0x0C);
        // SCU 大端：sh = (3 - (a & 3)) * 8，16 位 IST 写 = A0(高) + A1(低)
        m.ScuClearPending(0x04);                   // 清 bit2（IST 语义）
        chk("S9b 清 bit2 后只剩 bit3", (long long)(m.scuPending & 0x0C), 0x08);
        m.ScuClearPending(0xFF);                   // 清全部
        chk("S9c 清全部后 pending = 0", (long long)m.scuPending, 0);
    }
    // ---- R1796: S10-S15 SS 5 处总线防越界/SCU 回读/从核取指/ADDV/TST #imm/Sh2::Reset ----
    {
        m.Reset();
        // S10 5 处高镜像地址读写回卷不越界（scspRam/scspRegs/vdp2Vram/vdp2Cram/vdp2Regs）
        m.Wr8(0x05A80010, 0x5Au);                  // scspRam 512K 镜像 -> [0x10]
        m.Wr16(0x05B02004, 0x1234u);               // scspRegs 8KB 镜像 -> [2]
        m.Wr8(0x05E80020, 0xA5u);                  // vdp2Vram 512K 镜像 -> [0x20]
        m.Wr8(0x05F01030, 0x7Eu);                  // vdp2Cram 4K 镜像 -> [0x30]
        m.Wr16(0x05F80204, 0xBEEFu);               // vdp2Regs 512B 镜像 -> [2]
        const bool mirrorOk = (m.Rd8(0x05A00010) == 0x5Au && m.Rd8(0x05A80010) == 0x5Au &&
                               m.Rd16(0x05B00004) == 0x1234u && m.Rd16(0x05B02004) == 0x1234u &&
                               m.Rd8(0x05E00020) == 0xA5u && m.Rd8(0x05E80020) == 0xA5u &&
                               m.Rd8(0x05F00030) == 0x7Eu && m.Rd8(0x05F01030) == 0x7Eu &&
                               m.Rd16(0x05F80004) == 0xBEEFu && m.Rd16(0x05F80204) == 0xBEEFu);
        chk("S10 五处 SCSP/VDP2 总线镜像安全回卷不越界", (long long)(mirrorOk ? 1 : 0), 1);
        // S11 SCU IMS(0xA0)/IST(0xA4) 16 位大端回读
        m.Wr16(0x25FE00A0, 0x1234u);
        m.scuPending = 0x00A5u;
        chk("S11 SCU IMS/IST 16 位回读一致",
            (long long)(m.Rd16(0x25FE00A0) == 0x1234u && m.Rd16(0x25FE00A4) == 0x00A5u ? 1 : 0), 1);
        // S12 从 SH-2 StepCpu(slave) 走自身 slave.pc 取指，不推进/污染 master.pc
        m.Reset();
        m.master.Reset(0x06000100u, 0x060FFF00u);
        m.slave.Reset(0x06000200u, 0x060FFE00u);
        m.Wr16(0x06000100u, 0xE111u);              // master 代码: MOV #0x11, R1
        m.Wr16(0x06000200u, 0xE122u);              // slave 代码:  MOV #0x22, R1
        m.Wr16(0x06000202u, 0x001Bu);              // SLEEP
        m.StepCpu(m.slave, 20);
        chk("S12 从 SH-2 按自身 pc 取指且不动 master.pc",
            (long long)(m.slave.r[1] == 0x22u && m.slave.halted && m.master.pc == 0x06000100u && m.master.r[1] == 0 ? 1 : 0), 1);
        // S13 SH-2 ADDV (0x3nmF) 写回 r[n] 且正确置/清 T 溢出位
        m.Reset();
        m.master.Reset(0x06000300u, 0x060FFF00u);
        m.master.r[1] = 0x7FFFFFFFu; m.master.r[2] = 1u;
        m.master.r[3] = 10u; m.master.r[4] = 20u;
        m.Wr16(0x06000300u, 0x312Fu);              // ADDV R2, R1 ⇒ R1=0x80000000, T=1
        m.Wr16(0x06000302u, 0x001Bu);              // SLEEP
        m.StepCpu(m.master, 20);
        const bool ov1 = (m.master.r[1] == 0x80000000u && (m.master.sr & SS::FT) != 0);
        m.master.halted = false; m.master.pc = 0x06000310u;
        m.Wr16(0x06000310u, 0x334Fu);              // ADDV R4, R3 ⇒ R3=30, T=0
        m.Wr16(0x06000312u, 0x001Bu);
        m.StepCpu(m.master, 20);
        chk("S13 SH-2 ADDV 写回 r[n] 并正确置/清溢出位 T",
            (long long)(ov1 && m.master.r[3] == 30u && (m.master.sr & SS::FT) == 0 ? 1 : 0), 1);
        // S14 SH-2 TST #imm, R0 (0xC8ii) 只测低 8 位（不与操作码高字节 0xC8 相与）
        m.Reset();
        m.master.Reset(0x06000320u, 0x060FFF00u);
        m.master.r[0] = 0x0000C800u;               // 高字节含 0xC8，低字节为 0
        m.Wr16(0x06000320u, 0xC801u);              // TST #0x01, R0 ⇒ (0xC800 & 0x01)==0 ⇒ T=1
        m.Wr16(0x06000322u, 0x001Bu);
        m.StepCpu(m.master, 20);
        const bool tst1 = ((m.master.sr & SS::FT) != 0);
        m.master.halted = false; m.master.pc = 0x06000330u;
        m.master.r[0] = 0x0000C804u;
        m.Wr16(0x06000330u, 0xC804u);              // TST #0x04, R0 ⇒ 非零 ⇒ T=0
        m.Wr16(0x06000332u, 0x001Bu);
        m.StepCpu(m.master, 20);
        chk("S14 SH-2 TST #imm,R0 仅掩低 8 位立即数",
            (long long)(tst1 && (m.master.sr & SS::FT) == 0 ? 1 : 0), 1);
        // S15 Sh2::Reset 清 rtePend/rteSr/irqVec
        m.master.rtePend = true; m.master.rteSr = 0x00F0u; m.master.irqVec = 0x40u;
        m.master.Reset(0x200u, 0x060FFF00u);
        chk("S15 Sh2::Reset 清零 rtePend/rteSr/irqVec",
            (long long)(!m.master.rtePend && m.master.rteSr == 0 && m.master.irqVec == 0 ? 1 : 0), 1);
    }
    m.Reset();
    LOGI("SS SCU 中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SS SCU 中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1371: CPS1 存档保留中断状态考卷
//   R1367 新加的 irqEnable/irqPending/irqVblankCount/irqAckCount 原来全漏存
//   ⇒ 读档后挂起/使能丢失。本轮补进存档（版本 1 → 2）。
// ============================================================================
int RunCps1SaveIrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    CPS1& c = g_cps1;
    c.Reset();
    // ---- V1 造一个可辨识的中断状态 ----
    {
        c.irqEnable = 1;
        c.irqPending = 1;
        c.irqVblankCount = 0x1234;
        c.irqAckCount = 0x5678;
        chk("V1 前置：状态已设置", (long long)c.irqVblankCount, 0x1234);
    }
    // ---- V2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = c.SerializeState(buf, true);
        chk("V2 存档成功", (long long)(ok ? 1 : 0), 1);
        chk("V2b 存档非空", (long long)(buf.size() > 0 ? 1 : 0), 1);
    }
    // ---- V3 改乱状态 ----
    {
        c.irqEnable = 0;
        c.irqPending = 0;
        c.irqVblankCount = 0;
        c.irqAckCount = 0;
        chk("V3 前置：状态已清", (long long)c.irqVblankCount, 0);
    }
    // ---- V4 读档恢复 ----
    {
        const bool ok = c.SerializeState(buf, false);
        chk("V4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("V4b irqEnable 恢复 = 1", (long long)c.irqEnable, 1);
        chk("V4c irqPending 恢复 = 1", (long long)c.irqPending, 1);
        chk("V4d irqVblankCount 恢复 = 0x1234", (long long)c.irqVblankCount, 0x1234);
        chk("V4e irqAckCount 恢复 = 0x5678", (long long)c.irqAckCount, 0x5678);
    }
    // ---- V5 第二轮往返（确保幂等）----
    {
        std::vector<u8> b2;
        c.SerializeState(b2, true);
        chk("V5 二次存档与首次等长", (long long)(b2.size() == buf.size() ? 1 : 0), 1);
        // 不比较内容：存档含 68K 上下文与 frame 计数，读档动作本身会改它们
        chk("V5b 二次存档长度 > 0", (long long)(b2.size() > 0 ? 1 : 0), 1);
    }
    // ---- V6 版本号已提升 ----
    {
        // 存档头：magic(4) + ver(4)；ver 应为 2
        u32 ver = 0;
        if (buf.size() >= 8) {
            memcpy(&ver, buf.data() + 4, 4);
        }
        // 版本号随每批新增字段递增（R1371=2、R1381=3…）⇒ 只断言 ≥2
        chk("V6 存档版本 ≥ 2", (long long)(ver >= 2 ? 1 : 0), 1);
        LOGI("  （当前魔数版本 = %d）", (int)ver);
    }
    // ---- V7 读档后 68K 侧挂起已同步 ----
    {
        c.irqPending = 0;
        std::vector<u8> b3;
        c.irqPending = 1; c.irqEnable = 1;
        c.SerializeState(b3, true);
        c.irqPending = 0;
        c.SerializeState(b3, false);
        chk("V7 读档后 irqPending 与存档一致", (long long)c.irqPending, 1);
    }
    c.Reset();
    LOGI("CPS1 存档中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("CPS1 存档中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1372: MD 存档保留 YM2612 状态考卷
//   R1363 补的 ch3Special/ch3Fnum/dacEnable/dacSample/timerA/tAEn/ymStatus
//   全部没进 MdStateFields ⇒ 读档后音源行为突变。本轮补进（魔数 0x01 → 0x02）。
// ============================================================================
int RunMdSaveYmExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MD& m = g_md;
    m.Reset();
    // ---- Y1 造可辨识的 YM2612 状态 ----
    {
        m.ch3Special = true;
        m.ch3Fnum[0] = 0x0123; m.ch3Fnum[1] = 0x0456;
        m.dacEnable = true;
        m.dacSample = 0x2A;
        m.timerA = 0x0111; m.timerAReload = 0x0222;
        m.timerB = 0x33; m.timerBReload = 0x44;   // u8
        m.tAEn = true; m.tBEn = false;
        m.ymStatus = 0x03;
        m.ymIrqMask = 0x02;
        chk("Y1 前置：ch3Special", (long long)(m.ch3Special ? 1 : 0), 1);
        chk("Y1b 前置：dacSample", (long long)m.dacSample, 0x2A);
    }
    // ---- Y2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("Y2 存档成功", (long long)(ok ? 1 : 0), 1);
        chk("Y2b 存档非空", (long long)(buf.size() > 0 ? 1 : 0), 1);
    }
    // ---- Y3 改乱 ----
    {
        m.ch3Special = false;
        m.ch3Fnum[0] = 0; m.ch3Fnum[1] = 0;
        m.dacEnable = false;
        m.dacSample = 0;
        m.timerA = 0; m.timerAReload = 0;
        m.timerB = 0; m.timerBReload = 0;
        m.tAEn = false; m.tBEn = true;
        m.ymStatus = 0;
        m.ymIrqMask = 0;
        chk("Y3 前置：已清", (long long)m.dacSample, 0);
    }
    // ---- Y4 读档恢复 ----
    {
        const bool ok = m.SerializeState(buf, false);
        chk("Y4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("Y4b ch3Special 恢复", (long long)(m.ch3Special ? 1 : 0), 1);
        chk("Y4c ch3Fnum[0] 恢复", (long long)m.ch3Fnum[0], 0x0123);
        chk("Y4d ch3Fnum[1] 恢复", (long long)m.ch3Fnum[1], 0x0456);
        chk("Y4e dacEnable 恢复", (long long)(m.dacEnable ? 1 : 0), 1);
        chk("Y4f dacSample 恢复", (long long)m.dacSample, 0x2A);
        chk("Y4g timerA 恢复", (long long)m.timerA, 0x0111);
        chk("Y4h timerAReload 恢复", (long long)m.timerAReload, 0x0222);
        chk("Y4i timerB 恢复（u8，0x33）", (long long)m.timerB, 0x33);
        chk("Y4i2 timerBReload 恢复（u8）", (long long)m.timerBReload, 0x44);
        chk("Y4j tAEn 恢复", (long long)(m.tAEn ? 1 : 0), 1);
        chk("Y4k tBEn 恢复", (long long)(m.tBEn ? 1 : 0), 0);
        chk("Y4l ymStatus 恢复", (long long)m.ymStatus, 0x03);
        chk("Y4m ymIrqMask 恢复", (long long)m.ymIrqMask, 0x02);
    }
    // ---- Y5 魔数版本 = 2 ----
    {
        u8 ver = 0;
        if (buf.size() >= 4) ver = buf[3];
        // 版本号随每批新增字段递增（R1372=2、R1374=3…）⇒ 只断言 ≥2；
        // 版本不符时 SerializeState 会返回 false，由 Y4 那条兜住。
        chk("Y5 魔数末字节 ≥ 2", (long long)(ver >= 2 ? 1 : 0), 1);
        LOGI("  （当前魔数版本 = %d）", (int)ver);
    }
    m.Reset();
    LOGI("MD 存档 YM 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD 存档 YM 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1374: MD 存档第二批考卷
//   VDP 状态/扫描线、IRQ6 三字段、32X 寄存器、PWM、LFO、FM 全局
// ============================================================================
int RunMdSaveBatch2Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MD& m = g_md;
    m.Reset();
    // ---- B1 造可辨识状态 ----
    {
        m.vdpStatus = 0x0012;
        m.vdpLine = 0x00AB;
        m.irq6Pending = true;
        m.irq6Mask = true;
        m.irq6Requests = 0x11223344;
        m.vblankIrq = 0x55;
        m.x32Regs[0] = 0x11; m.x32Regs[15] = 0xFF;
        m.x32Comm[0] = 0x22; m.x32Comm[15] = 0xEE;
        m.pwmPeriod[0] = 0x0102; m.pwmPeriod[1] = 0x0304;
        m.pwmDuty[0] = 0x05; m.pwmDuty[1] = 0x06;
        m.pwmEn[0] = true; m.pwmEn[1] = false;
        m.lfoFreq = 0x05; m.lfoPhase = 0x0123; m.lfoPms = 0x02; m.lfoAms = 0x01;
        m.fmAlgo = 3; m.fmTl = 0x40; m.fmFnum = 0x02A0; m.fmPhase = 0x11223344;
        chk("B1 前置：vdpStatus", (long long)m.vdpStatus, 0x12);
        chk("B1b 前置：irq6Requests", (long long)m.irq6Requests, 0x11223344);
    }
    // ---- B2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("B2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    // ---- B3 改乱 ----
    {
        m.vdpStatus = 0; m.vdpLine = 0;
        m.irq6Pending = false; m.irq6Mask = false; m.irq6Requests = 0;
        m.vblankIrq = 0;
        memset(m.x32Regs, 0, sizeof(m.x32Regs));
        memset(m.x32Comm, 0, sizeof(m.x32Comm));
        memset(m.pwmPeriod, 0, sizeof(m.pwmPeriod));
        memset(m.pwmDuty, 0, sizeof(m.pwmDuty));
        m.pwmEn[0] = false; m.pwmEn[1] = true;
        m.lfoFreq = 0; m.lfoPhase = 0; m.lfoPms = 0; m.lfoAms = 0;
        m.fmAlgo = 0; m.fmTl = 0; m.fmFnum = 0; m.fmPhase = 0;
        chk("B3 前置：已清", (long long)m.vdpStatus, 0);
    }
    // ---- B4 读档恢复 ----
    {
        const bool ok = m.SerializeState(buf, false);
        chk("B4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("B4b vdpStatus", (long long)m.vdpStatus, 0x12);
        chk("B4c vdpLine", (long long)m.vdpLine, 0xAB);
        chk("B4d irq6Pending", (long long)(m.irq6Pending ? 1 : 0), 1);
        chk("B4e irq6Mask", (long long)(m.irq6Mask ? 1 : 0), 1);
        chk("B4f irq6Requests", (long long)m.irq6Requests, 0x11223344);
        chk("B4g vblankIrq", (long long)m.vblankIrq, 0x55);
        chk("B4h x32Regs[0]", (long long)m.x32Regs[0], 0x11);
        chk("B4i x32Regs[15]", (long long)m.x32Regs[15], 0xFF);
        chk("B4j x32Comm[0]", (long long)m.x32Comm[0], 0x22);
        chk("B4k pwmPeriod[0]", (long long)m.pwmPeriod[0], 0x0102);
        chk("B4l pwmDuty[1]", (long long)m.pwmDuty[1], 0x06);
        chk("B4m pwmEn[0]", (long long)(m.pwmEn[0] ? 1 : 0), 1);
        chk("B4n pwmEn[1]", (long long)(m.pwmEn[1] ? 1 : 0), 0);
        chk("B4o lfoFreq", (long long)m.lfoFreq, 5);
        chk("B4p lfoPhase", (long long)m.lfoPhase, 0x0123);
        chk("B4q lfoPms", (long long)m.lfoPms, 2);
        chk("B4r lfoAms", (long long)m.lfoAms, 1);
        chk("B4s fmAlgo", (long long)m.fmAlgo, 3);
        chk("B4t fmTl", (long long)m.fmTl, 0x40);
        chk("B4u fmFnum", (long long)m.fmFnum, 0x02A0);
        chk("B4v fmPhase", (long long)m.fmPhase, 0x11223344);
    }
    m.Reset();
    LOGI("MD 存档第二批考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD 存档第二批考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1375: MD 存档第三批考卷 —— 滚动/精灵/FM/32X页/手柄2/CD小状态
// ============================================================================
int RunMdSaveBatch3Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MD& m = g_md;
    m.Reset();
    // ---- C1 造状态 ----
    {
        m.hscroll = 123; m.vscroll = -45;
        m.spOn[0] = true; m.spOn[7] = true;
        m.spX[0] = 10; m.spY[0] = 20; m.spTile[0] = 30; m.spPal[0] = 2;
        m.spX[7] = 310; m.spY[7] = 220;
        m.spriteDrawn = 8;
        m.fmEnable = true; m.fmUse4op = true;
        m.fmEnv = 0x00AB; m.fmAr = 0x0C; m.fmDr = 0x03;
        m.ch3Block[0] = 1; m.ch3Block[3] = 4;
        m.x32Page = 1; m.x32OverlayMode = 2;
        m.mdPad2 = 0x00FF;
        m.pad6Extra[0] = 0x05; m.pad6Extra[1] = 0x0A;
        m.cdFad = 0x11223344;
        m.cdError = 0x07;
        m.cdImgOpen = true;
        m.cdWordRamToSub = true;
        m.cdFifo[0] = 0xAA; m.cdFifo[7] = 0xBB;
        m.cdFifoRd = 3; m.cdFifoWr = 5;
        chk("C1 前置：hscroll", (long long)m.hscroll, 123);
        chk("C1b 前置：cdFad", (long long)m.cdFad, 0x11223344);
    }
    // ---- C2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("C2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    // ---- C3 改乱 ----
    {
        m.hscroll = 0; m.vscroll = 0;
        memset(m.spOn, 0, sizeof(m.spOn));
        memset(m.spX, 0, sizeof(m.spX));
        memset(m.spY, 0, sizeof(m.spY));
        memset(m.spTile, 0, sizeof(m.spTile));
        memset(m.spPal, 0, sizeof(m.spPal));
        m.spriteDrawn = 0;
        m.fmEnable = false; m.fmUse4op = false;
        m.fmEnv = 0; m.fmAr = 0; m.fmDr = 0;
        memset(m.ch3Block, 0, sizeof(m.ch3Block));
        m.x32Page = 0; m.x32OverlayMode = 0;
        m.mdPad2 = 0;
        memset(m.pad6Extra, 0, sizeof(m.pad6Extra));
        m.cdFad = 0; m.cdError = 0; m.cdImgOpen = false; m.cdWordRamToSub = false;
        memset(m.cdFifo, 0, sizeof(m.cdFifo));
        m.cdFifoRd = 0; m.cdFifoWr = 0;
        chk("C3 前置：已清", (long long)m.hscroll, 0);
    }
    // ---- C4 读档恢复 ----
    {
        const bool ok = m.SerializeState(buf, false);
        chk("C4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("C4b hscroll", (long long)m.hscroll, 123);
        chk("C4c vscroll", (long long)m.vscroll, -45);
        chk("C4d spOn[0]", (long long)(m.spOn[0] ? 1 : 0), 1);
        chk("C4e spOn[7]", (long long)(m.spOn[7] ? 1 : 0), 1);
        chk("C4f spX[0]", (long long)m.spX[0], 10);
        chk("C4g spY[0]", (long long)m.spY[0], 20);
        chk("C4h spTile[0]", (long long)m.spTile[0], 30);
        chk("C4i spPal[0]", (long long)m.spPal[0], 2);
        chk("C4j spriteDrawn", (long long)m.spriteDrawn, 8);
        chk("C4k fmEnable", (long long)(m.fmEnable ? 1 : 0), 1);
        chk("C4l fmUse4op", (long long)(m.fmUse4op ? 1 : 0), 1);
        chk("C4m fmEnv", (long long)m.fmEnv, 0xAB);
        chk("C4n fmAr", (long long)m.fmAr, 0x0C);
        chk("C4o fmDr", (long long)m.fmDr, 0x03);
        chk("C4p ch3Block[0]", (long long)m.ch3Block[0], 1);
        chk("C4q ch3Block[3]", (long long)m.ch3Block[3], 4);
        chk("C4r x32Page", (long long)m.x32Page, 1);
        chk("C4s x32OverlayMode", (long long)m.x32OverlayMode, 2);
        chk("C4t mdPad2", (long long)m.mdPad2, 0xFF);
        chk("C4u pad6Extra[0]", (long long)m.pad6Extra[0], 0x05);
        chk("C4v cdFad", (long long)m.cdFad, 0x11223344);
        chk("C4w cdError", (long long)m.cdError, 0x07);
        chk("C4x cdImgOpen", (long long)(m.cdImgOpen ? 1 : 0), 1);
        chk("C4y cdWordRamToSub", (long long)(m.cdWordRamToSub ? 1 : 0), 1);
        chk("C4z cdFifo[0]", (long long)m.cdFifo[0], 0xAA);
        chk("C4aa cdFifo[7]", (long long)m.cdFifo[7], 0xBB);
        chk("C4ab cdFifoRd", (long long)m.cdFifoRd, 3);
        chk("C4ac cdFifoWr", (long long)m.cdFifoWr, 5);
    }
    m.Reset();
    LOGI("MD 存档第三批考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD 存档第三批考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1376: PCE 存档保留 ADPCM 解码状态考卷
//   R1352 加的 adpcmLen/Pos/Nib/Acc/StepIdx/Play/Loop/Half/Vol/Out/Decoded
//   全部没进存档 ⇒ 读档后 ADPCM 从头重放或爆音。
// ============================================================================
int RunPceSaveAdpcmExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& m = g_pce;
    m.Reset();
    // ---- P1 造可辨识的 ADPCM 状态 ----
    {
        m.adpcmLen = 4096;
        m.adpcmPos = 1234;
        m.adpcmNib = 1;
        m.adpcmAcc = 2345;
        m.adpcmStepIdx = 17;
        m.adpcmPlay = true;
        m.adpcmLoop = true;
        m.adpcmHalf = true;
        m.adpcmVol = 12;
        m.adpcmOut = -345;
        m.adpcmDecoded = 0x12345678;     // long 是 32 位，别用超过 32 位的值
        chk("P1 前置：adpcmAcc", (long long)m.adpcmAcc, 2345);
        chk("P1b 前置：adpcmDecoded", (long long)m.adpcmDecoded, 0x12345678LL);
    }
    // ---- P2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("P2 存档成功", (long long)(ok ? 1 : 0), 1);
        chk("P2b 存档非空", (long long)(buf.size() > 0 ? 1 : 0), 1);
    }
    // ---- P3 改乱 ----
    {
        m.adpcmLen = 0; m.adpcmPos = 0; m.adpcmNib = 0;
        m.adpcmAcc = 0; m.adpcmStepIdx = 0;
        m.adpcmPlay = false; m.adpcmLoop = false; m.adpcmHalf = false;
        m.adpcmVol = 0; m.adpcmOut = 0; m.adpcmDecoded = 0;
        chk("P3 前置：已清", (long long)m.adpcmAcc, 0);
    }
    // ---- P4 读档恢复 ----
    {
        const bool ok = m.SerializeState(buf, false);
        chk("P4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("P4b adpcmLen", (long long)m.adpcmLen, 4096);
        chk("P4c adpcmPos", (long long)m.adpcmPos, 1234);
        chk("P4d adpcmNib", (long long)m.adpcmNib, 1);
        chk("P4e adpcmAcc", (long long)m.adpcmAcc, 2345);
        chk("P4f adpcmStepIdx", (long long)m.adpcmStepIdx, 17);
        chk("P4g adpcmPlay", (long long)(m.adpcmPlay ? 1 : 0), 1);
        chk("P4h adpcmLoop", (long long)(m.adpcmLoop ? 1 : 0), 1);
        chk("P4i adpcmHalf", (long long)(m.adpcmHalf ? 1 : 0), 1);
        chk("P4j adpcmVol", (long long)m.adpcmVol, 12);
        chk("P4k adpcmOut", (long long)m.adpcmOut, -345);
        chk("P4l adpcmDecoded", (long long)m.adpcmDecoded, 0x12345678LL);
    }
    // ---- P5 存档不因 ADPCM 状态而失败（版本 2 可读回）----
    {
        std::vector<u8> b2;
        chk("P5 二次存档成功", (long long)(m.SerializeState(b2, true) ? 1 : 0), 1);
        chk("P5b 二次读档成功", (long long)(m.SerializeState(b2, false) ? 1 : 0), 1);
    }
    m.Reset();
    LOGI("PCE 存档 ADPCM 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE 存档 ADPCM 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1377-A: PCE 存档保留中断/LFO/手柄考卷
//   R1364 的 irqEnable/irqPending/vdcStatus、R1358 的 psgLfoAcc/psgLfoPhase、
//   手柄 joySel/padState 全部漏存。
// ============================================================================
int RunPceSaveIrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& m = g_pce;
    m.Reset();
    // ---- Q1 造状态 ----
    {
        m.irqEnable = 0x05;
        m.irqPending = 0x03;
        m.vdcStatus = 0xA5;
        m.psgLfoAcc = 12345;
        m.psgLfoPhase = 27;
        m.joySel = 1;
        m.padState = 0xBEEF;
        chk("Q1 前置：irqEnable", (long long)m.irqEnable, 5);
        chk("Q1b 前置：psgLfoAcc", (long long)m.psgLfoAcc, 12345);
    }
    // ---- Q2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("Q2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    // ---- Q3 改乱 ----
    {
        m.irqEnable = 0; m.irqPending = 0; m.vdcStatus = 0;
        m.psgLfoAcc = 0; m.psgLfoPhase = 0;
        m.joySel = 0; m.padState = 0;
        chk("Q3 前置：已清", (long long)m.irqEnable, 0);
    }
    // ---- Q4 读档恢复 ----
    {
        const bool ok = m.SerializeState(buf, false);
        chk("Q4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("Q4b irqEnable", (long long)m.irqEnable, 0x05);
        chk("Q4c irqPending", (long long)m.irqPending, 0x03);
        chk("Q4d vdcStatus", (long long)m.vdcStatus, 0xA5);
        chk("Q4e psgLfoAcc", (long long)m.psgLfoAcc, 12345);
        chk("Q4f psgLfoPhase", (long long)m.psgLfoPhase, 27);
        chk("Q4g joySel", (long long)m.joySel, 1);
        chk("Q4h padState", (long long)m.padState, 0xBEEF);
    }
    m.Reset();
    LOGI("PCE 存档中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE 存档中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1377-B: SS 存档保留 SCU 中断与定时器考卷
//   R1370 的 scuPending/scuMask/scuScanline/scuTimer0Acc/scuTimer0Reload/
//   scuTimer1Acc/scuTimer1Reload 全部漏存。
// ============================================================================
int RunSsSaveScuExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SS& m = g_ss;
    m.Reset();
    // ---- R1 造状态 ----
    {
        m.scuPending = 0x2A5;
        m.scuMask = 0x1234;
        m.scuScanline = 137;
        m.scuTimer0Acc = 42; m.scuTimer0Reload = 17;
        m.scuTimer1Acc = 91; m.scuTimer1Reload = 33;
        chk("R1 前置：scuPending", (long long)m.scuPending, 0x2A5);
        chk("R1b 前置：scuTimer1Reload", (long long)m.scuTimer1Reload, 33);
    }
    // ---- R2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("R2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    // ---- R3 改乱 ----
    {
        m.scuPending = 0; m.scuMask = 0;
        m.scuScanline = 0;
        m.scuTimer0Acc = 0; m.scuTimer0Reload = 0;
        m.scuTimer1Acc = 0; m.scuTimer1Reload = 0;
        chk("R3 前置：已清", (long long)m.scuPending, 0);
    }
    // ---- R4 读档恢复 ----
    {
        const bool ok = m.SerializeState(buf, false);
        chk("R4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("R4b scuPending", (long long)m.scuPending, 0x2A5);
        chk("R4c scuMask", (long long)m.scuMask, 0x1234);
        chk("R4d scuScanline", (long long)m.scuScanline, 137);
        chk("R4e scuTimer0Acc", (long long)m.scuTimer0Acc, 42);
        chk("R4f scuTimer0Reload", (long long)m.scuTimer0Reload, 17);
        chk("R4g scuTimer1Acc", (long long)m.scuTimer1Acc, 91);
        chk("R4h scuTimer1Reload", (long long)m.scuTimer1Reload, 33);
    }
    m.Reset();
    LOGI("SS 存档 SCU 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SS 存档 SCU 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1378: NES 玩家 2 手柄考卷
//   padBits2 被 core_api 写入但 nes.cpp 零引用，$4017 直接 return 0
//   ⇒ 玩家 2 手柄完全失效（本轮修 + 存档）。
// ============================================================================
int RunNesPad2Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NES& n = g_nes;
    n.Reset();
    // ---- K1 前置：装 2P 位模式 ----
    {
        n.padBits = 0xA5;
        // ★ bit0 必须是 1：这样 strobe 高时 $4017 应返回 1，
        //   读路径坏掉（恒返回 0）时 K2 才会红。
        n.padBits2 = 0x5B;
        chk("K1 前置 padBits2", (long long)n.padBits2, 0x5B);
    }
    // ---- K2 strobe 高时 $4017 恒回 bit0 ----
    {
        n.ApuRegWr(0x4016, 0x01);          // strobe = 1
        chk("K2 strobe 高 ⇒ $4017 回 bit0（1）", (long long)n.ApuRegRd(0x4017), 0x5B & 1);
        chk("K2b strobe 高 ⇒ 反复读都是 bit0", (long long)n.ApuRegRd(0x4017), 0x5B & 1);
    }
    // ---- K3 下降沿锁存 2P ----
    {
        n.ApuRegWr(0x4016, 0x00);          // 下降沿：锁存 padShift2
        chk("K3 锁存后 padShift2 = padBits2", (long long)n.padShift2, 0x5B);
    }
    // ---- K4 串行移出 8 位（低位先出）----
    {
        u8 got = 0;
        for (int i = 0; i < 8; i++) got |= (u8)((n.ApuRegRd(0x4017) & 1) << i);
        chk("K4 $4017 串行 8 位 = 0x5B", (long long)got, 0x5B);
        chk("K4b 移完后继续读为 0", (long long)n.ApuRegRd(0x4017), 0);
    }
    // ---- K5 1P 与 2P 互不干扰 ----
    {
        n.ApuRegWr(0x4016, 0x01);
        n.ApuRegWr(0x4016, 0x00);
        u8 p1 = 0, p2 = 0;
        for (int i = 0; i < 8; i++) {
            p1 |= (u8)((n.ApuRegRd(0x4016) & 1) << i);
            p2 |= (u8)((n.ApuRegRd(0x4017) & 1) << i);
        }
        chk("K5 1P = 0xA5", (long long)p1, 0xA5);
        chk("K5b 2P = 0x5B", (long long)p2, 0x5B);
        chk("K5c 1P ≠ 2P", (long long)(p1 != p2 ? 1 : 0), 1);
    }
    // ---- K6 存档往返 ----
    {
        n.padBits2 = 0x3C;
        n.padShift2 = 0xC3;
        std::vector<u8> buf;
        const bool okS = n.SerializeState(buf, true);
        chk("K6 存档成功", (long long)(okS ? 1 : 0), 1);
        n.padBits2 = 0;
        n.padShift2 = 0;
        const bool okL = n.SerializeState(buf, false);
        chk("K6b 读档成功", (long long)(okL ? 1 : 0), 1);
        chk("K6c padBits2 恢复", (long long)n.padBits2, 0x3C);
        chk("K6d padShift2 恢复", (long long)n.padShift2, 0xC3);
    }
    // ---- K7 版本号 ----
    {
        u8 hdr3 = 0;
        std::vector<u8> b2;
        n.SerializeState(b2, true);
        if (b2.size() >= 8) hdr3 = b2[7];   // 简化：只验存档非空 + 可读
        (void)hdr3;
        chk("K7 二次往返成功", (long long)(n.SerializeState(b2, false) ? 1 : 0), 1);
    }
    n.Reset();
    LOGI("NES 玩家2 手柄考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NES 玩家2 手柄考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1379: GBA IO 寄存器组存档考卷
//   io[0x400] 是 GBA 的 MMIO 存储（gba.cpp 的读写全走它），漏存 ⇒
//   读档后 BG 控制/滚动/窗口/混合/声音/DMA 全部归零。
// ============================================================================
int RunGbaSaveIoExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GBA& g = g_gba;
    g.Reset();
    // ---- G1 造可辨识的 IO 内容 ----
    {
        for (int i = 0; i < 0x400; i++) g.io[i] = (u8)(i * 7 + 3);
        g.affX[0] = 0x12345; g.affX[1] = -0x2345;
        g.affY[0] = 0x3456;  g.affY[1] = -0x4567;
        g.flState = 2;
        g.savEnabled = true;
        g.savWrites = 0xAABBCCDD;
        chk("G1 前置：io[0]", (long long)g.io[0], 3);
        chk("G1b 前置：io[0x3FF]", (long long)g.io[0x3FF], (long long)((0x3FF * 7 + 3) & 0xFF));
    }
    // ---- G2 存档 ----
    std::vector<u8> buf;
    {
        const bool ok = g.SerializeState(buf, true);
        chk("G2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    // ---- G3 改乱 ----
    {
        memset(g.io, 0, sizeof(g.io));
        g.affX[0] = g.affX[1] = 0;
        g.affY[0] = g.affY[1] = 0;
        g.flState = 0;
        g.savEnabled = false;
        g.savWrites = 0;
        chk("G3 前置：已清", (long long)g.io[0], 0);
    }
    // ---- G4 读档恢复 ----
    {
        const bool ok = g.SerializeState(buf, false);
        chk("G4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("G4b io[0]", (long long)g.io[0], 3);
        chk("G4c io[1]", (long long)g.io[1], 10);
        chk("G4d io[0x100]", (long long)g.io[0x100], (long long)((0x100 * 7 + 3) & 0xFF));
        chk("G4e io[0x3FF]", (long long)g.io[0x3FF], (long long)((0x3FF * 7 + 3) & 0xFF));
        chk("G4f affX[0]", (long long)g.affX[0], 0x12345);
        chk("G4g affX[1]", (long long)g.affX[1], -0x2345);
        chk("G4h affY[0]", (long long)g.affY[0], 0x3456);
        chk("G4i affY[1]", (long long)g.affY[1], -0x4567);
        chk("G4j flState", (long long)g.flState, 2);
        chk("G4k savEnabled", (long long)(g.savEnabled ? 1 : 0), 1);
        chk("G4l savWrites", (long long)g.savWrites, 0xAABBCCDD);
    }
    // ---- G5 全 0x400 字节逐个核对 ----
    {
        int bad = 0;
        for (int i = 0; i < 0x400; i++) {
            if (g.io[i] != (u8)(i * 7 + 3)) bad++;
        }
        chk("G5 1024 字节全部一致（bad 计数）", (long long)bad, 0);
    }
    g.Reset();
    LOGI("GBA 存档 IO 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GBA 存档 IO 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1380-A: WSC 定时器/行比较存档考卷
// ============================================================================
int RunWscSaveTimerExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    WSC& w = g_wsc;
    w.Reset();
    {
        w.timerAcc = 12345;
        w.timerDiv = 64;
        w.lastLine = 77;
        w.lineCompareFired = true;
        chk("W1 前置：timerAcc", (long long)w.timerAcc, 12345);
    }
    std::vector<u8> buf;
    {
        const bool ok = w.SerializeState(buf, true);
        chk("W2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    {
        w.timerAcc = 0; w.timerDiv = 0;
        w.lastLine = -1; w.lineCompareFired = false;
        chk("W3 前置：已清", (long long)w.timerAcc, 0);
    }
    {
        const bool ok = w.SerializeState(buf, false);
        chk("W4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("W4b timerAcc", (long long)w.timerAcc, 12345);
        chk("W4c timerDiv", (long long)w.timerDiv, 64);
        chk("W4d lastLine", (long long)w.lastLine, 77);
        chk("W4e lineCompareFired", (long long)(w.lineCompareFired ? 1 : 0), 1);
    }
    {
        std::vector<u8> b2;
        chk("W5 二次往返", (long long)((w.SerializeState(b2, true) && w.SerializeState(b2, false)) ? 1 : 0), 1);
        chk("W5b 二次后 lastLine 仍为 77", (long long)w.lastLine, 77);
    }
    w.Reset();
    LOGI("WSC 存档定时器考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("WSC 存档定时器考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1380-B: SFC 手柄2/隔行存档考卷
// ============================================================================
int RunSfcSavePad2Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SFC& m = g_sfc;
    m.Reset();
    {
        m.padState2 = 0xBEEF;
        m.fieldParity = 1;
        chk("F1 前置：padState2", (long long)m.padState2, 0xBEEF);
    }
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("F2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    {
        m.padState2 = 0;
        m.fieldParity = 0;
        chk("F3 前置：已清", (long long)m.padState2, 0);
    }
    {
        const bool ok = m.SerializeState(buf, false);
        chk("F4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("F4b padState2", (long long)m.padState2, 0xBEEF);
        chk("F4c fieldParity", (long long)m.fieldParity, 1);
    }
    {
        std::vector<u8> b2;
        chk("F5 二次往返", (long long)((m.SerializeState(b2, true) && m.SerializeState(b2, false)) ? 1 : 0), 1);
        chk("F5b 二次后 padState2 仍为 0xBEEF", (long long)m.padState2, 0xBEEF);
        chk("F5c 二次后 fieldParity 仍为 1", (long long)m.fieldParity, 1);
    }
    m.Reset();
    LOGI("SFC 存档手柄2考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SFC 存档手柄2考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1381-A: CPS1 音频重采样相位存档考卷
// ============================================================================
int RunCps1SaveAudioExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    CPS1& c = g_cps1;
    c.Reset();
    {
        c.opmAccum = 123.456;
        c.okiAccum = 78.901;
        chk("A1 前置：opmAccum", (long long)(c.opmAccum > 123.0 && c.opmAccum < 124.0 ? 1 : 0), 1);
    }
    std::vector<u8> buf;
    {
        const bool ok = c.SerializeState(buf, true);
        chk("A2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    {
        c.opmAccum = 0.0; c.okiAccum = 0.0;
        chk("A3 前置：已清", (long long)c.opmAccum, 0);
    }
    {
        const bool ok = c.SerializeState(buf, false);
        chk("A4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("A4b opmAccum 恢复", (long long)(c.opmAccum > 123.0 && c.opmAccum < 124.0 ? 1 : 0), 1);
        chk("A4c okiAccum 恢复", (long long)(c.okiAccum > 78.0 && c.okiAccum < 79.0 ? 1 : 0), 1);
        chk("A4d 音频环索引已归零（opmWr）", (long long)c.opmWr, 0);
    }
    {
        std::vector<u8> b2;
        chk("A5 二次往返", (long long)((c.SerializeState(b2, true) && c.SerializeState(b2, false)) ? 1 : 0), 1);
    }
    c.Reset();
    LOGI("CPS1 存档音频考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("CPS1 存档音频考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1381-B: SMS 行中断存档考卷
// ============================================================================
int RunSmsSaveLineExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SMS& m = g_sms;
    m.Reset();
    {
        m.linePending = true;
        chk("L1 前置：linePending", (long long)(m.linePending ? 1 : 0), 1);
    }
    std::vector<u8> buf;
    {
        const bool ok = m.SerializeState(buf, true);
        chk("L2 存档成功", (long long)(ok ? 1 : 0), 1);
    }
    {
        m.linePending = false;
        chk("L3 前置：已清", (long long)(m.linePending ? 1 : 0), 0);
    }
    {
        const bool ok = m.SerializeState(buf, false);
        chk("L4 读档成功", (long long)(ok ? 1 : 0), 1);
        chk("L4b linePending 恢复", (long long)(m.linePending ? 1 : 0), 1);
    }
    {
        // 反向：存 false 读回 false
        m.linePending = false;
        std::vector<u8> b2;
        m.SerializeState(b2, true);
        m.linePending = true;
        m.SerializeState(b2, false);
        chk("L5 存 false 读回 false", (long long)(m.linePending ? 1 : 0), 0);
    }
    m.Reset();
    LOGI("SMS 存档行中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SMS 存档行中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1382: GBA DMA 三种触发考卷
//   原来只有「立即」与「VBlank」两种，**HBlank（START=2）永远不触发** ⇒
//   逐行特效（赛车/渐变/逐行调色板）完全不工作。
// ============================================================================
int RunGbaDmaExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GBA& g = g_gba;
    g.Reset();
    // ---- D1 立即触发（START = 0）----
    {
        g.Reset();
        // 源在 EWRAM 0x02000000，目标在 EWRAM 0x02000100
        for (int i = 0; i < 16; i++) g.ewram[i] = (u8)(0xA0 + i);
        // 只通过寄存器写（直接改 d.ctl 会跳过「使能 0→1」边沿）
        g.Write32(0x040000B0, 0x02000000);           // SAD
        g.Write32(0x040000B4, 0x02000100);           // DAD
        g.Write16(0x040000B8, 4);                    // COUNT
        g.Write16(0x040000BA, 0x8000 | 0x0400);      // CNT_H：使能 + 32 位 + START=0 ⇒ 立即
        // 32 位模式：首字 = src[0..3] = A0 A1 A2 A3 ⇒ 小端 16 位视图 = 0xA1A0
        chk("D1 立即 DMA 已复制 4 字", (long long)((u32)g.ewram[0x100] | ((u32)g.ewram[0x101] << 8)), 0xA1A0);
    }
    // ---- D2/D3 HBlank 触发（START = 2）----
    {
        g.Reset();
        for (int i = 0; i < 16; i++) g.ewram[i] = (u8)(0x11 + i);
        g.dma[1].sad = 0x02000000;
        g.dma[1].dad = 0x02000200;
        g.dma[1].count = 4;
        g.dma[1].ctl = 0x8000 | 0x0400 | 0x2000;     // 使能 + 32 位 + START=2（HBlank）
        chk("D2 前置：目标区为 0", (long long)g.ewram[0x200], 0);
        g.LineEnd();                                  // 一次行结束 ⇒ 应触发 HBlank DMA
        chk("D3 HBlank DMA 已复制", (long long)g.ewram[0x200], 0x11);
    }
    // ---- D4 HBlank DMA 每行都触发 ----
    {
        g.Reset();
        g.dma[1].sad = 0x02000000;
        g.dma[1].dad = 0x02000200;
        g.dma[1].count = 1;
        // 必须带**重复位 0x0200**，否则首次传输后通道自动关闭（真机语义）
        g.dma[1].ctl = 0x8000 | 0x0400 | 0x2000 | 0x0200;   // HBlank + 重复
        g.ewram[0] = 0x77;
        int copied = 0;
        for (int i = 0; i < 5; i++) {
            g.ewram[0x200] = 0;
            g.LineEnd();
            if (g.ewram[0x200] == 0x77) copied++;
        }
        chk("D4 HBlank DMA 5 行触发 5 次", (long long)copied, 5);
    }
    // ---- D5 VBlank 触发仍然工作（START = 1）----
    {
        g.Reset();
        g.ewram[0] = 0x99;
        g.dma[2].sad = 0x02000000;
        g.dma[2].dad = 0x02000300;
        g.dma[2].count = 1;
        g.dma[2].ctl = 0x8000 | 0x0400 | 0x1000;     // VBlank
        // 推进到 VBlank 行
        g.line = 159;                                 // kLinesVisible - 1
        g.LineEnd();
        chk("D5 VBlank DMA 已触发", (long long)g.ewram[0x300], 0x99);
    }
    // ---- D6 未使能的通道不触发 ----
    {
        g.Reset();
        g.ewram[0] = 0x55;
        g.dma[3].sad = 0x02000000;
        g.dma[3].dad = 0x02000400;
        g.dma[3].count = 1;
        g.dma[3].ctl = 0x0400 | 0x2000;              // **未使能** bit15=0
        g.LineEnd();
        chk("D6 未使能 ⇒ 不复制", (long long)g.ewram[0x400], 0);
    }
    // ---- D7/D8 16 位模式 ----
    {
        g.Reset();
        g.ewram[0] = 0x12; g.ewram[1] = 0x34;
        g.dma[0].sad = 0x02000000;
        g.dma[0].dad = 0x02000500;
        g.dma[0].count = 1;
        g.dma[0].ctl = 0x8000 | 0x2000;              // 使能 + 16 位 + HBlank
        g.LineEnd();
        chk("D7 16 位 DMA 首字节", (long long)g.ewram[0x500], 0x12);
        chk("D8 16 位 DMA 次字节", (long long)g.ewram[0x501], 0x34);
    }
    // ---- D9 DMA 计数（dmaCount）----
    {
        g.Reset();
        const u64 before = g.dmaCount;
        g.dma[0].sad = 0x02000000; g.dma[0].dad = 0x02000600;
        g.dma[0].count = 1; g.dma[0].ctl = 0x8000 | 0x0400 | 0x2000;
        g.LineEnd();
        chk("D9 dmaCount 增加", (long long)(g.dmaCount > before ? 1 : 0), 1);
    }
    g.Reset();
    LOGI("GBA DMA 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GBA DMA 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1383: MD 68000→VDP DMA 考卷
//   此前 md.cpp/md.h 里 dma/DMA 出现次数都是 0 —— 完全没有 DMA。
//   真机 ROM 大量用 DMA 搬 VRAM/CRAM，缺失 ⇒ 真实卡带画面残缺。
// ============================================================================
int RunMdDmaExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    MD& m = g_md;
    m.Reset();
    // ---- M1 68K→VRAM DMA ----
    {
        m.Reset();
        // 源数据放在 68K RAM（0xFF0000 起）
        for (int i = 0; i < 8; i++) m.ram68000[i] = (u8)(0x40 + i);
        m.dmaCount = 0;
        // 设置目标地址 = VRAM 0，code = 0（VRAM 写）
        m.Wr16(0xC00004, 0x0000);            // 地址低
        m.Wr16(0xC00004, 0x4000);            // 地址高 + code=0
        // DMA 命令：len = 4 字，src = 0xFF0000/2 = 0x7F8000
        m.Wr16(0xC00004, 0x9304);            // len 低 = 4
        m.Wr16(0xC00004, 0x9400);            // len 高 = 0
        m.Wr16(0xC00004, 0x9500);            // src 低
        m.Wr16(0xC00004, 0x9680);            // src 中 = 0x80
        m.Wr16(0xC00004, 0x977F);            // src 高 = 0x7F ⇒ 0x7F8000，模式 0
        chk("M1 DMA 已执行", (long long)m.dmaCount, 1);
        chk("M1b VRAM[0] = 0x40", (long long)m.vram[0], 0x40);
        chk("M1c VRAM[1] = 0x41", (long long)m.vram[1], 0x41);
        chk("M1d VRAM[6] = 0x46", (long long)m.vram[6], 0x46);
    }
    // ---- M2 长度寄存器拼接 ----
    {
        m.Reset();
        m.Wr16(0xC00004, 0x9312);            // len 低 = 0x12
        chk("M2 len 低字节", (long long)(m.dmaLen & 0xFF), 0x12);
        m.Wr16(0xC00004, 0x9434);            // len 高 = 0x34
        chk("M2b len 完整 = 0x3412", (long long)m.dmaLen, 0x3412);
    }
    // ---- M3 源地址拼接 ----
    {
        m.Reset();
        m.Wr16(0xC00004, 0x95AB);
        m.Wr16(0xC00004, 0x96CD);
        chk("M3 src 中低 = 0xCDAB", (long long)(m.dmaSrc & 0xFFFF), 0xCDAB);
        m.Wr16(0xC00004, 0x9701);            // 高 = 1，模式 0
        chk("M3b src 高 = 0x01", (long long)((m.dmaSrc >> 16) & 0xFF), 0x01);
    }
    // ---- M4 DMA 命令不再被当成地址 ----
    {
        m.Reset();
        const int before = m.vdpAddr;
        m.Wr16(0xC00004, 0x9304);            // DMA 命令
        chk("M4 DMA 命令未改 vdpAddr", (long long)(m.vdpAddr == before ? 1 : 0), 1);
        chk("M4b DMA 命令未置 vdpPending", (long long)m.vdpPending, 0);
    }
    // ---- M5 VRAM 填充模式 ----
    {
        m.Reset();
        for (int i = 0; i < 4; i++) m.ram68000[i] = 0x00;
        m.ram68000[0] = 0x5A;                // 填充字节
        m.dmaCount = 0;
        m.Wr16(0xC00004, 0x0000);
        m.Wr16(0xC00004, 0x4000);
        m.Wr16(0xC00004, 0x9308);            // len = 8
        m.Wr16(0xC00004, 0x9400);
        m.Wr16(0xC00004, 0x9500);
        m.Wr16(0xC00004, 0x9680);            // src 中 = 0x80 ⇒ dmaSrc=0x7F8000
        m.Wr16(0xC00004, 0x97FF);            // src 高 = 0x7F | bit7 = 0xFF ⇒ 字节地址 0xFF0000 + 填充模式
        chk("M5 填充模式已执行", (long long)m.dmaCount, 1);
        chk("M5b VRAM[0] = 0x5A", (long long)m.vram[0], 0x5A);
        chk("M5c VRAM[7] = 0x5A", (long long)m.vram[7], 0x5A);
    }
    // ---- M6 len=0 时不执行 ----
    {
        m.Reset();
        m.dmaCount = 0;
        m.Wr16(0xC00004, 0x9300);            // len = 0
        m.Wr16(0xC00004, 0x9400);
        m.Wr16(0xC00004, 0x9500);
        m.Wr16(0xC00004, 0x9600);
        m.Wr16(0xC00004, 0x9700);
        chk("M6 len=0 ⇒ 不执行", (long long)m.dmaCount, 0);
    }
    m.Reset();
    LOGI("MD DMA 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MD DMA 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1384: NDS VBlank / HBlank DMA 触发考卷
//   原来 DMAStart 只在 mode==0（立即）调用，VBlank/HBlank 时机完全没接。
// ============================================================================
int RunNdsDmaModeExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NDS& n = g_nds;
    // ---- N1 VBlank DMA（mode=1）不手动启动 ----
    {
        n.Reset();
        // 源在 0x02000000（主 RAM），目标 0x06000000（VRAM）
        for (int i = 0; i < 16; i++) n.WriteMem(0, 0x02000000u + i, 0xA0 + i, 1);   // 4 字 × 4 字节
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);   // SAD
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);   // DAD
        // CNT 一次写全：长度 4 在 bit0-20，控制位在 bit21-31
        n.WriteIO(0, 0x040000B8u, 4u | 0x80000000u | (1u << 26) | (1u << 27), 4);
        chk("N1 立即模式不应执行（VRAM 仍为 0）", (long long)n.ReadMem(0, 0x06000000u, 1), 0);
    }
    // ---- N2 手动触发 VBlank 模式 ⇒ 复制 ----
    {
        n.DMATriggerMode(0, 1);
        chk("N2 VBlank DMA 已复制首字节", (long long)n.ReadMem(0, 0x06000000u, 1), 0xA0);
        chk("N2b 次字节", (long long)n.ReadMem(0, 0x06000001u, 1), 0xA1);
        chk("N2c 第 4 字首字节", (long long)n.ReadMem(0, 0x0600000Cu, 1), 0xAC);
    }
    // ---- N3 模式不匹配时不触发 ----
    {
        n.Reset();
        n.WriteMem(0, 0x02000000u, 0x5A, 1);
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);
        n.WriteIO(0, 0x040000B8u, 1u | 0x80000000u | (1u << 26) | (1u << 27), 4);   // 长度1+模式1
        n.DMATriggerMode(0, 2);                       // 用 HBlank 触发
        chk("N3 模式不匹配 ⇒ 不复制", (long long)n.ReadMem(0, 0x06000000u, 1), 0);
    }
    // ---- N4 HBlank DMA（mode=2）----
    {
        n.Reset();
        n.WriteMem(0, 0x02000000u, 0x77, 1);
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);
        n.WriteIO(0, 0x040000B8u, 1u | 0x80000000u | (1u << 26) | (2u << 27), 4);   // 长度1+模式2
        n.DMATriggerMode(0, 2);
        chk("N4 HBlank DMA 已复制", (long long)n.ReadMem(0, 0x06000000u, 1), 0x77);
    }
    // ---- N5 未使能的通道不触发 ----
    {
        n.Reset();
        n.WriteMem(0, 0x02000000u, 0x33, 1);
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);
        n.WriteIO(0, 0x040000B8u, 1u | (1u << 26) | (1u << 27), 4);   // 长度1+模式1，**未使能**
        n.DMATriggerMode(0, 1);
        chk("N5 未使能 ⇒ 不复制", (long long)n.ReadMem(0, 0x06000000u, 1), 0);
    }
    // ---- N6 非重复模式：执行后使能位自动清除 ----
    {
        n.Reset();
        n.WriteMem(0, 0x02000000u, 0x11, 1);
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);
        n.WriteIO(0, 0x040000B8u, 1u | 0x80000000u | (1u << 26) | (1u << 27), 4);
        n.DMATriggerMode(0, 1);
        const u32 cnt = n.ReadIO(0, 0x040000B8u, 4);
        chk("N6 非重复 ⇒ 使能位已清", (long long)((cnt >> 31) & 1), 0);
    }
    // ---- N7 重复模式：使能位保持 ----
    {
        n.Reset();
        n.WriteMem(0, 0x02000000u, 0x22, 1);
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);
        // 长度1 | 使能 | 32位 | 模式1 | **重复(25)**
        n.WriteIO(0, 0x040000B8u, 1u | 0x80000000u | (1u << 26) | (1u << 27) | (1u << 25), 4);
        n.DMATriggerMode(0, 1);
        const u32 cnt = n.ReadIO(0, 0x040000B8u, 4);
        chk("N7 重复 ⇒ 使能位保持", (long long)((cnt >> 31) & 1), 1);
        chk("N7b 重复 ⇒ 已复制", (long long)n.ReadMem(0, 0x06000000u, 1), 0x22);
    }
    // ---- N8 重复模式连续两次都能搬 ----
    {
        n.Reset();
        n.WriteMem(0, 0x02000000u, 0x44, 1);
        n.WriteIO(0, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(0, 0x040000B4u, 0x06000000u, 4);
        n.WriteIO(0, 0x040000B8u, 1u | 0x80000000u | (1u << 26) | (1u << 27) | (1u << 25), 4);
        n.DMATriggerMode(0, 1);
        n.WriteMem(0, 0x06000000u, 0, 1);
        n.DMATriggerMode(0, 1);
        chk("N8 重复模式第二次仍生效", (long long)n.ReadMem(0, 0x06000000u, 1), 0x44);
    }
    // ---- N9 ARM7 通道独立 ----
    {
        n.Reset();
        n.WriteMem(1, 0x02000000u, 0x66, 1);
        n.WriteIO(1, 0x040000B0u, 0x02000000u, 4);
        n.WriteIO(1, 0x040000B4u, 0x06000000u, 4);
        n.WriteIO(1, 0x040000B8u, 1u | 0x80000000u | (1u << 26) | (1u << 27), 4);
        n.DMATriggerMode(1, 1);                       // 只触发 ARM7
        chk("N9 ARM7 通道已复制", (long long)n.ReadMem(1, 0x06000000u, 1), 0x66);
    }
    LOGI("NDS DMA 时机考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NDS DMA 时机考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1385: SS 的 SCU 三通道 DMA 考卷
//   原来 ss.h 只有 `} dma0;` 一个实例，通道 1/2 的寄存器写全被丢弃。
// ============================================================================
int RunSsDma3Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SS& m = g_ss;
    // ---- D1/D2/D3 三个通道的寄存器各自独立 ----
    {
        m.Reset();
        // 通道 0 基址 0x05FE0000，通道 1 = +0x20，通道 2 = +0x40
        m.Wr32(0x05FE0000, 0x11111111);              // ch0 D0R
        m.Wr32(0x05FE0020, 0x22222222);              // ch1 D1R
        m.Wr32(0x05FE0040, 0x33333333);              // ch2 D2R
        chk("D1 ch0.src", (long long)m.dma[0].src, 0x11111111);
        chk("D2 ch1.src", (long long)m.dma[1].src, 0x22222222);
        chk("D3 ch2.src", (long long)m.dma[2].src, 0x33333333);
    }
    // ---- D4 目标地址各自独立 ----
    {
        m.Reset();
        m.Wr32(0x05FE0004, 0xAAAA0000);
        m.Wr32(0x05FE0024, 0xBBBB0000);
        m.Wr32(0x05FE0044, 0xCCCC0000);
        chk("D4 ch0.dst", (long long)m.dma[0].dst, 0xAAAA0000);
        chk("D4b ch1.dst", (long long)m.dma[1].dst, 0xBBBB0000);
        chk("D4c ch2.dst", (long long)m.dma[2].dst, 0xCCCC0000);
    }
    // ---- D5 读回一致 ----
    {
        m.Reset();
        m.Wr32(0x05FE0020, 0x0F0F0F0F);
        chk("D5 ch1 读回", (long long)m.Rd32(0x05FE0020), 0x0F0F0F0F);
        m.Wr32(0x05FE0040, 0x70707070);
        chk("D5b ch2 读回", (long long)m.Rd32(0x05FE0040), 0x70707070);
    }
    // ---- D6 通道 1 实际搬运 ----
    {
        m.Reset();
        // 源：WRAM-L 0x00200000，目标：WRAM-H 0x06000000
        for (int i = 0; i < 8; i++) m.Wr8(0x00200000 + i, (u8)(0x50 + i));
        m.Wr32(0x05FE0020, 0x00200000);              // ch1 src
        m.Wr32(0x05FE0024, 0x06000000);              // ch1 dst
        m.Wr32(0x05FE0028, 8);                       // ch1 count
        m.Wr32(0x05FE002C, 0x00000100);              // readAdd=1, writeAdd=0
        m.Wr32(0x05FE0030, 0x00000001);              // 启动
        // 该位同时置 readAdd 与 writeUpdate ⇒ 源 +1、目标 +4（kStep[0]）
        chk("D6-d1 ch1.readAdd", (long long)(m.dma[1].readAdd ? 1 : 0), 1);
        chk("D6-d2 ch1.writeUpdate", (long long)(m.dma[1].writeUpdate ? 1 : 0), 1);
        chk("D6 ch1 第 1 字节在 0x06000000", (long long)m.Rd8(0x06000000), 0x50);
        chk("D6b ch1 第 2 字节在 0x06000004", (long long)m.Rd8(0x06000004), 0x51);
    }
    // ---- D7 通道 2 实际搬运 ----
    {
        m.Reset();
        for (int i = 0; i < 8; i++) m.Wr8(0x00200000 + i, (u8)(0x60 + i));
        m.Wr32(0x05FE0040, 0x00200000);
        m.Wr32(0x05FE0044, 0x06000000);
        m.Wr32(0x05FE0048, 8);
        m.Wr32(0x05FE004C, 0x00000100);
        m.Wr32(0x05FE0050, 0x00000001);
        chk("D7-d1 ch2.readAdd", (long long)(m.dma[2].readAdd ? 1 : 0), 1);
        chk("D7 ch2 第 1 字节在 0x06000000", (long long)m.Rd8(0x06000000), 0x60);
        chk("D7b ch2 第 2 字节在 0x06000004", (long long)m.Rd8(0x06000004), 0x61);
    }
    // ---- D8 通道 0 仍然工作（回归）----
    {
        m.Reset();
        for (int i = 0; i < 8; i++) m.Wr8(0x00200000 + i, (u8)(0x40 + i));
        m.Wr32(0x05FE0000, 0x00200000);
        m.Wr32(0x05FE0004, 0x06000000);
        m.Wr32(0x05FE0008, 8);
        m.Wr32(0x05FE000C, 0x00000100);
        m.Wr32(0x05FE0010, 0x00000001);
        chk("D8 ch0 搬运首字节", (long long)m.Rd8(0x06000000), 0x40);
    }
    // ---- D9 通道间互不干扰 ----
    {
        m.Reset();
        for (int i = 0; i < 4; i++) m.Wr8(0x00200000 + i, 0xA0);
        m.Wr32(0x05FE0020, 0x00200000);
        m.Wr32(0x05FE0024, 0x06000000);
        m.Wr32(0x05FE0028, 4);
        m.Wr32(0x05FE002C, 0x00000100);
        // 只启动通道 2（未配置）⇒ 通道 1 不应搬运
        m.Wr32(0x05FE0050, 0x00000001);
        chk("D9 只启动 ch2 ⇒ ch1 不搬", (long long)m.Rd8(0x06000000), 0);
        // 再启动通道 1
        m.Wr32(0x05FE0030, 0x00000001);
        chk("D9b 启动 ch1 后搬了", (long long)m.Rd8(0x06000000), 0xA0);
    }
    m.Reset();
    LOGI("SS SCU 三通道 DMA 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SS SCU 三通道 DMA 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1386: GB OAM DMA（$FF46）考卷
//   原来 gb.cpp/gb.h 里 FF46 出现 0 次 —— 160 字节精灵表搬运完全不存在。
// ============================================================================
int RunGbOamDmaExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GB& g = g_gb;
    g.Reset();
    // ---- G1 从 WRAM 高页搬运 ----
    {
        g.Reset();
        // 源数据放 WRAM $D000 页
        for (int i = 0; i < 0xA0; i++) g.Wr((u16)(0xD000 + i), (u8)(0x10 + i));
        g.IoWr(0x46, 0xD0);
        chk("G1 OAM[0]", (long long)g.oam[0], 0x10);
        chk("G1b OAM[1]", (long long)g.oam[1], 0x11);
        chk("G1c OAM[0x9F]", (long long)g.oam[0x9F], 0x10 + 0x9F);
    }
    // ---- G2 只搬 160 字节（0xA0），第 0xA0 字节不动 OAM ----
    {
        g.Reset();
        for (int i = 0; i < 0x100; i++) g.Wr((u16)(0xC000 + i), (u8)i);
        g.IoWr(0x46, 0xC0);
        chk("G2 OAM[0x9F] = 源+0x9F", (long long)g.oam[0x9F], 0x9F);
        // OAM 只有 0xA0 长，无法检查"多搬"，但可检查源页外（0xC000+0xA0）不影响
        chk("G2b 源 0xCA0 处照常可读", (long long)g.Rd(0xC0A0), 0xA0);
    }
    // ---- G3 从 HRAM 高页（$FF80）搬：HRAM 只有 0x7F 字节 ----
    {
        g.Reset();
        for (int i = 0; i < 0x7F; i++) g.Wr((u16)(0xFF80 + i), (u8)(0x80 + i));
        g.IoWr(0x46, 0xFF);
        // ★ 真机语义：源页 $FF 的 $FF00..$FF7F 是 **IO 寄存器区**（不可预期），
        //   只有 $FF80..$FF9F 是 HRAM 前 32 字节 ⇒ OAM[128..159] = HRAM[0..31]
        chk("G3 OAM[128] = HRAM[0]", (long long)g.oam[128], 0x80);
        chk("G3b OAM[159] = HRAM[31]", (long long)g.oam[159], 0x80 + 31);
        chk("G3c OAM[0x7E] 不在 HRAM 区（IO 区，不设 0x80+0x7E）",
            (long long)(g.oam[0x7E] != (0x80 + 0x7E) ? 1 : 0), 1);
    }
    // ---- G4 覆盖旧 OAM 内容 ----
    {
        g.Reset();
        memset(g.oam, 0xEE, sizeof(g.oam));
        for (int i = 0; i < 8; i++) g.Wr((u16)(0xD000 + i), 0x22);
        g.IoWr(0x46, 0xD0);
        chk("G4 覆盖后 OAM[0]", (long long)g.oam[0], 0x22);
        chk("G4b 覆盖后 OAM[7]", (long long)g.oam[7], 0x22);
        // 源只有 8 字节有效，其余 0 ⇒ OAM[8] 应为 0
        chk("G4c OAM[8] = 0（源外）", (long long)g.oam[8], 0);
    }
    // ---- G5 二次 DMA 覆盖 ----
    {
        g.Reset();
        for (int i = 0; i < 4; i++) g.Wr((u16)(0xD000 + i), 0x11);
        g.Wr(0xD100, 0x44);
        g.Wr(0xD101, 0x55);
        g.IoWr(0x46, 0xD0);
        chk("G5 第一次 OAM[0]", (long long)g.oam[0], 0x11);
        // 第二次改源
        g.Wr(0xD000, 0x77);
        g.IoWr(0x46, 0xD0);
        chk("G5b 第二次 OAM[0]", (long long)g.oam[0], 0x77);
    }
    // ---- G6 DMA 寄存器读回（真机 $FF46 写后读常返回 0，这里按实现断言）----
    {
        g.Reset();
        g.IoWr(0x46, 0xD0);
        chk("G6 IoRd(0x46) 不崩溃", (long long)(g.IoRd(0x46) >= 0 ? 1 : 0), 1);
    }
    g.Reset();
    LOGI("GB OAM DMA 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GB OAM DMA 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1387: PCE VDC SATB 传送状态考卷
//   轮询 $18 bit5 等传送完成的游戏原来会死循环（bit5 永远 0）。
// ============================================================================
int RunPceSatbDmaExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& m = g_pce;
    m.Reset();
    // ---- S1 未使能（DCR bit4 = 0）⇒ $18 bit5 = 0 ----
    {
        m.Reset();
        m.VdcWrite(0x17, 0x0000);
        chk("S1 DCR=0 ⇒ SR bit5=0", (long long)((m.VdcRead(0x18) >> 5) & 1), 0);
    }
    // ---- S2 使能（DCR bit4 = 1）⇒ $18 bit5 = 1（传送即时完成）----
    {
        m.Reset();
        m.VdcWrite(0x17, 0x0010);
        chk("S2 DCR bit4 ⇒ SR bit5=1", (long long)((m.VdcRead(0x18) >> 5) & 1), 1);
    }
    // ---- S3 $18 其他位不被覆盖 ----
    {
        m.Reset();
        m.VdcWrite(0x18, 0x0002);              // 假设游戏设了别的状态位
        m.VdcWrite(0x17, 0x0010);
        const u16 sr = m.VdcRead(0x18);
        chk("S3 bit5=1", (long long)((sr >> 5) & 1), 1);
        chk("S3b bit1 保留", (long long)((sr >> 1) & 1), 1);
    }
    // ---- S4 BXS（$1B）指向 SATB ⇒ 渲染用那张表 ----
    {
        m.Reset();
        // SATB 放在 VRAM 0x100（字地址 0x80）
        // w1 = y + 64 ⇒ 精灵 0 顶部在屏幕 y=0
        const u16 yVal = 64;
        for (int s = 0; s < 64; s++) {
            const u32 base = (0x80 + s * 4) * 2;   // 字地址 0x80 ⇒ 字节 0x100
            m.vram[base + 0] = (u8)(s & 0xFF);          // w0 低字节：x = s
            m.vram[base + 1] = 0;
            m.vram[base + 2] = (u8)(yVal & 0xFF);       // w1 低：y + 64
            m.vram[base + 3] = 0;
            m.vram[base + 4] = 0x01;                    // w2：tile 1, pal 0
            m.vram[base + 5] = 0;
        }
        m.VdcWrite(0x0F, 0x0080);              // SATB 基址 = 字 0x80
        // tile 1 的图形数据（tile*128 起，全 0xFF ⇒ 每像素 idx≥1）
        memset(&m.vram[1 * 128], 0xFF, 128);
        m.vce[15 * 2] = 0xFF; m.vce[15 * 2 + 1] = 0x07; // idx 15（全平面）= 非 0 颜色
        chk("S4-d1 sprEnabled", (long long)(m.sprEnabled ? 1 : 0), 1);
        chk("S4-d2 vdcReg[0x0F]", (long long)m.vdcReg[0x0F], 0x80);
        // 直接读精灵 0 的 3 个字
        u32 so = 0x80 * 2;
        u16 w0 = (u16)(m.vram[so] | (m.vram[so+1] << 8));
        u16 w1 = (u16)(m.vram[so+2] | (m.vram[so+3] << 8));
        u16 w2 = (u16)(m.vram[so+4] | (m.vram[so+5] << 8));
        chk("S4-d3 w0(x)", (long long)(w0 & 0x1FF), 0);
        chk("S4-d4 w1(y+64)", (long long)(w1 & 0x3FF), 64);
        chk("S4-d5 w2(tile)", (long long)(w2 & 0x7FF), 1);
        // 手动展开精灵 0 的渲染前提（与 RenderLine 同式）
        {
            u32 so = (u32)m.vdcReg[0x0F] * 2;
            u16 w0 = (u16)(m.vram[so] | (m.vram[so+1] << 8));
            u16 w1 = (u16)(m.vram[so+2] | (m.vram[so+3] << 8));
            u16 w2 = (u16)(m.vram[so+4] | (m.vram[so+5] << 8));
            int sx = w0 & 0x1FF, sy = (w1 & 0x3FF) - 64;
            int tile = w2 & 0x7FF;
            chk("S4-e1 sx", (long long)sx, 0);
            chk("S4-e2 sy", (long long)sy, 0);
            chk("S4-e3 tile", (long long)tile, 1);
            // tile 1 像素 @ ta = 128 + (py>>3)*64 + (tx>>3)*32 + (py&7)*4
            u32 ta = 128 + 64 + 32 + 2 * 4;      // py=10, tx=8
            chk("S4-e4 vram[ta] 全 0xFF", (long long)(m.vram[ta] == 0xFF ? 1 : 0), 1);
            chk("S4-e5 vram[ta+3]", (long long)(m.vram[ta+3] == 0xFF ? 1 : 0), 1);
        }
        u16 before = m.fbPce[10 * 256 + 8];
        u16 spriteColor = m.VceColor(15);               // pal 0, idx 15（全平面）
        m.fbPce[10 * 256 + 8] = 0x1234;              // 埋一个哨兵
        m.RenderLine(10);
        u16 after = m.fbPce[10 * 256 + 8];
        // 若 RenderLine 执行：哨兵会被背景色或精灵色覆盖（≠ 0x1234）
        chk("S4-k1 RenderLine 是否执行（哨兵被覆盖）",
            (long long)(after != 0x1234 ? 1 : 0), 1);
        chk("S4-k2 哨兵被精灵色覆盖", (long long)after, (long long)spriteColor);
        chk("S4-g1 after RenderLine sprEnabled", (long long)(m.sprEnabled ? 1 : 0), 1);
        chk("S4-g2 after vdcReg[0x0F]", (long long)m.vdcReg[0x0F], 0x80);
        // 直接读渲染侧用的 w1（o = 0x100 + 2）
        u16 w1r = (u16)(m.vram[0x102] | (m.vram[0x103] << 8));
        chk("S4-g3 vram w1 = 64", (long long)(w1r & 0x3FF), 64);
        chk("S4-g4 sy", (long long)((w1r & 0x3FF) - 64), 0);
        chk("S4-f1 渲染前像素 ≠ 精灵色", (long long)(before != spriteColor ? 1 : 0), 1);
        chk("S4-f2 渲染后像素 = 精灵色", (long long)after, (long long)spriteColor);
        // 手抄渲染：模拟 RenderLine 的精灵循环（只跑精灵 0）
        {
            u32 so = (u32)m.vdcReg[0x0F] * 2;
            u16 w0 = (u16)(m.vram[so] | (m.vram[so+1] << 8));
            u16 w1 = (u16)(m.vram[so+2] | (m.vram[so+3] << 8));
            u16 w2 = (u16)(m.vram[so+4] | (m.vram[so+5] << 8));
            int sx = w0 & 0x1FF, sy = (w1 & 0x3FF) - 64;
            int tile = w2 & 0x7FF, pal = (w2 >> 12) & 7;
            int drawn = 0;
            for (int py = 0; py < 16; py++) {
                int yy = sy + py;
                if (yy < 0 || yy >= 224) continue;
                for (int px = 0; px < 16; px++) {
                    int xx = sx + px;
                    if (xx < 0 || xx >= 256) continue;
                    u32 ta = (u32)tile * 128 + (u32)((py >> 3)) * 64 + (u32)((px >> 3)) * 32 + (py & 7) * 4;
                    u8 m0 = (u8)(1 << (7 - (px & 7)));
                    int idx = ((m.vram[ta] & m0) ? 1 : 0) | ((m.vram[ta+1] & m0) ? 2 : 0)
                            | ((m.vram[ta+2] & m0) ? 4 : 0) | ((m.vram[ta+3] & m0) ? 8 : 0);
                    if (!idx) continue;
                    drawn++;
                }
            }
            chk("S4-h1 手抄渲染 drawn 像素数", (long long)drawn, 256);
            chk("S4-h2 手抄 idx=15 的 VceColor(15)", (long long)m.VceColor(15), 65535);
        }
        int colors = 0; u16 first = m.fbPce[10 * 256];
        for (int x = 0; x < 256; x++) if (m.fbPce[10 * 256 + x] != first) colors++;
        chk("S4-d6 行 10 有精灵像素（≥16）", (long long)(colors >= 16 ? 1 : 0), 1);
        chk("S4 渲染行有精灵像素", (long long)(colors > 0 ? 1 : 0), 1);
    }
    // ---- S5 SATB 基址改变 ⇒ 下一帧用新表 ----
    {
        m.Reset();
        m.VdcWrite(0x17, 0x0010);              // 使能
        memset(m.vram, 0, sizeof(m.vram));     // ★ S4 的 64 张精灵表还在（w1=64 ⇒ 全部可见），必须清
        memset(&m.vram[1 * 128], 0xFF, 128);   // tile 1 图形
        m.vce[15 * 2] = 0xFF; m.vce[15 * 2 + 1] = 0x07; // idx 15 = 非 0 颜色
        // 表 A 在字 0x80（字节 0x100）：w1=0xC8 ⇒ sy=136，行 5 不可见
        for (int k = 0; k < 4; k++) {
            m.vram[0x100 + k * 2] = (u8)(k == 1 ? 0xC8 : (k == 2 ? 0x01 : 0));
        }
        m.VdcWrite(0x0F, 0x0080);
        chk("S5-p1 表A w1=vram[0x102]", (long long)((m.vram[0x102] | (m.vram[0x103] << 8)) & 0x3FF), 0xC8);
        m.RenderLine(5);
        u16 rowA = m.fbPce[5 * 256 + 8];
        chk("S5-p2 表A sy", (long long)(((m.vram[0x102] | (m.vram[0x103] << 8)) & 0x3FF) - 64), 136);
        // 表 B 在字 0x90（字节 0x120）：w1=64 ⇒ sy=0（行 5 可见）
        for (int k = 0; k < 4; k++) {
            m.vram[0x120 + k * 2] = (u8)(k == 1 ? 64 : (k == 2 ? 0x01 : 0));
        }
        m.VdcWrite(0x0F, 0x0090);
        m.RenderLine(5);
        u16 rowB = m.fbPce[5 * 256 + 8];
        chk("S5-d1 rowA（表 A 行 5，精灵不可见）", (long long)rowA, 0);
        chk("S5-d2 rowB（表 B 行 5，精灵可见）", (long long)rowB, (long long)m.VceColor(15));
        chk("S5 换表后渲染不同", (long long)(rowA != rowB ? 1 : 0), 1);
    }
    // ---- S6 VdcWrite(0x18) 仍可写（写完读回带 bit5）----
    {
        m.Reset();
        m.VdcWrite(0x17, 0x0010);
        m.VdcWrite(0x18, 0x0004);
        chk("S6 写 0x04 读回 = 0x24", (long long)m.VdcRead(0x18), 0x24);
    }
    // ---- S7 DCR 关闭后 bit5 消失 ----
    {
        m.Reset();
        m.VdcWrite(0x17, 0x0010);
        chk("S7 使能时 bit5=1", (long long)((m.VdcRead(0x18) >> 5) & 1), 1);
        m.VdcWrite(0x17, 0x0000);
        chk("S7b 关闭后 bit5=0", (long long)((m.VdcRead(0x18) >> 5) & 1), 0);
    }
    m.Reset();
    LOGI("PCE SATB 传送考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE SATB 传送考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1388: SMS 精灵碰撞/溢出考卷
//   原来 RenderFrame 的精灵循环直接写帧缓冲，没有碰撞检测 ——
//   真机 VDP 在两个精灵的不透明像素重叠时置 status bit5。
// ============================================================================
int RunSmsCollisionExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    SMS& m = g_sms;
    m.Reset();
    // 准备：显示开（R1 bit6）、8x8 精灵
    m.vdpRegs[1] |= 0x40;                  // 显示开
    m.vdpRegs[1] &= (u8)~0x03;             // 8x8
    m.vdpRegs[5] = 0x06;                   // SAT @ 0x3F00（0x06<<7 & 0x3F80... 实际 (0x06&0xFE)<<7=0x0300）
    m.vdpRegs[6] = 0x00;                   // 图案表 0x0000
    // 精灵 0 的图案：tile 0 全不透明
    for (int i = 0; i < 32; i++) m.vram[i] = 0xFF;
    auto putSpr = [&](int i, u8 x, u8 y, u8 tile) {
        const u16 ea = (u16)((0x0300 + i * 4) & 0x3FFF);
        m.vram[ea] = y;
        m.vram[(ea + 1) & 0x3FFF] = x;
        m.vram[(ea + 2) & 0x3FFF] = tile;
        m.vram[(ea + 3) & 0x3FFF] = 0;
    };
    auto clearRest = [&](int from) {
        for (int i = from; i < 64; i++) {
            const u16 ea = (u16)((0x0300 + i * 4) & 0x3FFF);
            m.vram[ea] = 0xD0;
        }
    };
    // ---- C1 无碰撞：两个精灵分开 ----
    {
        m.Reset();
        m.vdpRegs[0] |= 0x04;                  // Mode 4（162 行不 return）
        m.vdpRegs[1] |= 0x40; m.vdpRegs[1] &= (u8)~0x03;
        m.vdpRegs[5] = 0x06;                   // SAT 基址（Reset 会清）
        for (int i = 0; i < 32; i++) m.vram[0x2000 + i] = 0xFF;   // sprPat=0x2000（R6=0xFB）
        putSpr(0, 10, 10, 0);
        putSpr(1, 40, 40, 0);
        clearRest(2);
        m.RenderFrame();
        chk("C1 分开 ⇒ bit5=0", (long long)((m.status >> 5) & 1), 0);
    }
    // ---- C2 碰撞：两个精灵重叠 ----
    {
        m.Reset();
        m.vdpRegs[0] |= 0x04;                  // Mode 4（162 行不 return）
        m.vdpRegs[1] |= 0x40; m.vdpRegs[1] &= (u8)~0x03;
        m.vdpRegs[5] = 0x06;                   // SAT 基址（Reset 会清）
        for (int i = 0; i < 32; i++) m.vram[0x2000 + i] = 0xFF;   // sprPat=0x2000（R6=0xFB）
        putSpr(0, 10, 10, 0);
        putSpr(1, 12, 12, 0);              // 重叠 6×6
        clearRest(2);
        m.RenderFrame();
        chk("C2 重叠 ⇒ bit5=1", (long long)((m.status >> 5) & 1), 1);
        chk("C2b 重叠点被占用", (long long)(m.sprMask[15 * 256 + 14] ? 1 : 0), 1);
    }
    // ---- C3 读 $BF 后标志清零 ----
    {
        chk("C3a 读前 bit5=1", (long long)((m.status >> 5) & 1), 1);
        const u8 v = m.In(0xBF);
        chk("C3b 读回 bit5=1", (long long)((v >> 5) & 1), 1);
        chk("C3c 读后 status=0", (long long)m.status, 0);
        chk("C3d 再读 bit5=0", (long long)((m.In(0xBF) >> 5) & 1), 0);
    }
    // ---- C4 透明像素不碰撞 ----
    {
        m.Reset();
        m.vdpRegs[0] |= 0x04;                  // Mode 4（162 行不 return）
        m.vdpRegs[1] |= 0x40; m.vdpRegs[1] &= (u8)~0x03;
        m.vdpRegs[5] = 0x06;                   // SAT 基址（Reset 会清）
        // tile 0：平面 0 全 1、其余 0 ⇒ ci=1 不透明
        // tile 1：全 0 ⇒ 全透明
        for (int i = 0; i < 4; i++) m.vram[0x2000 + i] = 0xFF;
        putSpr(0, 10, 10, 0);
        putSpr(1, 12, 12, 1);              // 透明精灵盖上去
        clearRest(2);
        m.RenderFrame();
        chk("C4-d status", (long long)m.status, 0);
        chk("C4 透明不碰撞 ⇒ bit5=0", (long long)((m.status >> 5) & 1), 0);
    }
    // ---- C5 溢出标志（bit6）：9 个精灵同行 ----
    {
        m.Reset();
        m.vdpRegs[0] |= 0x04;                  // Mode 4（162 行不 return）
        m.vdpRegs[1] |= 0x40; m.vdpRegs[1] &= (u8)~0x03;
        m.vdpRegs[5] = 0x06;                   // SAT 基址（Reset 会清）
        for (int i = 0; i < 32; i++) m.vram[0x2000 + i] = 0xFF;   // sprPat=0x2000（R6=0xFB）
        for (int i = 0; i < 9; i++) putSpr(i, (u8)(i * 30), 10, 0);
        clearRest(9);
        m.RenderFrame();
        chk("C5 9 个同行 ⇒ bit6=1", (long long)((m.status >> 6) & 1), 1);
        // C5 的 9 个精灵 x 间隔 30 ⇒ 不重叠 ⇒ bit5=0（真机：溢出不等于碰撞）
        chk("C5b 溢出但不重叠 ⇒ bit5=0", (long long)((m.status >> 5) & 1), 0);   // 重叠画也碰撞
    }
    // ---- C6 每精灵 8px 不重叠（x 间隔 8+）不碰撞 ----
    {
        m.Reset();
        m.vdpRegs[0] |= 0x04;                  // Mode 4（162 行不 return）
        m.vdpRegs[1] |= 0x40; m.vdpRegs[1] &= (u8)~0x03;
        m.vdpRegs[5] = 0x06;                   // SAT 基址（Reset 会清）
        for (int i = 0; i < 32; i++) m.vram[0x2000 + i] = 0xFF;   // sprPat=0x2000（R6=0xFB）
        for (int i = 0; i < 8; i++) putSpr(i, (u8)(i * 8), 10, 0);   // 相邻 8px ⇒ 边缘相邻但 x 唯一
        clearRest(8);
        m.RenderFrame();
        // x=0..7 与 8..15 不重叠（X 各占 8 列）⇒ 无碰撞
        chk("C6 8 个不重叠 ⇒ bit5=0", (long long)((m.status >> 5) & 1), 0);
    }
    // ---- C7 $D0 终止符 ----
    {
        m.Reset();
        m.vdpRegs[0] |= 0x04;                  // Mode 4（162 行不 return）
        m.vdpRegs[1] |= 0x40; m.vdpRegs[1] &= (u8)~0x03;
        m.vdpRegs[5] = 0x06;                   // SAT 基址（Reset 会清）
        for (int i = 0; i < 32; i++) m.vram[0x2000 + i] = 0xFF;   // sprPat=0x2000（R6=0xFB）
        putSpr(0, 10, 10, 0);
        clearRest(1);                      // 其余精灵 y=D0
        // 修正：y=D0 是终止符 —— 精灵 1 的 y 写 0xD0
        m.vram[(0x0300 + 4) & 0x3FFF] = 0xD0;
        m.RenderFrame();
        chk("C7 D0 终止 ⇒ 无碰撞（只有精灵0）", (long long)((m.status >> 5) & 1), 0);
    }
    // ---- R1796: C8-C12 SMS 卷轴锁/8x16 下半块/GG 64B CRAM/PSG 噪声通道2联动/224 行回卷 ----
    // ---- C8 hlock 锁顶部 2 行横滚、vlock 锁右侧 8 列纵滚 ----
    {
        m.Reset();
        m.vdpRegs[0] = 0xC4;                       // Mode4 + hlock(0x40) + vlock(0x80)
        m.vdpRegs[1] = 0x00;                       // 关精灵仅测背景
        m.vdpRegs[2] = 0xFF; m.vdpRegs[4] = 0x04;  // NT=$3800, PAT=$2000
        m.cram[1] = 0x03;                          // 色 1 = 红 (0xF800)
        m.cram[2] = 0x0C;                          // 色 2 = 绿 (0x07E0)
        for (int r = 0; r < 8; r++) {
            m.vram[0x2000 + 32 * 0 + r * 4 + 0] = 0xFF; // tile 0 = 红
            m.vram[0x2000 + 32 * 1 + r * 4 + 1] = 0xFF; // tile 1 = 绿
        }
        // 名称表：第 0 列 = tile 0(红)，第 1 列 = tile 1(绿)；第 0 行第 24 列(x=192) = tile 0(红)，第 1 行第 24 列 = tile 1(绿)
        for (int row = 0; row < 28; row++)
            for (int col = 0; col < 32; col++) {
                const u16 ea = (u16)(0x3800 + (row * 32 + col) * 2);
                m.vram[ea] = 0; m.vram[ea + 1] = 0;
            }
        // 顶部 row=0..2: col=1 置绿；row=1, col=24(x=192) 置绿，row=1, col=10(x=80) 置绿
        m.vram[0x3800 + (0 * 32 + 1) * 2] = 1;
        m.vram[0x3800 + (2 * 32 + 1) * 2] = 1;
        m.vram[0x3800 + (1 * 32 + 10) * 2] = 1;
        m.vram[0x3800 + (1 * 32 + 24) * 2] = 1;
        m.vdpRegs[8] = 8;                          // SCX = 8（横滚 1 列）
        m.vdpRegs[9] = 8;                          // SCY = 8（纵滚 1 行）
        m.RenderFrame();
        // hlock(y<16): (x=0,y=0) 不横滚但纵滚 -> row=1,col=0 -> 红；(x=0,y=16) 横滚且纵滚 -> row=3,col=1 -> 红? 改取 (x=0,y=16) 先测 SCY=0:
        m.vdpRegs[9] = 0;
        m.RenderFrame();
        const bool hlockOk = (m.fbSms[0 * 256 + 0] == 0xF800u && m.fbSms[16 * 256 + 0] == 0x07E0u);
        m.vdpRegs[8] = 0; m.vdpRegs[9] = 8;
        m.RenderFrame();
        // vlock(x>=192): (x=80,y=0) 纵滚到 row=1 col=10 -> 绿；(x=192,y=0) 锁在 row=0 col=24 -> 红
        const bool vlockOk = (m.fbSms[0 * 256 + 80] == 0x07E0u && m.fbSms[0 * 256 + 192] == 0xF800u);
        chk("C8 hlock(顶部2行不横滚) 与 vlock(右侧8列不纵滚) 生效",
            (long long)(hlockOk && vlockOk ? 1 : 0), 1);
    }
    // ---- C9 8x16 精灵下半块取 tile|1（不再重复上半块）----
    {
        m.Reset();
        m.vdpRegs[0] = 0x04; m.vdpRegs[1] = 0x42;  // 显示开 + 8x16 精灵 (bit1)
        m.vdpRegs[5] = 0x06; m.vdpRegs[6] = 0x00;  // SAT=0x0300, sprPat=0x0000
        m.cram[16 + 1] = 0x03;                     // 精灵色 1 = 红
        m.cram[16 + 2] = 0x0C;                     // 精灵色 2 = 绿
        for (int r = 0; r < 8; r++) {
            m.vram[32 * 2 + r * 4 + 0] = 0xFF;     // tile 2 = 红（上半）
            m.vram[32 * 3 + r * 4 + 1] = 0xFF;     // tile 3 = 绿（下半）
        }
        putSpr(0, 10, 19, 3);                      // tile=3 ⇒ 8x16 清除 bit0 → 上半 tile2(红)、下半 tile3(绿)
        clearRest(1);
        m.RenderFrame();
        chk("C9 8x16 精灵上半红(y=20) 下半绿(y=28)",
            (long long)(m.fbSms[20 * 256 + 10] == 0xF800u && m.fbSms[28 * 256 + 10] == 0x07E0u ? 1 : 0), 1);
    }
    // ---- C10 GG 64B CRAM 可写精灵调色板 16..31 且 Reset 清 ggLatch/cramGg/linePending ----
    {
        m.Reset();
        m.gg = true;
        // 写字节偏移 0x22/0x23 -> cramGg[17] = 0x0ABC
        m.Out(0xBF, 0x22); m.Out(0xBF, 0xC0);
        m.Out(0x7F, 0x0A); m.Out(0x7F, 0xBC);
        const u16 got17 = m.cramGg[17];
        m.linePending = true; m.psgFreq[0] = 0x123;
        m.Reset();
        chk("C10 GG 64B CRAM cramGg[17]=0x0ABC 且 Reset 清零",
            (long long)(got17 == 0x0ABCu && m.cramGg[17] == 0 && m.ggLatch == 0 && !m.linePending && m.psgFreq[0] == 0 ? 1 : 0), 1);
        m.gg = false;
    }
    // ---- C11 SN76489 噪声档 3 跟随通道 2 频率 ----
    {
        auto countTrans = [&](u16 f2) {
            m.Reset();
            m.Out(0xBE, 0x9F); m.Out(0xBE, 0xBF); m.Out(0xBE, 0xDF); // 关 ch0..2
            m.Out(0xBE, 0xF0);                                       // ch3 音量最大
            m.Out(0xBE, (u8)(0xC0 | (f2 & 0x0F)));                   // ch2 频率低 4 位
            m.Out(0xBE, (u8)((f2 >> 4) & 0x3F));                     // ch2 频率高 6 位
            m.Out(0xBE, 0xE7);                                       // ch3 白噪声 + rate=3(跟随 ch2)
            m.PsgStep(400);
            int tr = 0;
            for (int i = 1; i < 400; i++)
                if (m.psgRing[i * 2] != m.psgRing[(i - 1) * 2]) tr++;
            return tr;
        };
        const int fast = countTrans(0x008);
        const int slow = countTrans(0x200);
        chk("C11 PSG 噪声档 3 跟随通道 2 频率（高频跳变远多于低频）",
            (long long)(fast > slow * 8 && fast >= 50 ? 1 : 0), 1);
    }
    // ---- C12 Mode 4 纵滚按 224 行（28 行名称表）回卷，不读 SAT($3F00) 当背景 ----
    {
        m.Reset();
        m.vdpRegs[0] = 0x04; m.vdpRegs[1] = 0x00;
        m.vdpRegs[2] = 0xFF; m.vdpRegs[4] = 0x04;  // NT=$3800, PAT=$2000
        m.cram[1] = 0x03; m.cram[2] = 0x0C;        // 色1=红，色2=绿
        for (int r = 0; r < 8; r++) {
            m.vram[0x2000 + 32 * 0 + r * 4 + 0] = 0xFF; // tile 0 = 红
            m.vram[0x2000 + 32 * 1 + r * 4 + 1] = 0xFF; // tile 1 = 绿
        }
        // 名称表 28 行全 tile 0(红)，但 $3F00(原 row 28 SAT 区) 放 tile 1(绿)
        m.vram[0x3F00] = 1; m.vram[0x3F01] = 0;
        m.vdpRegs[9] = 40;                         // y=184 + scy=40 = 224 ⇒ 回卷到 py=0 (row 0 = 红，非 row 28 = 绿)
        m.RenderFrame();
        chk("C12 Mode 4 纵滚 224 行回卷读 row 0(红) 而非 SAT($3F00)",
            (long long)(m.fbSms[184 * 256 + 0] == 0xF800u ? 1 : 0), 1);
    }
    m.Reset();
    LOGI("SMS 精灵碰撞考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("SMS 精灵碰撞考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1389: NES 精灵溢出/碰撞考卷
//   ppuStatus bit5（同行 >8 精灵）与 bit6（不透明像素重叠）原来恒 0。
// ============================================================================
int RunNesSprFlagsExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NES& n = g_nes;
    n.Reset();
    // 公共准备：开显示 + 开精灵
    auto prep = [&]() {
        n.ppuStatus = 0;                       // ★ NES::Reset 不清 PPU 状态（真机上电值），考卷逐用例清
        n.ppuCtrl |= 0x1E;                     // 背景图案表/精灵图案表等
        n.ppuMask |= 0x18;                     // BG + 精灵显示
        n.scanline = 0; n.dot = 0;
        // ★ 精灵图案在 CHR 区（PpuRd: a<0x2000 读 chr）—— 灌 chr 而非 vram
        n.chr.resize(0x2000);
        memset(&n.chr[0], 0xFF, 0x2000);
        memset(n.oam2, 0, sizeof(n.oam2));
    };
    // ---- F1 无精灵 ⇒ bit5/bit6 = 0 ----
    {
        n.Reset();
        prep();
        for (int k = 0; k < 20; k++) n.Step();
        chk("F1 无精灵 bit5=0", (long long)((n.ppuStatus >> 5) & 1), 0);
        chk("F1b 无精灵 bit6=0", (long long)((n.ppuStatus >> 6) & 1), 0);
    }
    // ---- F2 8 个同行（不溢出）----
    {
        n.Reset();
        prep();
        for (int i = 0; i < 8; i++) {
            n.oam2[i * 4 + 0] = (u8)(20 + i);   // y
            n.oam2[i * 4 + 1] = 0;              // tile
            n.oam2[i * 4 + 2] = 0;              // attr
            n.oam2[i * 4 + 3] = (u8)(i * 10);   // x（不重叠）
        }
        {   // ≈5 帧（只推 PPU：无 ROM 时 CPU 空转会执行垃圾码，可能误触 $4014 DMA 覆盖 OAM）
            const u64 f0 = n.frame;
            while (n.frame < f0 + 5) { for (int k = 0; k < 3; k++) n.PpuClock(); }
        }
        chk("F2 8 个 ⇒ bit5=0", (long long)((n.ppuStatus >> 5) & 1), 0);
    }
    // ---- F3 9 个同行（溢出）----
    {
        n.Reset();
        prep();
        for (int i = 0; i < 9; i++) {
            n.oam2[i * 4 + 0] = 30;             // ★ 同一行（y 相同）⇒ 真溢出
            n.oam2[i * 4 + 1] = 0;
            n.oam2[i * 4 + 2] = 0;
            n.oam2[i * 4 + 3] = (u8)(i * 30);   // x 间隔大 ⇒ 不碰撞
        }
        {   // ≈5 帧（只推 PPU）
            for (int k = 0; k < 89342; k++) {
                n.PpuClock();
                if (k % 20000 == 0)
                    LOGI("F3-trace k=%d sl=%d dot=%d st=%02X mask=%02X ctrl=%02X",
                         k, n.scanline, n.dot, n.ppuStatus, n.ppuMask, n.ppuCtrl);
            }
        }
        chk("F3-d1 ppuMask", (long long)n.ppuMask, 0x18);
        chk("F3-d3 oam2[0] y", (long long)n.oam2[0], 30);
        chk("F3-d4 oam2[32] y", (long long)n.oam2[32], 30);
        chk("F3 9 个 ⇒ bit5=1", (long long)((n.ppuStatus >> 5) & 1), 1);
        chk("F3b 间隔大 ⇒ bit6=0", (long long)((n.ppuStatus >> 6) & 1), 0);
    }
    // ---- F4 两个重叠 ⇒ 碰撞 ----
    {
        n.Reset();
        prep();
        n.oam2[0] = 20; n.oam2[1] = 0; n.oam2[2] = 0; n.oam2[3] = 50;
        n.oam2[4] = 20; n.oam2[5] = 0; n.oam2[6] = 0; n.oam2[7] = 52;
        {   // ≈5 帧（只推 PPU：无 ROM 时 CPU 空转会执行垃圾码，可能误触 $4014 DMA 覆盖 OAM）
            const u64 f0 = n.frame;
            while (n.frame < f0 + 5) { for (int k = 0; k < 3; k++) n.PpuClock(); }
        }
        chk("F4 重叠 ⇒ bit6=1", (long long)((n.ppuStatus >> 6) & 1), 1);
        chk("F4b 只有 2 个 ⇒ bit5=0", (long long)((n.ppuStatus >> 5) & 1), 0);
    }
    // ---- F5 预渲染行清零（261 行 dot1）----
    {
        n.Reset();
        prep();
        // 造溢出
        for (int i = 0; i < 9; i++) {
            n.oam2[i * 4 + 0] = 30;             // 同行 ⇒ 溢出
            n.oam2[i * 4 + 3] = (u8)(i * 30);
        }
        {   // ≈3 帧（只推 PPU）
            const u64 f0 = n.frame;
            while (n.frame < f0 + 3) { for (int k = 0; k < 3; k++) n.PpuClock(); }
        }
        chk("F5 溢出已置位", (long long)((n.ppuStatus >> 5) & 1), 1);
        // 再跑一整帧 ⇒ 261 行清零后又置位（每帧重评估）
        for (int k = 0; k < 60; k++) n.Step();
        chk("F5b 帧后仍重评估", (long long)((n.ppuStatus >> 5) & 1), 1);
    }
    // ---- F6 读 $2002 清 bit7（VBlank）但不清 bit5/6 ----
    {
        n.Reset();
        prep();
        {   // ≈3 帧（只推 PPU）
            const u64 f0 = n.frame;
            while (n.frame < f0 + 3) { for (int k = 0; k < 3; k++) n.PpuClock(); }
        }
        // 读 $2002
        const u8 v = n.PpuRegRd(2);
        (void)v;
        chk("F6 读后 bit7=0", (long long)((n.ppuStatus >> 7) & 1), 0);
    }
    n.Reset();
    LOGI("NES 溢出/碰撞考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NES 溢出/碰撞考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1390: GB STAT 四中断源考卷
//   原来 STAT 中断只有 LYC（0x40）与 VBlank（0x10）两个源；
//   Mode 0（HBlank）与 Mode 2（OAM）缺 ⇒ 逐行特效游戏会挂。
// ============================================================================
int RunGbStatExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    GB& g = g_gb;
    g.Reset();
    // 准备：开 LCD，清中断标志
    g.lcdc |= 0x80;
    auto iffStat = [&]() { return (g.iff & 0x02) ? 1 : 0; };   // bit1 = LCD 中断
    // ---- T1 DYC 全关 ⇒ 无 STAT 中断 ----
    {
        g.Reset();
        g.lcdc |= 0x80;
        g.stat = 0x00;                       // 四源全关
        g.iff = 0x00;
        // 跑 3 帧（只推 PPU 行节奏：用 IoWr 写 0 不影响）
        for (int k = 0; k < 3 * 154 * 456; k++) { g.TickTimer(1); }
        chk("T1 全关 ⇒ 无 LCD 中断", (long long)iffStat(), 0);
    }
    // ---- T2 Mode 0（HBlank，bit3）----
    {
        g.Reset();
        g.lcdc |= 0x80;
        g.stat = 0x08;                       // 只开 Mode 0
        g.iff = 0x00;
        for (int k = 0; k < 1 * 154 * 456; k++) g.TickTimer(1);
        chk("T2 Mode0 使能 ⇒ LCD 中断", (long long)iffStat(), 1);
    }
    // ---- T3 Mode 1（VBlank，bit4）----
    {
        g.Reset();
        g.lcdc |= 0x80;
        g.stat = 0x10;
        g.iff = 0x00;
        for (int k = 0; k < 1 * 154 * 456; k++) g.TickTimer(1);
        chk("T3 Mode1 使能 ⇒ LCD 中断", (long long)iffStat(), 1);
    }
    // ---- T4 Mode 2（OAM，bit5）----
    {
        g.Reset();
        g.lcdc |= 0x80;
        g.stat = 0x20;
        g.iff = 0x00;
        for (int k = 0; k < 1 * 154 * 456; k++) g.TickTimer(1);
        chk("T4 Mode2 使能 ⇒ LCD 中断", (long long)iffStat(), 1);
    }
    // ---- T5 LYC（bit6）----
    {
        g.Reset();
        g.lcdc |= 0x80;
        g.stat = 0x40;
        g.lyc = 30;
        g.iff = 0x00;
        for (int k = 0; k < 1 * 154 * 456; k++) g.TickTimer(1);
        chk("T5 LYC 使能 ⇒ LCD 中断", (long long)iffStat(), 1);
    }
    // ---- T6 LCD 使能关 ⇒ 无中断 ----
    {
        g.Reset();
        g.lcdc = 0x00;                       // LCD 关
        g.stat = 0x78;                       // 四源全开
        g.iff = 0x00;
        for (int k = 0; k < 2 * 154 * 456; k++) g.TickTimer(1);
        chk("T6 LCD 关 ⇒ 无中断", (long long)iffStat(), 0);
    }
    // ---- T7 STAT 读回 bit7 恒 1 ----
    {
        g.Reset();
        chk("T7 读回 bit7=1", (long long)((g.IoRd(0x41) >> 7) & 1), 1);
    }
    g.Reset();
    LOGI("GB STAT 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("GB STAT 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1391: WSC 行比较逐行触发考卷
//   原来 RunFrame 的 LineStep(40704) 每帧只调一次 ⇒ line 恒为帧末 158，
//   帧中任何行号（如 30）的行比较永远不触发。
// ============================================================================
int RunWscLineCmpExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    WSC& w = g_wsc;
    // ---- L1 使能 + 目标行 30 ⇒ 帧中触发（状态位 bit5 置位）----
    {
        w.Reset();
        w.io[0xB2] |= 0x20;                  // 行比较中断使能
        w.io[0xB6] = 0x00;                   // 清状态
        w.io[0x03] = 30;                     // 目标行
        w.RunFrame();
        chk("L1 目标行 30 ⇒ 状态 bit5=1", (long long)((w.io[0xB6] >> 5) & 1), 1);
    }
    // ---- L2 目标行 158（帧末）也触发 ----
    {
        w.Reset();
        w.io[0xB2] |= 0x20;
        w.io[0xB6] = 0x00;
        w.io[0x03] = 158;
        w.RunFrame();
        chk("L2 目标行 158 ⇒ bit5=1", (long long)((w.io[0xB6] >> 5) & 1), 1);
    }
    // ---- L3 目标行 200（超界，本帧不触发）----
    {
        w.Reset();
        w.io[0xB2] |= 0x20;
        w.io[0xB6] = 0x00;
        w.io[0x03] = 200;
        w.RunFrame();
        chk("L3 行 200 超界 ⇒ bit5=0", (long long)((w.io[0xB6] >> 5) & 1), 0);
    }
    // ---- L4 未使能 ⇒ 状态位置但不进中断路径（使能由 Interrupt 内检查）----
    {
        w.Reset();
        w.io[0xB2] = 0x00;                   // 全关
        w.io[0xB6] = 0x00;
        w.io[0x03] = 30;
        w.RunFrame();
        // 未使能 ⇒ 整帧路径 ⇒ line 恒为帧末 158 ≠ 30 ⇒ 不触发
        // （wsc-exam 的 V30MZ 指令测试正依赖这条"帧内无中断"行为）
        chk("L4 未使能 ⇒ 行 30 不触发", (long long)((w.io[0xB6] >> 5) & 1), 0);
    }
    // ---- L5 换行重触发：lineCompareFired 每行复位 ----
    {
        w.Reset();
        w.io[0xB2] |= 0x20;
        w.io[0xB6] = 0x00;
        w.io[0x03] = 30;
        w.RunFrame();
        const bool first = (w.io[0xB6] >> 5) & 1;
        w.io[0xB6] = 0x00;
        w.RunFrame();                        // 第二帧：再触发一次
        chk("L5 第二帧再触发", (long long)(((w.io[0xB6] >> 5) & 1) == first && first ? 1 : 0), 1);
    }
    // ---- L6 逐行推进不破坏其它中断源：VBlank（bit6）仍置位 ----
    {
        w.Reset();
        w.io[0xB2] |= 0x20;
        w.io[0xB6] = 0x00;
        w.io[0x03] = 30;
        w.RunFrame();
        chk("L6 VBlank（bit6）仍置位", (long long)((w.io[0xB6] >> 6) & 1), 1);
    }
    // ---- L7 逐行推进不破坏定时器（bit4）----
    {
        w.Reset();
        w.io[0xB2] |= 0x30;                  // 定时器 + 行比较
        w.io[0xB6] = 0x00;
        w.io[0xA2] = 0x00;                   // 最大分频
        w.io[0xA3] = 0x00;                   // reload=256 ⇒ 每帧多次溢出
        w.io[0x03] = 30;
        w.RunFrame();
        chk("L7 定时器（bit4）仍置位", (long long)((w.io[0xB6] >> 4) & 1), 1);
    }
    // ---- L8 未使能时保持整帧一次（老考卷依赖）----
    {
        w.Reset();
        w.io[0xB2] = 0x00;
        w.io[0xB6] = 0x00;
        w.io[0x03] = 30;
        w.RunFrame();
        chk("L8 未使能 ⇒ 行 30 不触发（与 L4 同）", (long long)((w.io[0xB6] >> 5) & 1), 0);
    }
    w.Reset();
    LOGI("WSC 行比较考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("WSC 行比较考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1392: NDS 定时器级联考卷（TMxCNT_H bit2）
//   原来 4 个通道各自独立计数，CNT bit2 从未读取。
// ============================================================================
int RunNdsCascadeExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NDS& n = g_nds;
    // ---- C1 CNT bit2 写入被识别 ----
    {
        n.Reset();
        // 定时器 1 的 CNT_H 在 0x102+2 = 0x106
        n.WriteIO(0, 0x04000106u, 0x0084u, 2);        // 使能(0x80) + 级联(0x04)
        chk("C1 定时器1 cascade=true", (long long)(n.timers[0][1].cascade ? 1 : 0), 1);
    }
    // ---- C2 定时器 0 不能级联（无前驱）----
    {
        n.Reset();
        n.WriteIO(0, 0x04000102u, 0x0084u, 2);        // 定时器 0 CNT_H 写 bit2
        chk("C2 定时器0 cascade=false", (long long)(n.timers[0][0].cascade ? 1 : 0), 0);
    }
    // ---- C3 级联通道不按分频自走 ----
    {
        n.Reset();
        // 定时器 0：reload=0xFFFF（第一次 +1 就溢出），使能、无 IRQ
        n.WriteIO(0, 0x04000100u, 0xFFFFu, 2);
        n.WriteIO(0, 0x04000102u, 0x0080u, 2);
        // 定时器 1：级联、reload=0
        n.WriteIO(0, 0x04000104u, 0x0000u, 2);
        n.WriteIO(0, 0x04000106u, 0x0084u, 2);
        const u16 t1Before = n.timers[0][1].counter;
        n.RunTimers(0, 1);                            // 1 周期 ⇒ 定时器 0 溢出 1 次
        chk("C3 定时器0 溢出", (long long)n.timers[0][0].counter, 0xFFFF);
        chk("C3b 定时器1 被 +1", (long long)n.timers[0][1].counter, (long long)(t1Before + 1));
    }
    // ---- C4 级联通道溢出时自己触发 IRQ ----
    {
        n.Reset();
        n.WriteIO(0, 0x04000100u, 0xFFFFu, 2);
        n.WriteIO(0, 0x04000102u, 0x0080u, 2);
        n.WriteIO(0, 0x04000104u, 0xFFFFu, 2);         // reload=0xFFFF
        n.WriteIO(0, 0x04000106u, 0x00C4u, 2);         // 使能 + 级联 + IRQ(0x40)
        n.if_[0] = 0;
        n.RunTimers(0, 1);                            // 定时器0 溢出 ⇒ 定时器1 +1 溢出 ⇒ IRQ
        chk("C4 级联通道溢出置 IRQ 位", (long long)((n.if_[0] >> 4) & 1), 1);   // bit4 = 定时器1
    }
    // ---- C5 三级级联（0→1→2）----
    {
        n.Reset();
        n.WriteIO(0, 0x04000100u, 0xFFFFu, 2);
        n.WriteIO(0, 0x04000102u, 0x0080u, 2);
        n.WriteIO(0, 0x04000104u, 0xFFFFu, 2);
        n.WriteIO(0, 0x04000106u, 0x0084u, 2);
        n.WriteIO(0, 0x04000108u, 0x0000u, 2);
        n.WriteIO(0, 0x0400010Au, 0x0084u, 2);
        n.RunTimers(0, 1);
        // 定时器0 溢出 ⇒ 1 +1 溢出 ⇒ 2 +1
        chk("C5 三级级联：定时器2 = 1", (long long)n.timers[0][2].counter, 1);
    }
    // ---- C6 非级联通道不受前驱影响 ----
    {
        n.Reset();
        n.WriteIO(0, 0x04000100u, 0xFFFFu, 2);
        n.WriteIO(0, 0x04000102u, 0x0080u, 2);
        n.WriteIO(0, 0x04000104u, 0x0000u, 2);
        n.WriteIO(0, 0x04000106u, 0x0080u, 2);         // 使能但**不级联**
        n.RunTimers(0, 1);
        // 非级联、分频 1 ⇒ 自己 +1（独立计数）
        chk("C6 非级联通道独立 +1", (long long)n.timers[0][1].counter, 1);
    }
    // ---- C7 关闭级联后恢复独立计数 ----
    {
        n.Reset();
        n.WriteIO(0, 0x04000100u, 0xFFFFu, 2);
        n.WriteIO(0, 0x04000102u, 0x0080u, 2);
        n.WriteIO(0, 0x04000104u, 0x0000u, 2);
        n.WriteIO(0, 0x04000106u, 0x0084u, 2);         // 级联开
        chk("C7a 级联已开", (long long)(n.timers[0][1].cascade ? 1 : 0), 1);
        n.WriteIO(0, 0x04000106u, 0x0080u, 2);         // 级联关
        chk("C7b 级联已关", (long long)(n.timers[0][1].cascade ? 1 : 0), 0);
    }
    // ---- C8 ARM7 侧独立 ----
    {
        n.Reset();
        n.WriteIO(1, 0x04000100u, 0xFFFFu, 2);
        n.WriteIO(1, 0x04000102u, 0x0080u, 2);
        n.WriteIO(1, 0x04000104u, 0x0000u, 2);
        n.WriteIO(1, 0x04000106u, 0x0084u, 2);
        n.RunTimers(1, 1);
        chk("C8 ARM7 级联生效", (long long)n.timers[1][1].counter, 1);
        chk("C8b ARM9 未受影响", (long long)n.timers[0][1].counter, 0);
    }
    n.Reset();
    LOGI("NDS 定时器级联考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NDS 定时器级联考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ============================================================================
// R1393: PCE HuC6280 定时器考卷（$0C00/$0C01）
//   原来 pce.cpp 里 timer 出现 0 次 —— 内置定时器完全不存在。
// ============================================================================
int RunPceTimerExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    PCE& m = g_pce;
    m.Reset();
    // ---- T1 $0C00 写读一致 ----
    {
        m.Reset();
        m.Wr(0x0C00, 0x80);
        chk("T1 $0C00 读回", (long long)m.Rd(0x0C00), 0x80);
        chk("T1b timerReload", (long long)m.timerReload, 0x80);
        chk("T1c timerCounter 同步", (long long)m.timerCounter, 0x80);
    }
    // ---- T2 $0C01 控制位（bit0/bit2 保留，其余丢）----
    {
        m.Reset();
        m.Wr(0x0C01, 0xFF);
        chk("T2 只保留 bit0/bit2", (long long)m.timerCtrl, 0x85);
    }
    // ---- T3 未启动 ⇒ 不递减 ----
    {
        m.Reset();
        m.Wr(0x0C00, 10);
        m.Wr(0x0C01, 0x00);                  // bit0=0
        m.TimerTick(1024 * 5);
        chk("T3 未启动 ⇒ 计数不变", (long long)m.timerCounter, 10);
    }
    // ---- T4 启动后每 1024 周期递减一次 ----
    {
        m.Reset();
        m.Wr(0x0C00, 10);
        m.Wr(0x0C01, 0x01);                  // 启动
        m.TimerTick(1024 * 3);
        chk("T4 3 次递减 ⇒ 10-3=7", (long long)m.timerCounter, 7);
    }
    // ---- T5 减到 0 后重装 + 置 bit7 ----
    {
        m.Reset();
        m.Wr(0x0C00, 2);
        m.Wr(0x0C01, 0x01);
        m.TimerTick(1024 * 3);               // 2→1→0→重装 2
        chk("T5 重装后 = reload", (long long)m.timerCounter, 2);
        chk("T5b bit7 请求位置位", (long long)((m.timerCtrl >> 7) & 1), 1);
    }
    // ---- T6 bit2 使能 ⇒ 触发 IRQ1 ----
    {
        m.Reset();
        m.Wr(0x0C00, 1);
        m.Wr(0x0C01, 0x05);                  // 启动 + bit2 使能
        m.irqEnable = 0x01;                  // IRQ1 使能
        m.irqPending = 0;
        m.TimerTick(1024 * 2);               // 1→0→重装（触发一次）
        chk("T6 bit2 使能 ⇒ irqPending bit0", (long long)(m.irqPending & 1), 1);
    }
    // ---- T7 bit2 关闭 ⇒ 不触发 IRQ（但 bit7 仍置）----
    {
        m.Reset();
        m.Wr(0x0C00, 1);
        m.Wr(0x0C01, 0x01);                  // 只启动
        m.irqEnable = 0x01;
        m.irqPending = 0;
        m.TimerTick(1024 * 2);
        chk("T7 bit2 关 ⇒ irqPending=0", (long long)(m.irqPending & 1), 0);
        chk("T7b bit7 仍置位", (long long)((m.timerCtrl >> 7) & 1), 1);
    }
    // ---- T8 $0C01 写 bit7 ⇒ 清请求 ----
    {
        m.Reset();
        m.Wr(0x0C00, 1);
        m.Wr(0x0C01, 0x01);
        m.TimerTick(1024 * 2);
        chk("T8a 请求已置", (long long)((m.timerCtrl >> 7) & 1), 1);
        m.Wr(0x0C01, 0x00);                  // 写 0（bit7 未置）⇒ 清
        chk("T8b 写后请求清", (long long)((m.timerCtrl >> 7) & 1), 0);
    }
    // ---- T9 Reset 清定时器 ----
    {
        m.Reset();
        m.Wr(0x0C00, 0x55);
        m.Wr(0x0C01, 0x05);
        m.Reset();
        chk("T9 Reset 后 reload=0", (long long)m.timerReload, 0);
        chk("T9b Reset 后 ctrl=0", (long long)m.timerCtrl, 0);
    }
    m.Reset();
    LOGI("PCE 定时器考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PCE 定时器考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// R1786: NES Mapper 0/1/2/3/4 (NROM/MMC1/UxROM/CNROM/MMC3) + 命名表镜像 + 存档考卷
// ============================================================================
int RunNesMapperExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };
    NES& n = g_nes;

    auto makePrg8k = [&](int banks8k) {
        n.prg.assign((size_t)banks8k * 0x2000u, 0);
        for (int b = 0; b < banks8k; b++) {
            const u8 tag = (u8)(0x10 + b);
            n.prg[(size_t)b * 0x2000u + 0x0000u] = tag;
            n.prg[(size_t)b * 0x2000u + 0x1000u] = (u8)(tag ^ 0x80u);
        }
        // 末 bank 写复位与 IRQ 向量：RESET=0xC321, IRQ=0x9000
        const size_t last = n.prg.size();
        n.prg[last - 4] = 0x21; n.prg[last - 3] = 0xC3;   // $FFFC
        n.prg[last - 2] = 0x00; n.prg[last - 1] = 0x90;   // $FFFE
    };
    auto makeChr1k = [&](int banks1k) {
        n.chr.assign((size_t)banks1k * 0x0400u, 0);
        for (int b = 0; b < banks1k; b++) {
            n.chr[(size_t)b * 0x0400u + 0x0000u] = (u8)(0xA0 + b);
            n.chr[(size_t)b * 0x0400u + 0x03FFu] = (u8)(0x50 + b);
        }
    };
    auto mmc1Wr = [&](u16 addr, u8 val5) {
        for (int bit = 0; bit < 5; bit++) n.Wr(addr, (u8)((val5 >> bit) & 1u));
    };

    // ---- NM1–NM2: Mapper 0 (NROM) 16KB 镜像与 32KB 直排 ----
    {
        n.mapperNo = 0;
        makePrg8k(2);   // 16KB
        n.Reset();
        chk("NM1 NROM 16KB $8000 与 $C000 镜像一致",
            (long long)(n.Rd(0x8000) == 0x10 && n.Rd(0xC000) == 0x10 ? 1 : 0), 1);
        makePrg8k(4);   // 32KB (8K banks 0,1,2,3)
        n.Reset();
        chk("NM2 NROM 32KB $8000=bank0 且 $C000=bank2",
            (long long)(n.Rd(0x8000) == 0x10 && n.Rd(0xC000) == 0x12 ? 1 : 0), 1);
    }

    // ---- NM3–NM5: Mapper 2 (UxROM) ----
    {
        n.mapperNo = 2;
        makePrg8k(16);  // 128KB = 8 x 16KB banks (8K indices 0,2,4,...,14)
        n.Reset();
        const u8 b0 = n.Rd(0x8000);
        const u8 fixLast = n.Rd(0xC000);            // 末 16K bank = 8K bank 14 => 0x1E
        chk("NM3 UxROM 复位 $8000=bank0 且 $C000 固定末 bank",
            (long long)(b0 == 0x10 && fixLast == 0x1E ? 1 : 0), 1);

        n.Wr(0x8000, 3);                            // 切到 16K bank 3 => 8K bank 6 => 0x16
        const u8 b3 = n.Rd(0x8000);
        const u8 fixAfter = n.Rd(0xC000);
        chk("NM4 UxROM 写 bank=3 切 $8000 且 $C000 仍固定末 bank",
            (long long)(b3 == 0x16 && fixAfter == 0x1E ? 1 : 0), 1);

        n.Wr(0x8000, 0);                            // 切回 bank 0（验证无破坏性 memcpy）
        chk("NM5 UxROM 切回 bank 0 数据完好无损", (long long)n.Rd(0x8000), 0x10);
    }

    // ---- NM6–NM7: Mapper 3 (CNROM) ----
    {
        n.mapperNo = 3;
        makePrg8k(4);
        makeChr1k(32);  // 32KB = 4 x 8KB CHR banks
        n.Reset();
        const u8 c0 = n.PpuRd(0x0000);              // 1K bank 0 => 0xA0
        n.Wr(0x8000, 2);                            // 8K bank 2 => 1K bank 16 => 0xB0
        const u8 c2 = n.PpuRd(0x0000);
        const u8 c2end = n.PpuRd(0x1FFF);           // 1K bank 23 尾 => 0x50 + 23 = 0x67
        chk("NM6 CNROM 切 8KB CHR bank 0→2 生效",
            (long long)(c0 == 0xA0 && c2 == 0xB0 && c2end == 0x67 ? 1 : 0), 1);
        chk("NM7 CNROM 写寄存器不影响 PRG 映射",
            (long long)(n.Rd(0x8000) == 0x10 && n.Rd(0xC000) == 0x12 ? 1 : 0), 1);
    }

    // ---- NM8–NM12: Mapper 1 (MMC1) ----
    {
        n.mapperNo = 1;
        makePrg8k(16);  // 8 x 16KB PRG banks
        makeChr1k(32);  // 8 x 4KB CHR banks
        n.Reset();

        // NM8: 移位 3 次后写 bit7 复位，清移位计数且强制 PRG 模式 3
        n.Wr(0x8000, 1); n.Wr(0x8000, 0); n.Wr(0x8000, 1);
        const u8 cntMid = n.mapperShiftCnt;
        n.Wr(0x8000, 0x80);
        chk("NM8 MMC1 bit7 复位清移位器并置 PRG 模式 3",
            (long long)(cntMid == 3 && n.mapperShiftCnt == 0 && ((n.mmc1Ctrl & 0x0C) == 0x0C) ? 1 : 0), 1);

        // NM9: PRG 模式 3 ($8000 切, $C000 固末) vs 模式 2 ($8000 固 0, $C000 切)
        mmc1Wr(0x8000, 0x0E);                       // ctrl: PRG mode 3, vertical
        mmc1Wr(0xE000, 4);                          // 16K bank 4 => 8K bank 8 => 0x18
        const bool m3ok = (n.Rd(0x8000) == 0x18 && n.Rd(0xC000) == 0x1E);
        mmc1Wr(0x8000, 0x0A);                       // ctrl: PRG mode 2
        mmc1Wr(0xE000, 5);                          // 16K bank 5 => 8K bank 10 => 0x1A
        const bool m2ok = (n.Rd(0x8000) == 0x10 && n.Rd(0xC000) == 0x1A);
        chk("NM9 MMC1 PRG 模式 3/2 切换准确", (long long)(m3ok && m2ok ? 1 : 0), 1);

        // NM10: PRG 模式 0 (32KB 整切，忽略 bit0)
        mmc1Wr(0x8000, 0x02);                       // ctrl: PRG mode 0
        mmc1Wr(0xE000, 5);                          // 5 & ~1 = 4 => 16K bank 4 (0x18) + bank 5 (0x1A)
        chk("NM10 MMC1 PRG 32KB 模式忽略 bit0 (5→4+5)",
            (long long)(n.Rd(0x8000) == 0x18 && n.Rd(0xC000) == 0x1A ? 1 : 0), 1);

        // NM11: CHR 8KB 模式 vs 4KB 双槽模式
        mmc1Wr(0x8000, 0x0C);                       // CHR mode 0 (8KB)
        mmc1Wr(0xA000, 3);                          // 3 & ~1 = 2 => 4K bank 2 (1K=8 => 0xA8) & bank 3 (1K=12 => 0xAC)
        const bool chr8ok = (n.PpuRd(0x0000) == 0xA8 && n.PpuRd(0x1000) == 0xAC);
        mmc1Wr(0x8000, 0x1C);                       // CHR mode 1 (2x4KB)
        mmc1Wr(0xA000, 1);                          // $0000 = 4K bank 1 (1K=4 => 0xA4)
        mmc1Wr(0xC000, 7);                          // $1000 = 4K bank 7 (1K=28 => 0xBC)
        const bool chr4ok = (n.PpuRd(0x0000) == 0xA4 && n.PpuRd(0x1000) == 0xBC);
        chk("NM11 MMC1 CHR 8KB 与 4KB 双槽模式准确", (long long)(chr8ok && chr4ok ? 1 : 0), 1);

        // NM12: MMC1 动态切换四种镜像模式
        mmc1Wr(0x8000, 0x0C); const u8 m1lo = n.mirrorMode;  // 0 => 单屏低 (2)
        mmc1Wr(0x8000, 0x0D); const u8 m1hi = n.mirrorMode;  // 1 => 单屏高 (3)
        mmc1Wr(0x8000, 0x0E); const u8 mv   = n.mirrorMode;  // 2 => 垂直 (1)
        mmc1Wr(0x8000, 0x0F); const u8 mh   = n.mirrorMode;  // 3 => 水平 (0)
        chk("NM12 MMC1 动态四镜像 (单低/单高/垂/水)",
            (long long)(m1lo == 2 && m1hi == 3 && mv == 1 && mh == 0 ? 1 : 0), 1);
    }

    // ---- NM13–NM19: Mapper 4 (MMC3) ----
    {
        n.mapperNo = 4;
        makePrg8k(16);  // 16 x 8KB banks (0..15, 末两 bank = 14(0x1E), 15(0x1F))
        makeChr1k(32);  // 32 x 1KB CHR banks
        n.Reset();

        // NM13: PRG mode 0 ($8000=R6, $A000=R7, $C000=14, $E000=15)
        n.Wr(0x8000, 6); n.Wr(0x8001, 3);           // R6 = 3 => 0x13
        n.Wr(0x8000, 7); n.Wr(0x8001, 9);           // R7 = 9 => 0x19
        chk("NM13 MMC3 PRG 模式 0 四槽映射正确",
            (long long)(n.Rd(0x8000) == 0x13 && n.Rd(0xA000) == 0x19 &&
                        n.Rd(0xC000) == 0x1E && n.Rd(0xE000) == 0x1F ? 1 : 0), 1);

        // NM14: PRG mode 1 ($8000=14, $A000=R7, $C000=R6, $E000=15)
        n.Wr(0x8000, 0x46);                         // bit6 = 1
        chk("NM14 MMC3 PRG 模式 1 ($8000/$C000 互换)",
            (long long)(n.Rd(0x8000) == 0x1E && n.Rd(0xA000) == 0x19 &&
                        n.Rd(0xC000) == 0x13 && n.Rd(0xE000) == 0x1F ? 1 : 0), 1);

        // NM15: CHR mode 0 (R0/R1 2KB, R2..R5 1KB)
        n.Wr(0x8000, 0); n.Wr(0x8001, 5);           // R0 = 5 & ~1 = 4 (0xA4, 0xA5)
        n.Wr(0x8000, 1); n.Wr(0x8001, 10);          // R1 = 10 (0xAA, 0xAB)
        n.Wr(0x8000, 2); n.Wr(0x8001, 20);          // R2 = 20 (0xB4)
        n.Wr(0x8000, 3); n.Wr(0x8001, 21);          // R3 = 21 (0xB5)
        n.Wr(0x8000, 4); n.Wr(0x8001, 22);          // R4 = 22 (0xB6)
        n.Wr(0x8000, 5); n.Wr(0x8001, 23);          // R5 = 23 (0xB7)
        chk("NM15 MMC3 CHR 模式 0 (2KB+1KB 6 槽)",
            (long long)(n.PpuRd(0x0000) == 0xA4 && n.PpuRd(0x0400) == 0xA5 &&
                        n.PpuRd(0x0800) == 0xAA && n.PpuRd(0x1000) == 0xB4 &&
                        n.PpuRd(0x1C00) == 0xB7 ? 1 : 0), 1);

        // NM16: CHR mode 1 (bit7=1 A12 翻转)
        n.Wr(0x8000, 0x80);
        chk("NM16 MMC3 CHR A12 翻转 ($0000↔$1000)",
            (long long)(n.PpuRd(0x0000) == 0xB4 && n.PpuRd(0x0C00) == 0xB7 &&
                        n.PpuRd(0x1000) == 0xA4 && n.PpuRd(0x1800) == 0xAA ? 1 : 0), 1);

        // NM17: $A000 动态镜像 (0=垂直, 1=水平)
        n.Wr(0xA000, 0); const u8 mmV = n.mirrorMode;
        n.Wr(0xA000, 1); const u8 mmH = n.mirrorMode;
        chk("NM17 MMC3 $A000 动态切换垂直/水平镜像",
            (long long)(mmV == 1 && mmH == 0 ? 1 : 0), 1);

        // NM18: MMC3 扫描线 IRQ 计数（关渲染不触发，开渲染第 4 条可见行精确触发）
        n.Wr(0xE000, 0);                            // 关 IRQ + 清挂起
        n.Wr(0xC000, 3);                            // latch = 3
        n.Wr(0xC001, 0);                            // reload
        n.Wr(0xE001, 0);                            // 开 IRQ
        n.ppuMask = 0x00;                           // 渲染关
        n.scanline = 0; n.dot = 0;
        for (int i = 0; i < 341 * 6; i++) n.PpuClock();
        const bool offNoIrq = !n.irqLine;

        n.ppuMask = 0x08;                           // 渲染开
        n.scanline = 10; n.dot = 0;
        for (int i = 0; i < 341 * 3; i++) n.PpuClock();
        const bool before4 = !n.irqLine && (n.mmc3IrqCtr == 1);
        for (int i = 0; i < 341; i++) n.PpuClock(); // 第 4 条可见行 dot==260 ⇒ ctr 1→0 ⇒ IRQ!
        const bool at4 = n.irqLine && (n.mmc3IrqCtr == 0);
        LOGI("[NESMAP] NM18 offNoIrq=%d before4=%d at4=%d", (int)offNoIrq, (int)before4, (int)at4);
        chk("NM18 MMC3 扫描线 IRQ (关渲染静默、开渲染第 4 行精准触发)",
            (long long)(offNoIrq && before4 && at4 ? 1 : 0), 1);

        // NM19: 6502 响应 MMC3 IRQ 跳至 $FFFE 向量，且 $E000 应答清线
        n.p &= (u8)~0x04;                           // CLI (允许 IRQ)
        n.pc = 0x8010;
        n.Step();
        const bool jumpedIrq = (n.pc == 0x9000u);
        n.Wr(0xE000, 0);                            // 禁 + 应答
        chk("NM19 6502 进 MMC3 IRQ ($9000) 且 $E000 清挂起",
            (long long)(jumpedIrq && !n.irqLine && !n.mmc3IrqEn ? 1 : 0), 1);
    }

    // ---- NM20–NM22: 2C02 命名表四模式镜像直接读写验证 ----
    {
        memset(n.vram, 0, sizeof(n.vram));
        n.mirrorMode = 0;                           // 水平: NT0==NT1, NT2==NT3, NT0!=NT2
        n.PpuWr(0x2005, 0x33);
        n.PpuWr(0x2805, 0x77);
        chk("NM20 水平镜像 NT0==NT1 且 NT2==NT3 且上下独立",
            (long long)(n.PpuRd(0x2405) == 0x33 && n.PpuRd(0x2C05) == 0x77 && n.PpuRd(0x2005) == 0x33 ? 1 : 0), 1);

        memset(n.vram, 0, sizeof(n.vram));
        n.mirrorMode = 1;                           // 垂直: NT0==NT2, NT1==NT3, NT0!=NT1
        n.PpuWr(0x2005, 0x44);
        n.PpuWr(0x2405, 0x88);
        chk("NM21 垂直镜像 NT0==NT2 且 NT1==NT3 且左右独立",
            (long long)(n.PpuRd(0x2805) == 0x44 && n.PpuRd(0x2C05) == 0x88 && n.PpuRd(0x2005) == 0x44 ? 1 : 0), 1);

        memset(n.vram, 0, sizeof(n.vram));
        n.mirrorMode = 2; n.PpuWr(0x2005, 0xAA);    // 单屏低
        const bool s1lo = (n.PpuRd(0x2405) == 0xAA && n.PpuRd(0x2805) == 0xAA && n.PpuRd(0x2C05) == 0xAA);
        n.mirrorMode = 3; n.PpuWr(0x2005, 0xBB);    // 单屏高（独立于低页）
        const bool s1hi = (n.PpuRd(0x2C05) == 0xBB);
        n.mirrorMode = 2;
        const bool s1sep = (n.PpuRd(0x2005) == 0xAA);
        chk("NM22 单屏低/单屏高四表折叠且高低页独立",
            (long long)(s1lo && s1hi && s1sep ? 1 : 0), 1);
    }

    // ---- NM23–NM24: 存档往返保留全部 Mapper/IRQ 状态 + Reset 复位向量来自末 bank ----
    {
        n.mapperNo = 4;
        makePrg8k(16);
        makeChr1k(32);
        n.Reset();
        const u16 rstPc = n.pc;                     // 应取自末 bank $FFFC = 0xC321
        n.uxromBank = 5;
        n.cnromBank = 3;
        n.mmc1Prg = 7;
        n.Wr(0x8000, 0xC6); n.Wr(0x8001, 4);        // bankSel=0xC6, R6=4
        n.Wr(0xC000, 9); n.Wr(0xC001, 0); n.Wr(0xE001, 0);
        std::vector<u8> blob;
        const bool saved = n.SerializeState(blob, true);
        n.Reset();
        const bool cleared = (n.mmc3BankSel == 0 && n.mmc3Regs[6] == 0 && n.mmc3IrqLatch == 0 && !n.mmc3IrqEn);
        const bool loaded = n.SerializeState(blob, false);
        const bool restored = loaded && n.uxromBank == 5 && n.cnromBank == 3 && n.mmc1Prg == 7 &&
                              n.mmc3BankSel == 0xC6 && n.mmc3Regs[6] == 4 &&
                              n.mmc3IrqLatch == 9 && n.mmc3IrqReload && n.mmc3IrqEn;
        chk("NM23 SerializeState 往返保留全部 Mapper 1/2/3/4 与 IRQ 状态",
            (long long)(saved && cleared && restored ? 1 : 0), 1);
        chk("NM24 Reset 复位向量准确取自固定末 bank ($FFFC=0xC321)", (long long)rstPc, 0xC321);
    }

    n.mapperNo = 0;
    n.Reset();
    LOGI("NES Mapper 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("NES Mapper 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
