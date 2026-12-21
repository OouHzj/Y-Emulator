// neogeo.cpp —— R1286: NeoGeo 内存映射骨架；R1287: 接 68000
#include "neogeo.h"

#include <cstring>
#include <cmath>   // R1293: std::sin
#include "zipfile.h"   // R1291: 复用既有 ZIP 读取

// Musashi（MIT）—— 与 md.cpp / cps1.cpp 同一份实现，经 g_m68kAlt 路由
#ifdef _WIN32
#include <windows.h>
#undef EXCEPTION_ILLEGAL_INSTRUCTION   // 与 windows.h 的 NTSTATUS 常量同名
#endif
extern "C" {
void m68k_init(void);
void m68k_pulse_reset(void);
int  m68k_execute(int num_cycles);
void m68k_set_cpu_type(unsigned int cpu_type);
void m68k_set_irq(unsigned int irq);
}
// 注意：不 include m68kcpu.h —— 本文件只需要上面 4 个符号。

// ---- Musashi 第三宿主钩子（与 md.cpp / cps1.cpp 的声明一致）----
struct M68kBusHooks {
    unsigned int (*rd8)(unsigned int);
    unsigned int (*rd16)(unsigned int);
    unsigned int (*rd32)(unsigned int);
    void (*wr8)(unsigned int, unsigned int);
    void (*wr16)(unsigned int, unsigned int);
    void (*wr32)(unsigned int, unsigned int);
};
extern M68kBusHooks* g_m68kAlt;

static NeoGeo* g_neo = nullptr;
static unsigned int _nrd8(unsigned int a)  { return g_neo->Rd8(a); }
static unsigned int _nrd16(unsigned int a) { return g_neo->Rd16(a); }
static unsigned int _nrd32(unsigned int a) { return g_neo->Rd32(a); }
static void _nwr8(unsigned int a, unsigned int v)  { g_neo->Wr8(a, (u8)v); }
static void _nwr16(unsigned int a, unsigned int v) { g_neo->Wr16(a, (u16)v); }
static void _nwr32(unsigned int a, unsigned int v) { g_neo->Wr32(a, v); }
static M68kBusHooks s_neoHooks = { _nrd8, _nrd16, _nrd32, _nwr8, _nwr16, _nwr32 };

bool NeoGeo::LoadProm(const std::vector<u8>& data)
{
    if (data.empty()) return false;
    prom = data;
    promData = data;
    return true;
}

void NeoGeo::Reset()
{
    std::memset(workRam, 0, sizeof(workRam));
    std::memset(vram, 0, sizeof(vram));
    std::memset(palette, 0, sizeof(palette));
    reads = writes = romWritesIgnored = 0;
    spritesDrawn = spritesDropped = 0;   // R1289d: 统计随复位清零
    // R1297d: frameCount/cyclesRun 也必须清 —— 否则 Reset 不是真的复位
    frameCount = 0;
    cyclesRun = 0;
    renderedFrames = 0;
    usingBuiltinPattern = false;
    // 中断状态清零
    irqPending = 0;
    irqVblankCount = irqTimerCount = irqAckCount = 0;
    regVBlank = regTimer = 0;
    // R1780: YM2610 FM / ADPCM 状态随复位清零
    std::memset(fmReg, 0, sizeof(fmReg));
    std::memset(panWritten, 0, sizeof(panWritten));
    for (int i = 0; i < 4; i++) fmCh[i] = NeoFmCh();
    fmSamples = 0;
    for (int i = 0; i < 6; i++) adpcmA[i] = AdpcmCh();
    adpcmB = AdpcmCh();
    adpcmTotal = 0;
    if (!promData.empty()) prom = promData;   // 复位不清 ROM
}

u8 NeoGeo::Rd8(u32 a)
{
    reads++;
    a &= 0xFFFFFF;
    // P ROM：0x000000 起，长度按 ROM
    if (a < prom.size()) return prom[a];
    // WORK RAM：64KB，恰好占满 0x100000–0x10FFFF（无镜像）
    if (a >= 0x100000 && a < 0x110000) return workRam[a & 0xFFFF];
    // 调色板：0x3A0000，16KB
    if (a >= 0x3A0000 && a < 0x3A4000) {
        const u32 off = (a - 0x3A0000) & 0x3FFF;
        const u16 w = palette[off >> 1];
        return (off & 1) ? (u8)(w & 0xFF) : (u8)(w >> 8);
    }
    // VRAM：0x3C0000，64KB
    // R1294c: 中断寄存器先判（同 Wr8）
    if (a == 0x3C000C) { const u8 v = irqPending; IrqAck(); return v; }
    if (a == 0x3C0008) return regVBlank;
    if (a == 0x3C000A) return regTimer;
    if (a >= 0x3C0000 && a < 0x3D0000) return vram[a & 0xFFFF];
    // R1294: BIOS 映射到 0xC00000
    if (a >= 0xC00000 && a < 0xD00000) {
        const u32 off = (a - 0xC00000) & 0xFFFFF;
        return off < bios.size() ? bios[off] : 0xFF;
    }
    return 0xFF;   // 未映射：读回 0xFF（真机总线悬空的行为近似）
}

