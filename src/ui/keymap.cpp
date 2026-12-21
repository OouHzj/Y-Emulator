// keymap.cpp —— 快捷键表实现（★ 第 136 轮）
//   只依赖标准库与 Win32 的 VK_* 常量；不碰 UI 绘制，便于考卷直接断言。
#include "keymap.h"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

// 默认键位（与 R135 之前的行为**逐一对应**，改这一层不能顺手改用户习惯）
static const struct { KeyAction a; const char* id; const char* name; int vk; } kDefaults[] = {
    { KA_HOME,       "home",        "主界面（游戏库）", 'T' /* 占位，下面覆盖 */ },
    { KA_SETTINGS,   "settings",    "设置面板",         VK_F1 },
    { KA_CHEATS,     "cheats",      "金手指面板",       VK_F2 },
    { KA_OVERLAY,    "overlay",     "暂停菜单",         VK_ESCAPE },
    { KA_SCREENSHOT, "screenshot",  "截图",             VK_F8 },
    { KA_SAVE_STATE, "save_state",  "即时存档",         VK_F6 },
    { KA_LOAD_STATE, "load_state",  "即时读档",         VK_F7 },
    { KA_SLOT_PREV,  "slot_prev",   "上一个存档槽",     VK_F9 },
    { KA_SLOT_NEXT,  "slot_next",   "下一个存档槽",     VK_F10 },
    { KA_SPEED_UP,   "speed_up",    "加速",             VK_OEM_PLUS },
    { KA_SPEED_DOWN, "speed_down",  "减速",             VK_OEM_MINUS },
    { KA_TURBO,      "turbo",       "快进（不限速）",   VK_F11 },
    { KA_STEP,       "step",        "逐帧步进",         VK_F12 },
    { KA_REWIND,     "rewind",      "倒带",             VK_F4 },
    { KA_VOL_UP,     "vol_up",      "音量+",            0xDD /* ] */ },
    { KA_VOL_DOWN,   "vol_down",    "音量-",            0xDB /* [ */ },
};

KeyMap::KeyMap()
{
    mB.clear();
    for (const auto& d : kDefaults) {
        KeyBinding b;
        b.action = d.a; b.id = d.id; b.name = d.name; b.vk = d.vk; b.enabled = true;
        // 主界面的默认键是 Tab（VK_TAB），在表里直接写死更清楚
        if (d.a == KA_HOME) b.vk = VK_TAB;
        mB.push_back(b);
    }
}

const char* KeyMap::DefaultPath() { return "keymap.json"; }

int KeyMap::IndexOf(KeyAction a) const
{
    for (size_t i = 0; i < mB.size(); i++) if (mB[i].action == a) return (int)i;
    return -1;
}

int KeyMap::Vk(KeyAction a) const
{
    const int i = IndexOf(a);
    return (i >= 0) ? mB[i].vk : 0;
}

bool KeyMap::Enabled(KeyAction a) const
{
    const int i = IndexOf(a);
    return (i >= 0) ? mB[i].enabled : false;
}

void KeyMap::SetEnabled(KeyAction a, bool on)
{
    const int i = IndexOf(a);
    if (i >= 0) mB[i].enabled = on;
}

KeyAction KeyMap::OccupiedBy(int vk) const
{
    if (!vk) return KA_NONE;
    for (const auto& b : mB) if (b.vk == vk) return b.action;
    return KA_NONE;
}

const KeyBinding* KeyMap::Bind(KeyAction a, int vk)
{
    const int i = IndexOf(a);
    if (i < 0 || vk == 0) return nullptr;
    // 冲突：别的动作已经占了同一个键 ⇒ 拒绝（返回占用者，让调用方报出"被谁占了"）
    for (const auto& b : mB) {
        if (b.action != a && b.vk == vk) return &b;
    }
    mB[i].vk = vk;
    return nullptr;
}

// ---------------------------------------------------------------- 键名
// ★ 第 137 轮修正（考卷 K13/K26 抓到的真 bug）：原来 VkName 返回**同一个 static 缓冲区**，
//   而 VkFromName 内部又循环调用 VkName 去比对 ⇒ 两边指向同一块内存，
//   比较恒等 ⇒ 任何名字都被解成同一个键（读 keymap.json 时键位全错）。
//   现在做成**显式名字表**：VkName 只在表里查（表里没有的走 4 个轮换缓冲区），
//   VkFromName 完全不调用 VkName，而是查表 + 解析 "VKxx" + 单字符。
namespace {
struct KeyName { const char* n; int vk; };
const KeyName kKeyNames[] = {
    { "F1", VK_F1 }, { "F2", VK_F2 }, { "F3", VK_F3 }, { "F4", VK_F4 },
    { "F5", VK_F5 }, { "F6", VK_F6 }, { "F7", VK_F7 }, { "F8", VK_F8 },
    { "F9", VK_F9 }, { "F10", VK_F10 }, { "F11", VK_F11 }, { "F12", VK_F12 },
    { "Tab", VK_TAB }, { "Esc", VK_ESCAPE }, { "Enter", VK_RETURN }, { "Space", VK_SPACE },
    { "Backspace", VK_BACK }, { "Delete", VK_DELETE }, { "Insert", VK_INSERT },
    { "=", VK_OEM_PLUS }, { "-", VK_OEM_MINUS }, { "/", VK_OEM_2 },
    { "[", 0xDB }, { "]", 0xDD }, { ";", 0xBA }, { "'", 0xDE },
    { "Up", VK_UP }, { "Down", VK_DOWN }, { "Left", VK_LEFT }, { "Right", VK_RIGHT },
};
const int kKeyNameCount = (int)(sizeof(kKeyNames) / sizeof(kKeyNames[0]));
}  // namespace

