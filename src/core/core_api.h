// core_api.h - 模拟器内核统一接口（可插拔架构，便于后续扩展其它主机）
// ★ 第 96 轮：补**实现与路由**（此前仅有声明）：五核适配器在 core_api.cpp，
//   外壳/--play/后续安卓端只面对 IEmulatorCore。
#pragma once
#include "../common.h"
#include "nds.h"
#include "gba.h"
#include "gb.h"
#include "nes.h"
#include "md.h"
#include "pce.h"
#include "wsc.h"      // ★ 第 104 轮：第七核（WonderSwan Color）
#include "sfc.h"      // ★ 第 106 轮：第八核（SFC / SNES）
#include "ss.h"       // ★ R573：第十一核（SS / 土星）
#include "cps1.h"     // ★ R578：第十二核（CPS1 / 街机）
#include "ngp.h"      // 自研 Neo Geo Pocket / Color 核心
#include "vb.h"       // 自研 Nintendo Virtual Boy 核心
#include "psp.h"      // 自研 Sony PlayStation Portable 核心
#include <string>
#include <vector>

// 五核全局实例（定义在 core_api.cpp）
extern NDS g_nds;
extern GBA g_gba;
extern GB  g_gb;
extern NES g_nes;
extern MD  g_md;
extern PCE g_pce;
extern WSC g_wsc;
extern SFC g_sfc;
extern SS g_ss;
extern CPS1 g_cps1;
extern NGP g_ngp;
extern VB  g_vb;
extern PSP g_psp;

// NDS 键位掩码（按下 = 位为 1）
enum : u16 {
    KEY_A = 1 << 0, KEY_B = 1 << 1, KEY_SELECT = 1 << 2, KEY_START = 1 << 3,
    KEY_RIGHT = 1 << 4, KEY_LEFT = 1 << 5, KEY_UP = 1 << 6, KEY_DOWN = 1 << 7,
    KEY_R = 1 << 8, KEY_L = 1 << 9, KEY_X = 1 << 10, KEY_Y = 1 << 11,
};

struct InputState {
    u16 keymask = 0;          // 玩家 1 按下的键（用上面的掩码）
    u16 keymask2 = 0;         // ★ 第 144 轮：玩家 2（支持双打的核才用：NES/MD/SFC/PCE）
    int touchX = 0, touchY = 0;
    bool touching = false;
};

// 屏幕像素格式：RGB565（16bit），每屏 256x192
class IEmulatorCore {
public:
    virtual ~IEmulatorCore() = default;

    virtual const char* CoreName() const = 0;
    virtual bool LoadROM(const std::string& path, std::string& err) = 0;
    virtual void Reset() = 0;
    virtual void RunFrame() = 0;

    virtual int ScreenWidth()  const = 0;
    virtual int ScreenHeight() const = 0;
    virtual const u16* GetScreen(int which) const = 0;    // 0=上屏 1=下屏
    virtual int ScreenCount() const { return 1; }         // ★ 第 96 轮：双屏核 = 2
    virtual int SampleRate() const { return 32768; }      // ★ 第 97 轮：音频环采样率（waveOut 按此开）
    virtual int PopAudio(short* dst, int maxPairs) { (void)dst; (void)maxPairs; return 0; }  // ★ 交错立体声样本对

    virtual void SetInput(const InputState& in) = 0;

    // ---- R1820: 微机核折叠键盘直通接口（DOS/MSX/ZX 等覆写，主机核默认返回 false）----
    virtual bool SendAsciiKey(uint8_t ascii, bool down) { (void)ascii; (void)down; return false; }

    // ---- 修改器（金手指）----
    // ===== R1256: 通用内存访问（金手指自由文本码的前置）=====
    //   默认实现一律"不支持"，实现者覆写 —— 避免"看起来支持、其实空转"。
    virtual bool MemAccessible() const { return false; }
    virtual u8   rd8(u32) { return 0; }
    virtual void wr8(u32, u8) { }
    virtual u16  rd16(u32 a) { return (u16)(rd8(a) | (rd8(a + 1) << 8)); }
    virtual void wr16(u32 a, u16 v) { wr8(a, (u8)(v & 0xFF)); wr8(a + 1, (u8)(v >> 8)); }
    virtual u32  rd32(u32 a) {
        return (u32)rd8(a) | ((u32)rd8(a + 1) << 8) |
               ((u32)rd8(a + 2) << 16) | ((u32)rd8(a + 3) << 24);
    }
    virtual void wr32(u32 a, u32 v) {
        wr8(a, (u8)(v & 0xFF)); wr8(a + 1, (u8)((v >> 8) & 0xFF));
        wr8(a + 2, (u8)((v >> 16) & 0xFF)); wr8(a + 3, (u8)((v >> 24) & 0xFF));
    }
    virtual int  CheatCount() const = 0;
    virtual const char* CheatName(int idx) const = 0;
    virtual const char* CheatDesc(int idx) const = 0;
    virtual bool CheatEnabled(int idx) const = 0;
    virtual void SetCheatEnabled(int idx, bool on) = 0;

    // ---- 即时存档 ----
    virtual bool SaveState(std::vector<u8>& out) = 0;
    virtual bool LoadState(const std::vector<u8>& in) = 0;

    // ---- R1812: 电池 SRAM / Flash / EEPROM / BRAM 统一接口（桌面与 Android 私有目录共用）----
    virtual bool HasBatterySave() const { return false; }
    virtual bool ExportBattery(std::vector<u8>& out) const { (void)out; return false; }
    virtual bool ImportBattery(const std::vector<u8>& in) { (void)in; return false; }
    virtual void ClearBatteryDirty() { }

    virtual double LastFrameMs() const = 0;
};

// ★ 第 96 轮：按扩展名路由（.nds/.gba/.gb/.gbc/.dmg/.nes/.md/.gen/.smd）；未知返回 nullptr
IEmulatorCore* CreateCoreForPath(const std::string& path);
IEmulatorCore* CoreById(const char* id);      // "nds"/"gba"/"gb"/"nes"/"md"/"pce"/"wsc"/"sfc"