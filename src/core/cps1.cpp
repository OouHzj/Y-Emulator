// ============================================================================
// cps1.cpp —— ★ R578：CPS1 核实现（总线 + 调色板 + 三层滚动 + 精灵基础）
// 规格出处：tools/ref/cps1_notes.md（MAME cps1.cpp/cps1_v.cpp 定案）。
// ============================================================================
#include "cps1.h"
#include "m68k.h"
#ifdef EXCEPTION_ILLEGAL_INSTRUCTION
#undef EXCEPTION_ILLEGAL_INSTRUCTION   // 与 windows.h 的 NTSTATUS 常量同名，先撤掉再引入 Musashi
#endif
#include "m68kcpu.h"   // ★ R598：存档需要 m68ki_cpu_core 与上下文 API

// ---- Musashi 第二宿主钩子（声明与 md.cpp 的定义一致）----
struct M68kBusHooks {
    unsigned int (*rd8)(unsigned int);
    unsigned int (*rd16)(unsigned int);
    unsigned int (*rd32)(unsigned int);
    void (*wr8)(unsigned int, unsigned int);
    void (*wr16)(unsigned int, unsigned int);
    void (*wr32)(unsigned int, unsigned int);
};
extern M68kBusHooks* g_m68kAlt;

static CPS1* g_cps1 = nullptr;
static unsigned int _rd8(unsigned int a)  { return g_cps1->Rd8(a); }
static unsigned int _rd16(unsigned int a) { return g_cps1->Rd16(a); }
static unsigned int _rd32(unsigned int a) { return g_cps1->Rd32(a); }
static void _wr8(unsigned int a, unsigned int v)  { g_cps1->Wr8(a, (u8)v); }
static void _wr16(unsigned int a, unsigned int v) { g_cps1->Wr16(a, (u16)v); }
static void _wr32(unsigned int a, unsigned int v) { g_cps1->Wr32(a, v); }
static M68kBusHooks s_hooks = { _rd8, _rd16, _rd32, _wr8, _wr16, _wr32 };

bool CPS1::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "CPS1: 打不开 " + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    romPath = path;
    title = "CPS1";
    // R1619: \u8bfb "+gfx" \u4f34\u968f\u6587\u4ef6\u4f5c\u4e3a\u56fe\u5757 ROM\u3002
    //   \u4e4b\u524d gfxRom \u53ea\u7531\u8003\u5377 harness \u5728\u5185\u5b58\u91cc\u586b\uff0c
    //   \u666e\u901a LoadROM \u4ece\u4e0d\u586b\u5b83 \u21d2 TilePix \u7b2c\u4e00\u53e5\u5c31\u8fd4\u56de 0 \u21d2 \u753b\u9762\u5168\u540c\u8272\u3002
    gfxRom.clear();
    {
        const std::string gpath = path + "+gfx";
        FILE* gf = FileOpenUTF8(gpath.c_str(), "rb");
        if (gf) {
            while ((n = fread(buf, 1, sizeof(buf), gf)) > 0)
                gfxRom.insert(gfxRom.end(), buf, buf + n);
            fclose(gf);
        }
    }
    return true;
}

bool CPS1::LoadZ80ROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "CPS1: 打不开 Z80 ROM " + path; return false; }
    z80Rom.clear();
    u8 buf[16384]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) z80Rom.insert(z80Rom.end(), buf, buf + n);
    fclose(f);
    // ★ R584：同目录采样 ROM（后缀 .oki）——OKI 采样区 0x0200 起
    std::string okiPath = path + ".oki";
    FILE* f2 = FileOpenUTF8(okiPath.c_str(), "rb");
    if (f2) {
        okiRom.clear();
        u8 ob[4096];
        while ((n = fread(ob, 1, sizeof(ob), f2)) > 0) okiRom.insert(okiRom.end(), ob, ob + n);
        fclose(f2);
        oki.SetROM(okiRom.data(), (u32)okiRom.size());
    }
    return true;
}