void NeoGeo::Wr8(u32 a, u8 v)
{
    writes++;
    a &= 0xFFFFFF;
    // P ROM 只读
    if (a < prom.size()) { romWritesIgnored++; return; }
    if (a >= 0x100000 && a < 0x110000) { workRam[a & 0xFFFF] = v; return; }
    if (a >= 0x3A0000 && a < 0x3A4000) {
        const u32 off = (a - 0x3A0000) & 0x3FFF;
        u16& w = palette[off >> 1];
        if (off & 1) w = (u16)((w & 0xFF00) | v);
        else         w = (u16)((w & 0x00FF) | ((u16)v << 8));
        return;
    }
    // R1294c: 中断寄存器**必须先判** —— 0x3C0008/0x3C000A 落在 VRAM 区间内
    if (a == 0x3C0008) { regVBlank = v; return; }
    if (a == 0x3C000A) { regTimer = v; return; }
    if (a >= 0x3C0000 && a < 0x3D0000) { vram[a & 0xFFFF] = v; return; }
    // 其它：忽略
}

u16 NeoGeo::Rd16(u32 a)
{
    const u16 hi = Rd8(a);
    const u16 lo = Rd8(a + 1);
    return (u16)((hi << 8) | lo);
}

void NeoGeo::Wr16(u32 a, u16 v)
{
    Wr8(a, (u8)(v >> 8));
    Wr8(a + 1, (u8)(v & 0xFF));
}

u32 NeoGeo::Rd32(u32 a)
{
    const u32 hi = Rd16(a);
    const u32 lo = Rd16(a + 2);
    return (hi << 16) | lo;
}

void NeoGeo::Wr32(u32 a, u32 v)
{
    Wr16(a, (u16)(v >> 16));
    Wr16(a + 2, (u16)(v & 0xFFFF));
}

void NeoGeo::AttachM68k()
{
    g_neo = this;
    g_m68kAlt = &s_neoHooks;     // 68K 回调切到 NeoGeo 总线
    m68k_init();
    m68k_set_cpu_type(1);        // 68000（与 CPS1 同）
    m68k_pulse_reset();
}

void NeoGeo::DetachM68k()
{
    if (g_m68kAlt == &s_neoHooks) g_m68kAlt = nullptr;
    if (g_neo == this) g_neo = nullptr;
}

void NeoGeo::RunFrame()
{
    // 12MHz / 60Hz ≈ 200000 周期/帧
    cyclesRun += (u64)m68k_execute(200000);
    frameCount++;
    IrqTick();               // R1294: 每帧发中断（按寄存器使能）

    // R1297: VRAM 全空 ⇒ 填内置图案（明确标注，不是游戏画面）
    if (frameCount == 1) {
        bool empty = true;
        for (int i = 0x8000; i < 0x8000 + 40 * 32 * 2; i++) {
            if (vram[i] != 0) { empty = false; break; }
        }
        if (empty) FillBuiltinPattern();
    }
}

// ===== R1288: LSPC 固定层 =====

bool NeoGeo::LoadCrom(const std::vector<u8>& data)
{
    if (data.empty()) return false;
    crom = data;
    return true;
}

u8 NeoGeo::FixPixel(int tileNo, int px, int py) const
{
    if (tileNo < 0 || px < 0 || px > 7 || py < 0 || py > 7) return 0;
    // 每 tile 32 字节（8×8 @ 4bpp），线性布局
    const size_t base = (size_t)tileNo * 32u;
    if (base + 32u > crom.size()) return 0;
    const size_t off = base + (size_t)py * 4u + (size_t)(px >> 1);
    const u8 b = crom[off];
    return (px & 1) ? (u8)(b & 0x0F) : (u8)(b >> 4);
}

