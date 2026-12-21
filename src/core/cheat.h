// ============================================================================
// cheat.h —— 内置金手指/作弊模块（第 62 轮起）
//   ★ 形态：模拟器**内置模块**（不是独立 exe），见 docs/CHEAT_MODULE.md。
//   本轮（R62）实现：① R4 `usrcheat.dat` 读取器；② **AR/R4 码解释器**（含 E0/E2 机器码载荷、条件、循环、偏移）。
//   下一轮（R63）：帧边界补丁层（一键开关 / 每游戏配置持久化）；R64：面板 API + 导入导出 + 扫描-定位-验证流水线。
// 依据：`docs/CHEAT_MODULE.md` 的码型实测清单（ABCJ 484 条码行）：
//   0x0/0x1/0x2 = 32/16/8 位写；0xD0/D1 = 16 位条件(==/!=)；0xD2 = 条件结束；0xD5/D8/DC = 偏移寄存器；
//   0xC0 = 循环；0xE0/0xE2 = **整块裸字节拷贝（后续字是机器码载荷）**；0xF0 = 延时；0x94 = 按键条件。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// 内存访问接口（由 NDS 实现：ARM9 视角的 8/16/32 位读写 + KEYINPUT）
struct CheatMem {
    virtual uint8_t  rd8 (uint32_t a) = 0;
    virtual void     wr8 (uint32_t a, uint8_t v) = 0;
    virtual uint16_t rd16(uint32_t a) = 0;
    virtual void     wr16(uint32_t a, uint16_t v) = 0;
    virtual uint32_t rd32(uint32_t a) = 0;
    virtual void     wr32(uint32_t a, uint32_t v) = 0;
    virtual uint32_t keyInput() = 0;                 // KEYINPUT（低 14 位有效，1=松开）
    virtual ~CheatMem() {}
};

struct CheatCode { uint32_t addr = 0, val = 0; };    // 一条码：addr 高 8 位 = 类型

struct CheatItem {
    std::string name;
    std::string desc;
    std::vector<CheatCode> lines;                    // 码行（含控制码）
    bool enabled = false;
    // ★ 第 68 轮：用户要求"功能完整但 UI 只展示常用项" ⇒ 条目带"常用"标记（收藏）
    bool favorite = false;
};

struct CheatGame {
    char code[5] = {0, 0, 0, 0, 0};                  // 4 字游戏码（如 "ABCJ"）
    uint32_t crc32 = 0;
    std::string name;
    std::vector<CheatCode> master;                   // master codes（最多 8 条）
    std::vector<CheatItem> items;
    std::vector<int> recent;                         // ★ 第 68 轮：最近启用过的条目（LRU，最多 8，越靠前越新）
};

class CheatEngine {
public:
    // ---- 数据 ----
    std::vector<CheatGame> games;
    int curGame = -1;                                // games 下标；-1 = 未选
    std::string lastError;

    // ---- usrcheat.dat（R4 格式）读取：magic "R4 CheatCode" + 游戏表 + 每条游戏块 ----
    // ★ 性能要点：**只解析"游戏索引表"**（3204 条，毫秒级）；选中某款游戏时才解析它的条目块
    //   （首版一次性解析全部 3204 款的条目 ⇒ 解析挂死/超时，已改惰性）。
    std::vector<uint8_t> dat;                        // usrcheat.dat 原文（惰性解析用）
    std::vector<size_t> gameOff;                     // 每款游戏的块偏移
    bool LoadUsrCheat(const char* path);
    bool SelectGame(int idx);                        // 解析该游戏的 master codes + 条目
    int  FindGame(const char* code4) const;          // 按 4 字码查找（大小写不敏感）
    std::string GameTitleAt(int idx) const;          // R1843: O(1) 惰性读取游戏名（不展开条目块）
    const CheatGame* Cur() const { return (curGame >= 0 && curGame < (int)games.size()) ? &games[curGame] : nullptr; }

    // ---- 码解释器 ----
    struct WriteRec { uint32_t addr; int size; uint32_t val; };   // dry-run 记录
    struct State {
        uint32_t off = 0;                            // 0xD5/0xD8/0xDC 的"写偏移"
        int      condDepth = 0;                      // 条件栈深度
        bool     condSkip[16] = {};                  // 该层条件为假 ⇒ 跳过后续（直到 D2）
        int      loopDepth = 0;                      // 循环栈
        uint32_t loopCnt[8] = {};                    // 0xC0 的重复次数
        uint32_t loopPc[8] = {};                     // 0xC0 的循环起点
        int      delay = 0;                          // 0xF0 延时（帧）
        int      writes = 0;                         // 实际写入次数
        int      skipped = 0;                        // 因条件为假而跳过的条数
    };
    bool dryRun = false;
    int  maxTrace = 8192;
    int  maxWrites = 200000;
    std::vector<WriteRec> trace;                     // dryRun 时的写入记录

    // 执行一段码（从 pc=0 开始；可被 0xC0 循环/条件影响）。返回实际执行的码条数。
    int RunCodes(const std::vector<CheatCode>& code, State& st, CheatMem& mem);
    // 执行当前游戏中某个条目（含 master codes 前置）。
    int RunItem(int idx, State& st, CheatMem& mem);
    // 便捷：执行所有已启用条目
    int RunEnabled(State& st, CheatMem& mem);
    void ClearEnabled();

private:
    // E0/E2 载荷执行：从 index 起读取 length+1 个"字"（按字节写入），返回消耗的码条数
    int RunCodePayload(const std::vector<CheatCode>& code, int pc, uint32_t addr, uint32_t len, State& st, CheatMem& mem);
};