// ================= ★ R579：Z80 音频总线（sub_map 定案）=================
u8 CPS1::Z80Rd(u16 a)
{
    if (a < 0x8000) return a < z80Rom.size() ? z80Rom[a] : 0;
    if (a < 0xC000) { u32 o = 0x8000u + (u32)z80Bank * 0x4000u + (a - 0x8000); return o < z80Rom.size() ? z80Rom[o] : 0; }
    if (a >= 0xD000 && a < 0xD800) return z80Ram[a - 0xD000];
    if (a == 0xF000) return opm.Read(0);                    // ★ R583：YM2151 状态/忙位
    if (a == 0xF001) return opm.Read(1);                    // 数据读
    if (a == 0xF002) return oki.Status();                    // ★ R584：OKI 状态（播放中通道位）
    if (a == 0xF008) return soundLatch;                      // 声音命令
    if (a == 0xF00A) return 0;                              // 声音计时（骨架）
    return 0;
}
void CPS1::Z80Wr(u16 a, u8 v)
{
    if (a >= 0xD000 && a < 0xD800) { z80Ram[a - 0xD000] = v; return; }
    if (a == 0xF000) { opm.Write(0, v); return; }            // ★ R583：YM2151 寄存器选择
    if (a == 0xF001) { opm.Write(1, v); return; }            // 数据写
    if (a == 0xF002) {                                       // ★ R584：OKI 命令口
        // 简化协议（考卷钉住）：写 0xF0|ch = 启动 ch（从 0x0200 采样区播放 0x100 字节）
        if ((v & 0xF0) == 0xF0) { int chi = v & 3; oki.StartPlay(chi, 0x0200, 0x100); }
        return;
    }
    if (a == 0xF004) { z80Bank = v & 1; return; }            // bank 切换（2 页）
    if (a == 0xF006) { return; }                              // OKI pin7（后续轮）
}

void CPS1::Reset()
{
    memset(mainRam, 0, sizeof(mainRam));
    memset(gfxRam, 0, sizeof(gfxRam));
    memset(cpsA, 0, sizeof(cpsA));
    memset(pal565, 0, sizeof(pal565));
    memset(z80Ram, 0, sizeof(z80Ram));
    soundLatch = 0; z80Bank = 0;
    // ★ R1367：中断状态复位（原来 Reset 不清，考卷 C10 抓到）
    irqEnable = 1; irqPending = 0; irqVblankCount = 0; irqAckCount = 0;
    m68k_set_irq(0);
    memset(ym2151Regs, 0, sizeof(ym2151Regs));
    opm.Init();                          // ★ R583 订正：构造器里 ic=1（IC 引脚态）不调 OPM_Reset
                                         //   则 OPM_Write 全部被拒——TL=0x00 能写进去是因为它走
                                         //   reg_data 锁存？不——探针实证 TL PASS 而 KeyOn 无效，
                                         //   说明 ic 只拒部分路径。统一 Init() 保险。
    g_cps1 = this;
    g_m68kAlt = &s_hooks;               // ★ 68K 回调切到 CPS1 总线
    m68k_init();
    m68k_set_cpu_type(1);
    m68k_pulse_reset();
    z80.Reset();                         // ★ R579：Z80 音频核复位
    oki.Reset();                         // ★ R584：OKI 复位（ROM 指针由 harness/LoadZ80ROM 挂）
    opmAccum = 0; opmWr = opmRd = 0; opmTotal = 0;
    memset(opmOut, 0, sizeof(opmOut));
    okiAccum = 0; okiWr = okiRd = 0; okiTotal = 0;
    memset(okiOut, 0, sizeof(okiOut));
    frame = 0;
}

// ================= ★ R583：YM2151（Nuked-OPM）时钟 + 降采样 =================
void CPS1::OpmStep(int clocks)
{
    static const double kClkPerSample = 3579545.0 / (double)kCps1SndRate;   // ≈100.0
    if (__builtin_expect(!opm.written, 0)) {
        opmAccum += (double)clocks;
        while (opmAccum >= kClkPerSample) {
            opmAccum -= kClkPerSample;
            opmOut[opmWr * 2] = 0;
            opmOut[opmWr * 2 + 1] = 0;
            opmWr = (opmWr + 1) & 8191;
            opmTotal++;
        }
        return;
    }
    for (int c = 0; c < clocks; c++) {
        int16_t s = opm.Clock();
        opmAccum += 1.0;
        if (opmAccum >= kClkPerSample) {
            opmAccum -= kClkPerSample;
            opmOut[opmWr * 2] = s;
            opmOut[opmWr * 2 + 1] = s;         // 单声道复制
            opmWr = (opmWr + 1) & 8191;
            opmTotal++;
        }
    }
}

