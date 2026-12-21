// ============================================================================
// memlib.cpp —— 金手指长期记忆库实现（见 memlib.h 头注）
// ============================================================================
#include "memlib.h"
#include "cheat.h"
#include "../common.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <algorithm>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifdef _WIN32
#include <windows.h>
#endif
#endif

namespace {

constexpr const char* kFormat = "hmds-cheat-memory";
constexpr uint32_t    kVer    = 1;

std::string HexV(uint32_t v, int digits)
{
    char b[24];
    snprintf(b, sizeof(b), "0x%0*X", digits, v);
    return b;
}

// 十六进制解析（库里的数值一律按 16 进制读，可带 0x 前缀）
uint32_t HexParse(const std::string& s, bool* ok = nullptr)
{
    if (ok) *ok = false;
    const char* p = s.c_str();
    while (*p == ' ' || *p == '\t') p++;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    char* e = nullptr;
    unsigned long long v = strtoull(p, &e, 16);
    if (e == p) return 0;                       // 一个十六进制位都没有
    if (ok) *ok = true;
    return (uint32_t)v;
}

inline uint32_t RdRam(const uint8_t* ram, uint32_t addr, int size)
{
    uint32_t off = addr - 0x02000000u;
    if (size == 1) return ram[off];
    if (size == 2) return (uint32_t)(ram[off] | (ram[off + 1] << 8));
    return (uint32_t)(ram[off] | (ram[off + 1] << 8) | ((uint32_t)ram[off + 2] << 16) | ((uint32_t)ram[off + 3] << 24));
}

// 地址区间是否与「写入 a 起 size 字节」重叠（写监视存的是**写入基址**，可能低半字对齐）
inline bool Overlaps(uint32_t lo, int len, uint32_t a, int size)
{
    return a < lo + (uint32_t)len && a + (uint32_t)size > lo;
}

std::string ToUpper(const std::string& s)
{
    std::string o = s;
    for (char& c : o) c = (char)toupper((unsigned char)c);
    return o;
}

bool ContainsCI(const std::string& hay, const std::string& needle)
{
    if (needle.empty()) return true;
    return ToUpper(hay).find(ToUpper(needle)) != std::string::npos;
}

// ★ UTF-8 路径安全开关：窄字符 fopen 不认 UTF-8 中文路径（第 69 轮实测）
FILE* OpenUTF8(const std::string& path, const char* mode)
{
#ifdef _WIN32
    int len = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (len <= 0) return nullptr;
    std::wstring w((size_t)len, 0);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], len);
    wchar_t wm[8] = {0};
    for (int k = 0; mode[k] && k < 7; k++) wm[k] = (wchar_t)mode[k];
    return _wfopen(w.c_str(), wm);
#else
    return fopen(path.c_str(), mode);
#endif
}

bool ReadWholeFile(const std::string& path, std::string& out)
{
    FILE* f = OpenUTF8(path, "rb");
    if (!f) return false;
    out.clear();
    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

// 从 JSON 对象取字符串/整数（缺失即默认值）
std::string Js(const Json* o, const char* k, const char* dflt = "")
{
    const Json* v = o ? o->at(k) : nullptr;
    return v ? v->asStr(dflt) : std::string(dflt);
}
long long Jn(const Json* o, const char* k, long long dflt = 0)
{
    const Json* v = o ? o->at(k) : nullptr;
    return v ? v->asI64(dflt) : dflt;
}

}   // namespace

// ============================================================================
// 条目
// ============================================================================
std::string MemEntry::ar() const
{
    uint32_t t = (size == 2) ? 0x10000000u : (size == 1) ? 0x20000000u : 0u;
    char b[40];
    snprintf(b, sizeof(b), "%08X %08X", (addr & 0x0FFFFFFFu) | t, value);
    return b;
}

Json MemEntry::toJson() const
{
    Json o = Json::O();
    o.set("game", game);
    o.set("feature", feature);
    o.set("addr", HexV(addr, 8));
    o.set("size", size);
    o.set("value", HexV(value, 8));
    o.set("ar", ar());
    o.set("verdict", verdict);
    o.set("source", source);
    if (!note.empty()) o.set("note", note);
    if (!tags.empty()) {
        Json t = Json::A();
        for (const auto& s : tags) t.push(Json::S(s));
        o["tags"] = t;
    }
    if (!master.empty()) {
        Json m = Json::A();
        for (const auto& s : master) m.push(Json::S(s));
        o["master"] = m;
    }
    Json e = Json::O();
    e.set("writes", (uint64_t)ev.writes);
    e.set("writerPc", ev.writerPc);
    e.set("frameFrom", (uint64_t)ev.frameFrom);
    e.set("frameTo", (uint64_t)ev.frameTo);
    e.set("valMin", ev.valMin);
    e.set("valHi", ev.valHi);
    e.set("nature", ev.nature);
    e["inRange"] = Json::B(ev.inRange);
    e.set("check", ev.check);
    e.set("checkAt", ev.checkAt);
    e.set("control", ev.control);
    o["evidence"] = e;
    o.set("updatedAt", updatedAt);
    return o;
}

