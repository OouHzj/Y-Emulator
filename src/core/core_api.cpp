// ============================================================================
// core_api.cpp —— ★ 第 96 轮：统一核心接口的**五核适配器 + 路由工厂**
//   键位统一位序见 core_api.h 的 KEY_* 枚举（按下=1）；各核按自己的电平/位序换算。
// ============================================================================
#include "core_api.h"
#include "neogeo.h"   // R1292: 第 17 核
#include "cps2.h"     // R1304: 第 18 核
#include "zipfile.h"  // R1304: ReadWholeFileBytes
#include "n64.h"        // ★ 第 159 轮：N64（MIPS III 解释器骨架）
#include "dos.h"        // ★ 第 161 轮：DOS（8086 解释器 + 文本模式）
#include "psx.h"   // R996
#include "psx_gpu.h"   // R1012
#include "psx_spu.h"   // R1028
#include "sms.h"        // ★ R604：SMS/GG（第十三核）
#include "msx.h"        // R1142：MSX1（第十五核）
#include "zx.h"         // R1181：ZX Spectrum（第十六核）

NDS g_nds;
GBA g_gba;
GB  g_gb;
NES g_nes;
MD  g_md;
PCE g_pce;
SS g_ss;         // ★ R573：第十一核（土星）
CPS1 g_cps1;     // ★ R578：第十二核（CPS1 街机）
NeoGeo g_neo;    // R1292：第十七核（NeoGeo，脚手架）
CPS2  g_cps2core; // R1304：第十八核（CPS2，脚手架）
SMS  g_sms;      // ★ R604：第十三核（SMS/GG）
MSX  g_msx;      // R1142：第十五核（MSX1）
ZX   g_zx;       // R1181：第十六核（ZX Spectrum）
WSC g_wsc;      // ★ 第 104 轮：第七核（WonderSwan Color 骨架）
SFC g_sfc;      // ★ 第 106 轮：第八核（SFC / SNES）
NGP g_ngp;      // 自研 Neo Geo Pocket / Color 核心
VB  g_vb;       // 自研 Nintendo Virtual Boy 核心
PSP g_psp;      // 自研 Sony PlayStation Portable 核心

static inline u16 C555to565(u16 v)          // CGB 调色板 555（bit0-4=R，同 GBA 约定）→ RGB565（GB fbC 口径）
{
    u32 r = v & 31, g = (v >> 5) & 31, b = (v >> 10) & 31;
    return (u16)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b);
}

// ================= CPS2（R1304，第 18 核）=================
//   **脚手架核**：加密检测 / 68K / 三层 / 精灵 / QSound / 中断 都有；
//   **没有**真实 CPS-B 寄存器与商业 ROM 验证。`--cps2-status` 会列出缺口。
struct Cps2Core : IEmulatorCore {
    const char* CoreName() const override { return "cps2"; }

    bool LoadROM(const std::string& p, std::string& e) override {
        std::vector<u8> raw;
        if (!ReadWholeFileBytes(p.c_str(), raw) || raw.empty()) {
            e = "CPS2: 打不开 " + p;
            return false;
        }
        if (!g_cps2core.LoadRom(raw, e)) return false;
        g_cps2core.Reset();
        g_cps2core.AttachM68k();
        return true;
    }
    void Reset() override { g_cps2core.Reset(); g_cps2core.AttachM68k(); }

    void RunFrame() override { g_cps2core.RunFrame(); }

    int ScreenWidth()  const override { return 384; }
    int ScreenHeight() const override { return 224; }
    int ScreenCount()  const override { return 1; }
    const u16* GetScreen(int which) const override {   // R1255 契约：越界 nullptr
        return which == 0 ? g_cps2core.fbCps2 : nullptr;
    }
    int SampleRate() const override { return 44100; }

    void SetInput(const InputState& in) override { g_cps2core.keymask = in.keymask; }

    int PopAudio(short* dst, int maxPairs) override {
        if (!dst || maxPairs <= 0) return 0;
        for (int i = 0; i < maxPairs; i++) {
            s32 l = 0, r = 0;
            g_cps2core.QsMix(l, r);
            if (l > 32767) l = 32767; if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; if (r < -32768) r = -32768;
            dst[i * 2] = (short)l;
            dst[i * 2 + 1] = (short)r;
        }
        return maxPairs;
    }

    int  CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }

    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return g_cps2core.Rd8(a); }
    void wr8(u32 a, u8 v) override { g_cps2core.Wr8(a, v); }

    bool SaveState(std::vector<u8>& out) override { return g_cps2core.SaveState(out); }
    bool LoadState(const std::vector<u8>& in) override { return g_cps2core.LoadState(in); }

    double LastFrameMs() const override { return 16.7; }
};
static Cps2Core s_cps2;

// ================= NeoGeo（R1292，第 17 核）=================
//   **脚手架核**：68000 + LSPC 固定/精灵层 + YM2610 立体声 FM/ADPCM + BIOS/IRQ。
//   `--neogeo-status` 会把缺口逐条列出来。
struct NeoGeoCore : IEmulatorCore {
    const char* CoreName() const override { return "neogeo"; }

    bool LoadROM(const std::string& p, std::string& e) override {
        if (!g_neo.LoadCart(p, e)) return false;
        g_neo.Reset();
        g_neo.AttachM68k();          // 68K 回调切到 NeoGeo 总线
        return true;
    }
    void Reset() override { g_neo.Reset(); g_neo.AttachM68k(); }

    void RunFrame() override {
        g_neo.RunFrame();                                    // 68000
        g_neo.RenderFix();                                   // 固定层
        g_neo.RenderSprites(g_neo.fixLine, 320, 256);         // 精灵层
    }

    int ScreenWidth()  const override { return 320; }
    int ScreenHeight() const override { return 256; }        // 含 overscan
    int ScreenCount()  const override { return 1; }
    const u16* GetScreen(int which) const override {         // R1255 契约：越界 nullptr
        return which == 0 ? g_neo.fixLine : nullptr;
    }
    int SampleRate() const override { return 44100; }

    void SetInput(const InputState& in) override { g_neo.keymask = in.keymask; }

    int PopAudio(short* dst, int maxPairs) override {
        if (!dst || maxPairs <= 0) return 0;
        for (int i = 0; i < maxPairs; i++) {
            const s32 adpcm = g_neo.AdpcmAMix() + g_neo.AdpcmBMix();
            s32 fmL = 0, fmR = 0;
            g_neo.FmMixStereo(fmL, fmR);                      // R1780: 真正走 YM2610 立体声混音
            s32 l = adpcm + fmL;
            s32 r = adpcm + fmR;
            if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
            dst[i * 2]     = (short)l;
            dst[i * 2 + 1] = (short)r;
        }
        return maxPairs;
    }

    // 金手指：NeoGeo 目前没有码表
    int  CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }

    // 内存访问（金手指自由文本码用）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return g_neo.Rd8(a); }
    void wr8(u32 a, u8 v) override { g_neo.Wr8(a, v); }

    bool SaveState(std::vector<u8>& out) override { return g_neo.SaveState(out); }
    bool LoadState(const std::vector<u8>& in) override { return g_neo.LoadState(in); }

    double LastFrameMs() const override { return g_neo.lastFrameMs; }
};
static NeoGeoCore s_neogeo;

// R1330c: 探针钩子 —— 让外部测试能装载 usrcheat.dat 并选中游戏
//   （IEmulatorCore 接口本身不暴露"装载数据文件"，那是 UI 层的事）
bool ProbeLoadCheatDat(const char* path, const char* game4)
{
    if (!g_nds.cheat.LoadUsrCheat(path)) return false;
    int idx = g_nds.cheat.FindGame(game4);
    if (idx < 0) return false;
    return g_nds.cheat.SelectGame(idx);
}

// ============ R1330: 金手指接口桥 ============
//   各核都有 `CheatEngine cheat` 成员，但 IEmulatorCore 的 5 个虚函数在适配器里
//   全是空实现 ⇒ 手机端金手指面板永远 0 条。这里统一桥接，一行接一个核。
namespace CheatBridge {

// 已选游戏 + 条目数
inline int Count(const CheatEngine& e)
{
    const CheatGame* g = e.Cur();
    return g ? (int)g->items.size() : 0;
}

inline const CheatItem* Item(const CheatEngine& e, int i)
{
    const CheatGame* g = e.Cur();
    if (!g || i < 0 || i >= (int)g->items.size()) return nullptr;
    return &g->items[i];
}

inline const char* Name(const CheatEngine& e, int i)
{
    const CheatItem* it = Item(e, i);
    return (it && !it->name.empty()) ? it->name.c_str() : "";
}

inline const char* Desc(const CheatEngine& e, int i)
{
    const CheatItem* it = Item(e, i);
    return (it && !it->desc.empty()) ? it->desc.c_str() : "";
}

inline bool Enabled(const CheatEngine& e, int i)
{
    const CheatItem* it = Item(e, i);
    return it ? it->enabled : false;
}

// 切换开关；返回切换后的状态（越界返回 false）
inline bool Toggle(CheatEngine& e, int i, bool on)
{
    const CheatGame* g = e.Cur();
    if (!g || i < 0 || i >= (int)g->items.size()) return false;
    // Cur() 返回 const，但 items 需要改 —— 用非 const 路径
    if (e.curGame < 0 || e.curGame >= (int)e.games.size()) return false;
    e.games[e.curGame].items[i].enabled = on;
    return on;
}

}   // namespace CheatBridge

