// ============================================================================
// keymap.h —— ★ 第 136 轮：快捷键表（可改键 / 可禁用 / 冲突检测）
//
//   为什么值得单独一层：快捷键原来散落在 UiUpdate 里的十几个 `KeyEdge(VK_F6)`，
//   于是必然出现两类问题——"想改键得改代码"和"改了键但某处没跟着生效"。
//   这里把"动作 → 虚拟键码"做成一张**数据表**，并且：
//     · 可持久化（keymap.json，与 theme/display/library 同风格）
//     · 可禁用（禁用 = 该动作**不响应**，而不是把键改成占位符）
//     · 改键时做冲突检测（同一个键绑两个动作 → 拒绝，并告诉调用方被谁占了）
//
//   ★ 判定口径：`VkName` 只给人类看的短名（"F1"/"Tab"/"A"/"/"），考卷据此断言表格没写错。
// ============================================================================
#pragma once
#include <string>
#include <vector>

enum KeyAction {
    KA_NONE = 0,
    KA_HOME,          // 主界面（游戏库）
    KA_SETTINGS,      // 设置面板
    KA_CHEATS,        // 金手指面板
    KA_OVERLAY,       // 暂停菜单
    KA_SCREENSHOT,    // 截图
    KA_SAVE_STATE,    // 即时存档
    KA_LOAD_STATE,    // 即时读档
    KA_SLOT_PREV,     // 上一个存档槽
    KA_SLOT_NEXT,     // 下一个存档槽
    KA_SPEED_UP,      // 加速（档位）
    KA_SPEED_DOWN,    // 减速（档位）
    KA_TURBO,         // ★ 快进（不限速，按住/切换）
    KA_STEP,          // ★ 逐帧步进（暂停时生效）
    KA_REWIND,        // ★ 倒带（回退一个快照间隔）
    KA_VOL_UP,
    KA_VOL_DOWN,
    KA_COUNT
};

struct KeyBinding {
    KeyAction   action = KA_NONE;
    const char* id = "";         // 配置文件里的键名（稳定，不随 UI 改）
    const char* name = "";       // 面板里显示的中文名
    int         vk = 0;          // 虚拟键码（Win32 VK_*）
    bool        enabled = true;  // 禁用后该动作不响应
};

class KeyMap {
public:
    KeyMap();                                   // 装上默认表
    bool Load(const char* path);                // 覆盖默认（文件不存在 = 用默认，返回 false 但不算错）
    bool Save(const char* path) const;
    static const char* DefaultPath();           // "keymap.json"

    const std::vector<KeyBinding>& Bindings() const { return mB; }
    int  IndexOf(KeyAction a) const;            // -1 = 没有
    int  Vk(KeyAction a) const;                 // 0 = 没有
    bool Enabled(KeyAction a) const;
    void SetEnabled(KeyAction a, bool on);

    // 改键：vk 已被**别的**动作占用 ⇒ 拒绝并返回占用者（nullptr = 成功）
    const KeyBinding* Bind(KeyAction a, int vk);
    // ★ 第 295 轮：冲突总览 —— 同一个 VK 被多个**启用中**的动作占用
    //   返回冲突组数；groups 非空时按 "键名=动作1,动作2" 追加描述
    int  Conflicts(std::vector<std::string>* groups) const;
    // 冲突检测：这个键当前被谁占（返回动作，无则 KA_NONE）
    KeyAction OccupiedBy(int vk) const;

    static const char* VkName(int vk);          // 短名（"F1"/"Tab"/"Space"/"A"/"Esc"/"?"）
    static int         VkFromName(const char* s);   // 反解（配置文件读回用）
    std::string        Describe() const;        // 日志一行摘要

private:
    std::vector<KeyBinding> mB;
};