static void EntryFromJson(const Json& j, MemEntry& e)
{
    e.game    = Js(&j, "game", "????");
    e.feature = Js(&j, "feature");
    e.addr    = (uint32_t)Jn(&j, "addr");
    e.size    = (int)Jn(&j, "size", 4);
    e.value   = (uint32_t)Jn(&j, "value");
    e.verdict = Js(&j, "verdict", "CANDIDATE");
    e.source  = Js(&j, "source");
    e.note    = Js(&j, "note");
    e.updatedAt = Js(&j, "updatedAt");

    const Json* t = j.at("tags");
    if (t && t->isArr()) for (const auto& x : t->arr) e.tags.push_back(x.asStr());
    const Json* m = j.at("master");
    if (m && m->isArr()) for (const auto& x : m->arr) e.master.push_back(x.asStr());

    const Json* p = j.at("evidence");
    if (p && p->isObj()) {
        e.ev.writes    = (uint32_t)Jn(p, "writes");
        e.ev.writerPc  = Js(p, "writerPc");
        e.ev.frameFrom = (uint32_t)Jn(p, "frameFrom");
        e.ev.frameTo   = (uint32_t)Jn(p, "frameTo");
        e.ev.valMin    = Js(p, "valMin");
        e.ev.valHi     = Js(p, "valHi");
        e.ev.nature    = Js(p, "nature");
        const Json* ir = p->at("inRange");
        e.ev.inRange   = ir ? ir->asBool() : false;
        e.ev.check     = Js(p, "check");
        e.ev.checkAt   = Js(p, "checkAt");
        e.ev.control   = Js(p, "control");
    }

    // ★ 手工编辑的库可以只写 `ar`（缺 addr/value 时从 AR 反推，含类型半字节）
    const Json* ar = j.at("ar");
    if (ar && ar->isStr() && !ar->str.empty() && !e.addr) {
        std::string a = ar->str, v;
        size_t sp = a.find(' ');
        if (sp != std::string::npos) { v = a.substr(sp + 1); a = a.substr(0, sp); }
        bool ok = false;
        uint32_t w = HexParse(a, &ok);
        if (ok) {
            uint32_t ty = (w >> 28) & 0xF;
            e.size  = (ty == 1) ? 2 : (ty == 2) ? 1 : 4;
            e.addr  = w & 0x0FFFFFFFu;
            e.value = HexParse(v);
        }
    }
    if (e.size != 1 && e.size != 2 && e.size != 4) e.size = 4;
}

// ============================================================================
// 落盘
// ============================================================================
bool MemLib::Load(const std::string& p, std::string& err)
{
    err.clear();
    std::string text;
    if (!ReadWholeFile(p, text)) { err = "打不开文件：" + p; return false; }
    Json root;
    if (!JsonParse(text, root, err)) return false;
    if (!root.isObj()) { err = "根节点不是对象"; return false; }
    const Json* f = root.at("format");
    if (f && f->isStr() && f->str != kFormat) { err = std::string("不是金手指记忆库（format=") + f->str + "）"; return false; }
    const Json* ver = root.at("ver");
    if (ver && ver->asI64(1) > (long long)kVer) { err = "库版本过新（" + ver->asStr() + "），请先升级模拟器"; return false; }
    entries.clear();
    const Json* es = root.at("entries");
    if (es && es->isArr()) {
        for (const auto& j : es->arr) {
            if (!j.isObj()) continue;
            MemEntry e;
            EntryFromJson(j, e);
            if (!e.addr) continue;                     // 没有地址的条目没有意义
            Add(e);
        }
    }
    path = p;
    return true;
}

bool MemLib::Save(std::string& err)
{
    if (path.empty()) { err = "记忆库路径未知（先 --mem-lib）"; return false; }
    return SaveAs(path, err);
}

bool MemLib::SaveAs(const std::string& p, std::string& err)
{
    Json root = Json::O();
    root.set("format", kFormat);
    root.set("ver", (uint64_t)kVer);
    root.set("updatedAt", MemToday());
    root.set("note", "金手指长期记忆库：功能↔地址↔证据↔AR码。可手工编辑（只写 ar 也能反推地址/宽度/值）；"
                     "verdict=VERIFIED 只由 --mem-check 带对照组 --mem-control 的读回结果盖写，手填无效。");
    Json arr = Json::A();
    for (const auto& e : entries) arr.push(e.toJson());
    root["entries"] = arr;
    std::string text = root.dump(2) + "\n";
    FILE* f = OpenUTF8(p, "wb");
    if (!f) { err = "无法写入：" + p; return false; }
    size_t w = fwrite(text.data(), 1, text.size(), f);
    fclose(f);
    if (w != text.size()) { err = "写入不完整：" + p; return false; }
    path = p;
    err.clear();
    return true;
}

// ============================================================================
// 增删检索
// ============================================================================
int MemLib::FindByAddr(const std::string& game, uint32_t addr, int size) const
{
    for (size_t i = 0; i < entries.size(); i++)
        if (entries[i].addr == addr && entries[i].size == size &&
            (game.empty() || entries[i].game == game)) return (int)i;
    return -1;
}

int MemLib::Add(const MemEntry& in)
{
    MemEntry e = in;
    if (e.updatedAt.empty()) e.updatedAt = MemToday();
    // ★ VERIFIED 不可伪造：只有带 `check=PASS`（读回实证）的条目才允许这个结论
    if (e.verdict == "VERIFIED" && e.ev.check != "PASS") e.verdict = "CANDIDATE";
    int old = FindByAddr(e.game, e.addr, e.size);
    if (old < 0) { entries.push_back(e); return (int)entries.size() - 1; }
    MemEntry& d = entries[old];
    bool valueChanged = (d.value != e.value);
    if (e.note.empty())    e.note = d.note;                 // 人工备注不被机器覆盖
    if (e.feature.empty()) e.feature = d.feature;
    if (e.tags.empty())    e.tags = d.tags;
    if (e.master.empty())  e.master = d.master;
    if (e.ev.writes == 0 && d.ev.writes) e.ev = d.ev;       // 本轮没有新证据 ⇒ 保留旧证据
    if (!valueChanged && e.ev.check.empty() && !d.ev.check.empty()) {
        e.ev.check = d.ev.check; e.ev.checkAt = d.ev.checkAt;
        if (e.ev.control.empty()) e.ev.control = d.ev.control;
    }
    // ★ 机器重扫（CANDIDATE）不得降级已有的 VERIFIED / REJECTED；但**期望值变了 ⇒ 旧读回作废**
    if (e.verdict == "CANDIDATE") {
        if (valueChanged) { e.ev.check.clear(); e.ev.checkAt.clear(); }
        else if (d.verdict == "VERIFIED" || d.verdict == "REJECTED") e.verdict = d.verdict;
    }
    d = e;
    return old;
}

std::vector<int> MemLib::ForGame(const std::string& code) const
{
    std::vector<int> out;
    for (size_t i = 0; i < entries.size(); i++) if (entries[i].game == code) out.push_back((int)i);
    return out;
}

std::vector<int> MemLib::All() const
{
    std::vector<int> out(entries.size());
    for (size_t i = 0; i < out.size(); i++) out[i] = (int)i;
    return out;
}

