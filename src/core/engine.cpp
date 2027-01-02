// engine.cpp —— ★ 第 157 轮：平台无关门面的实现（只依赖 core_api，不碰任何 Win32）
#include "engine.h"
#include "psx_gpu.h"
#include "vb.h"
#include "retro_hd_pack.h"
#include "rewind.h"
#include "library.h"
#include "cheat.h"
#include "core_api.h"
#include "core_registry.h"   // R1314
#include "android_bridge.h"  // R1812: BatteryHash64 / IsAllSameByte / AtomicWriteFile / ReadBinaryFile
#include "nds.h"             // R1839: NDS 合盖/吹麦/RTC 外设控制 + R1869: NDS BIOS/固件热挂载
#include "nds_hw3d.h"        // R1862: 真机 NDS 2x/3x 高分 3D 硬件合成
#include "gba.h"             // R1869: GBA 16KB BIOS 热挂载
#include "psx.h"             // R1864: PS1 真实 512KB BIOS 挂载 + R1869: 热换碟
#include "ss.h"              // R1868: Saturn 真实 512KB BIOS 挂载 + R1869: 热换碟

extern Psx g_psx;
extern SS  g_ss;

#include <utility>
#include <vector>

namespace {

// R1258b: 十六进制解析（本地实现，避免依赖其它文件里的同名函数）
static bool ParseHexStr(const std::string& t, uint32_t& out)
{
    if (t.empty() || t.size() > 8) return false;
    uint32_t v = 0;
    for (size_t i = 0; i < t.size(); i++) {
        const char c = t[i];
        int d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return false;
        v = (v << 4) | (uint32_t)d;
    }
    out = v;
    return true;
}

}  // namespace

namespace yeng {

static void RewindTick();   // R1261: 前向声明（定义在文件靠后处）
namespace {

IEmulatorCore* g_core = nullptr;
RewindBuffer g_rewind;
uint64_t g_lastBattHash = 0;
std::string g_battBaselinePath;
uint32_t g_keys1 = 0, g_keys2 = 0;
bool g_touchDown = false;
int g_touchX = 0, g_touchY = 0;
yandroid::MemSearchEngine g_memSearch;
std::string g_romGameCode;
CheatEngine g_cheatDb;
CheatEngine::State g_cheatDbState;
std::string g_cheatDbKind;
std::vector<uint16_t> g_ndsHiScreen[2];
std::string g_biosDir;

std::string ToLowerAscii(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') out.push_back((char)(c - 'A' + 'a'));
        else out.push_back((char)c);
    }
    return out;
}

std::string SanitizePipe(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '|' || c == '\r' || c == '\n') out.push_back(' ');
        else out.push_back(c);
    }
    return out;
}

struct EngineCheatMemBridge : CheatMem {
    IEmulatorCore* c;
    explicit EngineCheatMemBridge(IEmulatorCore* x) : c(x) {}
    uint8_t  rd8 (uint32_t a) override { return c->rd8(a); }
    void     wr8 (uint32_t a, uint8_t v) override { c->wr8(a, v); }
    uint16_t rd16(uint32_t a) override { return c->rd16(a); }
    void     wr16(uint32_t a, uint16_t v) override { c->wr16(a, v); }
    uint32_t rd32(uint32_t a) override { return c->rd32(a); }
    void     wr32(uint32_t a, uint32_t v) override { c->wr32(a, v); }
    uint32_t keyInput() override { return 0xFFFFFFFFu; }
};

uint32_t CoreMemReadCb(void* ctx, uint32_t addr, int width)
{
    IEmulatorCore* c = static_cast<IEmulatorCore*>(ctx);
    if (!c) return 0u;
    if (width == 1) return (uint32_t)c->rd8(addr);
    if (width == 2) return (uint32_t)c->rd16(addr);
    return c->rd32(addr);
}

void CoreMemWriteCb(void* ctx, uint32_t addr, int width, uint32_t val)
{
    IEmulatorCore* c = static_cast<IEmulatorCore*>(ctx);
    if (!c) return;
    if (width == 1) c->wr8(addr, (u8)(val & 0xFFu));
    else if (width == 2) c->wr16(addr, (u16)(val & 0xFFFFu));
    else c->wr32(addr, val);
}

InputState MakeInput()
{
    InputState in;
    in.keymask = (u16)(g_keys1 & 0xFFFFu);
    in.keymask2 = (u16)(g_keys2 & 0xFFFFu);
    in.touching = g_touchDown;
    in.touchX = g_touchX;
    in.touchY = g_touchY;
    return in;
}

}  // namespace

static void SyncBiosSlots(const std::string& coreId = {})
{
    auto loadOrClear = [&](const char* core, const char* slot, auto loadFn, auto clearFn) {
        if (!coreId.empty() && coreId != core) return;
        const std::string p = yandroid::FindBiosPathForSlot(slot, g_biosDir);
        if (p.empty() || !loadFn(p.c_str())) clearFn();
    };
    loadOrClear("psx", "psx_bios",  Psx::LoadBiosFile,      Psx::ClearBios);
    loadOrClear("ss", "ss_bios",   SS::LoadBiosFile,       SS::ClearBios);
    loadOrClear("gba", "gba_bios",  GBA::LoadBiosFile,      GBA::ClearBios);
    loadOrClear("nds", "nds_bios7", NDS::LoadBios7File,     NDS::ClearBios7);
    loadOrClear("nds", "nds_bios9", NDS::LoadBios9File,     NDS::ClearBios9);
    loadOrClear("nds", "nds_fw",    NDS::LoadFirmwareFile,  NDS::ClearFirmware);
}