// ================= ★ R584：OKI MSM6295（1MHz 源时钟；ADPCM nibble 流）=================
void CPS1::OkiStep(int clocks)
{
    static const double kClkPerSample = 1000000.0 / (double)kCps1SndRate;   // ≈27.94
    if (__builtin_expect(oki.Status() == 0, 0)) {
        okiAccum += (double)clocks;
        while (okiAccum >= kClkPerSample) {
            okiAccum -= kClkPerSample;
            okiOut[okiWr * 2] = 0;
            okiOut[okiWr * 2 + 1] = 0;
            okiWr = (okiWr + 1) & 8191;
            okiTotal++;
        }
        return;
    }
    for (int c = 0; c < clocks; c++) {
        short pair;
        oki.Clock(&pair);
        okiAccum += 1.0;
        if (okiAccum >= kClkPerSample) {
            okiAccum -= kClkPerSample;
            okiOut[okiWr * 2] = pair;
            okiOut[okiWr * 2 + 1] = pair;
            okiWr = (okiWr + 1) & 8191;
            okiTotal++;
        }
    }
}

// ================= ★ R598：CPS1 存档状态 =================
// 档体：magic/ver + ROM/GFX 尺寸 + 68K 上下文 + 主/GFX RAM + CPS-A + IN1/DIP + Z80 寄存器/RAM + OPM 寄存器镜像。
// 68K 上下文里的宿主指针清零（同 MD 核做法），读档时用本进程当前值填回。
// 不含：OPM 内部状态（本轮明说缺口）。
static const u32 kCpsStateMagic = 0x31535043u;   // 'CPS1'
static const u32 kCpsStateVer = 3u;   // R1371: +4 中断字段 / R1381: +音频重采样相位

template <class T> static void CpsPut(std::vector<u8>& v, const T& x)
{
    const u8* p = (const u8*)&x; v.insert(v.end(), p, p + sizeof(T));
}
static bool CpsGet(const std::vector<u8>& v, size_t& off, void* dst, size_t n)
{
    if (off + n > v.size()) return false;
    memcpy(dst, v.data() + off, n); off += n; return true;
}
template <class T> static bool CpsGetT(const std::vector<u8>& v, size_t& off, T* dst)
{
    return CpsGet(v, off, dst, sizeof(T));
}