std::vector<int> MemLib::Find(const std::string& qRaw) const
{
    std::vector<int> out;
    if (qRaw.empty()) return All();
    // 去掉 0x 后整串是十六进制 ⇒ 额外按「地址 / 期望值」精确匹配
    std::string hs = qRaw;
    if (hs.size() > 2 && hs[0] == '0' && (hs[1] == 'x' || hs[1] == 'X')) hs = hs.substr(2);
    bool looksHex = !hs.empty();
    for (char c : hs) if (!isxdigit((unsigned char)c)) { looksHex = false; break; }
    uint32_t aq = looksHex ? (uint32_t)strtoul(hs.c_str(), nullptr, 16) : 0;
    for (size_t i = 0; i < entries.size(); i++) {
        const MemEntry& e = entries[i];
        bool hit = looksHex && (e.addr == aq || e.value == aq);
        if (!hit) hit = ContainsCI(e.feature, qRaw) || ContainsCI(e.note, qRaw) ||
                        ContainsCI(e.game, qRaw) || ContainsCI(e.verdict, qRaw) ||
                        ContainsCI(e.ar(), qRaw) || ContainsCI(e.source, qRaw);
        if (!hit) for (const auto& t : e.tags) if (ContainsCI(t, qRaw)) { hit = true; break; }
        if (!hit) for (const auto& m : e.master) if (ContainsCI(m, qRaw)) { hit = true; break; }
        if (hit) out.push_back((int)i);
    }
    return out;
}

std::string MemFormat(const MemLib& lib, const std::vector<int>& idx, int maxLines)
{
    char b[640];
    std::string out;
    snprintf(b, sizeof(b), "记忆库检索: 命中 %zu 条｜库共 %zu 条｜%s\n", idx.size(), lib.entries.size(),
             lib.path.empty() ? "(未载入文件)" : lib.path.c_str());
    out += b;
    int shown = 0;
    for (int i : idx) {
        if (i < 0 || i >= (int)lib.entries.size()) continue;
        if (shown >= maxLines) {
            snprintf(b, sizeof(b), "  …（其余 %zu 条见文件）\n", idx.size() - (size_t)shown);
            out += b;
            break;
        }
        const MemEntry& e = lib.entries[i];
        snprintf(b, sizeof(b), "  [%2d] %-6s %-12s 0x%08X size%d = %s  [%s]\n",
                 i, e.game.c_str(), e.feature.c_str(), e.addr, e.size, HexV(e.value, 8).c_str(), e.verdict.c_str());
        out += b;
        snprintf(b, sizeof(b), "        AR=%s｜证据: 写%u次 PC=%s 帧[%u..%u] 值[%s..%s] 读回=%s%s\n",
                 e.ar().c_str(), e.ev.writes, e.ev.writerPc.empty() ? "-" : e.ev.writerPc.c_str(),
                 e.ev.frameFrom, e.ev.frameTo, e.ev.valMin.empty() ? "-" : e.ev.valMin.c_str(),
                 e.ev.valHi.empty() ? "-" : e.ev.valHi.c_str(), e.ev.check.empty() ? "-" : e.ev.check.c_str(),
                 e.ev.writes ? (e.ev.inRange ? "｜期望值在观察范围内" : "｜★期望值不在观察范围内") : "");
        out += b;
        if (!e.ev.control.empty()) {
            snprintf(b, sizeof(b), "        对照(未打补丁)=%s\n", e.ev.control.c_str());
            out += b;
        }
        if (!e.ev.nature.empty()) { snprintf(b, sizeof(b), "        性质: %s\n", e.ev.nature.c_str()); out += b; }
        if (!e.note.empty())      { snprintf(b, sizeof(b), "        备注: %s\n", e.note.c_str()); out += b; }
        if (!e.master.empty())    { snprintf(b, sizeof(b), "        master: %zu 条（无 dat 时可独立生效）\n", e.master.size()); out += b; }
        shown++;
    }
    if (idx.empty()) out += "  （无命中）\n";
    return out;
}

void MemLog(const std::string& text)
{
    size_t p = 0;
    while (p < text.size()) {
        size_t q = text.find('\n', p);
        if (q == std::string::npos) q = text.size();
        if (q > p) LOGI("%.*s", (int)(q - p), text.data() + p);
        p = q + 1;
    }
}

void MemLib::Print(const std::vector<int>& idx, int maxLines) const { MemLog(MemFormat(*this, idx, maxLines)); }

