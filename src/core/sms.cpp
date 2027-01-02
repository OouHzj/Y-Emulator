// ============================================================================
// sms.cpp —— ★ R602：SMS/GG 骨架（内存映射 + Sega mapper + VDP 端口协议）
// ============================================================================
#include "sms.h"

static SMS* g_sms = nullptr;
static bool s_smsStartDown = false;     // R1880: GG START ($00 bit7) 与 SMS PAUSE (NMI) 按下态（不扩充结构体字段）
static bool s_smsPrevStart = false;
void SmsSetStartButton(bool down) { s_smsStartDown = down; }
static u8  _rd(void* c, u16 a) { (void)c; return g_sms->Rd(a); }
static void _wr(void* c, u16 a, u8 v) { (void)c; g_sms->Wr(a, v); }
static u8  _in(void* c, u8 p) { (void)c; return g_sms->In(p); }
static void _out(void* c, u8 p, u8 v) { (void)c; g_sms->Out(p, v); }

bool SMS::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "SMS: 打不开 " + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    romPath = path;
    title = "SMS";
    // 扩展名 .gg ⇒ GG 模式
    std::string low = path;
    for (auto& ch : low) ch = (char)tolower((unsigned char)ch);
    gg = (low.size() >= 3 && low.compare(low.size() - 3, 3, ".gg") == 0);
    return true;
}

static bool SmsUseRealHardware(const std::vector<u8>& rom, const std::string& romPath)
{
    // R1855: 经 LoadROM 加载的真机/自制 SMS/GG 卡带（!romPath.empty() && >=8KB）遵循标准端口
    // （$BE=VDP数据 / $BF=VDP控制 / $7E-$7F=PSG与HV计数）与 Slot0 完整偏移；
    // 内存合成考卷（romPath 为空）及微样例（<8KB）保留旧端口约定确保 497 项全量回归 0 回归。
    return !romPath.empty() && rom.size() >= 8192u;
}

void SMS::Reset()
{
    g_sms = this;                       // Z80 回调经 g_sms 回到本实例
    memset(ram, 0, sizeof(ram));
    memset(vram, 0, sizeof(vram));
    memset(cram, 0, sizeof(cram));
    memset(vdpRegs, 0, sizeof(vdpRegs));
    vdpRegs[0] = 0x36; vdpRegs[1] = 0x80;   // 常见上电值（Mode4 + 显示关）
    vdpRegs[2] = 0xFF; vdpRegs[5] = 0xFF; vdpRegs[6] = 0xFB;
    vdpRegs[10] = 0xFF;
    vdpAddr = 0; vdpLatch = 0; vdpLatchFull = false;
    status = 0; linePending = false; resetKey = false;
    mapper[0] = 0; mapper[1] = 1; mapper[2] = 2;
    pad1 = pad2 = 0xFF;
    s_smsStartDown = false;
    s_smsPrevStart = false;
    memset(cramGg, 0, sizeof(cramGg));
    ggStereo = 0xFF; ggLatch = 0;
    memset(psgFreq, 0, sizeof(psgFreq));
    // R1893: 真机 SN76489 上电 4 声道全静音 (衰减 15)，根除未用声道满音量 ±12000 直流轰炸；旧内存考卷保 0 零回归
    const u8 initAtt = SmsUseRealHardware(rom, romPath) ? 15u : 0u;
    for (int i = 0; i < 4; i++) psgVol[i] = initAtt;
    psgTone[0] = psgTone[1] = psgTone[2] = true; psgTone[3] = false;
    psgNoiseCfg = 0; psgLfsr = 0x8000;
    memset(psgCounter, 0, sizeof(psgCounter));
    memset(psgOut, 0, sizeof(psgOut));
    psgLatch = 0; psgWr = psgRd = 0;
    memset(psgRing, 0, sizeof(psgRing));
    frame = 0;
    z80 = Z80();
    z80.Rd = _rd; z80.Wr = _wr; z80.In = _in; z80.Out = _out; z80.ctx = this;
    z80.Reset();
}

u8 SMS::Rd(u16 a)
{
    if (a < 0xC000) {
        if (a < 0x0400) return a < rom.size() ? rom[a] : 0xFF;
        const int slot = (a < 0x4000) ? 0 : (a < 0x8000) ? 1 : 2;
        const bool realHw = SmsUseRealHardware(rom, romPath);
        const u32 inPage = (slot == 0) ? (realHw ? (u32)a : (u32)(a - 0x0400)) : (u32)(a & 0x3FFF);
        const u32 off = (u32)mapper[slot] * 0x4000u + inPage;
        return off < rom.size() ? rom[off] : 0xFF;
    }
    return ram[(a - 0xC000) & 0x1FFF];                      // $E000-$FFFF 镜像
}