// 生成/导出
std::string CheatGameToText(const CheatGame& g);
// ★ 第 64 轮：每游戏配置的持久化（文本格式：首行 `#game CODE name`，其后每行一个"已启用"的条目序号:名称）
bool CheatConfigSave(const CheatGame& g, const char* path);
bool CheatConfigLoad(CheatGame& g, const char* path);
// ★ 第 68 轮：常用项 —— ① 无任何收藏时按**预置关键词**自动标记（把玩家最常用的十来条顶到前面）；
//   ② 启用过的条目进 `recent`（LRU）。配置持久化会把两者一起存盘。
int  CheatAutoFavorites(CheatGame& g);               // 返回自动标记条数（仅在"一条收藏都没有"时生效）
void CheatTouchRecent(CheatGame& g, int idx);        // 把 idx 顶到 recent 最前（去重、上限 8）
// ★ 第 252 轮：已启用条目里"写同一地址"的冲突数（只统计 8/16 位写类型 1/2）
int  CheatEnabledConflicts(const CheatGame& g);

int  CheatFavorites(const CheatGame& g);             // 当前收藏条数

// ★ 第 64 轮：导出为可对拍文本（每行 `idx|名称|addr:val|addr:val|...`）
// ★ 第 255 轮：从文本导入（`!名称` 起一条，随后每行 `AAAAAAAA BBBBBBBB` 一条码；# 开头为注释）
bool CheatImportText(const char* path, CheatGame& g, int* addedItems, int* addedLines);

bool CheatExportText(const CheatGame& g, const char* path);
// ★ 第 276 轮：导入体系 —— 格式识别 / 内存解析 / 合并去重 / 编辑原语 / 冲突文案
//   格式串："usrcheat"（R4 CheatCode 头）| "cht"（RetroArch .cht）| "ar"（名称行 + ==== 分隔）| "bang"（!名称 起条）| "plain"
std::string CheatDetectImportFormat(const std::string& text);
// R1843: 解析 RetroArch .cht（支持 ADDR:VAL、Action Replay 8+8、GBA CodeBreaker 82/83/32/33）
bool ParseRetroArchCht(const std::string& text, CheatGame& outGame, int* addedItems, int* addedLines);
//   mode 0 = 严格 `!名称` 语法；mode 1 = 自动（非码行当条目名、`====` 作分隔）
bool CheatParseImportTextEx(const std::string& text, CheatGame& g, int mode, int* addedItems, int* addedLines);
bool CheatParseImportText(const std::string& text, CheatGame& g, int* addedItems, int* addedLines);
//   条目指纹（名称 + 码序列），用于导入去重
std::string CheatItemSignature(const CheatItem& it);
//   把 src 的条目并入 dst；dedupe=true 时跳过指纹已存在的条目
bool CheatMergeImport(CheatGame& dst, const CheatGame& src, bool dedupe, int* added, int* dup);
//   已启用条目里"写同一地址"的冲突摘要（无冲突返回空串）
std::string CheatConflictText(const CheatGame& g);
//   编辑原语：改名（拒绝空名/非法 UTF-8）、改码（从文本解析）、删除、新增
bool CheatRenameItem(CheatGame& g, int idx, const std::string& name);
bool CheatReplaceCodes(CheatGame& g, int idx, const std::string& text, int* lines);
bool CheatRemoveItem(CheatGame& g, int idx);
int  CheatNewItem(CheatGame& g, const std::string& name);
//   导出"当前已启用"条目为可再导入文本
std::string CheatEnabledText(const CheatGame& g);
// ★ 第 277 轮：导入面板 —— 探测一个候选文件（格式/条数/与现有条目的重复数），再决定是否导入
struct CheatImportCandidate {
    std::string path;             // 完整路径（UTF-8）
    std::string fileName;         // 文件名（面板显示用）
    std::string format;           // usrcheat / ar / bang / plain / (空 = 探测失败)
    int  items = 0;               // 文件内条目数
    int  lines = 0;               // 文件内码行数
    int  newItems = 0;            // 相对 existing 的新增条目数
    int  dupItems = 0;            // 相对 existing 的重复条目数
    bool ok = false;              // 解析成功且至少 1 条码行
};
// existing 传 nullptr ⇒ newItems = items、dupItems = 0
bool CheatProbeImportFile(const char* path, CheatImportCandidate* out, const CheatGame* existing);
// 探测 + 解析 + 去重合并一步到位（added/dup 可为 nullptr）
bool CheatImportFileInto(const char* path, CheatGame& g, int* added, int* dup);
// ★ 第 278 轮：把任意文本落盘（导出已启用条目、导出整表都用它；UTF-8，自动建目录由调用方负责）
bool CheatWriteUtf8File(const char* path, const std::string& text);
// 导出"已启用条目"到文件（返回写入字节数，失败返回 -1）
int  CheatExportEnabledFile(const CheatGame& g, const char* path);
// 冲突摘要的短版本（面板底栏用；无冲突返回空串）
std::string CheatConflictShort(const CheatGame& g);
// ★ 第 64 轮：名称编码兜底 —— 校验 UTF-8；非法则标记 "(非UTF-8)"（完整 GBK 转码留待后续）
bool Utf8Valid(const std::string& s);