const char* KeyMap::VkName(int vk)
{
    for (int i = 0; i < kKeyNameCount; i++) if (kKeyNames[i].vk == vk) return kKeyNames[i].n;
    // 单字母/数字：轮换 4 个缓冲区，避免"取两个名字互相覆盖"
    static char bufs[4][8];
    static int  turn = 0;
    char* b = bufs[turn = (turn + 1) & 3];
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) { b[0] = (char)vk; b[1] = 0; return b; }
    snprintf(b, sizeof(bufs[0]), "VK%02X", vk & 0xFF);
    return b;
}

int KeyMap::VkFromName(const char* s)
{
    if (!s || !s[0]) return 0;
    for (int i = 0; i < kKeyNameCount; i++) if (!strcmp(kKeyNames[i].n, s)) return kKeyNames[i].vk;
    if (s[1] == 0) {
        const char c = s[0];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return (int)(unsigned char)c;
    }
    if (s[0] == 'V' && s[1] == 'K' && s[2] && s[3]) {
        int v = 0;
        for (int i = 2; i < 4; i++) {
            const char c = s[i];
            int d = -1;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
            if (d < 0) return 0;
            v = v * 16 + d;
        }
        return v ? v : 0;
    }
    return 0;
}
std::string KeyMap::Describe() const
{
    std::string s;
    char b[64];
    for (const auto& k : mB) {
        snprintf(b, sizeof(b), "%s=%s%s ", k.name, VkName(k.vk), k.enabled ? "" : "(禁用)");
        s += b;
    }
    return s;
}

// ---------------------------------------------------------------- 持久化
bool KeyMap::Save(const char* path) const
{
    FILE* f = fopen(path ? path : DefaultPath(), "wb");
    if (!f) return false;
    fprintf(f, "{\n  \"_comment\": \"快捷键（第 136 轮）。key 为键名，enabled 0/1\",\n  \"keys\": [\n");
    for (size_t i = 0; i < mB.size(); i++) {
        fprintf(f, "    {\"id\": \"%s\", \"key\": \"%s\", \"enabled\": %d}%s\n",
                mB[i].id, VkName(mB[i].vk), mB[i].enabled ? 1 : 0,
                (i + 1 < mB.size()) ? "," : "");
    }
    fprintf(f, "  ]\n}\n");
    fclose(f);
    return true;
}

// 从一行取 "key": "..."（够用；键名不含引号）
static bool GetStrField(const std::string& line, const char* key, std::string* out)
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

static bool GetIntField(const std::string& line, const char* key, long long* out)
{
    const std::string pat = std::string("\"") + key + "\":";
    size_t p = line.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) p++;
    if (p >= line.size() || line[p] < '0' || line[p] > '9') return false;
    long long v = 0;
    while (p < line.size() && line[p] >= '0' && line[p] <= '9') v = v * 10 + (line[p++] - '0');
    *out = v;
    return true;
}

bool KeyMap::Load(const char* path)
{
    FILE* f = fopen(path ? path : DefaultPath(), "rb");
    if (!f) return false;                 // 没有配置文件 = 用默认（不是错误）
    char buf[512];
    int applied = 0;
    while (fgets(buf, sizeof(buf), f)) {
        std::string line(buf);
        std::string id, key;
        if (!GetStrField(line, "id", &id)) continue;
        if (!GetStrField(line, "key", &key)) continue;
        const int vk = VkFromName(key.c_str());
        if (!vk) continue;
        for (auto& b : mB) {
            if (id == b.id) { b.vk = vk; break; }
        }
        long long en = 1;
        if (GetIntField(line, "enabled", &en)) {
            for (auto& b : mB) if (id == b.id) b.enabled = (en != 0);
        }
        applied++;
    }
    fclose(f);
    return applied > 0;
}

// ★ 第 295 轮：冲突总览
int KeyMap::Conflicts(std::vector<std::string>* groups) const
{
    int n = 0;
    for (size_t i = 0; i < mB.size(); i++) {
        if (!mB[i].enabled || mB[i].vk == 0) continue;
        std::string names;
        int cnt = 0;
        for (size_t j = 0; j < mB.size(); j++) {
            if (j == i) continue;
            if (!mB[j].enabled || mB[j].vk != mB[i].vk) continue;
            if (!names.empty()) names += ",";
            names += mB[j].name ? mB[j].name : "?";
            cnt++;
        }
        if (cnt == 0) continue;
        // 只报一次：i 必须是该 VK 组里下标最小的那个
        bool first = true;
        for (size_t j = 0; j < i; j++)
            if (mB[j].enabled && mB[j].vk == mB[i].vk) { first = false; break; }
        if (!first) continue;
        n++;
        if (groups) {
            std::string line = std::string(VkName(mB[i].vk)) + "=" + (mB[i].name ? mB[i].name : "?") + "," + names;
            groups->push_back(line);
        }
    }
    return n;
}
