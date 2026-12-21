// ============================================================================
// memlib.h —— ★ 第 74 轮：金手指**长期记忆库**（自动化流水线 3/3）
//   解决什么：R72 扫描出候选、R73 验证出"谁写它/写什么/多频繁"，但结论只活在那一条命令里。
//   本轮把「**功能 ↔ 地址 ↔ 证据 ↔ AR 码**」钉进一个 JSON 文件 ⇒ 下次开机不必重扫，
//   并且能**一键导入金手指面板**（哪怕没有 usrcheat.dat）。
//
//   数据文件（默认 `cheat_memory.json`，人可直接编辑；中文原样、字段可缺省）：
//     { "format":"hmds-cheat-memory", "ver":1,
//       "entries":[ { "game":"ABCJ", "feature":"金钱", "addr":"0x02399E30", "size":4,
//                     "value":"0x3B9ACA00", "ar":"02399E30 3B9ACA00",
//                     "verdict":"VERIFIED", "source":"scan:r74", "note":"",
//                     "tags":["常用"], "master":["02E02E90 E1000000"],
//                     "evidence":{ "writes":891, "writerPc":"0x02000CA0",
//                                  "frameFrom":11, "frameTo":900,
//                                  "valMin":"0x1F4", "valHi":"0x3B9ACA00",
//                                  "nature":"高频写（游戏每帧回写 ⇒ 需持续冻结）",
//                                  "check":"PASS", "checkAt":"2026-10-17" },
//                     "updatedAt":"2026-10-17" } ] }
//
//   verdict 三态（★ 只有 `--mem-check` **带对照组**读回才允许 VERIFIED，扫描本身不给这个结论）：
//     CANDIDATE  扫描给的候选（有证据但未确认补丁生效）
//     VERIFIED   导入面板跑过后：读回 == 期望值 **且** 对照组（同帧数不打补丁）!= 期望值
//                ⇒ 证明"是补丁改写的、而且驻留到了这一帧"，不是自己证明自己
//     REJECTED   人判过、确认不是该功能（留在库里避免重复扫描）
//   读回结论 `evidence.check` 有四值：PASS / NO-EFFECT（打不打都是这个值 ⇒ 不构成生效证据）/ FAIL / ""
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "json.h"
#include "scanner.h"

struct CheatGame;   // cheat.h（导入面板用；本头不强制包含）

struct MemEvidence {
    uint32_t    writes = 0;
    std::string writerPc;                 // 最早那帧的写入者 PC
    uint32_t    frameFrom = 0, frameTo = 0;
    std::string valMin, valHi;            // 十六进制字符串（证据，不参与判定）
    std::string nature;                   // 性质判定（R73 口径）
    std::string check, checkAt;           // PASS/NO-EFFECT/FAIL + 日期
    std::string control;                  // ★ 对照组：同一帧数下**不打补丁**时该地址的值（缺 = 无对照）
    bool        inRange = false;          // 期望值是否落在观察到的 [min..max]（辅助人判断）
};

struct MemEntry {
    std::string game = "????";            // 4 字游戏码
    std::string feature;                  // 功能名（面板显示名，检索主键）
    uint32_t    addr = 0;                 // 完整 ARM9 地址
    int         size = 4;
    uint32_t    value = 0;
    std::string verdict = "CANDIDATE";
    std::string source;                   // "scan:r74" / "usrcheat" / "manual"
    std::string note;
    std::vector<std::string> tags;
    std::vector<std::string> master;      // 该功能自带的 master 码（无 dat 时可独立跑）
    MemEvidence ev;
    std::string updatedAt;

    std::string ar() const;               // 单行 AR 码（size → 类型半字节 0/1/2）
    Json toJson() const;
};

class MemLib {
public:
    std::vector<MemEntry> entries;
    std::string path;                     // 最近一次 Load/Save 用的路径
    std::string lastError;

    bool Load(const std::string& p, std::string& err);
    bool Save(std::string& err);          // 写回 path
    bool SaveAs(const std::string& p, std::string& err);

    // 按 (game,addr,size) 去重合并；返回合并后的下标。
    // 合并规则：★ VERIFIED 不会被 CANDIDATE 降级；但 value 变了 ⇒ 退回 CANDIDATE 并清 check。
    int  Add(const MemEntry& e);
    int  FindByAddr(const std::string& game, uint32_t addr, int size) const;
    // 检索：地址（0x 前缀 / 纯十六进制）｜功能名｜标签｜备注｜AR｜游戏码。大小写不敏感，子串匹配。
    std::vector<int> Find(const std::string& q) const;
    std::vector<int> ForGame(const std::string& code) const;
    std::vector<int> All() const;
    void Print(const std::vector<int>& idx, int maxLines = 40) const;
};

// ---- 流水线接口 ----
// 从「扫描状态 + 写监视命中 + 当前主存」批量入库（verdict = CANDIDATE，证据逐地址聚合）。
// maxN 限制单轮入库条数（默认 16）⇒ 记忆库要保持人工可审。gameCode 为空则用 "????"。
int MemAddFromScan(MemLib& lib, const ScanState& st, const std::vector<ScanHit>& hits,
                   const uint8_t* ram, uint32_t ramSize, const std::string& gameCode,
                   const std::string& feature, const CheatGame* cur, int maxN);

// 一键导入金手指面板：条目 → CheatItem（AR/master 解析成 CheatCode）。
// 已存在同码项则复用（不重复追加）。返回新增/复用的条目下标；outIdx 可为空。
int MemImportToPanel(MemLib& lib, const std::vector<int>& idx, CheatGame& g,
                     bool markFavorite, bool enable, std::vector<int>* outIdx);

// 对照组：同一 ROM、同一帧数、**不启用任何金手指**时，库内各地址的实际值。
// 文本格式：每行 `<hex 地址> <hex 值>`，`#` 开头为注释。由 `--mem-dump` 产出、`--mem-control` 消费。
struct MemControl {
    std::vector<std::pair<uint32_t, uint32_t>> v;
    bool get(uint32_t addr, uint32_t& out) const;
};
bool MemControlDump(const MemLib& lib, const std::vector<int>& idx, const uint8_t* ram,
                    uint32_t ramSize, const std::string& path, std::string& err);
bool MemControlLoad(MemControl& c, const std::string& path, std::string& err);

// 读回校验：对每条 entry 从物理主存取 (addr,size) 与 value 比对。
//   给了 ctl ⇒ 同时记录对照值：对照 == 期望 ⇒ check=NO-EFFECT（**不升级** VERIFIED）。
// 返回 PASS 条数；failN 输出 FAIL 条数（NO-EFFECT 不计入 fail）。
int MemCheckApplied(MemLib& lib, const std::vector<int>& idx, const uint8_t* ram,
                    uint32_t ramSize, int& failN, const MemControl* ctl = nullptr);

// 导出 AR 文本（一行一条，前面 `#` 注释带功能名与结论）
bool MemExportAr(const MemLib& lib, const std::vector<int>& idx, const std::string& outPath);

// 人读报告（跨会话检索的输出面）：每个命中一条主行 + 证据行 + 备注/性质行
std::string MemFormat(const MemLib& lib, const std::vector<int>& idx, int maxLines = 40);
// 逐行进日志（日志只有文件，故离线的检索另需 stdout）
void MemLog(const std::string& text);


// 无 ROM 自检：JSON 往返 + 去重/合并 + 检索 + 导入面板 + AR 解析 ⇒ 逐条打印 PASS/FAIL
bool MemSelfTest(std::string& report);

// 今天的日期（YYYY-MM-DD）
std::string MemToday();