void NeoGeo::RenderFix()
{
    // 背景色：调色板第 0 项
    const u16 bg = palette[0];
    for (int i = 0; i < 320 * 256; i++) fixLine[i] = bg;

    const size_t cromSz = crom.size();
    const u8* const cr = crom.data();
    // R1829: 直接按 4 字节/行解包 4bpp 瓦片，消除每帧 81,920 次 FixPixel 边界检查
    for (int gy = 0; gy < 32; gy++) {
        for (int gx = 0; gx < 40; gx++) {
            const int idx = gy * 40 + gx;
            const u16 attr = (u16)(vram[0x8000 + idx * 2] | (vram[0x8001 + idx * 2] << 8));
            const size_t base = (size_t)(attr & 0x0FFF) * 32u;
            if (base + 32u > cromSz) continue;
            const int palBase = ((attr >> 12) & 0x0F) * 16;
            const u8* tile = cr + base;
            for (int py = 0; py < 8; py++) {
                u16* dst = fixLine + (gy * 8 + py) * 320 + gx * 8;
                const u8* row = tile + py * 4;
                for (int b = 0; b < 4; b++) {
                    const u8 v = row[b];
                    const u8 c0 = (u8)(v >> 4);
                    const u8 c1 = (u8)(v & 0x0F);
                    if (c0) dst[b * 2]     = palette[(palBase + c0) & 0x0FFF];
                    if (c1) dst[b * 2 + 1] = palette[(palBase + c1) & 0x0FFF];
                }
            }
        }
    }
    renderedFrames++;
}

// ===== R1289: LSPC 精灵层 =====

int NeoGeo::SpriteCount() const
{
    for (int i = 0; i < kMaxSprites; i++) {
        const int o = i * 8;
        if (o + 7 >= 0x8000) break;
        // 全 0 视为表尾（简化：真机用链接位）
        if (vram[o] == 0 && vram[o + 1] == 0 && vram[o + 2] == 0 &&
            vram[o + 3] == 0 && vram[o + 4] == 0 && vram[o + 5] == 0) return i;
    }
    return kMaxSprites;
}

void NeoGeo::RenderSprites(u16* out, int w, int h)
{
    if (!out || w <= 0 || h <= 0) return;
    const int n = SpriteCount();
    if (n <= 0) return;

    // R1829: 常见屏幕高度走栈缓冲，消除每帧 std::vector 堆分配
    int usedStack[512];
    std::vector<int> usedHeap;
    int* used = usedStack;
    if (h <= 512) {
        std::memset(usedStack, 0, (size_t)h * sizeof(int));
    } else {
        usedHeap.assign((size_t)h, 0);
        used = usedHeap.data();
    }

    for (int i = 0; i < n; i++) {
        const int o = i * 8;
        const u16 attr  = (u16)(vram[o] | (vram[o + 1] << 8));
        const u16 xw    = (u16)(vram[o + 2] | (vram[o + 3] << 8));
        const u16 yw    = (u16)(vram[o + 4] | (vram[o + 5] << 8));
        const int tileNo  = attr & 0x0FFF;
        const int palGrp  = (attr >> 12) & 0x0F;
        int sx = xw & 0x01FF;
        int sy = yw & 0x01FF;
        const bool flipX = (xw & 0x8000) != 0;
        const bool flipY = (yw & 0x8000) != 0;
        // 9 位坐标：> 0x1FF 是负值（真机用补码），这里简化成 512 环绕
        if (sx >= 0x1F0) sx -= 0x200;
        if (sy >= 0x1F0) sy -= 0x200;

        // 16x16 分块 = 4 个 8x8 tile（tileNo 起连续 4 个）
        for (int py = 0; py < 16; py++) {
            const int yy = sy + (flipY ? (15 - py) : py);
            if (yy < 0 || yy >= h) continue;
            if (used[(size_t)yy] >= kSpritesPerLine) { spritesDropped++; continue; }
            bool counted = false;
            for (int px = 0; px < 16; px++) {
                const int xx = sx + (flipX ? (15 - px) : px);
                if (xx < 0 || xx >= w) continue;
                // 4 个 tile 按 2x2 排列
                const int sub = ((py >> 3) << 1) | (px >> 3);
                const u8 ci = FixPixel(tileNo + sub, px & 7, py & 7);
                if (ci == 0) continue;                    // 透明
                const int palIdx = (palGrp * 16 + ci) & 0x0FFF;
                out[yy * w + xx] = palette[palIdx];
                if (!counted) { counted = true; }
            }
            if (counted) used[(size_t)yy]++;
        }
        spritesDrawn++;
    }
}

// ===== R1290: YM2610 ADPCM =====