// ================= NDS =================
struct NdsCore : IEmulatorCore {
    const char* CoreName() const override { return "nds"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_nds.LoadROM(p, e); }
    void Reset() override { g_nds.Reset(); }          // ★ testMode 口径：LoadROM 后必须 Reset
    void RunFrame() override { g_nds.RunFrame(); }
    int ScreenWidth() const override { return 256; }
    int ScreenHeight() const override { return 192; }
    int ScreenCount() const override { return 2; }
    const u16* GetScreen(int which) const override {   // R1255: 越界返回 nullptr
        if (which == 0) return g_nds.screenTop;
        if (which == 1) return g_nds.screenBot;
        return nullptr;
    }
    void SetInput(const InputState& in) override {
        g_nds.SetKeyMask((u16)(0x03FFu & ~in.keymask));  // NDS 按下=0，bit0..9 = A..L
        // bit10=KEY_X -> EXTKEYIN bit0, bit11=KEY_Y -> EXTKEYIN bit1（按下=0，保留 bits2..6=1）
        g_nds.extKeyInput = (u16)(0x007Fu & ~((in.keymask >> 10) & 0x0003u));
        g_nds.SetTouch(in.touching, in.touchX, in.touchY);   // ★ 第 102 轮：--play 触摸注入贯通
    }
    int PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_nds.spuOutRd != g_nds.spuOutWr) {
            dst[n * 2] = g_nds.spuOut[g_nds.spuOutRd * 2];
            dst[n * 2 + 1] = g_nds.spuOut[g_nds.spuOutRd * 2 + 1];
            g_nds.spuOutRd = (g_nds.spuOutRd + 1) % NDS::kSpuOutCap;
            n++;
        }
        return n;
    }
    // R1330: 通用内存访问（自由文本金手指码 `AAAAAA:VV` 依赖它）
    //   之前**完全缺失** ⇒ `--nds-cheat` 报 MemAccessible=false，手机端输入框全废。
    //   cpu=0 是 ARM9（游戏主逻辑）。
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_nds.ReadMem(0, a, 1) & 0xFF); }
    void wr8(u32 a, u8 v) override { g_nds.WriteMem(0, a, v, 1); }
    u16  rd16(u32 a) override { return (u16)(g_nds.ReadMem(0, a, 2) & 0xFFFF); }
    void wr16(u32 a, u16 v) override { g_nds.WriteMem(0, a, v, 2); }

    // R1330: 金手指接出（引擎侧本来就有，之前没暴露给接口）
    int CheatCount() const override { return CheatBridge::Count(g_nds.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_nds.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_nds.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_nds.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_nds.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override;
    bool LoadState(const std::vector<u8>& in) override;
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        if (g_nds.save.empty()) return false;
        out = g_nds.save;
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty() || in.size() > 0x800000 || g_nds.save.empty()) return false;
        g_nds.save = in;  // Match NDS::SaveLoadFile, including saves larger than the default 512 KiB.
        g_nds.saveDirty = false;
        return true;
    }
    void ClearBatteryDirty() override { g_nds.saveDirty = false; }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// ================= GBA =================
struct GbaCore : IEmulatorCore {
    const char* CoreName() const override { return "gba"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_gba.LoadROM(p, e); }
    void Reset() override { }
    void RunFrame() override { g_gba.RunFrame(); }
        // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_gba.Read8(a)); }
    void wr8(u32 a, u8 v) override { g_gba.Write8(a, v); }
    u16  rd16(u32 a) override { return (u16)(g_gba.Read16(a)); }
    void wr16(u32 a, u16 v) override { g_gba.Write16(a, v); }
int ScreenWidth() const override { return 240; }
    int ScreenHeight() const override { return 160; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_gba.fb : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // KEY_* 与 GKEY_* 位序完全一致（0:A 1:B 2:Sel 3:Start 4:Right 5:Left 6:Up 7:Down 8:R 9:L）；
        // g_gba.SetKeys 内部执行 keyInput = 0x3FF & ~mask（传入按下=1 掩码，修复此前双反+位序错乱）
        g_gba.SetKeys((u16)(in.keymask & 0x03FFu));
    }
    int PopAudio(short* dst, int maxPairs) override { return g_gba.snd.PopOut(maxPairs, dst); }
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_gba.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_gba.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_gba.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_gba.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_gba.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_gba.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_gba.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        const size_t cap = std::min(g_gba.BackupCap(), sizeof(g_gba.backupMem));
        if (cap == 0) return false;
        out.assign(g_gba.backupMem, g_gba.backupMem + cap);
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        const size_t cap = std::min(g_gba.BackupCap(), sizeof(g_gba.backupMem));
        if (in.empty() || cap == 0) return false;
        const size_t n = std::min(in.size(), cap);
        std::memcpy(g_gba.backupMem, in.data(), n);
        g_gba.savDirty = false;
        return true;
    }
    void ClearBatteryDirty() override { g_gba.savDirty = false; }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// ================= GB/GBC =================
struct GbCore : IEmulatorCore {
    mutable u16 conv[160 * 144];
    const char* CoreName() const override { return "gb"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_gb.LoadROM(p, e); }
    void Reset() override { }
    void RunFrame() override { g_gb.RunFrame(); }
        // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_gb.Rd((u16)a)); }
    void wr8(u32 a, u8 v) override { g_gb.Wr((u16)a, v); }
    u16  rd16(u32 a) override { return (u16)(g_gb.Rd16((u16)a)); }
    void wr16(u32 a, u16 v) override { g_gb.Wr16((u16)a, v); }
int ScreenWidth() const override { return 160; }
    int ScreenHeight() const override { return 144; }
    const u16* GetScreen(int which) const override {
        if (which != 0) return nullptr;   // R1255: 越界返回 nullptr
        GbConvertFbTo565(g_gb.fbC, conv, 160 * 144, g_gb.cgb);
        return conv;
    }
    void SetInput(const InputState& in) override {
        // P1 方向组(bit4=0): Right/Left/Up/Down；按键组(bit5=0): A/B/Select/Start（按下=0）
        u16 dir = 0, btn = 0;
        if (in.keymask & KEY_RIGHT)  dir |= 1;
        if (in.keymask & KEY_LEFT)   dir |= 2;
        if (in.keymask & KEY_UP)     dir |= 4;
        if (in.keymask & KEY_DOWN)   dir |= 8;
        if (in.keymask & KEY_A)      btn |= 1;
        if (in.keymask & KEY_B)      btn |= 2;
        if (in.keymask & KEY_SELECT) btn |= 4;
        if (in.keymask & KEY_START)  btn |= 8;
        g_gb.keys = (u8)(0x0F & ~dir);
        g_gb.btns = (u8)(0x0F & ~btn);
    }
    int PopAudio(short* dst, int maxPairs) override { return g_gb.snd.PopOut(maxPairs, dst); }
    int SampleRate() const override { return 65536; }     // GB APU 产样基（gb_sound.h 约定 64T/样本）
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_gb.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_gb.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_gb.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_gb.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_gb.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_gb.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_gb.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        out.assign(g_gb.eram, g_gb.eram + sizeof(g_gb.eram));
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty()) return false;
        const size_t n = std::min(in.size(), sizeof(g_gb.eram));
        std::memcpy(g_gb.eram, in.data(), n);
        g_gb.savDirty = false;
        return true;
    }
    void ClearBatteryDirty() override { g_gb.savDirty = false; }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// ================= NES =================