int Load(const std::string& coreId, const std::string& romPath, std::string& err)
{
    Unload();
    if (!g_biosDir.empty()) SyncBiosSlots(coreId);
    IEmulatorCore* c = CoreById(coreId.c_str());
    if (!c) { err = "没有这个核: " + coreId; return 2; }
    if (!c->LoadROM(romPath, err)) { return 3; }
    c->Reset();
    NdsResetInterpState();
    GbaResetInterpState();
    g_core = c;
    g_romGameCode = yandroid::ExtractRomGameCodeFromFile(c->CoreName(), romPath);
    return 0;
}

void Unload()
{
    g_core = nullptr;
    g_rewind.Clear();
    NdsResetInterpState();
    GbaResetInterpState();
    g_lastBattHash = 0;
    g_battBaselinePath.clear();
    g_keys1 = g_keys2 = 0;
    g_touchDown = false;
    g_touchX = g_touchY = 0;
    g_memSearch.ClearAll();
    g_romGameCode.clear();
    g_cheatDb.ClearEnabled();
    g_cheatDb.curGame = -1;
    SetDiscPlaylist({}, 0);
}

bool Loaded() { return g_core != nullptr; }
void Reset()
{
    g_rewind.Clear();
    NdsResetInterpState();
    GbaResetInterpState();
    if (g_core) g_core->Reset();
}

void RunFrames(int n)
{
    if (!g_core) return;
    const InputState in = MakeInput();
    for (int i = 0; i < n; i++) {
        g_core->SetInput(in);
        g_core->RunFrame();
        if (g_core->MemAccessible()) {
            if (!g_memSearch.Freezes().empty()) {
                g_memSearch.ApplyFreezes(&CoreMemWriteCb, g_core);
            }
            if (const CheatGame* cg = g_cheatDb.Cur()) {
                bool anyEn = false;
                for (const auto& it : cg->items) {
                    if (it.enabled) { anyEn = true; break; }
                }
                if (anyEn) {
                    EngineCheatMemBridge mem(g_core);
                    g_cheatDb.RunEnabled(g_cheatDbState, mem);
                }
            }
        }
        RewindTick();   // R1261: 到点存一份快照
    }
}

void RunFramesPresent(int n)
{
    if (!g_core || n <= 0) return;
    if (n == 1) {
        RunFrames(1);
        return;
    }
    const InputState in = MakeInput();
    for (int i = 0; i < n; i++) {
        // R1857: 仅当 n > 1 且当前帧会被后续帧覆盖不呈现时跳过死扫描线渲染，末帧 100% 完整渲染
        NdsSetSkipRender(i + 1 < n);
        g_core->SetInput(in);
        g_core->RunFrame();
        if (g_core->MemAccessible()) {
            if (!g_memSearch.Freezes().empty()) {
                g_memSearch.ApplyFreezes(&CoreMemWriteCb, g_core);
            }
            if (const CheatGame* cg = g_cheatDb.Cur()) {
                bool anyEn = false;
                for (const auto& it : cg->items) {
                    if (it.enabled) { anyEn = true; break; }
                }
                if (anyEn) {
                    EngineCheatMemBridge mem(g_core);
                    g_cheatDb.RunEnabled(g_cheatDbState, mem);
                }
            }
        }
        RewindTick();
    }
    NdsSetSkipRender(false);
}

void SetSmoothInterpEnabled(bool on)
{
    NdsSetInterpEnabled(on);
    GbaSetInterpEnabled(on);
}

int RenderSmoothHalfFrame(std::vector<uint16_t>& out0, int& w0, int& h0,
                          std::vector<uint16_t>& out1, int& w1, int& h1)
{
    w0 = h0 = w1 = h1 = 0;
    if (!g_core) return 0;
    const char* name = g_core->CoreName();
    if (!name) return 0;
    if (std::strcmp(name, "nds") == 0) {
        if (NdsGet3DScale() > 1 || NdsGet2DScale() > 1) return 0;
        out0.resize(256u * 192u);
        out1.resize(256u * 192u);
        const int r = NdsRenderInterpHalfFrame(g_nds, out0.data(), out1.data());
        if (r == 1) {
            w0 = 256; h0 = 192;
            w1 = 256; h1 = 192;
        }
        return r;
    }
    if (std::strcmp(name, "gba") == 0) {
        out0.resize(240u * 160u);
        const int r = GbaRenderInterpHalfFrame(g_gba, out0.data());
        if (r == 1) {
            w0 = 240; h0 = 160;
        }
        return r;
    }
    return 0;
}