bool NeoGeo::LoadVrom(const std::vector<u8>& data)
{
    if (data.empty()) return false;
    vrom = data;
    return true;
}

s32 NeoGeo::AdpcmDecode(s32& prev, s32& step, u8 nibble)
{
    // kStep[] 是 ×256 定点：230/256 ≈ 0.898
    static const int kStep[8] = { 230, 230, 230, 230, 307, 409, 512, 614 };
    const s32 delta = ((s32)(nibble & 7) * step) / 8;
    s32 s = prev;
    if (nibble & 8) s -= delta; else s += delta;
    if (s > 32767) s = 32767;
    if (s < -32768) s = -32768;
    prev = s;
    step = (step * kStep[nibble & 7]) / 256;
    if (step < 127) step = 127;          // 手册：步进有下限
    if (step > 24576) step = 24576;      // 上限（避免发散）
    return s;
}

s32 NeoGeo::AdpcmNext(AdpcmCh& c)
{
    if (!c.playing) return 0;
    if (c.pos >= c.end || c.pos >= vrom.size()) { c.playing = false; return 0; }
    // 速率：A 固定 1（每样本 1 个 nibble）；B 按 rate 抽取
    c.acc += 1;
    if (c.acc < c.rate) return 0;
    c.acc = 0;

    const u8 b = vrom[c.pos];
    // 每字节两个 nibble（高在前）
    const u8 nib = (c.samples & 1) ? (b & 0x0F) : (b >> 4);
    const s32 s = AdpcmDecode(c.prev, c.step, nib);
    c.samples++;
    if (c.samples & 1) { /* 低半字节尚未用 */ }
    else c.pos++;                        // 两个 nibble 用完后前进一字节
    adpcmTotal++;
    return s;
}

s32 NeoGeo::AdpcmAMix()
{
    s32 mix = 0;
    for (int i = 0; i < 6; i++) mix += AdpcmNext(adpcmA[i]);
    return mix;
}

s32 NeoGeo::AdpcmBMix()
{
    return AdpcmNext(adpcmB);
}

// ===== R1291: 卡带载入 =====

NeoGeo::RomKind NeoGeo::KindForName(const std::string& name)
{
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return ROM_NONE;
    std::string ext = name.substr(dot + 1);
    for (size_t i = 0; i < ext.size(); i++) {
        if (ext[i] >= 'A' && ext[i] <= 'Z') ext[i] = (char)(ext[i] - 'A' + 'a');
    }
    if (ext.empty()) return ROM_NONE;
    const char c0 = ext[0];
    // 只认 "字母 + 数字"（p1/p2/m1/v1/c1/s1）；其它一律忽略
    if (ext.size() >= 2) {
        for (size_t i = 1; i < ext.size(); i++)
            if (ext[i] < '0' || ext[i] > '9') return ROM_NONE;
    }
    switch (c0) {
    case 'p': return ROM_P;
    case 'm': return ROM_M;
    case 'v': return ROM_V;
    case 'c': return ROM_C;
    case 's': return ROM_S;
    default:  return ROM_NONE;
    }
}

int NeoGeo::IndexForName(const std::string& name)
{
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos || dot + 2 > name.size()) return 0;
    int v = 0;
    bool any = false;
    for (size_t i = dot + 2; i < name.size(); i++) {
        const char ch = name[i];
        if (ch < '0' || ch > '9') break;
        v = v * 10 + (ch - '0');
        any = true;
    }
    return any ? v : 0;
}