struct NesCore : IEmulatorCore {
    const char* CoreName() const override { return "nes"; }
    bool LoadROM(const std::string& p, std::string& e) override {
        if (!g_nes.LoadROM(p, e)) return false;
        if (g_nes.pc == 0x0000 || g_nes.pc == 0xFFFF) g_nes.ResetAt(0xC000);
        return true;
    }
    void Reset() override {
        g_nes.Reset();
        if (!g_nes.prg.empty() && (g_nes.pc == 0x0000 || g_nes.pc == 0xFFFF)) g_nes.ResetAt(0xC000);
    }
    void RunFrame() override { g_nes.RunFrame(); }
        // R1245: APU 早就在产样（ApuClock 写 apuOut），只缺这一层导出
    int PopAudio(short* dst, int maxPairs) override { return g_nes.PopOut(maxPairs, dst); }
    int SampleRate() const override {
        extern bool NesIsLegacyPpu();
        return NesIsLegacyPpu() ? 32768 : 44100;   // R1892: 真机 NES 精准 44100Hz，旧微考卷保留 32768Hz
    }
    // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_nes.Rd((u16)a)); }
    void wr8(u32 a, u8 v) override { g_nes.Wr((u16)a, v); }
    u16  rd16(u32 a) override { return (u16)(g_nes.Rd16((u16)a)); }
    void wr16(u32 a, u16 v) override { g_nes.Wr16((u16)a, v); }
int ScreenWidth() const override { return 256; }
    int ScreenHeight() const override { return 240; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_nes.fbNes : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // 串行序 A,B,Sel,Start,Up,Down,Left,Right = bit0-7；枚举 R4/L5/U6/D7
        u16 m = in.keymask;
        u8 p = (u8)(m & 0xF);
        p |= (u8)(((m >> 6) & 1) << 4);      // Up
        p |= (u8)(((m >> 7) & 1) << 5);      // Down
        p |= (u8)(((m >> 5) & 1) << 6);      // Left
        p |= (u8)(((m >> 4) & 1) << 7);      // Right
        g_nes.padBits = p;
        {
            // ★ 第 144 轮：玩家 2（$4017）：把 KEY_* 位序换算成 NES 串行序 A,B,Sel,Start,Up,Down,Left,Right
            const u16 m2 = in.keymask2;
            u8 p2 = 0;
            p2 |= (u8)(((m2 >> 0) & 1) << 0);   // A
            p2 |= (u8)(((m2 >> 1) & 1) << 1);   // B
            p2 |= (u8)(((m2 >> 2) & 1) << 2);   // Select
            p2 |= (u8)(((m2 >> 3) & 1) << 3);   // Start
            p2 |= (u8)(((m2 >> 6) & 1) << 4);   // Up
            p2 |= (u8)(((m2 >> 7) & 1) << 5);   // Down
            p2 |= (u8)(((m2 >> 5) & 1) << 6);   // Left
            p2 |= (u8)(((m2 >> 4) & 1) << 7);   // Right
            g_nes.padBits2 = p2;
        }
    }
    // R1331c: 金手指接出（引擎侧本来就有）
    int CheatCount() const override { return CheatBridge::Count(g_nes.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_nes.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_nes.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_nes.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_nes.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_nes.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_nes.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        out.assign(g_nes.prgRam, g_nes.prgRam + sizeof(g_nes.prgRam));
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty()) return false;
        const size_t n = std::min(in.size(), sizeof(g_nes.prgRam));
        std::memcpy(g_nes.prgRam, in.data(), n);
        g_nes.sramDirty = false;
        return true;
    }
    void ClearBatteryDirty() override { g_nes.sramDirty = false; }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// ================= MD =================
struct MdCore : IEmulatorCore {
    const char* CoreName() const override { return "md"; }
    bool LoadROM(const std::string& p, std::string& e) override {
        if (!g_md.LoadROM(p, e)) return false;
        // ★ Musashi 三件套（与考卷路径同口径；缺 m68k_init/set_cpu_type 会段错误）
        m68k_init();
        m68k_set_cpu_type(1);          // M68K_CPU_TYPE_68000（INVALID=0）
        m68k_pulse_reset();
        return true;
    }
    void Reset() override {
        g_md.Reset();
        m68k_init(); m68k_set_cpu_type(1); m68k_pulse_reset();
    }
    void RunFrame() override { g_md.RunFrame(); }
        // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_md.Rd8(a)); }
    void wr8(u32 a, u8 v) override { g_md.Wr8(a, v); }
    u16  rd16(u32 a) override { return (u16)(g_md.Rd16(a)); }
    void wr16(u32 a, u16 v) override { g_md.Wr16(a, v); }
int ScreenWidth() const override { return 320; }
    int ScreenHeight() const override { return 224; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_md.fbMd : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // MD 本地位：0Up 1Down 2Left 3Right 4A 5B 6C 7Start；C 映射自枚举 KEY_X
        u16 m = in.keymask;
        u16 p = 0;      // ★ 第 167 轮：u8 → u16（6 键位在 bit8-11）
        if (m & KEY_UP) p |= 1;
        if (m & KEY_DOWN) p |= 2;
        if (m & KEY_LEFT) p |= 4;
        if (m & KEY_RIGHT) p |= 8;
        if (m & KEY_A) p |= 0x10;
        if (m & KEY_B) p |= 0x20;
        if (m & KEY_X) p |= 0x40;      // C
        if (m & KEY_START) p |= 0x80;
        // ★ 第 167 轮：6 键手柄（第 2/3 页用）
        if (m & KEY_L) p |= 0x0200;      // Z
        if (m & KEY_Y) p |= 0x0800;      // Y
        if (m & KEY_X) p |= 0x0400;      // X（同时仍给 3 键的 C，见上面的 0x40）
        if (m & KEY_R) p |= 0x0100;      // MODE
        g_md.mdPad = p;
        {
            // ★ 第 144 轮：玩家 2（MD 端口 1）
            const u16 m2 = in.keymask2;
            u8 p2 = 0;
            if (m2 & KEY_UP) p2 |= 0x01;
            if (m2 & KEY_DOWN) p2 |= 0x02;
            if (m2 & KEY_LEFT) p2 |= 0x04;
            if (m2 & KEY_RIGHT) p2 |= 0x08;
            if (m2 & KEY_A) p2 |= 0x10;
            if (m2 & KEY_B) p2 |= 0x20;
            if (m2 & KEY_X) p2 |= 0x40;
            if (m2 & KEY_START) p2 |= 0x80;
            g_md.mdPad2 = p2;
        }
    }
    int PopAudio(short* dst, int maxPairs) override { return g_md.snd.PopOut(maxPairs, dst); }
    int SampleRate() const override { return 35795; }     // MD 音源环（Z80 时钟/100）
    // R1331c: 金手指接出（引擎侧本来就有）
    int CheatCount() const override { return CheatBridge::Count(g_md.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_md.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_md.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_md.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_md.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_md.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_md.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        out.assign(g_md.sram, g_md.sram + sizeof(g_md.sram));
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty()) return false;
        const size_t n = std::min(in.size(), sizeof(g_md.sram));
        std::memcpy(g_md.sram, in.data(), n);
        return true;
    }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// R1328h: 存档诊断 —— Android 上 fprintf(stderr) 不进 logcat，必须用 __android_log_print
#ifdef __ANDROID__
#include <android/log.h>
#define NDS_STATE_LOG(...) __android_log_print(ANDROID_LOG_INFO, "YCore", __VA_ARGS__)
#else
#define NDS_STATE_LOG(...) do { fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } while (0)
#endif

// R1328e: JNI 通过 nativeSetStateDir 设置的存档目录（空串 = 未设置）。
//   桌面端没有 JNI，用弱定义返回空串；Android 的 JNI 强符号会覆盖它。
extern "C" __attribute__((weak)) const char* NdsStateDir() { return ""; }
// ---- NDS 即时存档经临时文件中转（nds_state 为文件 API）----
//   R1328c: 原来用相对路径 "hmds_tmp_state.bin" ⇒ Android 上 cwd=/ 只读，
//   fopen 必失败，Java 侧看到"核未提供 SaveState"（真机存档全废）。
//   改用 tmpfile()：标准库自己选可写的临时目录，进程退出自动清理。
#include <cstdio>
bool NdsCore::SaveState(std::vector<u8>& out)
{
    return g_nds.SaveStateMem(out);
}
bool NdsCore::LoadState(const std::vector<u8>& in)
{
    return g_nds.LoadStateMem(in);
}

// ================= PCE（★ 第 101 轮：CPU 考卷就绪，VDC 渲染 R102）=================
struct PceCore : IEmulatorCore {
    mutable u16 black[256 * 224] = {};
    const char* CoreName() const override { return "pce"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_pce.LoadROM(p, e); }
    void Reset() override { g_pce.Reset(); }
    void RunFrame() override { g_pce.RunFrame(); }
        // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_pce.Rd((u16)a)); }
    void wr8(u32 a, u8 v) override { g_pce.Wr((u16)a, v); }
    u16  rd16(u32 a) override { return (u16)(g_pce.Rd16(a)); }
    void wr16(u32 a, u16 v) override { g_pce.Wr((u16)a, (u8)(v & 0xFF)); g_pce.Wr((u16)(a + 1), (u8)(v >> 8)); }
int ScreenWidth() const override { return 256; }
    int ScreenHeight() const override { return 224; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_pce.fbPce : nullptr;   // R1255: 越界返回 nullptr
    }   // ★ VDC 渲染接通（R102b）
    void SetInput(const InputState& in) override { g_pce.padState = in.keymask; }   // ★ 第 145 轮：PCE 手柄
    int PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_pce.psgRd != g_pce.psgWr) {
            dst[n * 2] = g_pce.psgOut[g_pce.psgRd * 2];
            dst[n * 2 + 1] = g_pce.psgOut[g_pce.psgRd * 2 + 1];
            g_pce.psgRd = (g_pce.psgRd + 1) & 8191;
            n++;
        }
        return n;
    }
    int SampleRate() const override { return g_pce.kPsgRate; }   // ★ 第 102c 轮：35795 Hz
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_pce.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_pce.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_pce.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_pce.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_pce.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_pce.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_pce.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        out.assign(g_pce.sram, g_pce.sram + sizeof(g_pce.sram));
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty()) return false;
        const size_t n = std::min(in.size(), sizeof(g_pce.sram));
        std::memcpy(g_pce.sram, in.data(), n);
        return true;
    }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// ================= WSC（★ 第 104 轮：骨架——R104b 接 CPU/PPU）=================
