// pad.cpp —— 手柄实现（★ 第 140 轮）
#include "pad.h"
#include "../core/core_api.h"   // KEY_* 位（与键盘共用同一套 InputState.keymask）

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

// ---------------------------------------------------------------- 映射表
// 下标 = PadButton 的位序号（1<<i）。默认映射取"主机习惯"：
//   A→A  B→B  X→X  Y→Y  LB→L  RB→R  Back→Select  Start→Start  十字键→方向
PadMap::PadMap()
{
    auto set = [&](PadButton b, unsigned key) {
        int i = 0;
        while (i < 16 && !(b & (1u << i))) i++;
        if (i < 16) bit[i] = (uint16_t)key;
    };
    set(PB_A, KEY_A);
    set(PB_B, KEY_B);
    set(PB_X, KEY_X);
    set(PB_Y, KEY_Y);
    set(PB_LB, KEY_L);
    set(PB_RB, KEY_R);
    set(PB_BACK, KEY_SELECT);
    set(PB_START, KEY_START);
    set(PB_LEFT, KEY_LEFT);
    set(PB_RIGHT, KEY_RIGHT);
    set(PB_UP, KEY_UP);
    set(PB_DOWN, KEY_DOWN);
    // 摇杆按下与 Guide 默认不映射（避免误触）
}

const char* PadMap::DefaultPath() { return "pad.json"; }

const char* PadMap::ButtonName(int i)
{
    switch (1u << i) {
    case PB_UP: return "DpadUp";
    case PB_DOWN: return "DpadDown";
    case PB_LEFT: return "DpadLeft";
    case PB_RIGHT: return "DpadRight";
    case PB_START: return "Start";
    case PB_BACK: return "Back";
    case PB_LTHUMB: return "LThumb";
    case PB_RTHUMB: return "RThumb";
    case PB_LB: return "LB";
    case PB_RB: return "RB";
    case PB_GUIDE: return "Guide";
    case PB_A: return "A";
    case PB_B: return "B";
    case PB_X: return "X";
    case PB_Y: return "Y";
    default: break;
    }
    return "?";
}

std::string PadMap::Describe() const
{
    std::string s;
    char b[64];
    for (int i = 0; i < 16; i++) {
        if (!bit[i]) continue;
        snprintf(b, sizeof(b), "%s=0x%03X ", ButtonName(i), bit[i]);
        s += b;
    }
    return s.empty() ? std::string("(无映射)") : s;
}

// ---------------------------------------------------------------- 摇杆
// ★ 第 427 轮：死区重标定（纯函数）
//   |raw| <= dead  → 0
//   |raw| >  dead  → sign(raw) * (|raw| - dead) * 32767 / (32767 - dead)
//   边界：dead <= 0 原样返回；dead >= 32767 全 0（等价"只认满推"）；raw 超范围先夹。
int PadApplyDeadzone(int raw, int deadzone)
{
    if (raw > 32767) raw = 32767;
    if (raw < -32767) raw = -32767;
    if (deadzone <= 0) return raw;
    if (deadzone >= 32767) return 0;
    const int a = raw < 0 ? -raw : raw;
    if (a <= deadzone) return 0;
    const int scaled = (a - deadzone) * 32767 / (32767 - deadzone);
    return (raw < 0) ? -scaled : scaled;
}

uint16_t PadStickToDpadCurved(int lx, int ly, int deadzone)
{
    // 先重标定（曲线），再按固定 8000 阈值判方向 —— 这样"过死区一点点"不会立刻触发方向，
    // 而是等输出真的超过 8000（约 24% 满量程）。
    return PadStickToDpad(PadApplyDeadzone(lx, deadzone), PadApplyDeadzone(ly, deadzone), 8000);
}

uint16_t PadStickToDpad(int lx, int ly, int deadzone)
{
    if (deadzone < 0) deadzone = 0;
    uint16_t out = 0;
    if (lx <= -deadzone) out |= KEY_LEFT;
    if (lx >= deadzone)  out |= KEY_RIGHT;
    if (ly <= -deadzone) out |= KEY_UP;
    if (ly >= deadzone)  out |= KEY_DOWN;
    return out;
}

uint16_t PadToKeymask(const PadState& st, const PadMap& map, int deadzone)
{
    if (!st.connected) return 0;
    uint16_t km = 0;
    for (int i = 0; i < 16; i++) {
        if (!map.bit[i]) continue;
        if (st.buttons & (1u << i)) km |= map.bit[i];
    }
    km |= PadStickToDpad(st.lx, st.ly, deadzone);
    return km;
}

// ---------------------------------------------------------------- 持久化
// pad.json 里每条： {"btn": "A", "key": "A"}   key 用 KEY_* 的名称
static const char* KeyName(unsigned key)
{
    switch (key) {
    case KEY_A: return "A";
    case KEY_B: return "B";
    case KEY_X: return "X";
    case KEY_Y: return "Y";
    case KEY_L: return "L";
    case KEY_R: return "R";
    case KEY_START: return "Start";
    case KEY_SELECT: return "Select";
    case KEY_UP: return "Up";
    case KEY_DOWN: return "Down";
    case KEY_LEFT: return "Left";
    case KEY_RIGHT: return "Right";
    default: return "";
    }
}