bool NeoGeo::LoadCart(const std::string& path, std::string& err)
{
    err.clear();
    std::vector<u8> raw;
    if (!ReadWholeFileBytes(path.c_str(), raw) || raw.empty()) {
        err = "NeoGeo: 打不开或空文件 " + path;
        return false;
    }

    // 收集 (kind, index, data)
    struct Item { RomKind kind; int idx; std::vector<u8> data; };
    std::vector<Item> items;

    ZipArchive za;
    if (ZipOpen(raw.data(), raw.size(), za) && za.ok && !za.entries.empty()) {
        for (const ZipEntry& e : za.entries) {
            const RomKind k = KindForName(e.name);
            if (k == ROM_NONE) continue;
            std::vector<u8> d;
            if (!ZipExtract(raw.data(), raw.size(), e, d, &err)) continue;
            items.push_back(Item{ k, IndexForName(e.name), std::move(d) });
        }
    } else {
        // 不是 zip：当单个 P ROM
        items.push_back(Item{ ROM_P, 1, std::move(raw) });
    }

    if (items.empty()) { err = "NeoGeo: 压缩包里没有可识别的 ROM"; return false; }

    // 按 (kind, index) 排序 —— **数字升序**，p10 必须在 p2 之后
    for (size_t i = 0; i + 1 < items.size(); i++) {
        for (size_t j = 0; j + 1 < items.size() - i; j++) {
            const bool swap = (items[j].kind > items[j + 1].kind) ||
                              (items[j].kind == items[j + 1].kind && items[j].idx > items[j + 1].idx);
            if (swap) std::swap(items[j], items[j + 1]);
        }
    }

    prom.clear(); mrom.clear(); vrom.clear(); crom.clear(); srom.clear();
    cartBytes = 0;
    for (Item& it : items) {
        std::vector<u8>* dst = nullptr;
        switch (it.kind) {
        case ROM_P: dst = &prom; break;
        case ROM_M: dst = &mrom; break;
        case ROM_V: dst = &vrom; break;
        case ROM_C: dst = &crom; break;
        case ROM_S: dst = &srom; break;
        default: break;
        }
        if (!dst) continue;
        dst->insert(dst->end(), it.data.begin(), it.data.end());
        cartBytes += it.data.size();
    }
    promData = prom;
    return true;
}

// ===== R1292: 存档（固定长度，LoadState 精确校验）=====

u32 NeoGeo::StateSize()
{
    // magic(4) + workRam(64K) + vram(64K) + palette(8K) + keymask(2) + pad(2)
    return 4u + 0x10000u + 0x10000u + 0x2000u + 4u;
}

bool NeoGeo::SaveState(std::vector<u8>& out) const
{
    out.clear();
    out.reserve(StateSize());
    const u32 mg = kStateMagic;
    out.push_back((u8)(mg & 0xFF)); out.push_back((u8)((mg >> 8) & 0xFF));
    out.push_back((u8)((mg >> 16) & 0xFF)); out.push_back((u8)((mg >> 24) & 0xFF));
    out.insert(out.end(), workRam, workRam + sizeof(workRam));
    out.insert(out.end(), vram, vram + sizeof(vram));
    for (int i = 0; i < 0x1000; i++) {
        out.push_back((u8)(palette[i] & 0xFF));
        out.push_back((u8)(palette[i] >> 8));
    }
    out.push_back((u8)(keymask & 0xFF)); out.push_back((u8)(keymask >> 8));
    out.push_back(0); out.push_back(0);
    return out.size() == StateSize();
}

bool NeoGeo::LoadState(const std::vector<u8>& in)
{
    // **长度必须精确相等** —— 垃圾/截断/空一律拒绝
    if (in.size() != StateSize()) return false;
    const u32 mg = (u32)in[0] | ((u32)in[1] << 8) | ((u32)in[2] << 16) | ((u32)in[3] << 24);
    if (mg != kStateMagic) return false;          // 校验魔数，防止"长度对但内容是垃圾"
    size_t o = 4;
    std::memcpy(workRam, in.data() + o, sizeof(workRam)); o += sizeof(workRam);
    std::memcpy(vram, in.data() + o, sizeof(vram)); o += sizeof(vram);
    for (int i = 0; i < 0x1000; i++) {
        palette[i] = (u16)(in[o] | (in[o + 1] << 8));
        o += 2;
    }
    keymask = (u16)(in[o] | (in[o + 1] << 8));
    return true;
}

// ===== R1293: YM2610 FM（4 通道）=====

const s16* NeoGeo::FmSine()
{
    static s16 t[256];
    static bool init = false;
    if (!init) {
        init = true;
        for (int i = 0; i < 256; i++) {
            const double ph = 6.283185307179586 * i / 256.0;
            double s = 0.0;
            for (int k = 1; k <= 7; k += 2) s += (1.0 / k) * std::sin(ph * k);
            t[i] = (s16)(s * 4096.0);
        }
    }
    return t;
}

