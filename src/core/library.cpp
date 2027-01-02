// library.cpp —— 游戏库实现（★ 第 133 轮）
//   只依赖 C 标准库与 std::string/vector：无 Windows API、无全局状态，便于考卷直接构造断言。
#include "library.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>

#ifdef _WIN32
#ifdef _WIN32
#include <windows.h>          // FindFirstFileA（ScanDir）
#else
#include <sys/stat.h>         // R1275: 非 Windows 用 stat 判断存在
#endif
#endif

// ---------------------------------------------------------------- 路径/标题
static std::string LowerAscii(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

static std::string ExtOf(const std::string& p)
{
    size_t dot = p.find_last_of('.');
    size_t sep = p.find_last_of("\\/");
    if (dot == std::string::npos || (sep != std::string::npos && dot < sep)) return std::string();
    return LowerAscii(p.substr(dot + 1));
}

static std::string BaseName(const std::string& p)
{
    size_t sep = p.find_last_of("\\/");
    return (sep == std::string::npos) ? p : p.substr(sep + 1);
}

const char* GameLibrary::CoreIdForPath(const std::string& p)
{
    const std::string e = ExtOf(p);
    if (e == "nds" || e == "dsi")                    return "nds";
    if (e == "gba")                                  return "gba";
    if (e == "gb" || e == "gbc")                     return "gb";
    if (e == "nes" || e == "fds")                    return "nes";
    if (e == "md" || e == "gen" || e == "smd" || e == "bin") return "md";
    if (e == "pce" || e == "tg16" || e == "sgx")     return "pce";
    if (e == "ws" || e == "wsc")                     return "wsc";
    if (e == "ngp" || e == "ngc")                    return "ngp";
    if (e == "vb"  || e == "vboy")                   return "vb";
    if (e == "elf" || e == "prx" || e == "psp")      return "psp";
    if (e == "sfc" || e == "smc" || e == "swc")      return "sfc";
    if (e == "psx" || e == "ps-exe" || e == "psexe" ||
        e == "iso" || e == "cue" || e == "chd" || e == "m3u") return "psx";
    if (e == "n64" || e == "z64" || e == "v64")      return "n64";
    if (e == "sms" || e == "gg")                     return "sms";
    if (e == "msx")                                  return "msx";
    if (e == "tap" || e == "sna" || e == "z80")      return "zx";
    if (e == "com")                                  return "dos";
    return "";
}

std::string GameLibrary::TitleForPath(const std::string& p)
{
    std::string b = BaseName(p);
    size_t dot = b.find_last_of('.');
    if (dot != std::string::npos) b = b.substr(0, dot);
    return b;
}

// ---------------------------------------------------------------- 持久化
const char* GameLibrary::DefaultPath() { return "library.json"; }

// 极简 JSON：一个 entries 数组，每条一个对象，字段都是 "key": value 形式（不嵌套）
bool GameLibrary::Save(const char* path) const
{
    FILE* f = fopen(path ? path : DefaultPath(), "wb");
    if (!f) return false;
    fprintf(f, "{\n  \"_comment\": \"游戏库（第 133 轮）。path 相对工作目录；lastPlayedSec 为 Unix 秒\",\n");
    fprintf(f, "  \"entries\": [\n");
    for (size_t i = 0; i < mEntries.size(); i++) {
        const GameEntry& e = mEntries[i];
        fprintf(f, "    {\"path\": \"%s\", \"title\": \"%s\", \"core\": \"%s\", "
                   "\"lastPlayed\": %lld, \"plays\": %d, \"playSec\": %lld, \"fav\": %d, "
                   "\"tags\": \"%s\", \"cover\": \"%s\"}%s\n",
                e.path.c_str(), e.title.c_str(), e.coreId.c_str(),
                e.lastPlayedSec, e.playCount, e.totalPlaySec, e.favorite ? 1 : 0,
                e.tags.c_str(), e.coverPath.c_str(),
                (i + 1 < mEntries.size()) ? "," : "");
    }
    fprintf(f, "  ],\n  \"sort\": %d\n}\n", mSortMode);   // ★ 第 280 轮：排序偏好
    fclose(f);
    return true;
}

// 从一行里取 "key": 后面的字符串或整数（够用；不处理转义，路径里不会有引号）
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

static bool GetInt(const std::string& line, const char* key, long long* out)
{
    const std::string pat = std::string("\"") + key + "\":";
    size_t p = line.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    while (p < line.size() && (line[p] == ' ' || line[p] == '\t')) p++;
    bool neg = false;
    if (p < line.size() && line[p] == '-') { neg = true; p++; }
    if (p >= line.size() || line[p] < '0' || line[p] > '9') return false;
    long long v = 0;
    while (p < line.size() && line[p] >= '0' && line[p] <= '9') v = v * 10 + (line[p++] - '0');
    *out = neg ? -v : v;
    return true;
}

bool GameLibrary::Load(const char* path)
{
    FILE* f = fopen(path ? path : DefaultPath(), "rb");
    if (!f) return false;                         // 文件不存在 = 空库（不是错误）
    mEntries.clear();
    char buf[4096];
    while (fgets(buf, sizeof(buf), f)) {
        std::string line(buf);
        GameEntry e;
        {   // ★ 第 280 轮：sort 可能在 entries 之外（行尾最后一个字段），必须先读
            long long sv = 0;
            if (GetInt(line, "sort", &sv)) mSortMode = (int)sv;
        }
        if (!GetStr(line, "path", &e.path)) continue;      // 不是条目行
        if (!GetStr(line, "title", &e.title)) e.title = TitleForPath(e.path);
        if (!GetStr(line, "core", &e.coreId)) e.coreId = CoreIdForPath(e.path);
        long long v = 0;
        if (GetInt(line, "lastPlayed", &v)) e.lastPlayedSec = v;
        if (GetInt(line, "plays", &v))      e.playCount = (int)v;
        if (GetInt(line, "playSec", &v))    e.totalPlaySec = v;
        if (GetInt(line, "fav", &v))        e.favorite = (v != 0);
        GetStr(line, "tags", &e.tags);                    // ★ 第 281 轮：标签（可缺省）
        GetStr(line, "cover", &e.coverPath);              // 自动封面缩略图路径（可缺省）
        mEntries.push_back(e);
    }
    fclose(f);
    return true;
}

// ---------------------------------------------------------------- 扫描
static bool IsGameFile(const std::string& p) { return GameLibrary::CoreIdForPath(p)[0] != 0; }

int GameLibrary::ScanDir(const std::string& dir)
{
    // ★ 第 134 轮修正：原来用 FindFirstFileA，拿到的文件名是 **ANSI(GBK)**，
    //   而全工程的路径都是 UTF-8（FileOpenUTF8 等）——两者混用会让中文卡带
    //   "扫得到但按 UTF-8 名字找不到"（表现为主界面列出乱码名、Enter 启动失败）。
    //   改用宽字符 API + 显式转 UTF-8。
#ifdef _WIN32
    auto U8ToW = [](const std::string& s) {
        int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        std::wstring w(n > 0 ? n - 1 : 0, L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
        return w;
    };
    auto WToU8 = [](const std::wstring& w) {
        int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string s(n > 0 ? n - 1 : 0, '\0');
        if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
        return s;
    };

    std::wstring wdir = U8ToW(dir);
    if (!wdir.empty() && wdir.back() != L'/' && wdir.back() != L'\\') wdir += L"/";
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((wdir + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;
    int added = 0;
    do {
        const std::wstring name(fd.cFileName);
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (name != L"." && name != L"..")
                added += ScanDir(WToU8(wdir + name));          // 下钻一层（rom/nds/ 之类）
            continue;
        }
        const std::string full = WToU8(wdir + name);
        if (!IsGameFile(full)) continue;
        if (FindByPath(full) < 0) {
            GameEntry e;
            e.path = full;
            e.title = TitleForPath(full);
            e.coreId = CoreIdForPath(full);
            mEntries.push_back(e);
            added++;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return added;
#else
    (void)dir;
    return -1;
#endif
}

// ---------------------------------------------------------------- 查询
int GameLibrary::FindByPath(const std::string& path) const
{
    const std::string want = LowerAscii(path);
    const std::string wantBase = LowerAscii(BaseName(path));
    for (size_t i = 0; i < mEntries.size(); i++) {
        // 先按整路径比；再按文件名比（用户可能从别的目录用 --rom 起了同一个游戏）
        if (LowerAscii(mEntries[i].path) == want) return (int)i;
        if (LowerAscii(BaseName(mEntries[i].path)) == wantBase) return (int)i;
    }
    return -1;
}

std::vector<int> GameLibrary::Recent(int cap) const
{
    std::vector<int> idx;
    for (size_t i = 0; i < mEntries.size(); i++)
        if (mEntries[i].lastPlayedSec > 0) idx.push_back((int)i);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) {
        if (mEntries[a].lastPlayedSec != mEntries[b].lastPlayedSec)
            return mEntries[a].lastPlayedSec > mEntries[b].lastPlayedSec;
        return mEntries[a].title < mEntries[b].title;          // 同秒时按名字，保证稳定
    });
    if (cap > 0 && (int)idx.size() > cap) idx.resize((size_t)cap);
    return idx;
}

std::vector<int> GameLibrary::Favorites() const
{
    std::vector<int> idx;
    for (size_t i = 0; i < mEntries.size(); i++) if (mEntries[i].favorite) idx.push_back((int)i);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return mEntries[a].title < mEntries[b].title; });
    return idx;
}

std::vector<int> GameLibrary::All() const
{
    std::vector<int> idx;
    for (size_t i = 0; i < mEntries.size(); i++) idx.push_back((int)i);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return mEntries[a].title < mEntries[b].title; });
    return idx;
}