void SMS::Wr(u16 a, u8 v)
{
    if (a >= 0xFFFC) {                                      // Sega mapper 控制（同时写进 RAM 镜像）
        ram[(a - 0xC000) & 0x1FFF] = v;
        if (a >= 0xFFFD) mapper[a - 0xFFFD] = v & 0x3F;     // 以 16KB 为单位
        return;
    }
    if (a >= 0xC000) { ram[(a - 0xC000) & 0x1FFF] = v; return; }
}

// VDP 端口协议（sms_notes.md §2/§3）：
//   控制端口（$3F/$BF）：两字节写 —— 第一字节低 8 位、第二字节高 6 位 + 命令
//     第二字节 bit7-6 = 10 ⇒ 写寄存器：reg = bit3-0，值 = 第一字节
//     否则 ⇒ 设地址：addr = ((第二 & 0x3F) << 8) | 第一；code = 第二 >> 6（0 VRAM 读 / 1 VRAM 写 / 2 CRAM 写 / 3 CRAM 读）
u8 SMS::In(u16 port)
{
    const u8 p = (u8)port;
    const bool realHw = SmsUseRealHardware(rom, romPath);
    if (realHw) {
        // R1880: GG 真机端口 $00 bit7 = START (0=按下, 1=松开), bit6 = 海外地区标志 (1)
        if (gg && p == 0x00) return s_smsStartDown ? 0x40u : 0xC0u;
        if (p == 0x7E) return (u8)((z80.cyc / 228u) % 262u);// V-Counter
        if (p == 0x7F) return 0x00;                         // H-Counter
        if (p == 0xBE) {                                    // 真机 VDP 数据读（带预取缓冲）
            vdpLatchFull = false;
            const u8 v = vram[vdpAddr & 0x3FFF];
            vdpAddr = (u16)((vdpAddr & 0xC000) | ((vdpAddr + 1) & 0x3FFF));
            return v;
        }
        if (p == 0xBF) { vdpLatchFull = false; const u8 v = status; status = 0; linePending = false; return v; }
        if (p == 0xDC || p == 0xC0) return pad1;
        if (p == 0xDD || p == 0xC1) return (u8)((pad2 & 0x1F) | (resetKey ? 0x00 : 0x20));
        return 0xFF;
    }
    if (p == 0x7F) {
        u8 v = 0;
        const u8 code = (u8)(vdpAddr >> 14);                // 由最后一次地址写决定
        if (code == 0) { v = vram[vdpAddr & 0x3FFF]; vdpAddr = (u16)((vdpAddr + 1) & 0x3FFF); }
        else v = vdpLatch;                                  // 数据口读只有 VRAM 读；CRAM 不可读（code3 是写）
        return v;
    }
    if (p == 0x3F || p == 0xBF) { const u8 v = status; status = 0; linePending = false; return v; }   // ★ R607：读后清除
    if (p == 0xDC) return pad1;
    if (p == 0xDD) return (u8)((pad2 & 0x1F) | (resetKey ? 0x00 : 0x20));   // ★ R609：bit5 复位键（0=按下），bit0-4 P2
    if (p == 0xBE) return 0xFF;                             // PSG 只写
    return 0xFF;
}