void NeoGeo::FmWriteReg(int part, u8 addr, u8 val)
{
    if (part < 0 || part > 1) return;
    fmReg[part][addr] = val;

    // 同步到通道
    const int base = part ? 3 : 0;
    if (addr >= 0xB0 && addr <= 0xB2) {
        const int ch = base + (addr - 0xB0);
        if (ch >= 0 && ch < 4) {
            fmCh[ch].algo = (u8)(val & 7);
            fmCh[ch].fb   = (u8)((val >> 3) & 7);   // R1780: bit3-5 = OP1 自反馈
        }
    } else if (addr >= 0xA4 && addr <= 0xA6) {
        const int ch = base + (addr - 0xA4);
        if (ch >= 0 && ch < 4) fmCh[ch].fnum = (u16)((fmCh[ch].fnum & 0x700) | val);
    } else if (addr >= 0xA5 && addr <= 0xA7) {
        // 注意：0xA5 同时是 fnum 高位与 block（真机如此）
        const int ch = base + (addr - 0xA5);
        if (ch >= 0 && ch < 4) {
            fmCh[ch].fnum = (u16)((fmCh[ch].fnum & 0xFF) | ((val & 7) << 8));
            fmCh[ch].block = (u8)((val >> 3) & 7);
        }
    } else if (addr >= 0xB4 && addr <= 0xB6) {
        // R1780: 每通道独立记录 panWritten（part0: 0xB4/B5/B6 -> ch0/1/2；part1: 0xB5 -> ch3）
        if (part == 0) {
            panWritten[0][addr - 0xB4] = true;
        } else if (addr == 0xB5 || addr == 0xB4) {
            panWritten[1][3] = true;
            if (addr == 0xB4) fmReg[1][0xB5] = val;
        }
    } else if (addr >= 0x30 && addr <= 0x3F) {
        const int cp = (addr - 0x30) & 3;
        const int op = (addr - 0x30) >> 2;
        const int ch = base + cp;
        if (ch < 4 && cp < 3 && op < 4) fmCh[ch].op[op].mul = (u8)(val & 0x0F);
    } else if (addr >= 0x40 && addr <= 0x4F) {
        const int cp = (addr - 0x40) & 3;
        const int op = (addr - 0x40) >> 2;
        const int ch = base + cp;
        if (ch < 4 && cp < 3 && op < 4) fmCh[ch].op[op].tl = (u8)(val & 0x7F);
    } else if (addr == 0x28) {
        // key on：bit0-1 通道、bit4-7 操作器
        const int ch = val & 3;
        if (ch < 4) {
            const bool on = (val & 0xF0) != 0;
            const bool was = fmCh[ch].keyOn;
            fmCh[ch].keyOn = on;
            if (on && !was) FmEgKeyOn(ch);          // R1298
            else if (!on && was) FmEgKeyOff(ch);
        }
    }
}

// R1298: EG 寄存器读取
static inline int NeoEgAr(const u8* r, int cp, int op) { return r[0x50 + cp + (op << 2)] & 0x1F; }
static inline int NeoEgDr(const u8* r, int cp, int op) { return r[0x60 + cp + (op << 2)] & 0x1F; }
static inline int NeoEgSr(const u8* r, int cp, int op) { return r[0x70 + cp + (op << 2)] & 0x1F; }
static inline int NeoEgRr(const u8* r, int cp, int op) { return r[0x80 + cp + (op << 2)] & 0x0F; }
static inline int NeoEgSl(const u8* r, int cp, int op) { return (r[0x80 + cp + (op << 2)] >> 4) & 0x0F; }

void NeoGeo::FmEgKeyOn(int ch)
{
    if (ch < 0 || ch >= 4) return;
    for (int op = 0; op < 4; op++) {
        fmCh[ch].op[op].egState = NEG_ATTACK;
        fmCh[ch].op[op].egLevel = 0;
    }
}

void NeoGeo::FmEgKeyOff(int ch)
{
    if (ch < 0 || ch >= 4) return;
    for (int op = 0; op < 4; op++) {
        if (fmCh[ch].op[op].egState != NEG_OFF) fmCh[ch].op[op].egState = NEG_RELEASE;
    }
}