struct WscCore : IEmulatorCore {
    const char* CoreName() const override { return "wsc"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_wsc.LoadROM(p, e); }
    void Reset() override { g_wsc.Reset(); }
    void RunFrame() override { g_wsc.RunFrame(); }
        // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_wsc.Rd20(a)); }
    void wr8(u32 a, u8 v) override { g_wsc.Wr20(a, v); }
    u16  rd16(u32 a) override { return (u16)(g_wsc.Rd20(a) | (g_wsc.Rd20(a + 1) << 8)); }
    void wr16(u32 a, u16 v) override { g_wsc.Wr20(a, (u8)(v & 0xFF)); g_wsc.Wr20(a + 1, (u8)(v >> 8)); }
// ★ R1353：按 $60 bit0 动态返回（竖屏 144×224）
    int ScreenWidth() const override { return g_wsc.OutW(); }
    int ScreenHeight() const override { return g_wsc.OutH(); }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_wsc.fbWsc : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // R1877: 真正接通 WSC $B5 正逻辑扫描矩阵（X1..X4 横屏方向 / Y1..Y4 副方向 / Start=bit1 A=bit2 B=bit3）
        const u16 m = in.keymask;
        u8 x = 0, y = 0, b = 0;
        if (m & KEY_UP)    x |= 0x01u;
        if (m & KEY_RIGHT) x |= 0x02u;
        if (m & KEY_DOWN)  x |= 0x04u;
        if (m & KEY_LEFT)  x |= 0x08u;
        if (m & KEY_X)     y |= 0x01u;
        if (m & KEY_R)     y |= 0x02u;
        if (m & KEY_Y)     y |= 0x04u;
        if (m & KEY_L)     y |= 0x08u;
        if (m & KEY_START) b |= 0x02u;
        if (m & KEY_A)     b |= 0x04u;
        if (m & KEY_B)     b |= 0x08u;
        g_wsc.keyCursorH = x;
        g_wsc.keyCursorV = y;
        g_wsc.keyButtons = b;
    }
    int PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_wsc.sndRd != g_wsc.sndWr) {
            dst[n * 2] = g_wsc.sndOut[g_wsc.sndRd * 2];
            dst[n * 2 + 1] = g_wsc.sndOut[g_wsc.sndRd * 2 + 1];
            g_wsc.sndRd = (g_wsc.sndRd + 1) & 8191;
            n++;
        }
        return n;
    }
    int SampleRate() const override { return g_wsc.kSndRate; }   // ★ 第 105 轮：35795 Hz
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_wsc.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_wsc.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_wsc.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_wsc.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_wsc.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_wsc.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_wsc.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        out.assign(g_wsc.sram, g_wsc.sram + sizeof(g_wsc.sram));
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty()) return false;
        const size_t n = std::min(in.size(), sizeof(g_wsc.sram));
        std::memcpy(g_wsc.sram, in.data(), n);
        return true;
    }
    double LastFrameMs() const override { return 1000.0 / 75.0; }
};

// ================= SFC（★ 第 106 轮：CPU + PPU + DMA + 手柄）=================
struct SfcCore : IEmulatorCore {
    const char* CoreName() const override { return "sfc"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_sfc.LoadROM(p, e); }
    void Reset() override { g_sfc.Reset(/*preserveSram=*/true); }
    void RunFrame() override { g_sfc.RunFrame(); }
    // ★ 第 400 轮：Mode 5/6 时输出 512 宽（hi-res 第一步：宽度与缓冲；子像素在 R401）
        // R1256: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_sfc.Rd(a)); }
    void wr8(u32 a, u8 v) override { g_sfc.Wr(a, v); }
    u16  rd16(u32 a) override { return g_sfc.RdWide(a, true); }
    void wr16(u32 a, u16 v) override { g_sfc.WrWide(a, v, true); }
int ScreenWidth() const override { return g_sfc.OutWidth(); }
    int ScreenHeight() const override { return g_sfc.OutHeight(); }      // ★ 第 402 轮：隔行 448
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_sfc.CurrentFbEx() : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // R1877: 修正为 SNES 真机硬件 $4218(LOW)/$4219(HIGH) 标准 16 位位序（与 P2 及 D13/D14 完全一致）：
        //   $4219 高字节: 15=B 14=Y 13=Select 12=Start 11=Up 10=Down 9=Left 8=Right
        //   $4218 低字节:  7=A  6=X  5=L       4=R
        const u16 m = in.keymask;
        u16 p = 0;
        if (m & KEY_B)      p |= 1 << 15;
        if (m & KEY_Y)      p |= 1 << 14;
        if (m & KEY_SELECT) p |= 1 << 13;
        if (m & KEY_START)  p |= 1 << 12;
        if (m & KEY_UP)     p |= 1 << 11;
        if (m & KEY_DOWN)   p |= 1 << 10;
        if (m & KEY_LEFT)   p |= 1 << 9;
        if (m & KEY_RIGHT)  p |= 1 << 8;
        if (m & KEY_A)      p |= 1 << 7;
        if (m & KEY_X)      p |= 1 << 6;
        if (m & KEY_L)      p |= 1 << 5;
        if (m & KEY_R)      p |= 1 << 4;
        g_sfc.padState = p;
        {
            // ★ 第 144 轮：玩家 2（掩码口径与 P1 相同，位序用 joy2）
            const u16 m2 = in.keymask2;
            u16 p2 = 0;
            if (m2 & KEY_B) p2 |= 1 << 15;
            if (m2 & KEY_Y) p2 |= 1 << 14;
            if (m2 & KEY_SELECT) p2 |= 1 << 13;
            if (m2 & KEY_START) p2 |= 1 << 12;
            if (m2 & KEY_UP) p2 |= 1 << 11;
            if (m2 & KEY_DOWN) p2 |= 1 << 10;
            if (m2 & KEY_LEFT) p2 |= 1 << 9;
            if (m2 & KEY_RIGHT) p2 |= 1 << 8;
            if (m2 & KEY_A) p2 |= 1 << 7;
            if (m2 & KEY_X) p2 |= 1 << 6;
            if (m2 & KEY_L) p2 |= 1 << 5;
            if (m2 & KEY_R) p2 |= 1 << 4;
            g_sfc.padState2 = p2;
            g_sfc.joy2 = p2;
        }
    }
    int SampleRate() const override { return SPC700::kSampleRate; }   // ★ 第 109 轮：S-DSP 32kHz
    int PopAudio(short* dst, int maxPairs) override { return g_sfc.apu.PopAudio(dst, maxPairs); }
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_sfc.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_sfc.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_sfc.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_sfc.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_sfc.cheat, i, on); }
    // ★ 第 118 轮：即时存档接通（此前与其它核不一致，这里返回 false）
    bool SaveState(std::vector<u8>& out) override { return g_sfc.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override {
        std::vector<u8> tmp = in;
        return g_sfc.SerializeState(tmp, false);
    }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        out.assign(g_sfc.sram, g_sfc.sram + sizeof(g_sfc.sram));
        return true;
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        if (in.empty()) return false;
        const size_t n = std::min(in.size(), sizeof(g_sfc.sram));
        std::memcpy(g_sfc.sram, in.data(), n);
        return true;
    }
    double LastFrameMs() const override { return 1000.0 / 60.0988; }
};

// ================= SS（★ R573：土星——SH-2 主核 + Mednafen 定案总线；VDP=后续轮）=================
struct SsCore : IEmulatorCore {
    const char* CoreName() const override { return "ss"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_ss.LoadROM(p, e); }
    void Reset() override { g_ss.Reset(); }
    void RunFrame() override { g_ss.RunFrame(); }
        // R1260: 通用内存访问
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_ss.Rd8(a)); }
    void wr8(u32 a, u8 v) override { g_ss.Wr8(a, v); }
    u16  rd16(u32 a) override { return (u16)(g_ss.Rd16(a)); }
    void wr16(u32 a, u16 v) override { g_ss.Wr16(a, v); }