// ★ 第 253 轮：按核过滤（保持传入顺序）
std::vector<int> GameLibrary::FilterCore(const std::vector<int>& in, const std::string& coreId) const
{
    if (coreId.empty()) return in;
    std::vector<int> out;
    for (int i : in) {
        if (i >= 0 && i < (int)mEntries.size() && mEntries[i].coreId == coreId) out.push_back(i);
    }
    return out;
}

// ★ 第 275 轮：检索小语言解析（独立结构，便于逐字段断言）
struct GameQuery {
    std::string core;              // core:nds
    int  favOnly = 0;              // fav / fav:1
    int  playedOnly = 0;           // played
    std::vector<std::string> terms;    // 必须包含
    std::vector<std::string> excludes; // -term
    std::vector<std::string> plusTags;   // +标签（★ 第 281 轮）
    std::vector<std::string> minusTags;  // -标签（★ 第 281 轮，优先按标签判定）
};

static GameQuery ParseGameQuery(const std::string& q)
{
    GameQuery gq;
    size_t i = 0;
    while (i < q.size()) {
        while (i < q.size() && (q[i] == ' ' || q[i] == '\t')) i++;
        size_t j = i;
        while (j < q.size() && q[j] != ' ' && q[j] != '\t') j++;
        std::string tok = q.substr(i, j - i);
        i = j;
        if (tok.empty()) continue;
        const std::string low = LowerAscii(tok);
        if (low.compare(0, 5, "core:") == 0) { gq.core = low.substr(5); }
        else if (low == "fav" || low == "fav:1" || low == "fav:true") { gq.favOnly = 1; }
        else if (low == "played") { gq.playedOnly = 1; }
        else if (!tok.empty() && tok[0] == '+') { gq.plusTags.push_back(LowerAscii(tok.substr(1))); }
        else if (!tok.empty() && tok[0] == '-' && tok.size() > 1) {
            const std::string t = LowerAscii(tok.substr(1));
            gq.minusTags.push_back(t);      // ★ 第 281 轮：`-x` 同时按标题与标签排除
            gq.excludes.push_back(t);
        }
        else { gq.terms.push_back(low); }
    }
    return gq;
}