bool CPS1::SerializeState(std::vector<u8>& io, bool save)
{
    g_cps1 = this;                                  // Musashi 上下文归属本实例
    const u32 ctxSize = (u32)m68k_context_size();
    if (save) {
        io.clear();
        CpsPut(io, kCpsStateMagic); CpsPut(io, kCpsStateVer);
        CpsPut(io, ctxSize);
        CpsPut(io, (u32)rom.size()); CpsPut(io, (u32)gfxRom.size());
        m68ki_cpu_core ctx{};
        m68k_get_context(&ctx);
        ctx.cyc_instruction = nullptr; ctx.cyc_exception = nullptr;
        ctx.int_ack_callback = nullptr; ctx.bkpt_ack_callback = nullptr;
        ctx.reset_instr_callback = nullptr; ctx.cmpild_instr_callback = nullptr;
        ctx.rte_instr_callback = nullptr; ctx.tas_instr_callback = nullptr;
        ctx.illg_instr_callback = nullptr; ctx.trap_instr_callback = nullptr;
        ctx.pc_changed_callback = nullptr; ctx.set_fc_callback = nullptr;
        ctx.instr_hook_callback = nullptr;
        CpsPut(io, ctx);
        io.insert(io.end(), mainRam, mainRam + sizeof(mainRam));
        io.insert(io.end(), gfxRam, gfxRam + sizeof(gfxRam));
        io.insert(io.end(), (const u8*)cpsA, (const u8*)cpsA + sizeof(cpsA));
        CpsPut(io, in1); CpsPut(io, dip);
        // Z80：只存寄存器子集（结构里有宿主函数指针，不能整块拷）
        CpsPut(io, z80.a); CpsPut(io, z80.f); CpsPut(io, z80.b); CpsPut(io, z80.c);
        CpsPut(io, z80.d); CpsPut(io, z80.e); CpsPut(io, z80.h); CpsPut(io, z80.l);
        CpsPut(io, z80.a_); CpsPut(io, z80.f_); CpsPut(io, z80.b_); CpsPut(io, z80.c_);
        CpsPut(io, z80.d_); CpsPut(io, z80.e_); CpsPut(io, z80.h_); CpsPut(io, z80.l_);
        CpsPut(io, z80.ix); CpsPut(io, z80.iy); CpsPut(io, z80.sp); CpsPut(io, z80.pc);
        CpsPut(io, z80.iff1); CpsPut(io, z80.iff2); CpsPut(io, z80.halted);
        CpsPut(io, z80.im); CpsPut(io, z80.cyc); CpsPut(io, z80.instrCount);
        io.insert(io.end(), z80Ram, z80Ram + sizeof(z80Ram));
        CpsPut(io, soundLatch); CpsPut(io, z80Bank); CpsPut(io, frame);
        io.insert(io.end(), ym2151Regs, ym2151Regs + sizeof(ym2151Regs));
        // ★ R1371：中断状态（R1367 新加，原来漏存 ⇒ 读档后挂起/使能丢失）
        CpsPut(io, irqEnable); CpsPut(io, irqPending);
        CpsPut(io, irqVblankCount); CpsPut(io, irqAckCount);
        // ★ R1381：音频重采样相位（漏存会让读档后音频时序跳变）
        CpsPut(io, opmAccum); CpsPut(io, okiAccum);
        return true;
    }
    size_t off = 0;
    u32 magic = 0, ver = 0, ctxIn = 0, romIn = 0, gfxIn = 0;
    if (!CpsGetT(io, off, &magic) || magic != kCpsStateMagic) return false;
    if (!CpsGetT(io, off, &ver) || ver != kCpsStateVer) return false;
    if (!CpsGetT(io, off, &ctxIn) || ctxIn != ctxSize) return false;
    if (!CpsGetT(io, off, &romIn) || romIn != (u32)rom.size()) return false;
    if (!CpsGetT(io, off, &gfxIn) || gfxIn != (u32)gfxRom.size()) return false;
    m68ki_cpu_core ctx{};
    if (!CpsGet(io, off, &ctx, sizeof(ctx))) return false;
    m68ki_cpu_core live{};
    m68k_get_context(&live);
    if (ctx.cpu_type != live.cpu_type || ctx.address_mask != live.address_mask || ctx.sr_mask != live.sr_mask)
        return false;
    ctx.cyc_instruction = live.cyc_instruction; ctx.cyc_exception = live.cyc_exception;
    ctx.int_ack_callback = live.int_ack_callback; ctx.bkpt_ack_callback = live.bkpt_ack_callback;
    ctx.reset_instr_callback = live.reset_instr_callback; ctx.cmpild_instr_callback = live.cmpild_instr_callback;
    ctx.rte_instr_callback = live.rte_instr_callback; ctx.tas_instr_callback = live.tas_instr_callback;
    ctx.illg_instr_callback = live.illg_instr_callback; ctx.trap_instr_callback = live.trap_instr_callback;
    ctx.pc_changed_callback = live.pc_changed_callback; ctx.set_fc_callback = live.set_fc_callback;
    ctx.instr_hook_callback = live.instr_hook_callback;
    m68k_set_context(&ctx);
    if (!CpsGet(io, off, mainRam, sizeof(mainRam))) return false;
    if (!CpsGet(io, off, gfxRam, sizeof(gfxRam))) return false;
    if (!CpsGet(io, off, cpsA, sizeof(cpsA))) return false;
    if (!CpsGetT(io, off, &in1) || !CpsGetT(io, off, &dip)) return false;
    if (!CpsGetT(io, off, &z80.a) || !CpsGetT(io, off, &z80.f) || !CpsGetT(io, off, &z80.b) || !CpsGetT(io, off, &z80.c)) return false;
    if (!CpsGetT(io, off, &z80.d) || !CpsGetT(io, off, &z80.e) || !CpsGetT(io, off, &z80.h) || !CpsGetT(io, off, &z80.l)) return false;
    if (!CpsGetT(io, off, &z80.a_) || !CpsGetT(io, off, &z80.f_) || !CpsGetT(io, off, &z80.b_) || !CpsGetT(io, off, &z80.c_)) return false;
    if (!CpsGetT(io, off, &z80.d_) || !CpsGetT(io, off, &z80.e_) || !CpsGetT(io, off, &z80.h_) || !CpsGetT(io, off, &z80.l_)) return false;
    if (!CpsGetT(io, off, &z80.ix) || !CpsGetT(io, off, &z80.iy) || !CpsGetT(io, off, &z80.sp) || !CpsGetT(io, off, &z80.pc)) return false;
    if (!CpsGetT(io, off, &z80.iff1) || !CpsGetT(io, off, &z80.iff2) || !CpsGetT(io, off, &z80.halted)) return false;
    if (!CpsGetT(io, off, &z80.im) || !CpsGetT(io, off, &z80.cyc) || !CpsGetT(io, off, &z80.instrCount)) return false;
    if (!CpsGet(io, off, z80Ram, sizeof(z80Ram))) return false;
    if (!CpsGetT(io, off, &soundLatch) || !CpsGetT(io, off, &z80Bank) || !CpsGetT(io, off, &frame)) return false;
    if (!CpsGet(io, off, ym2151Regs, sizeof(ym2151Regs))) return false;
    // ★ R1371：中断状态
    if (!CpsGetT(io, off, &irqEnable) || !CpsGetT(io, off, &irqPending)) return false;
    if (!CpsGetT(io, off, &irqVblankCount) || !CpsGetT(io, off, &irqAckCount)) return false;
    // ★ R1381：音频重采样相位 + 清空音频环（环内容不存，索引归零防脏读）
    if (!CpsGetT(io, off, &opmAccum) || !CpsGetT(io, off, &okiAccum)) return false;
    opmWr = opmRd = 0;
    okiWr = okiRd = 0;
    m68k_set_irq(irqPending ? 1u : 0u);       // 读档后同步 68K 侧挂起
    return true;
}
// ================= 68K 总线（main_map 定案）=================
u8 CPS1::Rd8(u32 a)
{
    return (u8)(Rd16(a & ~1u) >> ((a & 1) ? 0 : 8));   // 大端字节通道（MD 同式）
}
u16 CPS1::Rd16(u32 a)
{
    a &= 0xFFFFFF;
    if (a < 0x400000) { u32 o = a & 0x3FFFFF; return o + 1 < rom.size() ? (u16)((rom[o] << 8) | rom[o + 1]) : 0; }
    if (a >= 0x900000 && a < 0x930000) { u32 o = a - 0x900000; return (u16)((gfxRam[o] << 8) | gfxRam[o + 1]); }
    if (a >= 0xFF0000) { u32 o = a - 0xFF0000; return (u16)((mainRam[o] << 8) | mainRam[o + 1]); }
    // ★ R596：IN1 / DSW / 币控（MAME main_map 0x800000/0x800018/0x800030）
    if (a >= 0x800000 && a < 0x800008) return in1;      // 手柄（低有效；8 字节镜像）
    if (a >= 0x800018 && a < 0x800020) return dip;      // DIP（简化：四组同值）
    if (a >= 0x800030 && a < 0x800038) return 0xFFFF;   // 币控（无币）
    return 0;                            // 其它 IO（CPS-B 等）= 后续轮
}
u32 CPS1::Rd32(u32 a) { return ((u32)Rd16(a) << 16) | Rd16(a + 2); }
void CPS1::Wr8(u32 a, u8 v)
{
    const u16 cur = Rd16(a & ~1u);
    const u16 nv = (a & 1) ? (u16)((cur & 0xFF00u) | v)
                           : (u16)((cur & 0x00FFu) | ((u16)v << 8));
    Wr16(a & ~1u, nv);
}
void CPS1::Wr16(u32 a, u16 v)
{
    a &= 0xFFFFFF;
    if (a >= 0x800100 && a < 0x800140) {           // CPS-A（只写）
        cpsA[(a - 0x800100) >> 1] = v;
        return;
    }
    if (a >= 0x800180 && a < 0x800190) {           // ★ R579：声音锁存（字节 lane 语义同 MAME）
        if (a & 1) soundLatch = (u8)(v >> 8);
        else       soundLatch = (u8)v;
        return;                                     // Z80 NMI 联动 = 后续轮（锁存先通）
    }
    if (a >= 0x900000 && a < 0x930000) {           // GFX RAM
        u32 o = a - 0x900000;
        gfxRam[o] = (u8)(v >> 8); gfxRam[o + 1] = (u8)v;
        return;
    }
    if (a >= 0xFF0000) {                            // 主 RAM
        u32 o = a - 0xFF0000;
        mainRam[o] = (u8)(v >> 8); mainRam[o + 1] = (u8)v;
        return;
    }
}
void CPS1::Wr32(u32 a, u32 v) { Wr16(a, (u16)(v >> 16)); Wr16(a + 2, (u16)v); }