void SetKeys(uint32_t mask1, uint32_t mask2) { g_keys1 = mask1; g_keys2 = mask2; }
void SetTouch(bool down, int x, int y)
{
    g_touchDown = down;
    g_touchX = x;
    g_touchY = y;
}
bool SendAsciiKey(uint8_t ascii, bool down)
{
    return g_core ? g_core->SendAsciiKey(ascii, down) : false;
}
void SetNdsLidClosed(bool closed) { NdsSetLidClosed(closed); }
bool GetNdsLidClosed() { return NdsGetLidClosed(); }
void SetNdsMicBlow(bool active) { NdsSetMicBlow(active); }
bool GetNdsMicBlow() { return NdsGetMicBlow(); }
void SetNdsRtcConfig(bool useRealClock, int64_t offsetSec) { NdsSetRtcConfig(useRealClock, offsetSec); }
int64_t GetNdsRtcOffsetSec() { return NdsGetRtcOffsetSec(); }
void SetNds3DScale(int scale) { NdsSet3DScale(scale); }
int  GetNds3DScale() { return NdsGet3DScale(); }
void SetNdsHdScale(int scale) { NdsSetHdScale(scale); }
int  GetNdsHdScale() { return NdsGet2DScale(); }
void SetGbaColorCorrection(bool on) { GbaSetColorCorrection(on); }
bool GetGbaColorCorrection() { return GbaGetColorCorrection(); }
void SetGbColorCorrection(bool on) { GbSetColorCorrection(on); }
bool GetGbColorCorrection() { return GbGetColorCorrection(); }
void SetPsxGpuScale(int scale) { PsxSetGpuScale(scale); }
int  GetPsxGpuScale() { return PsxGetGpuScale(); }
void SetVbPaletteMode(int mode) { VbSetPaletteMode(mode); }
int  GetVbPaletteMode() { return VbGetPaletteMode(); }
int  LoadRetroHdPack(const std::string& coreId, const std::string& yhdpPath) {
    return retrohd::LoadPackFile(coreId, yhdpPath);
}
void ClearRetroHdPacks() { retrohd::ClearAll(); }
int  RetroHdPackTileCount(const char* coreId) { return retrohd::PackTileCount(coreId); }
bool ApplyRetroHdFrame(const char* coreId, const uint16_t* baseFb, int w, int h,
                       int scale, uint16_t* dstHd, int* outMatched) {
    return retrohd::ApplyTiledFrame(coreId, baseFb, w, h, scale, dstHd, outMatched);
}
uint32_t Keys() { return g_keys1; }

const uint16_t* Screen(int which, int& w, int& h)
{
    if (!g_core) { w = h = 0; return nullptr; }
    if (which == 0 && PsxGetGpuScale() == 2) {
        const char* cn = g_core->CoreName();
        if (cn && std::strcmp(cn, "psx") == 0) {
            return PsxGetHiResFb(w, h);
        }
    }
    const uint16_t* base = g_core->GetScreen(which);
    if (!base) { w = h = 0; return nullptr; }
    w = g_core->ScreenWidth();
    h = g_core->ScreenHeight();
    if (g_core->ScreenCount() != 2 || w != 256 || h != 192) return base;
    // Share the desktop compositor, including the opaque HD tile skip mask.
    if (NdsGet2DScale() > 1) return NdsGetScreenHD(which, w, h);
    const int hiScale = NdsGet3DScale();
    if (hiScale > 1) {
        const int engAScr = NdsIsEngineAOnTop() ? 0 : 1;
        if (which == engAScr) {
            const int hw = w * hiScale;
            const int hh = h * hiScale;
            const int slot = (which == 1) ? 1 : 0;
            std::vector<uint16_t>& hiBuf = g_ndsHiScreen[slot];
            hiBuf.resize((size_t)hw * (size_t)hh);
            int hwW = 0, hwH = 0, hwSc = 1;
            if (nds3d::HasHiResFrame(hwW, hwH, hwSc) && hwW == hw && hwH == hh && hwSc == hiScale) {
                nds3d::BuildHiResComposite(base, hiBuf.data(), hiScale);
            } else {
                int bufW = 0, bufH = 0;
                const uint16_t* hi3d = NdsGetHiRes3DBuf(bufW, bufH);
                if (bufW != hw || bufH != hh) hi3d = nullptr;
                NdsBuildHiResComposite(base, w, h, hiScale, hi3d, hiBuf.data());
            }
            w = hw;
            h = hh;
            return hiBuf.data();
        }
    }
    return base;
}

int ScreenCount() { return g_core ? g_core->ScreenCount() : 0; }

int PopAudio(int16_t* dst, int maxPairs) { return g_core ? g_core->PopAudio(dst, maxPairs) : 0; }
int SampleRate() { return g_core ? g_core->SampleRate() : 32768; }

bool SaveState(std::string& out)
{
    if (!g_core) return false;
    std::vector<u8> buf;
    if (!g_core->SaveState(buf)) return false;
    out.assign((const char*)buf.data(), buf.size());
    return true;
}

bool LoadState(const std::string& in)
{
    if (!g_core) return false;
    std::vector<u8> buf(in.begin(), in.end());
    if (!g_core->LoadState(buf)) return false;
    g_rewind.Clear();
    return true;
}

bool HasBattery()
{
    return g_core && g_core->HasBatterySave();
}

bool LoadBatteryFile(const std::string& savPath)
{
    if (!g_core || !g_core->HasBatterySave() || savPath.empty()) return false;
    g_battBaselinePath.clear();
    std::vector<u8> data;
    if (!yandroid::ReadBinaryFile(savPath, data)) return false;
    if (!g_core->ImportBattery(data)) return false;
    std::vector<u8> cur;
    if (g_core->ExportBattery(cur) && !cur.empty()) {
        g_lastBattHash = yandroid::BatteryHash64(cur.data(), cur.size());
        g_battBaselinePath = savPath;
    }
    return true;
}