std::vector<int> GameLibrary::FilterSmart(const std::vector<int>& in, const std::string& q) const
{
    const GameQuery gq = ParseGameQuery(q);
    std::vector<int> out;
    for (int i : in) {
        if (i < 0 || i >= (int)mEntries.size()) continue;
        const GameEntry& e = mEntries[i];
        if (!gq.core.empty() && LowerAscii(e.coreId) != gq.core) continue;
        if (gq.favOnly && !e.favorite) continue;
        if (gq.playedOnly && e.playCount <= 0) continue;
        const std::string title = LowerAscii(e.title);
        const std::string tags = LowerAscii(e.tags);
        bool ok = true;
        // ★ 第 281 轮：关键词同时匹配标题与标签；`+标签` 必含、`-标签` 排除
        for (const auto& t : gq.plusTags) if (!HasTag(tags, t)) { ok = false; break; }
        if (ok) for (const auto& t : gq.minusTags) if (HasTag(tags, t)) { ok = false; break; }
        if (ok) for (const auto& t : gq.terms)
            if (title.find(t) == std::string::npos && tags.find(t) == std::string::npos) { ok = false; break; }
        if (ok) {
            for (const auto& t : gq.excludes)
                if (title.find(t) != std::string::npos || tags.find(t) != std::string::npos) { ok = false; break; }
        }
        if (ok) out.push_back(i);
    }
    return out;
}