int ScreenWidth() const override { return 320; }
    int ScreenHeight() const override { return 224; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_ss.fbSs : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // ★ R595 / R1868：映射到 SS 内部 pad 布局（接入 SMPC INTBACK 12 键完整映射）
        u16 p = 0;
        const u16 k = in.keymask;
        if (k & KEY_UP)     p |= 1u << 0;
        if (k & KEY_DOWN)   p |= 1u << 1;
        if (k & KEY_LEFT)   p |= 1u << 2;
        if (k & KEY_RIGHT)  p |= 1u << 3;
        if (k & KEY_A)      p |= 1u << 4;
        if (k & KEY_B)      p |= 1u << 5;
        if (k & KEY_SELECT) p |= 1u << 6;   // R1868: SELECT -> 土星 C 键
        if (k & KEY_START)  p |= 1u << 7;
        if (k & KEY_X)      p |= 1u << 8;
        if (k & KEY_Y)      p |= 1u << 9;
        if (k & KEY_L)      p |= 1u << 11;
        if (k & KEY_R)      p |= 1u << 12;
        g_ss.SetPad(p);
    }
    int SampleRate() const override { return 35795; }   // R1868: SCSP 输出环实际降采样率
    int PopAudio(short* dst, int maxPairs) override {
        if (!dst || maxPairs <= 0) return 0;
        int n = 0;
        while (n < maxPairs && g_ss.scspRd != g_ss.scspWr) {
            dst[n * 2]     = g_ss.scspOut[g_ss.scspRd * 2];
            dst[n * 2 + 1] = g_ss.scspOut[g_ss.scspRd * 2 + 1];
            g_ss.scspRd = (g_ss.scspRd + 1) & 8191;
            n++;
        }
        return n;
    }
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_ss.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_ss.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_ss.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_ss.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_ss.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_ss.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_ss.SerializeState(t, false); }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};

// ================= SMS / GG（★ R604：Z80 + VDP Mode 4）=================
struct SmsCore : IEmulatorCore {
    const char* CoreName() const override { return "sms"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_sms.LoadROM(p, e); }
    void Reset() override { g_sms.Reset(); }
    void RunFrame() override { g_sms.RunFrame(); }
        // R1260: 通用内存访问
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_sms.Rd((u16)a)); }
    void wr8(u32 a, u8 v) override { g_sms.Wr((u16)a, v); }
int ScreenWidth() const override { return g_sms.gg ? 160 : 256; }
    int ScreenHeight() const override { return g_sms.gg ? 144 : 192; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_sms.gg ? g_sms.fbGg : g_sms.fbSms : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // R1880: 完整接通 SMS/GG 1P/2P 低有效端口($DC/$DD) + GG START($00 bit7) / SMS PAUSE(NMI)
        //   $DC: bit0-5 = P1 Up/Down/Left/Right/B1/B2, bit6 = P2 Up, bit7 = P2 Down
        //   $DD: bit0-3 = P2 Left/Right/B1/B2
        u8 p1 = 0xFF, p2 = 0xFF;
        const u16 k = in.keymask;
        if (k & KEY_UP)    p1 &= ~(u8)0x01;
        if (k & KEY_DOWN)  p1 &= ~(u8)0x02;
        if (k & KEY_LEFT)  p1 &= ~(u8)0x04;
        if (k & KEY_RIGHT) p1 &= ~(u8)0x08;
        if (k & KEY_A)     p1 &= ~(u8)0x10;
        if (k & KEY_B)     p1 &= ~(u8)0x20;
        const u16 k2 = in.keymask2;
        if (k2 & KEY_UP)    p1 &= ~(u8)0x40;
        if (k2 & KEY_DOWN)  p1 &= ~(u8)0x80;
        if (k2 & KEY_LEFT)  p2 &= ~(u8)0x01;
        if (k2 & KEY_RIGHT) p2 &= ~(u8)0x02;
        if (k2 & KEY_A)     p2 &= ~(u8)0x04;
        if (k2 & KEY_B)     p2 &= ~(u8)0x08;
        g_sms.SetPad(p1, p2);
        extern void SmsSetStartButton(bool down);
        SmsSetStartButton((k & KEY_START) != 0);
    }
    int PopAudio(short* dst, int maxPairs) override {
        // ★ R606：PSG 输出环
        int n = 0;
        while (n < maxPairs && g_sms.psgRd != g_sms.psgWr) {
            dst[n * 2] = g_sms.psgRing[g_sms.psgRd * 2];
            dst[n * 2 + 1] = g_sms.psgRing[g_sms.psgRd * 2 + 1];
            g_sms.psgRd = (g_sms.psgRd + 1) & 8191;
            n++;
        }
        return n;
    }
    int SampleRate() const override { return SMS::kSmsSndRate; }
    // R1331b: 本核引擎无 CheatEngine 成员 ⇒ 保持空实现（不是缺陷）
    int CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }
    bool SaveState(std::vector<u8>& out) override { return g_sms.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_sms.SerializeState(t, false); }
    double LastFrameMs() const override { return 1000.0 / 59.92; }
};

// ================= ZX Spectrum（R1181：Z80 + ULA 位图）=================
struct ZxCore : IEmulatorCore {
    std::string lastPath_;
    bool justLoadedSnap_ = false;
    static bool IsSnapPath(const std::string& p) {
        if (p.size() < 4) return false;
        std::string ext = p.substr(p.size() - 4);
        for (auto& ch : ext) ch = (char)tolower((unsigned char)ch);
        return ext == ".z80" || ext == ".sna" || ext == ".tap";
    }
    const char* CoreName() const override { return "zx"; }
    bool LoadROM(const std::string& p, std::string& e) override {
        lastPath_ = p;
        const bool ok = g_zx.LoadROM(p, e);
        justLoadedSnap_ = ok && IsSnapPath(p);
        return ok;
    }
    void Reset() override {
        // R1882: 防止 engine::Load 紧跟 LoadROM 调 Reset() 将刚载入的 .z80/.sna/.tap 快照整片清零；
        //   玩家后续手动重置游戏时重新加载快照而非清零 RAM。
        if (justLoadedSnap_) { justLoadedSnap_ = false; return; }
        if (!lastPath_.empty() && IsSnapPath(lastPath_)) {
            std::string dummy;
            if (g_zx.LoadROM(lastPath_, dummy)) return;
        }
        g_zx.Reset();
    }
    void RunFrame() override { g_zx.RunFrame(); }
        // R1260: 通用内存访问
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_zx.Rd((u16)a)); }
    void wr8(u32 a, u8 v) override { g_zx.Wr((u16)a, v); }
int ScreenWidth() const override { return ZX::kW; }
    int ScreenHeight() const override { return ZX::kH; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_zx.fb : nullptr;   // R1255: 越界返回 nullptr
    }
    u8 asciiKb_[8] = {};   // R1820: 折叠键盘按住状态（与手柄 SetKeys 合并，不修改 ZX 序列化结构）
    void SetInput(const InputState& in) override {
        g_zx.SetKeys(in.keymask);
        for (int r = 0; r < 8; r++) g_zx.kbMatrix[r] |= asciiKb_[r];
    }
    bool SendAsciiKey(uint8_t ascii, bool down) override {
        int row = -1, bit = -1;
        const char ch = (ascii >= 'a' && ascii <= 'z') ? (char)(ascii - 'a' + 'A') : (char)ascii;
        switch (ch) {
            case 'Z': row = 0; bit = 1; break; case 'X': row = 0; bit = 2; break;
            case 'C': row = 0; bit = 3; break; case 'V': row = 0; bit = 4; break;
            case 'A': row = 1; bit = 0; break; case 'S': row = 1; bit = 1; break;
            case 'D': row = 1; bit = 2; break; case 'F': row = 1; bit = 3; break; case 'G': row = 1; bit = 4; break;
            case 'Q': row = 2; bit = 0; break; case 'W': row = 2; bit = 1; break;
            case 'E': row = 2; bit = 2; break; case 'R': row = 2; bit = 3; break; case 'T': row = 2; bit = 4; break;
            case '1': row = 3; bit = 0; break; case '2': row = 3; bit = 1; break;
            case '3': row = 3; bit = 2; break; case '4': row = 3; bit = 3; break; case '5': row = 3; bit = 4; break;
            case '0': row = 4; bit = 0; break; case '9': row = 4; bit = 1; break;
            case '8': row = 4; bit = 2; break; case '7': row = 4; bit = 3; break; case '6': row = 4; bit = 4; break;
            case 'P': row = 5; bit = 0; break; case 'O': row = 5; bit = 1; break;
            case 'I': row = 5; bit = 2; break; case 'U': row = 5; bit = 3; break; case 'Y': row = 5; bit = 4; break;
            case '\r': row = 6; bit = 0; break; case 'L': row = 6; bit = 1; break;
            case 'K': row = 6; bit = 2; break; case 'J': row = 6; bit = 3; break; case 'H': row = 6; bit = 4; break;
            case ' ': row = 7; bit = 0; break; case 'M': row = 7; bit = 2; break;
            case 'N': row = 7; bit = 3; break; case 'B': row = 7; bit = 4; break;
            default: break;
        }
        if (row < 0) return false;
        if (down) asciiKb_[row] |= (u8)(1u << bit);
        else      asciiKb_[row] &= (u8)~(1u << bit);
        return true;
    }
    int PopAudio(short* dst, int maxPairs) override {     // R1207
        int n = 0;
        while (n < maxPairs && g_zx.ayRd != g_zx.ayWr) {
            dst[n * 2] = g_zx.ayRing[g_zx.ayRd * 2];
            dst[n * 2 + 1] = g_zx.ayRing[g_zx.ayRd * 2 + 1];
            g_zx.ayRd = (g_zx.ayRd + 1) & 4095;
            n++;
        }
        return n;
    }
    int SampleRate() const override { return ZX::kAyRate; }
    int CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override {}
    bool SaveState(std::vector<u8>& out) override { return g_zx.SaveState(out); }
    bool LoadState(const std::vector<u8>& in) override { return g_zx.LoadState(in); }
    double LastFrameMs() const override { return 1000.0 / 50.0; }
};
static ZxCore s_zxCore;