SaveResult FlushBatteryFileEx(const std::string& savPath, bool force)
{
    if (!g_core || !g_core->HasBatterySave() || savPath.empty()) return SAVE_UNAVAILABLE;
    std::vector<u8> cur;
    if (!g_core->ExportBattery(cur) || cur.empty()) return SAVE_UNAVAILABLE;
    const bool hasBaseline = g_battBaselinePath == savPath;
    if (!hasBaseline) {
        // A failed import must not let a later autosave replace an unreadable existing file.
        if (!yandroid::IsMissingFile(savPath)) return SAVE_CORRUPT_SOURCE;
        if (yandroid::IsAllSameByte(cur.data(), cur.size())) return SAVE_SKIPPED_BLANK;
    }
    const uint64_t h = yandroid::BatteryHash64(cur.data(), cur.size());
    if (!force && hasBaseline && h == g_lastBattHash) {
        return SAVE_UNCHANGED;
    }
    if (!yandroid::WriteFixedBatteryFile(savPath, cur.data(), cur.size())) {
        return SAVE_WRITE_FAILED;
    }
    g_lastBattHash = h;
    g_battBaselinePath = savPath;
    g_core->ClearBatteryDirty();
    return SAVE_OK;
}

bool FlushBatteryFile(const std::string& savPath, bool force)
{
    return FlushBatteryFileEx(savPath, force) == SAVE_OK;
}

// R1217: 金手指转发
int CheatCount() { return g_core ? g_core->CheatCount() : 0; }

const char* CheatName(int idx)
{
    if (!g_core || idx < 0 || idx >= g_core->CheatCount()) return "";
    return g_core->CheatName(idx);
}

const char* CheatDesc(int idx)
{
    if (!g_core || idx < 0 || idx >= g_core->CheatCount()) return "";
    return g_core->CheatDesc(idx);
}

bool CheatEnabled(int idx)
{
    if (!g_core || idx < 0 || idx >= g_core->CheatCount()) return false;
    return g_core->CheatEnabled(idx);
}

void SetCheatEnabled(int idx, bool on)
{
    if (!g_core || idx < 0 || idx >= g_core->CheatCount()) return;
    g_core->SetCheatEnabled(idx, on);
}

// R1261: 倒带 —— 与桌面共用 `RewindBuffer`（纯容器，R137）
void RewindConfigure(bool enabled, int maxSnapshots, int maxBytes, int stride)
{
    g_rewind.Configure(enabled, maxSnapshots, maxBytes > 0 ? (size_t)maxBytes : 0, stride);
}

bool RewindEnabled() { return g_rewind.Enabled(); }
int  RewindCount()   { return g_rewind.Count(); }
bool RewindAvailable() { return g_rewind.CanRewind(); }

bool RewindPop()
{
    if (!g_rewind.Enabled() || !g_core) return false;
    const std::vector<uint8_t>* snap = g_rewind.Pop();
    if (!snap) return false;
    return g_core->LoadState(*snap);
}

// 每帧调用：到点就存一份（存失败不致命，只是这次没得倒）
static void RewindTick()
{
    if (!g_core || !g_rewind.AdvanceFrame()) return;
    std::vector<uint8_t> snap;
    if (g_core->SaveState(snap)) g_rewind.Push(std::move(snap));
}

// R1271: 安装包自检（与 --core-contract 同一套契约判据，但不依赖 ROM）
// R1275: 游戏库 —— 桌面与手机共用同一个 GameLibrary 实现
static GameLibrary g_library;

bool LibraryLoad(const std::string& path)
{
    return g_library.Load(path.c_str());
}

bool LibrarySave(const std::string& path)
{
    return g_library.Save(path.c_str());
}

int LibraryCount() { return g_library.Size(); }

void LibraryEntryAt(int idx, std::string& path, std::string& title,
                    std::string& coreId, long long& lastPlayedSec,
                    int& playCount, bool& favorite)
{
    path.clear(); title.clear(); coreId.clear();
    lastPlayedSec = 0; playCount = 0; favorite = false;
    if (idx < 0 || idx >= g_library.Size()) return;
    const GameEntry& e = g_library.Entries()[(size_t)idx];
    path = e.path; title = e.title; coreId = e.coreId;
    lastPlayedSec = e.lastPlayedSec; playCount = e.playCount; favorite = e.favorite;
}

int LibraryUpsert(const std::string& path, const std::string& title,
                  const std::string& coreId, long long lastPlayedSec)
{
    (void)lastPlayedSec;
    if (!title.empty() || !coreId.empty()) {
        g_library.UpsertWithMeta(path, title, coreId);
    } else {
        g_library.Touch(path);
    }
    return g_library.Size();
}

int LibraryToggleFavorite(const std::string& path)
{
    return g_library.ToggleFavorite(path);
}

bool LibraryRemove(const std::string& path)
{
    return g_library.RemoveByPath(path);
}