std::vector<int> GameLibrary::Filter(const std::vector<int>& in, const std::string& q) const
{
    if (q.empty()) return in;
    const std::string qq = LowerAscii(q);
    std::vector<int> out;
    for (int i : in) {
        if (i < 0 || i >= (int)mEntries.size()) continue;
        if (LowerAscii(mEntries[i].title).find(qq) != std::string::npos ||
            LowerAscii(mEntries[i].coreId).find(qq) != std::string::npos) out.push_back(i);
    }
    return out;
}

// ---------------------------------------------------------------- 主界面选中/滚动
int GameLibrary::ClampSel(int sel, int count)
{
    if (count <= 0) return 0;
    if (sel < 0) return 0;
    if (sel >= count) return count - 1;
    return sel;
}

// 可见窗口 [top, top+visible)；选中项超界就把窗口推过去（一次只推一格，滚动才跟手）
int GameLibrary::ScrollTop(int sel, int count, int visible)
{
    if (count <= 0 || visible <= 0) return 0;
    sel = ClampSel(sel, count);
    int top = 0;                    // 注意：这里只从"当前未知"出发，调用方自己保存 top
    // 规则：选中项在上方越界时 top=sel；在下方越界时 top=sel-visible+1
    //       为了让本函数是纯函数，故意不接收旧 top —— 返回"能让 sel 可见的一个规范 top"。
    if (sel < top) top = sel;
    if (sel >= top + visible) top = sel - visible + 1;
    if (top > count - visible) top = count - visible;
    if (top < 0) top = 0;
    return top;
}

// ---------------------------------------------------------------- 变更
int GameLibrary::Ensure(const std::string& path)
{
    int i = FindByPath(path);
    if (i >= 0) return i;
    GameEntry e;
    e.path = path;
    e.title = TitleForPath(path);
    e.coreId = CoreIdForPath(path);
    mEntries.push_back(e);
    return (int)mEntries.size() - 1;
}

int GameLibrary::Touch(const std::string& path)
{
    const int i = Ensure(path);
    mEntries[i].lastPlayedSec = (long long)time(nullptr);
    mEntries[i].playCount++;
    return i;
}

int GameLibrary::ToggleFavorite(const std::string& path)
{
    const int i = FindByPath(path);
    if (i < 0) return -1;
    mEntries[i].favorite = !mEntries[i].favorite;
    return mEntries[i].favorite ? 1 : 0;
}

int GameLibrary::UpsertWithMeta(const std::string& path, const std::string& title, const std::string& coreId)
{
    const int i = Touch(path);
    if (i >= 0 && i < (int)mEntries.size()) {
        if (!title.empty()) mEntries[(size_t)i].title = title;
        if (!coreId.empty()) mEntries[(size_t)i].coreId = coreId;
    }
    return i;
}

bool GameLibrary::RemoveByPath(const std::string& path)
{
    const int i = FindByPath(path);
    if (i < 0) return false;
    mEntries.erase(mEntries.begin() + i);
    return true;
}

// ---- ★ 第 279 轮：增量扫描 / 清理 ----

bool GameLibrary::FileExistsUTF8(const std::string& path)
{
#ifdef _WIN32
    const int n = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (n <= 0) return false;
    std::wstring w(n - 1, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], n);
    const DWORD a = GetFileAttributesW(w.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
#else
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fclose(f);
    return true;
#endif
}

std::vector<int> GameLibrary::Missing() const
{
    std::vector<int> out;
    for (size_t i = 0; i < mEntries.size(); i++)
        if (!FileExistsUTF8(mEntries[i].path)) out.push_back((int)i);
    return out;
}

GameLibrary::ScanStats GameLibrary::ScanDirEx(const std::string& dir)
{
    ScanStats st;
    // 先按老办法补新（复用既有实现，中文路径已处理好）
    const int before = Size();
    const int added = ScanDir(dir);
    if (added < 0) { st.dirMissing = true; return st; }
    st.added = added;

    // 统计本次目录里"看到"的卡带数 + 已有条目里"已消失"的数
    std::string prefix = dir;
    if (!prefix.empty() && prefix.back() != '/' && prefix.back() != '\\') prefix += "/";
    for (const GameEntry& e : mEntries) {
        if (e.path.compare(0, prefix.size(), prefix) != 0) continue;
        if (FileExistsUTF8(e.path)) st.scanned++;
        else st.missing++;
    }
    (void)before;
    return st;
}