// ================= 调色板（cps1_build_palette 同式，256 项预计算表消除 9,216 次除法）=================
void CPS1::BuildPalette()
{
    static u16 s_r5[16][16], s_g6[16][16], s_b5[16][16];
    static bool s_lutReady = false;
    if (__builtin_expect(!s_lutReady, 0)) {
        for (int br = 0; br < 16; br++) {
            const int bright = 0x0F + (br << 1);
            for (int c = 0; c < 16; c++) {
                const int v = c * 0x11 * bright / 0x2D;
                s_r5[br][c] = (u16)((v >> 3) << 11);
                s_g6[br][c] = (u16)((v >> 2) << 5);
                s_b5[br][c] = (u16)(v >> 3);
            }
        }
        s_lutReady = true;
    }
    // ★ R578 教训：gfxRam 0x30000 非 2 的幂——AND 掩码 0x2FFFF 会抹掉 bit16（0x10000 区全失）
    u32 base = ((u32)cpsA[A_PAL_BASE] * 256u) % 0x30000u;         // 字基×2=字节
    for (int page = 0; page < 6; page++) {
        u32* dst = &pal565[page * 0x200];
        u32 o = (base + (u32)(page * 0x400)) % 0x2FFFEu;
        for (int i = 0; i < 0x200; i++) {
            u16 v = (u16)((gfxRam[o] << 8) | gfxRam[o + 1]);
            const int br = v >> 12;
            dst[i] = (u32)(s_r5[br][(v >> 8) & 0x0F] | s_g6[br][(v >> 4) & 0x0F] | s_b5[br][v & 0x0F]);
            o += 2u;
            if (__builtin_expect(o >= 0x2FFFEu, 0)) o -= 0x2FFFEu;
        }
    }
}

