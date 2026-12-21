// ============================================================================
// src/exams/gb_gba_exams.cpp —— R1784: 从 src/main.cpp 拆出的 GB/GBA 自测与色彩考卷
// ============================================================================
#include "exams_common.h"
#include "exams_decls.h"
#include "ui/display.h"
#include <fstream>

int RunGbSelfTest(const std::string& expectPath, int maxFrames)
{
    std::vector<std::pair<u32, u32>> want;      // (tag, 16 位值)
    {
        FILE* f = FileOpenUTF8(expectPath.c_str(), "rb");
        if (!f) { LOGE("GB 自检: 读不到期望表 %s ⇒ 先跑 tools/gbtest.py", expectPath.c_str()); return 3; }
        char line[128];
        while (fgets(line, sizeof(line), f)) {
            if (line[0] == '#' || !strncmp(line, "PIX", 3)) continue;   // ★ PIX 行是像素探针，不当 tag（漏过滤会把 9 行叠成 1 条假期望）
            char tag[8] = {0};
            unsigned v = 0;
            if (sscanf(line, "%4s 0x%X", tag, &v) == 2)
                want.push_back({ (u32)((u8)tag[0] << 24 | (u8)tag[1] << 16 | (u8)tag[2] << 8 | (u8)tag[3]), v });
        }
        fclose(f);
    }
    if (want.empty()) { LOGE("GB 自检: 期望表为空 ⇒ 判失败"); return 3; }
    std::vector<std::tuple<int,int,int>> pix;      // ★ 像素探针：x, y, 期望灰度档 0-3
    std::vector<std::tuple<int,int,unsigned>> pixc; // ★ 第 88 轮：CGB 真彩探针（fbC RGB555）
    {
        FILE* f2 = FileOpenUTF8(expectPath.c_str(), "rb");
        if (f2) {
            char line[128];
            while (fgets(line, sizeof(line), f2)) {
                int x = 0, y = 0, s = -1;
                unsigned c = 0;
                if (!strncmp(line, "PIX ", 4) && sscanf(line + 4, "%d %d %d", &x, &y, &s) == 3)
                    pix.push_back(std::make_tuple(x, y, s));
                else if (!strncmp(line, "PIXC ", 5) && sscanf(line + 5, "%d %d 0x%X", &x, &y, &c) == 3)
                    pixc.push_back(std::make_tuple(x, y, c));
            }
            fclose(f2);
        }
    }
    int fr = 0;
    for (; fr < maxFrames; fr++) {
        g_gb.RunFrame();
        u32 mk = g_gb.Rd16(0xC000) | ((u32)g_gb.Rd16(0xC002) << 16);
        if (mk == 0x31544247u) break;           // "GBT1"（WRAM 小端）
    }
    // ★ 标记写于帧中段 ⇒ 该帧前半的画面还是旧配置；再跑一整帧才是寄存器定稿后的完整画面
    //   （与 GBA 自检器同一条教训：采样时机 ≠ 渲染器 bug）
    if (fr < maxFrames) g_gb.RunFrame();
    u32 mk = g_gb.Rd16(0xC000) | ((u32)g_gb.Rd16(0xC002) << 16);
    LOGI("GB 自检: 跑了 %d 帧，PC=0x%04X 指令数=%llu 标记=0x%08X%s",
         fr + 1, g_gb.pc, (unsigned long long)g_gb.instrCount, mk,
         mk == 0x31544247u ? "" : "  ★夹具没跑完");
    std::vector<std::pair<u32, u32>> got;
    for (u16 o = 0xC100; o + 6 <= 0xC200; o += 6) {
        u32 tag = ((u32)g_gb.Rd(o) << 24) | ((u32)g_gb.Rd((u16)(o + 1)) << 16)      // ★ 大端拼 tag
                | ((u32)g_gb.Rd((u16)(o + 2)) << 8) | (u32)g_gb.Rd((u16)(o + 3));
        if (!tag) break;
        got.push_back({ tag, g_gb.Rd16((u16)(o + 4)) });
    }
    LOGI("GB 自检: 夹具交回 %zu 条实测值", got.size());
    int pass = 0, fail = 0, miss = 0;
    for (auto& w : want) {
        bool found = false;
        for (auto& g2 : got) {
            if (g2.first != w.first) continue;
            found = true;
            char nm[5] = { (char)(w.first >> 24), (char)(w.first >> 16), (char)(w.first >> 8), (char)w.first, 0 };
            if (g2.second == w.second) { pass++; LOGI("  PASS %-4s = 0x%04X", nm, g2.second); }
            else { fail++; LOGE("  FAIL %-4s 期望=0x%04X 实测=0x%04X", nm, w.second, g2.second); }
            break;
        }
        if (!found) { miss++; LOGE("  FAIL 缺项"); }
    }
    for (auto& pk : pixc) {                       // ★ 第 88 轮：CGB 真彩探针（fbC RGB555）
        int x = std::get<0>(pk), y = std::get<1>(pk);
        unsigned w = std::get<2>(pk);
        u16 g = g_gb.fbC[y * 160 + x];
        if ((unsigned)g == w) { pass++; LOGI("  PASS PIXC (%3d,%3d) = 0x%04X", x, y, g); }
        else { fail++; LOGE("  FAIL PIXC (%3d,%3d) 期望=0x%04X 实测=0x%04X", x, y, w, g); }
    }
    for (auto& pk : pix) {                        // ★ 像素探针对帧缓冲（灰度档 0-3）
        int x = std::get<0>(pk), y = std::get<1>(pk), w = std::get<2>(pk);
        u8 g = g_gb.fb[y * 160 + x];
        if ((int)g == w) { pass++; LOGI("  PASS PIX (%3d,%3d) = %d", x, y, g); }
        else { fail++; LOGE("  FAIL PIX (%3d,%3d) 期望=%d 实测=%d", x, y, w, g); }
    }
    // R983: changing tile data must change the GB picture
    {
        static u8 gvsave[0x2000];
        for (int i = 0; i < 0x2000; i++) gvsave[i] = g_gb.vram[i];
        auto gbHash = [&]() -> unsigned long long {
            unsigned long long h = 1469598103934665603ULL;
            for (int i = 0; i < 160 * 144; i++) { h ^= (unsigned long long)g_gb.fb[i]; h *= 1099511628211ULL; }
            return h;
        };
        for (int i = 0; i < 0x2000; i++) g_gb.vram[i] = 0x00;
        g_gb.bgp = 0xE4;   // 恒等映射：索引 0->0, 1->1
        for (int y = 0; y < 144; y++) g_gb.RenderLine(y);
        const unsigned long long gOff = gbHash();
        for (int i = 0; i < 16; i++) g_gb.vram[i] = 0xFF;   // tile 0 全实心
        for (int y = 0; y < 144; y++) g_gb.RenderLine(y);
        const unsigned long long gOn = gbHash();
        if (gOff != gOn) { pass++; LOGI("  PASS GB SCREEN P3 tile 数据影响画面 off=%llX on=%llX", gOff, gOn); }
        else { fail++; LOGE("  FAIL GB SCREEN P3 tile 数据未影响画面 %llX", gOff); }
        for (int i = 0; i < 0x2000; i++) g_gb.vram[i] = gvsave[i];
    }
    LOGI("GB 自检结论: PASS %d / FAIL %d / 缺项 %d（期望 %zu 条 + 像素 %zu 个 + 真彩 %zu 个）", pass, fail, miss, want.size(), pix.size(), pixc.size());
    if (pass + fail == 0) return 3;
    return (fail || miss) ? 2 : 0;
}