int GameLibrary::PruneMissing(const std::string& dir, std::vector<std::string>* removed)
{
    std::string prefix = dir;
    if (!prefix.empty() && prefix.back() != '/' && prefix.back() != '\\') prefix += "/";
    int n = 0;
    for (size_t i = 0; i < mEntries.size();) {
        const GameEntry& e = mEntries[i];
        const bool inScope = (prefix.empty() || e.path.compare(0, prefix.size(), prefix) == 0);
        if (inScope && !FileExistsUTF8(e.path)) {
            if (removed) removed->push_back(e.path);
            mEntries.erase(mEntries.begin() + i);
            n++;
        } else i++;
    }
    return n;
}

// ---- ★ 第 280 轮：排序 ----

const char* GameLibrary::SortModeName(int m)
{
    switch (m) {
        case 1: return "自然序";
        case 2: return "最近游玩";
        case 3: return "游玩次数";
        default: return "标题";
    }
}

int GameLibrary::NaturalCompare(const std::string& a, const std::string& b)
{
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const bool da = (a[i] >= '0' && a[i] <= '9');
        const bool db = (b[j] >= '0' && b[j] <= '9');
        if (da && db) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && a[i2] >= '0' && a[i2] <= '9') i2++;
            while (j2 < b.size() && b[j2] >= '0' && b[j2] <= '9') j2++;
            // 跳过前导零，再按长度 + 逐位比（避免溢出）
            size_t ia = i, jb = j;
            while (ia + 1 < i2 && a[ia] == '0') ia++;
            while (jb + 1 < j2 && b[jb] == '0') jb++;
            const size_t la = i2 - ia, lb = j2 - jb;
            if (la != lb) return la < lb ? -1 : 1;
            for (size_t k = 0; k < la; k++) {
                if (a[ia + k] != b[jb + k]) return a[ia + k] < b[jb + k] ? -1 : 1;
            }
            i = i2; j = j2;
            continue;
        }
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[j];
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb - 'A' + 'a');
        if (ca != cb) return ca < cb ? -1 : 1;
        i++; j++;
    }
    if (i < a.size()) return 1;
    if (j < b.size()) return -1;
    return 0;
}

std::vector<int> GameLibrary::Sorted(std::vector<int> in, int mode, bool favFirst) const
{
    const GameLibrary& self = *this;
    auto less = [&](int ia, int ib) {
        const GameEntry& a = self.mEntries[ia];
        const GameEntry& b = self.mEntries[ib];
        if (favFirst && a.favorite != b.favorite) return a.favorite;   // 收藏永远在前
        switch (mode) {
            case 1: {
                const int r = NaturalCompare(a.title, b.title);
                if (r != 0) return r < 0;
                return a.path < b.path;                                 // 稳定：同名按路径
            }
            case 2:
                if (a.lastPlayedSec != b.lastPlayedSec) return a.lastPlayedSec > b.lastPlayedSec;
                break;
            case 3:
                if (a.playCount != b.playCount) return a.playCount > b.playCount;
                break;
            default: {
                const int r = NaturalCompare(a.title, b.title);
                if (r != 0) return r < 0;
                return a.path < b.path;
            }
        }
        return a.path < b.path;
    };
    for (size_t i = 1; i < in.size(); i++) {          // 插入排序（条目量级很小，稳定且无依赖）
        const int key = in[i];
        size_t j = i;
        while (j > 0 && less(key, in[j - 1])) { in[j] = in[j - 1]; j--; }
        in[j] = key;
    }
    return in;
}

// ---- ★ 第 281 轮：标签工具 ----

std::vector<std::string> GameLibrary::SplitTags(const std::string& tags)
{
    std::vector<std::string> out;
    size_t i = 0;
    while (i < tags.size()) {
        size_t j = tags.find(',', i);
        std::string t = tags.substr(i, (j == std::string::npos) ? std::string::npos : j - i);
        while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.erase(t.begin());
        while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
        if (!t.empty()) out.push_back(t);
        if (j == std::string::npos) break;
        i = j + 1;
    }
    return out;
}

bool GameLibrary::HasTag(const std::string& tags, const std::string& tag)
{
    const std::string want = LowerAscii(tag);
    for (const std::string& t : SplitTags(tags)) if (LowerAscii(t) == want) return true;
    return false;
}

std::string GameLibrary::AddTag(const std::string& tags, const std::string& tag)
{
    std::string t = tag;
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.erase(t.begin());
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
    if (t.empty()) return tags;
    if (t.find(',') != std::string::npos) return tags;      // 标签里不允许逗号（会把表拆坏）
    if (HasTag(tags, t)) return tags;
    if (tags.empty()) return t;
    std::string out = tags;
    if (out.back() != ',') out += ",";
    out += t;
    return out;
}