static unsigned KeyFromName(const char* s)
{
    if (!s) return 0;
    if (!strcmp(s, "A")) return KEY_A;
    if (!strcmp(s, "B")) return KEY_B;
    if (!strcmp(s, "X")) return KEY_X;
    if (!strcmp(s, "Y")) return KEY_Y;
    if (!strcmp(s, "L")) return KEY_L;
    if (!strcmp(s, "R")) return KEY_R;
    if (!strcmp(s, "Start")) return KEY_START;
    if (!strcmp(s, "Select")) return KEY_SELECT;
    if (!strcmp(s, "Up")) return KEY_UP;
    if (!strcmp(s, "Down")) return KEY_DOWN;
    if (!strcmp(s, "Left")) return KEY_LEFT;
    if (!strcmp(s, "Right")) return KEY_RIGHT;
    if (!strcmp(s, "none") || !strcmp(s, "")) return 0;
    return 0;
}

static int ButtonIndexFromName(const char* s)
{
    for (int i = 0; i < 16; i++) if (!strcmp(PadMap::ButtonName(i), s)) return i;
    return -1;
}

bool PadMap::Save(const char* path) const
{
    FILE* f = fopen(path ? path : DefaultPath(), "wb");
    if (!f) return false;
    fprintf(f, "{\n  \"_comment\": \"手柄映射（第 140 轮）。key 取 KEY_* 名称，none = 不映射\",\n  \"map\": [\n");
    for (int i = 0; i < 16; i++) {
        const char* kn = bit[i] ? KeyName(bit[i]) : "none";
        fprintf(f, "    {\"btn\": \"%s\", \"key\": \"%s\"}%s\n", ButtonName(i), (kn && kn[0]) ? kn : "none",
                (i < 15) ? "," : "");
    }
    fprintf(f, "  ]\n}\n");
    fclose(f);
    return true;
}

static bool GetStr(const std::string& line, const char* key, std::string* out)
{
    const std::string pat = std::string("\"") + key + "\":";
    size_t p = line.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) p++;
    if (p >= line.size() || line[p] != '"') return false;
    p++;
    std::string v;
    while (p < line.size() && line[p] != '"') v.push_back(line[p++]);
    *out = v;
    return true;
}

bool PadMap::Load(const char* path)
{
    FILE* f = fopen(path ? path : DefaultPath(), "rb");
    if (!f) return false;                      // 没配置文件 = 用默认
    char buf[512];
    int applied = 0;
    while (fgets(buf, sizeof(buf), f)) {
        std::string line(buf), btn, key;
        if (!GetStr(line, "btn", &btn)) continue;
        if (!GetStr(line, "key", &key)) continue;
        const int i = ButtonIndexFromName(btn.c_str());
        if (i < 0) continue;
        bit[i] = (uint16_t)KeyFromName(key.c_str());
        applied++;
    }
    fclose(f);
    return applied > 0;
}

// ---------------------------------------------------------------- 运行时
#ifdef _WIN32
typedef struct { DWORD dwPacketNumber; struct { WORD wButtons; BYTE bLeftTrigger, bRightTrigger;
    SHORT sThumbLX, sThumbLY, sThumbRX, sThumbRY; } Gamepad; } XI_STATE;
typedef DWORD (WINAPI *PFN_XInputGetState)(DWORD, XI_STATE*);

static PFN_XInputGetState g_getState = nullptr;

bool Gamepad::Load()
{
    if (mLoaded) return g_getState != nullptr;
    mLoaded = true;
    // 依次尝试 1_4 / 1_3 / 9_1_0：新系统上 1_4 就够，老系统兜底
    static const char* names[] = { "xinput1_4.dll", "xinput1_3.dll", "xinput9_1_0.dll" };
    for (const char* n : names) {
        HMODULE h = LoadLibraryA(n);
        if (!h) continue;
        auto fn = (PFN_XInputGetState)GetProcAddress(h, "XInputGetState");
        if (!fn) { FreeLibrary(h); continue; }
        g_getState = fn;
        mDll = n;
        LOGI("手柄: 已加载 %s（XInputGetState 就绪）", n);
        return true;
    }
    LOGW("手柄: 系统里没有可用的 XInput DLL ⇒ 手柄功能跳过（键盘不受影响）");
    return false;
}

bool Gamepad::Poll()
{
    if (!mLoaded) { if (!Load()) { mState = PadState(); return false; } }
    if (!g_getState) { mState = PadState(); return false; }
    XI_STATE xs = {};
    const DWORD rc = g_getState((DWORD)mIndex, &xs);
    const bool wasConnected = mState.connected;
    mState = PadState();
    if (rc == 0) {                       // ERROR_SUCCESS
        mState.connected = true;
        mState.buttons = xs.Gamepad.wButtons;
        mState.lt = xs.Gamepad.bLeftTrigger;
        mState.rt = xs.Gamepad.bRightTrigger;
        mState.lx = xs.Gamepad.sThumbLX; mState.ly = xs.Gamepad.sThumbLY;
        mState.rx = xs.Gamepad.sThumbRX; mState.ry = xs.Gamepad.sThumbRY;
        if (!wasConnected) LOGI("手柄: 已连接（索引 %d，按键位 0x%04X）", mIndex, mState.buttons);
    } else if (wasConnected) {
        LOGI("手柄: 已断开（索引 %d）", mIndex);
    }
    return mState.connected;
}
#else
bool Gamepad::Load() { return false; }
bool Gamepad::Poll() { mState = PadState(); return false; }
#endif
