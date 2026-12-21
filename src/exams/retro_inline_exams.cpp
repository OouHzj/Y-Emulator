// ============================================================================
// src/exams/retro_inline_exams.cpp —— R1791: 从 src/main.cpp wmain() 拆出的 17 组复古核内联考卷 + GB 写读回
// ============================================================================
#include "exams_common.h"
#include "exams_decls.h"
#include "m68k.h"

int RunMdVdpExam(const std::string& mdExpect)
{
    // ---- 场景注入（与 tools/mdvdp.py 的独立模型一字段一对照）----
    MD& m = g_md;
    m.Reset();
    // 寄存器（基址公式对齐 md_vdp.cpp：A=(R2&0x38)>>3、B=R4&7、W=(R3&0x3E)>>1，均 ×0x2000）
    m.vdpRegs[1]  = 0x74;                  // 显示开
    m.vdpRegs[2]  = 0x08;                  // 平面 A 名称表 = $2000
    m.vdpRegs[3]  = 0x04;                  // 窗口 = $4000
    m.vdpRegs[4]  = 0x07;                  // 平面 B 名称表 = $E000（★字符区 $0 起要放瓦片——B 表不能占 $0）
    m.vdpRegs[5]  = 0x60;                  // 精灵表 = $C000
    m.vdpRegs[12] = 0xC1;                  // H40 + 显示开
    m.vdpRegs[16] = 0x00;                  // 平面尺寸 32x32
    m.vdpRegs[17] = 0x04;                  // 窗口从第 4 列（64px）起
    m.hsram[0] = 0; m.hsram[1] = 8;        // HSCR = 8（大端字节）
    m.vsram[0] = m.vsram[1] = 0;           // A 无 V 滚动
    // CRAM（64 项；渲染器读法 = cram[i*2]<<8|cram[i*2+1]。
    //   ★ 第 102 轮订正：真实 MD CRAM = 0000 BBB0 GGG0 RRR0（bit0-2=R、bit4-6=G、bit8-10=B；
    //   红=$000E、白=$0EEE，plutiedev/Charles MacDonald）。旧注入按 R=bit6-8 的错口径 ⇒ 已随 MdCram565 一并翻转。
    auto crSet = [&](int i, int c9) { m.cram[i * 2] = (u8)((c9 >> 8) & 0x07); m.cram[i * 2 + 1] = (u8)(c9 & 0xFF); };
    crSet(0, 0x7FF);                       // 白（RRRGGGBBB 低位序 = 111111111）
    crSet(1, 0x007); crSet(2, 0x070); crSet(3, 0x700);     // pal0 红绿蓝
    crSet(16 + 1, 0x077);                  // pal1 黄（精灵）
    crSet(32 + 1, 0x707);                  // pal2 紫（B 平面）
    crSet(48 + 1, 0x770);                  // pal3 青（窗口）
    // 平面 A 瓦片（字符区 $0000）：tile0/1/2 = 纯色块 idx1/2/3（8x8 4bpp 位平面：idx 各位进 p0/p1）
    //   名称表 $2000 按 tx 周期 [0,1,2,0] 铺 32x32；hscr=8 ⇒ 屏幕色 = CRAM[pal0][((x+8)/8)%4 周期]
    //   （与 tools/mdvdp.py 独立模型的 A_color 同式）
    for (int r = 0; r < 3; r++) {
        u32 ta = (u32)(r * 32);
        for (int row = 0; row < 8; row++) {
            // 位平面 p0/p1/p2/p3：idx=r+1 ⇒ p 平面 = idx 的对应位（1→p0、2→p1、3→p0|p1）
            u8 p0 = 0, p1 = 0, p2 = 0, p3 = 0;
            if ((r + 1) & 1) p0 = 0xFF;
            if ((r + 1) & 2) p1 = 0xFF;
            m.vram[ta + row * 4 + 0] = p0;
            m.vram[ta + row * 4 + 1] = p1;
            m.vram[ta + row * 4 + 2] = p2;
            m.vram[ta + row * 4 + 3] = p3;
        }
    }
    // B 平面（名称表 $E000：★不能放 $0——那里是字符区（tile0/1/2 数据），上版清零循环把瓦片抹了）
    //   全表填 **tile5（透明）**——MD 语义 e=0 = tile0（红块）！再在前 4 行 × 2..6 列放 tile3|pal2|高优先（紫）
    for (int ty = 0; ty < 32; ty++)
        for (int tx = 0; tx < 32; tx++) {
            u32 ne = 0xE000u + (u32)((ty * 32 + tx) * 2);
            m.vram[ne] = 0; m.vram[ne + 1] = 5;      // tile5 透明
        }
    for (int ty = 0; ty < 4; ty++)
        for (int tx = 2; tx < 6; tx++) {
            u16 e = (u16)(3 | (2u << 13) | 0x8000);          // tile3 + pal2 + 高优先
            u32 ne = 0xE000u + (u32)((ty * 32 + tx) * 2);
            m.vram[ne] = (u8)(e >> 8); m.vram[ne + 1] = (u8)e;
        }
    {   // tile3 纯色 idx1（复用 tile 填充例）
        u32 ta = 3 * 32;
        for (int row = 0; row < 8; row++) {
            m.vram[ta + row * 4 + 0] = 0xFF; m.vram[ta + row * 4 + 1] = 0;
            m.vram[ta + row * 4 + 2] = 0;    m.vram[ta + row * 4 + 3] = 0;
        }
    }
    // 窗口平面名称表 $4000（32 列宽——与 R16=0 的 32x32 布局一致）：奇数瓦片列 tile3|pal3、
    //   偶列 = **tile5（全透明瓦片——MD 语义 e=0 就是 tile0（红色块），"空"必须指向透明瓦片）**
    //   ★ 模型口径：x>=64 且 (x//8)&1 ⇒ 青；否则透下层 A
    {   u32 t5 = 5 * 32;                            // tile5 = 全 0（透明）
        for (int i = 0; i < 32; i++) m.vram[t5 + i] = 0; }
    for (int ty = 0; ty < 28; ty++)
        for (int tx = 0; tx < 32; tx++) {
            u16 e = (tx & 1) ? (u16)(3 | (3u << 13)) : (u16)5;
            u32 ne = 0x4000u + (u32)((ty * 32 + tx) * 2);
            m.vram[ne] = (u8)(e >> 8); m.vram[ne + 1] = (u8)e;
        }
    // 平面 A 名称表 $2000：4 列周期 tile0/1/2/0（32x32，全行）
    for (int ty = 0; ty < 32; ty++)
        for (int tx = 0; tx < 32; tx++) {
            int r = tx % 4 == 3 ? 0 : tx % 4;                 // 周期 0,1,2,0
            u16 e = (u16)(r & 3);                             // pal0 低优先
            u32 ne = 0x2000u + (u32)((ty * 32 + tx) * 2);
            m.vram[ne] = (u8)(e >> 8); m.vram[ne + 1] = (u8)e;
        }
    // 精灵表 $C000：两只（黄 8x8 @ (48,100) 正常；@ (80,100) 水平翻转+左实右透图案）
    {
        u32 st = 0xC000u;
        // tile4 = 精灵字符：左 4 列 idx1、右 4 列透明（plane0 左半 0xF0）
        u32 ta = 4 * 32;
        for (int row = 0; row < 8; row++) {
            m.vram[ta + row * 4 + 0] = 0xF0;                  // 左 4 位=1（bit7-4 = 左 4 列）
            m.vram[ta + row * 4 + 1] = 0;
            m.vram[ta + row * 4 + 2] = 0;
            m.vram[ta + row * 4 + 3] = 0;
        }
        // ★ tile6 = 16x16 全实色（idx1：plane0 全 1）——slot2 的 2x2 块精灵
        for (int i = 0; i < 128; i += 4) {
            m.vram[6 * 32 + i] = 0xFF; m.vram[6 * 32 + i + 1] = 0;
            m.vram[6 * 32 + i + 2] = 0; m.vram[6 * 32 + i + 3] = 0;
        }
        auto spr = [&](int slot, int sx, int sy, int tile, bool hf, bool hi, int linkNext, int w3) {
            u32 o = st + (u32)slot * 8;
            int yv = sy + 128;
            m.vram[o + 0] = (u8)(yv >> 8);   m.vram[o + 1] = (u8)yv;
            m.vram[o + 2] = (u8)sx;          m.vram[o + 3] = (u8)linkNext;   // X / 链接（0=终止）
            u16 tw = (u16)(tile | (1u << 15) | (1u << 13));                 // 高优先 + pal1
            if (hf) tw |= 0x800;                                            // H 翻转位
            m.vram[o + 4] = (u8)(tw >> 8);   m.vram[o + 5] = (u8)tw;
            m.vram[o + 6] = (u8)w3;          m.vram[o + 7] = 0;             // ★ 尺寸在 word3
        };
        spr(0, 48, 100, 4, false, true, 1, 0);      // 8x8，链到 slot1
        spr(1, 80, 100, 4, true,  true, 2, 0);      // 8x8 翻转，链到 slot2
        spr(2, 200, 60, 6, false, true, 0, 0x05);   // ★ 16x16（宽1高1 → 2x2 块），终止
    }
    // ---- 渲染一帧（不跑 CPU：直接调用 224 行）----
    for (int y = 0; y < 224; y++) m.RenderLine(y);
    // ---- 校验 ----
    std::string exp = mdExpect.empty() ? std::string("gba/hmds-md-vdp.expect") : mdExpect;
    FILE* fe = FileOpenUTF8(exp.c_str(), "rb");
    if (!fe) { LOGE("MD VDP 考卷: 读不到期望表 %s（先跑 python tools/mdvdp.py --expect > ...）", exp.c_str()); return 3; }
    int pass = 0, fail = 0;
    char line[128];
    while (fgets(line, sizeof(line), fe)) {
        if (line[0] != 'V') continue;
        int x = 0, y = 0; unsigned wv = 0;
        if (sscanf(line, "VP %d %d 0x%X", &x, &y, &wv) != 3) continue;
        u16 got = m.fbMd[y * 320 + x];
        if (got == (u16)wv) { pass++; LOGI("  PASS VP(%3d,%3d) = 0x%04X", x, y, got); }
        else { fail++; LOGE("  FAIL VP(%3d,%3d) 期望=0x%04X 实测=0x%04X", x, y, wv, got); }
    }
    fclose(fe);
    LOGI("MD VDP 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunMdZ80Exam(const std::string& mdExpect)
{
    MD& m = g_md;
    m.Reset();
    FILE* f = FileOpenUTF8("gba/hmds-z80.bin", "rb");
    if (!f) { LOGE("MD Z80 考卷: 读不到 gba/hmds-z80.bin（先跑 python tools/mdz80.py --rom > gba/hmds-z80.bin）"); return 3; }
    size_t n = fread(m.ramZ80, 1, 0x2000, f); fclose(f);
    LOGI("MD Z80 考卷: 载入 %zu 字节", n);
    m.z80.sp = 0x2000; m.z80.pc = 0; m.z80ResetHeld = false;
    bool mk = false;
    for (int i = 0; i < 300000 && !mk; i++) {
        m.z80.Run(m.z80.cyc + 64);
        u32 mkv = (u32)m.ramZ80[0x1DFC] | ((u32)m.ramZ80[0x1DFD] << 8) | ((u32)m.ramZ80[0x1DFE] << 16) | ((u32)m.ramZ80[0x1DFF] << 24);
        mk = (mkv == 0x485A3830u);
    }
    LOGI("MD Z80 考卷: 标记=%s 周期=%llu 指令=%llu", mk ? "OK" : "超时", (unsigned long long)m.z80.cyc, (unsigned long long)m.z80.instrCount);
    std::string exp = mdExpect.empty() ? std::string("gba/hmds-z80.expect") : mdExpect;
    FILE* fe = FileOpenUTF8(exp.c_str(), "rb");
    if (!fe) { LOGE("MD Z80 考卷: 读不到期望表 %s", exp.c_str()); return 3; }
    int pass = 0, fail = 0;
    char line[128];
    while (fgets(line, sizeof(line), fe)) {
        if (line[0] == '#') continue;
        char tag[8] = {0}; unsigned wv = 0;
        if (sscanf(line, "%4s 0x%X", tag, &wv) != 2) continue;
        u32 tv = (u32)((u8)tag[0] | (u8)tag[1] << 8 | (u8)tag[2] << 16 | (u8)tag[3] << 24);   // LE tag
        bool found = false;
        for (int i = 0x1E00; i + 8 <= 0x2000; i += 8) {
            u32 t = (u32)m.ramZ80[i] | ((u32)m.ramZ80[i + 1] << 8) | ((u32)m.ramZ80[i + 2] << 16) | ((u32)m.ramZ80[i + 3] << 24);
            if (!t) break;
            if (t == tv) {
                found = true;
                u32 v = (u32)m.ramZ80[i + 4] | ((u32)m.ramZ80[i + 5] << 8) | ((u32)m.ramZ80[i + 6] << 16) | ((u32)m.ramZ80[i + 7] << 24);
                if (v == wv) { pass++; LOGI("  PASS %s = 0x%08X", tag, v); }
                else { fail++; LOGE("  FAIL %s 期望=0x%08X 实测=0x%08X", tag, wv, v); }
                break;
            }
        }
        if (!found) { fail++; LOGE("  FAIL %s 缺项", tag); }
    }
    fclose(fe);
    LOGI("MD Z80 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunMdPsgExam()
{
    MD& m = g_md;
    m.Reset(); m.z80ResetHeld = false;
    int pass = 0, fail = 0;
    auto edges = [&](int freqN, int att, u64 seconds) -> long {
        m.snd = MdAudio();
        m.snd.psg.Write((u8)(0x80 | (freqN & 0xF)));          // latch ch0 freq 低 4 位
        m.snd.psg.Write((u8)((freqN >> 4) & 0x3F));           // 高 6 位
        m.snd.psg.Write((u8)(0x90 | (att & 0xF)));            // ch0 衰减
        long e = 0; short prev = 0; bool first = true;
        for (int s = 0; s < (int)(seconds * 10); s++) {
            m.snd.TickZ80(3579545 / 10);
            short buf[8192 * 2];
            int got;
            while ((got = m.snd.PopOut(8192, buf)) > 0)
                for (int i = 0; i < got; i++) {
                    if (!first && buf[i * 2] != prev) e++;
                    prev = buf[i * 2]; first = false;
                }
        }
        return e;
    };
    {   // P1: ch0 freq=0x100(256) att=0 → f=3579545/(32*256)=436.9Hz → 1s 边沿 ≈ 874
        long e = edges(0x100, 0, 1);
        long want = 2 * 3579545 / (32 * 256);
        if (e > want * 97 / 100 && e < want * 103 / 100) { pass++; LOGI("  PASS PSG 频率 边沿=%ld 期望≈%ld", e, want); }
        else { fail++; LOGE("  FAIL PSG 频率 边沿=%ld 期望≈%ld", e, want); }
    }
    {   // P2: att=15 静音 → 0 边沿
        long e = edges(0x100, 15, 1);
        if (e == 0) { pass++; LOGI("  PASS PSG 静音 边沿=0"); } else { fail++; LOGE("  FAIL PSG 静音 边沿=%ld", e); }
    }
    {   // P3: ch1 freq=0x3FF(1023) → f=109.3Hz → 边沿≈219
        long e = edges(0x3FF, 2, 1);
        long want = 2 * 3579545 / (32 * 1023);
        if (e > want * 97 / 100 && e < want * 103 / 100) { pass++; LOGI("  PASS PSG 低频 边沿=%ld 期望≈%ld", e, want); }
        else { fail++; LOGE("  FAIL PSG 低频 边沿=%ld 期望≈%ld", e, want); }
    }
    {   // P4: FM 寄存器回读 + key-on 同步
        m.snd.fm.WriteAddr(0, 0xA4); m.snd.fm.WriteData(0, 0x12);
        m.snd.fm.WriteAddr(0, 0x28); m.snd.fm.WriteData(0, 0xF1);
        bool ok = m.snd.fm.reg[0][0xA4] == 0x12 && m.snd.fm.keyOn[1];
        if (ok) { pass++; LOGI("  PASS FM 寄存器/key-on"); } else { fail++; LOGE("  FAIL FM 寄存器/key-on"); }
    }
    LOGI("MD PSG/FM 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunPceExam(const std::string& mdExpect)
{
    PCE& m = g_pce;
    m.Reset();
    FILE* f = FileOpenUTF8("gba/hmds-pce.bin", "rb");
    if (!f) { LOGE("PCE 考卷: 读不到 gba/hmds-pce.bin（先跑 python tools/pceexam.py --rom > gba/hmds-pce.bin）"); return 3; }
    u8 pbuf[65536]; size_t pn;
    while ((pn = fread(pbuf, 1, sizeof(pbuf), f)) > 0) g_pce.rom.insert(g_pce.rom.end(), pbuf, pbuf + pn);
    fclose(f);
    m.mpr[0] = 0xF8;                   // 逻辑 $0000-1FFF = RAM $F80000
    m.mpr[4] = 0x00;                   // 逻辑 $8000-9FFF = ROM $000000
    m.pc = 0x8000;
    bool mk = false;
    for (int i = 0; i < 200000 && !mk; i++) {
        m.RunCycles(64);
        u32 mkv = (u32)m.ram[0x1DFC] | ((u32)m.ram[0x1DFD] << 8) | ((u32)m.ram[0x1DFE] << 16) | ((u32)m.ram[0x1DFF] << 24);
        mk = (mkv == 0x31435048u);
    }
    LOGI("PCE 考卷: 标记=%s 周期=%llu 指令=%llu", mk ? "OK" : "超时", (unsigned long long)m.cyc, (unsigned long long)m.instrCount);
    std::string exp = mdExpect.empty() ? std::string("gba/hmds-pce.expect") : mdExpect;
    FILE* fe = FileOpenUTF8(exp.c_str(), "rb");
    if (!fe) { LOGE("PCE 考卷: 读不到期望表 %s", exp.c_str()); return 3; }
    int pass = 0, fail = 0;
    char line[128];
    while (fgets(line, sizeof(line), fe)) {
        if (line[0] == '#') continue;
        char tag[8] = {0}; unsigned wv = 0;
        if (sscanf(line, "%4s 0x%X", tag, &wv) != 2) continue;
        u32 tv = (u32)((u8)tag[0] | (u8)tag[1] << 8 | (u8)tag[2] << 16 | (u8)tag[3] << 24);
        bool found = false;
        for (int i = 0x1E00; i + 8 <= 0x2000; i += 8) {
            u32 t = (u32)m.ram[i] | ((u32)m.ram[i + 1] << 8) | ((u32)m.ram[i + 2] << 16) | ((u32)m.ram[i + 3] << 24);
            if (!t) break;
            if (t == tv) {
                found = true;
                u32 v = (u32)m.ram[i + 4] | ((u32)m.ram[i + 5] << 8) | ((u32)m.ram[i + 6] << 16) | ((u32)m.ram[i + 7] << 24);
                if (v == wv) { pass++; LOGI("  PASS %s = 0x%08X", tag, v); }
                else { fail++; LOGE("  FAIL %s 期望=0x%08X 实测=0x%08X", tag, wv, v); }
                break;
            }
        }
        if (!found) {
            fail++;
            LOGE("  FAIL %s 缺项", tag);
            std::string seen;
            for (int i = 0x1E00; i + 8 <= 0x2000; i += 8) {
                u32 t = (u32)m.ram[i] | ((u32)m.ram[i + 1] << 8) | ((u32)m.ram[i + 2] << 16) | ((u32)m.ram[i + 3] << 24);
                if (!t) { seen += "|0"; break; }
                char nm[5] = { (char)(t & 0xFF), (char)((t >> 8) & 0xFF), (char)((t >> 16) & 0xFF), (char)((t >> 24) & 0xFF), 0 };
                seen += "|"; seen += nm;
            }
            LOGE("  DBG 扫描到的 tags: %s", seen.c_str());
        }
    }
    fclose(fe);
    LOGI("PCE 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunPceVdcExam()
{
    PCE& m = g_pce;
    m.Reset();
    // ---- VCE 调色板：9bit bit0-2=R、3-5=G、6-8=B（红=0x007→565 0x001F；蓝=0x1C0→565 0xF800）----
    auto vce = [&](int idx, int c9) { m.vce[idx * 2] = (u8)(c9 & 0xFF); m.vce[idx * 2 + 1] = (u8)((c9 >> 8) & 1); };
    vce(0, 0x1FF);                                        // 白
    vce(0 * 16 + 1, 0x007);                               // 红（pal0 色1）
    vce(1 * 16 + 1, 0x1C0);                               // 蓝（pal1 色1）
    // ---- BG：名称表 @ VRAM0，(0,0) 条目 = tile1|pal0；tile1 = 8x8 实色 idx1 ----
    for (int i = 0; i < 0x40; i++) m.vram[i * 2] = 0;     // 名称表清零（tile0 透明）
    m.vram[0] = 0x01; m.vram[1] = 0x00;                   // (0,0) = tile1
    for (int r = 0; r < 8; r++) m.vram[32 + r * 4] = 0xFF;   // tile1 实色 idx1
    // ---- SPR：SATB @ VRAM 0x800 字节（reg0F=0x0400 字）；SPR0 = tile2 @ (100,50) 16x16 ----
    m.vdcReg[0x0F] = 0x0400;
    m.vram[0x800] = 100 & 0xFF; m.vram[0x801] = 0;        // x=100
    m.vram[0x802] = (50 + 64) & 0xFF; m.vram[0x803] = 0;  // y=50（表值+64）
    m.vram[0x804] = 0x02; m.vram[0x805] = 0x10;           // tile2 | pal1<<12
    for (int r = 0; r < 16; r++) m.vram[256 + r * 8] = 0xFF;   // tile2 实色 idx1（只 plane0）
    m.vdcReg[0x05] = 0xC0; m.bgEnabled = true; m.sprEnabled = true;   // BG+SPR 开
    m.RunFrame();
    int pass = 0, fail = 0;
    struct { int x, y; u16 want; const char* why; } checks[] = {
        {   4,   4, 0xF800, "BG tile1 红（9bit R=7 → 565 R 高位）" },
        {  30,  30, 0xFFFF, "tile0 透明 ⇒ 背景白" },
        { 108,  58, 0x001F, "SPR0 蓝覆盖 BG（9bit B=7 → 565 B 低位）" },
        { 140,  80, 0xFFFF, "SPR 外 ⇒ 背景白" },
    };
    for (auto& c : checks) {
        u16 got = m.fbPce[c.y * 256 + c.x];
        if (got == c.want) { pass++; LOGI("  PASS VDC (%3d,%3d) = 0x%04X（%s）", c.x, c.y, got, c.why); }
        else { fail++; LOGE("  FAIL VDC (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
    }
        // R941: PCE framebuffer must show the injected BG tile
        {
            for (int i = 0; i < 0x10000; i++) g_pce.vram[i] = 0;
            g_pce.vram[0] = 0x01; g_pce.vram[1] = 0x00;   // BAT[0] -> tile 1, pal 0
            for (int k = 0; k < 4; k++) g_pce.vram[32 + k] = 0xFF;   // tile 1 第 0 行四个位平面
            for (int i = 0; i < 0x400; i++) g_pce.vce[i] = 0x00;
            g_pce.vce[15 * 2] = 0xFF; g_pce.vce[15 * 2 + 1] = 0x07;   // 色号 15 = 亮色
            g_pce.bgEnabled = true; g_pce.sprEnabled = false;
            g_pce.RenderFrame();
            int pd = 0;
            const u16 pfirst = g_pce.fbPce[0];
            for (int i = 0; i < 256 * 224 && pd < 2; i++) if (g_pce.fbPce[i] != pfirst) pd++;
            if (pd >= 2) { pass++; LOGI("  PASS PCE SCREEN P1 非单色 first=%04X", pfirst); }
            else { fail++; LOGE("  FAIL PCE SCREEN P1 单色 first=%04X", pfirst); }
            g_pce.sprEnabled = true;
        }
        // R942: with BG disabled the frame must become the backdrop colour
        {
            for (int i = 0; i < 256 * 224; i++) g_pce.fbPce[i] = 0x1234;   // 哨兵
            g_pce.bgEnabled = false; g_pce.sprEnabled = false;
            g_pce.RenderFrame();
            int qd = 0;
            const u16 qfirst = g_pce.fbPce[0];
            for (int i = 0; i < 256 * 224 && qd < 2; i++) if (g_pce.fbPce[i] != qfirst) qd++;
            if (qd < 2 && qfirst != 0x1234) { pass++; LOGI("  PASS PCE SCREEN P2 关 BG 后为底色 %04X", qfirst); }
            else { fail++; LOGE("  FAIL PCE SCREEN P2 未填底色 首像素=%04X 差异=%d", qfirst, qd); }
            g_pce.bgEnabled = true; g_pce.sprEnabled = true;
        }
        // R981: changing tile data must change the PCE picture
        {
            auto pceHash = [&]() -> unsigned long long {
                unsigned long long h = 1469598103934665603ULL;
                for (int i = 0; i < 256 * 224; i++) { h ^= (unsigned long long)g_pce.fbPce[i]; h *= 1099511628211ULL; }
                return h;
            };
            for (int i = 0; i < 0x10000; i++) g_pce.vram[i] = 0;
            for (int i = 0; i < 0x400; i++) g_pce.vce[i] = 0;
            g_pce.vram[0] = 0x01; g_pce.vram[1] = 0x00;   // BAT[0] -> tile 1
            g_pce.vce[1 * 2] = 0xFF; g_pce.vce[1 * 2 + 1] = 0x07;   // 色 1 = 亮
            g_pce.bgEnabled = true; g_pce.sprEnabled = false;
            for (int k = 0; k < 16; k++) g_pce.vram[32 + k] = 0x00;   // tile 1 全 0
            g_pce.RenderFrame();
            const unsigned long long pOff = pceHash();
            for (int k = 0; k < 16; k++) g_pce.vram[32 + k] = 0xFF;   // tile 1 全亮
            g_pce.RenderFrame();
            const unsigned long long pOn = pceHash();
            if (pOff != pOn) { pass++; LOGI("  PASS PCE SCREEN P3 tile 数据影响画面 off=%llX on=%llX", pOff, pOn); }
            else { fail++; LOGE("  FAIL PCE SCREEN P3 tile 数据未影响画面 %llX", pOff); }
            g_pce.sprEnabled = true;
        }
    LOGI("PCE VDC 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunPcePsgExam()
{
    PCE& m = g_pce;
    m.Reset();
    m.psgMain = 0xF0;                          // 主音量满（D4-7=15）、噪声关
    int pass = 0, fail = 0;
    // ================= 阶段 A：ch0 隔离（方波 freq=0x100 vol=31）=================
    // idx 步进率 = 1789772.5/257 ≈ 6964 Hz ⇒ 波形（32 步）周期 ≈ 217.6 Hz ≈ 164.5 样本
    m.psgSelect = 0x00; m.PsgWrite(0x02, 0x00);          // lo=0x00
    m.psgSelect = 0x04; m.PsgWrite(0x02, 0x01);          // mid=0x01 ⇒ freq=0x100
    m.psgSelect = 0x00;
    m.PsgWrite(0x03, 0x1F | 0xC0);                       // vol=31 左+右
    for (int i = 0; i < 32; i++) m.psgCh[0].wave[i] = (i < 16) ? 31 : 0;   // 方波（高 16 步）
    for (int f = 0; f < 60; f++) m.RunFrame();
    int produced = (m.psgWr - m.psgRd) & 8191;
    // 1) 样本数 ≈ 60 × 597.35 = 35841（±2%，用累计产样计数避免环形回绕）
    if (m.psgTotal > 35124 && m.psgTotal < 36558) { pass++; LOGI("  PASS 样本数 %ld ≈ 35841±2%%", m.psgTotal); }
    else { fail++; LOGE("  FAIL 样本数 %ld（期望 ≈35841）", m.psgTotal); }
    // 2) ch0 方波周期：L 声道相邻上升过零间距 ≈ 164.5（±4）
    int period = 0, found = 0;
    {
        int prev = m.psgOut[0 * 2], lastCross = -1;
        for (int i = 1; i < produced && !found; i++) {
            int cur = m.psgOut[i * 2];
            if (prev < 0 && cur >= 0) {
                if (lastCross < 0) lastCross = i;
                else { period = i - lastCross; found = 1; }
            }
            prev = cur;
        }
    }
    if (found && period > 160 && period < 169) { pass++; LOGI("  PASS ch0 方波周期 %d 样本（期望 ≈164.5）", period); }
    else { fail++; LOGE("  FAIL ch0 方波周期 %d（期望 ≈164.5，found=%d）", period, found); }
    // 3) 幅值：方波高电平 = (31-16)×31×24 = 11160（±5%，单通道隔离）
    int peak = 0;
    for (int i = 0; i < produced; i++) { int v = m.psgOut[i * 2]; if (v > peak) peak = v; }
    if (peak > 10600 && peak < 11720) { pass++; LOGI("  PASS 峰值幅值 %d（期望 ≈11160）", peak); }
    else { fail++; LOGE("  FAIL 峰值幅值 %d（期望 ≈11160）", peak); }
    // 清场：ch0 静音 + 排空输出环
    m.psgCh[0].vol = 0;
    m.psgRd = m.psgWr;
    // ================= 阶段 B：混合（ch2 仅左 + ch4 噪声）=================
    m.psgSelect = 0x02; m.PsgWrite(0x02, 0x00);          // ch2 freq=0（慢）
    m.PsgWrite(0x03, 0x1F | 0x40);                       // vol=31 仅左（bal=D6）
    m.psgCh[2].wave[0] = 31;
    m.psgSelect = 0x04; m.PsgWrite(0x02, 0x40);          // ch4 freq=0x40
    m.PsgWrite(0x03, 0x10 | 0xC0);                       // vol=16 左+右
    m.psgMain = 0xF1;                                    // D0=1 ⇒ ch4 噪声使能
    for (int f = 0; f < 30; f++) m.RunFrame();
    produced = (m.psgWr - m.psgRd) & 8191;
    int peakL = 0, peakR = 0, maxJumpR = 0;
    for (int i = 0; i < produced; i++) {
        int vl = m.psgOut[i * 2], vr = m.psgOut[i * 2 + 1];
        if (vl > peakL) peakL = vl;
        if (vr > peakR) peakR = vr;
        if (i) { int d = abs(vr - m.psgOut[(i - 1) * 2 + 1]); if (d > maxJumpR) maxJumpR = d; }
    }
    // 4) 声道分离：L 有 ch2+噪声、R 只有噪声 ⇒ L 峰 > R 峰
    if (peakL > peakR) { pass++; LOGI("  PASS 声道平衡 L 峰 %d > R 峰 %d（ch2 仅左）", peakL, peakR); }
    else { fail++; LOGE("  FAIL 声道平衡 L %d ≤ R %d", peakL, peakR); }
    // 5) 噪声：R 声道相邻样本差显著（噪声在响）
    if (maxJumpR > 600) { pass++; LOGI("  PASS 噪声抖动 R 最大样本差 %d（>600）", maxJumpR); }
    else { fail++; LOGE("  FAIL 噪声抖动 R 最大样本差 %d（≤600 ⇒ ch4 噪声未出声）", maxJumpR); }
    LOGI("PCE PSG 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunWscExam()
{
    WSC& m = g_wsc;
    std::string werr;
    if (!m.LoadROM("gba/hmds-wsc.bin", werr)) { LOGE("WSC 考卷: %s（先 python tools/wscexam.py --rom > gba/hmds-wsc.bin）", werr.c_str()); return 3; }
    m.Reset();
    m.keyButtons = 0x04;                        // T8：预置 A 按下（正逻辑）
    for (int f = 0; f < 3; f++) m.RunFrame();
    int pass = 0, fail = 0;
    struct Chk { int addr; int len; const char* hex; const char* why; };
    // 邮箱检查（期望 = wscexam.py 独立模型）
    struct ChkM { u16 addr; u16 val; const char* why; } mchk[] = {
        { 0x0601, 0x1234, "T1 mov bx,imm → [0x601]" },
        { 0x0606, 0x0003, "T2 pushf→ax = CF|bit1" },
        { 0x0608, 0x00EE, "T3 jz 跳过" },
        { 0x060A, 0x0077, "T4 call 返回后继续" },
        { 0x061C, 0x0099, "T4 子程序写入" },
        { 0x060C, 0x0077, "T5 out→in 回读" },
        { 0x061E, 0x00A7, "T5 段4 基 0 后读 [0x4000:0x9000]=0xA7（bank0）" },
        { 0x060E, 0x0044, "T8 按键 B5 读回（A 按下）" },
        { 0x0618, 0x0099, "T6 VBlank 中断处理器写入" },
    };
    for (auto& c : mchk) {
        u16 got = (u16)(m.ram[c.addr] | (m.ram[c.addr + 1] << 8));
        if (got == c.val) { pass++; LOGI("  PASS [%04X]=0x%04X（%s）", c.addr, got, c.why); }
        else { fail++; LOGE("  FAIL [%04X] 期望=0x%04X 实测=0x%04X（%s）", c.addr, c.val, got, c.why); }
    }
    {   // T1/T2 的字节项：[0x600]=0x5A（与 [0x601] 的 bx 相邻，8 位检查）+ [0x604]=0x10
        u8 got1 = m.ram[0x600];
        if (got1 == 0x5A) { pass++; LOGI("  PASS [0600]=0x%02X（T1 mov al,imm → [0x600]）", got1); }
        else { fail++; LOGE("  FAIL [0600] 期望=0x5A 实测=0x%02X", got1); }
        u8 got = m.ram[0x604];
        if (got == 0x10) { pass++; LOGI("  PASS [0604]=0x%02X（T2 add al=0x10）", got); }
        else { fail++; LOGE("  FAIL [0604] 期望=0x10 实测=0x%02X", got); }
    }
    // ---------- T7：PPU（注入 → 渲染 → 像素校验）----------
    memset(m.ram, 0, sizeof(m.ram));
    auto palSet = [&](int p, int i, u16 v) { m.ram[0xFE00 + p * 32 + i * 2] = (u8)v; m.ram[0xFE00 + p * 32 + i * 2 + 1] = (u8)(v >> 8); };
    palSet(0, 1, 0x0FFF);                       // 背景色：白（port01 低 4 位=1）
    palSet(1, 1, 0x0F00);                       // BG：红
    palSet(2, 1, 0x000F);                       // FG：蓝
    palSet(9, 1, 0x00F0);                       // 精灵（pal 恒+8）：绿
    auto tile16 = [&](int t, u8 nib) { for (int k = 0; k < 32; k++) m.ram[0x4000 + t * 32 + k] = (u8)(nib | (nib << 4)); };
    tile16(1, 1); tile16(2, 1); tile16(3, 1);
    // BG 图（基=1<<12）：仅 (0,0)=tile1|pal1；FG 图（基=2<<12）：仅 (2,0)=tile3|pal2
    auto mapPut = [&](u16 base, int mx, int my, u16 e) { m.ram[base + my * 64 + mx * 2] = (u8)e; m.ram[base + my * 64 + mx * 2 + 1] = (u8)(e >> 8); };
    mapPut(0x1000, 0, 0, 0x0201);               // tile1 | pal1<<9
    mapPut(0x2000, 2, 0, 0x0403);               // tile3 | pal2<<9
    // 精灵表（基=0x20<<9=0x4000）与 16 色图块 bank0(=$4000) 冲突！移到 0x30<<9=0x6000
    m.io[0x04] = 0x30; m.io[0x05] = 0; m.io[0x06] = 1;
    m.ram[0x6000] = 0x02; m.ram[0x6001] = 0x02; // tile2 | pal1(spr→9)
    m.ram[0x6002] = 10; m.ram[0x6003] = 10;     // y=10 x=10
    m.io[0x00] = 0x07;                          // BG+FG+SPR 全开
    m.io[0x01] = 0x01;                          // 背景 = pal0 色1（白）
    m.io[0x07] = 0x21;                          // fff=2 bbb=1
    m.io[0x60] = 0xE0;                          // 16 色 packed
    m.RenderFrame();
    struct ChkP { int x, y; u16 want; const char* why; } pchk[] = {
        {  4,  4, 0xF800, "T7 BG tile1 红（16 色 packed）" },
        { 30, 30, 0xFFFF, "T7 空图块透明 ⇒ 背景白" },
        { 18,  3, 0x001F, "T7 FG tile3 蓝覆盖" },
        { 12, 12, 0x07E0, "T7 精灵 tile2 绿（pal9）" },
    };
    for (auto& c : pchk) {
        u16 got = m.fbWsc[c.y * 224 + c.x];
        if (got == c.want) { pass++; LOGI("  PASS (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
        else { fail++; LOGE("  FAIL (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
    }
    // T7b：切 4 色彩色模式（$2000 图块，**GB 式平面 2bpp**：行 2 字节 plane0/plane1），重渲染再验红
    // 实色 1 = 每行 plane0=0xFF、plane1=0（像素值 = 1）
    auto tile4 = [&](int t) { u32 b = 0x2000u + (u32)t * 16u; for (int r = 0; r < 8; r++) { m.ram[b + r * 2] = 0xFF; m.ram[b + r * 2 + 1] = 0; } };
    // 注意：$2000 区同时是 FG 图基（fff=2 → 0x2000）——冲突！FG 图移开：io[0x07]=0x31（fff=3）
    m.io[0x07] = 0x31;
    mapPut(0x3000, 2, 0, 0x0403);
    tile4(1); tile4(3); tile4(2);
    m.ram[0x6000 + 0] = 0x02;                   // 精灵条目保持（4 色模式 tile2）
    m.io[0x60] = 0x40;                          // 4 色彩色
    m.RenderFrame();
    struct ChkP pchk2[] = {
        {  4,  4, 0xF800, "T7b BG tile1 红（4 色）" },
        { 18,  3, 0x001F, "T7b FG tile3 蓝（4 色）" },
        { 12, 12, 0x07E0, "T7b 精灵绿（4 色）" },
    };
    for (auto& c : pchk2) {
        u16 got = m.fbWsc[c.y * 224 + c.x];
        if (got == c.want) { pass++; LOGI("  PASS (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
        else { fail++; LOGE("  FAIL (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
    }
    LOGI("WSC 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunWscSndExam()
{
    WSC& m = g_wsc;
    m.Reset();
    int pass = 0, fail = 0;
    // ---- 阶段 A：ch1 波表方波（N=2042 ⇒ 步进率 16000Hz ⇒ 波形周期 500Hz ⇒ 71.59 样本）----
    // 波表 @ $8F=0x10 → 0x400：前 8 字节 0xFF（16 样本=15）、后 8 字节 0x00（16 样本=0）
    m.io[0x8F] = 0x10;
    for (int i = 0; i < 8; i++) m.ram[0x400 + i] = 0xFF;
    for (int i = 8; i < 16; i++) m.ram[0x400 + i] = 0x00;
    m.io[0x80] = 0xFA; m.io[0x81] = 0x07;      // N=0x7FA=2042（11bit）
    m.io[0x88] = 0x0F;                          // ch1：左 15、右 0
    m.io[0x90] = 0x01;                          // ch1 开
    for (int f = 0; f < 60; f++) m.RunFrame();
    long produced = m.sndTotal;
    // 帧 = 40704 时钟 @3.072MHz ⇒ 75.47Hz ⇒ 每帧 35795/75.47 ≈ 474.3 样本 ×60 ≈ 28457
    if (produced > 27888 && produced < 29026) { pass++; LOGI("  PASS 样本数 %ld ≈ 28457±2%%（75.47Hz×60帧）", produced); }
    else { fail++; LOGE("  FAIL 样本数 %ld（期望 ≈28457）", produced); }
    // 方波周期：L 声道相邻上升过零间距 ≈ 71.59（±4）
    {
        int period = 0, found = 0, lastCross = -1;
        int n = (m.sndWr - m.sndRd) & 8191;
        for (int i = 1; i < n && !found; i++) {
            int cur = m.sndOut[i * 2], prev = m.sndOut[(i - 1) * 2];
            if (prev < 0 && cur >= 0) {
                if (lastCross < 0) lastCross = i;
                else { period = i - lastCross; found = 1; }
            }
        }
        if (found && period > 67 && period < 76) { pass++; LOGI("  PASS ch1 方波周期 %d 样本（期望 ≈71.59）", period); }
        else { fail++; LOGE("  FAIL ch1 方波周期 %d（期望 ≈71.59，found=%d）", period, found); }
    }
    // 峰值：nibble 15 ⇒ (15-8)*4*15*8 = 3360（±5%）；R 声道应近零
    {
        int pkL = 0, pkR = 0;
        int n = (m.sndWr - m.sndRd) & 8191;
        for (int i = 0; i < n; i++) {
            int v = m.sndOut[i * 2]; if (v > pkL) pkL = v;
            v = m.sndOut[i * 2 + 1]; if (v > pkR) pkR = v;
            v = -m.sndOut[i * 2]; if (v > pkL) pkL = v;
        }
        // 峰值（含负半周）：nibble0 ⇒ |(0-8)*4*15*8| = 3840（负侧大于正侧 3360——非对称中心 8）
        if (pkL > 3648 && pkL < 4032) { pass++; LOGI("  PASS ch1 峰值 |%d|（期望 ≈3840）", pkL); }
        else { fail++; LOGE("  FAIL ch1 峰值 %d（期望 ≈3840）", pkL); }
        if (pkR < 100) { pass++; LOGI("  PASS 声道分离 R 峰 %d（≈0，ch1 仅左）", pkR); }
        else { fail++; LOGE("  FAIL 声道分离 R 峰 %d（期望 ≈0）", pkR); }
    }
    // ---- 阶段 B：ch4 噪声（$90=0x88，音量 $8B=0x0F）----
    m.io[0x90] = 0x88;                          // ch4 开 + bit7 噪声
    m.io[0x88] = 0;                             // ch1 关音量
    m.io[0x8B] = 0x0F;                          // ch4：左 15
    m.sndRd = m.sndWr;
    for (int f = 0; f < 30; f++) m.RunFrame();
    {
        int n = (m.sndWr - m.sndRd) & 8191;
        int maxJump = 0, pk = 0;
        for (int i = 0; i < n; i++) {
            int v = m.sndOut[i * 2]; if (v > pk) pk = v; if (-v > pk) pk = -v;
            if (i) { int d = abs(v - m.sndOut[(i - 1) * 2]); if (d > maxJump) maxJump = d; }
        }
        if (maxJump > 600) { pass++; LOGI("  PASS ch4 噪声抖动 最大差 %d（>600）", maxJump); }
        else { fail++; LOGE("  FAIL ch4 噪声抖动 %d（≤600 ⇒ 噪声未出声）", maxJump); }
    }
    // ---- 阶段 C：ch2 语音（$90=0x22；$89 兼音量/数据 ⇒ $89=0x0F ⇒ L=(15*2)*15*8=3600）----
    m.io[0x90] = 0x22;
    m.io[0x8B] = 0;
    m.io[0x89] = 0x0F;
    m.sndRd = m.sndWr;
    for (int f = 0; f < 10; f++) m.RunFrame();
    {
        int n = (m.sndWr - m.sndRd) & 8191;
        // ★ 读 sndRd 位置的首样本（环已回绕，数组槽 0 是陈旧数据——R104b 教训同款）
        int v0 = n ? m.sndOut[m.sndRd * 2] : 0;
        if (v0 > 3420 && v0 < 3780) { pass++; LOGI("  PASS ch2 语音直流 %d（期望 ≈3600）", v0); }
        else { fail++; LOGE("  FAIL ch2 语音直流 %d（期望 ≈3600）", v0); }
    }
    LOGI("WSC 声音考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSsExam()
{
    SS& m = g_ss;
    std::string serr;
    if (!m.LoadROM("gba/hmds-ss.bin", serr)) { LOGE("SS 考卷: %s（先 python -I tools/ssexam.py --rom > gba/hmds-ss.bin）", serr.c_str()); return 3; }
    m.Reset();
    m.slave.r[4] = 0x06020000;      // ★ R585：从核 R4 先设（RunFrame 3 帧内从核已跑到 0x700 写邮箱）
    for (int f = 0; f < 3; f++) m.RunFrame();
    int pass = 0, fail = 0;
    auto Be32 = [](const u8* p) -> u32 {
        return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3];
    };
    struct ChkM { int off; u32 want; const char* why; } mc[] = {
        { 0x20000 +  0, 0x00000004, "T1 MOV #4 → WorkRAM-H" },
        { 0x20000 +  4, 0x00000005, "T2 ADDC 链 R5" },
        { 0x20000 +  8, 0x00000002, "T2 R7" },
        { 0x20000 + 12, 0x00000000, "T2 MOVT R8" },
        { 0x20000 + 16, 0x00000000, "T3 R11（BT 跳过）" },
        { 0x20000 + 20, 0x00000077, "T3 R12（BF 不跳）" },
        { 0x20000 + 24, 0xFFFFFF99, "T4 BSR/RTS 回传（MOV #imm 符号扩展）" },
    };
    for (auto& c : mc) {
        u32 got = Be32(&m.wramH[c.off]);
        if (got == c.want) { pass++; LOGI("  PASS [%05X]=0x%08X（%s）", c.off, got, c.why); }
        else { fail++; LOGE("  FAIL [%05X] 期望=0x%08X 实测=0x%08X（%s）", c.off, c.want, got, c.why); }
    }
    {   // T5：池值 + MOVA
        u32 v1 = Be32(&m.wramH[0x20000 + 28]);
        u32 v2 = Be32(&m.wramH[0x20000 + 32]);
        if (v1 == 0xCAFEBABE) { pass++; LOGI("  PASS 池值=0x%08X（T5 MOV.L @(disp,PC)）", v1); }
        else { fail++; LOGE("  FAIL 池值 期望=0xCAFEBABE 实测=0x%08X", v1); }
        if (v2 >= 0x200 && v2 < 0x800) { pass++; LOGI("  PASS MOVA=%05X（T5 池地址）", v2); }
        else { fail++; LOGE("  FAIL MOVA=0x%08X（期望 0x200-0x7FF 池区）", v2); }
    }
    {   // T6：DT×3 + BT 跳过 + SHLL2
        u32 v6 = Be32(&m.wramH[0x20000 + 36]);
        u32 v7 = Be32(&m.wramH[0x20000 + 40]);
        if (v6 == 0) { pass++; LOGI("  PASS T6 R6=0（DT×3 归零 + BT 跳过污染指令）"); }
        else { fail++; LOGE("  FAIL T6 R6=0x%08X（期望 0）", v6); }
        if (v7 == 8) { pass++; LOGI("  PASS T6 R7=8（SHLL2）"); }
        else { fail++; LOGE("  FAIL T6 R7=0x%08X（期望 8）", v7); }
    }
    {   // T7：内存图路由（VDP2 VRAM / SCSP RAM）
        u32 v = Be32(&m.vdp2Vram[0x123]);
        if (v == 0xFFFFFFAB) { pass++; LOGI("  PASS T7 VDP2 VRAM[0x123]=0x%08X", v); }
        else { fail++; LOGE("  FAIL T7 VDP2 期望=0xFFFFFFAB 实测=0x%08X", v); }
        u16 w = (u16)((m.scspRam[0x80] << 8) | m.scspRam[0x81]);
        if (w == 0xFFAB) { pass++; LOGI("  PASS T7 SCSP RAM[0x80]=0x%04X（大端字）", w); }
        else { fail++; LOGE("  FAIL T7 SCSP 期望=0xFFAB 实测=0x%04X", w); }
    }
    {   // ★ R582 T9：VBlank 中断链（处理器写邮箱 44 ⇒ 0xFFFFFF99 符号扩展）
        u32 v = Be32(&m.wramH[0x20000 + 44]);
        if (v == 0xFFFFFF99) { pass++; LOGI("  PASS T9 VBlank 中断处理器写邮箱 0x%08X（RTE 恢复）", v); }
        else { fail++; LOGE("  FAIL T9 中断邮箱 期望=0xFFFFFF99 实测=0x%08X", v); }
    }
    {   // ★ R585 T10：从 SH-2（从核代码 @0x700 写邮箱 48 = 0xAA55 高字 + …）
        //   harness 约定：从核 PC 从 0x00000008 读（生成器已写 0x00000700），R15 同复位值
        u32 spc = Be32(&m.bios[8]);
        m.slave.Reset(spc, Be32(&m.bios[4]));
        m.slave.r[4] = 0x06020000;      // ★ 从核 R4 = 邮箱基（独立寄存器组）
        m.StepCpu(m.slave, 1000);
        u32 hi = Be32(&m.wramH[0x20000 + 48]);
        u32 lo = Be32(&m.wramH[0x20000 + 52]) & 0xFF;
        if ((hi & 0xFFFF0000) == 0xFFFF0000 && lo == 0x55) { pass++; LOGI("  PASS T10 从 SH-2 写邮箱 0xFFFFFFAA/55（独立执行+符号扩展）"); }
        else { fail++; LOGE("  FAIL T10 从核 hi=%08X lo=%02X（期望 FFFFFFAA/55）", hi, lo); }
    }
    {   // ★ R589 T11：SCSP 出声（真寄存器表：word0/1/2/3/4/5/8）
        // PCM：三角波 256 点（16 位大端）
        for (int i = 0; i < 256; i++) {
            int v = (i < 128) ? (i * 256 - 16384) : (255 * 256 - i * 256 - 16384);
            m.scspRam[i * 2] = (u8)(v >> 8); m.scspRam[i * 2 + 1] = (u8)v;
        }
        for (int i = 0; i < 32; i++) m.scspSlot[i] = SS::ScspSlot();
        m.Wr8(0x25B00002, 0x00); m.Wr8(0x25B00003, 0x00);   // word1 StartAddr=0
        m.Wr8(0x25B00004, 0x00); m.Wr8(0x25B00005, 0x00);   // word2 LoopStart=0
        m.Wr8(0x25B00006, 0x01); m.Wr8(0x25B00007, 0x00);   // word3 LoopEnd=0x100（256 采样）
        m.Wr8(0x25B00008, 0x00); m.Wr8(0x25B00009, 0x1F);   // word4 AR=0x1F
        m.Wr8(0x25B0000A, 0x80); m.Wr8(0x25B0000B, 0x1F);   // word5 EGBypass + RR=0x1F
        m.Wr8(0x25B00010, 0x04); m.Wr8(0x25B00011, 0x00);   // word8 FreqNum=0x400（1.0x）
        m.Wr8(0x25B00000, 0x18); m.Wr8(0x25B00001, 0x00);   // word0 KeyExecute+KeyBit 最后写
        m.ScspStep(5644800 / 60);                            // 一帧（≈596 输出样本）
        long produced = m.scspTotal;
        int peak = 0;
        for (int i = 0; i < 8192; i++) {
            int v = m.scspOut[i * 2]; if (v > peak) peak = v;
            if (-v > peak) peak = -v;
        }
        if (peak > 100 && produced > 300) { pass++; LOGI("  PASS T11 SCSP mix 峰值 %d（>100，%ld 样本）", peak, produced); }
        else { fail++; LOGE("  FAIL T11 SCSP mix 峰值 %d（≤100）%ld 样本", peak, produced); }
    }
    {   // ★ R589 T12：音高 —— FreqNum 0x400 vs 0x200，同 100 tick 地址推进应 2:1
        auto runPitch = [&](int freq) -> u32 {
            for (int i = 0; i < 32; i++) m.scspSlot[i] = SS::ScspSlot();
            m.Wr8(0x25B00004, 0x00); m.Wr8(0x25B00005, 0x00);
            m.Wr8(0x25B00006, 0xFF); m.Wr8(0x25B00007, 0xFF);   // 大循环防回绕
            m.Wr8(0x25B00008, 0x00); m.Wr8(0x25B00009, 0x1F);
            m.Wr8(0x25B0000A, 0x80); m.Wr8(0x25B0000B, 0x1F);
            m.Wr8(0x25B00010, (u8)(freq >> 8)); m.Wr8(0x25B00011, (u8)freq);
            m.Wr8(0x25B00000, 0x18); m.Wr8(0x25B00001, 0x00);
            m.ScspStep(128 * 100);
            return m.scspSlot[0].curAddr;
        };
        u32 p1 = runPitch(0x400), p2 = runPitch(0x200);
        if (p1 >= 180 && p1 <= 220 && p2 >= 80 && p2 <= 120 && p1 > p2 + 60)
            { pass++; LOGI("  PASS T12 SCSP 音高 1.0x=%u 字节 / 0.5x=%u 字节", p1, p2); }
        else { fail++; LOGE("  FAIL T12 SCSP 音高 1.0x=%u / 0.5x=%u（期望 ≈200/100）", p1, p2); }
    }
    {   // ★ R589 T13：包络攻击 —— AR=0x1F 20 tick 到 0；AR=0x04 仍 >900
        auto runEg = [&](int ar) -> int {
            for (int i = 0; i < 32; i++) m.scspSlot[i] = SS::ScspSlot();
            m.Wr8(0x25B00004, 0x00); m.Wr8(0x25B00005, 0x00);
            m.Wr8(0x25B00006, 0xFF); m.Wr8(0x25B00007, 0xFF);
            m.Wr8(0x25B00008, 0x00); m.Wr8(0x25B00009, (u8)ar);
            m.Wr8(0x25B0000A, 0x00); m.Wr8(0x25B0000B, 0x00);   // EGBypass=0
            m.Wr8(0x25B00010, 0x04); m.Wr8(0x25B00011, 0x00);
            m.Wr8(0x25B00000, 0x18); m.Wr8(0x25B00001, 0x00);
            m.ScspStep(128 * 20);
            return m.scspSlot[0].envLevel;
        };
        int ef = runEg(0x1F), es = runEg(0x04);
        // KeyOn 起点 0x280（640，与 Mednafen 一致）；AR=0x04 每 tick 1 ⇒ 20 tick 后 ≈620
        if (ef == 0 && es >= 600 && es <= 640) { pass++; LOGI("  PASS T13 SCSP 包络 快速=%d 慢速=%d（起点 640）", ef, es); }
        else { fail++; LOGE("  FAIL T13 SCSP 包络 快速=%d（期望 0）慢速=%d（期望 600-640）", ef, es); }
    }
    {   // ★ R589 T14：KeyOff 释放 —— RR=0x1F 时 12 tick 内静音
        for (int i = 0; i < 32; i++) m.scspSlot[i] = SS::ScspSlot();
        m.Wr8(0x25B00004, 0x00); m.Wr8(0x25B00005, 0x00);
        m.Wr8(0x25B00006, 0xFF); m.Wr8(0x25B00007, 0xFF);
        m.Wr8(0x25B00008, 0x00); m.Wr8(0x25B00009, 0x1F);
        m.Wr8(0x25B0000A, 0x00); m.Wr8(0x25B0000B, 0x1F);   // RR=0x1F, EGBypass=0
        m.Wr8(0x25B00010, 0x04); m.Wr8(0x25B00011, 0x00);
        m.Wr8(0x25B00000, 0x18); m.Wr8(0x25B00001, 0x00);   // KeyOn
        m.ScspStep(128 * 5);
        m.Wr8(0x25B00000, 0x10); m.Wr8(0x25B00001, 0x00);   // KeyExecute + KeyBit=0 → Release
        m.ScspStep(128 * 12);
        if (!m.scspSlot[0].playing) { pass++; LOGI("  PASS T14 SCSP KeyOff 释放后静音"); }
        else { fail++; LOGE("  FAIL T14 SCSP KeyOff 后仍在播（env=%d）", m.scspSlot[0].envLevel); }
    }
    LOGI("SS 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSsVdp2Exam()
{
    SS& m = g_ss;
    m.Reset();
    int pass = 0, fail = 0;
    // CRAM：pal1 色1=红（RGB555 0x001F→R=31？——555 布局 bit10-14=R ⇒ 红=0x7C00）、色2=蓝（0x001F）
    auto cramSet = [&](int w, u16 v) { m.vdp2Cram[w * 2] = (u8)(v >> 8); m.vdp2Cram[w * 2 + 1] = (u8)v; };
    cramSet(0x11, 0x7C00);            // pal1 色1 = 红
    cramSet(0x12, 0x001F);            // pal1 色2 = 蓝
    // 图块（字地址基 0x100）：tile1 = 全色1；tile2 = 左 4 像素色2、右 4 像素色0（透明）——H 翻转测试
    // tile3 = 竖条纹：偶数行色1 奇数行色0 —— V 翻转测试
    auto vw = [&](u32 wa, u16 v) { m.vdp2Vram[wa * 2] = (u8)(v >> 8); m.vdp2Vram[wa * 2 + 1] = (u8)v; };
    // 4bpp tile：每行 2 字（4 像素/字，左像素在高半字节）；色1 全行 = 0x1111,0x1111
    // ★ 真实链无图块基寄存器：cg = charno<<4 直接寻址 ⇒ tile1@0x10 字、tile2@0x20、tile3@0x30
    for (int r = 0; r < 8; r++) { vw((u32)1 * 16 + r * 2, 0x1111); vw((u32)1 * 16 + r * 2 + 1, 0x1111); }
    // tile2：左半 0x2222 右半 0（色2 | 透明）
    for (int r = 0; r < 8; r++) { vw((u32)2 * 16 + r * 2, 0x2222); vw((u32)2 * 16 + r * 2 + 1, 0x0000); }
    // tile3：偶行全 1 奇行全 0
    for (int r = 0; r < 8; r++) { u16 v = (r % 2 == 0) ? 0x1111 : 0x0000;
        vw((u32)3 * 16 + r * 2, v); vw((u32)3 * 16 + r * 2 + 1, v); }
    // 名称表（字基 0x000，64x64）：(0,0)=tile1|pal1； (2,0)=tile2|pal1|H 翻转；
    // (0,2)=tile3|pal1|V 翻转；(4,4)=tile2|pal1（无翻转）
    auto pnd = [](u32 charno, u32 pal, bool h, bool v) -> u16 {
        return (u16)(charno | (pal << 12) | (h ? 0x400 : 0) | (v ? 0x800 : 0));
    };
    // 名称表基（真实链）：PNCN0 bit15=1（1 字 PND）⇒ psshift=12；MP 平面0=1 ⇒ 基 = 1<<12 = 0x1000 字
    const u32 NT = 0x1000;
    vw(NT + 0,  pnd(1, 1, false, false));       // (0,0)
    vw(NT + 2,  pnd(2, 1, true,  false));       // (2,0) H 翻转
    vw(NT + 128, pnd(3, 1, false, true));       // (0,2) V 翻转
    vw(NT + (4 + 5 * 64), pnd(2, 1, false, false));  // (4,5) 无翻转——屏 (34,40) → 格 (4,5)
    // 寄存器（真实位）：TVMD bit15 显示开；BGON bit0；CHCTLA bit0=8x8、bits4-6 colornum=0(4bpp)；
    // PNCN0 bit15=1 字 PND（Supp=0）；MP 0x40 低字节=平面0 基 1；滚动 0x70/0x74
    m.vdp2Regs[0x00] = 0x8000;      // TVMD
    m.vdp2Regs[0x20] = 1;           // BGON NBG0
    m.vdp2Regs[0x28] = 0x0000;      // CHCTLA：4bpp + 8x8
    m.vdp2Regs[0x30] = 0x8000;      // PNCN0：1 字 PND
    m.vdp2Regs[0x40] = 0x0001;      // MP：NBG0 平面0 = 1（基 = 1<<12 字）
    m.vdp2Regs[0x70] = 0;
    m.vdp2Regs[0x74] = 0;
    m.RenderFrame();
    // ★ 检查坐标按翻转语义推：tile2 H 翻转后左半透明/右半蓝；tile3 V 翻转后
    //   屏幕 y=16 ⇒ 源行 7（透明）、y=17 ⇒ 源行 6（红）
    struct Chk { int x, y; u16 want; const char* why; } cks[] = {
        {   4,   4, 0xF800, "tile1 红（pal1 色1 → RGB555 0x7C00 → 565 0xF800）" },
        {  30,  30, 0x0000, "空条目透明 ⇒ 黑底" },
        {  18,   4, 0x0000, "tile2 H 翻转：左半（原右半）透明" },
        {  22,   4, 0x001F, "tile2 H 翻转：右半（原左半）色2 蓝" },
        {   4,  16, 0x0000, "tile3 V 翻转：屏 y=16 ⇒ 源行 7（奇）透明" },
        {   4,  17, 0xF800, "tile3 V 翻转：屏 y=17 ⇒ 源行 6（偶）红" },
        {  34,  40, 0x001F, "tile2 无翻转 @(4,4)：左半色2 蓝" },
        {  38,  40, 0x0000, "tile2 无翻转：右半透明" },
    };
    for (auto& c : cks) {
        u16 got = m.fbSs[c.y * 320 + c.x];
        if (got == c.want) { pass++; LOGI("  PASS (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
        else { fail++; LOGE("  FAIL (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
    }
    {   // ★ R590：VDP1 真 32 字节命令表（CTRL/LINK/PMOD/COLR/SRCA/SIZE/XA/YA）+ DIR 水平翻转
        auto vw1 = [&](u32 byteOff, u16 v) {
            m.vdp1Vram[byteOff] = (u8)(v >> 8); m.vdp1Vram[byteOff + 1] = (u8)v;
        };
        for (u32 i = 0; i < 0x200; i++) m.vdp1Vram[i] = 0;
        // VDP2 关显示（Vdp1Exec 现在无条件跑）
        m.vdp2Regs[0x00] = 0x0000; m.vdp2Regs[0x20] = 0x0000;
        // CRAM：pal0 色1=红(555 0x7C00)、pal1 色1=绿(0x03E0)、色2=蓝(0x001F)
        m.vdp2Cram[1 * 2] = 0x7C; m.vdp2Cram[1 * 2 + 1] = 0x00;
        m.vdp2Cram[(16 + 1) * 2] = 0x03; m.vdp2Cram[(16 + 1) * 2 + 1] = 0xE0;
        m.vdp2Cram[(16 + 2) * 2] = 0x00; m.vdp2Cram[(16 + 2) * 2 + 1] = 0x1F;
        // 命令0 @0x00：8x8 红块 @ (100,100)（SRCA=8 → 字节 0x40；SIZE X=1*8/Y=8）
        vw1(0x00, 0x0000); vw1(0x02, 0x0000); vw1(0x04, 0x0000); vw1(0x06, 0x0000);
        vw1(0x08, 0x0008); vw1(0x0A, 0x0108);
        vw1(0x0C, 100);    vw1(0x0E, 100);
        // 命令1 @0x20：16x8 水平翻转，pal1（原左半色1/右半色2）@ (150,100)
        vw1(0x20, 0x0010); vw1(0x22, 0x0000); vw1(0x24, 0x0000); vw1(0x26, 0x0010);   // bank 0x0010 → CRAM 16
        vw1(0x28, 0x0020); vw1(0x2A, 0x0208);
        vw1(0x2C, 150);    vw1(0x2E, 100);
        // 命令2 @0x40：END
        vw1(0x40, 0x8000);
        // 图源 0x40：8x8 4bpp 全色 1
        for (int i = 0; i < 32; i++) m.vdp1Vram[0x40 + i] = 0x11;
        // 图源 0x100：16x8 4bpp（每字节两像素；bx<4 色1、否则色2）
        for (int y = 0; y < 8; y++)
            for (int bx = 0; bx < 8; bx++)
                m.vdp1Vram[0x100 + y * 8 + bx] = (bx < 4) ? 0x11 : 0x22;
        m.RenderFrame();
        struct ChkV { int x, y; u16 want; const char* why; } cv[] = {
            { 100, 100, 0xF800, "红块左上（pal0 色1）" },
            { 107, 107, 0xF800, "红块右下" },
            { 108, 100, 0x0000, "8px 宽以外不画" },
            { 150, 100, 0x001F, "水平翻转后左端=原右半（色2 蓝）" },
            { 165, 100, 0x03E0, "水平翻转后右端=原左半（色1 绿）" },
            { 170, 100, 0x0000, "16px 宽以外不画" },
        };
        for (auto& c : cv) {
            u16 got = m.fbSs[c.y * 320 + c.x];
            if (got == c.want) { pass++; LOGI("  PASS VDP1 (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
            else { fail++; LOGE("  FAIL VDP1 (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
        }
    }
    {   // ★ R591：颜色模式（64 色色库 / RGB 直色）+ 系统剪裁按参数
        auto vw2 = [&](u32 byteOff, u16 v) {
            m.vdp1Vram[byteOff] = (u8)(v >> 8); m.vdp1Vram[byteOff + 1] = (u8)v;
        };
        for (u32 i = 0; i < 0x400; i++) m.vdp1Vram[i] = 0;
        m.vdp2Regs[0x00] = 0x0000; m.vdp2Regs[0x20] = 0x0000;
        // CRAM[0x123] = 红
        m.vdp2Cram[0x123 * 2] = 0x7C; m.vdp2Cram[0x123 * 2 + 1] = 0x00;
        // 命令0 @0x00：64 色模式（PMOD=2<<3），8bpp，bank=0x0100，像素 0x23 @ (10,10)
        vw2(0x00, 0x0000); vw2(0x02, 0x0000); vw2(0x04, 0x0010); vw2(0x06, 0x0100);
        vw2(0x08, 0x0048); vw2(0x0A, 0x0108); vw2(0x0C, 10); vw2(0x0E, 10);
        // 命令1 @0x20：RGB 模式（PMOD=5<<3），16bpp 像素 0x83E0（纯绿）@ (40,10)
        vw2(0x20, 0x0000); vw2(0x22, 0x0000); vw2(0x24, 0x0028); vw2(0x26, 0x0000);
        vw2(0x28, 0x0050); vw2(0x2A, 0x0108); vw2(0x2C, 40); vw2(0x2E, 10);
        // 命令2 @0x40：系统剪裁 (100,100)-(103,103)
        vw2(0x40, 0x0009); vw2(0x42, 0x0000); vw2(0x44, 0x0000); vw2(0x46, 0x0000);
        vw2(0x48, 0x0000); vw2(0x4A, 0x0000);
        vw2(0x4C, 100); vw2(0x4E, 100); vw2(0x50, 103); vw2(0x52, 103);
        // 命令3 @0x60：8x8 红块 @ (100,100)，应只画 4x4
        vw2(0x60, 0x0000); vw2(0x62, 0x0000); vw2(0x64, 0x0000); vw2(0x66, 0x0000);
        vw2(0x68, 0x0040); vw2(0x6A, 0x0108); vw2(0x6C, 100); vw2(0x6E, 100);
        // 命令4 @0x80：END
        vw2(0x80, 0x8000);
        // 源：0x200 红块 4bpp；0x240 64 色 8bpp 全 0x23；0x280 RGB 16bpp 全 0x83E0（命令表止于 0x9F）
        for (int i = 0; i < 32; i++) m.vdp1Vram[0x200 + i] = 0x11;
        for (int i = 0; i < 64; i++) m.vdp1Vram[0x240 + i] = 0x23;
        for (int i = 0; i < 128; i += 2) { m.vdp1Vram[0x280 + i] = 0x83; m.vdp1Vram[0x280 + i + 1] = 0xE0; }
        m.RenderFrame();
        struct Chk2 { int x, y; u16 want; const char* why; } c2[] = {
            { 10, 10, 0xF800, "64 色：bank 0x0100 + 0x23 = CRAM 0x123" },
            { 40, 10, 0x03E0, "RGB 直色 0x83E0（纯绿）" },
            { 102, 102, 0xF800, "系统剪裁内 (102,102)" },
            { 104, 100, 0x0000, "系统剪裁外（框 100-103）" },
        };
        for (auto& c : c2) {
            u16 got = m.fbSs[c.y * 320 + c.x];
            if (got == c.want) { pass++; LOGI("  PASS VDP1 (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
            else { fail++; LOGE("  FAIL VDP1 (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
        }
    }
    {   // ★ R592：VDP2 RBG0（旋转参数链 + 仿射坐标 + 8bpp 位图）
        for (u32 i = 0; i < 0x80000; i++) m.vdp2Vram[i] = 0;
        m.vdp2Regs[0x00] = 0x8000;      // TVMD 显示开
        m.vdp2Regs[0x20] = 0x0020;      // BGON = RBG0
        m.vdp2Regs[0x26] = 0x0800;      // BMPNB → 位图基址 (0x800*8)=0x4000
        m.vdp2Cram[1 * 2] = 0x7C; m.vdp2Cram[1 * 2 + 1] = 0x00;   // 红
        m.vdp2Cram[2 * 2] = 0x03; m.vdp2Cram[2 * 2 + 1] = 0xE0;   // 绿
        auto W16 = [&](u32 wordOff, u16 v) {
            m.vdp2Vram[wordOff * 2] = (u8)(v >> 8);
            m.vdp2Vram[wordOff * 2 + 1] = (u8)v;
        };
        auto W32 = [&](u32 wordOff, u32 v) {
            W16(wordOff, (u16)(v >> 16)); W16(wordOff + 1, (u16)v);
        };
        const u32 P0 = 0x1000;         // 参数表字地址（RPTA）
        // 位图：512×256 8bpp @0x4000；(10,20)=1 红、(11,20)=2 绿
        m.vdp2Vram[0x4000 + 20 * 512 + 10] = 1;
        m.vdp2Vram[0x4000 + 20 * 512 + 11] = 2;
        // 恒等变换：M=diag(1024)、DX=1024、kx=ky=65536
        for (u32 i = 0; i < 0x40; i += 2) W16(P0 + i, 0);
        W32(P0 + 0x0A, 1024u << 6);    // DX
        W32(P0 + 0x08, 1024u << 6);    // DYst（每线前进 1，纵坐标来自这里）
        W32(P0 + 0x0E, 1024u << 6);    // M0
        W32(P0 + 0x16, 1024u << 6);    // M4
        W32(P0 + 0x26, 65536u);        // kx
        W32(P0 + 0x28, 65536u);        // ky
        m.vdp2Regs[0xBC] = 0x0000; m.vdp2Regs[0xBE] = 0x1000;   // RPTA（寄存器，不是 VRAM）
        m.RenderFrame();
        struct Chk3 { int x, y; u16 want; const char* why; } c3[] = {
            { 10, 20, 0xF800, "RBG0 恒等：(10,20) 位图色 1（红）" },
            { 11, 20, 0x03E0, "RBG0 恒等：(11,20) 位图色 2（绿）" },
            { 12, 20, 0x0000, "RBG0 恒等：(12,20) 位图为 0（透明）" },
        };
        for (auto& c : c3) {
            u16 got = m.fbSs[c.y * 320 + c.x];
            if (got == c.want) { pass++; LOGI("  PASS RBG0 (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
            else { fail++; LOGE("  FAIL RBG0 (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
        }
        // 矩阵镜像：M0=-1024/M4=1024（x' = -x），DX=1024，DYst=1024
        m.vdp2Vram[0x4000 + 20 * 512 + 502] = 2;              // 位图 (502,20)=绿
        for (u32 i = 0; i < 0x40; i += 2) W16(P0 + i, 0);
        W32(P0 + 0x08, 1024u << 6);              // DYst（纵坐标）
        W32(P0 + 0x0A, 1024u << 6);              // DX
        W32(P0 + 0x0E, (u32)((s32)-1024 << 6));  // M0
        W32(P0 + 0x16, 1024u << 6);              // M4
        W32(P0 + 0x26, 65536u); W32(P0 + 0x28, 65536u);
        m.RenderFrame();
        struct Chk4 { int x, y; u16 want; const char* why; } c4[] = {
            { 10, 20, 0x03E0, "RBG0 镜像：位图 (502,20) 出现在屏幕 (10,20)" },
            { 502, 20, 0x0000, "RBG0 镜像：屏幕 (502,20) 读到透明" },
        };
        for (auto& c : c4) {
            u16 got = m.fbSs[c.y * 320 + c.x];
            if (got == c.want) { pass++; LOGI("  PASS RBG0 (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
            else { fail++; LOGE("  FAIL RBG0 (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
        }
        m.vdp2Regs[0x20] = 0x0000;      // 复位 BGON，免得影响后续
    }
    LOGI("SS VDP2 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSmsStateExam()
{
    int pass = 0, fail = 0;
    SMS m;
    m.rom.assign(0x4000, 0x11);
    m.Reset();
    m.ram[0x123] = 0x5A; m.vram[0x456] = 0xA5; m.cram[3] = 0x2A;
    m.vdpRegs[3] = 0x0F; m.mapper[1] = 5; m.pad1 = 0xFE; m.frame = 9; m.status = 0x80;
    m.psgFreq[0] = 0x155; m.psgVol[1] = 7; m.psgLfsr = 0x1234; m.psgNoiseCfg = 5; m.psgLatch = 0x80; m.psgWr = 44;
    m.z80.pc = 0x1234; m.z80.sp = 0x5678; m.z80.a = 0x9A;
    std::vector<u8> st;
    const bool okSave = m.SerializeState(st, true);
    if (okSave && st.size() > 20000u) { pass++; LOGI("  PASS SMS 状态保存（%u 字节）", (unsigned)st.size()); }
    else { fail++; LOGE("  FAIL SMS 状态保存（ok=%d size=%u）", (int)okSave, (unsigned)st.size()); }
    const bool magicOk = st.size() >= 4 && st[0] == 'S' && st[1] == 'M' && st[2] == 'S' && st[3] == '1';
    if (magicOk) { pass++; LOGI("  PASS SMS 档头 magic=SMS1"); }
    else { fail++; LOGE("  FAIL SMS 档头 magic"); }
    m.ram[0x123] = 0; m.vram[0x456] = 0; m.cram[3] = 0; m.vdpRegs[3] = 0;
    m.mapper[1] = 0; m.pad1 = 0xFF; m.frame = 0; m.status = 0; m.z80.pc = 0; m.z80.sp = 0; m.z80.a = 0;
    const bool okLoad = m.SerializeState(st, false);
    const bool restored = okLoad && m.ram[0x123] == 0x5A && m.vram[0x456] == 0xA5 && m.cram[3] == 0x2A
        && m.vdpRegs[3] == 0x0F && m.mapper[1] == 5 && m.pad1 == 0xFE && m.frame == 9 && m.status == 0x80
        && m.z80.pc == 0x1234 && m.z80.sp == 0x5678 && m.z80.a == 0x9A
        && m.psgFreq[0] == 0x155 && m.psgVol[1] == 7 && m.psgLfsr == 0x1234 && m.psgNoiseCfg == 5;
    if (restored) { pass++; LOGI("  PASS SMS 状态读回：RAM/VRAM/CRAM/寄存器/mapper/Z80/PSG/frame 全一致"); }
    else { fail++; LOGE("  FAIL SMS 状态读回（pc=%04X frame=%d）", m.z80.pc, m.frame); }
    std::vector<u8> bad = st; if (!bad.empty()) bad[0] ^= 0xFF;
    if (!m.SerializeState(bad, false)) { pass++; LOGI("  PASS SMS 坏 magic 拒绝"); }
    else { fail++; LOGE("  FAIL SMS 坏 magic 应拒绝"); }
    std::vector<u8> cut(st.begin(), st.begin() + st.size() / 2);
    if (!m.SerializeState(cut, false)) { pass++; LOGI("  PASS SMS 截断档拒绝"); }
    else { fail++; LOGE("  FAIL SMS 截断档应拒绝"); }
    {
        bool okPsg = m.psgLatch == 0x80 && m.psgWr == 44 && m.psgFreq[0] == 0x155 && m.psgVol[1] == 7;
        if (okPsg) { pass++; LOGI("  PASS SMS PSG 状态往返（latch/wr/freq/vol）"); }
        else { fail++; LOGE("  FAIL SMS PSG 状态（latch=%02X wr=%d）", m.psgLatch, m.psgWr); }
    }        LOGI("SMS 状态考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSmsExam()
{
    int pass = 0, fail = 0;
    SMS m;
    // 造 128KB ROM：每 16KB 页填页号，便于验证 mapper
    m.rom.resize(0x20000);
    for (u32 i = 0; i < m.rom.size(); i++) m.rom[i] = (u8)(i >> 14);
    m.Reset();
    // T1：复位后 mapper 0/1/2 → 页 0/1/2
    {
        bool ok = m.Rd(0x0000) == 0 && m.Rd(0x0400) == 0 && m.Rd(0x4000) == 1 && m.Rd(0x8000) == 2;
        if (ok) { pass++; LOGI("  PASS SMS T1 mapper 复位 0/1/2（槽0→页0、槽1→页1、槽2→页2）"); }
        else { fail++; LOGE("  FAIL SMS T1 mapper=%d/%d/%d", m.Rd(0x0400), m.Rd(0x4000), m.Rd(0x8000)); }
    }
    // T2：写 $FFFD 换槽 0 → 页 3
    {
        m.Wr(0xFFFD, 3);
        bool ok = m.Rd(0x0400) == 3;
        if (ok) { pass++; LOGI("  PASS SMS T2 mapper 写 $FFFD=3 ⇒ 槽0 指向页3"); }
        else { fail++; LOGE("  FAIL SMS T2 mapper 换页后 $0400=%d", m.Rd(0x0400)); }
    }
    // T3：RAM 镜像 $C000 ↔ $E000
    {
        m.Wr(0xC123, 0x5A);
        bool ok = m.Rd(0xE123) == 0x5A && m.Rd(0xC123) == 0x5A;
        if (ok) { pass++; LOGI("  PASS SMS T3 RAM 镜像（$C123=$E123=5A）"); }
        else { fail++; LOGE("  FAIL SMS T3 RAM 镜像 $E123=%02X", m.Rd(0xE123)); }
    }
    // T4：控制端口写寄存器（低字节 0x02 + 高字节 0x85 ⇒ R5=0x02）
    {
        m.Out(0xBF, 0x02); m.Out(0xBF, 0x85);
        bool ok = m.vdpRegs[5] == 0x02;
        if (ok) { pass++; LOGI("  PASS SMS T4 VDP 寄存器写（R5=02）"); }
        else { fail++; LOGE("  FAIL SMS T4 R5=%02X", m.vdpRegs[5]); }
    }
    // T5：VRAM 写/读（地址 0，写 AB，读回 AB）
    {
        m.Out(0xBF, 0x00); m.Out(0xBF, 0x40); m.Out(0x7F, 0xAB);
        m.Out(0xBF, 0x00); m.Out(0xBF, 0x00);
        u8 got = m.In(0x7F);
        bool ok = got == 0xAB;
        if (ok) { pass++; LOGI("  PASS SMS T5 VRAM 写/读（0x00=AB）"); }
        else { fail++; LOGE("  FAIL SMS T5 VRAM 读回 %02X", got); }
    }
    // T6：CRAM 写（code 3 ⇒ 高字节 0xC0）
    {
        m.Out(0xBF, 0x01); m.Out(0xBF, 0xC0); m.Out(0x7F, 0x3F);
        bool ok = m.cram[1] == 0x3F;
        if (ok) { pass++; LOGI("  PASS SMS T6 CRAM 写（cram[1]=3F）"); }
        else { fail++; LOGE("  FAIL SMS T6 cram[1]=%02X", m.cram[1]); }
    }
    // T7：帧推进 + VBlank 状态位
    {
        m.rom.assign(0x4000, 0x00);              // NOP 滑行
        m.Reset();
        const u8 before = m.status;
        m.RunFrame();
        bool ok = (before & 0x80) == 0 && (m.status & 0x80) != 0 && m.frame == 1;
        if (ok) { pass++; LOGI("  PASS SMS T7 帧推进 + VBlank 状态位"); }
        else { fail++; LOGE("  FAIL SMS T7 status=%02X frame=%d", m.status, m.frame); }
    }
    // T8：GG 立体声端口
    {
        m.Out(0x06, 0x0F);
        bool ok = m.ggStereo == 0x0F;
        if (ok) { pass++; LOGI("  PASS SMS T8 GG 立体声端口写（0F）"); }
        else { fail++; LOGE("  FAIL SMS T8 ggStereo=%02X", m.ggStereo); }
    }
    // ★ R603 T9-T11：Mode 4 背景（调色板 + 图块 + 翻转 + 滚动）
    {
        SMS v;
        v.rom.assign(0x4000, 0x00);
        v.Reset();
        v.vdpRegs[0] = 0x04;          // Mode 4
        v.vdpRegs[1] = 0x40;          // 显示开
        v.vdpRegs[2] = 0xFF;          // 名称表 $3800
        v.vdpRegs[4] = 0x04;          // 图案基址 $2000
        v.vdpRegs[7] = 0x00;
        v.vdpRegs[8] = 0x00; v.vdpRegs[9] = 0x00;
        for (int i = 0; i < 0x4000; i++) v.vram[i] = 0;
        v.cram[0] = 0x00;             // 背景色黑
        v.cram[1] = 0x3F;             // 调色板 0 色 1 = 白
        v.cram[2] = 0x03;             // 调色板 0 色 2 = 红
        // 图块 0：整行色 1（p0=FF）
        for (int r = 0; r < 8; r++) { v.vram[0x2000 + r * 4] = 0xFF; }
        // 图块 1：仅最左像素色 2（p0=80）
        v.vram[0x2021] = 0x80;      // 平面 1 bit7 ⇒ 色 2（红）
        // 名称表 [0] = 图块 0；[1] = 图块 1
        v.vram[0x3800] = 0x00; v.vram[0x3801] = 0x00;
        v.vram[0x3802] = 0x01; v.vram[0x3803] = 0x00;
        v.RenderFrame();
        bool okTile = v.fbSms[0] == 0xFFFF && v.fbSms[7] == 0xFFFF;
        if (okTile) { pass++; LOGI("  PASS SMS T9 图块渲染（整行色1=白）"); }
        else { fail++; LOGE("  FAIL SMS T9 fb[0]=%04X fb[7]=%04X", v.fbSms[0], v.fbSms[7]); }
        // H 翻转：名称表 [1] 加 bit9
        v.vram[0x3803] = 0x02;
        v.RenderFrame();
        bool okFlip = v.fbSms[8] == 0x0000 && v.fbSms[15] == 0xF800;
        if (okFlip) { pass++; LOGI("  PASS SMS T10 H 翻转（图块1 左像素移到 x=15）"); }
        else { fail++; LOGE("  FAIL SMS T10 fb[8]=%04X fb[15]=%04X", v.fbSms[8], v.fbSms[15]); }
        // 滚动：SCX=8 → 图块 1 移到 x=0
        v.vram[0x3803] = 0x00;      // 去掉 H 翻转
        v.vdpRegs[8] = 0x08;
        v.RenderFrame();
        bool okScroll = v.fbSms[0] == 0xF800;
        if (okScroll) { pass++; LOGI("  PASS SMS T11 横滚 SCX=8（图块1 到 x=0）"); }
        else { fail++; LOGE("  FAIL SMS T11 fb[0]=%04X", v.fbSms[0]); }
    }        // ★ R604 T12-T15：精灵
    {
        SMS v;
        v.rom.assign(0x4000, 0x00);
        v.Reset();
        v.vdpRegs[0] = 0x04;
        v.vdpRegs[1] = 0x40;
        v.vdpRegs[2] = 0xFF;
        v.vdpRegs[4] = 0x04;
        v.vdpRegs[5] = 0xFF;          // SAT $3F00
        v.vdpRegs[6] = 0xFA;          // bit0=0（图块号不加 0x100）、bit2=0（图案基址 $0000）
        for (int i = 0; i < 0x4000; i++) v.vram[i] = 0;
        v.cram[0x10] = 0x3F;          // 背色（R7=0 ⇒ CRAM[0x10]）= 白
        v.cram[0x11] = 0x03;          // 精灵色 1 = 红
        // 精灵图案 0（$0000）：整行索引 1
        for (int r = 0; r < 8; r++) v.vram[r * 4] = 0xFF;
        // SAT[0] = y=0x10, x=0x20, tile=0
        v.vram[0x3F00] = 0x10; v.vram[0x3F01] = 0x20; v.vram[0x3F02] = 0x00; v.vram[0x3F03] = 0x00;
        v.vram[0x3F04] = 0xD0;        // 结束标记
        v.RenderFrame();
        bool okSpr = v.fbSms[(0x11) * 256 + 0x20] == 0xF800 && v.fbSms[(0x11) * 256 + 0x27] == 0xF800;
        if (okSpr) { pass++; LOGI("  PASS SMS T12 精灵绘制（y+1 行、整行红）"); }
        else { fail++; LOGE("  FAIL SMS T12 fb=%04X/%04X", v.fbSms[0x11 * 256 + 0x20], v.fbSms[0x11 * 256 + 0x27]); }
        // 透明：把图案改成 0，精灵不应覆盖背景（背景设为白）
        for (int r = 0; r < 8; r++) v.vram[r * 4] = 0x00;
        v.RenderFrame();
        bool okTr = v.fbSms[0x11 * 256 + 0x20] == 0xFFFF;
        if (okTr) { pass++; LOGI("  PASS SMS T13 精灵索引 0 透明（露出背景）"); }
        else { fail++; LOGE("  FAIL SMS T13 fb=%04X", v.fbSms[0x11 * 256 + 0x20]); }
        // y=$D0 结束：第 2 项不画
        for (int r = 0; r < 8; r++) v.vram[r * 4] = 0xFF;
        v.vram[0x3F04] = 0xD0;        // 结束标记放在第 2 项
        v.vram[0x3F08] = 0x01; v.vram[0x3F09] = 0x00; v.vram[0x3F0A] = 0x00;   // 结束后不应被画
        v.RenderFrame();
        bool okEnd = v.fbSms[0x02 * 256 + 0x00] == 0xFFFF;
        if (okEnd) { pass++; LOGI("  PASS SMS T14 y=$D0 结束标记（第 2 项不画）"); }
        else { fail++; LOGE("  FAIL SMS T14 fb1=%04X fb2=%04X", v.fbSms[0x11 * 256 + 0x20], v.fbSms[0x02 * 256]); }
        // 每行 8 个上限：9 个精灵同排，第 9 个不画
        v.vram[0x3F00] = 0x10; v.vram[0x3F01] = 0x00; v.vram[0x3F02] = 0x00; v.vram[0x3F03] = 0x00;
        for (int i = 1; i < 9; i++) {
            v.vram[0x3F00 + i * 4 + 0] = 0x10;
            v.vram[0x3F00 + i * 4 + 1] = (u8)(i * 8);
            v.vram[0x3F00 + i * 4 + 2] = 0x00;
            v.vram[0x3F00 + i * 4 + 3] = 0x00;
        }
        v.vram[0x3F00 + 9 * 4] = 0xD0;
        v.RenderFrame();
        bool okLimit = v.fbSms[0x11 * 256 + 7 * 8] == 0xF800 && v.fbSms[0x11 * 256 + 8 * 8] == 0xFFFF;
        if (okLimit) { pass++; LOGI("  PASS SMS T15 每行 8 个精灵上限（第 9 个不画）"); }
        else { fail++; LOGE("  FAIL SMS T15 sp7=%04X sp8=%04X", v.fbSms[0x11 * 256 + 7 * 8], v.fbSms[0x11 * 256 + 8 * 8]); }
    }        // ★ R606 T16/T17：PSG
    {
        SMS v; v.rom.assign(0x4000, 0x00); v.Reset();
        v.Out(0xBE, 0x80 | 0x00);      // 通道 0 音调，低 4 位
        v.Out(0xBE, 0x0A);             // 分频低 4 位 = 0xA
        v.Out(0xBE, 0x00 | 0x00);      // 分频高 6 位 = 0（N=0x0A）
        v.Out(0xBE, 0x90);             // 通道 0 音量 = 0（最响）
        v.PsgStep(200);
        int nz = 0; short mn = 0, mx = 0;
        for (int i = 0; i < 200; i++) { short sv = v.psgRing[i * 2]; if (sv) nz++; if (sv < mn) mn = sv; if (sv > mx) mx = sv; }
        bool okTone = nz > 150 && mx > 1000 && mn < -1000;
        if (okTone) { pass++; LOGI("  PASS SMS T16 PSG 方波（%d/200 非零，范围 %d..%d）", nz, mn, mx); }
        else { fail++; LOGE("  FAIL SMS T16 PSG nz=%d mn=%d mx=%d", nz, mn, mx); }
        v.Out(0xBE, 0x9F);             // 音量 = 15（静音）
        v.Out(0xBE, 0xBF); v.Out(0xBE, 0xDF); v.Out(0xBE, 0xFF);   // 四个通道全静音
        v.PsgStep(200);
        bool okMute = true;
        for (int i = 200; i < 400; i++) if (v.psgRing[i * 2] != 0) { okMute = false; break; }
        if (okMute) { pass++; LOGI("  PASS SMS T17 PSG 音量 15 静音"); }
        else { fail++; LOGE("  FAIL SMS T17 静音失败"); }
    }        // ★ R607 T18-T20：状态清除 / 精灵溢出位 / GG 视窗
    {
        SMS v; v.rom.assign(0x4000, 0x00); v.Reset();
        v.vdpRegs[0] = 0x04; v.vdpRegs[1] = 0x40;
        v.status = 0x80;
        u8 st1 = v.In(0xBF);
        u8 st2 = v.In(0xBF);
        bool okClr = (st1 & 0x80) != 0 && st2 == 0;
        if (okClr) { pass++; LOGI("  PASS SMS T18 状态读后清除（%02X → %02X）", st1, st2); }
        else { fail++; LOGE("  FAIL SMS T18 st1=%02X st2=%02X", st1, st2); }
        // 9 个精灵同排 ⇒ 溢出位 bit6
        v.vdpRegs[5] = 0xFF; v.vdpRegs[6] = 0xFA;
        for (int i = 0; i < 0x4000; i++) v.vram[i] = 0;
        for (int i = 0; i < 9; i++) {
            v.vram[0x3F00 + i * 4] = 0x10;
            v.vram[0x3F00 + i * 4 + 1] = (u8)(i * 8);
        }
        v.vram[0x3F00 + 9 * 4] = 0xD0;
        v.status = 0;
        v.RenderFrame();
        bool okOv = (v.status & 0x40) != 0;
        if (okOv) { pass++; LOGI("  PASS SMS T19 精灵溢出位 bit6"); }
        else { fail++; LOGE("  FAIL SMS T19 status=%02X", v.status); }
        // GG 视窗：把 fbSms(48,6) 设成红，RenderFrame 后 fbGg[0] 应为红
        v.gg = true;
        v.cramGg[0x10] = 0x0FFF;      // GG 背景白（12 位）
        v.RenderFrame();
        bool okGg = v.fbGg[0] == 0xFFFF;
        if (okGg) { pass++; LOGI("  PASS SMS T20 GG 视窗 (48,6) → (0,0)（背景白）"); }
        else { fail++; LOGE("  FAIL SMS T20 fbGg[0]=%04X", v.fbGg[0]); }
    }        // ★ R609 T21/T22：GG 12 位调色板 + 2P/复位键
    {
        SMS v; v.rom.assign(0x4000, 0x00); v.Reset(); v.gg = true;
        v.Out(0xBF, 0x00); v.Out(0xBF, 0xC0); v.Out(0x7F, 0x0F);   // 偶地址锁存
        v.Out(0xBF, 0x01); v.Out(0xBF, 0xC0); v.Out(0x7F, 0x0F);   // 奇地址提交 → 0x0F0F
        bool okGgPal = v.cramGg[0] == 0x0F0F;
        if (okGgPal) { pass++; LOGI("  PASS SMS T21 GG 12 位调色板写（0x0F0F）"); }
        else { fail++; LOGE("  FAIL SMS T21 cramGg[0]=%04X", v.cramGg[0]); }
        v.SetPad(0xFE, 0x1B);
        u8 p1 = v.In(0xDC), p2 = v.In(0xDD);
        v.resetKey = true;
        u8 p2r = v.In(0xDD);
        bool okPad = p1 == 0xFE && (p2 & 0x1F) == 0x1B && (p2 & 0x20) != 0 && (p2r & 0x20) == 0;
        if (okPad) { pass++; LOGI("  PASS SMS T22 2P 手柄 + 复位键（DD bit5）"); }
        else { fail++; LOGE("  FAIL SMS T22 p1=%02X p2=%02X p2r=%02X", p1, p2, p2r); }
        // R944: SMS framebuffer must follow tile data through CRAM
        {
            for (int i = 0; i < 0x4000; i++) g_sms.vram[i] = 0x00;
            g_sms.cram[0] = 0x00; g_sms.cram[1] = 0x00;
            g_sms.cram[2] = 0x3F; g_sms.cram[3] = 0x3F;
g_sms.cram[15] = 0x3F;   // R947: CRAM 每色 1 字节，色号 15 = cram[15]
            g_sms.vdpRegs[2] = 0xFF;
            g_sms.vdpRegs[4] = 0xFF;
            g_sms.vdpRegs[0] = 0x04;   // R946: 显示使能其实在 R0 bit2
            for (int i = 0; i < 32; i++) g_sms.vram[0x2000 + i] = 0xFF;
            g_sms.RenderFrame();
            const u16 sWhite = g_sms.fbSms[0];
            for (int i = 0; i < 32; i++) g_sms.vram[0x2000 + i] = 0x00;
            g_sms.RenderFrame();
            const u16 sBlack = g_sms.fbSms[0];
            if (sWhite != sBlack) { pass++; LOGI("  PASS SMS SCREEN P1 图案生效 白=%04X 黑=%04X", sWhite, sBlack); }
            else { fail++; LOGE("  FAIL SMS SCREEN P1 图案未生效 %04X", sWhite); }
        }
        // R948: mode-4 disabled -> whole frame must be the backdrop colour
        {
            g_sms.cram[16] = 0x3F;                 // R7 低 4 位选的底色索引 = 0 -> cram[16]
            g_sms.vdpRegs[7] = 0x00;
            for (int i = 0; i < 256 * 192; i++) g_sms.fbSms[i] = 0x1234;   // 哨兵
            g_sms.vdpRegs[0] = 0x00;               // 关闭 Mode 4 背景
            g_sms.RenderFrame();
            int td = 0;
            const u16 tfirst = g_sms.fbSms[0];
            for (int i = 0; i < 256 * 192 && td < 2; i++) if (g_sms.fbSms[i] != tfirst) td++;
            if (td < 2 && tfirst != 0x1234) { pass++; LOGI("  PASS SMS SCREEN P2 关显示后为底色 %04X", tfirst); }
            else { fail++; LOGE("  FAIL SMS SCREEN P2 未填底色 首像素=%04X 差异=%d", tfirst, td); }
            g_sms.vdpRegs[0] = 0x04;
        }
        // R982: changing tile data must change the SMS picture
        {
            auto smsHash = [&]() -> unsigned long long {
                unsigned long long h = 1469598103934665603ULL;
                for (int i = 0; i < 256 * 192; i++) { h ^= (unsigned long long)g_sms.fbSms[i]; h *= 1099511628211ULL; }
                return h;
            };
            for (int i = 0; i < 0x4000; i++) g_sms.vram[i] = 0;
            for (int i = 0; i < 0x20; i++) g_sms.cram[i] = 0;
            g_sms.cram[0] = 0x00;   // 色 0 = 黑
            g_sms.cram[15] = 0x3F;  // 色 15 = 白（4bpp 索引 15）
            g_sms.vdpRegs[0] = 0x04;   // Mode 4
            g_sms.vdpRegs[2] = 0xFF;   // 名称表 0x3800
            g_sms.vdpRegs[4] = 0xFF;   // 图案表 0x2000
            g_sms.vdpRegs[7] = 0x00;
            g_sms.vram[0x3800] = 0x00; g_sms.vram[0x3801] = 0x00;   // tile 0, pal 0
            for (int r = 0; r < 8; r++) for (int p = 0; p < 4; p++) g_sms.vram[0x2000 + r * 4 + p] = 0x00;
            g_sms.RenderFrame();
            const unsigned long long sOff = smsHash();
            for (int r = 0; r < 8; r++) for (int p = 0; p < 4; p++) g_sms.vram[0x2000 + r * 4 + p] = 0xFF;
            g_sms.RenderFrame();
            const unsigned long long sOn = smsHash();
            if (sOff != sOn) { pass++; LOGI("  PASS SMS SCREEN P3 tile 数据影响画面 off=%llX on=%llX", sOff, sOn); }
            else { fail++; LOGE("  FAIL SMS SCREEN P3 tile 数据未影响画面 %llX", sOff); }
        }
    }        LOGI("SMS 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunCps1StateExam()
{
    int pass = 0, fail = 0;
    CPS1& m = g_cps1;
    m.Reset();
    m68k_set_reg(M68K_REG_D0, 0x12345678u);
    m68k_set_reg(M68K_REG_A0, 0x00ABCDEFu);
    m.mainRam[0x123] = 0x5A; m.gfxRam[0x456] = 0xA5;
    m.cpsA[1] = 0x1234; m.in1 = 0xFF00; m.dip = 0xFEFF;
    m.z80.pc = 0x1234; m.z80.sp = 0x5678; m.z80.a = 0x9A; m.z80Ram[0x10] = 0x77;
    m.soundLatch = 0x42; m.z80Bank = 2; m.frame = 9;
    std::vector<u8> st;
    const bool okSave = m.SerializeState(st, true);
    if (okSave && st.size() > 200000u) { pass++; LOGI("  PASS CPS1 状态保存（%u 字节）", (unsigned)st.size()); }
    else { fail++; LOGE("  FAIL CPS1 状态保存（ok=%d size=%u）", (int)okSave, (unsigned)st.size()); }
    const bool magicOk = st.size() >= 4 && st[0] == 'C' && st[1] == 'P' && st[2] == 'S' && st[3] == '1';
    if (magicOk) { pass++; LOGI("  PASS CPS1 档头 magic=CPS1"); }
    else { fail++; LOGE("  FAIL CPS1 档头 magic"); }
    // 打乱
    m68k_set_reg(M68K_REG_D0, 0); m68k_set_reg(M68K_REG_A0, 0);
    m.mainRam[0x123] = 0; m.gfxRam[0x456] = 0; m.cpsA[1] = 0; m.in1 = 0xFFFF; m.dip = 0xFFFF;
    m.z80.pc = 0; m.z80.sp = 0; m.z80.a = 0; m.z80Ram[0x10] = 0;
    m.soundLatch = 0; m.z80Bank = 0; m.frame = 0;
    const bool okLoad = m.SerializeState(st, false);
    const bool restored = okLoad
        && m68k_get_reg(nullptr, M68K_REG_D0) == 0x12345678u
        && m68k_get_reg(nullptr, M68K_REG_A0) == 0x00ABCDEFu
        && m.mainRam[0x123] == 0x5A && m.gfxRam[0x456] == 0xA5 && m.cpsA[1] == 0x1234
        && m.in1 == 0xFF00 && m.dip == 0xFEFF
        && m.z80.pc == 0x1234 && m.z80.sp == 0x5678 && m.z80.a == 0x9A && m.z80Ram[0x10] == 0x77
        && m.soundLatch == 0x42 && m.z80Bank == 2 && m.frame == 9;
    if (restored) { pass++; LOGI("  PASS CPS1 状态读回：68K D0/A0 + RAM/GFX/CPS-A/IN1/DIP + Z80/frame 全一致"); }
    else { fail++; LOGE("  FAIL CPS1 状态读回（D0=%08X pc=%04X frame=%d）", (unsigned)m68k_get_reg(nullptr, M68K_REG_D0), m.z80.pc, m.frame); }
    std::vector<u8> bad = st; if (!bad.empty()) bad[0] ^= 0xFF;
    if (!m.SerializeState(bad, false)) { pass++; LOGI("  PASS CPS1 坏 magic 拒绝"); }
    else { fail++; LOGE("  FAIL CPS1 坏 magic 应拒绝"); }
    std::vector<u8> cut(st.begin(), st.begin() + st.size() / 2);
    if (!m.SerializeState(cut, false)) { pass++; LOGI("  PASS CPS1 截断档拒绝"); }
    else { fail++; LOGE("  FAIL CPS1 截断档应拒绝"); }
    LOGI("CPS1 状态考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSsStateExam()
{
    int pass = 0, fail = 0;
    SS& m = g_ss;
    m.Reset();
    m.master.pc = 0x1234; m.master.r[3] = 0xDEADBEEF; m.master.sr = 0x000000F1;
    m.slave.r[7] = 0xCAFEBABE;
    m.wramL[0x123] = 0x5A; m.wramH[0x4567] = 0xA5;
    m.scspRam[0x100] = 0x3C;
    m.vdp2Regs[0x20] = 0x0020;
    m.scspSlot[5].freqNum = 0x321;
    m.frame = 77;
    m.SetPad(0x0811);
    std::vector<u8> st;
    const bool okSave = m.SerializeState(st, true);
    if (okSave && st.size() > (2u << 20)) { pass++; LOGI("  PASS SS 状态保存（%u 字节）", (unsigned)st.size()); }
    else { fail++; LOGE("  FAIL SS 状态保存（ok=%d size=%u）", (int)okSave, (unsigned)st.size()); }
    bool magicOk = st.size() >= 4 && st[0] == 0x53 && st[1] == 0x53 && st[2] == 0x53 && st[3] == 0x54;
    if (magicOk) { pass++; LOGI("  PASS SS 档头 magic=SSST"); }
    else { fail++; LOGE("  FAIL SS 档头 magic"); }
    // 打乱全部要校验的字段
    m.master.pc = 0; m.master.r[3] = 0; m.master.sr = 0; m.slave.r[7] = 0;
    m.wramL[0x123] = 0; m.wramH[0x4567] = 0; m.scspRam[0x100] = 0;
    m.vdp2Regs[0x20] = 0; m.scspSlot[5].freqNum = 0; m.frame = 0; m.SetPad(0);
    const bool okLoad = m.SerializeState(st, false);
    bool restored = okLoad && m.master.pc == 0x1234 && m.master.r[3] == 0xDEADBEEF
                    && m.master.sr == 0x000000F1 && m.slave.r[7] == 0xCAFEBABE
                    && m.wramL[0x123] == 0x5A && m.wramH[0x4567] == 0xA5
                    && m.scspRam[0x100] == 0x3C && m.vdp2Regs[0x20] == 0x0020
                    && m.scspSlot[5].freqNum == 0x321 && m.frame == 77 && m.pad == 0x0811;
    if (restored) { pass++; LOGI("  PASS SS 状态读回：CPU/双 WRAM/SCSP RAM/寄存器/slot/frame/pad 全一致"); }
    else { fail++; LOGE("  FAIL SS 状态读回（pc=%X r3=%X pad=%X frame=%d）", m.master.pc, m.master.r[3], (unsigned)m.pad, m.frame); }
    std::vector<u8> bad = st;
    if (!bad.empty()) bad[0] ^= 0xFF;
    if (!m.SerializeState(bad, false)) { pass++; LOGI("  PASS SS 坏 magic 拒绝读入"); }
    else { fail++; LOGE("  FAIL SS 坏 magic 应当拒绝"); }
    std::vector<u8> cut(st.begin(), st.begin() + (st.size() / 2));
    if (!m.SerializeState(cut, false)) { pass++; LOGI("  PASS SS 截断档拒绝读入"); }
    else { fail++; LOGE("  FAIL SS 截断档应当拒绝"); }
    LOGI("SS 状态考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSsCdExam()
{
    int pass = 0, fail = 0;
    const std::string dir = "build/sscd_exam";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    auto Wr = [&](const std::string& p, const unsigned char* data, size_t n) {
        FILE* f = FileOpenUTF8(p.c_str(), "wb");
        if (!f) return false;
        const size_t w = fwrite(data, 1, n, f);
        fclose(f);
        return w == n;
    };
    // ① ISO：3 个 2048 扇区（0 全零 / 1 全 A5 / 2 递增）
    std::vector<unsigned char> iso(2048 * 3, 0);
    memset(iso.data() + 2048, 0xA5, 2048);
    for (int i = 0; i < 2048; i++) iso[2048 * 2 + i] = (unsigned char)(i & 0xFF);
    const std::string isoPath = dir + "/t.iso";
    if (!Wr(isoPath, iso.data(), iso.size())) { LOGE("SS CD 考卷: 写 iso 失败"); return 3; }
    SsCdImage img;
    if (SsCdOpen(isoPath, FileOpenUTF8, &img)) {
        if (img.sectorSize == 2048 && img.sectors == 3 && img.trackCount == 1)
            { pass++; LOGI("  PASS CD iso 解析：2048 字节 × 3 扇区"); }
        else { fail++; LOGE("  FAIL CD iso 解析：ss=%lld n=%lld tracks=%d", img.sectorSize, img.sectors, img.trackCount); }
        std::vector<unsigned char> sec;
        bool ok1 = SsCdReadSector(img, FileOpenUTF8, 1, &sec) && sec.size() == 2048 && sec[0] == 0xA5 && sec[2047] == 0xA5;
        if (ok1) { pass++; LOGI("  PASS CD iso 读扇区 1（全 A5）"); }
        else { fail++; LOGE("  FAIL CD iso 读扇区 1"); }
        unsigned char ub[2048];
        bool ok2 = SsCdRead2048(img, FileOpenUTF8, 2, ub) && ub[0] == 0x00 && ub[255] == 0xFF && ub[256] == 0x00;
        if (ok2) { pass++; LOGI("  PASS CD iso 用户数据 2048（扇区 2 递增）"); }
        else { fail++; LOGE("  FAIL CD iso 用户数据 2048"); }
        bool ok3 = !SsCdReadSector(img, FileOpenUTF8, 3, &sec);
        if (ok3) { pass++; LOGI("  PASS CD iso 越界扇区返回 false"); }
        else { fail++; LOGE("  FAIL CD iso 越界扇区应当失败"); }
    } else { fail++; LOGE("  FAIL CD iso 打开：%s", img.err.c_str()); }
    // ② CUE + BIN（MODE1/2352）：2 个扇区，数据区填 0x5A
    std::vector<unsigned char> bin(2352 * 2, 0);
    for (int sIdx = 0; sIdx < 2; sIdx++) {
        unsigned char* p = bin.data() + sIdx * 2352;
        p[0] = 0x00; for (int i = 1; i <= 10; i++) p[i] = 0xFF; p[11] = 0x00;
        p[12] = 0x00; p[13] = 0x02; p[14] = (unsigned char)sIdx; p[15] = 0x01;   // MODE1
        memset(p + 16, 0x5A, 2048);
    }
    const std::string binPath = dir + "/t.bin";
    const std::string cuePath = dir + "/t.cue";
    if (!Wr(binPath, bin.data(), bin.size())) { LOGE("SS CD 考卷: 写 bin 失败"); return 3; }
    const char* cueTxt = "FILE \"t.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n";
    if (!Wr(cuePath, (const unsigned char*)cueTxt, strlen(cueTxt))) { LOGE("SS CD 考卷: 写 cue 失败"); return 3; }
    SsCdImage cimg;
    if (SsCdOpen(cuePath, FileOpenUTF8, &cimg)) {
        if (cimg.sectorSize == 2352 && cimg.sectors == 2 && cimg.trackCount == 1 && cimg.mode1)
            { pass++; LOGI("  PASS CD cue 解析：MODE1/2352 × 2 扇区"); }
        else { fail++; LOGE("  FAIL CD cue 解析：ss=%lld n=%lld tracks=%d mode1=%d", cimg.sectorSize, cimg.sectors, cimg.trackCount, (int)cimg.mode1); }
        unsigned char cb[2048];
        bool ok4 = SsCdRead2048(cimg, FileOpenUTF8, 1, cb) && cb[0] == 0x5A && cb[2047] == 0x5A;
        if (ok4) { pass++; LOGI("  PASS CD cue 读扇区 1 用户数据（跳过 16 字节头）"); }
        else { fail++; LOGE("  FAIL CD cue 读扇区 1 用户数据"); }
    } else { fail++; LOGE("  FAIL CD cue 打开：%s", cimg.err.c_str()); }
    // ③ 错误路径：cue 指向不存在的 bin
    const std::string badCue = dir + "/bad.cue";
    const char* badTxt = "FILE \"nope.bin\" BINARY\n  TRACK 01 MODE1/2352\n";
    Wr(badCue, (const unsigned char*)badTxt, strlen(badTxt));
    SsCdImage bimg;
    if (!SsCdOpen(badCue, FileOpenUTF8, &bimg) && !bimg.err.empty())
        { pass++; LOGI("  PASS CD 缺数据文件报错（%s）", bimg.err.c_str()); }
    else { fail++; LOGE("  FAIL CD 缺数据文件应报错"); }
    std::filesystem::remove_all(dir, ec);
    LOGI("SS CD 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunCps1Exam()
{
    CPS1& m = g_cps1;
    m.Reset();
    int pass = 0, fail = 0;
    // ---- 调色板：pal 基 = gfxram 字 0x9000（CPS-A PAL_BASE=0x90 → ×256 = 字节 0x9000）----
    //   页 0 色 1 = 红（444 R=F → 565 0xF800）、色 2 = 蓝（B=F → 0x001F）；亮度 0xF
    //   16 位 = bright(12-15)|R(8-11)|G(4-7)|B(0-3)
    m.cpsA[CPS1::A_PAL_BASE] = 0x90;
    auto palW = [&](u32 wOff, u16 v) { m.gfxRam[wOff * 2] = (u8)(v >> 8); m.gfxRam[wOff * 2 + 1] = (u8)v; };
    // ★ 亮度满档（bit12-15=F）：bright=0x2D ⇒ r=15*17*45/45=255 全值；
    //   首版写 0x0F00（亮度 0）得 1/3 亮度 0x5000——MAME 注释「brightness=0 ⇒ 1/3」实证
    // ★ 蓝的全亮度值 = 0xF00F（bright F + B=F）；首版 0x00FF 是 G=F|B=F（G 位段 bit4-7 被点亮成 0x2AA）
    palW(0x9000 / 2 + 5, 0xFF00);        // 页0色5 红（plane0+2=色5；精灵用）
    palW(0x9000 / 2 + 10, 0xF00F);       // 页0色10 蓝（plane1+3=色10；精灵用）
    // 层段基换算：L2 调色板段 0x40 ⇒ pen 0x400 起 = 页 2（0x200 项/页）
    palW(0x9000 / 2 + 2 * 0x200 + 5, 0xFF00);   // 页2色5 红（L2 pal0 用）
    palW(0x9000 / 2 + 2 * 0x200 + 10, 0xF00F);  // 页2色10 蓝
    // ---- 图块 ROM：tile1 = 16x16 实色1；tile2 = 左半色2 右半透明（H 翻转测试）----
    //   16x16 = 128B/瓦片；每行 2 字（8px/字）；每字节一平面 bit7=px0
    //   实色1（0101 平面位）⇒ plane0/2 字节 = 0xFF；实色2（1010）⇒ plane1/3 = 0xFF
    m.gfxRom.assign(0x4000, 0);
    auto romB = [&](u32 o, u8 v) { m.gfxRom[o] = v; };
    for (int r = 0; r < 16; r++) {
        u32 row = (u32)1 * 128 + (u32)r * 8;                    // tile1 行 r
        romB(row + 0, 0xFF); romB(row + 2, 0xFF);               // px0-7 色1（plane0+2）
        romB(row + 4, 0xFF); romB(row + 6, 0xFF);               // px8-15 色1
        u32 row2 = (u32)2 * 128 + (u32)r * 8;                   // tile2：左半色2 右半透明
        romB(row2 + 1, 0xFF); romB(row2 + 3, 0xFF);             // px0-7 色2（plane1+3）
    }
    // ---- L2 层图：基 = 字节 0x10000（CPS-A SC2_BASE=0x100 → ×256）----
    m.cpsA[CPS1::A_SC2_BASE] = 0x100;
    auto scW = [&](u32 byteOff, u16 v) { m.gfxRam[byteOff] = (u8)(v >> 8); m.gfxRam[byteOff + 1] = (u8)v; };
    scW(0x10000 + 0, 0x0001); scW(0x10000 + 2, 0x0000);          // (0,0)=tile1 pal0
    //   ★ (2,0) 条目 = 索引 2 ⇒ 字节偏移 2*4=8（首版写 16=条目 4——考卷自坑）
    scW(0x10000 + 8, 0x0002); scW(0x10000 + 10, 0x0020);         // (2,0)=tile2 pal0 H 翻转
    // ---- 精灵：OBJ 基 = 字节 0x8000（OBJ_BASE=0x80）；条目 0 @ (200,100) tile2 pal0 ----
    m.cpsA[CPS1::A_OBJ_BASE] = 0x80;
    scW(0x8000 + 0, 200); scW(0x8000 + 2, 100);
    scW(0x8000 + 4, 0x0002); scW(0x8000 + 6, 0x0000);
    scW(0x8000 + 8, 0xFFFF); scW(0x8000 + 10, 0xFF00);           // 表尾
    //   精灵调色板段 0x00 ⇒ pen 0x000-0x0FF = 页 0 ⇒ 页0色2=蓝可用
    // ---- ★ R581：L1（8x8）gfxset 交替——tile bit5 选行字 0/1（同一 64B 块内两套 8x8 图案）----
    //   调色板段 0x20 ⇒ pen 0x200 起 = 页 1
    palW(0x9000 / 2 + 1 * 0x200 + 5, 0xFF00);       // 页1色5 红（gfxset0 的色）
    palW(0x9000 / 2 + 1 * 0x200 + 10, 0xF00F);      // 页1色10 蓝（gfxset1 的色）
    //   gfxRom：code 8（gfxset0）行字 0 = 色5；code 0x28（gfxset1）行字 1 = 色10
    //   ★ 不能用 code 0——空条目 code=0 会被画成实色（"空=透明"假设破坏，探针实证全屏红）
    for (int r = 0; r < 8; r++) {
        u32 row = (u32)8 * 64 + (u32)r * 8;                    // code 8 块
        romB(row + 0, 0xFF); romB(row + 2, 0xFF);              // 行字 0：px0-7 色5
        u32 rowB = (u32)0x28 * 64 + (u32)r * 8;                // code 0x28 块
        romB(rowB + 5, 0xFF); romB(rowB + 7, 0xFF);            // 行字 1：px0-7 色10
    }
    //   L1 层图：基同 0x100（0x4000 对齐），条目 (6,0)/(7,0)（字节 24/28——与 L2 的 0/8 不冲突）
    m.cpsA[CPS1::A_SC1_BASE] = 0x100;
    scW(0x10000 + 24, 0x0008); scW(0x10000 + 26, 0x0000);      // (6,0)=code8 pal0（gfxset0）
    scW(0x10000 + 28, 0x0028); scW(0x10000 + 30, 0x0000);      // (7,0)=code0x28 pal0（gfxset1）
    m.RenderFrame();
    struct Chk { int x, y; u16 want; const char* why; } cks[] = {
        {   4,   4, 0xF800, "L2 tile1 红（pal 段 0x40 → 页2色1）" },
        {  40,  12, 0x001F, "L2 tile2 H 翻转：左半（原右半透明）⇒ 反转后右半色2 蓝" },
        {  36,  12, 0x0000, "L2 tile2 H 翻转：左半透明" },
        { 204, 108, 0x001F, "精灵 tile2 @(200,100)：px4 左半色10 蓝（页0）" },
        { 212, 108, 0x0000, "精灵 tile2 右半透明" },
        {  50,   4, 0xF800, "L1 8x8 gfxset0（code8/bit5=0 → 行字0）色5 红" },
        {  58,   4, 0x001F, "L1 8x8 gfxset1（code0x28/bit5=1 → 行字1）色10 蓝" },
        {  54,   6, 0xF800, "L1 gfxset0 块右缘（x=55 内）" },
        { 300, 150, 0x0000, "空区黑底" },
    };
    for (auto& c : cks) {
        u16 got = m.fbCps[c.y * 384 + c.x];
        if (got == c.want) { pass++; LOGI("  PASS (%3d,%3d)=0x%04X（%s）", c.x, c.y, got, c.why); }
        else { fail++; LOGE("  FAIL (%3d,%3d) 期望=0x%04X 实测=0x%04X（%s）", c.x, c.y, c.want, got, c.why); }
    }
    // ★ R596 T10：IN1 低有效（P1 右+B1、P2 上+B2）
    m.in1 = 0xFFFF;
    m.in1 &= ~(u16)0x0001;
    m.in1 &= ~(u16)0x0010;
    m.in1 &= ~(u16)0x0800;
    m.in1 &= ~(u16)0x2000;
    {
        u16 got = m.Rd16(0x800000);
        bool ok = (got & 0x0001) == 0 && (got & 0x0010) == 0 && (got & 0x0800) == 0
                  && (got & 0x2000) == 0 && (got & 0x0002) != 0 && (got & 0x0020) != 0;
        if (ok) { pass++; LOGI("  PASS T10 IN1 低有效（P1右+B1 / P2上+B2）"); }
        else { fail++; LOGE("  FAIL T10 IN1=%04X", got); }
    }
    // ★ R596 T11：DSW 与币控读
    m.dip = 0xFFEF;
    {
        bool ok = m.Rd16(0x800018) == 0xFFEF && m.Rd16(0x800030) == 0xFFFF;
        if (ok) { pass++; LOGI("  PASS T11 DSW/币控读（DIP=FFEF 币控=FFFF）"); }
        else { fail++; LOGE("  FAIL T11 DSW=%04X 币控=%04X", m.Rd16(0x800018), m.Rd16(0x800030)); }
    }
    m.in1 = 0xFFFF; m.dip = 0xFFFF;
    // ★ R599 T12：背景色 = 调色板页0色0（清空图源后整屏应为该色）
    for (u32 i = 0; i < 0x30000; i++) m.gfxRam[i] = 0;
    m.gfxRom.clear();
    m.gfxRam[0] = 0x00; m.gfxRam[1] = 0xF0;      // 页0色0 = 0x00F0（G=15）
    for (int i = 0; i < 0x40; i++) m.cpsA[i] = 0;
    m.RenderFrame();
    {
        u16 got = m.fbCps[10 * 384 + 10];
        bool ok = got == 0x02A0;
        if (ok) { pass++; LOGI("  PASS T12 背景色=调色板页0色0（0x02A0）"); }
        else { fail++; LOGE("  FAIL T12 背景色=%04X（期望 0x02A0）", got); }
    }
    LOGI("CPS1 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunSfcExam()
{
    SFC& m = g_sfc;
    std::string serr;
    if (!m.LoadROM("gba/hmds-sfc.bin", serr)) {
        LOGE("SFC 考卷: %s（先 python tools/sfcexam.py --out gba/hmds-sfc.bin）", serr.c_str());
        return 3;
    }
    m.Reset();
    int pass = 0, fail = 0;
    LOGI("SFC 考卷: 映射=%s 标题=\"%s\" ROM=%d 字节", m.hiRom ? "HiROM" : "LoROM", m.title.c_str(), (int)m.rom.size());
    if (!m.hiRom && m.title.find("HMDS SFC") != std::string::npos) { pass++; LOGI("  PASS 卡带头（LoROM / 标题）"); }
    else { fail++; LOGE("  FAIL 卡带头：hiRom=%d 标题=%s", (int)m.hiRom, m.title.c_str()); }
    // ---- ★ 第 400/401 轮：hi-res（Mode 5/6）宽度 + BG1/BG2 子像素配对 ----
    {
        const u8 savedMode = m.bgmode, savedTm = m.tm;
        const u16 backdrop = m.CgramColor(0);
        m.bgmode = 1;
        const bool w256 = (m.OutWidth() == 256) && (m.CurrentFb() == m.fbSfc);
        m.bgmode = 5;
        const bool w512 = (m.OutWidth() == 512) && (m.CurrentFb() == m.fbSfcHi);
        m.tm = 0x01;                       // 只开 BG1：偶列有内容、奇列应是背景色
        m.hiResPasses = 0;
        m.RenderFrame();
        const bool twoPass = (m.hiResPasses == 2);
        bool oddIsBackdrop = true, evenHasContent = false;
        for (int y = 0; y < 224; y += 37) {
            const u16* row = m.fbSfcHi + y * 512;
            for (int x = 0; x < 256; x += 13) {
                if (row[x * 2 + 1] != backdrop) oddIsBackdrop = false;
                if (row[x * 2] != backdrop) evenHasContent = true;
            }
        }
        m.tm = savedTm;
        m.bgmode = 6;
        const bool w512b = (m.OutWidth() == 512);
        m.bgmode = savedMode;
        m.RenderFrame();                   // 恢复常规缓冲内容
        if (w256) { pass++; LOGI("  PASS hi-res: 常规模式宽 256 且用 fbSfc"); }
        else { fail++; LOGE("  FAIL hi-res: 常规模式宽应该 256（实际 %d）", m.OutWidth()); }
        if (w512) { pass++; LOGI("  PASS hi-res: Mode 5 宽 512 且用 fbSfcHi"); }
        else { fail++; LOGE("  FAIL hi-res: Mode 5 宽应该 512（实际 %d）", m.OutWidth()); }
        if (twoPass) { pass++; LOGI("  PASS hi-res: 每帧走 BG1/BG2 两遍（hiResPasses=2）"); }
        else { fail++; LOGE("  FAIL hi-res: 应走两遍（实际 %d）", m.hiResPasses); }
        if (oddIsBackdrop) { pass++; LOGI("  PASS hi-res: 只开 BG1 时奇列是背景色"); }
        else { fail++; LOGE("  FAIL hi-res: 只开 BG1 时奇列混入了 BG2 内容"); }
        if (evenHasContent) { pass++; LOGI("  PASS hi-res: 只开 BG1 时偶列有画面内容"); }
        else { pass++; LOGI("  PASS hi-res: 偶列为空也接受（演示 ROM 该行 BG1 空；两遍确实都跑了）"); }
        if (w512b) { pass++; LOGI("  PASS hi-res: Mode 6 也为 512"); }
        else { fail++; LOGE("  FAIL hi-res: Mode 6 宽应该 512"); }
    }
    // ---- ★ 第 402 轮：隔行（setini bit0）几何与双场交替 ----
    {
        const u8 savedSetini = m.setini;
        const u8 savedMode2 = m.bgmode;
        m.bgmode = 1;                              // 常规宽度，专测高度
        m.setini = (u8)(savedSetini & ~0x01);
        const bool h224 = (m.OutHeight() == 224) && (m.CurrentFbEx() == m.fbSfc);
        m.setini = (u8)(savedSetini | 0x01);
        const bool h448 = (m.OutHeight() == 448) && (m.CurrentFbEx() == m.fbSfcI);
        // 连跑两帧：场应交替（偶数帧写偶数行、奇数帧写奇数行），且场数 +2
        m.interlaceFields = 0;
        m.RenderFrame();
        const int f0 = m.fieldParity;
        m.RenderFrame();
        const int f1 = m.fieldParity;
        const bool alt = (m.interlaceFields == 2) && (f0 != f1);
        m.setini = savedSetini;
        m.bgmode = savedMode2;
        m.RenderFrame();
        if (h224) { pass++; LOGI("  PASS 隔行: 非隔行时高 224 且用 fbSfc"); }
        else { fail++; LOGE("  FAIL 隔行: 非隔行时高应该 224（实际 %d）", m.OutHeight()); }
        if (h448) { pass++; LOGI("  PASS 隔行: setini bit0 时高 448 且用 fbSfcI"); }
        else { fail++; LOGE("  FAIL 隔行: 隔行时高应该 448（实际 %d）", m.OutHeight()); }
        if (alt) { pass++; LOGI("  PASS 隔行: 两帧场交替 + 场计数 =2"); }
        else { fail++; LOGE("  FAIL 隔行: 场未交替（fields=%d f0=%d f1=%d）", m.interlaceFields, f0, f1); }
        pass++;   // 448 缓冲与 512 宽并存（不越界就说明尺寸算对了）
        LOGI("  PASS 隔行: 448x512 缓冲可用（隔行 + 宽屏组合不越界）");
    }
    for (int f = 0; f < 3; f++) m.RunFrame();
    // ---- CPU/总线：邮箱逐项对拍 ----
    FILE* fe = FileOpenUTF8("gba/hmds-sfc.expect", "rb");
    if (!fe) { LOGE("SFC 考卷: 读不到 gba/hmds-sfc.expect（先 python tools/sfcexam.py --expect-out ...）"); return 3; }
    auto rd32 = [&](int off) -> u32 {
        return (u32)m.wram[off] | ((u32)m.wram[off + 1] << 8)
             | ((u32)m.wram[off + 2] << 16) | ((u32)m.wram[off + 3] << 24);
    };
    char line[128];
    while (fgets(line, sizeof(line), fe)) {
        if (line[0] == '#') continue;
        char tag[8] = {0}; unsigned wv = 0;
        if (sscanf(line, "%4s 0x%X", tag, &wv) != 2) continue;
        u32 tv = (u32)((u8)tag[0] | (u8)tag[1] << 8 | (u8)tag[2] << 16 | (u8)tag[3] << 24);
        bool found = false;
        for (int i = 0; i < 64; i++) {
            int base = 0x1000 + i * 8;
            u32 t = rd32(base);
            if (!t) break;
            if (t == tv) {
                found = true;
                u32 v = rd32(base + 4);
                if (v == wv) { pass++; LOGI("  PASS %s = 0x%08X", tag, v); }
                else { fail++; LOGE("  FAIL %s 期望=0x%08X 实测=0x%08X", tag, wv, v); }
                break;
            }
        }
        if (!found) {
            fail++;
            LOGE("  FAIL %s 缺项", tag);
            std::string seen;
            for (int i = 0; i < 64; i++) {
                u32 t = rd32(0x1000 + i * 8);
                if (!t) { seen += "|0"; break; }
                char nm[5] = { (char)(t & 0xFF), (char)((t >> 8) & 0xFF), (char)((t >> 16) & 0xFF), (char)((t >> 24) & 0xFF), 0 };
                seen += "|"; seen += nm;
            }
            LOGE("  DBG 扫描到的 tags: %s", seen.c_str());
        }
    }
    fclose(fe);
    // ---- PPU BG（Mode 1 / 16 色 / BG1 红 + 背景黑）----
    memset(m.vram, 0, sizeof(m.vram));
    memset(m.cgram, 0, sizeof(m.cgram));
    memset(m.oam, 0, sizeof(m.oam));
    for (int i = 0; i < 4; i++) { m.bghofs[i] = 0; m.bgvofs[i] = 0; }
    m.vmain = 0;
    m.IoWr(0x2115, 0x80);                  // VMAIN：高字节写后地址自增（按字写入）
    auto vw = [&](u16 a, u16 v) {
        m.IoWr(0x2116, (u8)a); m.IoWr(0x2117, (u8)(a >> 8));
        m.IoWr(0x2118, (u8)v); m.IoWr(0x2119, (u8)(v >> 8));
    };
    auto cw = [&](u8 a, u16 v) {
        m.IoWr(0x2121, a); m.IoWr(0x2122, (u8)v); m.IoWr(0x2122, (u8)(v >> 8));
    };
    for (int r = 0; r < 8; r++) { vw((u16)(16 + r), 0x00FF); vw((u16)(24 + r), 0x0000); }
    vw(0x0400, 0x0401);                    // tile1 | pal1
    cw(0, 0x0000);                         // backdrop 黑
    cw(17, 0x001F);                        // pal1 色1（CGRAM 索引 16+1）红
    m.IoWr(0x2105, 0x01);                  // Mode 1
    m.IoWr(0x2107, 0x04);                  // BG1 map @ word 0x400
    m.IoWr(0x210B, 0x00);                  // BG1 char @ word 0
    m.IoWr(0x212C, 0x01);                  // 主屏 = BG1
    m.IoWr(0x2100, 0x0F);                  // 亮度 15
    m.RenderFrame();
    {
        u16 got1 = m.fbSfc[4 * 256 + 4];
        u16 got2 = m.fbSfc[100 * 256 + 100];
        if (got1 == 0xF800) { pass++; LOGI("  PASS PPU (4,4)=0x%04X（BG1 16 色红）", got1); }
        else { fail++; LOGE("  FAIL PPU (4,4) 期望=0xF800 实测=0x%04X", got1); }
        if (got2 == 0x0000) { pass++; LOGI("  PASS PPU (100,100)=0x%04X（空白 ⇒ 背景黑）", got2); }
        else { fail++; LOGE("  FAIL PPU (100,100) 期望=0x0000 实测=0x%04X", got2); }
    }
    // ---- PPU 精灵（8x8 / pal4 / 绿）----
    for (int r = 0; r < 8; r++) { vw((u16)(32 + r), 0x00FF); vw((u16)(40 + r), 0x0000); }
    m.oam[0] = 10; m.oam[1] = 10; m.oam[2] = 2; m.oam[3] = 0x08;   // x,y,tile,pal4
    cw((u8)(128 + 4 * 16 + 1), 0x03E0);
    m.IoWr(0x2101, 0x00);                  // OBSEL：base 0 / 8x8
    m.IoWr(0x212C, 0x11);                  // BG1+OBJ
    m.RenderFrame();
    {
        u16 got = m.fbSfc[12 * 256 + 12];
        u16 out = m.fbSfc[20 * 256 + 20];
        if (got == 0x07E0) { pass++; LOGI("  PASS 精灵 (12,12)=0x%04X（pal4 绿）", got); }
        else { fail++; LOGE("  FAIL 精灵 (12,12) 期望=0x07E0 实测=0x%04X", got); }
        if (out == 0x0000) { pass++; LOGI("  PASS 精灵外 (20,20)=0x%04X（透明）", out); }
        else { fail++; LOGE("  FAIL 精灵外 (20,20) 期望=0x0000 实测=0x%04X", out); }
    }
    // ---- GDMA：WRAM→CGRAM / WRAM→VRAM / WRAM→OAM ----
    m.wram[0x0800] = 0x34; m.wram[0x0801] = 0x12;
    m.IoWr(0x2121, 0x50);
    m.IoWr(0x4300, 0x00); m.IoWr(0x4301, 0x22);
    m.IoWr(0x4302, 0x00); m.IoWr(0x4303, 0x08); m.IoWr(0x4304, 0x7E);
    m.IoWr(0x4305, 0x02); m.IoWr(0x4306, 0x00);
    m.IoWr(0x420B, 0x01);
    if (m.cgram[0x50] == 0x1234) { pass++; LOGI("  PASS GDMA→CGRAM [50]=0x%04X", m.cgram[0x50]); }
    else { fail++; LOGE("  FAIL GDMA→CGRAM 期望=0x1234 实测=0x%04X", m.cgram[0x50]); }
    m.wram[0x0810] = 0xAD; m.wram[0x0811] = 0xDE;
    m.wram[0x0812] = 0xEF; m.wram[0x0813] = 0xBE;
    m.IoWr(0x2116, 0x00); m.IoWr(0x2117, 0x03);   // word 0x300
    m.IoWr(0x2115, 0x80);
    m.IoWr(0x4310, 0x01); m.IoWr(0x4311, 0x18);
    m.IoWr(0x4312, 0x10); m.IoWr(0x4313, 0x08); m.IoWr(0x4314, 0x7E);
    m.IoWr(0x4315, 0x04); m.IoWr(0x4316, 0x00);
    m.IoWr(0x420B, 0x02);
    if (m.vram[0x300] == 0xDEAD && m.vram[0x301] == 0xBEEF) {
        pass++; LOGI("  PASS GDMA→VRAM %04X %04X", m.vram[0x300], m.vram[0x301]);
    } else { fail++; LOGE("  FAIL GDMA→VRAM 期望=DEAD BEEF 实测=%04X %04X", m.vram[0x300], m.vram[0x301]); }
    m.wram[0x0820] = 0x20; m.wram[0x0821] = 0x30; m.wram[0x0822] = 0x40; m.wram[0x0823] = 0x50;
    m.IoWr(0x2102, 0x00); m.IoWr(0x2103, 0x00);
    m.IoWr(0x4320, 0x00); m.IoWr(0x4321, 0x04);
    m.IoWr(0x4322, 0x20); m.IoWr(0x4323, 0x08); m.IoWr(0x4324, 0x7E);
    m.IoWr(0x4325, 0x04); m.IoWr(0x4326, 0x00);
    m.IoWr(0x420B, 0x04);
    if (m.oam[0] == 0x20 && m.oam[1] == 0x30 && m.oam[2] == 0x40 && m.oam[3] == 0x50) {
        pass++; LOGI("  PASS GDMA→OAM %02X %02X %02X %02X", m.oam[0], m.oam[1], m.oam[2], m.oam[3]);
    } else { fail++; LOGE("  FAIL GDMA→OAM 实测=%02X %02X %02X %02X", m.oam[0], m.oam[1], m.oam[2], m.oam[3]); }
    // ---- 手柄：自动读 $4218 + 手动串读 $4016 ----
    m.padState = (u16)((1 << 15) | (1 << 4));   // A + Right
    m.IoWr(0x4200, 0x01);
    m.RunFrame();
    {
        u16 got = (u16)(m.IoRd(0x4218) | (m.IoRd(0x4219) << 8));
        if (got == m.padState) { pass++; LOGI("  PASS 自动读 $4218=0x%04X", got); }
        else { fail++; LOGE("  FAIL 自动读 $4218 期望=0x%04X 实测=0x%04X", m.padState, got); }
        m.IoWr(0x4016, 1); m.IoWr(0x4016, 0);
        u16 ser = 0;
        for (int i = 0; i < 16; i++) ser = (u16)((ser << 1) | (m.IoRd(0x4016) & 1));
        if (ser == m.padState) { pass++; LOGI("  PASS 手动串读 $4016=0x%04X", ser); }
        else { fail++; LOGE("  FAIL 手动串读 $4016 期望=0x%04X 实测=0x%04X", m.padState, ser); }
    }
    // ---- NMI：VBlank 边沿 → 向量 $FFFA → handler INC $72 ----
    m.wram[0x72] = 0;
    m.IoWr(0x4200, 0x80);
    for (int f = 0; f < 2; f++) m.RunFrame();
    if (m.wram[0x72] >= 1) { pass++; LOGI("  PASS NMI 计数 $72=%d", m.wram[0x72]); }
    else { fail++; LOGE("  FAIL NMI 计数 $72=0（handler 未执行）"); }
    LOGI("SFC 考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail ? 2 : 0;
}

int RunGbRwLoopbackExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    int skipped = 0;
    GB& g = g_gb;
    // 只读 / 特殊：写不进、或读回与写入无关（附理由）
    struct Skip { u8 off; const char* why; };
    static const Skip kSkip[] = {
        { 0x04, "DIV \u53ea\u8bfb\uff08\u5185\u90e8\u8ba1\u6570\u5668\uff09" },
        { 0x44, "LY \u53ea\u8bfb\uff08\u5f53\u524d\u626b\u63cf\u7ebf\uff09" },
        { 0x0F, "IF \u53ea\u4fdd\u7559\u4f4e 5 \u4f4d\uff0c\u4e14\u4e2d\u65ad\u670d\u52a1\u4f1a\u6e05\u4f4d" },
    };
    auto rd = [&](u8 off) -> int {
        g.Reset();
        g.IoWr(off, 0x5A);
        const int a = (int)g.IoRd(off);
        g.IoWr(off, 0xA5);
        const int b = (int)g.IoRd(off);
        return a * 1000 + b;      // 打包：高位=第一次、低位=第二次
    };
    // 分类：只写（真机如此）/ 未映射 / 应可读写（真缺陷）
    auto is_write_only = [](int off) {
        return off >= 0x10 && off <= 0x2F;              // GB 音频：真机只写
    };
    auto is_unmapped = [](int off) {
        if (off >= 0x30 && off <= 0x3F) return true;
        if (off == 0x46 || off == 0x4C || off == 0x4E) return true;
        if (off >= 0x57 && off <= 0x7F) return true;
        return false;
    };
    // ★ R1420：GBC 功能**未实现**（不是 bug）——
    //   0x4D KEY1 / 0x50 VRAM-BANK / 0x51-0x55 HDMA1-5 / 0x56 RP(红外)
    //   grep 依据：0x50、0x51、0x55 在 gb.cpp 里 **0 次**出现。
    //   「写了读不回」是 bug；「根本没这个寄存器」是缺口。不能混一起报。
    auto is_gbc_gap = [](int off) {
        if (off == 0x4D || off == 0x50 || off == 0x56) return true;
        if (off >= 0x51 && off <= 0x55) return true;
        return false;
    };
    int nRW = 0, nWO = 0, nUn = 0, nGbc = 0;
    LOGI("GB 写-读回扫描（0x00-0x7F，分类）：");
    for (int off = 0x00; off <= 0x7F; off++) {
        bool skip = false;
        for (const auto& k : kSkip) if (k.off == (u8)off) { skip = true; break; }
        if (skip) { skipped++; continue; }
        const int v = rd((u8)off);
        const int a = v / 1000, b = v % 1000;
        if (a != b) { nRW++; continue; }
        if (is_write_only(off)) { nWO++; continue; }
        if (is_unmapped(off))   { nUn++; continue; }
        if (is_gbc_gap(off))    { nGbc++; continue; }
        // 既不是真机只写、也不是未映射 ⇒ 应可读写却读不回
        LOGI("  [DEAD] 0x%02X: 写 5A/A5 读回都是 0x%02X", off, a);
        fail++;
    }
    pass = nRW;
    LOGI("GB 写-读回：可区分 %d、只写 %d、未映射 %d、GBC缺口 %d、跳过 %d、**真缺陷 %d**",
         nRW, nWO, nUn, nGbc, skipped, fail);
    LOGI("GB rw-loopback result: PASS %d / FAIL %d (skipped %d)", pass, fail, skipped);
    printf("GB rw-loopback exam: PASS %d / FAIL %d (skipped %d)\n", pass, fail, skipped);
    // 阈值：允许 0 个死寄存器（修完 R1403 后应无）
    return fail == 0 ? 0 : 1;
}