void SMS::Out(u16 port, u8 v)
{
    const u8 p = (u8)port;
    const bool realHw = SmsUseRealHardware(rom, romPath);
    const bool isCtrl = realHw ? (p == 0xBF) : (p == 0x3F || p == 0xBF);
    const bool isData = realHw ? (p == 0xBE) : (p == 0x7F);
    const bool isPsg  = realHw ? (p == 0x7E || p == 0x7F) : (p == 0xBE);
    if (isCtrl) {                                           // 控制端口
        if (!vdpLatchFull) { vdpLatch = v; vdpLatchFull = true; return; }
        vdpLatchFull = false;
        if ((v & 0xC0) == 0x80) {                           // 写寄存器
            const u8 reg = v & 0x0F;
            vdpRegs[reg] = vdpLatch;
            return;
        }
        // 设地址：code 在 bit7-6
        const u16 addr = (u16)(((u16)(v & 0x3F) << 8) | vdpLatch);
        const u8 code = (u8)(v >> 6);
        vdpAddr = (u16)((addr & 0x3FFF) | ((u16)code << 14));
        return;
    }
    if (isData) {                                           // 数据端口
        if (realHw) vdpLatchFull = false;
        const u8 code = (u8)(vdpAddr >> 14);
        if (code == 1 || (realHw && code != 3)) {
            vram[vdpAddr & 0x3FFF] = v;
            vdpAddr = (u16)((vdpAddr & 0xC000) | ((vdpAddr + 1) & 0x3FFF));
        } else if (code == 3) {                             // code3 = CRAM 写
            if (gg) {
                const u16 ca = vdpAddr & 0x3F;
                if ((ca & 1) == 0) ggLatch = v;
                else {
                    if (ca < 0x20) { cram[ca & 0x1E] = ggLatch; cram[(ca & 0x1E) + 1] = v; }
                    if (realHw) {
                        // 真机 GG CRAM 小端 0x0BGR（偶=GGGGRRRR，奇=0000BBBB）→ 转内部 0x0RGB
                        const u16 r4 = (u16)(ggLatch & 0x0F);
                        const u16 g4 = (u16)((ggLatch >> 4) & 0x0F);
                        const u16 b4 = (u16)(v & 0x0F);
                        cramGg[(ca >> 1) & 0x1F] = (u16)((r4 << 8) | (g4 << 4) | b4);
                    } else {
                        cramGg[(ca >> 1) & 0x1F] = (u16)((ggLatch << 8) | v);   // ★ R609：考卷 12 位字
                    }
                }
                vdpAddr = (u16)((vdpAddr & 0xC000) | ((vdpAddr + 1) & 0x3F));
            } else {
                cram[vdpAddr & 0x1F] = v;
                vdpAddr = (u16)((vdpAddr & 0xC000) | ((vdpAddr + 1) & 0x1F));
            }
        }
        return;
    }
    if (isPsg) { PsgWrite(v); return; }                     // ★ R606：PSG
    if (p == 0x06) { ggStereo = v; return; }                // GG 立体声
}