// ================= MSX1（R1142：Z80 + TMS9918 文本模式）=================
struct MsxCore : IEmulatorCore {
    const char* CoreName() const override { return "msx"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_msx.LoadROM(p, e); }
    void Reset() override { g_msx.Reset(); }
    void RunFrame() override { g_msx.RunFrame(); }
        // R1260: 通用内存访问
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_msx.Rd((u16)a)); }
    void wr8(u32 a, u8 v) override { g_msx.Wr((u16)a, v); }
int ScreenWidth() const override { return MSX::kW; }
    int ScreenHeight() const override { return MSX::kH; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_msx.fb : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override { g_msx.SetPad(in.keymask); }
    bool SendAsciiKey(uint8_t ascii, bool down) override {
        // MSX 国际版标准键盘矩阵（低有效：0=按下 1=松开）
        int row = -1, bit = -1;
        const char ch = (ascii >= 'a' && ascii <= 'z') ? (char)(ascii - 'a' + 'A') : (char)ascii;
        if (ch >= '0' && ch <= '7') { row = 0; bit = ch - '0'; }
        else if (ch == '8' || ch == '9') { row = 1; bit = ch - '8'; }
        else if (ch >= 'A' && ch <= 'E') { row = 2; bit = 6 + (ch - 'A'); if (bit >= 8) { row = 3; bit -= 8; } }
        else if (ch >= 'F' && ch <= 'M') { row = 3; bit = (ch - 'F') + 3; if (bit >= 8) { row = 4; bit -= 8; } }
        else if (ch >= 'N' && ch <= 'U') { row = 4; bit = (ch - 'N') + 3; if (bit >= 8) { row = 5; bit -= 8; } }
        else if (ch >= 'V' && ch <= 'Z') { row = 5; bit = (ch - 'V') + 3; }
        else if (ascii == 0x1B) { row = 7; bit = 2; }   // ESC
        else if (ascii == 0x08) { row = 7; bit = 5; }   // BS
        else if (ascii == 0x0D) { row = 7; bit = 7; }   // RETURN
        else if (ascii == ' ')  { row = 8; bit = 0; }   // SPACE
        else if (ascii == 0x83) { row = 8; bit = 4; }   // LEFT
        else if (ascii == 0x81) { row = 8; bit = 5; }   // UP
        else if (ascii == 0x82) { row = 8; bit = 6; }   // DOWN
        else if (ascii == 0x84) { row = 8; bit = 7; }   // RIGHT
        if (row < 0 || row >= 11 || bit < 0 || bit >= 8) return false;
        if (down) g_msx.kbMatrix[row] &= (u8)~(1u << bit);
        else      g_msx.kbMatrix[row] |= (u8)(1u << bit);
        return true;
    }
    int PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_msx.psgRd != g_msx.psgWr) {
            dst[n * 2] = g_msx.psgRing[g_msx.psgRd * 2];
            dst[n * 2 + 1] = g_msx.psgRing[g_msx.psgRd * 2 + 1];
            g_msx.psgRd = (g_msx.psgRd + 1) & 4095;
            n++;
        }
        return n;
    }
    int SampleRate() const override { return MSX::kPsgRate; }
    int CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override {}
    bool SaveState(std::vector<u8>& out) override { return g_msx.SaveState(out); }
    bool LoadState(const std::vector<u8>& in) override { return g_msx.LoadState(in); }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};
static MsxCore s_msx;     // R1142：第十五核


// ================= PS1（R996：R3000A CPU，GPU/GTE 未实现）=================
struct PsxCore : IEmulatorCore {
    const char* CoreName() const override { return "psx"; }
    // R1032 / R1866: .iso/.cue/.bin(非 PS-X EXE) 当作光盘镜像，其余按 PS-EXE 装
    bool LoadROM(const std::string& p, std::string& e) override {
        auto hasExt = [&](const char* ext) {
            const size_t el = strlen(ext);
            if (p.size() < el) return false;
            for (size_t i = 0; i < el; ++i) {
                char a = p[p.size() - el + i], b = ext[i];
                if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
                if (a != b) return false;
            }
            return true;
        };
        if (hasExt(".iso") || hasExt(".cue")) return g_psx.LoadCdImage(p.c_str(), e);
        if (hasExt(".bin")) {
            char magic[8] = {};
            if (FILE* f = FileOpenUTF8(p.c_str(), "rb")) {
                const size_t n = fread(magic, 1, 8, f);
                fclose(f);
                if (n == 8 && memcmp(magic, "PS-X EXE", 8) == 0) return g_psx.LoadExe(p.c_str(), e);
            }
            return g_psx.LoadCdImage(p.c_str(), e);
        }
        return g_psx.LoadExe(p.c_str(), e);
    }
    void Reset() override { g_psx.Reset(); g_psx.RestoreBootState(); }
    // R1024 / R1866: 提升单帧预算至 120,000 条指令以流畅驱动光盘与真实 PS-X EXE 游戏循环
    int frameBudget = 120000;
    void RunFrame() override {
        g_psx.RunFrameSteps(frameBudget);
    }
        // R1260: 通用内存访问
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)((u8)(g_psx.Rd(a & ~3u) >> ((a & 3u) * 8))); }
    void wr8(u32 a, u8 v) override {
        const u32 sh = (a & 3u) * 8u;
        const u32 cur = g_psx.Rd(a & ~3u);
        g_psx.Wr(a & ~3u, (cur & ~(0xFFu << sh)) | ((u32)v << sh));
    }
int ScreenWidth() const override { return 320; }
    int ScreenHeight() const override { return 240; }
    const u16* GetScreen(int which) const override {
        if (which != 0) return nullptr;
        if (PsxGetGpuScale() == 2) PsxSyncHiResTo1x();
        return g_gpu.fb;
    }   // R1012: 真正渲染的输出
    int ScreenCount() const override { return 1; }
    int SampleRate() const override { return 44100; }
    void SetInput(const InputState& in) override {
        // R1866: 将统一 KEY_* 位序精确映射到 Psx::SetPad() 12 键位序（修复原直接透传错位）
        u16 pm = 0;
        if (in.keymask & KEY_START)  pm |= 0x0001u;
        if (in.keymask & KEY_SELECT) pm |= 0x0002u;
        if (in.keymask & KEY_UP)     pm |= 0x0004u;
        if (in.keymask & KEY_RIGHT)  pm |= 0x0008u;
        if (in.keymask & KEY_DOWN)   pm |= 0x0010u;
        if (in.keymask & KEY_LEFT)   pm |= 0x0020u;
        if (in.keymask & KEY_A)      pm |= 0x0040u;   // CROSS
        if (in.keymask & KEY_B)      pm |= 0x0080u;   // CIRCLE
        if (in.keymask & KEY_X)      pm |= 0x0100u;   // TRIANGLE
        if (in.keymask & KEY_Y)      pm |= 0x0200u;   // SQUARE
        if (in.keymask & KEY_R)      pm |= 0x0400u;   // R1
        if (in.keymask & KEY_L)      pm |= 0x0800u;   // L1
        g_psx.SetPad(pm);
    }
    int  PopAudio(short* dst, int maxPairs) override { g_spu.Render(dst, maxPairs); return maxPairs; }   // R1028
    int  CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }
    // R1240: 原来这里硬返回 false，于是"PS1 不支持存档"。其实 Psx 侧早就实现好了
    //（R1059 的全量存档：CPU + 2MB RAM + GPU 帧缓冲 + 24 路声部 + 512KB 声音 RAM）。
    bool SaveState(std::vector<u8>& out) override {
        return g_psx.SaveFullState(out) > 0;
    }
    bool LoadState(const std::vector<u8>& in) override {
        return g_psx.LoadFullState(in);
    }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override {
        Psx::MemCardExport(out);
        return !out.empty();
    }
    bool ImportBattery(const std::vector<u8>& in) override {
        return Psx::MemCardImport(in);
    }
    void ClearBatteryDirty() override { Psx::MemCardClearDirty(); }
    double LastFrameMs() const override { return 1000.0 / 60.0; }
};
static PsxCore s_psx;
// ================= CPS1（★ R578：街机——Musashi 复用 + CPS-A；Z80/YM2151 = R579）=================
struct Cps1Core : IEmulatorCore {
    const char* CoreName() const override { return "cps1"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_cps1.LoadROM(p, e); }
    void Reset() override { g_cps1.Reset(); }
    void RunFrame() override { g_cps1.RunFrame(); }
        // R1260: 通用内存访问
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return (u8)(g_cps1.Rd8(a)); }
    void wr8(u32 a, u8 v) override { g_cps1.Wr8(a, v); }
    u16  rd16(u32 a) override { return (u16)(g_cps1.Rd16(a)); }
    void wr16(u32 a, u16 v) override { g_cps1.Wr16(a, v); }
