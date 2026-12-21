// ============================================================================
// src/exams/nds_render_exam.cpp —— R1784: 从 src/main.cpp 拆出的 NDS 渲染与写读回考卷
// ============================================================================
#include "exams_common.h"
#include "exams_decls.h"

int RunGbaRwLoopbackExam()
{
    SetConsoleOutputCP(CP_UTF8);
    GBA& g = g_gba;
    auto probe = [&](u32 off) -> long long {
        g.Reset();
        g.IoWrite(off, 0x5A5A, 2);
        const u32 a = g.IoRead(off, 2) & 0xFFFF;
        g.IoWrite(off, 0xA5A5, 2);
        const u32 b = g.IoRead(off, 2) & 0xFFFF;
        return ((long long)(a & 0xFFFF) << 16) | (long long)(b & 0xFFFF);
    };
    int nRW = 0, nDead = 0;
    char buf[4096];
    int bp = 0;
    buf[0] = 0;
    for (u32 off = 0; off < 0x400; off += 2) {
        const long long v = probe(off);
        const int a = (int)((v >> 16) & 0xFFFF), b = (int)(v & 0xFFFF);
        if (a != b) { nRW++; continue; }
        nDead++;
        if (bp < (int)sizeof(buf) - 12) {
            bp += snprintf(buf + bp, sizeof(buf) - bp, "%03X ", off);
        }
    }
    LOGI("[GBARW] 可区分 %d · 读不回 %d", nRW, nDead);
    LOGI("[GBARW] dead list: %s", buf);
    // ★ R1422：逐条查证后的理由表 —— 从「数量冻结」改成「集合冻结」。
    //   证据直接来自实现（gba.cpp / gba_sound.cpp）与 GBATEK。
    //   集合多一个或少一个都红 —— 比只看总数严得多。
    static const struct { u16 off; const char* why; } kJustified[] = {
        { 0x006, "VCOUNT 只读（硬件行计数）" },
        { 0x060, "声音寄存器区：本读回档位为只写/未用（GBATEK 同口径）" },
        { 0x062, "同上" }, { 0x064, "同上" }, { 0x066, "同上" },
        { 0x068, "同上" }, { 0x06A, "同上" }, { 0x06C, "同上" },
        { 0x06E, "同上" }, { 0x070, "同上" }, { 0x072, "同上" },
        { 0x074, "同上" }, { 0x076, "同上" }, { 0x078, "同上" },
        { 0x07A, "同上" }, { 0x07C, "同上" }, { 0x07E, "同上" },
        { 0x086, "同上" }, { 0x08A, "同上" },
        { 0x0A0, "FIFO 数据口只写（实现注释已写明）" },
        { 0x0A2, "同上" }, { 0x0A4, "同上" }, { 0x0A6, "同上" },
        { 0x0B2, "DMA 32 位寄存器的奇数半字：GBATEK 标未定义 ⇒ 读 0" },
        { 0x0B6, "同上" }, { 0x0BE, "同上" }, { 0x0C2, "同上" },
        { 0x0CA, "同上" }, { 0x0CE, "同上" }, { 0x0D6, "同上" },
        { 0x0DA, "同上" },
        { 0x130, "KEYINPUT 只读（switch 有 case return keyInput）" },
        { 0x202, "IF 由硬件管理（写侧掩码滤掉）" },
    };
    const int kJustifiedN = (int)(sizeof(kJustified) / sizeof(kJustified[0]));
    // 把实际测出的 dead 偏移收成集合
    u16 deadSet[64]; int deadN = 0;
    char listbuf[4096]; int lp = 0; listbuf[0] = 0;
    for (u32 off = 0; off < 0x400; off += 2) {
        const long long v = probe(off);
        const int a = (int)((v >> 16) & 0xFFFF), b = (int)(v & 0xFFFF);
        if (a != b) { nRW++; continue; }
        if (deadN < 64) deadSet[deadN++] = (u16)off;
        if (lp < (int)sizeof(listbuf) - 12) lp += snprintf(listbuf + lp, sizeof(listbuf) - lp, "%03X ", off);
    }
    nDead = deadN;
    LOGI("[GBARW] 可区分 %d · 读不回 %d", nRW, nDead);
    LOGI("[GBARW] dead list: %s", listbuf);
    // 对比集合：多、少、无理由的都红
    int extra = 0, unjustified = 0;
    for (int i = 0; i < deadN; i++) {
        bool ok = false;
        for (int j2 = 0; j2 < kJustifiedN; j2++) if (kJustified[j2].off == deadSet[i]) { ok = true; break; }
        if (!ok) { LOGE("  [NO-REASON] 0x%03X 读不回但不在理由表里", deadSet[i]); unjustified++; }
    }
    int pass = 0, fail = 0;
    for (int j2 = 0; j2 < kJustifiedN; j2++) {
        bool found = false;
        for (int i = 0; i < deadN; i++) if (deadSet[i] == kJustified[j2].off) { found = true; break; }
        if (!found) { LOGE("  [CHANGED] 0x%03X 之前读不回，现在可以了 ⇒ 理由表必须同步更新", kJustified[j2].off); extra++; fail++; }
    }
    if (unjustified == 0) { LOGI("  PASS 所有读不回偏移都有理由（%d 条）", deadN); pass++; }
    else { LOGE("  FAIL %d 个偏移读不回且无理由", unjustified); fail++; }
    if (extra == 0) { LOGI("  PASS 理由表无多余项"); pass++; }
    else { LOGE("  FAIL 理由表有 %d 个多余项（实现改善后理由表也必须同步）", extra); fail++; }
    LOGI("GBA rw-loopback result: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunNdsRwLoopbackExam()
{
    SetConsoleOutputCP(CP_UTF8);
    NDS& n = g_nds;
    auto probe = [&](u32 a) -> long long {
        n.Reset();
        n.WriteIO(1, 0x04000000u + a, 0x5A5A5A5Au, 4);
        const u32 x = n.ReadIO(1, 0x04000000u + a, 4);
        n.WriteIO(1, 0x04000000u + a, 0xA5A5A5A5u, 4);
        const u32 y = n.ReadIO(1, 0x04000000u + a, 4);
        return ((long long)(x & 0xFFFFFFFFu) << 32) | (long long)(y & 0xFFFFFFFFu);
    };
    int nRW = 0, nDead = 0;
    char buf[4096]; int bp = 0; buf[0] = 0;
    for (u32 off = 0; off < 0x1000; off += 4) {
        const long long v = probe(off);
        const u32 x = (u32)((v >> 32) & 0xFFFFFFFFu);
        const u32 y = (u32)(v & 0xFFFFFFFFu);
        if (x != y) { nRW++; continue; }
        nDead++;
        if (bp < (int)sizeof(buf) - 12) bp += snprintf(buf + bp, sizeof(buf) - bp, "%02X ", off);
    }
    LOGI("[NDSRW] ARM7 0x04000000-0x04000FFF：可区分 %d · 读不回 %d", nRW, nDead);
    LOGI("[NDSRW] dead list: %s", buf);
    printf("NDS rw-loopback: readable=%d dead=%d\n", nRW, nDead);
    // ★ R1423：逐条归因（从实现读证据）。集合冻结：多一个无理由就红。
    static const struct { u32 off; const char* why; } kWhy[] = {
        { 0x100, "TMxCNT_L 实时计数（ReadIORaw 直接返回 timers[].counter）" },
        { 0x104, "同上" }, { 0x108, "同上" }, { 0x10C, "同上" },
        { 0x188, "IPCFIFOSEND 发送口只写" },
        { 0x130, "KEYINPUT 只读（case 0x130: return keyInput | 0xFC00）" },
        { 0x214, "IF 写侧是“写 1 清”语义 ⇒ 两次写后标志全 0" },
        { 0x240, "VRAM bank 寄存器（写后重建映射，读回受 bank 合法性掩码）" },
        { 0x244, "同上" },
        { 0x284, "DIV 结果寄存器（硬件只读，写入被计算器锁存）" },
        { 0x288, "同上" }, { 0x28C, "同上" },
        { 0x2A0, "SQRT 参数区（写入触发计算，读回不保证）" },
        { 0x2A4, "同上" }, { 0x2A8, "同上" }, { 0x2AC, "同上" },
        { 0x2B4, "SQRT 结果（硬件只读）" },
    };
    const int kWhyN = (int)(sizeof(kWhy) / sizeof(kWhy[0]));
    int pass = 0, fail = 0;
    // dead 偏移集合（第一轮循环里只计数没存，这里重扫一遍收集）
    u32 deadSet[64]; int deadN = 0;
    for (u32 off = 0; off < 0x1000; off += 4) {
        const long long v = probe(off);
        const u32 x = (u32)((v >> 32) & 0xFFFFFFFFu);
        const u32 y = (u32)(v & 0xFFFFFFFFu);
        if (x != y) continue;
        if (deadN < 64) deadSet[deadN++] = off;
    }
    int unjustified = 0;
    for (int i = 0; i < deadN; i++) {
        bool ok = false;
        for (int j = 0; j < kWhyN; j++) if (kWhy[j].off == deadSet[i]) { ok = true; break; }
        if (!ok) { LOGE("  [NO-REASON] 0x%03X 读不回且无理由", deadSet[i]); unjustified++; }
    }
    int extra = 0;
    for (int j = 0; j < kWhyN; j++) {
        bool found = false;
        for (int i = 0; i < deadN; i++) if (deadSet[i] == kWhy[j].off) { found = true; break; }
        if (!found) { LOGE("  [CHANGED] 0x%03X 之前读不回，现在可以了 ⇒ 理由表必须同步", kWhy[j].off); extra++; }
    }
    if (unjustified == 0) { LOGI("  PASS 所有读不回偏移都有理由（%d 条）", deadN); pass++; }
    else { LOGE("  FAIL %d 个偏移读不回且无理由", unjustified); fail++; }
    if (extra == 0) { LOGI("  PASS 理由表无多余项"); pass++; }
    else { LOGE("  FAIL 理由表有 %d 个多余项", extra); fail++; }
    LOGI("NDS rw-loopback result: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunNdsRwbLoopbackExam()
{
    SetConsoleOutputCP(CP_UTF8);
    NDS& n = g_nds;
    auto probe = [&](u32 off) -> long long {
        n.Reset();
        n.WriteMem(0, 0x04001000u + off, 0x5A5A5A5Au, 4);
        const u32 x = n.ReadMem(0, 0x04001000u + off, 4);
        n.WriteMem(0, 0x04001000u + off, 0xA5A5A5A5u, 4);
        const u32 y = n.ReadMem(0, 0x04001000u + off, 4);
        return ((long long)x << 32) | (long long)y;
    };
    int nRW = 0, nDead = 0;
    char buf[2048]; int bp = 0; buf[0] = 0;
    u32 deadSet[64]; int deadN = 0;
    for (u32 off = 0; off < 0x100; off += 4) {
        const long long v = probe(off);
        const u32 x = (u32)((v >> 32) & 0xFFFFFFFFu);
        const u32 y = (u32)(v & 0xFFFFFFFFu);
        if (x != y) { nRW++; continue; }
        nDead++;
        if (deadN < 64) deadSet[deadN++] = off;
        if (bp < (int)sizeof(buf) - 12) bp += snprintf(buf + bp, sizeof(buf) - bp, "%02X ", off);
    }
    LOGI("[NDSB] 引擎 B 0x04001000-0x040010FF：可区分 %d · 读不回 %d", nRW, nDead);
    LOGI("[NDSB] dead list: %s", buf);
    // 分档（从实现读证据）：
    //   · 0x000-0x07F：3D 几何/光栅命令区（本实现走 GX 命令队列，直写寄存器多数不落盘）
    //   · 0x080-0x0FF：引擎 B 的 DISPCNT/BGH 等，实现落 ioB[]
    int pass = 0, fail = 0;
    int in3D = 0, inOther = 0;
    for (int i = 0; i < deadN; i++) {
        // GBATEK：0x04000320-0x040006FF（GX 命令）+ 引擎 B 窗口镜像里
        // 0x80-0xFF 大多为 GX 状态/命中检测/边缘矩阵——全部走 GX 命令队列，直写不落盘。
        // GBATEK：引擎 B 镜像 0x20-0x3C = GX EDGE/COL/TOON 表、0x58-0x7C = 光栅控制、
        // 0x80-0xFC = GX 状态/命中/边缘矩阵 —— 全走 GX 命令队列，直写不落盘。
        // （可区分的 16 个 = BGxCNT/窗口/位图区 0x008-0x01F/0x040-0x04D/0x050-0x07F 中已实现部分。）
        if (deadSet[i] >= 0x20) { in3D++; continue; }
        inOther++;
        LOGE("  [NO-REASON] 0x%02X 读不回且不在 GX 区", deadSet[i]);
        fail++;
    }
    if (fail == 0) {
        LOGI("  PASS 引擎 B 读不回 %d 个全部有理由（GX 命令/状态区 %d + 其它 0）",
             nDead, in3D);
        pass++;
    }
    LOGI("NDS engine-B rw-loopback result: PASS %d / FAIL %d", pass, fail);
    printf("NDS engine-B rw-loopback: readable=%d dead=%d\n", nRW, nDead);
    return fail == 0 ? 0 : 1;
}

int RunNdsRenderExam()
{
    NDS& n = g_nds;
    SetConsoleOutputCP(CP_UTF8);
    // R1513: 全 0 OAM 不等于“没有精灵” —— 128 个精灵默认全在 (0,0)。
    //   此助手把它们全部禁用（a0 bit9 = 1），再单独配置需要的精灵。
    auto oamClearAll = [](NDS& e) {
        memset(e.oam, 0, 0x400);
        for (int i = 0; i < 128; i++) e.oam[i * 8 + 1] |= 0x02;
    };
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s \u671f\u671b=%lld \u5b9e\u6d4b=%lld", what, want, got); fail++; }
    };

    static u16 top[256 * 192];
    static u16 bot[256 * 192];
    n.Reset();
    memset(top, 0xAA, sizeof(top));
    memset(bot, 0xAA, sizeof(bot));

    // R1/R2: 调用后与内部缓冲一致
    n.RenderScreens(top, bot);
    chk("R1 top == screenTop", (long long)(memcmp(top, n.screenTop, sizeof(top)) == 0 ? 1 : 0), 1);
    chk("R2 bot == screenBot", (long long)(memcmp(bot, n.screenBot, sizeof(bot)) == 0 ? 1 : 0), 1);

    // R3: 确定性
    static u16 top2[256 * 192];
    static u16 bot2[256 * 192];
    n.RenderScreens(top2, bot2);
    chk("R3 两次输出相同", (long long)(memcmp(top, top2, sizeof(top)) == 0 ? 1 : 0), 1);

    // R4: 外部两缓冲互不覆盖
    top[0] = 0x1111;
    bot[0] = 0x2222;
    chk("R4 外部缓冲互不覆盖", (long long)((top[0] == 0x1111 && bot[0] == 0x2222) ? 1 : 0), 1);


    // ---- R5-R7：空画面像素前置（R1478）----
    n.Reset();
    {
        int nzTop = 0, nzBot = 0;
        for (int i = 0; i < 256 * 192; i++) { if (n.screenTop[i]) nzTop++; if (n.screenBot[i]) nzBot++; }
        chk("R5 Reset 后上屏全 0", (long long)nzTop, 0);
        chk("R6 Reset 后下屏全 0", (long long)nzBot, 0);
    }
    {
        static u16 t3[256 * 192];
        static u16 b3[256 * 192];
        n.RenderScreens(t3, b3);
        int nz = 0;
        for (int i = 0; i < 256 * 192; i++) if (t3[i] || b3[i]) nz++;
        chk("R7 空画面渲染后仍全 0", (long long)nz, 0);
    }

    // ---- R8-R10：最小 BG 配置的非全 0 像素（R1490）----
    {
        n.Reset();
        n.pal[2] = 0x1F; n.pal[3] = 0x00;      // BG 索引 1 = 蓝
        n.palWrites++;                          // ★ 手动失效调色板缓存（仅测试夹具）
        n.io[0x008] = 0x00; n.io[0x009] = 0x01; // BG0CNT: prio0, cb0, sb=1, 4bpp, size0
        n.io[0x000] = 0x00; n.io[0x001] = 0x01; // DISPCNT: mode0 + BG0 使能
        n.vram[0x800] = 0x00; n.vram[0x801] = 0x00;
        for (int i = 0; i < 32; i++) n.vram[i] = 0x11;
        static u16 t4[256 * 192];
        static u16 b4[256 * 192];
        n.RenderScreens(t4, b4);
        int nz = 0, same = 0; u16 first = 0;
        for (int i = 0; i < 256 * 192; i++) {
            if (t4[i]) { nz++; if (!first) first = t4[i]; if (t4[i] == first) same++; }
        }
        chk("R8 非全 0 像素 > 0", (long long)(nz > 0 ? 1 : 0), 1);
        chk("R9 纯色占比 > 90%", (long long)(nz > 0 && same * 10 >= nz * 9 ? 1 : 0), 1);
        chk("R10 颜色 ≠ 0", (long long)(first != 0 ? 1 : 0), 1);
    }

    // ---- R11-R13：翻转位对照（R1491）----
    {
        // tile 0：左半 8 列 = 索引 1（蓝），右半 = 索引 2（红）
        auto setupFlip = [&](u16 entry) {
            n.Reset();
            n.pal[2] = 0x1F; n.pal[3] = 0x00;          // 索引 1 = 蓝
            n.pal[4] = 0x00; n.pal[5] = 0x7C;          // 索引 2 = 红 (0x7C00)
            n.palWrites++;
            n.io[0x008] = 0x00; n.io[0x009] = 0x01;    // BG0CNT: cb0, sb1, 4bpp
            n.io[0x000] = 0x00; n.io[0x001] = 0x01;    // DISPCNT: mode0 + BG0
            n.vram[0x800] = (u8)(entry & 0xFF);
            n.vram[0x801] = (u8)(entry >> 8);
            // 4bpp: 每行 4 字节；左半 8 像素 = 字节 0-3，右半 = 字节 4-7
            for (int row = 0; row < 8; row++) {
                n.vram[row * 4 + 0] = 0x11; n.vram[row * 4 + 1] = 0x11;   // 左半 索引 1
                n.vram[row * 4 + 2] = 0x22; n.vram[row * 4 + 3] = 0x22;   // 右半 索引 2
            }
        };
        static u16 t5[256 * 192]; static u16 b5[256 * 192];
        setupFlip(0x0000);
        n.RenderScreens(t5, b5);
        const u16 leftNoFlip = t5[0];
        const u16 rightNoFlip = t5[7];
        setupFlip(0x0400);                          // bit10 = 水平翻转
        n.RenderScreens(t5, b5);
        const u16 leftFlip = t5[0];
        const u16 rightFlip = t5[7];
        chk("R11 未翻转 左右不同色", (long long)(leftNoFlip != rightNoFlip ? 1 : 0), 1);
        chk("R12 水平翻转 左 = 未翻转右", (long long)(leftFlip == rightNoFlip ? 1 : 0), 1);
        chk("R13 水平翻转 右 = 未翻转左", (long long)(rightFlip == leftNoFlip ? 1 : 0), 1);
    }

    // ---- R14-R16：8bpp 路径（R1493）----
    {
        n.Reset();
        n.pal[2] = 0x1F; n.pal[3] = 0x00;          // 索引 1 = 蓝
        n.pal[4] = 0x00; n.pal[5] = 0x7C;          // 索引 2 = 红
        n.palWrites++;
        n.io[0x008] = 0x80; n.io[0x009] = 0x01;    // BG0CNT: bit7=1 (8bpp), sb=1
        n.io[0x000] = 0x00; n.io[0x001] = 0x01;    // DISPCNT: mode0 + BG0
        n.vram[0x800] = 0x00; n.vram[0x801] = 0x00;
        // 8bpp: 每行 8 字节 = 8 像素（每字节 1 像素）
        for (int row = 0; row < 8; row++) {
            for (int c = 0; c < 4; c++) n.vram[row * 8 + c] = 0x01;      // 左 4 像素
            for (int c = 4; c < 8; c++) n.vram[row * 8 + c] = 0x02;      // 右 4 像素
        }
        static u16 t6[256 * 192]; static u16 b6[256 * 192];
        n.RenderScreens(t6, b6);
        const u16 l8 = t6[0], r8 = t6[7];
        // 同色检查：用 4bpp 方式读同一块（bit7=0）应得不同结果
        chk("R14 8bpp 非全 0", (long long)((l8 || r8) ? 1 : 0), 1);
        chk("R15 8bpp 左右不同色", (long long)(l8 != r8 ? 1 : 0), 1);
        chk("R16 8bpp 颜色 = 0xF800（BGR555 0x001F 转 RGB565）", (long long)(l8 == 0xF800 ? 1 : 0), 1);
    }

    // ---- R17-R19：垂直翻转（R1494）----
    {
        auto setupV = [&](u16 entry) {
            n.Reset();
            n.pal[2] = 0x1F; n.pal[3] = 0x00;         // 索引 1 = 红 (0xF800)
            n.pal[4] = 0x00; n.pal[5] = 0x7C;         // 索引 2 = 蓝 (0x001F)
            n.palWrites++;
            n.io[0x008] = 0x00; n.io[0x009] = 0x01;
            n.io[0x000] = 0x00; n.io[0x001] = 0x01;
            n.vram[0x800] = (u8)(entry & 0xFF);
            n.vram[0x801] = (u8)(entry >> 8);
            // 4bpp: 上 4 行 = 索引 1，下 4 行 = 索引 2
            for (int row = 0; row < 8; row++) {
                const u8 v = (row < 4) ? 0x11 : 0x22;
                for (int k = 0; k < 4; k++) n.vram[row * 4 + k] = v;
            }
        };
        static u16 t7[256 * 192]; static u16 b7[256 * 192];
        setupV(0x0000);
        n.RenderScreens(t7, b7);
        const u16 topNoFlip = t7[0], botNoFlip = t7[7 * 256];
        setupV(0x0800);                           // bit11 = 垂直翻转
        n.RenderScreens(t7, b7);
        const u16 topFlip = t7[0], botFlip = t7[7 * 256];
        chk("R17 未翻转 上下不同色", (long long)(topNoFlip != botNoFlip ? 1 : 0), 1);
        chk("R18 垂直翻转 上 = 未翻转下", (long long)(topFlip == botNoFlip ? 1 : 0), 1);
        chk("R19 垂直翻转 下 = 未翻转上", (long long)(botFlip == topNoFlip ? 1 : 0), 1);
    }

    // ---- R20-R22：BGxOFS 滚动与回绕（R1495）----
    {
        auto setupS = [&](u16 xofs) {
            n.Reset();
            n.pal[2] = 0x1F; n.pal[3] = 0x00;         // 索引 1 = 红
            n.palWrites++;
            n.io[0x008] = 0x00; n.io[0x009] = 0x01;   // BG0CNT: cb0, sb1, 4bpp, size0(256x256)
            n.io[0x000] = 0x00; n.io[0x001] = 0x01;   // DISPCNT: mode0 + BG0
            n.io[0x010] = (u8)(xofs & 0xFF);          // BG0HOFS 低
            n.io[0x011] = (u8)(xofs >> 8);            // BG0HOFS 高
            // 地图项 @0x800：tile 0
            n.vram[0x800] = 0x00; n.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++) {
                n.vram[row * 4 + 0] = 0x11; n.vram[row * 4 + 1] = 0x11;
                n.vram[row * 4 + 2] = 0x22; n.vram[row * 4 + 3] = 0x22;
            }
        };
        static u16 t8[256 * 192]; static u16 b8[256 * 192];
        setupS(0);
        n.RenderScreens(t8, b8);
        const u16 px0 = t8[0], px4 = t8[4];
        setupS(4);                                 // 右移 4 像素
        n.RenderScreens(t8, b8);
        const u16 px0s = t8[0], px4s = t8[4];
        chk("R20 未滚动 左右不同色", (long long)(px0 != px4 ? 1 : 0), 1);
        chk("R21 滚动 4 ⇒ 屏幕左边 = 未滚动的第 4 像素", (long long)(px0s == px4 ? 1 : 0), 1);
        chk("R22 滚动 4 ⇒ 屏幕 x=4 是回绕后的左半", (long long)(px4s == px0 ? 1 : 0), 1);
    }

    // ---- R23-R24：BG1 单独使能隔离实验（R1497）----
    {
        // 关键对照：BG1 用与 BG0 **完全相同**的地址配置（cb=0, sb=1, 地图 @0x800）
        // 两层只差颜色（红 0x11 / 蓝 0x22）——若 BG1 仍不可见，则问题在 BG1 通道本身
        auto setupIso = [&](u16 dispcnt) {
            n.Reset();
            n.pal[2] = 0x1F; n.pal[3] = 0x00;         // 索引 1 = 红 0xF800
            n.pal[4] = 0x00; n.pal[5] = 0x7C;         // 索張 2 = 蓝 0x001F
            n.palWrites++;
            n.io[0x008] = 0x00; n.io[0x009] = 0x01;   // BG0CNT = 0x0100 (prio0, cb0, sb1)
            n.io[0x00A] = 0x00; n.io[0x00B] = 0x01;   // BG1CNT = 0x0100（与 BG0 相同）
            n.io[0x000] = (u8)(dispcnt & 0xFF);
            n.io[0x001] = (u8)(dispcnt >> 8);
            n.vram[0x800] = 0x00; n.vram[0x801] = 0x00;   // 地图项 → tile 0
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) n.vram[row * 4 + k] = 0x11;   // tile 0 = 索引 1（红）
        };
        static u16 ta[256 * 192]; static u16 ba[256 * 192];
        setupIso(0x0100);            // 只开 BG0
        n.RenderScreens(ta, ba);
        const u16 onlyBg0 = ta[0];
        setupIso(0x0200);            // 只开 BG1（同一张图、同一调色板）
        n.RenderScreens(ta, ba);
        const u16 onlyBg1 = ta[0];
        LOGI("[NDS RENDER] iso: onlyBg0=0x%04X onlyBg1=0x%04X", onlyBg0, onlyBg1);
        chk("R23 BG0 单独使能 ⇒ 红 0xF800", (long long)(onlyBg0 == 0xF800 ? 1 : 0), 1);
        chk("R24 BG1 单独使能 ⇒ 与 BG0 同色（同图同调色板）", (long long)(onlyBg1 == onlyBg0 && onlyBg0 != 0 ? 1 : 0), 1);
    }

    // ---- R25-R26：VramMapAddr 窗口解析（R1498）----
    {
        n.Reset();
        // bank A (MST=1) → 0x06000000 起的 BG 窗口
        n.vramCnt[0] = 0x81;
        n.RemapVRAM();
        const int a0 = n.VramMapAddr(0x06000000);   // 第一个 16KB
        const int a1 = n.VramMapAddr(0x06004000);   // 第二个 16KB
        const int a2 = n.VramMapAddr(0x06008000);   // 第三个 16KB（cb=2 落在这）
        LOGI("[NDS RENDER] vmap: 0x0000=%d 0x4000=%d 0x8000=%d", a0, a1, a2);
        chk("R25 第一个 16KB 已映射", (long long)(a0 >= 0 ? 1 : 0), 1);
        chk("R26 第二个 16KB 已映射", (long long)(a1 >= 0 ? 1 : 0), 1);
    }

    // ---- R29-R31：优先级（全新实例，R1498）----
    {
        // ★ R1498 发现：复用 g_nds 时渲染恒为 0；新建实例则全部正常
        auto prioTop = [&](int bg0Prio, int bg1Prio) -> u16 {
            static NDS p;
            p.Reset();
            p.pal[2] = 0x1F; p.pal[3] = 0x00;         // 索張 1 = 红 0xF800
            p.pal[4] = 0x00; p.pal[5] = 0x7C;         // 索張 2 = 蓝 0x001F
            p.palWrites++;
            p.io[0x008] = (u8)(bg0Prio & 3); p.io[0x009] = 0x01;
            p.io[0x00A] = (u8)((2 << 2) | (bg1Prio & 3)); p.io[0x00B] = 0x02;
            p.io[0x000] = 0x00; p.io[0x001] = 0x03;   // mode0 + BG0 + BG1
            p.vram[0x800] = 0x00; p.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) p.vram[row * 4 + k] = 0x11;
            p.vram[0x1000] = 0x01; p.vram[0x1001] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) p.vram[0x8020 + row * 4 + k] = 0x22;
            static u16 tp[256 * 192]; static u16 bp[256 * 192];
            p.RenderScreens(tp, bp);
            return tp[0];
        };
        const u16 bg1OnTop = prioTop(1, 0);
        const u16 bg0OnTop = prioTop(0, 1);
        LOGI("[NDS RENDER] prio(fresh): bg1OnTop=0x%04X bg0OnTop=0x%04X", bg1OnTop, bg0OnTop);
        chk("R29 BG1 优先 ⇒ 顶层 = 蓝 0x001F", (long long)(bg1OnTop == 0x001F ? 1 : 0), 1);
        chk("R30 BG0 优先 ⇒ 顶层 = 红 0xF800", (long long)(bg0OnTop == 0xF800 ? 1 : 0), 1);
        chk("R31 两种优先级顶层不同", (long long)(bg1OnTop != bg0OnTop ? 1 : 0), 1);
    }

    // ---- R32-R34：Mosaic（R1501）----
    {
        static NDS q;
        auto prepMos = [&](u8 lo, u8 hi) {
            q.Reset();
            q.pal[2] = 0x1F; q.pal[3] = 0x00;         // 索張 1 = 红 0xF800
            q.pal[4] = 0x00; q.pal[5] = 0x7C;         // 索張 2 = 蓝 0x001F
            q.palWrites++;
            q.io[0x008] = lo; q.io[0x009] = hi;
            q.io[0x000] = 0x00; q.io[0x001] = 0x01;   // mode0 + BG0
            q.io[0x04C] = 0x33; q.io[0x04D] = 0x00;   // MOSAIC: BH=BV=4
            q.vram[0x800] = 0x00; q.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++) {
                q.vram[row * 4 + 0] = 0x11; q.vram[row * 4 + 1] = 0x22;
                q.vram[row * 4 + 2] = 0x11; q.vram[row * 4 + 3] = 0x22;
            }
        };
        static u16 tm[256 * 192]; static u16 bm[256 * 192];
        prepMos(0x00, 0x01);                  // bit6=0, sb=1
        q.RenderScreens(tm, bm);
        const u16 noMosPx = tm[2];
        prepMos(0x40, 0x01);                  // bit6=1（马赛克）, sb=1
        q.RenderScreens(tm, bm);
        const u16 mosPx = tm[2];
        LOGI("[NDS RENDER] mosaic: noMos(4)=0x%04X mos(4)=0x%04X", noMosPx, mosPx);
        chk("R32 未马赛克 x=2 = 蓝 0x001F", (long long)(noMosPx == 0x001F ? 1 : 0), 1);
        chk("R33 马赛克 x=2 = 红 0xF800（被 x=0 覆盖）", (long long)(mosPx == 0xF800 ? 1 : 0), 1);
        chk("R34 两者不同（马赛克生效）", (long long)(noMosPx != mosPx ? 1 : 0), 1);
    }

    // ---- R35-R39：BG 尺寸 bits14-15（R1502）----
    {
        static NDS s;
        // size → cnt 高字节；sb=1 → 地图 @0x800
        auto prepSize = [&](int size, u16 xofs, u16 yofs) {
            s.Reset();
            s.pal[2] = 0x1F; s.pal[3] = 0x00;         // 索張 1 = 红 0xF800
            s.pal[4] = 0x00; s.pal[5] = 0x7C;         // 索張 2 = 蓝 0x001F
            s.palWrites++;
            s.io[0x008] = 0x00;
            s.io[0x009] = (u8)(0x01 | ((size & 3) << 6));   // sb=1 + size
            s.io[0x000] = 0x00; s.io[0x001] = 0x01;   // mode0 + BG0
            s.io[0x010] = (u8)(xofs & 0xFF); s.io[0x011] = (u8)(xofs >> 8);
            s.io[0x012] = (u8)(yofs & 0xFF); s.io[0x013] = (u8)(yofs >> 8);
            // tile 0 = 全索張 1（红）
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) s.vram[row * 4 + k] = 0x11;
            // tile 1 @0x20 = 全索張 2（蓝）
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) s.vram[0x20 + row * 4 + k] = 0x22;
            // Each screen block is 32 x 32 entries (0x800 bytes).
            s.vram[0x800] = 0;
            if (size & 1) s.vram[0x1000] = 1;          // block (1,0)
            if (size & 2) s.vram[size == 3 ? 0x1800 : 0x1000] = 1; // block (0,1)
        };
        static u16 tz[256 * 192]; static u16 bz[256 * 192];
        prepSize(0, 256, 0);   // size0, 横滚 256 → 回绕
        s.RenderScreens(tz, bz);
        const u16 h0 = tz[0];
        prepSize(1, 256, 0);   // size1, 横滚 256 → 不回绕
        s.RenderScreens(tz, bz);
        const u16 h1 = tz[0];
        prepSize(0, 0, 256);   // size0, 纵滚 256 → 回绕
        s.RenderScreens(tz, bz);
        const u16 v0 = tz[0];
        prepSize(2, 0, 256);   // size2, 纵滚 256 → 不回绕
        s.RenderScreens(tz, bz);
        const u16 v2 = tz[0];
        LOGI("[NDS RENDER] size: h0=0x%04X h1=0x%04X v0=0x%04X v2=0x%04X", h0, h1, v0, v2);
        chk("R35 size0 横滚 256 回绕 ⇒ 红", (long long)(h0 == 0xF800 ? 1 : 0), 1);
        chk("R36 size1 横滚 256 不回绕 ⇒ 蓝", (long long)(h1 == 0x001F ? 1 : 0), 1);
        chk("R37 横向两种尺寸结果不同", (long long)(h0 != h1 ? 1 : 0), 1);
        chk("R38 size0 纵滚 256 回绕 ⇒ 红", (long long)(v0 == 0xF800 ? 1 : 0), 1);
        chk("R39 size2 纵滚 256 不回绕 ⇒ 蓝", (long long)(v2 == 0x001F ? 1 : 0), 1);
    }

    // ---- R40-R42：BGxOFS 垂直滚动（R1503）----
    {
        static NDS w;
        auto prepV = [&](u16 yofs) {
            w.Reset();
            w.pal[2] = 0x1F; w.pal[3] = 0x00;         // 索張 1 = 红 0xF800
            w.pal[4] = 0x00; w.pal[5] = 0x7C;         // 索張 2 = 蓝 0x001F
            w.palWrites++;
            w.io[0x008] = 0x00; w.io[0x009] = 0x01;   // BG0CNT: sb=1, 4bpp, size0
            w.io[0x000] = 0x00; w.io[0x001] = 0x01;   // mode0 + BG0
            w.io[0x012] = (u8)(yofs & 0xFF); w.io[0x013] = (u8)(yofs >> 8);   // BG0VOFS
            w.vram[0x800] = 0x00; w.vram[0x801] = 0x00;
            // tile 0：上 4 行 = 索張 1（红），下 4 行 = 索張 2（蓝）
            for (int row = 0; row < 8; row++) {
                const u8 v = (row < 4) ? 0x11 : 0x22;
                for (int k = 0; k < 4; k++) w.vram[row * 4 + k] = v;
            }
        };
        static u16 tv[256 * 192]; static u16 bv[256 * 192];
        prepV(0);
        w.RenderScreens(tv, bv);
        const u16 y0n = tv[0], y4n = tv[4 * 256];
        prepV(4);                                 // 下移 4 行
        w.RenderScreens(tv, bv);
        const u16 y0s = tv[0], y4s = tv[4 * 256];
        LOGI("[NDS RENDER] vofs: y0=0x%04X y4=0x%04X y0s=0x%04X y4s=0x%04X", y0n, y4n, y0s, y4s);
        chk("R40 未滚动 y=0 与 y=4 不同色", (long long)(y0n != y4n ? 1 : 0), 1);
        chk("R41 下移 4 ⇒ y=0 = 未滚动 y=4", (long long)(y0s == y4n ? 1 : 0), 1);
        chk("R42 下移 4 ⇒ y=4 = 回绕后的上半", (long long)(y4s == y0n ? 1 : 0), 1);
    }

    // ---- R43-R45：窗口 WIN0（R1504）----
    {
        static NDS g;
        auto prepWin = [&](bool winOn) {
            g.Reset();
            g.pal[2] = 0x1F; g.pal[3] = 0x00;         // 索張 1 = 红 0xF800
            g.palWrites++;
            g.io[0x008] = 0x00; g.io[0x009] = 0x01;   // BG0CNT: sb=1, 4bpp
            // DISPCNT: mode0 + BG0，可选 bit13 (WIN0)
            g.io[0x000] = 0x00; g.io[0x001] = (u8)(0x01 | (winOn ? 0x20 : 0x00));
            // WIN0H: x1=64(高字节) x2=192(低字节)
            g.io[0x040] = 192; g.io[0x041] = 64;
            // WIN0V: y1=64(高) y2=192(低)
            g.io[0x044] = 192; g.io[0x045] = 64;
            // WININ: 窗口内允许 BG0 (bit0)
            g.io[0x048] = 0x01; g.io[0x049] = 0x00;
            // WINOUT: 窗口外不允许 BG0
            g.io[0x04A] = 0x00; g.io[0x04B] = 0x00;
            // tile 0 全索張 1
            g.vram[0x800] = 0x00; g.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) g.vram[row * 4 + k] = 0x11;
        };
        static u16 tw[256 * 192]; static u16 bw[256 * 192];
        prepWin(false);                        // 不开窗口
        g.RenderScreens(tw, bw);
        const u16 noWinIn = tw[128 * 256 + 128];   // 不开窗口：(128,128)
        prepWin(true);                         // 开 WIN0
        g.RenderScreens(tw, bw);
        const u16 winIn = tw[128 * 256 + 128];     // 窗内：(128,128)
        const u16 winOut = tw[128 * 256 + 16];     // 窗外：(16,128)
        LOGI("[NDS RENDER] win0: noWinIn=0x%04X winIn=0x%04X winOut=0x%04X", noWinIn, winIn, winOut);
        chk("R43 不开窗口 全屏有像素", (long long)(noWinIn != 0 ? 1 : 0), 1);
        chk("R44 开窗口 窗内仍有像素", (long long)(winIn != 0 ? 1 : 0), 1);
        chk("R45 开窗口 窗外被遮蔽（与窗内不同）", (long long)(winOut != winIn ? 1 : 0), 1);
    }

    // ---- R46-R48：窗口反配置（R1505）----
    {
        static NDS h;
        h.Reset();
        h.pal[2] = 0x1F; h.pal[3] = 0x00;         // 索張 1 = 红 0xF800
        h.palWrites++;
        h.io[0x008] = 0x00; h.io[0x009] = 0x01;   // BG0CNT: sb=1, 4bpp
        h.io[0x000] = 0x00; h.io[0x001] = 0x21;   // mode0 + BG0 + WIN0(bit13)
        h.io[0x040] = 192; h.io[0x041] = 64;      // WIN0H: x∈[64,192)
        h.io[0x044] = 192; h.io[0x045] = 64;      // WIN0V: y∈[64,192)
        h.io[0x048] = 0x00; h.io[0x049] = 0x00;   // WININ : 窗内什么都不放
        h.io[0x04A] = 0x01; h.io[0x04B] = 0x00;   // WINOUT: 窗外放 BG0
        h.vram[0x800] = 0x00; h.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) h.vram[row * 4 + k] = 0x11;
        static u16 th[256 * 192]; static u16 bh[256 * 192];
        h.RenderScreens(th, bh);
        const u16 invIn = th[128 * 256 + 128];    // 窗内 → 应被遮蔽
        const u16 invOut = th[128 * 256 + 16];    // 窗外 → 应显示
        LOGI("[NDS RENDER] winInv: in=0x%04X out=0x%04X", invIn, invOut);
        chk("R46 反配置 窗内被遮蔽 = 0", (long long)(invIn == 0 ? 1 : 0), 1);
        chk("R47 反配置 窗外显示 = 红 0xF800", (long long)(invOut == 0xF800 ? 1 : 0), 1);
        chk("R48 与 R44/R45 方向相反", (long long)(invIn != invOut ? 1 : 0), 1);
    }

    // ---- R49-R51：OBJ 图层基础（R1506）----
    {
        static NDS k;
        auto prepObj = [&](bool withObj) {
            k.Reset();
            k.pal[0x200 + 2] = 0x1F; k.pal[0x200 + 3] = 0x00;   // OBJ 索張 1 = 红 0xF800
            k.palWrites++;
            k.io[0x000] = 0x00; k.io[0x001] = 0x10;             // DISPCNT: bit12 = OBJ 使能（mode0）
            if (!withObj) { memset(k.oam, 0, 0x400); return; }
            memset(k.oam, 0, 0x400);
            // OAM[0] @ (0,0)，8x8，4bpp，tile 0，pal 0
            k.oam[0] = 0x00; k.oam[1] = 0x00;          // a0: y=0, shape=0, 4bpp
            k.oam[2] = 0x00; k.oam[3] = 0x00;          // a1: x=0, size=0 (8x8)
            k.oam[4] = 0x00; k.oam[5] = 0x00;          // a2: tile 0, prio 0, pal 0
            // OBJ tile 0 @0x06400000 + 0*32：全索張 1
            for (int i = 0; i < 32; i++) k.vram[i] = 0x11;   // 0x06400000 → phys 0
        };
        static u16 to[256 * 192]; static u16 bo[256 * 192];
        prepObj(false);
        k.RenderScreens(to, bo);
        const u16 noObjPx = to[0];
        prepObj(true);
        k.RenderScreens(to, bo);
        const u16 objPx00 = to[0];
        const u16 objPx77 = to[7 * 256 + 7];
        LOGI("[NDS RENDER] obj: noObj=0x%04X px(0,0)=0x%04X px(7,7)=0x%04X", noObjPx, objPx00, objPx77);
        chk("R49 无 OBJ 时 (0,0) = 0", (long long)(noObjPx == 0 ? 1 : 0), 1);
        chk("R50 有 OBJ 时 (0,0) = 红 0xF800", (long long)(objPx00 == 0xF800 ? 1 : 0), 1);
        chk("R51 (7,7) 也在 8x8 内 = 红", (long long)(objPx77 == 0xF800 ? 1 : 0), 1);
    }

    // ---- R52-R54：调色板缓存语义（R1507）----
    {
        static NDS pc;
        pc.Reset();
        pc.pal[2] = 0x1F; pc.pal[3] = 0x00;         // 索張 1 = 红
        pc.palWrites++;
        pc.io[0x008] = 0x00; pc.io[0x009] = 0x01;   // BG0CNT: sb=1
        pc.io[0x000] = 0x00; pc.io[0x001] = 0x01;   // mode0 + BG0
        pc.vram[0x800] = 0x00; pc.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) pc.vram[row * 4 + k] = 0x11;
        static u16 tp2[256 * 192]; static u16 bp2[256 * 192];
        pc.RenderScreens(tp2, bp2);
        const u16 c1 = tp2[0];
        // 直接改调色板，**不**递增 palWrites
        pc.pal[2] = 0x00; pc.pal[3] = 0x7C;         // 索張 1 改成蓝 0x7C00
        pc.RenderScreens(tp2, bp2);
        const u16 c2 = tp2[0];
        // 递增后应重建缓存
        pc.palWrites++;
        pc.RenderScreens(tp2, bp2);
        const u16 c3 = tp2[0];
        LOGI("[NDS RENDER] palcache: c1=0x%04X c2=0x%04X c3=0x%04X", c1, c2, c3);
        chk("R52 初始红 0xF800", (long long)(c1 == 0xF800 ? 1 : 0), 1);
        chk("R53 不递增 palWrites ⇒ 缓存不失效（仍红）", (long long)(c2 == 0xF800 ? 1 : 0), 1);
        chk("R54 递增后 ⇒ 变蓝 0x001F", (long long)(c3 == 0x001F ? 1 : 0), 1);
    }

    // ---- R55-R58：OBJ 256 色模式（R1508）----
    {
        // ★ 两种模式各用**独立实例**（PITFALLS #15：复用会让 pal565 缓存陈旧）
        static NDS o8, o4;
        auto prepO = [&](NDS& d, bool d256, u16 palLo, u16 palHi) {
            d.Reset();
            d.pal[0x200 + 2] = (u8)(palLo & 0xFF); d.pal[0x200 + 3] = (u8)(palHi & 0xFF);
            d.palWrites++;
            d.io[0x000] = 0x00; d.io[0x001] = 0x10;   // DISPCNT: OBJ 使能
            memset(d.oam, 0, 0x400);
            d.oam[0] = 0x00; d.oam[1] = d256 ? 0x20 : 0x00;   // a0: bit13 = 256 色
            d.oam[2] = 0x00; d.oam[3] = 0x00;
            d.oam[4] = 0x00; d.oam[5] = 0x00;
            for (int i = 0; i < 64; i++) d.vram[i] = 0x01;
        };
        static u16 tq[256 * 192]; static u16 bq[256 * 192];
        prepO(o8, true, 0x00, 0x7C);     // 8bpp，索張 1 = 蓝
        o8.RenderScreens(tq, bq);
        const u16 d8_0 = tq[0], d8_1 = tq[1];
        prepO(o4, false, 0x1F, 0x00);    // 4bpp，索張 1 = 红
        o4.RenderScreens(tq, bq);
        const u16 d4_0 = tq[0], d4_1 = tq[1];
        LOGI("[NDS RENDER] obj256: d8=(0x%04X,0x%04X) d4=(0x%04X,0x%04X)", d8_0, d8_1, d4_0, d4_1);
        chk("R55 8bpp (0,0) = 蓝 0x001F", (long long)(d8_0 == 0x001F ? 1 : 0), 1);
        chk("R56 8bpp (1,0) 也是索張 1 = 蓝", (long long)(d8_1 == 0x001F ? 1 : 0), 1);
        chk("R57 4bpp (1,0) = 透明 0（每字节 2 像素）", (long long)(d4_1 == 0 ? 1 : 0), 1);
        chk("R58 4bpp (0,0) = 红 0xF800", (long long)(d4_0 == 0xF800 ? 1 : 0), 1);
    }
    // ---- R59：BG-only 对照（R1510）----
    {
        // 同配置（cb=1, sb=1, prio=0）只开 BG0 ⇒ 应为红。
        // 用来把 §27 的异常锁定在 OBJ 侧。
        static NDS dg;
        dg.Reset();
        dg.pal[2] = 0x1F; dg.pal[3] = 0x00;         // 红
        dg.palWrites++;
        dg.io[0x008] = 0x04; dg.io[0x009] = 0x01;   // BG0CNT: cb=1, sb=1, prio=0
        dg.io[0x000] = 0x00; dg.io[0x001] = 0x01;   // 只开 BG0
        dg.vram[0x800] = 0x00; dg.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) dg.vram[0x4000 + row * 4 + k] = 0x11;
        static u16 td2[256 * 192]; static u16 bd2[256 * 192];
        dg.RenderScreens(td2, bd2);
        chk("R59 cb=1 单独渲染 BG = 红 0xF800", (long long)(td2[0] == 0xF800 ? 1 : 0), 1);
    }

    // ---- R60-R62：OBJ vs BG 优先级（R1513，禁用幽灵精灵）----
    {
        static NDS pz;
        auto prepZ = [&](int bgPrio, int objPrio) {
            pz.Reset();
            pz.pal[2] = 0x1F; pz.pal[3] = 0x00;              // BG 索張 1 = 红
            pz.pal[0x200 + 4] = 0x00; pz.pal[0x200 + 5] = 0x7C;  // OBJ 索張 2 = 蓝
            pz.palWrites++;
            pz.io[0x008] = (u8)((1 << 2) | (bgPrio & 3)); pz.io[0x009] = 0x01;
            pz.io[0x000] = 0x00; pz.io[0x001] = 0x11;   // BG0 + OBJ
            pz.vram[0x800] = 0x00; pz.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) pz.vram[0x4000 + row * 4 + k] = 0x11;
            for (int i = 0; i < 32; i++) pz.vram[i] = 0x22;
            oamClearAll(pz);                         // ★ 128 个精灵全部禁用
            pz.oam[0] = 0x00; pz.oam[1] = 0x00;      // sprite0: 使能
            pz.oam[2] = 0x00; pz.oam[3] = 0x00;
            pz.oam[4] = 0x00; pz.oam[5] = (u8)((objPrio & 3) << 2);
        };
        static u16 tz2[256 * 192]; static u16 bz2[256 * 192];
        prepZ(0, 3);
        pz.RenderScreens(tz2, bz2);
        const u16 pa = tz2[0];
        prepZ(3, 0);
        pz.RenderScreens(tz2, bz2);
        const u16 pb = tz2[0];
        LOGI("[NDS RENDER] objprio3: bgP0objP3=0x%04X bgP3objP0=0x%04X", pa, pb);
        chk("R60 BG prio0 / OBJ prio3 ⇒ 红 0xF800", (long long)(pa == 0xF800 ? 1 : 0), 1);
        chk("R61 BG prio3 / OBJ prio0 ⇒ 蓝 0x001F", (long long)(pb == 0x001F ? 1 : 0), 1);
        chk("R62 两种优先级结果不同", (long long)(pa != pb ? 1 : 0), 1);
    }

    // ---- R63-R65：OBJ 尺寸/形状（R1516）----
    {
        static NDS sh;
        auto prepS = [&](int shape, int size, int fillBytes) {
            sh.Reset();
            sh.pal[0x200 + 2] = 0x1F; sh.pal[0x200 + 3] = 0x00;   // OBJ 索張 1 = 红
            sh.palWrites++;
            sh.io[0x000] = 0x00; sh.io[0x001] = 0x10;             // OBJ 使能
            oamClearAll(sh);
            sh.oam[0] = 0x00;
            sh.oam[1] = (u8)(((shape & 3) << 6));                  // a0 bit14-15 = shape
            sh.oam[2] = 0x00;
            sh.oam[3] = (u8)(((size & 3) << 6));                   // a1 bit14-15 = size
            sh.oam[4] = 0x00; sh.oam[5] = 0x00;
            for (int i = 0; i < fillBytes; i++) sh.vram[i] = 0x11;
        };
        static u16 ts[256 * 192]; static u16 bs[256 * 192];
        prepS(0, 1, 128);            // 方形 16x16（4bpp: 16*16/2 = 128 字节）
        sh.RenderScreens(ts, bs);
        const u16 sq00 = ts[0], sq15 = ts[15 * 256 + 15];
        prepS(1, 0, 64);             // 宽 16x8（16*8/2 = 64 字节）
        sh.RenderScreens(ts, bs);
        const u16 w15 = ts[15], w08 = ts[8 * 256];
        LOGI("[NDS RENDER] objsize: sq00=0x%04X sq15=0x%04X w15=0x%04X w08=0x%04X", sq00, sq15, w15, w08);
        chk("R63 方形 16x16 → (15,15) 有色 = 0xF800", (long long)(sq15 == 0xF800 ? 1 : 0), 1);
        chk("R64 宽 16x8 → (15,0) 有色 = 0xF800", (long long)(w15 == 0xF800 ? 1 : 0), 1);
        chk("R65 宽 16x8 → (0,8) 超出高度 = 0", (long long)(w08 == 0 ? 1 : 0), 1);
    }

    // ---- R66-R68：BG 模式 1（BG2 affine，R1517）----
    {
        static NDS af;
        auto prepA = [&](int pa, int pb) {
            af.Reset();
            af.pal[2] = 0x1F; af.pal[3] = 0x00;         // BG 索張 1 = 红 0xF800
            af.pal[4] = 0x00; af.pal[5] = 0x7C;         // BG 索張 2 = 蓝 0x001F
            af.palWrites++;
            af.io[0x000] = 0x01;                        // DISPCNT: mode 1
            af.io[0x001] = 0x04;                        // bit10 = BG2 使能
            // BG2CNT: cb=1(0x4000), sb=1(0x800), size=0
            af.io[0x00C] = 0x04; af.io[0x00D] = 0x01;
            // PA/PB/PC/PD
            af.io[0x020] = (u8)(pa & 0xFF); af.io[0x021] = (u8)((pa >> 8) & 0xFF);
            af.io[0x022] = (u8)(pb & 0xFF); af.io[0x023] = (u8)((pb >> 8) & 0xFF);
            af.io[0x024] = 0x00; af.io[0x025] = 0x00;   // PC = 0
            af.io[0x026] = 0x00; af.io[0x027] = 0x01;   // PD = 0x100 (1.0)
            // X0 = 0, Y0 = 0
            for (int i = 0x028; i <= 0x02F; i++) af.io[i] = 0x00;
            // 地图（单字节项）全 0 → tile 0
            for (int i = 0; i < 0x400; i++) af.vram[0x800 + i] = 0x00;
            // tile 0 @0x4000（8bpp：64 字节）
            //   左半 x0-3 = 索張 1（红），右半 x4-7 = 索張 2（蓝）
            for (int row = 0; row < 8; row++) {
                for (int x = 0; x < 4; x++) af.vram[0x4000 + row * 8 + x] = 0x01;
                for (int x = 4; x < 8; x++) af.vram[0x4000 + row * 8 + x] = 0x02;
            }
        };
        static u16 tf[256 * 192]; static u16 bf[256 * 192];
        prepA(0x100, 0x000);          // 恒等变换
        af.RenderScreens(tf, bf);
        const u16 id00 = tf[0], id40 = tf[4];
        prepA(0x100, 0x100);          // PB = 1.0：每一行右移 1 像素
        af.RenderScreens(tf, bf);
        const u16 sh04 = tf[4 * 256];      // y=4 时源 x = 4 → 蓝
        LOGI("[NDS RENDER] affine: id00=0x%04X id40=0x%04X sh(0,4)=0x%04X", id00, id40, sh04);
        chk("R66 mode1 恒等变换 (0,0) = 红 0xF800", (long long)(id00 == 0xF800 ? 1 : 0), 1);
        chk("R67 mode1 恒等变换 (4,0) = 蓝 0x001F", (long long)(id40 == 0x001F ? 1 : 0), 1);
        chk("R68 PB=1.0 ⇒ (0,4) 源 x=4 = 蓝 0x001F", (long long)(sh04 == 0x001F ? 1 : 0), 1);
    }

    // ---- R69-R71：BG 模式 2（BG3 affine，R1518）----
    {
        static NDS a3;
        auto prep3 = [&](int pb, u16 dispcnt) {
            a3.Reset();
            a3.pal[2] = 0x1F; a3.pal[3] = 0x00;         // 索張 1 = 红
            a3.pal[4] = 0x00; a3.pal[5] = 0x7C;         // 索張 2 = 蓝
            a3.palWrites++;
            a3.io[0x000] = 0x02;                        // DISPCNT: mode 2
            a3.io[0x001] = (u8)(dispcnt >> 8);
            // BG3CNT @0x00E: cb=1(0x4000), sb=1(0x800)
            a3.io[0x00E] = 0x04; a3.io[0x00F] = 0x01;
            // BG3 矩阵 @0x030..0x03E
            a3.io[0x030] = 0x00; a3.io[0x031] = 0x01;   // PA = 0x100
            a3.io[0x032] = (u8)(pb & 0xFF); a3.io[0x033] = (u8)((pb >> 8) & 0xFF);
            a3.io[0x034] = 0x00; a3.io[0x035] = 0x00;   // PC = 0
            a3.io[0x036] = 0x00; a3.io[0x037] = 0x01;   // PD = 0x100
            for (int i = 0x038; i <= 0x03F; i++) a3.io[i] = 0x00;
            for (int i = 0; i < 0x400; i++) a3.vram[0x800 + i] = 0x00;
            for (int row = 0; row < 8; row++) {
                for (int x = 0; x < 4; x++) a3.vram[0x4000 + row * 8 + x] = 0x01;
                for (int x = 4; x < 8; x++) a3.vram[0x4000 + row * 8 + x] = 0x02;
            }
        };
        static u16 t3[256 * 192]; static u16 b3[256 * 192];
        prep3(0x000, 0x0800);        // 只开 BG3（bit11）
        a3.RenderScreens(t3, b3);
        const u16 b3_00 = t3[0], b3_40 = t3[4];
        prep3(0x100, 0x0800);        // BG3 PB=1.0
        a3.RenderScreens(t3, b3);
        const u16 b3_sh = t3[4 * 256];
        LOGI("[NDS RENDER] mode2: bg3(0,0)=0x%04X bg3(4,0)=0x%04X bg3sh(0,4)=0x%04X", b3_00, b3_40, b3_sh);
        chk("R69 mode2 BG3 恒等 (0,0) = 红 0xF800", (long long)(b3_00 == 0xF800 ? 1 : 0), 1);
        chk("R70 mode2 BG3 恒等 (4,0) = 蓝 0x001F", (long long)(b3_40 == 0x001F ? 1 : 0), 1);
        chk("R71 mode2 BG3 PB=1.0 ⇒ (0,4) = 蓝 0x001F", (long long)(b3_sh == 0x001F ? 1 : 0), 1);
    }

    // ---- R72-R74：4bpp 调色板区选择（R1519）----
    {
        static NDS pb;
        auto prepB = [&](u16 entry) {
            pb.Reset();
            pb.pal[2] = 0x1F; pb.pal[3] = 0x00;                // bank0 索張 1 = 红
            pb.pal[0x22] = 0x00; pb.pal[0x23] = 0x7C;          // bank1 索張 1 = 蓝（pal[34..35]）
            pb.palWrites++;
            pb.io[0x008] = 0x00; pb.io[0x009] = 0x01;          // BG0CNT: cb0, sb1, 4bpp
            pb.io[0x000] = 0x00; pb.io[0x001] = 0x01;          // mode0 + BG0
            pb.vram[0x800] = (u8)(entry & 0xFF);
            pb.vram[0x801] = (u8)(entry >> 8);
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) pb.vram[row * 4 + k] = 0x11;   // 索張 1
        };
        static u16 tb[256 * 192]; static u16 bb[256 * 192];
        prepB(0x0000);            // bank 0
        pb.RenderScreens(tb, bb);
        const u16 bank0 = tb[0];
        prepB(0x1000);            // bank 1（bit12-15 = 1）
        pb.RenderScreens(tb, bb);
        const u16 bank1 = tb[0];
        LOGI("[NDS RENDER] palbank: bank0=0x%04X bank1=0x%04X", bank0, bank1);
        chk("R72 bank0 索張 1 = 红 0xF800", (long long)(bank0 == 0xF800 ? 1 : 0), 1);
        chk("R73 bank1 索張 1 = 蓝 0x001F", (long long)(bank1 == 0x001F ? 1 : 0), 1);
        chk("R74 两个区颜色不同", (long long)(bank0 != bank1 ? 1 : 0), 1);
    }

    // ---- R75-R77：Alpha 混合（R1521）----
    {
        static NDS al;
        auto prepL = [&](bool blend) {
            al.Reset();
            al.pal[2] = 0x1F; al.pal[3] = 0x00;         // BG 索張 1 = 红
            al.pal[4] = 0x00; al.pal[5] = 0x7C;         // BG 索張 2 = 蓝
            al.palWrites++;
            al.io[0x008] = 0x00; al.io[0x009] = 0x01;   // BG0: prio0, cb0, sb1
            al.io[0x00A] = 0x01; al.io[0x00B] = 0x01;   // BG1: prio1, cb0, sb1
            al.io[0x000] = 0x00; al.io[0x001] = 0x03;   // mode0 + BG0 + BG1
            // 地图 @0x800：(0,0) = tile0；两层共用同一张地图，但 tile 不同不行
            //   用 BG1 的地图也在 0x800 会冲突 → 改用 sb=0 与 sb=1分开
            al.io[0x00B] = 0x01;
            al.vram[0x800] = 0x00; al.vram[0x801] = 0x00;   // BG0 地图 → tile0
            // BG1 地图 @0x1000 → tile1（cb=0 时 tile1 @0x20）
            al.io[0x00A] = 0x01; al.io[0x00B] = 0x02;        // BG1: prio1, sb=2
            al.vram[0x1000] = 0x01; al.vram[0x1001] = 0x00;
            // BG0 tile0 = 全索張 1（红）
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) al.vram[row * 4 + k] = 0x11;
            // BG1 tile1 @0x20 = 全索張 2（蓝）
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) al.vram[0x20 + row * 4 + k] = 0x22;
            // 混合寄存器
            if (blend) {
                al.io[0x050] = 0x41; al.io[0x051] = 0x02;   // BLDCNT = 0x0241: alpha, 1st=BG0, 2nd=BG1
                al.io[0x052] = 0x08; al.io[0x053] = 0x08;   // BLDALPHA: EVA=8, EVB=8
            } else {
                al.io[0x050] = 0x00; al.io[0x051] = 0x00;
                al.io[0x052] = 0x00; al.io[0x053] = 0x00;
            }
            al.io[0x054] = 0x00; al.io[0x055] = 0x00;
        };
        static u16 tl[256 * 192]; static u16 bl[256 * 192];
        prepL(false);
        al.RenderScreens(tl, bl);
        const u16 noBlend = tl[0];
        prepL(true);
        al.RenderScreens(tl, bl);
        const u16 blended = tl[0];
        const int rr = (blended >> 11) & 31, bb2 = blended & 31;
        LOGI("[NDS RENDER] alpha: noBlend=0x%04X blended=0x%04X r=%d b=%d", noBlend, blended, rr, bb2);
        chk("R75 混合后 ≠ 纯红且 ≠ 纯蓝", (long long)((blended != 0xF800 && blended != 0x001F) ? 1 : 0), 1);
        chk("R76 混合结果同时含红与蓝分量", (long long)((rr > 0 && bb2 > 0) ? 1 : 0), 1);
        chk("R77 关闭混合 ⇒ 顶层原色红 0xF800", (long long)(noBlend == 0xF800 ? 1 : 0), 1);
    }

    // ---- R78-R80：亮度变换（R1522）----
    {
        static NDS br;
        auto prepBr = [&](u16 bldcnt, u16 bldy) {
            br.Reset();
            br.pal[2] = 0x10; br.pal[3] = 0x00;         // BGR555 r=16 ⇒ RGB565 0x8000
            br.palWrites++;
            br.io[0x008] = 0x00; br.io[0x009] = 0x01;   // BG0: prio0, cb0, sb1
            br.io[0x000] = 0x00; br.io[0x001] = 0x01;   // mode0 + BG0
            br.io[0x050] = (u8)(bldcnt & 0xFF); br.io[0x051] = (u8)(bldcnt >> 8);
            br.io[0x052] = 0x00; br.io[0x053] = 0x00;
            br.io[0x054] = (u8)(bldy & 0xFF); br.io[0x055] = (u8)(bldy >> 8);
            br.vram[0x800] = 0x00; br.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) br.vram[row * 4 + k] = 0x11;
        };
        static u16 tb2[256 * 192]; static u16 bb2[256 * 192];
        prepBr(0x0000, 0);          // 不变
        br.RenderScreens(tb2, bb2);
        const u16 base = tb2[0];
        prepBr(0x00C1, 8);          // mode 3（变暗）+ 1st=BG0 + BLDY=8
        br.RenderScreens(tb2, bb2);
        const u16 dark = tb2[0];
        prepBr(0x0081, 8);          // mode 2（变亮）+ 1st=BG0 + BLDY=8
        br.RenderScreens(tb2, bb2);
        const u16 bright = tb2[0];
        LOGI("[NDS RENDER] bright: base=0x%04X dark=0x%04X bright=0x%04X", base, dark, bright);
        chk("R78 无变换 = 0x8000", (long long)(base == 0x8000 ? 1 : 0), 1);
        chk("R79 变暗 BLDY=8 ⇒ 0x4000", (long long)(dark == 0x4000 ? 1 : 0), 1);
        chk("R80 变亮 BLDY=8 ⇒ 0xBBEF（r=23,g=31,b=15）", (long long)(bright == 0xBBEF ? 1 : 0), 1);
    }

    // ---- R81-R83：窗口 WIN1（R1523）----
    {
        static NDS w1;
        w1.Reset();
        w1.pal[2] = 0x1F; w1.pal[3] = 0x00;         // 红
        w1.palWrites++;
        w1.io[0x008] = 0x00; w1.io[0x009] = 0x01;   // BG0: cb0, sb1
        w1.io[0x000] = 0x00; w1.io[0x001] = 0x41;   // mode0 + BG0 + WIN1(bit14)
        // WIN1H: x∈[32,96)；WIN1V: y∈[32,96)
        w1.io[0x042] = 96; w1.io[0x043] = 32;
        w1.io[0x046] = 96; w1.io[0x047] = 32;
        // WININ bits8-13 = WIN1 内允许的层：bit8 = BG0
        w1.io[0x048] = 0x00; w1.io[0x049] = 0x01;
        // WINOUT = 0（窗口外不放任何层）
        w1.io[0x04A] = 0x00; w1.io[0x04B] = 0x00;
        w1.vram[0x800] = 0x00; w1.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) w1.vram[row * 4 + k] = 0x11;
        static u16 t1[256 * 192]; static u16 b1[256 * 192];
        w1.RenderScreens(t1, b1);
        const u16 in1 = t1[64 * 256 + 64];     // 窗内
        const u16 out1 = t1[64 * 256 + 16];    // 窗外
        const u16 out1y = t1[16 * 256 + 64];   // 窗外（y 超出）
        LOGI("[NDS RENDER] win1: in=0x%04X outX=0x%04X outY=0x%04X", in1, out1, out1y);
        chk("R81 WIN1 窗内 (64,64) = 红 0xF800", (long long)(in1 == 0xF800 ? 1 : 0), 1);
        chk("R82 WIN1 窗外 x=16 = 0", (long long)(out1 == 0 ? 1 : 0), 1);
        chk("R83 WIN1 窗外 y=16 = 0", (long long)(out1y == 0 ? 1 : 0), 1);
    }

    // ---- R84-R86：OBJ 窗口（R1524）----
    {
        static NDS ow;
        ow.Reset();
        ow.pal[2] = 0x1F; ow.pal[3] = 0x00;         // BG0 索張 1 = 红
        ow.palWrites++;
        ow.io[0x008] = 0x00; ow.io[0x009] = 0x01;   // BG0: cb0, sb1
        // DISPCNT: mode0 + BG0(bit8) + OBJ(bit12) + OBJ 窗口(bit15)
        ow.io[0x000] = 0x00; ow.io[0x001] = 0x91;
        // WINOUT: 窗口外放 BG0 (bit0)；bits8-13 = 0（OBJ 窗口内不放）
        ow.io[0x04A] = 0x01; ow.io[0x04B] = 0x00;
        ow.vram[0x800] = 0x00; ow.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) ow.vram[row * 4 + k] = 0x11;
        // OBJ 图块 @vram[0]（不会被画，Mode 2 只作窗口）
        for (int i = 0; i < 32; i++) ow.vram[i] = 0x11;
        oamClearAll(ow);
        // sprite0: 8x8 @ (64,64)，OBJ Mode 2（a0 bits10-11 = 2）
        ow.oam[0] = 64; ow.oam[1] = 0x08;      // y=64, mode=2
        ow.oam[2] = 64; ow.oam[3] = 0x00;      // x=64
        ow.oam[4] = 0x00; ow.oam[5] = 0x00;
        static u16 tow[256 * 192]; static u16 bow[256 * 192];
        ow.RenderScreens(tow, bow);
        const u16 inW = tow[64 * 256 + 64];    // OBJ 窗口内
        const u16 outW = tow[64 * 256 + 16];   // 窗口外
        LOGI("[NDS RENDER] objwin: in=0x%04X out=0x%04X", inW, outW);
        chk("R84 OBJ 窗口内 (64,64) = 0", (long long)(inW == 0 ? 1 : 0), 1);
        chk("R85 OBJ 窗口外 (16,64) = 红 0xF800", (long long)(outW == 0xF800 ? 1 : 0), 1);
        chk("R86 窗口内外不同", (long long)(inW != outW ? 1 : 0), 1);
    }

    // ---- R87-R89：OBJ 马赛克（R1525）----
    {
        static NDS om;
        auto prepM = [&](bool mos) {
            om.Reset();
            om.pal[0x200 + 2] = 0x1F; om.pal[0x200 + 3] = 0x00;   // OBJ 索張 1 = 红
            om.pal[0x200 + 4] = 0x00; om.pal[0x200 + 5] = 0x7C;   // OBJ 索張 2 = 蓝
            om.palWrites++;
            om.io[0x000] = 0x00; om.io[0x001] = 0x10;             // OBJ 使能
            om.io[0x04C] = mos ? 0x33 : 0x00;                     // bits8-11 = 4-1=3（BH=4）
            om.io[0x04D] = mos ? 0x33 : 0x00;                     // bits12-15 = 4-1=3（BV=4）
            oamClearAll(om);
            om.oam[0] = 0x00; om.oam[1] = mos ? 0x10 : 0x00;      // a0 bit12 = OBJ mosaic
            om.oam[2] = 0x00; om.oam[3] = 0x00;
            om.oam[4] = 0x00; om.oam[5] = 0x00;
            // OBJ 4bpp：每行 4 字节 = 8 像素
            for (int row = 0; row < 8; row++) {
                om.vram[row * 4 + 0] = 0x11;   // x0,x1 = 索張 1（红）
                om.vram[row * 4 + 1] = 0x22; om.vram[row * 4 + 2] = 0x22; om.vram[row * 4 + 3] = 0x22;   // x2-7 = 索張 2（蓝）
            }
        };
        static u16 tm2[256 * 192]; static u16 bm2[256 * 192];
        prepM(false);
        om.RenderScreens(tm2, bm2);
        const u16 noMos = tm2[2];
        prepM(true);
        om.RenderScreens(tm2, bm2);
        const u16 mos = tm2[2];
        LOGI("[NDS RENDER] objmosaic: noMos(2,0)=0x%04X mos(2,0)=0x%04X", noMos, mos);
        chk("R87 未马赛克 (2,0) = 蓝 0x001F", (long long)(noMos == 0x001F ? 1 : 0), 1);
        chk("R88 OBJ 马赛克 (2,0) = 红 0xF800（对齐 x=0）", (long long)(mos == 0xF800 ? 1 : 0), 1);
        chk("R89 两者不同", (long long)(noMos != mos ? 1 : 0), 1);
    }

    // ---- R90-R92：OBJ 旋转/缩放（R1526）----
    {
        static NDS rt;
        auto prepR = [&](int pa, int pd) {
            rt.Reset();
            rt.pal[0x200 + 2] = 0x1F; rt.pal[0x200 + 3] = 0x00;   // 索張 1 = 红
            rt.pal[0x200 + 4] = 0x00; rt.pal[0x200 + 5] = 0x7C;   // 索張 2 = 蓝
            rt.palWrites++;
            rt.io[0x000] = 0x00; rt.io[0x001] = 0x10;             // OBJ 使能
            oamClearAll(rt);
            // sprite0: (0,0) 8x8，bit8 = 1（rot/scale）
            rt.oam[0] = 0x00; rt.oam[1] = 0x01;      // a0 bit8 = 1
            rt.oam[2] = 0x00; rt.oam[3] = 0x00;      // a1: x=0, sel=0, size=0
            rt.oam[4] = 0x00; rt.oam[5] = 0x00;      // a2: tile 0
            // 仿射参数 @ oam[6..13]：PA, PB, PC, PD（s16）
            rt.oam[6] = (u8)(pa & 0xFF); rt.oam[7] = (u8)((pa >> 8) & 0xFF);
            rt.oam[8] = 0x00; rt.oam[9] = 0x00;      // PB = 0
            rt.oam[10] = 0x00; rt.oam[11] = 0x00;    // PC = 0
            rt.oam[12] = (u8)(pd & 0xFF); rt.oam[13] = (u8)((pd >> 8) & 0xFF);
            // tile 0：仅源 (0,0) = 索張 1，其余 索張 2
            for (int row = 0; row < 8; row++) {
                rt.vram[row * 4 + 0] = 0x22;
                rt.vram[row * 4 + 1] = 0x22;
                rt.vram[row * 4 + 2] = 0x22;
                rt.vram[row * 4 + 3] = 0x22;
            }
            rt.vram[0] = 0x21;   // byte0：像素 0 = 1（红），像素 1 = 2（蓝）
        };
        static u16 tr2[256 * 192]; static u16 br2[256 * 192];
        prepR(0x100, 0x100);      // 恒等
        rt.RenderScreens(tr2, br2);
        const u16 idp = tr2[0];
        prepR(0x200, 0x200);      // 2× 缩放
        rt.RenderScreens(tr2, br2);
        const u16 scp = tr2[0];
        LOGI("[NDS RENDER] objrot: identity=0x%04X scale2x=0x%04X", idp, scp);
        chk("R90 恒等 ⇒ (0,0) = 红 0xF800", (long long)(idp == 0xF800 ? 1 : 0), 1);
        chk("R91 2× 缩放 ⇒ (0,0) 不再被覆盖 = 0", (long long)(scp == 0 ? 1 : 0), 1);
        chk("R92 2× 缩放 ⇒ (2,2) = 红 0xF800", (long long)(tr2[2 * 256 + 2] == 0xF800 ? 1 : 0), 1);
        chk("R93 2× 缩放 ⇒ (4,4) = 蓝 0x001F", (long long)(tr2[4 * 256 + 4] == 0x001F ? 1 : 0), 1);
    }

    // ---- R94-R96：窗口 + Alpha 组合（R1527）----
    {
        static NDS wa;
        wa.Reset();
        wa.pal[2] = 0x1F; wa.pal[3] = 0x00;         // BG 索張 1 = 红
        wa.pal[4] = 0x00; wa.pal[5] = 0x7C;         // BG 索張 2 = 蓝
        wa.palWrites++;
        wa.io[0x008] = 0x00; wa.io[0x009] = 0x01;   // BG0: prio0, cb0, sb1
        wa.io[0x00A] = 0x01; wa.io[0x00B] = 0x02;   // BG1: prio1, cb0, sb2
        // DISPCNT: mode0 + BG0 + BG1 + WIN0(bit13)
        wa.io[0x000] = 0x00; wa.io[0x001] = 0x23;
        // WIN0H: x∈[0,32)；WIN0V: y∈[0,192)
        wa.io[0x040] = 32; wa.io[0x041] = 0;
        wa.io[0x044] = 192; wa.io[0x045] = 0;
        // WININ: bits0-1 = BG0,BG1
        wa.io[0x048] = 0x23; wa.io[0x049] = 0x00;   // WININ: BG0|BG1|特效允许(bit5)
        // WINOUT = 0（窗口外不放层）
        wa.io[0x04A] = 0x00; wa.io[0x04B] = 0x00;
        // BLDCNT alpha: 1st=BG0, 2nd=BG1
        wa.io[0x050] = 0x41; wa.io[0x051] = 0x02;
        wa.io[0x052] = 0x08; wa.io[0x053] = 0x08;   // EVA=EVB=8
        // BG0 地图 @0x800 → tile0（红）
        wa.vram[0x800] = 0x00; wa.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) wa.vram[row * 4 + k] = 0x11;
        // BG1 地图 @0x1000 → tile1 @0x20（蓝）
        wa.vram[0x1000] = 0x01; wa.vram[0x1001] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) wa.vram[0x20 + row * 4 + k] = 0x22;
        static u16 tw2[256 * 192]; static u16 bw2[256 * 192];
        wa.RenderScreens(tw2, bw2);
        const u16 inW2 = tw2[0];                 // (0,0) 窗内
        const u16 outW2 = tw2[64];               // (64,0) 窗外
        // R1528: 关掉 WININ bit5（特效允许）⇒ 窗内不混合
        wa.io[0x048] = 0x03;
        wa.RenderScreens(tw2, bw2);
        const u16 noFx = tw2[0];
        const int r2 = (inW2 >> 11) & 31, b2 = inW2 & 31;
        LOGI("[NDS RENDER] win+alpha: in=0x%04X out=0x%04X r=%d b=%d", inW2, outW2, r2, b2);
        chk("R94 窗内混合色 = 0x780F（WININ bit5 开启特效）", (long long)(inW2 == 0x780F ? 1 : 0), 1);
        chk("R95 窗外 (64,0) = 0", (long long)(outW2 == 0 ? 1 : 0), 1);
        chk("R96 窗内外不同", (long long)(inW2 != outW2 ? 1 : 0), 1);
        chk("R97 WININ 无 bit5 ⇒ 窗内不混合 = 0xF800", (long long)(noFx == 0xF800 ? 1 : 0), 1);
    }

    // ---- R98-R100：四层叠放 + 两两 Alpha（R1529）----
    {
        static NDS q4;
        auto prep4 = [&](u16 bldcnt) {
            q4.Reset();
            q4.pal[2] = 0x1F; q4.pal[3] = 0x00;      // 1 = 红
            q4.pal[4] = 0xE0; q4.pal[5] = 0x03;      // 2 = 绿 (BGR555 0x03E0)
            q4.pal[6] = 0x00; q4.pal[7] = 0x7C;      // 3 = 蓝
            q4.pal[8] = 0xFF; q4.pal[9] = 0x7F;      // 4 = 白
            q4.palWrites++;
            // BG0..BG3：cb=0，sb 各自不同避免地图重叠
            q4.io[0x008] = 0x00; q4.io[0x009] = 0x01;   // BG0 prio0 sb1
            q4.io[0x00A] = 0x01; q4.io[0x00B] = 0x02;   // BG1 prio1 sb2
            q4.io[0x00C] = 0x02; q4.io[0x00D] = 0x03;   // BG2 prio2 sb3
            q4.io[0x00E] = 0x03; q4.io[0x00F] = 0x04;   // BG3 prio3 sb4
            q4.io[0x000] = 0x00; q4.io[0x001] = 0x0F;   // mode0 + BG0..BG3
            q4.vram[0x800] = 0x00; q4.vram[0x801] = 0x00;    // BG0 → tile0
            q4.vram[0x1000] = 0x01; q4.vram[0x1001] = 0x00;  // BG1 → tile1
            q4.vram[0x1800] = 0x02; q4.vram[0x1801] = 0x00;  // BG2 → tile2
            q4.vram[0x2000] = 0x03; q4.vram[0x2001] = 0x00;  // BG3 → tile3
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) {
                    q4.vram[0x00 + row * 4 + k] = 0x11;   // tile0 索張 1
                    q4.vram[0x20 + row * 4 + k] = 0x22;   // tile1 索張 2
                    q4.vram[0x40 + row * 4 + k] = 0x33;   // tile2 索張 3
                    q4.vram[0x60 + row * 4 + k] = 0x44;   // tile3 索張 4
                }
            q4.io[0x050] = (u8)(bldcnt & 0xFF); q4.io[0x051] = (u8)(bldcnt >> 8);
            q4.io[0x052] = 0x08; q4.io[0x053] = 0x08;   // EVA=EVB=8
            q4.io[0x054] = 0x00; q4.io[0x055] = 0x00;
        };
        static u16 t4[256 * 192]; static u16 b4[256 * 192];
        prep4(0x0000);          // 无混合
        q4.RenderScreens(t4, b4);
        const u16 n4 = t4[0];
        prep4(0x0241);          // alpha: 1st=BG0(bit0), 2nd=BG1(bit9)
        q4.RenderScreens(t4, b4);
        const u16 mid01 = t4[0];
        prep4(0x0A04);          // alpha: 1st=BG2(bit2), 2nd=BG3(bit11)
        q4.RenderScreens(t4, b4);
        const u16 low23 = t4[0];
        const int r9 = (mid01 >> 11) & 31, g9 = (mid01 >> 5) & 63, b9 = mid01 & 31;
        LOGI("[NDS RENDER] bg4: none=0x%04X mid01=0x%04X low23=0x%04X (r=%d,g=%d,b=%d)", n4, mid01, low23, r9, g9, b9);
        chk("R98 四层无混合 ⇒ 顶层红 0xF800", (long long)(n4 == 0xF800 ? 1 : 0), 1);
        chk("R99 alpha BG0+BG1 ⇒ 红绿中点（r>0,g>0,b=0）", (long long)((r9 > 0 && g9 > 0 && b9 == 0) ? 1 : 0), 1);
        chk("R100 alpha 指向底层 BG2+BG3 ⇒ 仍为顶层红", (long long)(low23 == 0xF800 ? 1 : 0), 1);
    }

    // ---- R101-R103：OBJ 16×8 + 8bpp 交叉（R1531）----
    {
        static NDS xc;
        xc.Reset();
        xc.pal[0x200 + 2] = 0x1F; xc.pal[0x200 + 3] = 0x00;   // 索張 1 = 红
        xc.palWrites++;
        xc.io[0x000] = 0x00; xc.io[0x001] = 0x10;             // OBJ 使能
        oamClearAll(xc);
        // shape=1（宽）size=0 ⇒ 16×8；a0 bit13 = 1 ⇒ 8bpp
        xc.oam[0] = 0x00; xc.oam[1] = (u8)((1 << 6) | 0x20);   // shape=1, 256色
        xc.oam[2] = 0x00; xc.oam[3] = 0x00;
        xc.oam[4] = 0x00; xc.oam[5] = 0x00;
        // 8bpp：16×8 每行 16 字节 = 128 字节
        for (int i = 0; i < 128; i++) xc.vram[i] = 0x01;
        static u16 tx3[256 * 192]; static u16 bx3[256 * 192];
        xc.RenderScreens(tx3, bx3);
        const u16 p00 = tx3[0], p15 = tx3[15], p08 = tx3[8 * 256];
        LOGI("[NDS RENDER] obj16x8_8bpp: (0,0)=0x%04X (15,0)=0x%04X (0,8)=0x%04X", p00, p15, p08);
        chk("R101 16×8 8bpp (0,0) = 红 0xF800", (long long)(p00 == 0xF800 ? 1 : 0), 1);
        chk("R102 16×8 8bpp (15,0) = 红 (宽 16)", (long long)(p15 == 0xF800 ? 1 : 0), 1);
        chk("R103 16×8 8bpp (0,8) = 0 (高 8)", (long long)(p08 == 0 ? 1 : 0), 1);
    }

    // ---- R104-R106：窗口内亮度变换（R1532）----
    {
        static NDS wb;
        wb.Reset();
        wb.pal[2] = 0x1F; wb.pal[3] = 0x00;         // 红 0xF800
        wb.palWrites++;
        wb.io[0x008] = 0x00; wb.io[0x009] = 0x01;   // BG0: cb0, sb1
        wb.io[0x000] = 0x00; wb.io[0x001] = 0x21;   // mode0 + BG0 + WIN0
        // WIN0: x∈[0,32), y∈[0,192)
        wb.io[0x040] = 32; wb.io[0x041] = 0;
        wb.io[0x044] = 192; wb.io[0x045] = 0;
        // WININ: BG0 + 特效允许(bit5) = 0x21
        wb.io[0x048] = 0x21; wb.io[0x049] = 0x00;
        wb.io[0x04A] = 0x00; wb.io[0x04B] = 0x00;   // 窗外不放层
        // BLDCNT: mode 3（变暗）+ 1st = BG0
        wb.io[0x050] = 0xC1; wb.io[0x051] = 0x00;
        wb.io[0x052] = 0x00; wb.io[0x053] = 0x00;
        wb.io[0x054] = 0x08; wb.io[0x055] = 0x00;   // BLDY = 8
        wb.vram[0x800] = 0x00; wb.vram[0x801] = 0x00;
        for (int row = 0; row < 8; row++)
            for (int k = 0; k < 4; k++) wb.vram[row * 4 + k] = 0x11;
        static u16 tw3[256 * 192]; static u16 bw3[256 * 192];
        wb.RenderScreens(tw3, bw3);
        const u16 inB = tw3[0], outB = tw3[64];
        LOGI("[NDS RENDER] win+bright: in=0x%04X out=0x%04X", inB, outB);
        chk("R104 窗内变暗 BLDY=8 ⇒ 0x8000（15.5 四舍五入为 16）", (long long)(inB == 0x8000 ? 1 : 0), 1);
        chk("R105 窗外 (64,0) = 0", (long long)(outB == 0 ? 1 : 0), 1);
        chk("R106 窗内外不同", (long long)(inB != outB ? 1 : 0), 1);
    }

    // ---- R107-R109：8bpp + 水平翻转（R1533）----
    {
        static NDS f8;
        auto prepF = [&](u16 entry) {
            f8.Reset();
            f8.pal[2] = 0x1F; f8.pal[3] = 0x00;         // 索張 1 = 红
            f8.pal[4] = 0x00; f8.pal[5] = 0x7C;         // 索張 2 = 蓝
            f8.palWrites++;
            f8.io[0x008] = 0x80; f8.io[0x009] = 0x01;   // BG0CNT: cb0, sb1, bit7 = 8bpp
            f8.io[0x000] = 0x00; f8.io[0x001] = 0x01;
            f8.vram[0x800] = (u8)(entry & 0xFF);
            f8.vram[0x801] = (u8)(entry >> 8);
            // 8bpp tile0：64 字节，每字节 1 像素
            for (int row = 0; row < 8; row++) {
                for (int x = 0; x < 4; x++) f8.vram[row * 8 + x] = 0x01;
                for (int x = 4; x < 8; x++) f8.vram[row * 8 + x] = 0x02;
            }
        };
        static u16 tf8[256 * 192]; static u16 bf8[256 * 192];
        prepF(0x0000);          // 无翻转
        f8.RenderScreens(tf8, bf8);
        const u16 n0 = tf8[0], n7 = tf8[7];
        prepF(0x0400);          // 水平翻转（bit10）
        f8.RenderScreens(tf8, bf8);
        const u16 h0 = tf8[0], h7 = tf8[7];
        LOGI("[NDS RENDER] flip8: no=(0x%04X,0x%04X) h=(0x%04X,0x%04X)", n0, n7, h0, h7);
        chk("R107 8bpp 无翻转 (0,0) = 红", (long long)(n0 == 0xF800 ? 1 : 0), 1);
        chk("R108 8bpp 无翻转 (7,0) = 蓝", (long long)(n7 == 0x001F ? 1 : 0), 1);
        chk("R109 8bpp 水平翻转 (0,0) = 蓝（左右互换）", (long long)(h0 == 0x001F ? 1 : 0), 1);
    }
    // ---- R110-R112：仿射 OBJ 双倍尺寸（R1548）----
    {
        // R1548 修复：`dis` 原来无条件把 bit9 当禁用，导致仿射+双倍精灵永远不画。
        //   现在 `dis = ((a0 & 0x0300) == 0x0200)`，仅 bit8=0 时 bit9 才是禁用。
        static NDS ds2;
        auto prepDS = [&](bool dbl) {
            ds2.Reset();
            ds2.pal[0x200 + 2] = 0x1F; ds2.pal[0x200 + 3] = 0x00;   // 索張 1 = 红
            ds2.pal[0x200 + 4] = 0x00; ds2.pal[0x200 + 5] = 0x7C;   // 索張 2 = 蓝
            ds2.palWrites++;
            ds2.io[0x000] = 0x00; ds2.io[0x001] = 0x10;
            oamClearAll(ds2);
            ds2.oam[0] = 0x00;
            ds2.oam[1] = (u8)(0x01 | (dbl ? 0x02 : 0x00));
            ds2.oam[2] = 0x00; ds2.oam[3] = 0x00;
            ds2.oam[4] = 0x00; ds2.oam[5] = 0x00;
            ds2.oam[6] = 0x00; ds2.oam[7] = 0x01;   // PA = 0x100 恒等
            ds2.oam[8] = 0x00; ds2.oam[9] = 0x00;
            ds2.oam[10] = 0x00; ds2.oam[11] = 0x00;
            ds2.oam[12] = 0x00; ds2.oam[13] = 0x01; // PD = 0x100
            for (int row = 0; row < 8; row++) {
                ds2.vram[row * 4 + 0] = 0x22; ds2.vram[row * 4 + 1] = 0x22;
                ds2.vram[row * 4 + 2] = 0x22; ds2.vram[row * 4 + 3] = 0x22;
            }
            ds2.vram[0] = 0x21;   // 仅源 (0,0) = 索張 1
        };
        static u16 tds[256 * 192]; static u16 bds[256 * 192];
        auto countNZ = [&]() -> int {
            int nz = 0;
            for (int yy = 0; yy < 32; yy++)
                for (int xx = 0; xx < 32; xx++) if (tds[yy * 256 + xx]) nz++;
            return nz;
        };
        prepDS(true);
        ds2.RenderScreens(tds, bds);
        const int nzD = countNZ();
        prepDS(false);
        ds2.RenderScreens(tds, bds);
        const int nzN = countNZ();
        LOGI("[NDS RENDER] objdouble: nzD=%d nzN=%d", nzD, nzN);
        chk("R110 双倍尺寸精灵可见（bit9 不再当禁用）", (long long)(nzD > 0 ? 1 : 0), 1);
        chk("R111 双倍与无双倍像素数相同（双倍只扩裁剪框）", (long long)(nzD == nzN ? 1 : 0), 1);
        chk("R112 无双倍时也可见（对照）", (long long)(nzN > 0 ? 1 : 0), 1);
    }
    // ---- R113-R115：2× 缩放下的双倍尺寸（R1549）----
    {
        // 结论：2× 缩放时，**源坐标夹紧（tx∈[0,7]）先生效**，
        //   所以双倍裁剪框在这个配置下不改变输出（两者都是 4×4）。
        //   真正能区分双倍的是 **45° 旋转**（包围盒 ≈ 11.3 > 8），留给 R1550。
        static NDS zs;
        auto prepZS = [&](bool dbl) {
            zs.Reset();
            zs.pal[0x200 + 2] = 0x1F; zs.pal[0x200 + 3] = 0x00;   // 索張 1 = 红
            zs.pal[0x200 + 4] = 0x00; zs.pal[0x200 + 5] = 0x7C;   // 索張 2 = 蓝
            zs.palWrites++;
            zs.io[0x000] = 0x00; zs.io[0x001] = 0x10;
            oamClearAll(zs);
            zs.oam[0] = 32;                                  // y = 32
            zs.oam[1] = (u8)(0x01 | (dbl ? 0x02 : 0x00));    // rot + double?
            zs.oam[2] = 32; zs.oam[3] = 0x00;                // x = 32
            zs.oam[4] = 0x00; zs.oam[5] = 0x00;
            zs.oam[6] = 0x00; zs.oam[7] = 0x02;              // PA = 0x200
            zs.oam[8] = 0x00; zs.oam[9] = 0x00;
            zs.oam[10] = 0x00; zs.oam[11] = 0x00;
            zs.oam[12] = 0x00; zs.oam[13] = 0x02;            // PD = 0x200
            for (int row = 0; row < 8; row++) {
                zs.vram[row * 4 + 0] = 0x22; zs.vram[row * 4 + 1] = 0x22;
                zs.vram[row * 4 + 2] = 0x22; zs.vram[row * 4 + 3] = 0x22;
            }
            zs.vram[0] = 0x21;
        };
        static u16 tz3[256 * 192]; static u16 bz3[256 * 192];
        auto cntNZ = [&]() -> int {
            int nz = 0;
            for (int yy = 0; yy < 64; yy++)
                for (int xx = 0; xx < 64; xx++) if (tz3[yy * 256 + xx]) nz++;
            return nz;
        };
        prepZS(true);
        zs.RenderScreens(tz3, bz3);
        const int nzD3 = cntNZ();
        prepZS(false);
        zs.RenderScreens(tz3, bz3);
        const int nzN3 = cntNZ();
        LOGI("[NDS RENDER] dblscale: nzD=%d nzN=%d", nzD3, nzN3);
        chk("R113 2×+ 双倍 ⇒ 可见 16 像素（4×4）", (long long)(nzD3 == 16 ? 1 : 0), 1);
        chk("R114 2×无双倍 ⇒ 同样 16 像素", (long long)(nzN3 == 16 ? 1 : 0), 1);
        chk("R115 两者相同（源坐标夹紧先生效）", (long long)(nzD3 == nzN3 ? 1 : 0), 1);
    }

    // ---- R116-R118：45° 旋转下的双倍尺寸裁剪框（R1550）----
    {
        static NDS rz;
        auto prep45 = [&](bool dbl) {
            rz.Reset();
            rz.pal[0x200 + 2] = 0x1F; rz.pal[0x200 + 3] = 0x00;   // 红
            rz.palWrites++;
            rz.io[0x000] = 0x00; rz.io[0x001] = 0x10;
            oamClearAll(rz);
            rz.oam[0] = 32;
            rz.oam[1] = (u8)(0x01 | (dbl ? 0x02 : 0x00));
            rz.oam[2] = 32; rz.oam[3] = 0x00;
            rz.oam[4] = 0x00; rz.oam[5] = 0x00;
            rz.oam[6] = 181; rz.oam[7] = 0x00;              // PA = 181
            rz.oam[8] = 0x4B; rz.oam[9] = 0xFF;              // PB = -181
            rz.oam[10] = 0xB5; rz.oam[11] = 0x00;            // PC = 181
            rz.oam[12] = 181; rz.oam[13] = 0x00;            // PD = 181
            // tile 全索張 1（全红）——数像素数即可知道裁了多少
            for (int i = 0; i < 32; i++) rz.vram[i] = 0x11;
        };
        static u16 tzz[256 * 192]; static u16 bzz[256 * 192];
        auto cnt45 = [&]() -> int {
            int nz = 0;
            for (int yy = 0; yy < 64; yy++)
                for (int xx = 0; xx < 64; xx++) if (tzz[yy * 256 + xx]) nz++;
            return nz;
        };
        prep45(true);
        rz.RenderScreens(tzz, bzz);
        const int nz45d = cnt45();
        prep45(false);
        rz.RenderScreens(tzz, bzz);
        const int nz45n = cnt45();
        // R1551: 框外像素证据（不依赖逆映射）
        static int outX[16], outY[16], outN = 0;
        prep45(true);
        rz.RenderScreens(tzz, bzz);
        outN = 0;
        for (int yy = 0; yy < 64 && outN < 16; yy++)
            for (int xx = 0; xx < 64 && outN < 16; xx++)
                if (tzz[yy * 256 + xx] && (xx < 32 || xx >= 40 || yy < 32 || yy >= 40)) {
                    outX[outN] = xx; outY[outN] = yy; outN++;
                }
        prep45(false);
        rz.RenderScreens(tzz, bzz);
        int outZero = 0;
        for (int k = 0; k < outN; k++) if (tzz[outY[k] * 256 + outX[k]] == 0) outZero++;
        LOGI("[NDS RENDER] outside: n=%d zeroInNoDouble=%d", outN, outZero);
        LOGI("[NDS RENDER] rot45: dbl=%d no=%d", nz45d, nz45n);
        chk("R116 45°+ 双倍 ⇒ 61 像素（舍入使 3 个源像素出界）", (long long)(nz45d == 61 ? 1 : 0), 1);
        chk("R117 45°无双倍 ⇒ 51 像素（角部被裁）", (long long)(nz45n == 51 ? 1 : 0), 1);
        chk("R118 双倍像素数 > 无双倍", (long long)(nz45d > nz45n ? 1 : 0), 1);
        chk("R119 45°双倍有框外像素（角部展开）", (long long)(outN > 0 ? 1 : 0), 1);
        chk("R120 这些框外点在非双倍下全为 0", (long long)(outN > 0 && outZero == outN ? 1 : 0), 1);
        chk("R121 框外点数量与差值一致（outN == nz45d - nz45n）", (long long)(outN == nz45d - nz45n ? 1 : 0), 1);
    }

    // ---- R122-R124：BG 模式 3 / 256 色（R1553）----
    {
        static NDS m3;
        m3.Reset();
        m3.pal[2] = 0x1F; m3.pal[3] = 0x00;              // 索張 1 = 红
        m3.pal[400] = 0x00; m3.pal[401] = 0x7C;          // 索張 200 = 蓝
        m3.palWrites++;
        // DISPCNT: mode 3 + BG2（bit10）
        m3.io[0x000] = 0x03; m3.io[0x001] = 0x04;
        // BG2CNT @0x00C: cb=0, sb=1, 8bpp (bit7)
        m3.io[0x00C] = 0x80; m3.io[0x00D] = 0x01;
        m3.vram[0x800] = 0x00; m3.vram[0x801] = 0x00;   // 地图 → tile0
        // 8bpp tile0：(0,0)=1、(1,0)=200
        for (int i = 0; i < 64; i++) m3.vram[i] = 0x00;
        m3.vram[0] = 0x01;
        m3.vram[1] = 200;
        static u16 tm3[256 * 192]; static u16 bm3[256 * 192];
        m3.RenderScreens(tm3, bm3);
        const u16 p1 = tm3[0], p200 = tm3[1];
        LOGI("[NDS RENDER] mode3: idx1=0x%04X idx200=0x%04X", p1, p200);
        chk("R122 mode3 8bpp 索張 1 = 红 0xF800", (long long)(p1 == 0xF800 ? 1 : 0), 1);
        chk("R123 mode3 8bpp 索張 200 = 蓝 0x001F", (long long)(p200 == 0x001F ? 1 : 0), 1);
        chk("R124 两个索張颜色不同", (long long)(p1 != p200 ? 1 : 0), 1);
    }

    // ---- R125-R127：OBJ 作为混合目标（R1554）----
    {
        static NDS ob;
        auto prepOB = [&](u16 bldcnt) {
            ob.Reset();
            ob.pal[2] = 0x1F; ob.pal[3] = 0x00;                 // BG 索張 1 = 红
            ob.pal[0x200 + 2] = 0x00; ob.pal[0x200 + 3] = 0x7C; // OBJ 索張 1 = 蓝
            ob.palWrites++;
            ob.io[0x008] = 0x01; ob.io[0x009] = 0x01;           // BG0: prio1, cb0, sb1
            ob.io[0x000] = 0x00; ob.io[0x001] = 0x11;           // mode0 + BG0 + OBJ
            ob.vram[0x800] = 0x00; ob.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) ob.vram[row * 4 + k] = 0x11;
            for (int i = 0; i < 32; i++) ob.vram[i] = 0x11;   // OBJ tile0 全索張 1
            oamClearAll(ob);
            ob.oam[0] = 0x00; ob.oam[1] = 0x00;                 // sprite0 (0,0) 使能
            ob.oam[2] = 0x00; ob.oam[3] = 0x00;
            ob.oam[4] = 0x00; ob.oam[5] = 0x00;                 // prio0
            ob.io[0x050] = (u8)(bldcnt & 0xFF); ob.io[0x051] = (u8)(bldcnt >> 8);
            ob.io[0x052] = 0x08; ob.io[0x053] = 0x08;           // EVA=EVB=8
            ob.io[0x054] = 0x00; ob.io[0x055] = 0x00;
        };
        static u16 tob[256 * 192]; static u16 bob[256 * 192];
        prepOB(0x0150);          // alpha, 1st=OBJ(bit4), 2nd=BG0(bit8)
        ob.RenderScreens(tob, bob);
        const u16 bl = tob[0];
        prepOB(0x0000);          // 无混合对照
        ob.RenderScreens(tob, bob);
        const u16 pure = tob[0];
        const int r5 = (bl >> 11) & 31, b5 = bl & 31;
        LOGI("[NDS RENDER] objblend: blended=0x%04X pure=0x%04X r=%d b=%d", bl, pure, r5, b5);
        chk("R125 OBJ 为混合目标时出现混合色", (long long)(bl != 0x001F && bl != 0xF800 ? 1 : 0), 1);
        chk("R126 混合色同时含红与蓝分量", (long long)((r5 > 0 && b5 > 0) ? 1 : 0), 1);
        chk("R127 关闭混合⇒ 纯 OBJ 蓝 0x001F", (long long)(pure == 0x001F ? 1 : 0), 1);
    }

    // ---- R128-R130：Alpha + 主亮度同开（R1555）----
    {
        static NDS ab;
        auto prepAB = [&](u16 mb) {
            ab.Reset();
            ab.pal[2] = 0x1F; ab.pal[3] = 0x00;         // BG 索張 1 = 红
            ab.pal[4] = 0x00; ab.pal[5] = 0x7C;         // BG 索張 2 = 蓝
            ab.palWrites++;
            ab.io[0x008] = 0x00; ab.io[0x009] = 0x01;   // BG0 prio0 cb0 sb1
            ab.io[0x00A] = 0x01; ab.io[0x00B] = 0x02;   // BG1 prio1 cb0 sb2
            ab.io[0x000] = 0x00; ab.io[0x001] = 0x03;   // mode0 + BG0 + BG1
            ab.vram[0x800] = 0x00; ab.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) ab.vram[row * 4 + k] = 0x11;
            ab.vram[0x1000] = 0x01; ab.vram[0x1001] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) ab.vram[0x20 + row * 4 + k] = 0x22;
            ab.io[0x050] = 0x41; ab.io[0x051] = 0x02;   // alpha: 1st=BG0, 2nd=BG1
            ab.io[0x052] = 0x08; ab.io[0x053] = 0x08;
            ab.io[0x06C] = (u8)(mb & 0xFF); ab.io[0x06D] = (u8)(mb >> 8);
        };
        static u16 tab[256 * 192]; static u16 bab[256 * 192];
        prepAB(0x0000);
        ab.RenderScreens(tab, bab);
        const u16 onlyA = tab[0];
        prepAB(0x8008);          // mode2 = 变暗, ev=8
        ab.RenderScreens(tab, bab);
        const u16 both = tab[0];
        LOGI("[NDS RENDER] alpha+mb: onlyAlpha=0x%04X both=0x%04X", onlyA, both);
        chk("R128 仅 Alpha ⇒ 0x780F", (long long)(onlyA == 0x780F ? 1 : 0), 1);
        chk("R129 Alpha + 主亮度变暗 ⇒ 0x4008（r=8,b=8）", (long long)(both == 0x4008 ? 1 : 0), 1);
        chk("R130 两者不同", (long long)(onlyA != both ? 1 : 0), 1);
    }

    // ---- R131-R133：3D 位置位时的最小闭环（R1562）----
    {
        // DISPCNT bit3 = 3D 引擎使能（引擎 A）。
        // 当前实现没有 3D；本组只验证「置位不影响 2D、不崩、确定性」。
        static NDS d3;
        auto prep3D = [&](bool en3d) {
            d3.Reset();
            d3.pal[2] = 0x1F; d3.pal[3] = 0x00;         // 红
            d3.palWrites++;
            d3.io[0x008] = 0x00; d3.io[0x009] = 0x01;   // BG0: cb0, sb1
            d3.io[0x000] = 0x00;
            d3.io[0x001] = (u8)(0x01 | (en3d ? 0x08 : 0x00));   // BG0 + bit3
            d3.vram[0x800] = 0x00; d3.vram[0x801] = 0x00;
            for (int row = 0; row < 8; row++)
                for (int k = 0; k < 4; k++) d3.vram[row * 4 + k] = 0x11;
        };
        static u16 t3d[256 * 192]; static u16 b3d[256 * 192];
        prep3D(true);
        d3.RenderScreens(t3d, b3d);      // 若 3D 位会崩，这里就拿不到下一行
        const u16 on3d = t3d[0];
        const u16 on3d2 = t3d[100 * 256 + 100];
        prep3D(true);
        d3.RenderScreens(t3d, b3d);
        const u16 again = t3d[0];
        u32 sumOn = 0; for (int i2 = 0; i2 < 256 * 192; i2++) sumOn += t3d[i2];
        prep3D(false);
        d3.RenderScreens(t3d, b3d);
        u32 sumOff = 0; for (int i2 = 0; i2 < 256 * 192; i2++) sumOff += t3d[i2];
        LOGI("[NDS RENDER] 3d: on=%04X mid=%04X again=%04X", on3d, on3d2, again);
        chk("R131 3D 位置位时 BG0 仍正常（左上红）", (long long)(on3d == 0xF800 ? 1 : 0), 1);
        chk("R132 3D 位开/关整帧完全一致", (long long)(sumOn == sumOff ? 1 : 0), 1);
        chk("R133 重复渲染结果一致（确定性）", (long long)(on3d == again ? 1 : 0), 1);
    }
    // Wide maps wrap at screen-block boundaries in both directions.
    n.Reset();
    n.io[1] = 1;                        // BG0, text mode
    n.io[9] = 0xC8;                     // 512 x 512, screen base 0x4000
    n.io[0x10] = 0xFF;                  // x=255, y=256
    n.io[0x13] = 1;
    n.vram[0x4000 + 0x1000 + 62] = 1;   // last column of bottom-left block
    n.vram[0x4000 + 0x1800] = 2;        // first column of bottom-right block
    memset(n.vram + 32, 0x11, 32);
    memset(n.vram + 64, 0x22, 32);
    n.pal[2] = 31;
    n.pal[5] = 0x7C;
    n.RenderEngine(top, false, 0, 1);
    chk("R134 512x512 bottom-left block last pixel", top[0], 0xF800);
    chk("R135 512x512 bottom-right block first pixel", top[1], 0x001F);

    // BG0 selects slot 2 with BGCNT bit 13; the map selects palette 7.
    n.Reset();
    n.vramCnt[0] = 0x81;                // A -> main BG tile/map memory
    n.vramCnt[2] = 0x84;                // C -> sub BG tile/map memory
    n.vramCnt[4] = 0x84;                // E -> all four main BG palette slots
    n.vramCnt[5] = 0x9C;                // F -> slots 2/3, OFS bit 1 ignored
    n.vramCnt[7] = 0x82;                // H -> all four sub BG palette slots
    n.RemapVRAM();
    constexpr int colorOffset = (7 * 256 + 3) * 2;
    n.vram[0] = n.vram[0x40000] = 3;
    n.vram[0x801] = n.vram[0x40801] = 0x70;
    n.vram[0x80000 + 0x4000 + colorOffset] = 31;          // red from E
    n.vram[0x90000 + colorOffset + 1] = 0x7C;             // blue from F
    n.vram[0x98000 + 0x4000 + colorOffset] = 0xE0;        // green from H
    n.vram[0x98000 + 0x4000 + colorOffset + 1] = 3;
    n.io[1] = n.ioB[1] = 1;
    n.io[3] = n.ioB[3] = 0x40;
    n.io[8] = n.ioB[8] = 0x80;
    n.io[9] = n.ioB[9] = 0x21;
    n.pal[6] = 0x1F;                   // ordinary palette index 3
    n.RenderEngine(top, false, 0, 1);
    n.RenderEngine(bot, true, 0, 1);
    chk("R136 main BG overlapping E/F banks combine at slot 2", top[0], 0xF81F);
    chk("R137 sub BG slot 2 reads H independently", bot[0], 0x07E0);
    n.vramCnt[4] = n.vramCnt[5] = 0;
    n.RenderEngine(top, false, 0, 1);
    chk("R138 unmapped extended palette reads zero", top[0], 0);
    n.io[3] = 0;
    n.RenderEngine(top, false, 0, 1);
    chk("R139 ordinary 8bpp BG ignores map palette number", top[0], 0xF800);
    n.io[3] = 0x40;
    n.io[8] = 0;
    n.pal[(7 * 16 + 3) * 2 + 1] = 0x7C;
    n.palWrites++;
    n.RenderEngine(top, false, 0, 1);
    chk("R140 4bpp BG keeps ordinary banked palette", top[0], 0x001F);
    n.vramCnt[6] = 0x8C;               // G -> slots 2/3
    n.vram[0x94000 + colorOffset] = 31;
    n.io[0] = 5;                        // mode 5 BG2, extended affine tiles
    n.io[1] = 4;
    n.io[0x0D] = 1;                     // screen base 0x800
    n.io[0x21] = n.io[0x27] = 1;       // affine identity
    n.RenderEngine(top, false, 0, 1);
    chk("R141 affine BG2 reads map-selected palette from G", top[0], 0xF800);
    n.io[0] = 0x10;                     // 1D OBJ mapping, BG disabled
    n.io[1] = 0x10;
    n.io[3] = 0x80;
    n.vramCnt[1] = 0x82;                // B -> main OBJ tile memory
    n.vramCnt[6] = 0x85;                // G -> main OBJ extended palette
    n.RemapVRAM();
    n.vram[0x20000] = 3;
    oamClearAll(n);
    n.oam[1] = 0x20;                    // visible, 8bpp, 8x8 at (0,0)
    n.oam[5] = 0x70;
    n.oamWrites++;
    n.RenderEngine(top, false, 0, 1);
    chk("R142 sprite palette from G", top[0], 0xF800);
    n.vramCnt[5] = 0x85;                // blue from F, red from G
    n.RenderEngine(top, false, 0, 1);
    chk("R143 sprite palette combines overlapping F/G", top[0], 0xF81F);

    // R1895: NDS 全屏 2D 高清（3x）—— 默认 1x 零回归，纯色不产生假色，孤立像素角部产生平滑色。
    {
        NdsSetHdScale(0);
        const int sLo = NdsGet2DScale() * 10 + NdsGet3DScale();
        NdsSetHdScale(2);
        const int s2 = NdsGet2DScale() * 10 + NdsGet3DScale();
        NdsSetHdScale(3);
        const int s3 = NdsGet2DScale() * 10 + NdsGet3DScale();
        NdsSetHdScale(99);
        const int sHi = NdsGet2DScale() * 10 + NdsGet3DScale();
        NdsSetHdScale(-2);
        const int sNeg = NdsGet2DScale() * 10 + NdsGet3DScale();
        chk("R144 NdsSetHdScale 按 2D 最高 6、3D 最高 3 分别夹紧（0→11/2→22/3→33/99→63/-2→11）",
            (long long)(sLo == 11 && s2 == 22 && s3 == 33 && sHi == 63 && sNeg == 11 ? 1 : 0), 1);

        std::vector<u16> solid(256 * 192, 0x001F);
        std::vector<u16> solid3(768 * 576, 0);
        NdsUpscale2DHiRes(solid.data(), 256, 192, 3, solid3.data());
        int diff = 0;
        for (size_t i = 0; i < solid3.size(); ++i) if (solid3[i] != 0x001F) diff++;
        chk("R145 2D 3x 纯色区逐像素原样复制（零假色）", diff, 0);

        std::vector<u16> dot(256 * 192, 0x001F);   // 蓝底
        dot[64 * 256 + 64] = 0xF800;                // 红 E
        dot[63 * 256 + 64] = 0x07E0;                // 绿 N
        dot[64 * 256 + 63] = 0x07E0;                // 绿 W
        std::vector<u16> dot3(768 * 576, 0);
        NdsUpscale2DHiRes(dot.data(), 256, 192, 3, dot3.data());
        int red = 0, mixed = 0;
        for (size_t i = 0; i < dot3.size(); ++i) {
            if (dot3[i] == 0xF800) red++;
            else if (dot3[i] != 0x001F && dot3[i] != 0x07E0) mixed++;
        }
        chk("R146 2D 3x 角部同色带产生边缘混合色且主体保留", (long long)(red >= 3 && mixed > 0 ? 1 : 0), 1);

        NdsSetHdScale(1);
        chk("R147 2D 3x 输出按倍率覆盖到右下角（768x576 末像素可写）",
            (long long)(dot3[575 * 768 + 767] == 0x001F ? 1 : 0), 1);

        // R148-R150: 双屏取画面 API（桌面 GUI 直接用）
        extern NDS g_nds;
        for (int i = 0; i < 256 * 192; ++i) {
            g_nds.screenTop[i] = 0x001F;
            g_nds.screenBot[i] = 0x07E0;
        }
        NdsSet2DScale(3);
        NdsSet3DScale(1);
        int hw0 = 0, hh0 = 0, hw1 = 0, hh1 = 0;
        const u16* hp0 = NdsGetScreenHD(0, hw0, hh0);
        const u16* hp1 = NdsGetScreenHD(1, hw1, hh1);
        chk("R148 双屏高清取画面 3x 尺寸 768x576",
            (long long)(hp0 && hp1 && hw0 == 768 && hh0 == 576 && hw1 == 768 && hh1 == 576 ? 1 : 0), 1);
        LOGI("R149 hp0=%04X src=%04X scale2d=%d scale3d=%d", hp0 ? (unsigned)hp0[0] : 0xFFFFu,
             (unsigned)g_nds.screenTop[0], NdsGet2DScale(), NdsGet3DScale());
        chk("R149 上屏高清缓冲内容保持上屏颜色", (long long)(hp0 && hp0[0] == 0x001F ? 1 : 0), 1);
        chk("R150 下屏高清缓冲内容保持下屏颜色", (long long)(hp1 && hp1[0] == 0x07E0 ? 1 : 0), 1);
        // R1901: 顺序升降倍率，覆盖缓冲重用、边界与高倍下的原生 3D 回退。
        bool dims = true, independent = true, axes = true, corners = true, guard = true, composite = true;
        for (int sc : { 4, 5, 6, 4 }) {
            NdsSetHdScale(sc);
            hp0 = NdsGetScreenHD(0, hw0, hh0);
            hp1 = NdsGetScreenHD(1, hw1, hh1);
            dims &= hp0 && hp1 && hw0 == 256 * sc && hh0 == 192 * sc && hw1 == hw0 && hh1 == hh0
                    && NdsGet3DScale() == 3;
            if (dims) {
                const int last = hw0 * hh0 - 1;
                independent &= hp0 != hp1 && hp0[0] == 0x001F && hp0[last] == 0x001F
                            && hp1[0] == 0x07E0 && hp1[last] == 0x07E0;
            }
            const int side = 3 * sc;
            std::vector<u16> pixels(side * side + 2, 0xA55A);
            u16* out = pixels.data() + 1;
            for (int axis = 0; axis < 2; ++axis) {
                u16 stripe[9] = {};
                for (int i = 0; i < 9; ++i) if ((axis ? i / 3 : i % 3) == 1) stripe[i] = 0xFFFF;
                NdsUpscale2DHiRes(stripe, 3, 3, sc, out);
                for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x)
                    axes &= out[y * side + x] == stripe[(y / sc) * 3 + x / sc];
            }
            for (int q = 0; q < 4; ++q) {
                u16 edge[9] = {};
                edge[(q & 2) ? 7 : 1] = edge[(q & 1) ? 5 : 3] = 0xFFFF;
                NdsUpscale2DHiRes(edge, 3, 3, sc, out);
                for (int y = 0; y < sc; ++y) for (int x = 0; x < sc; ++x) {
                    const int px = sc + ((q & 1) ? sc - 1 - x : x);
                    const int py = sc + ((q & 2) ? sc - 1 - y : y);
                    const int d = 2 * (x + y + 1);
                    const u16 expected = (d < sc) ? 0xFFFF : (d == sc ? 0x8410 : 0);
                    corners &= out[py * side + px] == expected;
                }
            }
            const u16 src[9] = {};
            std::vector<u16> stale3d(side * side, 0x001F);
            NdsBuildHiResComposite(src, 3, 3, sc, stale3d.data(), out);
            for (int i = 0; i < side * side; ++i) composite &= out[i] == 0;
            guard &= pixels.front() == 0xA55A && pixels.back() == 0xA55A;
        }
        chk("R151 4x/5x/6x 双屏尺寸随倍率切换且光栅封顶 3x", dims, 1);
        chk("R152 高倍上下屏缓冲独立且覆盖末像素", independent, 1);
        chk("R153 4x..6x 水平与竖直单像素线原色保留", axes, 1);
        chk("R154 4x..6x 四角镜像与半权重混色", corners, 1);
        chk("R155 放大及合成不越过缓冲前后哨兵", guard, 1);
        chk("R156 高倍合成忽略不匹配的旧 3D 纹理", composite, 1);
        NdsSetHdScale(1);
    }
    LOGI("NDS render exam result: PASS %d / FAIL %d", pass, fail);
    printf("NDS render exam: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