// ============================================================================
// 流水线：扫描状态 + 写监视命中 ⇒ 入库
// ============================================================================
int MemAddFromScan(MemLib& lib, const ScanState& st, const std::vector<ScanHit>& hits,
                   const uint8_t* ram, uint32_t ramSize, const std::string& gameCode,
                   const std::string& feature, const CheatGame* cur, int maxN)
{
    if (!ram || ramSize < 0x400000) { LOGW("记忆库: 主存不可用 ⇒ 跳过入库"); return 0; }
    if (maxN <= 0) maxN = 32;
    if ((int)st.addrs.size() > maxN) {
        LOGW("记忆库: 候选 %zu 条 > 入库上限 %d 条 ⇒ 本轮**不入库**（记忆库要保持人工可审）",
             st.addrs.size(), maxN);
        LOGW("记忆库: 继续用 --scan-eq/--scan-gt/--scan-lt/--scan-same 收窄，或 --mem-add-max 提高上限");
        return 0;
    }
    // 命中按写入基址排序（**副本**，不打乱调用方的 hits）
    std::vector<ScanHit> hx = hits;
    std::sort(hx.begin(), hx.end(), [](const ScanHit& a, const ScanHit& b) { return a.addr < b.addr; });

    std::string featName = feature;
    if (featName.empty() && cur) for (const CheatItem& it : cur->items) if (it.enabled) { featName = it.name; break; }

    int added = 0;
    for (uint32_t a : st.addrs) {
        if (a < 0x02000000u || a + (uint32_t)st.size > 0x02400000u) continue;
        MemEntry e;
        e.game   = gameCode.empty() ? "????" : gameCode;
        e.feature = !featName.empty() ? featName
                  : (std::string("扫描 ") + HexV(a, 8));
        e.addr = a; e.size = st.size;
        e.value = RdRam(ram, a, st.size);
        e.verdict = "CANDIDATE";
        e.source  = "scan+watch";
        // 证据聚合：按**区间重叠**取命中（写入基址可能比候选地址低半字），PC 取最早帧那条
        auto lo = std::lower_bound(hx.begin(), hx.end(), a - 3u,
                                   [](const ScanHit& h, uint32_t v) { return h.addr < v; });
        uint32_t n = 0, minF = 0xFFFFFFFFu, maxF = 0, vmin = 0xFFFFFFFFu, vmax = 0, pc = 0, pcMinF = 0xFFFFFFFFu;
        for (auto it = lo; it != hx.end() && it->addr < a + (uint32_t)st.size; ++it) {
            if (!Overlaps(a, st.size, it->addr, it->size)) continue;
            n++;
            if (it->frame < minF) minF = it->frame;
            if (it->frame > maxF) maxF = it->frame;
            if (it->val < vmin) vmin = it->val;
            if (it->val > vmax) vmax = it->val;
            if (it->frame < pcMinF) { pcMinF = it->frame; pc = it->pc; }
        }
        e.ev.writes = n;
        if (n) {
            e.ev.writerPc  = HexV(pc, 8);
            e.ev.frameFrom = minF;
            e.ev.frameTo   = maxF;
            e.ev.valMin    = HexV(vmin, 8);
            e.ev.valHi     = HexV(vmax, 8);
            e.ev.nature    = n > 30 ? "高频写（游戏每帧回写 ⇒ 需持续冻结，单次写会被覆盖）"
                             : (n <= 2 ? "极少写（配置/一次性 ⇒ 单次补丁即可）" : "低频写（事件驱动）");
            e.ev.inRange   = (e.value >= vmin && e.value <= vmax);
        }
        if (cur) {
            // ★ 只留有实义的 master：CMP 库大量游戏写作 `00000000 00000001` + 三对全零（实测 ABCJ 即如此），
            //   那是"没有 master"的占位 ⇒ 进库只会污染条目，并且每帧往 0 号地址（异常向量区）写值。
            for (const CheatCode& c : cur->master) {
                if (!c.addr) continue;
                char b[40]; snprintf(b, sizeof(b), "%08X %08X", c.addr, c.val);
                e.master.push_back(b);
            }
        }
        lib.Add(e);
        added++;
        LOGI("记忆库: +%s「%s」0x%08X=%s（证据：写 %u 次%s）",
             e.game.c_str(), e.feature.c_str(), e.addr, HexV(e.value, 8).c_str(), e.ev.writes,
             n ? "" : "，无写监视记录");
    }
    return added;
}

// ============================================================================
// 一键导入金手指面板
// ============================================================================
static bool ParseArLine(const std::string& line, CheatCode& out)
{
    const char* p = line.c_str();
    while (*p == ' ' || *p == '\t') p++;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) p += 2;
    char* e1 = nullptr;
    unsigned long a = strtoul(p, &e1, 16);
    if (e1 == p) return false;
    const char* q = e1;
    while (*q == ' ' || *q == '\t' || *q == ',') q++;
    if (*q == '0' && (q[1] == 'x' || q[1] == 'X')) q += 2;
    char* e2 = nullptr;
    unsigned long v = strtoul(q, &e2, 16);
    if (e2 == q) return false;
    out.addr = (uint32_t)a; out.val = (uint32_t)v;
    return true;
}

int MemImportToPanel(MemLib& lib, const std::vector<int>& idx, CheatGame& g,
                     bool markFavorite, bool enable, std::vector<int>* outIdx)
{
    int made = 0, reused = 0;
    for (int i : idx) {
        if (i < 0 || i >= (int)lib.entries.size()) continue;
        MemEntry& e = lib.entries[i];
        CheatCode c;
        if (!ParseArLine(e.ar(), c)) {
            LOGW("记忆库: 「%s」AR 码解析失败（%s）⇒ 跳过", e.feature.c_str(), e.ar().c_str());
            continue;
        }
        // 游戏没有 master 而条目自带 ⇒ 补上（⇒ 没有 usrcheat.dat 也能独立生效）
        if (g.master.empty() && !e.master.empty()) {
            for (const std::string& m : e.master) {
                CheatCode mc;
                if (ParseArLine(m, mc)) g.master.push_back(mc);
            }
            LOGI("记忆库: 从条目补齐 master 码 %zu 条", g.master.size());
        }
        // 去重：面板里已有**同一条码**的条目 ⇒ 只更新标记，绝不重复追加
        int at = -1;
        for (size_t k = 0; k < g.items.size(); k++) {
            const std::vector<CheatCode>& L = g.items[k].lines;
            if (L.size() == 1 && L[0].addr == c.addr && L[0].val == c.val) { at = (int)k; break; }
        }
        if (at >= 0) {
            reused++;
            if (markFavorite) g.items[at].favorite = true;
            if (enable && !g.items[at].enabled) { g.items[at].enabled = true; CheatTouchRecent(g, at); }
            LOGI("记忆库: 「%s」已存在于面板 #%d ⇒ 复用", e.feature.c_str(), at);
        } else {
            CheatItem it;
            it.name = e.feature.empty() ? HexV(e.addr, 8) : e.feature;
            it.desc = std::string("记忆库 ") + e.verdict +
                      (e.ev.writes ? ("｜" + e.ev.nature) : "｜无写监视证据") +
                      (e.note.empty() ? "" : ("｜" + e.note));
            it.lines.push_back(c);
            it.enabled = enable;
            it.favorite = markFavorite;
            g.items.push_back(it);
            at = (int)g.items.size() - 1;
            made++;
            if (enable) CheatTouchRecent(g, at);
            LOGI("记忆库: 导入面板 #%d「%s」（%s，%s）", at, it.name.c_str(), e.ar().c_str(), e.verdict.c_str());
        }
        if (outIdx) outIdx->push_back(at);
    }
    size_t on = 0;
    for (const CheatItem& it : g.items) if (it.enabled) on++;
    LOGI("记忆库: 一键导入 ⇒ 新增 %d 条、复用 %d 条（面板现共 %zu 条，启用 %zu 条）", made, reused, g.items.size(), on);
    return made + reused;
}