void NeoGeo::FmStepEg(int ch, int op)
{
    if (ch < 0 || ch >= 4 || op < 0 || op > 3) return;
    const int part = (ch >= 3) ? 1 : 0;
    const int cp = ch % 3;
    const u8* r = fmReg[part];
    NeoFmOp& o = fmCh[ch].op[op];

    switch (o.egState) {
    case NEG_ATTACK: {
        const int ar = NeoEgAr(r, cp, op);
        if (ar == 0) { o.egState = NEG_OFF; o.egLevel = 0; break; }   // 真机：AR=0 不发声
        const int inc = 1 + ar * 4;
        if (o.egLevel + inc >= 1023) { o.egLevel = 1023; o.egState = NEG_DECAY1; }
        else o.egLevel = (u16)(o.egLevel + inc);
        break;
    }
    case NEG_DECAY1: {
        const int dr = NeoEgDr(r, cp, op);
        if (dr == 0) break;                       // 不衰减 ⇒ 停在最大
        const int sl = NeoEgSl(r, cp, op);
        const int target = (sl == 0) ? 1023 : (1023 - sl * 68);
        const int dec = 1 + dr * 2;
        if (o.egLevel <= target + dec) { o.egLevel = (u16)(target < 0 ? 0 : target); o.egState = NEG_DECAY2; }
        else o.egLevel = (u16)(o.egLevel - dec);
        break;
    }
    case NEG_DECAY2: {
        const int sr = NeoEgSr(r, cp, op);
        if (sr == 0) break;
        const int dec = 1 + sr * 2;
        if (o.egLevel <= dec) { o.egLevel = 0; o.egState = NEG_OFF; }
        else o.egLevel = (u16)(o.egLevel - dec);
        break;
    }
    case NEG_RELEASE: {
        const int rr = NeoEgRr(r, cp, op);
        const int dec = (rr == 0) ? 1 : (1 + rr * 8);
        if (o.egLevel <= dec) { o.egLevel = 0; o.egState = NEG_OFF; }
        else o.egLevel = (u16)(o.egLevel - dec);
        break;
    }
    default:
        break;
    }
}

int NeoGeo::FmChannelOut(int ch) const
{
    if (ch < 0 || ch >= 4) return 0;
    const NeoFmCh& c = fmCh[ch];
    const s16* tab = FmSine();
    const u32 incBase = (u32)c.fnum << (c.block + 12);

    auto opOut = [&](int op, s32 modPhase) -> int {
        const u32 ph = c.op[op].phase + ((u32)modPhase << 16);
        const s32 raw = tab[(ph >> 24) & 0xFF];
        const s32 att = (s32)c.op[op].tl << 5;
        s32 v = raw - (raw * att) / 4096;
        v = (v * c.op[op].egLevel) / 1023;
        return (int)(v >> 4);
    };

    // R1780/R1829: 按算法按需计算各操作器，避免重复评估被覆盖的 opOut 与多余 / 1023
    const s32 fbMod = (c.fb == 0) ? 0 : (s32)((c.fbLast * (1 << c.fb)) / 4);
    const int o1 = opOut(0, fbMod);
    int out = 0;
    switch (c.algo & 7) {
    case 0: {
        const int o2 = opOut(1, o1 << 3);
        const int o3 = opOut(2, o2 << 3);
        out = opOut(3, o3 << 3);
        break;
    }
    case 1: {
        const int o2 = opOut(1, 0);
        const int o3 = opOut(2, (o1 + o2) << 3);
        out = opOut(3, o3 << 3);
        break;
    }
    case 2: {
        const int o2 = opOut(1, 0);
        const int o3 = opOut(2, o2 << 3);
        out = opOut(3, (o1 + o3) << 3);
        break;
    }
    case 3:
    case 4: {
        const int o2 = opOut(1, o1 << 3);
        const int o3 = opOut(2, 0);
        const int o4 = opOut(3, o3 << 3);
        out = o2 + o4;
        break;
    }
    case 5: {
        const int m = o1 << 3;
        out = opOut(1, m) + opOut(2, m) + opOut(3, m);
        break;
    }
    case 6: {
        out = opOut(1, o1 << 3) + opOut(2, 0) + opOut(3, 0);
        break;
    }
    default: {
        out = o1 + opOut(1, 0) + opOut(2, 0) + opOut(3, 0);
        break;
    }
    }
    (void)incBase;
    return out >> 2;
}

void NeoGeo::FmStepChannel(int ch)
{
    if (ch < 0 || ch >= 4) return;
    NeoFmCh& c = fmCh[ch];
    const u32 incBase = (u32)c.fnum << (c.block + 12);
    for (int op = 0; op < 4; op++) {
        const int mul = c.op[op].mul;
        u32 inc = incBase;
        if (mul == 0) inc >>= 1;
        else if (mul > 1) inc = (u32)((u64)inc * (u64)mul);
        c.op[op].phase += inc;
        FmStepEg(ch, op);              // R1298: 每样本推进 EG
    }
    fmSamples++;
}

void NeoGeo::FmPan(int ch, bool& left, bool& right) const
{
    left = true; right = true;
    if (ch < 0 || ch >= 4) return;
    // R1317: 0xB4 = 通道 0..2、0xB5 = 通道 3
    const int part = (ch >= 3) ? 1 : 0;
    const u8 addr = (ch >= 3) ? 0xB5 : (u8)(0xB4 + ch);
    // R1317b: 未写过 ⇒ 左右都开（复位默认，避免"技术正确但全静音"）
    const int ci = (ch >= 3) ? 3 : ch;
    if (!panWritten[part][ci]) { left = true; right = true; return; }
    const u8 v = fmReg[part][addr];
    left  = (v & 0x80) != 0;
    right = (v & 0x40) != 0;
}