int SelfCheck(std::string& report)
{
    report.clear();
// R1314: 改用唯一数据源（R1306 漏了这里 —— 自检一直只覆盖 16 核）
    static const char* const* kIds = kAllCoreIds;
    const int nCores = kAllCoreCount;   // R1314: 不能用 sizeof(指针)
    const bool gameActive = (g_core != nullptr);
    int pass = 0, fail = 0;

    char buf[256];
    for (int ci = 0; ci < nCores; ci++) {
        const char* id = kIds[ci];
        IEmulatorCore* core = CoreById(id);
        if (!core) {
            std::snprintf(buf, sizeof(buf), "FAIL %s: CoreById 返回空\n", id);
            report += buf; fail++; continue;
        }
        // 尺寸与屏（只读契约校验，任何时候都安全）
        const int w = core->ScreenWidth(), hgt = core->ScreenHeight();
        const int sc = core->ScreenCount();
        bool ok = (w > 0 && hgt > 0 && sc >= 1 && core->SampleRate() > 0);
        for (int i = 0; i < sc && ok; i++) if (!core->GetScreen(i)) ok = false;
        if (!ok) {
            std::snprintf(buf, sizeof(buf), "FAIL %s: 尺寸/屏/采样率异常 (%dx%d, %d 屏)\n", id, w, hgt, sc);
            report += buf; fail++; continue;
        }
        // 越界必须 nullptr
        if (core->GetScreen(sc) != nullptr) {
            std::snprintf(buf, sizeof(buf), "FAIL %s: GetScreen(越界) 不是 nullptr\n", id);
            report += buf; fail++; continue;
        }
        // 运行态保护：当前有游戏正在运行时，严禁对任何全局核心单例执行破坏性 Reset/LoadState/RunFrame
        // （含共享 68000/静态硬件缓冲的跨核耦合风险），仅执行上述只读校验
        if (gameActive) {
            pass++;
            continue;
        }
        // 存档拒绝坏数据
        bool saveOk = false;
        {
            core->Reset();   // R1271b: 必须先在干净状态存 —— 否则 NDS 的边界检查会假失败
            std::vector<uint8_t> a;
            if (core->SaveState(a) && !a.empty()) {
                saveOk = true;
                std::vector<uint8_t> junk(a.size(), 0xA5);
                if (core->LoadState(junk)) saveOk = false;
                std::vector<uint8_t> half(a.begin(), a.begin() + (long)(a.size() / 2));
                if (core->LoadState(half)) saveOk = false;
                std::vector<uint8_t> empty;
                if (core->LoadState(empty)) saveOk = false;
            }
        }
        if (!saveOk) {
            std::snprintf(buf, sizeof(buf), "FAIL %s: 存档边界（拒绝垃圾/截断/空）不通过\n", id);
            report += buf; fail++; continue;
        }
        // Reset 两次 + 未载 ROM 跑一帧
        core->Reset();
        core->Reset();
        core->RunFrame();
        pass++;
    }

    if (gameActive) {
        std::snprintf(buf, sizeof(buf),
                      "自检（只读保护模式/active-game）：%d 核通过 · %d 核失败（共 %d；当前运行 %s，已跳过破坏性重置，返回大厅后可执行完整自检）\n",
                      pass, fail, nCores, g_core->CoreName());
    } else {
        std::snprintf(buf, sizeof(buf), "自检：%d 核通过 · %d 核失败（共 %d）\n", pass, fail, nCores);
    }
    report = std::string(buf) + report;
    return fail;
}

int MemAccessible()
{
    if (!g_core) return 0;
    return g_core->MemAccessible() ? 1 : 0;
}

int ApplyCheatText(const std::string& codes, std::string& report)
{
    report.clear();
    if (!g_core) { report = "未载入核心"; return 0; }
    if (!g_core->MemAccessible()) { report = "该核不支持内存写入"; return -1; }

    // 拆分：; 或换行
    std::vector<std::string> parts;
    {
        std::string cur;
        for (size_t k = 0; k < codes.size(); k++) {
            const char ch = codes[k];
            if (ch == ';' || ch == '\n' || ch == '\r') {
                if (!cur.empty()) { parts.push_back(cur); cur.clear(); }
            } else {
                cur.push_back(ch);
            }
        }
        if (!cur.empty()) parts.push_back(cur);
    }

    std::vector<CheatCode> list;
    int bad = 0;
    for (size_t k = 0; k < parts.size(); k++) {
        // 去掉空白
        std::string t;
        for (size_t q = 0; q < parts[k].size(); q++) {
            const char ch = parts[k][q];
            if (ch != ' ' && ch != '\t') t.push_back(ch);
        }
        if (t.empty()) continue;

        u32 a = 0, v = 0;
        const size_t colon = t.find(':');
        const size_t sp = t.find(' ');
        if (colon != std::string::npos) {
            const std::string as = t.substr(0, colon);
            const std::string vs = t.substr(colon + 1);
            if (!ParseHexStr(as, a) || !ParseHexStr(vs, v)) { bad++; continue; }
            const u32 ty = (vs.size() <= 2) ? 0x2u : (vs.size() <= 4 ? 0x1u : 0x0u);
            CheatCode cc; cc.addr = (ty << 28) | (a & 0x0FFFFFFFu); cc.val = v;
            list.push_back(cc);
        } else if (sp != std::string::npos) {
            const std::string as = t.substr(0, sp);
            const std::string vs = t.substr(sp + 1);
            if (!ParseHexStr(as, a) || !ParseHexStr(vs, v)) { bad++; continue; }
            CheatCode cc; cc.addr = a; cc.val = v;
            list.push_back(cc);
        } else {
            if (!ParseHexStr(t, a)) { bad++; continue; }
            CheatCode cc; cc.addr = a; cc.val = 0;
            list.push_back(cc);
        }
    }

    if (list.empty()) { report = "没有可执行的码"; return 0; }

    struct CoreMemBridge : CheatMem {
        IEmulatorCore* c;
        explicit CoreMemBridge(IEmulatorCore* x) : c(x) {}
        uint8_t  rd8 (uint32_t a) override { return c->rd8(a); }
        void     wr8 (uint32_t a, uint8_t v) override { c->wr8(a, v); }
        uint16_t rd16(uint32_t a) override { return c->rd16(a); }
        void     wr16(uint32_t a, uint16_t v) override { c->wr16(a, v); }
        uint32_t rd32(uint32_t a) override { return c->rd32(a); }
        void     wr32(uint32_t a, uint32_t v) override { c->wr32(a, v); }
        uint32_t keyInput() override { return 0xFFFFFFFFu; }
    } mem(g_core);

    CheatEngine eng;
    CheatEngine::State st;
    const int exec = eng.RunCodes(list, st, mem);

    char buf[256];
    std::snprintf(buf, sizeof(buf), "写入 %d 条（跳过 %d，失败 %d）",
                  exec, st.skipped, bad);
    report = buf;
    return bad ? 0 : exec;
}