int RunGbaSelfTest(const std::string& expectPath, int maxFrames, const std::string& shotPrefix, int savMode)
{
    // ★ 第 80 轮：savMode = 夹具邮箱（写进 IWRAM+8）：0=SRAM 直通用例 / 1=FLASH 命令用例 / 2=EEPROM 位流用例。
    //   同一份 ROM 按 CLI 的 --gba-backup + --gba-savmode 组合跑三遍，分别对三张期望表。
    *(u32*)&g_gba.iwram[8] = (u32)savMode;
    // ① 读期望表
    std::vector<std::pair<u32, u32>> want;
    {
        FILE* f = FileOpenUTF8(expectPath.c_str(), "rb");
        if (!f) { LOGE("GBA 自检: 读不到期望表 %s ⇒ 先跑 tools/gbademo.py", expectPath.c_str()); return 3; }
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
            char tag[8] = {0};
            unsigned v = 0;
            if (sscanf(line, "%4s 0x%X", tag, &v) == 2 && tag[3])
                want.push_back({ (u32)((u8)tag[0] << 24 | (u8)tag[1] << 16 | (u8)tag[2] << 8 | (u8)tag[3]), v });
        }
        fclose(f);
    }
    std::vector<std::tuple<int,int,u16>> pix;      // 像素探针：x, y, 期望 RGB565
    std::vector<int> audTable;                     // ★ 第 78 轮：AUD 行 = FIFO 应被重放的**有符号 8 位**序列
    int audHold = 0;                               // AUDH 行 = 每个字节保持多少个输出样本
    // ★ 第 81/82 轮：多相位像素探针 —— PIX = 相位 1（主标记后）；PIX2..PIX8 = 相位 2-8，
    //   每个相位由夹具写标记 0x484D4450+n 到 IWRAM+4（gbademo 的相位 2 标记恰为 0x484D4452 ⇒ 天然兼容）。
    std::vector<std::tuple<int,int,u16>> phasePix[9];
    int phaseMax = 1;
    {
        FILE* f2 = FileOpenUTF8(expectPath.c_str(), "rb");
        if (f2) {
            char line[256];
            while (fgets(line, sizeof(line), f2)) {
                int x = 0, y = 0; unsigned v = 0;
                int ph = 0;
                if (!strncmp(line, "PIX ", 4) && sscanf(line + 4, "%d %d 0x%X", &x, &y, &v) == 3) ph = 1;
                else for (int n = 2; n <= 8; n++) {
                    char tag[8]; snprintf(tag, sizeof(tag), "PIX%d ", n);
                    if (!strncmp(line, tag, 5) && sscanf(line + 5, "%d %d 0x%X", &x, &y, &v) == 3) { ph = n; break; }
                }
                if (ph) { phasePix[ph].push_back(std::make_tuple(x, y, (u16)v)); if (ph > phaseMax) phaseMax = ph; }
                int sv = 0;
                if (!strncmp(line, "AUD ", 4) && sscanf(line + 4, "%d", &sv) == 1) audTable.push_back(sv);
                if (!strncmp(line, "AUDH ", 5) && sscanf(line + 5, "%d", &sv) == 1) audHold = sv;
            }
            fclose(f2);
        }
        pix = phasePix[1];
    }
    if (want.empty()) { LOGE("GBA 自检: 期望表为空 ⇒ 判失败（零条不许当通过）"); return 3; }
    LOGI("GBA 自检: 期望 %zu 条 + 像素探针 %zu 个 + 音频序列 %zu 个（%s）",
         want.size(), pix.size(), audTable.size(), expectPath.c_str());
    // 音频取证环：每帧把混音环里的样本抽出来存进"最近 4096 帧"，供后面的平台序列比对
    static const int kCap = 4096;
    static short cap[kCap * 2];
    int capCnt = 0;                                    // 已存帧数（环形，保留最近）
    auto DrainAudio = [&]() {
        short tmp[2048 * 2];
        int n;
        while ((n = g_gba.snd.PopOut(2048, tmp)) > 0) {
            for (int k = 0; k < n; k++) {
                cap[capCnt * 2] = tmp[k * 2];
                cap[capCnt * 2 + 1] = tmp[k * 2 + 1];
                capCnt = (capCnt + 1) % kCap;
            }
        }
    };
    // ② 跑帧，直到夹具写完成标记；再逐相位等标记（第 n 相位标记 = 0x484D4450+n 写到 IWRAM+4）
    u32 done = 0;
    int fr = 0;
    static u16 fbPhase[9][240 * 160];              // ★ 第 81/82 轮：各相位定稿画面留档（1-8）
    bool haveFb[9] = {};
    int  phaseGot = 0;
    for (; fr < maxFrames; fr++) {
        GbaApplyKeys(fr);
        g_gba.RunFrame();
        DrainAudio();
        if (!haveFb[1]) {
            done = *(u32*)&g_gba.iwram[0];                     // 完成标记就在 IWRAM 偏移 0
            if (done == 0x484D4453u) {
                // ★ 夹具是在"某一帧的中途"写完标记并配好显示寄存器的 ⇒ 本帧前半部分还是 setup 之前的黑屏。
                //   再渲染**一整帧**才取像素，保证 fb 里是寄存器定稿后的完整画面（实测：不补这一帧时
                //   第 100 行以下已有图、以上全黑，看着像渲染器坏了，其实是采样时机错了）。
                g_gba.RunFrame();
                DrainAudio();
                memcpy(fbPhase[1], g_gba.fb, sizeof(fbPhase[1]));
                haveFb[1] = true;
                phaseGot = 1;
                LOGI("GBA 自检: 相位 1 定稿（第 %d 帧画面已留档）", fr + 1);
                if (phaseMax <= 1) break;                      // 无后续相位 ⇒ 直接收工
                continue;
            }
        } else if (phaseGot < phaseMax) {
            u32 mk = *(u32*)&g_gba.iwram[4];
            int want = phaseGot + 1;
            if (mk == (u32)(0x484D4450 + want)) {
                g_gba.RunFrame();
                DrainAudio();
                memcpy(fbPhase[want], g_gba.fb, sizeof(fbPhase[want]));
                haveFb[want] = true;
                phaseGot = want;
                LOGI("GBA 自检: 相位 %d 定稿（第 %d 帧）", want, fr + 1);
                if (phaseGot >= phaseMax) break;
            }
        }
    }
    LOGI("GBA 自检: 跑了 %d 帧，PC=0x%08X 指令数=%llu 标记=0x%08X%s",
         fr + 1, g_gba.cpu.r[15], (unsigned long long)g_gba.cpu.instrCount, done,
         done == 0x484D4453u ? "" : "  ★夹具没跑完（下面按缺项判失败）");
    LOGI("GBA 自检中断态: IE=0x%04X IF=0x%04X IME=%d CPSR=0x%08X（I=%d F=%d T=%d 模式=0x%02X）已取 IRQ=%llu",
         g_gba.IoRead(0x200, 2), g_gba.IoRead(0x202, 2), (int)g_gba.IoRead(0x208, 2), g_gba.cpu.cpsr,
         (g_gba.cpu.cpsr >> 7) & 1, (g_gba.cpu.cpsr >> 6) & 1, (g_gba.cpu.cpsr >> 5) & 1,
         g_gba.cpu.cpsr & 0x1F, (unsigned long long)g_gba.irqTaken);
    if (shotPrefix.size()) {
        static u32 buf32[240 * 160];
        for (int i = 0; i < 240 * 160; i++) {
            u16 c = g_gba.fb[i];
            u32 r = (c >> 11) & 0x1F, g2 = (c >> 6) & 0x1F, b = c & 0x1F;
            buf32[i] = 0xFF000000u | ((r * 255 / 31) << 16) | ((g2 * 255 / 31) << 8) | (b * 255 / 31);
        }
        char bmp[600];
        snprintf(bmp, sizeof(bmp), "%s.bmp", shotPrefix.c_str());
        if (SaveBmp32(bmp, (const u8*)buf32, 240, 160, true)) LOGI("GBA 自检: 帧缓冲已导出 %s", bmp);
    }
    // ③ 读结果表并逐条比对
    std::vector<std::pair<u32, u32>> got;
    for (u32 o = 0x400; o + 8 <= sizeof(g_gba.iwram); o += 8) {
        u32 tag = *(u32*)&g_gba.iwram[o], val = *(u32*)&g_gba.iwram[o + 4];
        if (!tag) break;
        got.push_back({ tag, val });
    }
    LOGI("GBA 自检: 夹具交回 %zu 条实测值", got.size());
    int pass = 0, fail = 0, miss = 0;
    for (const auto& w : want) {
        bool found = false;
        for (const auto& g2 : got) {
            if (g2.first != w.first) continue;
            found = true;
            char nm[5] = { (char)(w.first >> 24), (char)(w.first >> 16), (char)(w.first >> 8), (char)w.first, 0 };
            if (g2.second == w.second) { pass++; LOGI("  PASS %-4s = 0x%08X", nm, g2.second); }
            else { fail++; LOGE("  FAIL %-4s 期望=0x%08X 实测=0x%08X", nm, w.second, g2.second); }
            break;
        }
        if (!found) { miss++; LOGE("  FAIL 缺项（夹具没交回该条）"); }
    }
    // 反向检查：夹具交回但期望表没有的标签 ⇒ 说明两边不同步
    for (const auto& g2 : got) {
        bool known = false;
        for (const auto& w : want) if (w.first == g2.first) { known = true; break; }
        if (!known) {
            char nm[5] = { (char)(g2.first >> 24), (char)(g2.first >> 16), (char)(g2.first >> 8), (char)g2.first, 0 };
            LOGW("  ★ 意外标签 %-4s = 0x%08X（期望表里没有 ⇒ 脚本与 ROM 不同步）", nm, g2.second);
        }
    }
    // ④ 像素探针（PPU 的独立实现对照：期望由 Python 按"我想要的画面"算，不是照抄渲染器）
    //    每个相位对自己的定稿留档画面判；没等到标记的相位按缺项判失败。
    for (int ph = 1; ph <= phaseMax; ph++) {
        const char* ptag = ph == 1 ? "PIX" : nullptr;
        char tagbuf[8];
        if (!ptag) { snprintf(tagbuf, sizeof(tagbuf), "PIX%d", ph); ptag = tagbuf; }
        if (!haveFb[ph]) {
            fail += (int)phasePix[ph].size();
            LOGE("  FAIL %s 相位 %d 未到（夹具没写标记 0x484D4450+%d）⇒ %zu 个探针全缺",
                 ptag, ph, ph, phasePix[ph].size());
            continue;
        }
        for (size_t k = 0; k < phasePix[ph].size(); k++) {
            int x = std::get<0>(phasePix[ph][k]), y = std::get<1>(phasePix[ph][k]);
            u16 w = std::get<2>(phasePix[ph][k]);
            if (x < 0 || x >= 240 || y < 0 || y >= 160) { fail++; LOGE("  FAIL %s 坐标越界 (%d,%d)", ptag, x, y); continue; }
            u16 g = fbPhase[ph][y * 240 + x];
            if (g == w) { pass++; LOGI("  PASS %s (%3d,%3d) = 0x%04X", ptag, x, y, g); }
            else { fail++; LOGE("  FAIL %s (%3d,%3d) 期望=0x%04X 实测=0x%04X", ptag, x, y, w, g); }
        }
    }
    // ⑤ 音频取证（第 78 轮）：期望 = "每个 FIFO 字节被保持 hold 个样本，值依次为 AUD 行"。
    //   ★ 这里断言的是**字节顺序（Data0 最先）、有符号解释、定时器消费速率、50%/100% 比例** —— 都有 GBATEK 原文；
    //     绝对幅度（×256 / ×128）是本核心约定，见 gba_sound.h 顶部。
    if (audHold && !audTable.empty()) {
        int start = -1;
        const short want0 = (short)audTable[0];
        for (int i = 0; i + audHold <= kCap; i++) {
            bool head = true;
            for (int k = 0; k < audHold && head; k++)
                if (cap[((i + k) % kCap) * 2] != want0 || cap[((i + k) % kCap) * 2 + 1] != want0) head = false;
            if (head) { start = i; break; }
        }
        if (start < 0) {
            int peak = 0, nz = 0;
            for (int i = 0; i < kCap; i++) {
                int a = cap[i * 2] < 0 ? -cap[i * 2] : cap[i * 2];
                if (a > peak) peak = a;
                if (cap[i * 2]) nz++;
            }
            fail++;
            LOGE("  FAIL AUD 序列未出现（期望首平台=%d）；诊断: 已产样本=%llu FIFO弹出A=%llu DMA请求A=%llu "
                 "sndcntX=0x%04X sndcntH=0x%04X fifoA.cnt=%d 捕获峰值=%d 非零样本=%d/%d",
                 (int)want0, (unsigned long long)g_gba.snd.samplesOut,
                 (unsigned long long)g_gba.snd.fifoPopA, (unsigned long long)g_gba.snd.dmaReqA,
                 g_gba.snd.sndcntX, g_gba.snd.sndcntH, g_gba.snd.fifoA.cnt, peak, nz, kCap);
        } else {
            int bad = 0, firstBad = -1;
            for (size_t j = 0; j < audTable.size(); j++) {
                for (int k = 0; k < audHold; k++) {
                    int idx = (start + (int)j * audHold + k) % kCap;
                    if (cap[idx * 2] != (short)audTable[j] || cap[idx * 2 + 1] != (short)audTable[j]) {
                        if (firstBad < 0) firstBad = (int)j;
                        bad++;
                        break;
                    }
                }
            }
            if (bad) { fail++; LOGE("  FAIL AUD 第 %d 个平台起不符（%d 处不匹配，hold=%d）", firstBad, bad, audHold); }
            else { pass++; LOGI("  PASS AUD %zu 个平台 × %d 样本（首个平台起点 %d，FIFO 消费次数 A=%llu）",
                                audTable.size(), audHold, start, (unsigned long long)g_gba.snd.fifoPopA); }
        }
    }
    // R986: changing tile data must change the GBA picture
    {
        static u8 gvs[0x18000];
        for (int i = 0; i < 0x18000; i++) gvs[i] = g_gba.vram[i];
        auto gbHash = [&]() -> unsigned long long {
            unsigned long long h = 1469598103934665603ULL;
            for (int i = 0; i < 240 * 160; i++) { h ^= (unsigned long long)g_gba.fb[i]; h *= 1099511628211ULL; }
            return h;
        };
        for (int i = 0; i < 0x18000; i++) g_gba.vram[i] = 0x00;
        g_gba.pal[0] = 0x00; g_gba.pal[1] = 0x00; g_gba.pal[2] = 0xFF; g_gba.pal[3] = 0x7F;
        g_gba.dispcnt = 0x0100;                       // mode 0 + BG0 使能
        g_gba.IoWrite(0x000, 0x0100, 2);
        g_gba.IoWrite(0x008, 0x0100, 2);               // R986b: BG0CNT 屏幕基址 = 块 1 (0x0800)，避开 tile 数据
    g_gba.vram[0x800] = 0x00; g_gba.vram[0x801] = 0x00;   // BAT[0] -> tile 0, pal 0
        g_gba.IoWrite(0x010, 0x0000, 2);               // BG0HOFS
        g_gba.IoWrite(0x012, 0x0000, 2);               // BG0VOFS
        for (int y = 0; y < 160; y++) g_gba.RenderLine(y);
        const unsigned long long gOff = gbHash();
        for (int r = 0; r < 8; r++) for (int b = 0; b < 4; b++) g_gba.vram[r * 4 + b] = 0x11;   // R987: 索引 1（调色板 0 的 1 号色）
    g_gba.pal[2] = 0xFF; g_gba.pal[3] = 0x7F;
        for (int y = 0; y < 160; y++) g_gba.RenderLine(y);
        const unsigned long long gOn = gbHash();
        LOGI("  GBA P3 probe: dispcnt=%04X io0=%04X io8=%04X fb0=%04X fb240=%04X bat=%02X%02X pal2=%04X", (unsigned)g_gba.dispcnt, (unsigned)g_gba.IoRead(0x000, 2), (unsigned)g_gba.IoRead(0x008, 2), g_gba.fb[0], g_gba.fb[240], g_gba.vram[0x801], g_gba.vram[0x800], g_gba.pal[2]);   // R987
        if (gOff != gOn) { pass++; LOGI("  PASS GBA SCREEN P3 tile 数据影响画面 off=%llX on=%llX", gOff, gOn); }
        else { fail++; LOGE("  FAIL GBA SCREEN P3 tile 数据未影响画面 %llX", gOff); }
        for (int i = 0; i < 0x18000; i++) g_gba.vram[i] = gvs[i];
    }
    LOGI("GBA 自检结论: PASS %d / FAIL %d / 缺项 %d（期望 %zu 条 + 像素 %zu 个 + 相位数 %d + 音频平台 %zu 个）",
         pass, fail, miss, want.size(), pix.size(), phaseMax, audTable.size());
    if (pass + fail == 0) return 3;                        // 一条都没判 ⇒ 不许当通过
    return (fail || miss) ? 2 : 0;
}

int RunColorExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkU = [&](const char* what, uint32_t got, uint32_t want) {
        if (got == want) { pass++; LOGI("  PASS %s = %06X", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%06X 实测=%06X", what, want, got); }
    };
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    // C1 全 0 = 恒等（关掉时不能有任何色偏）
    chkU("C1 全 0 恒等", DisplayAdjustColor(0x00123456u, 0, 0, 0), 0x00123456u);
    // C2/C3 亮度端点
    chkU("C2 亮度 +100 到白", DisplayAdjustColor(0x00808080u, 100, 0, 0), 0x00FFFFFFu);
    chkU("C3 亮度 -100 到黑", DisplayAdjustColor(0x00808080u, -100, 0, 0), 0x00000000u);
    // C4 对比度 -100 收成中灰
    chkU("C4 对比度 -100 收成中灰", DisplayAdjustColor(0x00204060u, 0, -100, 0), 0x00808080u);
    // C5 饱和度 -100 变灰
    {
        const uint32_t g1 = DisplayAdjustColor(0x00FF0000u, 0, 0, -100);
        const long long rr = (g1 >> 16) & 0xFF, gg = (g1 >> 8) & 0xFF, bb = g1 & 0xFF;
        chk("C5 饱和度 -100 三通道相等", (rr == gg && gg == bb) ? 1 : 0, 1);
    }
    // C6 灰色加饱和仍是灰（灰的灰度为自身）
    chkU("C6 灰色饱和 +100 不变", DisplayAdjustColor(0x00808080u, 0, 0, 100), 0x00808080u);
    // C7 对比度 +100 拉满
    chkU("C7 对比度 +100 拉满", DisplayAdjustColor(0x00C0C0C0u, 0, 100, 0), 0x00FFFFFFu);
    // C8~C10 步进与回绕
    chk("C8 步进 90→100", DisplayNextColorStep(90, 1), 100);
    chk("C9 步进 100 回绕 -100", DisplayNextColorStep(100, 1), -100);
    chk("C10 步进 -100 回绕 100", DisplayNextColorStep(-100, -1), 100);
    LOGI("色彩考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("色彩考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