void NeoGeo::FmMixStereo(s32& outL, s32& outR)
{
    s32 l = 0, r = 0;
    for (int ch = 0; ch < 4; ch++) {
        if (!fmCh[ch].keyOn) { FmStepChannel(ch); continue; }
        const int v = FmChannelOut(ch);
        fmCh[ch].fbLast = v;
        bool pl = true, pr = true;
        FmPan(ch, pl, pr);
        if (pl) l += v;
        if (pr) r += v;
        FmStepChannel(ch);
    }
    outL = l;
    outR = r;
}

s32 NeoGeo::FmMix()
{
    // R1317: 保留单声道接口（= 立体声的平均），既有断言零回归
    s32 l = 0, r = 0;
    FmMixStereo(l, r);
    return (l + r) / 2;
}

// ===== R1294: 中断 + BIOS =====

bool NeoGeo::LoadBios(const std::vector<u8>& data)
{
    if (data.empty()) return false;
    bios = data;
    return true;
}

void NeoGeo::IrqTick()
{
    // VBlank：每帧一次（调用方每帧调一次本函数）
    if (regVBlank & 0x08) {
        irqPending |= kIrqVblank;
        irqVblankCount++;
    }
    // Timer：按周期档分频（简化：档 0 每帧一次、档 1 每 2 帧、档 2 每 4 帧…）
    if (regTimer & 0x08) {
        const int div = 1 << (regTimer & 0x07);
        if (div <= 1 || (frameCount % (u64)div) == 0) {
            irqPending |= kIrqTimer;
            irqTimerCount++;
        }
    }
    // 发给 68K（取最高优先级：VBlank 优先）
    if (irqPending & kIrqVblank) m68k_set_irq((unsigned)kIrqVblank);
    else if (irqPending & kIrqTimer) m68k_set_irq((unsigned)kIrqTimer);
}

void NeoGeo::IrqAck()
{
    if (irqPending) irqAckCount++;
    irqPending = 0;
    m68k_set_irq(0);                 // 清 68K 侧挂起
}

// ===== R1297: 内置测试图案（VRAM 全空时用）=====

void NeoGeo::FillBuiltinPattern()
{
    // 调色板：0=深蓝底，1=亮青，2=橙，3=白
    palette[0] = 0x0010;
    palette[1] = 0x07FF;
    palette[2] = 0xFC00;
    palette[3] = 0xFFFF;

    // C ROM：造 4 个 tile
    crom.assign(4 * 32, 0x00);
    for (int i = 0; i < 32; i++) crom[0 * 32 + i] = 0x11;      // tile0 全 1
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            const u8 v = ((x + y) & 1) ? 0x22 : 0x33;          // tile1 棋盘
            const size_t off = 1 * 32 + (size_t)y * 4 + (size_t)(x >> 1);
            if (x & 1) crom[off] = (u8)((crom[off] & 0xF0) | v);
            else       crom[off] = (u8)((crom[off] & 0x0F) | (v << 4));
        }
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            const u8 v = (x == y) ? 0x33 : 0x00;               // tile2 对角线
            const size_t off = 2 * 32 + (size_t)y * 4 + (size_t)(x >> 1);
            if (x & 1) crom[off] = (u8)((crom[off] & 0xF0) | v);
            else       crom[off] = (u8)((crom[off] & 0x0F) | (v << 4));
        }
    for (int i = 0; i < 32; i++) crom[3 * 32 + i] = 0x33;      // tile3 全 3

    // 固定层：边框 + 内部棋盘/对角线
    for (int gy = 0; gy < 32; gy++) {
        for (int gx = 0; gx < 40; gx++) {
            int tile = 0;          // 默认透明
            if (gy == 0 || gy == 31 || gx == 0 || gx == 39) tile = 3;       // 边框
            else if (((gx + gy) & 3) == 0) tile = 1;                        // 棋盘
            else if (gx == gy) tile = 2;                                    // 对角线
            const int idx = gy * 40 + gx;
            const u16 attr = (u16)(tile & 0x0FFF);
            vram[0x8000 + idx * 2] = (u8)(attr & 0xFF);
            vram[0x8001 + idx * 2] = (u8)(attr >> 8);
        }
    }
    usingBuiltinPattern = true;
}