const char* CoreName() { return g_core ? g_core->CoreName() : ""; }

// ===== R1842: 跨 16 核游戏内实时内存搜索器与每帧锁定冻结门面 =====
void MemSearchReset()
{
    g_memSearch.ResetSearch();
}

int MemSearchRun(int width, int op, uint32_t target)
{
    if (!g_core || !g_core->MemAccessible()) return -1;
    const auto regs = yandroid::RamRegionsForCore(g_core->CoreName());
    if (regs.empty()) return -1;
    if (op < 0) {
        return (int)g_memSearch.SnapshotBaseline(regs, width, &CoreMemReadCb, g_core);
    }
    return (int)g_memSearch.Filter(regs, width, op, target, &CoreMemReadCb, g_core);
}

int MemSearchCount() { return (int)g_memSearch.CandidateCount(); }
int MemSearchWidth() { return g_memSearch.Width(); }

void MemSearchResults(int maxCount, std::vector<std::string>& outRows)
{
    outRows.clear();
    if (!g_core || !g_core->MemAccessible() || maxCount <= 0) return;
    const auto hits = g_memSearch.TopResults((size_t)maxCount, &CoreMemReadCb, g_core);
    outRows.reserve(hits.size());
    char buf[96];
    const int w = g_memSearch.Width();
    for (const auto& h : hits) {
        std::snprintf(buf, sizeof(buf), "%08X|%u|%u|%d", h.addr, h.val, h.prev, w);
        outRows.emplace_back(buf);
    }
}

bool MemPoke(uint32_t addr, int width, uint32_t val)
{
    if (!g_core || !g_core->MemAccessible()) return false;
    const int w = yandroid::SanitizeMemWidth(width);
    CoreMemWriteCb(g_core, addr, w, yandroid::MaskMemValue(val, w));
    return true;
}

bool MemFreezeSet(uint32_t addr, int width, uint32_t val, bool enabled, const std::string& label)
{
    if (!g_core || !g_core->MemAccessible()) return false;
    const bool ok = g_memSearch.SetFreeze(addr, width, val, enabled, label);
    if (ok && enabled) {
        const int w = yandroid::SanitizeMemWidth(width);
        CoreMemWriteCb(g_core, addr, w, yandroid::MaskMemValue(val, w));
    }
    return ok;
}

bool MemFreezeRemove(uint32_t addr) { return g_memSearch.RemoveFreeze(addr); }
void MemFreezeClear() { g_memSearch.ClearFreezes(); }

void MemFreezeList(std::vector<std::string>& outRows)
{
    outRows.clear();
    const auto& frz = g_memSearch.Freezes();
    outRows.reserve(frz.size());
    char buf[160];
    for (const auto& e : frz) {
        std::snprintf(buf, sizeof(buf), "%08X|%d|%u|%d|",
                      e.addr, e.width, e.val, e.enabled ? 1 : 0);
        std::string row(buf);
        for (char ch : e.label) row.push_back(ch == '|' ? '_' : ch);
        outRows.push_back(std::move(row));
    }
}

// ===== R1843: 离线金手指库（usrcheat.dat / RetroArch .cht / AR 文本）门面 =====
std::string CurrentRomGameCode() { return g_romGameCode; }

