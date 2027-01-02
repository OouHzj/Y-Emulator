// ============================================================================
// library.h —— ★ 第 133 轮：游戏库（最近游玩 / 收藏 / 全部 / 检索）
//
//   为什么要单独一层：主界面、覆盖层、"继续上次"、多端同步都要用同一份"我玩过哪些游戏"。
//   把它做成**纯数据 + 纯函数**（不碰 GDI、不碰全局状态），才能被考卷逐条断言：
//   扫描是否补新条目、最近排序是否稳定、收藏是否持久、检索是否子串匹配。
//
//   持久化：library.json（人手可读，字段少），与 display.json / theme.json 同风格。
//   路径口径：条目里存**相对 ROM 目录的路径**（如 "rom/牧场物语精灵驿站.nds"），
//   这样整个目录搬走也能用；同时兼容绝对路径（用户用 --rom 指定过别的盘）。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct GameEntry {
    std::string path;                 // 相对仓库根/工作目录的路径（或绝对路径）
    std::string title;                // 显示名（文件名去扩展名）
    std::string coreId;               // nds/gba/gb/nes/md/pce/wsc/sfc；空 = 不认识
    long long   lastPlayedSec = 0;    // 0 = 从未玩过
    int         playCount = 0;
    long long   totalPlaySec = 0;     // 累计游玩时长（秒）
    bool        favorite = false;
    std::string tags;                 // ★ 第 281 轮：标签（逗号分隔，UTF-8，去重）
    std::string coverPath;            // 自动抓取的最后一帧封面缩略图路径（可选）
};

class GameLibrary {
public:
    // ---- 持久化 ----
    bool Load(const char* path);
    bool Save(const char* path) const;
    static const char* DefaultPath();          // "library.json"

    // ---- 扫描：把目录里**新增**的卡带补进来（已有条目保留 lastPlayed/favorite）----
    //   返回新增条数；dir 不存在返回 -1。递归一层（rom/ 下再分平台子目录也认）。
    int ScanDir(const std::string& dir);
    // ★ 第 279 轮：增量扫描 —— 一次扫完给出"看了几个文件 / 新增几条 / 几条已消失"
    struct ScanStats {
        int scanned = 0;      // 目录里认得出的卡带文件数
        int added = 0;        // 新补进来的条目数
        int missing = 0;      // 条目在目录里已找不到（只在本次扫过的目录范围内统计）
        bool dirMissing = false;   // 目录本身不存在
    };
    ScanStats ScanDirEx(const std::string& dir);
    // 删掉 dir 之下"文件已不存在"的条目，removed 返回被删路径（可为 nullptr）
    int PruneMissing(const std::string& dir, std::vector<std::string>* removed);
    // 全库视角的"文件不存在"条目下标（不依赖某次扫描）
    std::vector<int> Missing() const;
    static bool FileExistsUTF8(const std::string& path);

    // ---- 查询 ----
    int  Size() const { return (int)mEntries.size(); }
    const std::vector<GameEntry>& Entries() const { return mEntries; }
    int  FindByPath(const std::string& path) const;      // -1 = 没有
    std::vector<int> Recent(int cap = 20) const;         // lastPlayedSec 降序（未玩过的不在内）
    std::vector<int> Favorites() const;                  // 收藏（按标题排序）
    std::vector<int> All() const;                        // 全部（按标题排序）
    // ★ 第 280 轮：排序 —— 自然序（数字段按数值比）/ 码位序，可叠加"收藏优先"
    //   mode: 0 = 标题码位序（大小写不敏感），1 = 标题自然序，2 = 最近游玩，3 = 游玩次数
    std::vector<int> Sorted(std::vector<int> in, int mode, bool favFirst) const;
    int  SortMode() const { return mSortMode; }
    void SetSortMode(int m) { mSortMode = (m < 0 || m > 3) ? 0 : m; }
    static const char* SortModeName(int m);
    // 自然序比较：数字段按数值，其余按字节（UTF-8 码位序）；返回 <0/0/>0
    static int NaturalCompare(const std::string& a, const std::string& b);
    // ★ 第 281 轮：标签工具（纯函数，可断言）
    static std::vector<std::string> SplitTags(const std::string& tags);
    static bool HasTag(const std::string& tags, const std::string& tag);
    static std::string AddTag(const std::string& tags, const std::string& tag);
    static std::string RemoveTag(const std::string& tags, const std::string& tag);
    // 预设标签表（面板用；顺序即显示顺序）
    static const std::vector<std::string>& PresetTags();
    int  ToggleTag(const std::string& path, const std::string& tag);   // 1=加 0=去 -1=无此条目
    int  AddPlayTime(const std::string& path, long long deltaSec);     // 累加游玩时长（秒）
    int  SetCoverPath(const std::string& path, const std::string& coverPath);
    static bool SaveCoverThumbnail565(const std::string& bmpPath, const uint16_t* fb, int w, int h);
    static std::string FormatPlayTime(long long sec);
    std::vector<int> Filter(const std::vector<int>& in, const std::string& q) const;  // 子串、大小写不敏感
    // ★ 第 253 轮：按核过滤（coreId 为空 = 不过滤）
    std::vector<int> FilterCore(const std::vector<int>& in, const std::string& coreId) const;
    // ★ 第 275 轮：检索小语言（纯解析，可在考卷里断言）
    //   支持：core:nds  fav   fav:1  played   -关键词（排除）  其余按子串匹配
    std::vector<int> FilterSmart(const std::vector<int>& in, const std::string& q) const;

    // ---- 变更 ----
    int  Touch(const std::string& path);                 // 记一次启动；返回条目下标（不存在则新建）
    int  ToggleFavorite(const std::string& path);        // 返回 -1=不存在，0=取消，1=设为收藏
    int  UpsertWithMeta(const std::string& path, const std::string& title, const std::string& coreId);
    bool RemoveByPath(const std::string& path);          // R1847: 真实移出游戏库
    void PushForTest(const GameEntry& e) { mEntries.push_back(e); }   // ★ 第 280 轮：考卷构造用

    // ---- 工具（纯函数，可直接断言）----
    static const char* CoreIdForPath(const std::string& p);   // 扩展名 → 核 id
    static std::string TitleForPath(const std::string& p);    // 文件名去扩展名（保留中文）
    // ★ 第 134 轮：主界面的选中/滚动规则也做成纯函数（考卷断言，别埋在绘制代码里）
    static int ClampSel(int sel, int count);                  // 0..count-1；count==0 ⇒ 0
    static int ScrollTop(int sel, int count, int visible);    // 让选中项刚好可见的最小滚动量

    int  Ensure(const std::string& path);                // 只登记路径，保留历史，不记为启动
private:
    std::vector<GameEntry> mEntries;
    int mSortMode = 0;                                   // ★ 第 280 轮：排序偏好（随 library.json 存）
};