std::string GameLibrary::RemoveTag(const std::string& tags, const std::string& tag)
{
    const std::string want = LowerAscii(tag);
    std::string out;
    for (const std::string& t : SplitTags(tags)) {
        if (LowerAscii(t) == want) continue;
        if (!out.empty()) out += ",";
        out += t;
    }
    return out;
}

const std::vector<std::string>& GameLibrary::PresetTags()
{
    static const std::vector<std::string> kTags = {
        "动作", "角色扮演", "策略", "模拟经营", "益智",
        "中文", "经典", "在玩", "通关", "想玩"
    };
    return kTags;
}

int GameLibrary::ToggleTag(const std::string& path, const std::string& tag)
{
    const int i = FindByPath(path);
    if (i < 0) return -1;
    if (HasTag(mEntries[i].tags, tag)) {
        mEntries[i].tags = RemoveTag(mEntries[i].tags, tag);
        return 0;
    }
    mEntries[i].tags = AddTag(mEntries[i].tags, tag);
    return 1;
}

int GameLibrary::AddPlayTime(const std::string& path, long long deltaSec)
{
    if (deltaSec <= 0) return FindByPath(path);
    const int i = Ensure(path);
    if (i < 0) return -1;
    mEntries[i].totalPlaySec += deltaSec;
    return i;
}

int GameLibrary::SetCoverPath(const std::string& path, const std::string& coverPath)
{
    const int i = Ensure(path);
    if (i < 0) return -1;
    mEntries[i].coverPath = coverPath;
    return i;
}

std::string GameLibrary::FormatPlayTime(long long sec)
{
    if (sec <= 0) return "0m";
    if (sec < 60) return "<1m";
    const long long mins = sec / 60;
    if (mins < 60) return std::to_string(mins) + "m";
    const long long hrs = mins / 60;
    const long long rem = mins % 60;
    return std::to_string(hrs) + "h " + std::to_string(rem) + "m";
}

bool GameLibrary::SaveCoverThumbnail565(const std::string& bmpPath, const uint16_t* fb, int w, int h)
{
    if (bmpPath.empty() || !fb || w <= 0 || h <= 0) return false;
    constexpr int kThumbW = 160;
    constexpr int kThumbH = 120;
    constexpr int kRowBytes = kThumbW * 3; // 480, 4 字节对齐
    constexpr int kImgBytes = kRowBytes * kThumbH;
    constexpr int kFileBytes = 54 + kImgBytes;

    std::vector<uint8_t> out((size_t)kFileBytes, 0);
    out[0] = 'B'; out[1] = 'M';
    auto put32 = [&](int at, uint32_t v) {
        out[(size_t)at + 0] = (uint8_t)(v & 0xFFu);
        out[(size_t)at + 1] = (uint8_t)((v >> 8) & 0xFFu);
        out[(size_t)at + 2] = (uint8_t)((v >> 16) & 0xFFu);
        out[(size_t)at + 3] = (uint8_t)((v >> 24) & 0xFFu);
    };
    put32(2, (uint32_t)kFileBytes);
    put32(10, 54u);
    put32(14, 40u);
    put32(18, (uint32_t)kThumbW);
    put32(22, (uint32_t)kThumbH);
    out[26] = 1;
    out[28] = 24;
    put32(34, (uint32_t)kImgBytes);

    // 盒采样缩放 RGB565 -> 160×120 24bpp BGR BMP（自底向上）
    for (int ty = 0; ty < kThumbH; ++ty) {
        const int sy = (ty * h) / kThumbH;
        const int dstRow = (kThumbH - 1 - ty) * kRowBytes;
        for (int tx = 0; tx < kThumbW; ++tx) {
            const int sx = (tx * w) / kThumbW;
            const uint16_t c = fb[(size_t)sy * (size_t)w + (size_t)sx];
            const uint8_t r = (uint8_t)(((c >> 11) & 31u) * 255u / 31u);
            const uint8_t g = (uint8_t)(((c >> 5) & 63u) * 255u / 63u);
            const uint8_t b = (uint8_t)((c & 31u) * 255u / 31u);
            const size_t pos = (size_t)(54 + dstRow + tx * 3);
            out[pos + 0] = b;
            out[pos + 1] = g;
            out[pos + 2] = r;
        }
    }

    FILE* f = fopen(bmpPath.c_str(), "wb");
    if (!f) return false;
    const size_t nw = fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return nw == out.size();
}