int CheatDbLoadFile(const std::string& path, const std::string& cfgPath, std::string& outSummary)
{
    outSummary.clear();
    if (path.empty()) { outSummary = "空文件路径"; return -1; }

    std::vector<uint8_t> raw;
    if (!yandroid::ReadBinaryFile(path, raw) || raw.empty()) {
        outSummary = "无法读取金手指文件";
        return -1;
    }

    // 1) R4 usrcheat.dat 二进制数据库
    if (raw.size() >= 16u && std::memcmp(raw.data(), "R4 CheatCode", 12u) == 0) {
        g_cheatDb = CheatEngine();
        if (!g_cheatDb.LoadUsrCheat(path.c_str())) {
            outSummary = g_cheatDb.lastError.empty() ? "usrcheat.dat 解析失败" : g_cheatDb.lastError;
            return -1;
        }
        g_cheatDbKind = "usrcheat";
        int matched = -1;
        if (!g_romGameCode.empty()) {
            matched = g_cheatDb.FindGame(g_romGameCode.c_str());
            if (matched >= 0) {
                g_cheatDb.SelectGame(matched);
                if (!cfgPath.empty() && g_cheatDb.curGame >= 0) {
                    CheatConfigLoad(g_cheatDb.games[(size_t)g_cheatDb.curGame], cfgPath.c_str());
                }
            }
        }
        char buf[256];
        if (matched >= 0 && g_cheatDb.Cur()) {
            std::snprintf(buf, sizeof(buf), "usrcheat.dat (%u 款) · 已自动匹配 [%s] %s (%u 条)",
                          (unsigned)g_cheatDb.games.size(), g_cheatDb.Cur()->code,
                          g_cheatDb.Cur()->name.c_str(), (unsigned)g_cheatDb.Cur()->items.size());
        } else {
            std::snprintf(buf, sizeof(buf), "usrcheat.dat (%u 款，可按游戏码/名切换)",
                          (unsigned)g_cheatDb.games.size());
        }
        outSummary = buf;
        return (int)g_cheatDb.games.size();
    }

    // 2) RetroArch .cht 或 Action Replay / !名称 文本金手指
    std::string text(reinterpret_cast<const char*>(raw.data()), raw.size());
    const std::string fmt = CheatDetectImportFormat(text);
    CheatGame cg;
    if (g_romGameCode.size() == 4u) {
        std::memcpy(cg.code, g_romGameCode.c_str(), 4u);
        cg.code[4] = 0;
    } else {
        std::memcpy(cg.code, "FILE", 5u);
    }
    const size_t sl = path.find_last_of("/\\");
    cg.name = (sl == std::string::npos) ? path : path.substr(sl + 1u);

    int addedItems = 0, addedLines = 0;
    bool ok = false;
    if (fmt == "cht") {
        ok = ParseRetroArchCht(text, cg, &addedItems, &addedLines);
    } else {
        const int mode = (fmt == "ar" || fmt == "plain") ? 1 : 0;
        ok = CheatParseImportTextEx(text, cg, mode, &addedItems, &addedLines);
    }
    if (!ok || cg.items.empty()) {
        outSummary = "未解析到有效金手指条目";
        return -1;
    }

    g_cheatDb = CheatEngine();
    g_cheatDb.games.push_back(std::move(cg));
    g_cheatDb.curGame = 0;
    g_cheatDbKind = (fmt == "cht") ? "cht" : "text";
    if (!cfgPath.empty()) {
        CheatConfigLoad(g_cheatDb.games[0], cfgPath.c_str());
    }
    char buf[200];
    std::snprintf(buf, sizeof(buf), "%s · %d 条 (%d 行码)",
                  g_cheatDbKind == "cht" ? "RetroArch .cht" : "AR/文本码",
                  addedItems, addedLines);
    outSummary = buf;
    return 1;
}

std::string CheatDbStatus()
{
    const CheatGame* cg = g_cheatDb.Cur();
    int itemCnt = 0, enCnt = 0;
    std::string gCode, gName;
    if (cg) {
        gCode = cg->code;
        gName = SanitizePipe(cg->name);
        itemCnt = (int)cg->items.size();
        for (const auto& it : cg->items) {
            if (it.enabled) enCnt++;
        }
    }
    char tail[96];
    std::snprintf(tail, sizeof(tail), "|%u|%d|%d",
                  (unsigned)g_cheatDb.games.size(), itemCnt, enCnt);
    return g_cheatDbKind + "|" + g_romGameCode + "|" + gCode + "|" + gName + tail;
}

void CheatDbSearchGames(const std::string& query, int maxCount, std::vector<std::string>& outRows)
{
    outRows.clear();
    if (maxCount <= 0 || g_cheatDb.games.empty()) return;
    const std::string qLow = ToLowerAscii(query);
    outRows.reserve((size_t)std::min(maxCount, (int)g_cheatDb.games.size()));
    for (size_t i = 0u; i < g_cheatDb.games.size(); ++i) {
        const std::string code = g_cheatDb.games[i].code;
        const std::string title = SanitizePipe(g_cheatDb.GameTitleAt((int)i));
        if (!qLow.empty()) {
            const std::string cLow = ToLowerAscii(code);
            const std::string tLow = ToLowerAscii(title);
            if (cLow.find(qLow) == std::string::npos && tLow.find(qLow) == std::string::npos) {
                continue;
            }
        }
        char pfx[32];
        std::snprintf(pfx, sizeof(pfx), "%u|", (unsigned)i);
        outRows.push_back(std::string(pfx) + code + "|" + title);
        if ((int)outRows.size() >= maxCount) break;
    }
}

bool CheatDbSelectGame(int idx, const std::string& cfgPath)
{
    if (idx < 0 || idx >= (int)g_cheatDb.games.size()) return false;
    g_cheatDb.ClearEnabled();
    if (!g_cheatDb.gameOff.empty()) {
        if (!g_cheatDb.SelectGame(idx)) return false;
    } else {
        g_cheatDb.curGame = idx;
    }
    if (!cfgPath.empty() && g_cheatDb.curGame >= 0) {
        CheatConfigLoad(g_cheatDb.games[(size_t)g_cheatDb.curGame], cfgPath.c_str());
    }
    return true;
}

void CheatDbListItems(const std::string& filter, int maxCount, std::vector<std::string>& outRows)
{
    outRows.clear();
    const CheatGame* cg = g_cheatDb.Cur();
    if (!cg || maxCount <= 0) return;
    const std::string fLow = ToLowerAscii(filter);
    for (size_t i = 0u; i < cg->items.size(); ++i) {
        const CheatItem& it = cg->items[i];
        if (!fLow.empty()) {
            const std::string nLow = ToLowerAscii(it.name);
            const std::string dLow = ToLowerAscii(it.desc);
            if (nLow.find(fLow) == std::string::npos && dLow.find(fLow) == std::string::npos) {
                continue;
            }
        }
        char pfx[32];
        std::snprintf(pfx, sizeof(pfx), "%u|%d|", (unsigned)i, it.enabled ? 1 : 0);
        outRows.push_back(std::string(pfx) + SanitizePipe(it.name) + "|" + SanitizePipe(it.desc));
        if ((int)outRows.size() >= maxCount) break;
    }
}