// ============================================================================
// 对照组（把"自己证明自己"的关口变成真关口）
// ============================================================================
bool MemControl::get(uint32_t addr, uint32_t& out) const
{
    for (const auto& p : v) if (p.first == addr) { out = p.second; return true; }
    return false;
}

bool MemControlDump(const MemLib& lib, const std::vector<int>& idx, const uint8_t* ram,
                    uint32_t ramSize, const std::string& path, std::string& err)
{
    if (!ram || ramSize < 0x400000) { err = "主存不可用"; return false; }
    FILE* f = OpenUTF8(path, "wb");
    if (!f) { err = "无法写入：" + path; return false; }
    fprintf(f, "# 对照组（%s）：同 ROM 同帧数、**未启用任何金手指**时各地址的实际值\n", MemToday().c_str());
    int n = 0;
    for (int i : idx) {
        if (i < 0 || i >= (int)lib.entries.size()) continue;
        const MemEntry& e = lib.entries[i];
        if (e.addr < 0x02000000u || e.addr + (uint32_t)e.size > 0x02400000u) continue;
        fprintf(f, "%08X %08X\n", e.addr, RdRam(ram, e.addr, e.size));
        n++;
    }
    fclose(f);
    LOGI("记忆库: 对照组已导出 %s（%d 个地址，未打补丁）", path.c_str(), n);
    err.clear();
    return n > 0;
}

bool MemControlLoad(MemControl& c, const std::string& path, std::string& err)
{
    std::string text;
    if (!ReadWholeFile(path, text)) { err = "打不开对照组文件：" + path; return false; }
    c.v.clear();
    size_t p = 0;
    while (p < text.size()) {
        size_t q = text.find('\n', p);
        if (q == std::string::npos) q = text.size();
        std::string line = text.substr(p, q - p);
        p = q + 1;
        if (line.empty() || line[0] == '#') continue;
        char* e1 = nullptr; char* e2 = nullptr;
        unsigned long a = strtoul(line.c_str(), &e1, 16);
        if (e1 == line.c_str()) continue;
        while (*e1 == ' ' || *e1 == '\t' || *e1 == '\r') e1++;
        unsigned long v = strtoul(e1, &e2, 16);
        if (e2 == e1) continue;
        c.v.push_back({ (uint32_t)a, (uint32_t)v });
    }
    err.clear();
    LOGI("记忆库: 对照组已载入 %s（%zu 个地址）", path.c_str(), c.v.size());
    return true;
}

// ============================================================================
// 读回校验（verdict 的唯一升级途径）
// ============================================================================
int MemCheckApplied(MemLib& lib, const std::vector<int>& idx, const uint8_t* ram,
                    uint32_t ramSize, int& failN, const MemControl* ctl)
{
    int pass = 0, noe = 0; failN = 0;
    for (int i : idx) {
        if (i < 0 || i >= (int)lib.entries.size()) continue;
        MemEntry& e = lib.entries[i];
        if (e.addr < 0x02000000u || e.addr + (uint32_t)e.size > 0x02400000u ||
            e.addr + (uint32_t)e.size > 0x02000000u + ramSize || !ram) {
            LOGW("记忆库: 「%s」地址越界（0x%08X）⇒ 跳过读回", e.feature.c_str(), e.addr);
            continue;
        }
        uint32_t got = RdRam(ram, e.addr, e.size);
        uint32_t cv = 0;
        bool haveCtl = ctl && ctl->get(e.addr, cv);
        e.ev.control = haveCtl ? HexV(cv, 8) : "";
        e.ev.checkAt = MemToday();
        e.updatedAt = e.ev.checkAt;
        if (got != e.value) {
            e.ev.check = "FAIL"; e.verdict = "CANDIDATE"; failN++;
            LOGI("记忆库读回: 0x%08X size%d 期望=%s 实际=%s ⇒ FAIL（补丁没驻留到这个地址）",
                 e.addr, e.size, HexV(e.value, 8).c_str(), HexV(got, 8).c_str());
        } else if (haveCtl && cv == e.value) {
            // ★ 不打补丁也是这个值 ⇒ 读回相等不构成"生效"证据，**不许**升 VERIFIED
            e.ev.check = "NO-EFFECT";
            if (e.verdict != "REJECTED") e.verdict = "CANDIDATE";
            noe++;
            LOGW("记忆库读回: 0x%08X 期望=实际=对照=%s ⇒ NO-EFFECT（打不打都一样，不构成生效证据）",
                 e.addr, HexV(got, 8).c_str());
        } else {
            e.ev.check = "PASS"; e.verdict = "VERIFIED"; pass++;
            LOGI("记忆库读回: 0x%08X size%d 期望=实际=%s%s ⇒ PASS（verdict=VERIFIED）",
                 e.addr, e.size, HexV(got, 8).c_str(),
                 haveCtl ? (", 对照=" + HexV(cv, 8) + " 不同").c_str() : "（无对照组）");
        }
    }
    LOGI("记忆库: 读回校验结束 ⇒ PASS %d / FAIL %d / NO-EFFECT %d", pass, failN, noe);
    return pass;
}

bool MemExportAr(const MemLib& lib, const std::vector<int>& idx, const std::string& outPath)
{
    FILE* f = OpenUTF8(outPath, "wb");
    if (!f) return false;
    fprintf(f, "# 金手指长期记忆库导出（%zu 条，%s）\n# 结论：VERIFIED=读回确认  CANDIDATE=待确认  REJECTED=人工否决\n",
            idx.size(), MemToday().c_str());
    for (int i : idx) {
        if (i < 0 || i >= (int)lib.entries.size()) continue;
        const MemEntry& e = lib.entries[i];
        fprintf(f, "# %s %s [%s] 写%u次 PC=%s 读回=%s\n", e.game.c_str(), e.feature.c_str(),
                e.verdict.c_str(), e.ev.writes, e.ev.writerPc.empty() ? "-" : e.ev.writerPc.c_str(),
                e.ev.check.empty() ? "-" : e.ev.check.c_str());
        for (const std::string& m : e.master) fprintf(f, "%s\n", m.c_str());
        fprintf(f, "%s\n", e.ar().c_str());
    }
    fclose(f);
    LOGI("记忆库: 已导出 AR 文本 %s（%zu 条）", outPath.c_str(), idx.size());
    return true;
}