// ================= 图块解码（gfx_layout 定案；4bpp 每字节一平面 bit7=px0）=================
u8 CPS1::TilePix(int layer, u32 code, int px, int py) const
{
    // 图块字节数：L0 8x8=64B、L1 16x16=128B、L2 32x32=512B；行距 8B/8B/16B
    u32 tileBytes = (layer == 0) ? 64u : (layer == 1) ? 128u : 512u;
    u32 base = (code & 0x3FFF) * tileBytes;
    if (base + tileBytes > gfxRom.size()) return 0;
    u32 rowByte = base + (u32)py * (layer == 2 ? 16u : 8u);
    int wordIdx = px >> 3;                                   // 8px 一字；16px=2 字、32px=4 字
    if (layer == 0) wordIdx = (code >> 5) & 1;               // ★ 8x8 gfxset 交替（tile bit5 选行字 0/1）
    // 4 平面 = 字内 4 字节各一平面；像素 bit(7-(px&7))
    u32 c = (u32)(px & 7);
    u8 p0 = gfxRom[rowByte + (u32)wordIdx * 4 + 0];
    u8 p1 = gfxRom[rowByte + (u32)wordIdx * 4 + 1];
    u8 p2 = gfxRom[rowByte + (u32)wordIdx * 4 + 2];
    u8 p3 = gfxRom[rowByte + (u32)wordIdx * 4 + 3];
    return (u8)((((p0 >> (7 - c)) & 1) << 0) | (((p1 >> (7 - c)) & 1) << 1) |
                (((p2 >> (7 - c)) & 1) << 2) | (((p3 >> (7 - c)) & 1) << 3));
}

