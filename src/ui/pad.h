// ============================================================================
// pad.h —— ★ 第 140 轮：手柄支持（XInput）+ 重映射
//
//   设计口径：
//     · **动态加载** xinput1_4.dll（找不到就退回 1_3/9_1_0），不在链接期依赖 xinput —— 
//       这样没有手柄/没有该 DLL 的机器也能正常启动，而不是"缺 DLL 起不来"。
//     · 手柄按键映射到**模拟器按钮**（KEY_* 位），与键盘走同一个 InputState.keymask，
//       所以"8 核都支持手柄"这件事不需要每个核各改一遍。
//     · 映射表可改/可禁用、可持久化（pad.json），语义与 R136 的键盘键位表一致。
//     · 十字键 + 左摇杆都产生方向位（摇杆走死区 + 阈值），摇杆的模拟量本身不进 keymask。
//
//   ★ 诚实说明：本机没有物理手柄，所以"真接上能不能用"这一条无法在此环境自证；
//     能自证的是：动态加载不崩、映射/死区/持久化的逻辑逐条正确（--pad-exam）。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>

// 与 XInput 的按钮位保持一致（不 include windows.h，避免把污垢带进来）
enum PadButton {
    PB_UP = 0x0001, PB_DOWN = 0x0002, PB_LEFT = 0x0004, PB_RIGHT = 0x0008,
    PB_START = 0x0010, PB_BACK = 0x0020, PB_LTHUMB = 0x0040, PB_RTHUMB = 0x0080,
    PB_LB = 0x0100, PB_RB = 0x0200, PB_GUIDE = 0x0400,
    PB_A = 0x1000, PB_B = 0x2000, PB_X = 0x4000, PB_Y = 0x8000
};

struct PadState {
    bool     connected = false;
    uint16_t buttons = 0;        // PadButton 位组合
    int      lx = 0, ly = 0;     // 左摇杆 -32768..32767
    int      rx = 0, ry = 0;
    uint8_t  lt = 0, rt = 0;     // 扳机 0..255
};

// 手柄按钮 → 模拟器按钮位（KEY_*）。0 = 不映射。
struct PadMap {
    uint16_t bit[16] = {};       // 下标 = PadButton 的位序号（0..15）
    PadMap();                    // 装上默认映射
    bool Load(const char* path); // pad.json（存在则覆盖）
    bool Save(const char* path) const;
    static const char* DefaultPath();          // "pad.json"
    static const char* ButtonName(int bitIndex);   // "A"/"LB"/"DpadUp"…
    std::string Describe() const;
};

// 把一次手柄采样折算成 keymask（与键盘的 InputState.keymask 同一约定）。
//   deadzone：摇杆死区（默认 8000/32767，约 24%）
uint16_t PadToKeymask(const PadState& st, const PadMap& map, int deadzone = 8000);

// 摇杆 → 方向位（纯函数，便于断言遮挡/死区/斜向）
uint16_t PadStickToDpad(int lx, int ly, int deadzone);
// ★ 第 427 轮：摇杆死区曲线 —— 过死区后把 [dead, 32767] 线性映射回 [0, 32767]。
//   为什么需要：硬切（<=dead 就 0、>dead 就满）在临界点会"抖"——手指刚过线就满速，
//   轻推走不动、稍推就冲出去。线性重标定后，输出与"推杆幅度"成正比。纯函数，考卷可断言。
int  PadApplyDeadzone(int raw, int deadzone);
// 带曲线的摇杆 → 方向位（内部先做 PadApplyDeadzone，再按 8000 阈值判方向）
uint16_t PadStickToDpadCurved(int lx, int ly, int deadzone);

// 运行时封装：动态加载 XInput 并轮询
class Gamepad {
public:
    bool Poll();                 // 每帧调用；返回"是否有手柄连接"
    bool Connected() const { return mState.connected; }
    const PadState& State() const { return mState; }
    void SetIndex(int i) { mIndex = i; mLoaded = false; }   // 0..3
    int  Index() const { return mIndex; }
    const char* DllName() const { return mDll; }            // 实际加载到哪个 DLL

private:
    bool Load();
    PadState mState;
    int  mIndex = 0;
    bool mLoaded = false;
    bool mTried = false;
    const char* mDll = "(未加载)";
};