std::string MemToday()
{
    time_t t = time(nullptr);
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char b[32];
    strftime(b, sizeof(b), "%Y-%m-%d", &tmv);
    return b;
}

// ============================================================================
// 无 ROM 自检（--mem-selftest）
// ============================================================================
bool MemSelfTest(std::string& report)
{
    char line[512];
    int pass = 0, fail = 0;
    auto ck = [&](const char* name, bool ok) {
        snprintf(line, sizeof(line), "%s %s\n", ok ? "PASS" : "FAIL", name);
        report += line;
        LOGI("记忆库自检: %s ⇒ %s", name, ok ? "PASS" : "FAIL");
        if (ok) pass++; else fail++;
    };

    // ① AR 码分型
    {
        MemEntry e; e.addr = 0x02399E30; e.size = 4; e.value = 0x3B9ACA00;
        ck("AR 32 位写码 = 02399E30 3B9ACA00", e.ar() == "02399E30 3B9ACA00");
        e.size = 2; ck("AR 16 位写码类型半字节 = 1", e.ar() == "12399E30 3B9ACA00");
        e.size = 1; ck("AR 8 位写码类型半字节 = 2",  e.ar() == "22399E30 3B9ACA00");
    }

    // ② JSON 往返（含中文、标签、master、证据）
    {
        MemLib lib;
        MemEntry a; a.game = "ABCJ"; a.feature = "金钱"; a.addr = 0x02399E30; a.size = 4;
        a.value = 0x3B9ACA00; a.source = "selftest";
        a.tags = { "常用", "扫描" }; a.master = { "02E02E90 E1000000" };
        a.ev.writes = 891; a.ev.writerPc = "0x02000CA0"; a.ev.frameFrom = 11; a.ev.frameTo = 900;
        a.ev.valMin = "0x000001F4"; a.ev.valHi = "0x3B9ACA00"; a.ev.inRange = true;
        int i1 = lib.Add(a);
        MemEntry b = a; b.addr = 0x023FFFA0; b.value = 0x63; b.feature = "体力"; b.ev.writes = 1;
        int i2 = lib.Add(b);
        ck("入库 2 条", i1 == 0 && i2 == 1 && lib.entries.size() == 2);

        std::string text = lib.entries[0].toJson().dump(2);
        Json back; std::string err;
        bool parsed = JsonParse(text, back, err);
        ck("JSON 往返解析成功", parsed && back.isObj());
        MemEntry c; EntryFromJson(back, c);
        ck("往返后字段一致（中文/十六进制/证据）",
           c.game == "ABCJ" && c.feature == "金钱" && c.addr == 0x02399E30 && c.size == 4 &&
           c.value == 0x3B9ACA00 && c.tags.size() == 2 && c.master.size() == 1 &&
           c.ev.writes == 891 && c.ev.writerPc == "0x02000CA0" && c.ev.frameFrom == 11 &&
           c.ev.inRange && c.ar() == "02399E30 3B9ACA00");

        Json h = Json::O(); h.set("game", "ABCJ"); h.set("feature", "手改"); h.set("ar", "12399E30 00000064");
        MemEntry m; EntryFromJson(h, m);
        ck("仅给 ar 也能反推（16 位写 / 地址 / 值）", m.size == 2 && m.addr == 0x02399E30 && m.value == 0x64);

        std::string berr; Json bad;
        ck("坏 JSON 被拒且有报错线索", !JsonParse("{ \"entries\": [", bad, berr) && !berr.empty());
        Json bad2; std::string berr2;
        ck("尾部多余内容被拒", !JsonParse("{} []", bad2, berr2));
        Json ok1; std::string e1s;
        ck("容忍注释与 UTF-8", JsonParse("{ // 行注释\n\"a\":\"中文\" }", ok1, e1s) && ok1.at("a")->asStr() == "中文");
    }

    // ③ 去重与合并规则
    {
        MemLib L;
        MemEntry e; e.game = "ABCJ"; e.feature = "金钱"; e.addr = 0x02399E30; e.size = 4; e.value = 1;
        L.Add(e);
        MemEntry e2 = e; e2.value = 2; e2.verdict = "VERIFIED"; e2.ev.check = "PASS";
        int i = L.Add(e2);
        ck("同地址合并（不新增）", L.entries.size() == 1 && i == 0 && L.entries[0].value == 2);
        ck("带读回 PASS 的 VERIFIED 被接受", L.entries[0].verdict == "VERIFIED");
        MemEntry ef = e2; ef.addr = 0x0200AB10; ef.verdict = "VERIFIED"; ef.ev.check.clear();
        L.Add(ef);
        ck("VERIFIED 不可伪造（无 check=PASS ⇒ 降回 CANDIDATE）",
           L.entries[1].verdict == "CANDIDATE" && L.entries[1].addr == 0x0200AB10);
        L.entries.clear();
        L.Add(e);
        MemEntry e2b = e; e2b.value = 2; e2b.verdict = "VERIFIED"; e2b.ev.check = "PASS";
        L.Add(e2b);
        MemEntry e3 = e2b; e3.verdict = "CANDIDATE";
        L.Add(e3);
        ck("VERIFIED 不被再扫描降级", L.entries.size() == 1 && L.entries[0].verdict == "VERIFIED");
        MemEntry e4 = e3; e4.value = 99;
        L.Add(e4);
        ck("期望值变化 ⇒ 旧结论作废", L.entries[0].verdict == "CANDIDATE" && L.entries[0].ev.check.empty());
        MemEntry e5 = L.entries[0]; e5.verdict = "REJECTED"; e5.note = "人工否决"; L.Add(e5);
        MemEntry e6 = L.entries[0]; e6.note.clear(); e6.verdict = "CANDIDATE"; L.Add(e6);
        ck("人工备注/否决优先于机器重扫", L.entries[0].verdict == "REJECTED" && L.entries[0].note == "人工否决");
        MemEntry e7 = L.entries[0]; e7.game = "ABCK"; L.Add(e7);
        ck("不同游戏码不合并", L.entries.size() == 2);
    }

    // ④ 检索
    {
        MemLib L;
        MemEntry e; e.game = "ABCJ"; e.feature = "金钱"; e.addr = 0x02399E30; e.value = 0x3B9ACA00;
        e.tags = { "常用" }; L.Add(e);
        MemEntry f = e; f.addr = 0x023FFFA0; f.feature = "体力"; f.value = 99; L.Add(f);
        ck("按地址检索（带 0x）", L.Find("0x02399E30").size() == 1);
        ck("按地址检索（去 0x、小写）", L.Find("2399e30").size() == 1);
        ck("按期望值检索", L.Find("0x63").size() == 1);
        ck("按功能名检索", L.Find("金钱").size() == 1);
        ck("按标签检索", L.Find("常用").size() == 2);
        ck("按结论检索（大小写不敏感）", L.Find("candidate").size() == 2);
        ck("未命中返回空", L.Find("不存在的功能xyz").empty());
        ck("空串 = 全库", L.Find("").size() == 2);
        ck("按游戏码检索", L.ForGame("ABCJ").size() == 2);
    }

    // ⑤ 一键导入面板（含去重复用、master 补齐）
    {
        MemLib L;
        MemEntry e; e.game = "ABCJ"; e.feature = "金钱"; e.addr = 0x02399E30; e.size = 4;
        e.value = 0x3B9ACA00; e.verdict = "VERIFIED"; e.master = { "02E02E90 E1000000" }; L.Add(e);
        CheatGame g; memcpy(g.code, "ABCJ", 4);
        CheatItem old; old.name = "既有条目"; old.lines.push_back({ 0x02000000u, 1u }); g.items.push_back(old);
        ck("导入前面板 1 条 / 无 master", g.items.size() == 1 && g.master.empty());
        int n = MemImportToPanel(L, L.All(), g, true, true, nullptr);
        ck("导入后面板 2 条", n == 1 && g.items.size() == 2);
        CheatItem& it = g.items[1];
        ck("AR 解成 CheatCode（保留类型半字节位）",
           it.lines.size() == 1 && it.lines[0].addr == 0x02399E30u && it.lines[0].val == 0x3B9ACA00u);
        ck("导入项名称/收藏/启用", it.name == "金钱" && it.favorite && it.enabled);
        ck("无 dat 时 master 码由条目补齐", g.master.size() == 1 && g.master[0].addr == 0x02E02E90u);
        ck("启用项进最近使用 LRU", !g.recent.empty());
        size_t before = g.items.size();
        int n2 = MemImportToPanel(L, L.All(), g, false, false, nullptr);
        ck("重复导入不产生第二条（复用）", g.items.size() == before && n2 == 1 && g.items[1].enabled);
        // 已有同码条目 ⇒ 复用而非新增
        CheatGame g2; memcpy(g2.code, "ABCJ", 4);
        CheatItem same; same.name = "库外同名同码"; same.lines.push_back({ 0x02399E30u, 0x3B9ACA00u });
        g2.items.push_back(same);
        MemImportToPanel(L, L.All(), g2, true, true, nullptr);
        ck("面板里已有同码 ⇒ 复用并打标记", g2.items.size() == 1 && g2.items[0].favorite && g2.items[0].enabled);
    }

    // ⑥ 读回校验 ⇒ verdict 升级
    {
        MemLib L;
        MemEntry e; e.game = "ABCJ"; e.feature = "金钱"; e.addr = 0x02399E30; e.size = 4;
        e.value = 0x3B9ACA00; L.Add(e);
        MemEntry f = e; f.addr = 0x02001000; f.value = 0x11223344; L.Add(f);
        MemEntry g = e; g.addr = 0x03000000; g.feature = "越界"; L.Add(g);
        std::vector<uint8_t> ram(0x400000, 0);
        uint32_t off = 0x02399E30u - 0x02000000u;
        ram[off] = 0x00; ram[off + 1] = 0xCA; ram[off + 2] = 0x9A; ram[off + 3] = 0x3B;   // 小端 = 0x3B9ACA00
        std::vector<uint8_t> ram2(0x400000, 0);     // 全 0 ⇒ 模拟"补丁没生效"
        int fl = -1;
        ck("读回相等 ⇒ PASS 且升级 VERIFIED",
           MemCheckApplied(L, { 0 }, ram.data(), 0x400000, fl) == 1 && L.entries[0].verdict == "VERIFIED" &&
           L.entries[0].ev.check == "PASS" && !L.entries[0].ev.checkAt.empty() && fl == 0);
        ck("读回不等 ⇒ FAIL 且退回 CANDIDATE",
           MemCheckApplied(L, { 1 }, ram2.data(), 0x400000, fl) == 0 && fl == 1 &&
           L.entries[1].verdict == "CANDIDATE" && L.entries[1].ev.check == "FAIL");
        ck("主存外地址拒绝读回",
           MemCheckApplied(L, { 2 }, ram.data(), 0x400000, fl) == 0 && fl == 0 && L.entries[2].ev.check.empty());
        ck("VERIFIED 条目被重新扫描仍保留（经 Add）", [&]{
            MemEntry re = L.entries[0]; re.verdict = "CANDIDATE"; L.Add(re);
            return L.entries[0].verdict == "VERIFIED";
        }());

        // ★ 对照组：把"写进去再读回来"这种自证，变成能判出"补丁其实没起作用"的真关口
        {
            MemLib L2;
            MemEntry x; x.game = "ABCJ"; x.addr = 0x02399E30; x.value = 0x3B9ACA00; L2.Add(x);
            MemEntry y; y.game = "ABCJ"; y.addr = 0x02399E34; y.value = 0x3B9ACA00; L2.Add(y);
            std::vector<uint8_t> r(0x400000, 0);
            auto put = [&](uint32_t a, uint32_t v) {
                uint32_t o = a - 0x02000000u;
                r[o] = (uint8_t)v; r[o + 1] = (uint8_t)(v >> 8); r[o + 2] = (uint8_t)(v >> 16); r[o + 3] = (uint8_t)(v >> 24);
            };
            put(0x02399E30, 0x3B9ACA00); put(0x02399E34, 0x3B9ACA00);   // 两条都已"生效"
            MemControl c2; c2.v = { { 0x02399E30u, 0x1F4u }, { 0x02399E34u, 0x3B9ACA00u } };
            int fl2 = -1;
            ck("对照 != 期望 ⇒ PASS 且把对照值记进证据",
               MemCheckApplied(L2, { 0 }, r.data(), 0x400000, fl2, &c2) == 1 &&
               L2.entries[0].verdict == "VERIFIED" && L2.entries[0].ev.check == "PASS" &&
               L2.entries[0].ev.control == "0x000001F4");
            ck("对照 == 期望 ⇒ NO-EFFECT，不许升 VERIFIED",
               MemCheckApplied(L2, { 1 }, r.data(), 0x400000, fl2, &c2) == 0 && fl2 == 0 &&
               L2.entries[1].ev.check == "NO-EFFECT" && L2.entries[1].verdict == "CANDIDATE");
            ck("NO-EFFECT 不虚报成 FAIL", fl2 == 0);
            ck("对照组缺该地址 ⇒ 按无对照判 PASS",
               MemCheckApplied(L2, { 1 }, r.data(), 0x400000, fl2) == 1 &&
               L2.entries[1].ev.check == "PASS" && L2.entries[1].verdict == "VERIFIED" &&
               L2.entries[1].ev.control.empty());
            std::string cerr;
            bool dumped = MemControlDump(L2, { 0, 1 }, r.data(), 0x400000, "memlib_ctl.txt", cerr);
            MemControl c3; uint32_t vv = 0;
            bool loaded = dumped && MemControlLoad(c3, "memlib_ctl.txt", cerr);
            ck("对照组导出/载入往返",
               loaded && c3.v.size() == 2 && c3.get(0x02399E30, vv) && vv == 0x3B9ACA00 &&
               !c3.get(0x02FFFFFF, vv));
            ck("对照组缺文件 ⇒ 报错不崩", !MemControlLoad(c3, "no_such_ctl.txt", cerr) && !cerr.empty());
            std::remove("memlib_ctl.txt");
        }
    }

    // ⑦ 落盘往返（真实文件）
    {
        MemLib L;
        MemEntry e; e.game = "ABCJ"; e.feature = "金钱"; e.addr = 0x02399E30; e.value = 0x3B9ACA00;
        e.tags = { "常用" }; e.ev.writes = 891; L.Add(e);
        std::string err;
        const char* tmp = "memlib_selftest.json";
        bool saved = L.SaveAs(tmp, err);
        MemLib L2; std::string err2;
        bool loaded = saved && L2.Load(tmp, err2);
        ck("存盘后重新载入字段一致",
           saved && loaded && L2.entries.size() == 1 && L2.entries[0].feature == "金钱" &&
           L2.entries[0].addr == 0x02399E30 && L2.entries[0].tags.size() == 1 &&
           L2.entries[0].ev.writes == 891 && !L2.path.empty());
        ck("缺文件时报错而非崩", !L2.Load("no_such_lib_xyz.json", err2) && !err2.empty());
        MemLib L3; std::string err3;
        ck("非记忆库文件被拒（format 校验）", !L3.Load("README.md", err3));
        std::remove(tmp);
        ck("自检临时文件已清理", !OpenUTF8(tmp, "rb"));
    }

    // ⑧ 从扫描状态 + 命中批量入库（合成，不跑 ROM）
    {
        ScanState st; st.size = 4;
        st.addrs = { 0x02399E30u, 0x02001000u };
        st.vals  = { 0x000001F4u, 0u };     // 基线是**旧值** ⇒ 入库必须取当前主存值而不是基线
        std::vector<ScanHit> hits;
        for (uint32_t f = 11; f <= 110; f++) hits.push_back({ f, 0, 0x02000CA0u, 0x02399E30u, 4, 0x1F4 + f });
        hits.push_back({ 50, 0, 0x02100000u, 0x02399E2Eu, 4, 0x777 });   // 低址重叠（区间判定）
        std::vector<uint8_t> ram(0x400000, 0);
        uint32_t off = 0x02399E30u - 0x02000000u;
        ram[off] = 0x00; ram[off + 1] = 0xCA; ram[off + 2] = 0x9A; ram[off + 3] = 0x3B;   // 小端 = 0x3B9ACA00
        MemLib L;
        int n = MemAddFromScan(L, st, hits, ram.data(), 0x400000, "ABCJ", "金钱", nullptr, 32);
        ck("批量入库 2 条且带功能名", n == 2 && L.entries.size() == 2 && L.entries[0].feature == "金钱");
        ck("证据聚合含重叠写入（101 次而非 100）",
           L.entries[0].ev.writes == 101 && L.entries[0].ev.writerPc == "0x02000CA0" &&
           L.entries[0].ev.frameFrom == 11 && L.entries[0].ev.frameTo == 110);
        ck("期望值取自主存而非基线", L.entries[0].value == 0x3B9ACA00 && L.entries[0].ar() == "02399E30 3B9ACA00");
        ck("无命中的候选证据为空", L.entries[1].ev.writes == 0 && L.entries[1].ev.nature.empty());
        ck("性质判定 = 高频写", L.entries[0].ev.nature.find("高频写") != std::string::npos);
        ScanState big; big.size = 4;
        for (uint32_t i = 0; i < 40; i++) big.addrs.push_back(0x02000000u + i * 4u);
        MemLib L2;
        ck("候选数超上限 ⇒ 拒绝入库", MemAddFromScan(L2, big, hits, ram.data(), 0x400000, "ABCJ", "x", nullptr, 32) == 0);
    }

    snprintf(line, sizeof(line), "记忆库自检: %d/%d PASS\n", pass, pass + fail);
    report += line;
    LOGI("记忆库自检: %d/%d PASS", pass, pass + fail);
    return fail == 0;
}