// ================= 渲染（三层 + 精灵基础）=================
void CPS1::RenderFrame()
{
    BuildPalette();
    // ★ R599：背景色 = 调色板页 0 色 0（未设就是黑），不再固定 memset 0
    { const u16 bg = pal565[0];
      for (int i = 0; i < 384 * 224; i++) fbCps[i] = bg; }
    if (gfxRom.empty()) return;   // R1822: 无图块 ROM 时 TilePix 恒返 0，跳过 3×86016 次无效像素遍历
    const u8* gfxData = gfxRom.data();
    const u32 gfxSz = (u32)gfxRom.size();
    // 层绘制顺序：L3(32x32 最底) → L2(16x16) → L1(8x8 最上)；精灵最上（R578 基础）
    for (int layer = 2; layer >= 0; layer--) {
        static const int kSeg[3] = { 0x20, 0x40, 0x80 };       // 层调色板段基（×16 色）
        const int shift = layer + 3;                           // 8/16/32
        const int ts = 1 << shift;
        const int tmask = ts - 1;
        const u32 tileBytes = (layer == 0) ? 64u : (layer == 1) ? 128u : 512u;
        const u32 rowStride = (layer == 2) ? 16u : 8u;
        const int scx = cpsA[A_SC1_X + layer * 2] & 0x3FF;
        const int scy = cpsA[A_SC1_Y + layer * 2] & 0x3FF;
        u32 sb = (((u32)cpsA[A_SC1_BASE + layer] * 256u) % 0x30000u) & ~0x3FFFu;
        for (int sy = 0; sy < 224; sy++) {
            const int wy = sy + scy;
            const int ty = wy >> shift, fy = wy & tmask;
            const u32 rowOff = (u32)((ty & 63) * 64);
            u16* dstRow = &fbCps[sy * 384];
            int sx = 0;
            while (sx < 384) {
                const int wx = sx + scx;
                const int tx = wx >> shift;
                int fx = wx & tmask;
                int span = ts - fx;
                if (sx + span > 384) span = 384 - sx;

                u32 e = sb + (rowOff + (u32)(tx & 63)) * 4u;
                if (e >= 0x30000u) e %= 0x30000u;
                u16 curCode = (u16)((gfxRam[e] << 8) | gfxRam[e + 1]);
                if (layer == 2) curCode &= 0x3FFF;
                const u32 base = (u32)(curCode & 0x3FFF) * tileBytes;
                if (base + tileBytes <= gfxSz) {
                    const u16 attr = (u16)((gfxRam[e + 2] << 8) | gfxRam[e + 3]);
                    const u32 curPalBase = (u32)((attr & 0x1F) + kSeg[layer]) * 16u;
                    const bool curHfl = ((attr >> 5) & 1) != 0;
                    const bool vfl = ((attr >> 6) & 1) != 0;
                    const int pyf = vfl ? (tmask - fy) : fy;
                    const u32 curRowByte = base + (u32)pyf * rowStride;
                    const u32* palSlice = &pal565[curPalBase & 0xBFFu];
                    const int fixedWord = (layer == 0) ? ((curCode >> 5) & 1) : -1;
                    int rem = span;
                    while (rem > 0) {
                        const int pxf = curHfl ? (tmask - fx) : fx;
                        const int wordIdx = (fixedWord >= 0) ? fixedWord : (pxf >> 3);
                        const u8* gp = gfxData + curRowByte + (u32)wordIdx * 4u;
                        const u8 p0 = gp[0], p1 = gp[1], p2 = gp[2], p3 = gp[3];
                        const int inSub = curHfl ? ((pxf & 7) + 1) : (8 - (pxf & 7));
                        const int run = (rem < inSub) ? rem : inSub;
                        if ((p0 | p1 | p2 | p3) != 0) {
                            int bit = 7 - (pxf & 7);
                            const int stepBit = curHfl ? 1 : -1;
                            for (int k = 0; k < run; k++, bit += stepBit) {
                                const u8 ci = (u8)(((p0 >> bit) & 1u) | (((p1 >> bit) & 1u) << 1)
                                                 | (((p2 >> bit) & 1u) << 2) | (((p3 >> bit) & 1u) << 3));
                                if (ci) dstRow[sx + k] = (u16)palSlice[ci];
                            }
                        }
                        sx += run;
                        fx += run;
                        rem -= run;
                    }
                } else {
                    sx += span;
                }
            }
        }
    }
    // ---- 精灵（OBJ 表 8B/项，0xFF00 表尾）----
    u32 ob = ((u32)cpsA[A_OBJ_BASE] * 256) % 0x30000;
    for (int i = 0; i < 0x800 / 4; i++) {                 // OBJ 0x800 字 = 256 项
        u32 e = (ob + (u32)i * 8) & 0x2FFFF;
        u16 x = (u16)((gfxRam[e] << 8) | gfxRam[e + 1]);
        u16 y = (u16)((gfxRam[e + 2] << 8) | gfxRam[e + 3]);
        u16 code = (u16)((gfxRam[e + 4] << 8) | gfxRam[e + 5]);
        u16 attr = (u16)((gfxRam[e + 6] << 8) | gfxRam[e + 7]);
        if ((attr & 0xFF00) == 0xFF00) break;              // 表尾
        int pal = attr & 0x1F;
        bool hfl = (attr >> 5) & 1, vfl = (attr >> 6) & 1;
        int bw = 1 << ((attr >> 8) & 0xF);                 // X 块尺寸（精灵数）
        int bh = 1 << ((attr >> 12) & 0xF);
        const u32* palSlice = &pal565[(pal * 16) & 0xBFF];
        for (int by = 0; by < bh; by++) {
            const int tileY = (int)y + by * 16;
            if (tileY >= 224 || tileY + 16 <= 0) continue;
            for (int bx = 0; bx < bw; bx++) {
                const int tileX = (int)x + bx * 16;
                if (tileX >= 384 || tileX + 16 <= 0) continue;
                const u32 t = (u32)code + (u32)by * (u32)bw + (u32)bx;
                const u32 tBase = (t & 0x3FFFu) * 128u;
                if (tBase + 128u > gfxSz) continue;
                const int py0 = (tileY < 0) ? -tileY : 0;
                const int py1 = (tileY + 16 > 224) ? (224 - tileY) : 16;
                const int px0 = (tileX < 0) ? -tileX : 0;
                const int px1 = (tileX + 16 > 384) ? (384 - tileX) : 16;
                for (int py = py0; py < py1; py++) {
                    const int pyf = vfl ? (15 - py) : py;
                    const u8* rowG = gfxData + tBase + (u32)pyf * 8u;
                    u16* dstRow = &fbCps[(tileY + py) * 384 + tileX];
                    if ((rowG[0] | rowG[1] | rowG[2] | rowG[3] | rowG[4] | rowG[5] | rowG[6] | rowG[7]) == 0) continue;
                    for (int px = px0; px < px1; px++) {
                        const int pxf = hfl ? (15 - px) : px;
                        const u8* gp = rowG + (u32)(pxf >> 3) * 4u;
                        const u32 bit = 7u - (u32)(pxf & 7);
                        const u8 ci = (u8)(((gp[0] >> bit) & 1u) | (((gp[1] >> bit) & 1u) << 1)
                                         | (((gp[2] >> bit) & 1u) << 2) | (((gp[3] >> bit) & 1u) << 3));
                        if (ci) dstRow[px] = (u16)palSlice[ci];
                    }
                }
            }
        }
    }
}