bool CheatDbSetItemEnabled(int idx, bool enabled, const std::string& cfgPath)
{
    if (g_cheatDb.curGame < 0 || g_cheatDb.curGame >= (int)g_cheatDb.games.size()) return false;
    CheatGame& cg = g_cheatDb.games[(size_t)g_cheatDb.curGame];
    if (idx < 0 || idx >= (int)cg.items.size()) return false;
    cg.items[(size_t)idx].enabled = enabled;
    if (enabled) CheatTouchRecent(cg, idx);
    if (!cfgPath.empty()) CheatConfigSave(cg, cfgPath.c_str());
    return true;
}

void CheatDbClearEnabled(const std::string& cfgPath)
{
    g_cheatDb.ClearEnabled();
    if (!cfgPath.empty() && g_cheatDb.curGame >= 0 && g_cheatDb.curGame < (int)g_cheatDb.games.size()) {
        CheatConfigSave(g_cheatDb.games[(size_t)g_cheatDb.curGame], cfgPath.c_str());
    }
}

void SetBiosDir(const std::string& dir)
{
    g_biosDir = dir;
    SyncBiosSlots();
}

std::string GetBiosDir() { return g_biosDir; }

void BiosStatusRows(std::vector<std::string>& outRows)
{
    yandroid::ScanBiosDirRows(g_biosDir, outRows);
}

bool ImportBiosFile(const std::string& srcPath, std::string& outSummary, std::string& outErr)
{
    yandroid::BiosMatch m;
    if (!yandroid::ImportBiosFile(srcPath, g_biosDir, m, outErr)) return false;
    SyncBiosSlots();
    char buf[256];
    std::snprintf(buf, sizeof(buf), "%s|%s|%08X|%s|%s",
                  m.slotId.c_str(), m.fileName.c_str(), (unsigned)m.crc32,
                  m.region.c_str(), m.labelCn.c_str());
    outSummary = buf;
    return true;
}

bool RemoveBiosSlot(const std::string& slotId)
{
    const bool ok = yandroid::RemoveBiosSlot(slotId, g_biosDir);
    if (ok) {
        if (slotId == "psx_bios")       Psx::ClearBios();
        else if (slotId == "ss_bios")   SS::ClearBios();
        else if (slotId == "gba_bios")  GBA::ClearBios();
        else if (slotId == "nds_bios7") NDS::ClearBios7();
        else if (slotId == "nds_bios9") NDS::ClearBios9();
        else if (slotId == "nds_fw")    NDS::ClearFirmware();
    }
    return ok;
}

static std::vector<std::string> g_discPlaylist;
static int g_discActiveIdx = 0;

void SetDiscPlaylist(const std::vector<std::string>& discs, int activeIdx)
{
    g_discPlaylist = discs;
    if (g_discPlaylist.empty()) g_discActiveIdx = 0;
    else if (activeIdx < 0 || activeIdx >= (int)g_discPlaylist.size()) g_discActiveIdx = 0;
    else g_discActiveIdx = activeIdx;
}

int GetDiscCount() { return (int)g_discPlaylist.size(); }
int GetDiscIndex() { return g_discActiveIdx; }

std::string GetDiscLabel(int idx)
{
    if (idx < 0 || idx >= (int)g_discPlaylist.size()) return "";
    const std::string& full = g_discPlaylist[(size_t)idx];
    const size_t sl = full.find_last_of("/\\");
    const std::string base = (sl == std::string::npos) ? full : full.substr(sl + 1);
    char hdr[32];
    std::snprintf(hdr, sizeof(hdr), "Disc %d · ", idx + 1);
    return std::string(hdr) + base;
}

bool SwapDisc(int idx, const std::string& cacheDir, std::string& outErr)
{
    outErr.clear();
    if (!g_core) { outErr = "当前未运行任何游戏"; return false; }
    if (idx < 0 || idx >= (int)g_discPlaylist.size()) { outErr = "光盘序号越界"; return false; }
    const char* cid = g_core->CoreName();
    if (!cid || (std::strcmp(cid, "psx") != 0 && std::strcmp(cid, "ss") != 0)) {
        outErr = "当前机种不支持多碟热换碟";
        return false;
    }
    std::string target = g_discPlaylist[(size_t)idx];
    std::string resolvedPath, resolvedCore;
    if (!yandroid::ResolvePlaylistDisc(target, cacheDir, resolvedPath, resolvedCore, outErr)) return false;
    if (resolvedCore != cid) {
        outErr = "所选光盘不属于当前运行的机种";
        return false;
    }
    bool ok = false;
    if (std::strcmp(cid, "psx") == 0) {
        ok = ::g_psx.SwapCdImage(resolvedPath.c_str(), outErr);
    } else {
        ok = ::g_ss.SwapDiscImage(resolvedPath.c_str(), outErr);
    }
    if (ok) g_discActiveIdx = idx;
    return ok;
}

}  // namespace yeng