int ScreenWidth() const override { return 384; }
    int ScreenHeight() const override { return 224; }
    const u16* GetScreen(int which) const override {
        return (which == 0) ? g_cps1.fbCps : nullptr;   // R1255: 越界返回 nullptr
    }
    void SetInput(const InputState& in) override {
        // ★ R596：低有效。P1：右/左/下/上/B1/B2/B3；P2 用 keymask2（bit8 起）
        u16 v = 0xFFFF;
        const u16 k = in.keymask;
        if (k & KEY_RIGHT) v &= ~(u16)0x0001;
        if (k & KEY_LEFT)  v &= ~(u16)0x0002;
        if (k & KEY_DOWN)  v &= ~(u16)0x0004;
        if (k & KEY_UP)    v &= ~(u16)0x0008;
        if (k & KEY_A)     v &= ~(u16)0x0010;
        if (k & KEY_B)     v &= ~(u16)0x0020;
        if (k & KEY_X)     v &= ~(u16)0x0040;
        const u16 k2 = in.keymask2;
        if (k2 & KEY_RIGHT) v &= ~(u16)0x0100;
        if (k2 & KEY_LEFT)  v &= ~(u16)0x0200;
        if (k2 & KEY_DOWN)  v &= ~(u16)0x0400;
        if (k2 & KEY_UP)    v &= ~(u16)0x0800;
        if (k2 & KEY_A)     v &= ~(u16)0x1000;
        if (k2 & KEY_B)     v &= ~(u16)0x2000;
        if (k2 & KEY_X)     v &= ~(u16)0x4000;
        g_cps1.in1 = v;
    }
    int PopAudio(short* dst, int maxPairs) override {
        // ★ R583：YM2151（Nuked-OPM）输出环
        int n = 0;
        while (n < maxPairs && g_cps1.opmRd != g_cps1.opmWr) {
            dst[n * 2] = g_cps1.opmOut[g_cps1.opmRd * 2];
            dst[n * 2 + 1] = g_cps1.opmOut[g_cps1.opmRd * 2 + 1];
            g_cps1.opmRd = (g_cps1.opmRd + 1) & 8191;
            n++;
        }
        return n;
    }
    int SampleRate() const override { return g_cps1.kCps1SndRate; }   // ★ R583：35795 Hz
    // R1331: 金手指接出（引擎侧本来就有，之前是空实现）
    int CheatCount() const override { return CheatBridge::Count(g_cps1.cheat); }
    const char* CheatName(int i) const override { return CheatBridge::Name(g_cps1.cheat, i); }
    const char* CheatDesc(int i) const override { return CheatBridge::Desc(g_cps1.cheat, i); }
    bool CheatEnabled(int i) const override { return CheatBridge::Enabled(g_cps1.cheat, i); }
    void SetCheatEnabled(int i, bool on) override { CheatBridge::Toggle(g_cps1.cheat, i, on); }
    bool SaveState(std::vector<u8>& out) override { return g_cps1.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_cps1.SerializeState(t, false); }
    double LastFrameMs() const override { return 1000.0 / 59.63; }
};

// ================= 路由工厂 =================
static NdsCore s_nds; static GbaCore s_gba; static GbCore s_gb; static NesCore s_nes; static MdCore s_md; static PceCore s_pce; static WscCore s_wsc; static SfcCore s_sfc;
static SsCore s_ss;    // ★ R573：SS（土星）第十一核
static Cps1Core s_cps1;   // ★ R578：CPS1（街机）第十二核
static SmsCore s_sms;     // ★ R604：SMS/GG 第十三核

static bool EndsWithI(const std::string& s, const char* suf)
{
    size_t n = strlen(suf);
    if (s.size() < n) return false;
    for (size_t i = 0; i < n; i++) {
        char a = s[s.size() - n + i], b = suf[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

static N64Core s_n64;   // ★ 第 159 轮：N64（单实例，与其他核一致）
static DosCore s_dos;   // ★ 第 161 轮：DOS

// ================= Neo Geo Pocket / Color（自研 TLCS-900H + Z80 + K2GE + T6W28）=================
struct NgpCore : IEmulatorCore {
    const char* CoreName() const override { return "ngp"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_ngp.LoadROM(p, e); }
    void Reset() override { g_ngp.Reset(); }
    void RunFrame() override { g_ngp.RunFrame(); }
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return g_ngp.Rd8(a); }
    void wr8(u32 a, u8 v) override { g_ngp.Wr8(a, v); }
    u16  rd16(u32 a) override { return g_ngp.Rd16(a); }
    void wr16(u32 a, u16 v) override { g_ngp.Wr16(a, v); }
    u32  rd32(u32 a) override { return g_ngp.Rd32(a); }
    void wr32(u32 a, u32 v) override { g_ngp.Wr32(a, v); }
    int  ScreenWidth() const override { return NGP::kScreenW; }
    int  ScreenHeight() const override { return NGP::kScreenH; }
    const u16* GetScreen(int which) const override { return (which == 0) ? g_ngp.fb : nullptr; }
    int  SampleRate() const override { return NGP::kSndRate; }
    int  PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_ngp.audio.rd != g_ngp.audio.wr) {
            dst[n * 2 + 0] = g_ngp.audio.out[g_ngp.audio.rd * 2 + 0];
            dst[n * 2 + 1] = g_ngp.audio.out[g_ngp.audio.rd * 2 + 1];
            g_ngp.audio.rd = (g_ngp.audio.rd + 1) & 8191;
            n++;
        }
        return n;
    }
    void SetInput(const InputState& in) override {
        // NGPC $00B0 / $6F82 高有效：bit0=Up 1=Down 2=Left 3=Right 4=A 5=B 6=Option
        u8 v = 0;
        if (in.keymask & KEY_UP)     v |= 0x01u;
        if (in.keymask & KEY_DOWN)   v |= 0x02u;
        if (in.keymask & KEY_LEFT)   v |= 0x04u;
        if (in.keymask & KEY_RIGHT)  v |= 0x08u;
        if (in.keymask & KEY_A)      v |= 0x10u;
        if (in.keymask & KEY_B)      v |= 0x20u;
        if (in.keymask & (KEY_START | KEY_SELECT)) v |= 0x40u;
        g_ngp.padState = v;
    }
    int  CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }
    bool SaveState(std::vector<u8>& out) override { return g_ngp.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_ngp.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override { return g_ngp.ExportBattery(out); }
    bool ImportBattery(const std::vector<u8>& in) override { return g_ngp.ImportBattery(in); }
    void ClearBatteryDirty() override { g_ngp.ClearBatteryDirty(); }
    double LastFrameMs() const override { return 1000.0 / 59.95; }
};
static NgpCore s_ngp;

// ================= Nintendo Virtual Boy（自研 NEC V810 + VIP 双目立体 + VSU 6 声道）=================
static int s_vbPalMode = VB::PAL_RED_BLACK;
void VbSetPaletteMode(int mode)
{
    if (mode < 0 || mode > 2) mode = 0;
    s_vbPalMode = mode;
    g_vb.palMode = (u8)mode;
    if (!g_vb.rom.empty()) g_vb.CompositeEyes();
}
int VbGetPaletteMode() { return s_vbPalMode; }

struct VbCore : IEmulatorCore {
    const char* CoreName() const override { return "vb"; }
    bool LoadROM(const std::string& p, std::string& e) override {
        const bool ok = g_vb.LoadROM(p, e);
        if (ok) g_vb.palMode = (u8)s_vbPalMode;
        return ok;
    }
    void Reset() override { g_vb.Reset(); g_vb.palMode = (u8)s_vbPalMode; }
    void RunFrame() override { g_vb.RunFrame(); }
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return g_vb.Rd8(a); }
    void wr8(u32 a, u8 v) override { g_vb.Wr8(a, v); }
    u16  rd16(u32 a) override { return g_vb.Rd16(a); }
    void wr16(u32 a, u16 v) override { g_vb.Wr16(a, v); }
    u32  rd32(u32 a) override { return g_vb.Rd32(a); }
    void wr32(u32 a, u32 v) override { g_vb.Wr32(a, v); }
    int  ScreenWidth() const override { return VB::kScreenW; }
    int  ScreenHeight() const override { return VB::kScreenH; }
    const u16* GetScreen(int which) const override { return (which == 0) ? g_vb.fb : nullptr; }
    int  SampleRate() const override { return VB::kSndRate; }
    int  PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_vb.audio.rd != g_vb.audio.wr) {
            dst[n * 2 + 0] = g_vb.audio.out[g_vb.audio.rd * 2 + 0];
            dst[n * 2 + 1] = g_vb.audio.out[g_vb.audio.rd * 2 + 1];
            g_vb.audio.rd = (g_vb.audio.rd + 1) & 8191;
            n++;
        }
        return n;
    }
    void SetInput(const InputState& in) override {
        // VB 16-bit 手柄位序（bit1 恒 1 表示手柄在位）
        u16 b = 0x0002u;
        if (in.keymask & KEY_A)      b |= 0x0004u;
        if (in.keymask & KEY_B)      b |= 0x0008u;
        if (in.keymask & KEY_R)      b |= 0x0010u;
        if (in.keymask & KEY_L)      b |= 0x0020u;
        if (in.keymask & KEY_X)      b |= 0x0040u; // R-Up
        if (in.keymask & KEY_Y)      b |= 0x0080u; // R-Right
        if (in.keymask & KEY_RIGHT)  b |= 0x0100u;
        if (in.keymask & KEY_LEFT)   b |= 0x0200u;
        if (in.keymask & KEY_DOWN)   b |= 0x0400u;
        if (in.keymask & KEY_UP)     b |= 0x0800u;
        if (in.keymask & KEY_START)  b |= 0x1000u;
        if (in.keymask & KEY_SELECT) b |= 0x2000u;
        g_vb.padButtons = b;
    }
    int  CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }
    bool SaveState(std::vector<u8>& out) override { return g_vb.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_vb.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override { return g_vb.ExportBattery(out); }
    bool ImportBattery(const std::vector<u8>& in) override { return g_vb.ImportBattery(in); }
    void ClearBatteryDirty() override { g_vb.ClearBatteryDirty(); }
    double LastFrameMs() const override { return 1000.0 / 50.27; }
};
static VbCore s_vb;