// ---- Z80 总线回调（文件作用域；RunFrame 注入）----
static u8 _zrd(void* c, u16 a) { return ((CPS1*)c)->Z80Rd(a); }
static void _zwr(void* c, u16 a, u8 v) { ((CPS1*)c)->Z80Wr(a, v); }

// ★ R1367：CPS1 中断（此前完全没有 —— 真机靠 VBlank IRQ 驱动主循环）
void CPS1::IrqTick()
{
    if (!(irqEnable & 1)) return;              // VBlank 未使能
    irqPending |= 1;
    irqVblankCount++;
    m68k_set_irq(1);                           // 级别 1（CPS1 的 VBlank 级）
}

void CPS1::IrqAck()
{
    if (irqPending) irqAckCount++;
    irqPending = 0;
    m68k_set_irq(0);                           // 清 68K 侧挂起
}

void CPS1::RunFrame()
{
    m68k_execute(166000);                 // ≈10MHz/60
    // ★ R579/R583：Z80 音频 @3.579545MHz（约 59659 T/帧）
    //   OPM 时钟在 **Z80 之前**推进（R583 教训：OPM_Write 只锁存、时钟内提交——
    //   Z80 先跑会把本帧寄存器写推迟到帧尾，harness 读不到、音序器时序也错）
    OpmStep(59659);                       // OPM 与 Z80 同钟（YM2151 挂同一晶振）
    OkiStep(1000000 / 60);                // ★ R584：OKI 源时钟 1MHz/60 ≈ 16667
    z80.Rd = _zrd; z80.Wr = _zwr; z80.ctx = this;
    z80.Run(z80.cyc + 59659);
    IrqTick();                            // ★ R1367：VBlank 中断（原来完全没有）
    RenderFrame();
    frame++;
}