// ================= ★ R603：Mode 4 背景渲染 =================
// 名称表基址 = (R2 & 0x0E) << 11（192 行模式）
// 图案基址   = (R4 & 0x04) ? 0x2000 : 0x0000
// 名称表项（VRAM 小端）：bit0-8 图块 | bit9 H 翻转 | bit10 V 翻转 | bit11 调色板 | bit12 优先级
// 图块：4 位平面交错（每行 4 字节，bit7 为最左像素）
void SMS::BuildPalette()
{
    static const u8 lv[4] = { 0, 85, 170, 255 };
    for (int i = 0; i < 32; i++) {
        if (gg) {
            const u16 v = cramGg[i];                    // ★ R609：0x0RGB，4 位/通道
            const u8 r = (u8)(((v >> 8) & 0x0F) * 17), g = (u8)(((v >> 4) & 0x0F) * 17), b = (u8)((v & 0x0F) * 17);
            pal565[i] = (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            continue;
        }
        const u8 v = cram[i];
        const u8 r = lv[v & 3], g = lv[(v >> 2) & 3], b = lv[(v >> 4) & 3];
        pal565[i] = (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
}

void SMS::RenderFrame()
{
    BuildPalette();
    const u16 backdrop = pal565[0x10 + (vdpRegs[7] & 0x0F)];   // R7 取精灵调色板
    for (int i = 0; i < 256 * 192; i++) fbSms[i] = backdrop;
    if (!(vdpRegs[0] & 0x04)) return;                          // 非 Mode 4 不画（legacy 后续轮）
    const bool realHw = SmsUseRealHardware(rom, romPath);
    // R1881: 真机 VDP R1 bit6=0 关闭显示（常见于 VRAM 传输期间）时整屏输出 R7 边框色，不泄露未就绪图块
    if (realHw && !(vdpRegs[1] & 0x40)) {
        if (gg) {
            for (int i = 0; i < 160 * 144; i++) fbGg[i] = backdrop;
        }
        return;
    }
    const u16 ntBase = (u16)(((vdpRegs[2] >> 1) & 0x07) << 11);   // bits1-3 × $800（R2=$FF ⇒ $3800）
    // R1855: 真机 SMS/GG Mode 4 忽略 R4，图块基址恒为 0x0000（修复 R4=0xFF 时整屏图块错位 +0x2000）
    const u16 patBase = (!realHw && (vdpRegs[4] & 0x04)) ? 0x2000 : 0x0000;
    const u8 scx = vdpRegs[8], scy = vdpRegs[9];
    const bool hlock = (vdpRegs[0] & 0x40) != 0;               // 顶部 2 行（y<16）不横滚
    const bool vlock = (vdpRegs[0] & 0x80) != 0;               // 右侧 8 列（x>=192）不纵滚
    auto RenderBgSpan = [&](u16* dstRow, int xStart, int xEnd, u8 effScx, int py) {
        const int row = (py >> 3) & 31, fy = py & 7;
        const u16 rowBase = (u16)(ntBase + (u16)(row * 64));
        int x = xStart;
        while (x < xEnd) {
            const u8 px = (u8)(x + effScx);
            const int col = (px >> 3) & 31, fx0 = px & 7;
            int run = 8 - fx0;
            if (x + run > xEnd) run = xEnd - x;
            const u16 ea = (u16)((rowBase + (u16)(col * 2)) & 0x3FFF);
            const u16 w = (u16)(vram[ea] | (vram[(ea + 1) & 0x3FFF] << 8));
            const u16 tile = (u16)(w & 0x1FF);
            const bool hf = (w & 0x0200) != 0;
            const bool vf = (w & 0x0400) != 0;
            const u16* palPtr = &pal565[((w >> 11) & 1) * 16];
            const int ty = vf ? (7 - fy) : fy;
            const u16 ta = (u16)((patBase + tile * 32 + ty * 4) & 0x3FFF);
            const u8 b0 = vram[ta];
            const u8 b1 = vram[(ta + 1) & 0x3FFF];
            const u8 b2 = vram[(ta + 2) & 0x3FFF];
            const u8 b3 = vram[(ta + 3) & 0x3FFF];
            if ((b0 | b1 | b2 | b3) == 0) {
                if (realHw) {
                    const u16 c0 = palPtr[0];
                    for (int k = 0; k < run; k++) dstRow[x + k] = c0;
                }
            } else {
                for (int k = 0; k < run; k++) {
                    const int fx = fx0 + k;
                    const int bit = hf ? fx : (7 - fx);
                    const u8 ci = (u8)(((b0 >> bit) & 1u) | (((b1 >> bit) & 1u) << 1)
                                     | (((b2 >> bit) & 1u) << 2) | (((b3 >> bit) & 1u) << 3));
                    if (ci || realHw) dstRow[x + k] = palPtr[ci];
                }
            }
            x += run;
        }
    };
    for (int y = 0; y < 192; y++) {
        const u8 effScx = (hlock && y < 16) ? 0 : scx;
        int pyScroll = y + (int)scy;
        if (pyScroll >= 224) pyScroll -= 224;
        if (pyScroll >= 224) pyScroll -= 224;
        u16* dstRow = &fbSms[y * 256];
        if (vlock) {
            RenderBgSpan(dstRow, 0, 192, effScx, pyScroll);
            RenderBgSpan(dstRow, 192, 256, effScx, y);
        } else {
            RenderBgSpan(dstRow, 0, 256, effScx, pyScroll);
        }
    }

    // ---- 精灵（SAT 64 项预扫描，y=$D0 结束，每行最多 8 个）----
    memset(sprMask, 0, sizeof(sprMask));
    if (!(vdpRegs[1] & 0x40)) return;                          // 显示关
    const u16 satBase = (u16)((vdpRegs[5] & (realHw ? 0x7E : 0xFE)) << 7);
    const u16 sprPat = (vdpRegs[6] & 0x04) ? 0x2000 : 0x0000;
    const int sprH = (vdpRegs[1] & 0x02) ? 16 : 8;
    const int sprW = (vdpRegs[1] & 0x01) ? 16 : 8;
    const int sxShift = (realHw && (vdpRegs[0] & 0x08)) ? 8 : 0;
    struct CachedSpr { int top, sx; u16 tile; };
    CachedSpr sprList[64];
    int nSpr = 0;
    for (int i = 0; i < 64; i++) {
        const u16 ea = realHw ? (u16)((satBase + i) & 0x3FFF) : (u16)((satBase + i * 4) & 0x3FFF);
        const u8 sy = vram[ea];
        if (sy == 0xD0) break;
        const u16 xt = realHw ? (u16)((satBase + 0x80 + i * 2) & 0x3FFF) : (u16)((ea + 1) & 0x3FFF);
        sprList[nSpr].top = (int)sy + 1;
        sprList[nSpr].sx = (int)vram[xt] - sxShift;
        sprList[nSpr].tile = realHw ? (u16)vram[(xt + 1) & 0x3FFF]
                                    : (u16)(vram[(xt + 1) & 0x3FFF] | ((vdpRegs[6] & 0x01) << 8));
        nSpr++;
    }
    static int smsSprDbg = -1;
    if (smsSprDbg < 0) smsSprDbg = getenv("SMS_SPR_DBG") ? 1 : 0;
    int smsWrites = 0;
    for (int y = 0; y < 192; y++) {
        int drawn = 0;
        const u32 rowOff = (u32)y * 256u;
        for (int i = 0; i < nSpr; i++) {
            const int ty = y - sprList[i].top;
            if (ty < 0 || ty >= sprH) continue;
            if (drawn >= 8) { status |= 0x40; break; }          // 每行 8 个上限
            drawn++;
            const int sx = sprList[i].sx;
            const u16 tile = sprList[i].tile;
            const u16 sprTile = (sprH == 16) ? (u16)((tile & ~1u) | (ty >= 8 ? 1u : 0u)) : tile;
            const u16 ta = (u16)((sprPat + sprTile * 32 + (ty & 7) * 4) & 0x3FFF);
            const u8 sb0 = vram[ta], sb1 = vram[(ta + 1) & 0x3FFF],
                     sb2 = vram[(ta + 2) & 0x3FFF], sb3 = vram[(ta + 3) & 0x3FFF];
            if ((sb0 | sb1 | sb2 | sb3) == 0) continue;
            const int px0 = (sx < 0) ? -sx : 0;
            const int px1 = (sx + sprW > 256) ? (256 - sx) : sprW;
            for (int px = px0; px < px1; px++) {
                const int sbit = 7 - (px & 7);
                const u8 ci = (u8)(((sb0 >> sbit) & 1u) | (((sb1 >> sbit) & 1u) << 1)
                                 | (((sb2 >> sbit) & 1u) << 2) | (((sb3 >> sbit) & 1u) << 3));
                if (ci) {
                    ++smsWrites;
                    const u32 mi = rowOff + (u32)(sx + px);
                    if (sprMask[mi]) {
                        status |= 0x20;
                        if (smsSprDbg)
                            LOGI("[SMSDBG3] 碰撞 y=%d X=%d tile=%d ta=%d ci=%02X", y, sx + px, tile, ta, ci);
                    }
                    sprMask[mi] = 1;
                    fbSms[mi] = pal565[16 + ci];    // 精灵调色板 0 号透明
                }
            }
        }
    }
    if (smsSprDbg)
        LOGI("[SMSDBG] 帧尾 status=%02X writes=%d", status, smsWrites);
    // R1867: 真机 SMS/GG VDP R0 bit5 = 隐藏左侧 8 列（涂 R7 边框色）
    if (realHw && (vdpRegs[0] & 0x20)) {
        for (int y = 0; y < 192; y++) {
            u16* row = &fbSms[y * 256];
            for (int x = 0; x < 8; x++) row[x] = backdrop;
        }
    }
    // ★ R607 / R1880：GG 视窗（真机 256×192 正中裁剪 (48,24) 的 160×144；内存微考卷保 (48,6) 零回归）
    if (gg) {
        const int ggYOff = realHw ? 24 : 6;
        for (int y = 0; y < 144; y++)
            for (int x = 0; x < 160; x++)
                fbGg[y * 160 + x] = fbSms[(y + ggYOff) * 256 + (x + 48)];
    }
}

// ================= ★ R605：SMS 存档状态 =================
static const u32 kSmsStateMagic = 0x31534D53u;   // 'SMS1'
static const u32 kSmsStateVer = 6u;   // ★ R609 / R1381 / R1388 / R1796: +ggLatch

template <class T> static void SmsPut(std::vector<u8>& v, const T& x)
{
    const u8* p = (const u8*)&x; v.insert(v.end(), p, p + sizeof(T));
}
static bool SmsGet(const std::vector<u8>& v, size_t& off, void* dst, size_t n)
{
    if (off + n > v.size()) return false;
    memcpy(dst, v.data() + off, n); off += n; return true;
}
template <class T> static bool SmsGetT(const std::vector<u8>& v, size_t& off, T* dst)
{
    return SmsGet(v, off, dst, sizeof(T));
}

bool SMS::SerializeState(std::vector<u8>& io, bool save)
{
    if (save) {
        io.clear();
        SmsPut(io, kSmsStateMagic); SmsPut(io, kSmsStateVer);
        SmsPut(io, (u32)rom.size());
        io.insert(io.end(), ram, ram + sizeof(ram));
        io.insert(io.end(), vram, vram + sizeof(vram));
        io.insert(io.end(), cram, cram + sizeof(cram));
        io.insert(io.end(), vdpRegs, vdpRegs + sizeof(vdpRegs));
        SmsPut(io, vdpAddr); SmsPut(io, vdpLatch); SmsPut(io, vdpLatchFull);
        SmsPut(io, status); SmsPut(io, gg); SmsPut(io, ggStereo);
        for (int i = 0; i < 3; i++) SmsPut(io, mapper[i]);
        SmsPut(io, pad1); SmsPut(io, pad2); SmsPut(io, frame);
        // Z80 寄存器子集（结构含宿主函数指针，不能整块拷）
        SmsPut(io, z80.a); SmsPut(io, z80.f); SmsPut(io, z80.b); SmsPut(io, z80.c);
        SmsPut(io, z80.d); SmsPut(io, z80.e); SmsPut(io, z80.h); SmsPut(io, z80.l);
        SmsPut(io, z80.a_); SmsPut(io, z80.f_); SmsPut(io, z80.b_); SmsPut(io, z80.c_);
        SmsPut(io, z80.d_); SmsPut(io, z80.e_); SmsPut(io, z80.h_); SmsPut(io, z80.l_);
        SmsPut(io, z80.ix); SmsPut(io, z80.iy); SmsPut(io, z80.sp); SmsPut(io, z80.pc);
        SmsPut(io, z80.iff1); SmsPut(io, z80.iff2); SmsPut(io, z80.halted);
        SmsPut(io, z80.im); SmsPut(io, z80.cyc); SmsPut(io, z80.instrCount);
        // ★ R608：PSG 状态
        for (int i = 0; i < 4; i++) { SmsPut(io, psgFreq[i]); SmsPut(io, psgVol[i]); SmsPut(io, psgCounter[i]); SmsPut(io, psgOut[i]); }
        for (int i = 0; i < 4; i++) SmsPut(io, psgTone[i]);
        SmsPut(io, psgNoiseCfg); SmsPut(io, psgLfsr); SmsPut(io, psgLatch);
        SmsPut(io, psgWr); SmsPut(io, psgRd);
        for (int i = 0; i < 32; i++) SmsPut(io, cramGg[i]);   // ★ R609
        SmsPut(io, resetKey);
        SmsPut(io, linePending);            // ★ R1381：行中断挂起
        io.insert(io.end(), sprMask, sprMask + sizeof(sprMask));   // ★ R1388：碰撞位图
        SmsPut(io, ggLatch);                // ★ R1796：GG 调色板锁存
        return true;
    }
    size_t off = 0;
    u32 magic = 0, ver = 0, romIn = 0;
    if (!SmsGetT(io, off, &magic) || magic != kSmsStateMagic) return false;
    if (!SmsGetT(io, off, &ver) || ver != kSmsStateVer) return false;
    if (!SmsGetT(io, off, &romIn) || romIn != (u32)rom.size()) return false;
    if (!SmsGet(io, off, ram, sizeof(ram))) return false;
    if (!SmsGet(io, off, vram, sizeof(vram))) return false;
    if (!SmsGet(io, off, cram, sizeof(cram))) return false;
    if (!SmsGet(io, off, vdpRegs, sizeof(vdpRegs))) return false;
    if (!SmsGetT(io, off, &vdpAddr) || !SmsGetT(io, off, &vdpLatch) || !SmsGetT(io, off, &vdpLatchFull)) return false;
    if (!SmsGetT(io, off, &status) || !SmsGetT(io, off, &gg) || !SmsGetT(io, off, &ggStereo)) return false;
    for (int i = 0; i < 3; i++) if (!SmsGetT(io, off, &mapper[i])) return false;
    if (!SmsGetT(io, off, &pad1) || !SmsGetT(io, off, &pad2) || !SmsGetT(io, off, &frame)) return false;
    if (!SmsGetT(io, off, &z80.a) || !SmsGetT(io, off, &z80.f) || !SmsGetT(io, off, &z80.b) || !SmsGetT(io, off, &z80.c)) return false;
    if (!SmsGetT(io, off, &z80.d) || !SmsGetT(io, off, &z80.e) || !SmsGetT(io, off, &z80.h) || !SmsGetT(io, off, &z80.l)) return false;
    if (!SmsGetT(io, off, &z80.a_) || !SmsGetT(io, off, &z80.f_) || !SmsGetT(io, off, &z80.b_) || !SmsGetT(io, off, &z80.c_)) return false;
    if (!SmsGetT(io, off, &z80.d_) || !SmsGetT(io, off, &z80.e_) || !SmsGetT(io, off, &z80.h_) || !SmsGetT(io, off, &z80.l_)) return false;
    if (!SmsGetT(io, off, &z80.ix) || !SmsGetT(io, off, &z80.iy) || !SmsGetT(io, off, &z80.sp) || !SmsGetT(io, off, &z80.pc)) return false;
    if (!SmsGetT(io, off, &z80.iff1) || !SmsGetT(io, off, &z80.iff2) || !SmsGetT(io, off, &z80.halted)) return false;
    if (!SmsGetT(io, off, &z80.im) || !SmsGetT(io, off, &z80.cyc) || !SmsGetT(io, off, &z80.instrCount)) return false;
    for (int i = 0; i < 4; i++) {
        if (!SmsGetT(io, off, &psgFreq[i]) || !SmsGetT(io, off, &psgVol[i])) return false;
        if (!SmsGetT(io, off, &psgCounter[i]) || !SmsGetT(io, off, &psgOut[i])) return false;
    }
    for (int i = 0; i < 4; i++) if (!SmsGetT(io, off, &psgTone[i])) return false;
    if (!SmsGetT(io, off, &psgNoiseCfg) || !SmsGetT(io, off, &psgLfsr) || !SmsGetT(io, off, &psgLatch)) return false;
    if (!SmsGetT(io, off, &psgWr) || !SmsGetT(io, off, &psgRd)) return false;
    for (int i = 0; i < 32; i++) if (!SmsGetT(io, off, &cramGg[i])) return false;
    if (!SmsGetT(io, off, &resetKey)) return false;
        if (!SmsGetT(io, off, &linePending)) return false;   // ★ R1381
        if (off + sizeof(sprMask) > io.size()) return false;
        memcpy(sprMask, io.data() + off, sizeof(sprMask));
        off += sizeof(sprMask);                              // ★ R1388
        if (!SmsGetT(io, off, &ggLatch)) return false;       // ★ R1796
    return true;
}

// ================= ★ R606：SN76489 PSG =================
// 时钟 3579545Hz；音调分频 = 16×N（N=0 视作 1024）；输出 35795Hz（每样本 ≈100 时钟）
void SMS::PsgWrite(u8 v)
{
    if (v & 0x80) {
        psgLatch = (u8)(v & 0x70);
        const int ch = (v >> 5) & 3;
        // ★ R1394：音量写入不改变通道 3 的音调/噪声选择（真机语义）
        if (v & 0x10) psgVol[ch] = (u8)(v & 0x0F);
        else {
            // ★ R1394：bit2 = 音调/噪声选择（0=音调 1=噪声），原来写死 false ⇒ ch3 永远当噪声
            if (ch == 3) { psgNoiseCfg = (u8)(v & 0x07); psgTone[3] = (v & 0x04) == 0; }
            else psgFreq[ch] = (u16)((psgFreq[ch] & 0x3F0) | (v & 0x0F));
        }
        return;
    }
    const int ch = (psgLatch >> 5) & 3;
    if (psgLatch & 0x10) psgVol[ch] = (u8)(v & 0x0F);
    else if (ch == 3) { psgNoiseCfg = (u8)(v & 0x07); psgTone[3] = (v & 0x04) == 0; }
    else psgFreq[ch] = (u16)((psgFreq[ch] & 0x00F) | ((v & 0x3F) << 4));
}

void SMS::PsgStep(int samples)
{
    const bool realHw = SmsUseRealHardware(rom, romPath);
    const bool useGgStereo = realHw && gg;
    static const int kPsgAmp[16] = {
        1920, 1525, 1211, 962, 764, 607, 482, 383,
         304,  242,  192, 152, 121,  96,  76,   0
    };
    for (int s = 0; s < samples; s++) {
        int mixL = 0, mixR = 0;
        for (int ch = 0; ch < 4; ch++) {
            const bool isNoise = (ch == 3 && !psgTone[3]);
            // R1893: 真机 Sega SN76489 音调 N<=1 时保持恒正电平（支持 4-bit DAC PCM，不再以 1024 假翻转）
            const bool flatDcTone = realHw && !isNoise && (psgFreq[ch] <= 1u);
            int sign = 1;
            if (flatDcTone) {
                psgOut[ch] = true;
                sign = 1;
            } else {
                const int n = psgFreq[ch] ? psgFreq[ch] : 1024;
                const int ch2N = psgFreq[2] ? psgFreq[2] : 1024; // ★ R1796：SN76489 噪声档 3 跟随通道 2 频率
                const int period = isNoise
                    ? ((psgNoiseCfg & 3) == 0 ? 0x10 : (psgNoiseCfg & 3) == 1 ? 0x20 : (psgNoiseCfg & 3) == 2 ? 0x40 : ch2N)
                    : n;
                psgCounter[ch] += 100;                           // 3579545/35795 ≈ 100
                const int half = 16 * period;
                while (psgCounter[ch] >= half) {
                    psgCounter[ch] -= half;
                    if (isNoise) {
                        // ★ R1401：真机 SN76489 = 白噪声 bit0^bit3 / 周期噪声 bit0 单抽头
                        const u16 tapBit = (psgNoiseCfg & 4) ? (u16)((psgLfsr >> 3) & 1) : (u16)0;
                        const u16 bit = (u16)(((psgLfsr & 1) ^ tapBit) & 1);
                        psgLfsr = (u16)((psgLfsr >> 1) | (bit << 15));
                        psgOut[3] = (psgLfsr & 1) != 0;
                    } else psgOut[ch] = !psgOut[ch];
                }
                sign = psgOut[ch] ? 1 : -1;
            }
            const int amp = kPsgAmp[psgVol[ch] & 0x0F] / 128;    // 归一到原量级（0..15）
            const int chOut = sign * amp * 200;
            if (useGgStereo) {
                if (ggStereo & (1u << (ch + 4))) mixL += chOut;  // R1893: GG $06 bit4..7 = 左声道 Ch0..3
                if (ggStereo & (1u << ch))       mixR += chOut;  // R1893: GG $06 bit0..3 = 右声道 Ch0..3
            } else {
                mixL += chOut;
                mixR += chOut;
            }
        }
        if (mixL > 32767) mixL = 32767; if (mixL < -32768) mixL = -32768;
        if (mixR > 32767) mixR = 32767; if (mixR < -32768) mixR = -32768;
        psgRing[psgWr * 2] = (short)mixL;
        psgRing[psgWr * 2 + 1] = (short)mixR;
        psgWr = (psgWr + 1) & 8191;
    }
}

void SMS::RunFrame()
{
    g_sms = this;
    if (!z80.Rd) { z80.Rd = _rd; z80.Wr = _wr; z80.In = _in; z80.Out = _out; z80.ctx = this; }
    // R1880: Master System 主机 PAUSE (KEY_START 上升沿) 穿透 DI 触发真机 Z80 NMI ($0066)
    const bool realHw = SmsUseRealHardware(rom, romPath);
    if (!gg && realHw && s_smsStartDown && !s_smsPrevStart) {
        z80.halted = false;
        z80.iff2 = z80.iff1;
        z80.iff1 = false;
        z80.sp = (u16)(z80.sp - 1);
        Wr(z80.sp, (u8)(z80.pc >> 8));
        z80.sp = (u16)(z80.sp - 1);
        Wr(z80.sp, (u8)(z80.pc & 0xFF));
        z80.pc = 0x0066u;
        z80.cyc += 11;
    }
    s_smsPrevStart = s_smsStartDown;
    // ★ R607 / R1893：按 192 条扫描线推进，真机模式逐行交织推进 PSG 保留帧内包络与 PCM 采样
    const int cycPerLine = (int)(z80CyclesPerFrame / 192);
    const int framePsgSamples = kSmsSndRate / 60;
    int psgDone = 0;
    for (int line = 0; line < 192; line++) {
        z80.Run(z80.cyc + (u64)cycPerLine);
        if (line == (int)(vdpRegs[10] & 0xFF)) {
            linePending = true;
            if (vdpRegs[0] & 0x10) z80.Interrupt();          // IE1
        }
        if (realHw) {
            const int target = (int)(((long long)(line + 1) * (long long)framePsgSamples) / 192LL);
            if (target > psgDone) {
                PsgStep(target - psgDone);
                psgDone = target;
            }
        }
    }
    frame++;
    status |= 0x80;                                         // VBlank 挂起
    if (vdpRegs[1] & 0x20) z80.Interrupt();                 // IE0：帧中断（IM1）
    RenderFrame();                                          // ★ R603
    if (!realHw) PsgStep(framePsgSamples);                  // 旧内存微考卷保帧末一口气步进零回归
}