// ================= Sony PlayStation Portable（自研 MIPS32r2 Allegrex + GE + HLE）=================
struct PspCore : IEmulatorCore {
    const char* CoreName() const override { return "psp"; }
    bool LoadROM(const std::string& p, std::string& e) override { return g_psp.LoadROM(p, e); }
    void Reset() override { g_psp.Reset(); }
    void RunFrame() override { g_psp.RunFrame(); }
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return g_psp.Rd8(a); }
    void wr8(u32 a, u8 v) override { g_psp.Wr8(a, v); }
    u16  rd16(u32 a) override { return g_psp.Rd16(a); }
    void wr16(u32 a, u16 v) override { g_psp.Wr16(a, v); }
    u32  rd32(u32 a) override { return g_psp.Rd32(a); }
    void wr32(u32 a, u32 v) override { g_psp.Wr32(a, v); }
    int  ScreenWidth() const override { return PSP::kScreenW; }
    int  ScreenHeight() const override { return PSP::kScreenH; }
    const u16* GetScreen(int which) const override { return (which == 0) ? g_psp.fb : nullptr; }
    int  SampleRate() const override { return PSP::kSndRate; }
    int  PopAudio(short* dst, int maxPairs) override {
        int n = 0;
        while (n < maxPairs && g_psp.audio.rd != g_psp.audio.wr) {
            dst[n * 2 + 0] = g_psp.audio.out[g_psp.audio.rd * 2 + 0];
            dst[n * 2 + 1] = g_psp.audio.out[g_psp.audio.rd * 2 + 1];
            g_psp.audio.rd = (g_psp.audio.rd + 1) & 16383;
            n++;
        }
        return n;
    }
    void SetInput(const InputState& in) override {
        u32 b = 0u;
        if (in.keymask & KEY_SELECT) b |= 0x000001u;
        if (in.keymask & KEY_START)  b |= 0x000008u;
        if (in.keymask & KEY_UP)     b |= 0x000010u;
        if (in.keymask & KEY_RIGHT)  b |= 0x000020u;
        if (in.keymask & KEY_DOWN)   b |= 0x000040u;
        if (in.keymask & KEY_LEFT)   b |= 0x000080u;
        if (in.keymask & KEY_L)      b |= 0x000100u;
        if (in.keymask & KEY_R)      b |= 0x000200u;
        if (in.keymask & KEY_X)      b |= 0x001000u; // Triangle
        if (in.keymask & KEY_B)      b |= 0x002000u; // Circle
        if (in.keymask & KEY_A)      b |= 0x004000u; // Cross
        if (in.keymask & KEY_Y)      b |= 0x008000u; // Square
        g_psp.padButtons = b;
    }
    int  CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override { }
    bool SaveState(std::vector<u8>& out) override { return g_psp.SerializeState(out, true); }
    bool LoadState(const std::vector<u8>& in) override { std::vector<u8> t = in; return g_psp.SerializeState(t, false); }
    bool HasBatterySave() const override { return true; }
    bool ExportBattery(std::vector<u8>& out) const override { return g_psp.ExportBattery(out); }
    bool ImportBattery(const std::vector<u8>& in) override { return g_psp.ImportBattery(in); }
    void ClearBatteryDirty() override { g_psp.ClearBatteryDirty(); }
    double LastFrameMs() const override { return 1000.0 / 59.94; }
};
static PspCore s_psp;

IEmulatorCore* CoreById(const char* id)
{
    if (!strcmp(id, "nds")) return &s_nds;
    if (!strcmp(id, "gba")) return &s_gba;
    if (!strcmp(id, "gb"))  return &s_gb;
    if (!strcmp(id, "nes")) return &s_nes;
    if (!strcmp(id, "md"))  return &s_md;
    if (!strcmp(id, "pce")) return &s_pce;
    if (!strcmp(id, "wsc")) return &s_wsc;
    if (!strcmp(id, "sfc")) return &s_sfc;
    if (!strcmp(id, "ss")) return &s_ss;        // ★ R573
    if (!strcmp(id, "cps1")) return &s_cps1;    // ★ R578
    if (!strcmp(id, "sms")) return &s_sms;
    if (!strcmp(id, "msx")) return &s_msx;    // R1142
    if (!strcmp(id, "zx")) return &s_zxCore;    // R1181
    if (!strcmp(id, "psx")) return &s_psx;      // R996: 第十四核（PS1）      // ★ R604
    if (!strcmp(id, "n64")) return &s_n64;      // ★ 第 159 轮
    if (!strcmp(id, "dos")) return &s_dos;      // ★ 第 161 轮
    if (!strcmp(id, "neogeo")) return &s_neogeo;   // R1292: 第 17 核
    if (!strcmp(id, "cps2")) return &s_cps2;       // R1304: 第 18 核
    if (!strcmp(id, "ngp"))  return &s_ngp;
    if (!strcmp(id, "vb"))   return &s_vb;
    if (!strcmp(id, "psp"))  return &s_psp;
    return nullptr;
}

IEmulatorCore* CreateCoreForPath(const std::string& path)
{
    if (EndsWithI(path, ".nds")) return &s_nds;
    if (EndsWithI(path, ".gba")) return &s_gba;
    if (EndsWithI(path, ".gb") || EndsWithI(path, ".gbc") || EndsWithI(path, ".dmg")) return &s_gb;
    if (EndsWithI(path, ".nes")) return &s_nes;
    if (EndsWithI(path, ".elf") || EndsWithI(path, ".prx") || EndsWithI(path, ".psp")) return &s_psp;
    if (EndsWithI(path, ".pbp") || EndsWithI(path, ".cso")) return PSP::LooksLikePspFile(path) ? (IEmulatorCore*)&s_psp : (IEmulatorCore*)&s_psx;
    if (EndsWithI(path, ".ps-exe") || EndsWithI(path, ".psx")) return &s_psx;   // R996
    if (EndsWithI(path, ".iso")) return PSP::LooksLikePspFile(path) ? (IEmulatorCore*)&s_psp : (IEmulatorCore*)&s_psx;
    if (EndsWithI(path, ".cue")) return &s_psx;   // R1032
    if (EndsWithI(path, ".md") || EndsWithI(path, ".gen") || EndsWithI(path, ".smd")
        || EndsWithI(path, ".bin")) return &s_md;      // .bin = 本项目 MD 考卷/测试 ROM 约定
    if (EndsWithI(path, ".pce") || EndsWithI(path, ".tg16")) return &s_pce;
    if (EndsWithI(path, ".ws") || EndsWithI(path, ".wsc")) return &s_wsc;   // ★ 第 104 轮
    if (EndsWithI(path, ".ngp") || EndsWithI(path, ".ngc")) return &s_ngp;
    if (EndsWithI(path, ".vb")  || EndsWithI(path, ".vboy")) return &s_vb;
    if (EndsWithI(path, ".sfc") || EndsWithI(path, ".smc")) return &s_sfc;   // ★ 第 106 轮
    if (EndsWithI(path, ".ss") || EndsWithI(path, ".sat")) return &s_ss;   // ★ R573：土星镜像（.bin 已被 MD 占用）
    if (EndsWithI(path, ".cps") || EndsWithI(path, ".cps1")) return &s_cps1;   // ★ R578：街机（考卷/自造镜像）
    if (EndsWithI(path, ".sms") || EndsWithI(path, ".gg")) return &s_sms;
    if (EndsWithI(path, ".msx") || EndsWithI(path, ".rom")) return &s_msx;    // R1142
    if (EndsWithI(path, ".z80") || EndsWithI(path, ".sna") || EndsWithI(path, ".tap")) return &s_zxCore;   // R1181   // ★ R604：SMS/GG
    if (EndsWithI(path, ".n64") || EndsWithI(path, ".z64") || EndsWithI(path, ".v64")) return &s_n64;   // ★ 第 159 轮
    if (EndsWithI(path, ".com")) return &s_dos;   // ★ 第 161 轮：DOS 只支持 .COM
    return nullptr;
}
