// ============================================================================
// cheat.cpp —— 内置金手指/作弊模块实现（第 62 轮）
//   · `usrcheat.dat`（R4）读取：格式照 `tools/usrcheat.py`（Kaitai: edo9300/usrcheat.ksy）逐字移植。
//   · **AR/R4 码解释器**：码型清单见 docs/CHEAT_MODULE.md §二。
// ============================================================================
#include "cheat.h"
#include "../common.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>

// ---------------------------------------------------------------- 小工具
static uint32_t RdU32(const std::vector<uint8_t>& d, size_t o)
{
    if (o + 4 > d.size()) return 0;
    return (uint32_t)d[o] | ((uint32_t)d[o + 1] << 8) | ((uint32_t)d[o + 2] << 16) | ((uint32_t)d[o + 3] << 24);
}
static uint64_t RdU64(const std::vector<uint8_t>& d, size_t o)
{
    if (o + 8 > d.size()) return 0;
    return (uint64_t)RdU32(d, o) | ((uint64_t)RdU32(d, o + 4) << 32);
}
static std::string RdStrZ(const std::vector<uint8_t>& d, size_t o, size_t* next)
{
    std::string s;
    while (o < d.size() && d[o] != 0) s.push_back((char)d[o++]);
    if (next) *next = o + 1;
    return s;
}
static size_t Align4(size_t o) { return (o + 3) & ~(size_t)3; }

// ---------------------------------------------------------------- usrcheat.dat 读取
// item: u32(len b24 | flags b4 | type b4) + name strz + desc strz + align4
//       + [type&1==0] u32 num + (u32 addr, u32 val)*num
//       + [type&1==1] children[len]（递归；本实现按"扁平化子项"处理）
// ★ 注意：顶层条目数 = 块头里的 cheatCount；**组（type&1==1）的子项数是"按字节长度直到组末"**，
//   不是条目数 —— 首版把组长度当条目数传入，导致解析失控（`--test` 跑到超时被杀）。这里用 endOff 界定。
// items 解析（带**全局预算**与**深度限制**，防止畸形条目导致失控；首版无预算 ⇒ 解析挂死）
//   item: u32(len b24 | flags b4 | type b4) + name strz + desc strz + align4
//         + [type&1==0] u32 num + (u32 addr,u32 val)*num        （普通条目）
//         + [type&1==1] 子条目数组（**按字节长度 len 界定**，非条目数） （分组）
// items 解析（带**全局预算**与**深度限制**；返回解析结束位置）
//   item: u32(len b24 | flags b4 | type b4) + name strz + desc strz + align4
//         + [type&1==0] u32 numWords + numWords×u32（numWords 是**字数**，1 条码 = 2 个字）
//         + [type&1==1] 子条目数组（**数量 = len**，与顶层同理；不是字节长度）
//   ⚠️ 两处订正（均对照 tools/usrcheat.py）：
//     ① `num` 是 u32 **字数**（首版当码对数 ⇒ 多读一倍 ⇒ 漂移）；
//     ② **组的子项数 = len**（首版当"字节长度" ⇒ 递归越界 ⇒ 条目数 1079 vs 正确 335）。
static size_t ParseItems(const std::vector<uint8_t>& d, size_t off, uint32_t count, size_t endOff,
                         std::vector<CheatItem>& out, int depth, int& budget)
{
    if (depth > 16) return off;
    size_t o = off;
    uint32_t i = 0;
    while (o + 4 <= d.size() && o < endOff && budget > 0) {
        if (count && i >= count) break;
        i++; budget--;
        uint32_t hdr  = RdU32(d, o); o += 4;
        uint32_t len  = hdr & 0xFFFFFFu;
        uint32_t type = (hdr >> 28) & 0xF;
        size_t o2 = o;
        CheatItem it;
        it.name = RdStrZ(d, o2, &o2);
        it.desc = RdStrZ(d, o2, &o2);
        o2 = Align4(o2);
        if (type & 1) {                       // 分组：子项数量 = len
            std::vector<CheatItem> kids;
            size_t after = ParseItems(d, o2, len, endOff, kids, depth + 1, budget);
            for (auto& k : kids) {
                if (!it.name.empty()) k.name = it.name + " / " + k.name;
                out.push_back(std::move(k));
            }
            o = after;
        } else {                              // 普通条目：numWords 个 u32
            uint32_t numWords = RdU32(d, o2); o2 += 4;
            if (numWords > 65536) numWords = 65536;
            uint32_t pairs = numWords / 2;
            for (uint32_t k = 0; k < pairs && o2 + 8 <= d.size() && budget > 0; k++, o2 += 8, budget--)
                it.lines.push_back(CheatCode{ RdU32(d, o2), RdU32(d, o2 + 4) });
            o = o2 + (numWords & 1u) * 4u;
            out.push_back(std::move(it));
        }
    }
    return o;
}

bool CheatEngine::LoadUsrCheat(const char* path)
{
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) { lastError = "无法打开 usrcheat.dat"; return false; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); lastError = "文件为空"; return false; }
    dat.resize((size_t)sz);
    size_t got = fread(dat.data(), 1, (size_t)sz, f);
    fclose(f);
    dat.resize(got);
    if (dat.size() < 16 || memcmp(dat.data(), "R4 CheatCode", 12) != 0) {
        lastError = "不是 R4 usrcheat.dat（magic 不符）";
        return false;
    }
    uint32_t glOff = RdU32(dat, 12);
    games.clear(); gameOff.clear();
    size_t o = glOff;
    while (o + 16 <= dat.size()) {
        uint32_t code = RdU32(dat, o);
        uint32_t crc  = RdU32(dat, o + 4);
        uint64_t foff = RdU64(dat, o + 8);
        if (!foff) break;
        CheatGame g;
        memcpy(g.code, &code, 4); g.code[4] = 0;
        g.crc32 = crc;
        games.push_back(std::move(g));          // ★ 只填索引，条目块留待 SelectGame
        gameOff.push_back((size_t)foff);
        o += 16;
    }
    lastError.clear();
    LOGI("[cheat] usrcheat.dat 索引解析完成：%u 款游戏（惰性解析条目）", (unsigned)games.size());
    return true;
}

// 解析选中游戏的条目块（master codes + 条目）
bool CheatEngine::SelectGame(int idx)
{
    if (idx < 0 || idx >= (int)games.size() || idx >= (int)gameOff.size()) { lastError = "游戏下标越界"; return false; }
    CheatGame& g = games[idx];
    if (!g.items.empty() || !g.name.empty()) { curGame = idx; return true; }   // 已解析过
    size_t p = gameOff[idx];
    if (p >= dat.size()) { lastError = "块偏移越界"; return false; }
    g.name = RdStrZ(dat, p, &p);
    p = Align4(p);
    uint32_t cnt = RdU32(dat, p); p += 4;
    uint32_t cheatCount = cnt & 0x0FFFFFFFu;
    // ★★ 第 64 轮订正（对照 tools/usrcheat.py）：master codes 是 **4 对（= 4×8 字节）**，
    //   旧实现循环 8 次（= 64 字节）⇒ 多吃掉 32 字节 ⇒ **每个游戏的第 1 条金手指被吞掉**
    //   （症状：ABCJ 条目 334 vs 参考 335，且缺的正是第 1 条「金钱MAX」）。
    for (int k = 0; k < 4 && p + 8 <= dat.size(); k++, p += 8)
        g.master.push_back(CheatCode{ RdU32(dat, p), RdU32(dat, p + 4) });
    // ★★ 关键订正：**每个游戏的块以其"下一个游戏的块偏移"为界**（对照 tools/usrcheat.py 的 `end`）
    //   首版用文件末尾当界 ⇒ 越界读到下一款的条目（症状：条目数 1079 vs 正确 335）。
    size_t blkEnd = dat.size();
    for (size_t o2 : gameOff) if (o2 > gameOff[idx] && o2 < blkEnd) blkEnd = o2;
    int budget = 200000;
    ParseItems(dat, p, cheatCount, blkEnd, g.items, 0, budget);   // 顶层：数量 = cheatCount
    curGame = idx;
    LOGI("[cheat] 已解析 %s「%s」：条目=%d master码行=%d", g.code, g.name.c_str(),
         (int)g.items.size(), (int)g.master.size());
    return true;
}

int CheatEngine::FindGame(const char* code4) const
{
    if (!code4) return -1;
    for (size_t i = 0; i < games.size(); i++) {
        const char* c = games[i].code;
        bool eq = true;
        for (int k = 0; k < 4; k++) {
            char a = c[k], b = code4[k];
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) { eq = false; break; }
        }
        if (eq && code4[4] == 0) return (int)i;
    }
    return -1;
}

std::string CheatEngine::GameTitleAt(int idx) const
{
    if (idx < 0 || idx >= (int)games.size()) return std::string();
    if (!games[(size_t)idx].name.empty()) return games[(size_t)idx].name;
    if (idx >= (int)gameOff.size()) return std::string();
    const size_t p = gameOff[(size_t)idx];
    if (p >= dat.size()) return std::string();
    return RdStrZ(dat, p, nullptr);
}

// ---------------------------------------------------------------- AR/R4 码解释器
// 码型（docs/CHEAT_MODULE.md §二 + R4 扩展）：
//   0x0/0x1/0x2  32/16/8 位写（addr = 低 28 位 + 偏移寄存器）
//   0x3/0x4/0x5  位运算（OR/AND/XOR，16 位）
//   0x6          16 位"若等于则写"（addr+off, val）—— 条件写
//   0x7          16 位"若不等则写"
//   0x8          8 位填充分（addr/val 形如 o1vvvvvv）
//   0xA/0xB      8/16 位带偏移写（R4 扩展，语义同 0x2/0x1 + off）
//   0xC0         循环：重复 N 次的代码块（到 0xD2 或码尾）
//   0xD0/D1      16 位条件 == / !=（addr+off, val）
//   0xD2         条件结束（出栈）
//   0xD3         16 位"若 addr 低半 == 0 则写"
//   0xD5/0xD8/0xDC 偏移寄存器：载入 / 加 / 自增（+4）
//   0xE0/0xE2    整块裸字节拷贝：后续 (len+1) 个"字"按字节流写入 addr
//   0xF0         延时（帧计数；本实现记录到 st.delay）
//   0x94         按键条件（0x94000130 val：val 中为 0 的位表示"按住"）
int CheatEngine::RunCodePayload(const std::vector<CheatCode>& code, int pc, uint32_t addr,
                                uint32_t len, State& st, CheatMem& mem)
{
    // len = 载荷字数 - 1（R4 约定：E0000000 000000A8 ⇒ 0xA8 字节 = 42 个字 ⇒ len=41）
    uint32_t nwords = len / 4 + 1;
    uint32_t a = addr;
    for (uint32_t k = 0; k < nwords; k++) {
        uint32_t w = (k < code.size() ? code[k].val : 0);
        if (dryRun) { if ((int)trace.size() < maxTrace) for (int b = 0; b < 4; b++) trace.push_back(WriteRec{ a + (uint32_t)b, 1, (w >> (b * 8)) & 0xFF }); }
        else { for (int b = 0; b < 4; b++) mem.wr8(a + (uint32_t)b, (uint8_t)((w >> (b * 8)) & 0xFF)); }
        st.writes++;
        a += 4;
    }
    return (int)nwords;
}

int CheatEngine::RunCodes(const std::vector<CheatCode>& code, State& st, CheatMem& mem)
{
    int executed = 0;
    for (int pc = 0; pc < (int)code.size(); pc++) {
        uint32_t c = code[pc].addr, v = code[pc].val;
        // ★★★ 第 63 轮订正（关键）：R4/AR 码的**类型是 `c >> 28`（高 4 位）**，
        //   而 `c & 0x0FFFFFFF` 是完整地址（含 0x02 段前缀）。
        //   旧实现用 `c >> 24`（高 8 位）当类型 ⇒ `0x02399E30`（金钱 MAX，本应 32 位写）被误判成 `case 0x02`（8 位写），
        //   而 `0x1239FBD6`（16 位写）落到 default 被当成"未知码型"。
        //   ⇒ 修后：写类按**类型半字节**分派；`0xD?` / `0xE?` 系按**高字节**分辨具体操作。
        uint32_t op = c >> 24;                 // 高字节（D/E 系操作用）
        uint32_t t  = (c >> 28) & 0xF;         // 类型半字节
        uint32_t a  = (c & 0x0FFFFFFF) + st.off;
        if (st.writes > maxWrites) break;      // 失控保护
        if (st.condDepth > 0 && st.condSkip[st.condDepth - 1]) {
            st.skipped++;
            if (op == 0xD2) st.condDepth--;
            continue;
        }
        executed++;
        switch (t) {
            case 0x0:   // 32 位写
                if (dryRun) trace.push_back(WriteRec{ a, 4, v }); else mem.wr32(a, v);
                st.writes++; break;
            case 0x1:   // 16 位写
                if (dryRun) trace.push_back(WriteRec{ a, 2, v }); else mem.wr16(a, (uint16_t)v);
                st.writes++; break;
            case 0x2:   // 8 位写
                if (dryRun) trace.push_back(WriteRec{ a, 1, v }); else mem.wr8(a, (uint8_t)v);
                st.writes++; break;
            case 0x3: { uint16_t o = mem.rd16(a); if (!dryRun) mem.wr16(a, (uint16_t)(o | v)); st.writes++; break; }   // OR
            case 0x4: { uint16_t o = mem.rd16(a); if (!dryRun) mem.wr16(a, (uint16_t)(o & v)); st.writes++; break; }   // AND
            case 0x5: { uint16_t o = mem.rd16(a); if (!dryRun) mem.wr16(a, (uint16_t)(o ^ v)); st.writes++; break; }   // XOR
            case 0x6:   // 16 位"若相等则写"
                if (mem.rd16(a) == (v & 0xFFFFu)) { if (dryRun) trace.push_back(WriteRec{ a + 2, 2, v >> 16 }); else mem.wr16(a + 2, (uint16_t)(v >> 16)); st.writes++; }
                break;
            case 0x7:   // 16 位"若不等则写"
                if (mem.rd16(a) != (v & 0xFFFFu)) { if (dryRun) trace.push_back(WriteRec{ a + 2, 2, v >> 16 }); else mem.wr16(a + 2, (uint16_t)(v >> 16)); st.writes++; }
                break;
            case 0x8: { // 8 位填充：o1vvvvvv
                uint32_t step = (v >> 24) & 0xFF, base = a;
                uint32_t cnt = (v >> 16) & 0xFF, val8 = v & 0xFF;
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t aa = base + k * (step ? step : 1);
                    if (dryRun) trace.push_back(WriteRec{ aa, 1, val8 }); else mem.wr8(aa, (uint8_t)val8);
                    st.writes++;
                }
                break; }
            case 0x9:   // 0x94 = 按键条件
                if (op == 0x94) {
                    uint32_t key = mem.keyInput();
                    bool ok = ((~v) & key & 0x0FFFu) == ((~v) & 0x0FFFu);
                    if (st.condDepth < 16) { st.condSkip[st.condDepth] = !ok; st.condDepth++; }
                } else st.skipped++;
                break;
            case 0xA:   // R4：8 位写（带偏移）
                if (dryRun) trace.push_back(WriteRec{ a, 1, v }); else mem.wr8(a, (uint8_t)v);
                st.writes++; break;
            case 0xB:   // R4：16 位写（带偏移）
                if (dryRun) trace.push_back(WriteRec{ a, 2, v }); else mem.wr16(a, (uint16_t)v);
                st.writes++; break;
            case 0xC: { // 0xC0 = 循环（把 [pc+1 .. 下一个 0xD2/码尾] 重复 v 次）
                if (op != 0xC0) { st.skipped++; break; }
                int endp = pc + 1;
                while (endp < (int)code.size() && (code[endp].addr >> 24) != 0xD2) endp++;
                std::vector<CheatCode> body(code.begin() + pc + 1, code.begin() + endp);
                uint32_t times = v; if (times > 4096) times = 4096;
                for (uint32_t tt = 0; tt < times; tt++) { RunCodes(body, st, mem); if (st.writes > maxWrites) break; }
                pc = endp;
                break; }
            case 0xD:
                switch (op) {
                    case 0xD0: case 0xD1:            // 16 位条件 == / !=
                        if (st.condDepth < 16) {
                            uint16_t cur = mem.rd16(a);
                            bool ok = (op == 0xD0) ? (cur == (uint16_t)v) : (cur != (uint16_t)v);
                            st.condSkip[st.condDepth] = !ok;
                            st.condDepth++;
                        }
                        break;
                    case 0xD2:                        // 条件结束
                        if (st.condDepth > 0) st.condDepth--;
                        break;
                    case 0xD3:                        // 16 位"若 addr 低半 == 0 则写"
                        if ((a & 0xFFFFu) == 0) { if (dryRun) trace.push_back(WriteRec{ a + 2, 2, v }); else mem.wr16(a + 2, (uint16_t)v); st.writes++; }
                        break;
                    case 0xD5: st.off = v; break;      // 载入偏移
                    case 0xD8: st.off += v; break;     // 偏移加
                    case 0xDC: st.off += 4; break;     // 偏移自增
                    default: st.skipped++; if (getenv("HMDS_CHEAT_DBG")) fprintf(stderr, "[cheat] 未实现 D 系 0x%02X\n", op); break;
                }
                break;
            case 0xE: {                            // 0xE0 / 0xE2 = 整块裸字节拷贝
                if (op != 0xE0 && op != 0xE2) { st.skipped++; break; }
                int used = RunCodePayload(code, pc + 1, (c & 0x0FFFFFFF), v, st, mem);
                pc += used;
                break; }
            case 0xF: st.delay = (int)v; break;    // 0xF0 延时
            default:
                st.skipped++;
                if (getenv("HMDS_CHEAT_DBG")) fprintf(stderr, "[cheat] 未知码型 0x%02X @pc=%d\n", op, pc);
                break;
        }
    }
    return executed;
}

int CheatEngine::RunItem(int idx, State& st, CheatMem& mem)
{
    const CheatGame* g = Cur();
    if (!g || idx < 0 || idx >= (int)g->items.size()) return -1;
    int n = 0;
    if (!g->master.empty()) n += RunCodes(g->master, st, mem);
    n += RunCodes(g->items[idx].lines, st, mem);
    return n;
}

int CheatEngine::RunEnabled(State& st, CheatMem& mem)
{
    const CheatGame* g = Cur();
    if (!g) return -1;
    int n = 0;
    if (!g->master.empty()) n += RunCodes(g->master, st, mem);
    for (size_t i = 0; i < g->items.size(); i++)
        if (g->items[i].enabled) n += RunCodes(g->items[i].lines, st, mem);
    return n;
}

void CheatEngine::ClearEnabled()
{
    if (const CheatGame* g = Cur())
        for (auto& it : const_cast<CheatGame*>(g)->items) it.enabled = false;
}

std::string CheatGameToText(const CheatGame& g)
{
    std::string s = "游戏 " + std::string(g.code) + "  " + g.name + "  （" +
                    std::to_string(g.items.size()) + " 条）\n";
    for (size_t i = 0; i < g.items.size(); i++) {
        s += "  [" + std::to_string(i) + "] " + g.items[i].name + "  (" +
             std::to_string(g.items[i].lines.size()) + " 码行)\n";
    }
    return s;
}

// ================= ★ 第 64 轮：配置持久化 / 导出 / 编码兜底 =================
// UTF-8 合法性校验（用于名称编码兜底：非法 ⇒ UI 标注"(非UTF-8)"，不改写原字节）
bool Utf8Valid(const std::string& s)
{
    size_t i = 0;
    while (i < s.size()) {
        unsigned char c = (unsigned char)s[i];
        int n = 0;
        if (c < 0x80) n = 1;
        else if ((c & 0xE0) == 0xC0) n = 2;
        else if ((c & 0xF0) == 0xE0) n = 3;
        else if ((c & 0xF8) == 0xF0) n = 4;
        else return false;
        if (i + n > s.size()) return false;
        for (int k = 1; k < n; k++) if (((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
        i += n;
    }
    return true;
}

// 保存每游戏配置：`#game <CODE> <名称>` + 每行 `<序号>|<名称>`
// ★ 第 252 轮：冲突检测 —— 两条已启用码写同一地址，后写的会覆盖前一条，用户却以为都生效
int CheatEnabledConflicts(const CheatGame& g)
{
    std::vector<uint32_t> seen;
    int n = 0;
    for (const auto& it : g.items) {
        if (!it.enabled) continue;
        for (const auto& c : it.lines) {
            const uint32_t type = (c.addr >> 28) & 0xF;
            if (type != 1 && type != 2) continue;            // 只统计写类型
            const uint32_t a = c.addr & 0x0FFFFFFF;
            bool dup = false;
            for (uint32_t v : seen) if (v == a) { dup = true; break; }
            if (dup) n++;
            seen.push_back(a);
        }
    }
    return n;
}

int CheatFavorites(const CheatGame& g)
{
    int n = 0; for (auto& it : g.items) if (it.favorite) n++;
    return n;
}

// 预置"常用"关键词（本作玩家真正会用的那十来项；按名称子串匹配，命中即标记）
static const char* kFavPreset[] = {
    "金钱", "体力", "疲劳", "计步器", "时间", "全村", "全体村民", "全体精灵", "别墅", "道具"
};
int CheatAutoFavorites(CheatGame& g)
{
    if (CheatFavorites(g) > 0) return 0;          // 用户已有收藏 ⇒ 不覆盖
    int n = 0;
    for (auto& it : g.items)
        for (const char* k : kFavPreset)
            if (it.name.find(k) != std::string::npos) { it.favorite = true; n++; break; }
    return n;
}

void CheatTouchRecent(CheatGame& g, int idx)
{
    if (idx < 0 || idx >= (int)g.items.size()) return;
    for (size_t k = 0; k < g.recent.size(); k++) if (g.recent[k] == idx) { g.recent.erase(g.recent.begin() + k); break; }
    g.recent.insert(g.recent.begin(), idx);
    if (g.recent.size() > 8) g.recent.resize(8);
}

bool CheatConfigSave(const CheatGame& g, const char* path)
{
    FILE* f = FileOpenUTF8(path, "wb");
    if (!f) return false;
    fprintf(f, "#game %s %s\n", g.code, g.name.c_str());
    // ★ 第 68 轮：新增 `#fav` / `#recent`（旧版读取器会跳过 `#` 行 ⇒ 向后兼容）
    for (size_t i = 0; i < g.items.size(); i++)
        if (g.items[i].favorite) fprintf(f, "#fav %d\n", (int)i);
    if (!g.recent.empty()) {
        fprintf(f, "#recent");
        for (int r : g.recent) fprintf(f, " %d", r);
        fputc('\n', f);
    }
    for (size_t i = 0; i < g.items.size(); i++)
        if (g.items[i].enabled) fprintf(f, "%d|%s\n", (int)i, g.items[i].name.c_str());
    fclose(f);
    return true;
}

// 载入每游戏配置：按序号启用（名称仅作可读性）
bool CheatConfigLoad(CheatGame& g, const char* path)
{
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '#') {
            // ★ 第 68 轮：`#fav <idx>` / `#recent <idx...>`
            if (!strncmp(line, "#fav ", 5)) {
                int idx = atoi(line + 5);
                if (idx >= 0 && idx < (int)g.items.size()) g.items[idx].favorite = true;
            } else if (!strncmp(line, "#recent", 7)) {
                g.recent.clear();
                const char* q = line + 7;
                while (*q) { int idx = atoi(q); if (idx >= 0 && idx < (int)g.items.size()) g.recent.push_back(idx);
                             while (*q && *q != ' ' && *q != '\t') q++; while (*q == ' ' || *q == '\t') q++; }
            }
            continue;
        }
        int idx = atoi(line);
        if (idx >= 0 && idx < (int)g.items.size()) g.items[idx].enabled = true;
    }
    fclose(f);
    return true;      // 成功读取即算成功（启用条数由调用方统计）
}

// 导出可对拍文本：每行 `idx|名称|addr:val|...`（addr 为**去掉类型后的 28 位地址**）
// ★ 第 255 轮：文本导入（AR DS 8+8 位十六进制；`!名称` 开新条目，# 注释）
static bool CheatParseImportBody(const std::string& all, CheatGame& g, int mode,
                                  int* addedItems, int* addedLines)
{
    if (addedItems) *addedItems = 0;
    if (addedLines) *addedLines = 0;

    auto hexv = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    int items = 0, lines = 0;
    int cur = -1;
    std::string pendingName;              // ★ 第 276 轮：mode 1 下"名称行"暂存
    size_t pos = 0;
    while (pos <= all.size()) {
        size_t e = all.find('\n', pos);
        std::string line = all.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos);
        pos = (e == std::string::npos) ? all.size() + 1 : e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t b = 0;
        while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) b++;
        line = line.substr(b);
        if (line.empty() || line[0] == '#') continue;
        // ★ 第 276 轮：AR 风格的 `====`（3 个以上等号独占一行）⇒ 条目结束
        bool onlyEq = line.size() >= 3;
        for (char ch : line) if (ch != '=') { onlyEq = false; break; }
        if (onlyEq) { cur = -1; pendingName.clear(); continue; }
        if (line[0] == '!' || line[0] == ':') {
            CheatItem it;
            it.name = line.substr(1);
            while (!it.name.empty() && (it.name.front() == ' ' || it.name.front() == '\t')) it.name.erase(it.name.begin());
            g.items.push_back(it);
            cur = (int)g.items.size() - 1;
            items++;
            continue;
        }
        // 码行：收集 16 个十六进制字符（两段各 8 位）
        std::vector<int> digits;
        for (char c : line) {
            const int v = hexv(c);
            if (v >= 0) digits.push_back(v);
            else if (!(c == ' ' || c == '\t' || c == '-' || c == ':')) { digits.clear(); break; }
        }
        if (digits.size() != 16) {
            // ★ 第 276 轮：mode 1 下，非码行且非注释 ⇒ 视为下一条目的名称
            if (mode == 1) pendingName = line;
            continue;
        }
        uint32_t a = 0, v2 = 0;
        for (int k = 0; k < 8; k++) a = (a << 4) | (uint32_t)digits[k];
        for (int k = 8; k < 16; k++) v2 = (v2 << 4) | (uint32_t)digits[k];
        if (cur < 0) {                       // 没有 !名称 时归入"导入"/pendingName 条目
            CheatItem it;
            it.name = (mode == 1 && !pendingName.empty()) ? pendingName : std::string("导入");
            g.items.push_back(it);
            cur = (int)g.items.size() - 1;
            items++;
            pendingName.clear();
        }
        g.items[cur].lines.push_back(CheatCode{ a, v2 });
        lines++;
    }
    if (addedItems) *addedItems = items;
    if (addedLines) *addedLines = lines;
    return lines > 0;
}

bool CheatExportText(const CheatGame& g, const char* path)
{
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    for (size_t i = 0; i < g.items.size(); i++) {
        fprintf(f, "%d|%s|", (int)i, g.items[i].name.c_str());
        for (size_t k = 0; k < g.items[i].lines.size(); k++) {
            const CheatCode& c = g.items[i].lines[k];
            fprintf(f, "%X:%X", (unsigned)(c.addr & 0x0FFFFFFFu), (unsigned)c.val);
            if (k + 1 < g.items[i].lines.size()) fputc(',', f);
        }
        fputc('\n', f);
    }
    fclose(f);
    return true;
}

// ---- 第 276 轮：导入体系 ----

std::string CheatDetectImportFormat(const std::string& text)
{
    if (text.rfind("R4 CheatCode", 0) == 0) return "usrcheat";
    bool bang = false, sep = false, hasChtKey = false;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t e = text.find('\n', pos);
        std::string line = text.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos);
        pos = (e == std::string::npos) ? text.size() + 1 : e + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t b = 0;
        while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) b++;
        line = line.substr(b);
        if (line.empty()) continue;
        if (line.rfind("cheat", 0) == 0 && line.find("_code") != std::string::npos && line.find('=') != std::string::npos) {
            hasChtKey = true;
        }
        if (line[0] == '!' || line[0] == ':') bang = true;
        bool onlyEq = line.size() >= 3;
        for (char ch : line) if (ch != '=') { onlyEq = false; break; }
        if (onlyEq) sep = true;
    }
    if (hasChtKey) return "cht";
    if (bang) return "bang";
    if (sep)  return "ar";
    return "plain";
}

static bool ParseHexTokenLocal(const std::string& s, uint32_t& out)
{
    if (s.empty() || s.size() > 8u) return false;
    uint32_t v = 0u;
    for (char ch : s) {
        int d = -1;
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        else return false;
        v = (v << 4) | (uint32_t)d;
    }
    out = v;
    return true;
}

static std::string StripQuotesAndSpace(const std::string& raw)
{
    size_t b = 0, e = raw.size();
    while (b < e && (raw[b] == ' ' || raw[b] == '\t' || raw[b] == '\r')) b++;
    while (e > b && (raw[e - 1] == ' ' || raw[e - 1] == '\t' || raw[e - 1] == '\r')) e--;
    if (e - b >= 2 && ((raw[b] == '"' && raw[e - 1] == '"') || (raw[b] == '\'' && raw[e - 1] == '\''))) {
        b++; e--;
    }
    return raw.substr(b, e - b);
}

bool ParseRetroArchCht(const std::string& text, CheatGame& outGame, int* addedItems, int* addedLines)
{
    if (addedItems) *addedItems = 0;
    if (addedLines) *addedLines = 0;

    struct RawCht {
        std::string desc;
        std::string code;
        bool enable = false;
        bool present = false;
    };
    std::vector<RawCht> entries;
    constexpr int kMaxChtEntries = 4096;

    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = (nl == std::string::npos) ? text.size() + 1 : nl + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        size_t b = 0;
        while (b < line.size() && (line[b] == ' ' || line[b] == '\t')) b++;
        if (b >= line.size() || line[b] == '#' || line[b] == ';') continue;
        line = line.substr(b);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = StripQuotesAndSpace(line.substr(0, eq));
        std::string val = StripQuotesAndSpace(line.substr(eq + 1));
        if (key.rfind("cheat", 0) != 0) continue;
        size_t us = key.find('_', 5);
        if (us == std::string::npos || us == 5) continue;
        int idx = 0;
        bool okIdx = true;
        for (size_t i = 5; i < us; ++i) {
            if (key[i] < '0' || key[i] > '9') { okIdx = false; break; }
            idx = idx * 10 + (key[i] - '0');
            if (idx >= kMaxChtEntries) { okIdx = false; break; }
        }
        if (!okIdx || idx < 0 || idx >= kMaxChtEntries) continue;
        if ((int)entries.size() <= idx) entries.resize((size_t)idx + 1u);
        const std::string suffix = key.substr(us + 1);
        entries[(size_t)idx].present = true;
        if (suffix == "desc") entries[(size_t)idx].desc = val;
        else if (suffix == "code") entries[(size_t)idx].code = val;
        else if (suffix == "enable") entries[(size_t)idx].enable = (val == "true" || val == "TRUE" || val == "1");
    }

    int items = 0, lines = 0;
    for (size_t i = 0u; i < entries.size(); ++i) {
        const RawCht& r = entries[i];
        if (!r.present || r.code.empty()) continue;

        std::vector<std::string> toks;
        std::string cur;
        for (char ch : r.code) {
            if (ch == '+' || ch == ' ' || ch == '\t' || ch == ';' || ch == ',' || ch == '\n' || ch == '\r') {
                if (!cur.empty()) { toks.push_back(cur); cur.clear(); }
            } else {
                cur.push_back(ch);
            }
        }
        if (!cur.empty()) toks.push_back(cur);

        std::vector<CheatCode> parsed;
        for (size_t ti = 0u; ti < toks.size(); ) {
            const std::string& tk = toks[ti];
            const size_t colon = tk.find(':');
            if (colon != std::string::npos) {
                uint32_t a = 0, v = 0;
                const std::string as = tk.substr(0, colon);
                const std::string vs = tk.substr(colon + 1);
                if (ParseHexTokenLocal(as, a) && ParseHexTokenLocal(vs, v)) {
                    const uint32_t ty = (vs.size() <= 2u) ? 0x2u : (vs.size() <= 4u ? 0x1u : 0x0u);
                    parsed.push_back(CheatCode{ (ty << 28) | (a & 0x0FFFFFFFu), v });
                }
                ti++;
                continue;
            }
            if (ti + 1u < toks.size()) {
                uint32_t a = 0, v = 0;
                const std::string& tk2 = toks[ti + 1u];
                if (ParseHexTokenLocal(tk, a) && ParseHexTokenLocal(tk2, v)) {
                    // GBA CodeBreaker 16 位 (82/83) 与 8 位 (32/33) 短值写法自动归一到 AR 写码
                    const uint32_t hi8 = a >> 24;
                    if (tk.size() == 8u && tk2.size() <= 4u && (hi8 == 0x82u || hi8 == 0x83u)) {
                        parsed.push_back(CheatCode{ 0x10000000u | (a & 0x0FFFFFFFu), v & 0xFFFFu });
                    } else if (tk.size() == 8u && tk2.size() <= 4u && (hi8 == 0x32u || hi8 == 0x33u)) {
                        parsed.push_back(CheatCode{ 0x20000000u | (a & 0x0FFFFFFFu), v & 0xFFu });
                    } else {
                        parsed.push_back(CheatCode{ a, v });
                    }
                    ti += 2u;
                    continue;
                }
            }
            ti++;
        }

        if (parsed.empty()) continue;
        CheatItem it;
        if (!r.desc.empty()) it.name = r.desc;
        else {
            char nb[32];
            std::snprintf(nb, sizeof(nb), "Cheat #%u", (unsigned)(i + 1u));
            it.name = nb;
        }
        it.enabled = r.enable;
        it.lines = std::move(parsed);
        lines += (int)it.lines.size();
        outGame.items.push_back(std::move(it));
        items++;
    }

    if (addedItems) *addedItems = items;
    if (addedLines) *addedLines = lines;
    return items > 0 && lines > 0;
}

bool CheatParseImportTextEx(const std::string& text, CheatGame& g, int mode, int* addedItems, int* addedLines)
{
    return CheatParseImportBody(text, g, mode, addedItems, addedLines);
}

bool CheatParseImportText(const std::string& text, CheatGame& g, int* addedItems, int* addedLines)
{
    return CheatParseImportBody(text, g, 0, addedItems, addedLines);
}

bool CheatImportText(const char* path, CheatGame& g, int* addedItems, int* addedLines)
{
    if (addedItems) *addedItems = 0;
    if (addedLines) *addedLines = 0;
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    std::string all;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
    fclose(f);
    const std::string fmt = CheatDetectImportFormat(all);
    const int mode = (fmt == "ar" || fmt == "plain") ? 1 : 0;
    const bool ok = CheatParseImportBody(all, g, mode, addedItems, addedLines);
    return ok || (addedItems && *addedItems > 0);
}

std::string CheatItemSignature(const CheatItem& it)
{
    std::string s = it.name;
    s.push_back('|');
    char buf[32];
    for (const CheatCode& c : it.lines) {
        snprintf(buf, sizeof(buf), "%08X:%08X;", (unsigned)c.addr, (unsigned)c.val);
        s += buf;
    }
    return s;
}

bool CheatMergeImport(CheatGame& dst, const CheatGame& src, bool dedupe, int* added, int* dup)
{
    if (added) *added = 0;
    if (dup) *dup = 0;
    std::vector<std::string> have;
    if (dedupe) for (const CheatItem& it : dst.items) have.push_back(CheatItemSignature(it));
    int a = 0, d = 0;
    for (const CheatItem& it : src.items) {
        const std::string sig = CheatItemSignature(it);
        bool exists = false;
        for (const std::string& h2 : have) if (h2 == sig) { exists = true; break; }
        if (exists) { d++; continue; }
        dst.items.push_back(it);
        have.push_back(sig);
        a++;
    }
    if (added) *added = a;
    if (dup) *dup = d;
    return a > 0;
}

std::string CheatConflictText(const CheatGame& g)
{
    struct Hit { uint32_t addr; int n; };
    std::vector<Hit> hits;
    for (const CheatItem& it : g.items) {
        if (!it.enabled) continue;
        for (const CheatCode& c : it.lines) {
            const uint32_t type = c.addr >> 24;
            if (type != 0x01 && type != 0x02) continue;   // 只统计 16/8 位写
            const uint32_t a = c.addr & 0x0FFFFFFFu;
            bool found = false;
            for (Hit& h2 : hits) if (h2.addr == a) { h2.n++; found = true; break; }
            if (!found) hits.push_back(Hit{ a, 1 });
        }
    }
    std::string out;
    char buf[96];
    int total = 0;
    for (const Hit& h2 : hits) {
        if (h2.n < 2) continue;
        total++;
        if (total == 1) out = "冲突：";
        else out += "；";
        snprintf(buf, sizeof(buf), "%08X 被 %d 条写入", (unsigned)h2.addr, h2.n);
        out += buf;
    }
    return out;
}

bool CheatRenameItem(CheatGame& g, int idx, const std::string& name)
{
    if (idx < 0 || idx >= (int)g.items.size()) return false;
    if (name.empty()) return false;
    if (!Utf8Valid(name)) return false;
    g.items[idx].name = name;
    return true;
}

bool CheatReplaceCodes(CheatGame& g, int idx, const std::string& text, int* lines)
{
    if (lines) *lines = 0;
    if (idx < 0 || idx >= (int)g.items.size()) return false;
    CheatGame tmp;
    int it = 0, ln = 0;
    CheatParseImportBody(text, tmp, 1, &it, &ln);
    if (ln <= 0) return false;
    std::vector<CheatCode> codes;
    for (const CheatItem& item : tmp.items) for (const CheatCode& c : item.lines) codes.push_back(c);
    if (codes.empty()) return false;
    g.items[idx].lines = codes;
    if (lines) *lines = (int)codes.size();
    return true;
}

bool CheatRemoveItem(CheatGame& g, int idx)
{
    if (idx < 0 || idx >= (int)g.items.size()) return false;
    g.items.erase(g.items.begin() + idx);
    for (size_t i = 0; i < g.recent.size();) {
        if (g.recent[i] == idx) g.recent.erase(g.recent.begin() + i);
        else { if (g.recent[i] > idx) g.recent[i]--; i++; }
    }
    return true;
}

int CheatNewItem(CheatGame& g, const std::string& name)
{
    CheatItem it;
    it.name = name.empty() ? std::string("新建") : name;
    g.items.push_back(it);
    return (int)g.items.size() - 1;
}

std::string CheatEnabledText(const CheatGame& g)
{
    std::string out;
    char buf[32];
    for (const CheatItem& it : g.items) {
        if (!it.enabled || it.lines.empty()) continue;
        out += "!";
        out += it.name;
        out += "\n";
        for (const CheatCode& c : it.lines) {
            snprintf(buf, sizeof(buf), "%08X %08X\n", (unsigned)c.addr, (unsigned)c.val);
            out += buf;
        }
    }
    return out;
}

// ---- 第 277 轮：导入面板的探测/导入 ----

bool CheatProbeImportFile(const char* path, CheatImportCandidate* out, const CheatGame* existing)
{
    if (!out) return false;
    *out = CheatImportCandidate();
    if (!path) return false;
    out->path = path;
    const std::string p(path);
    size_t sl = p.find_last_of("/\\");
    out->fileName = (sl == std::string::npos) ? p : p.substr(sl + 1);

    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    std::string all;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.append(buf, n);
    fclose(f);
    if (all.empty()) return false;

    out->format = CheatDetectImportFormat(all);
    CheatGame tmp;
    int it = 0, ln = 0;
    const int mode = (out->format == "ar" || out->format == "plain") ? 1 : 0;
    CheatParseImportBody(all, tmp, mode, &it, &ln);
    out->items = it;
    out->lines = ln;
    out->ok = (ln > 0);
    if (!out->ok) return false;

    if (!existing) {
        out->newItems = it;
        out->dupItems = 0;
        return true;
    }
    std::vector<std::string> have;
    for (const CheatItem& e : existing->items) have.push_back(CheatItemSignature(e));
    int nw = 0, dp = 0;
    for (const CheatItem& e : tmp.items) {
        const std::string sig = CheatItemSignature(e);
        bool dup = false;
        for (const std::string& s2 : have) if (s2 == sig) { dup = true; break; }
        if (dup) dp++; else { nw++; have.push_back(sig); }
    }
    out->newItems = nw;
    out->dupItems = dp;
    return true;
}

bool CheatImportFileInto(const char* path, CheatGame& g, int* added, int* dup)
{
    if (added) *added = 0;
    if (dup) *dup = 0;
    CheatImportCandidate cand;
    if (!CheatProbeImportFile(path, &cand, nullptr)) return false;
    CheatGame tmp;
    int it = 0, ln = 0;
    if (!CheatImportText(path, tmp, &it, &ln)) return false;
    int a = 0, d = 0;
    const bool merged = CheatMergeImport(g, tmp, true, &a, &d);
    if (added) *added = a;
    if (dup) *dup = d;
    return merged;
}

// ---- 第 278 轮：导出/落盘 ----

bool CheatWriteUtf8File(const char* path, const std::string& text)
{
    if (!path) return false;
    FILE* f = FileOpenUTF8(path, "wb");
    if (!f) return false;
    const size_t wr = text.empty() ? 0 : fwrite(text.data(), 1, text.size(), f);
    fclose(f);
    return wr == text.size();
}

int CheatExportEnabledFile(const CheatGame& g, const char* path)
{
    const std::string t = CheatEnabledText(g);
    if (!CheatWriteUtf8File(path, t)) return -1;
    return (int)t.size();
}

std::string CheatConflictShort(const CheatGame& g)
{
    const std::string full = CheatConflictText(g);
    if (full.empty()) return "";
    // 只保留第一个地址，避免底栏被长串挤爆
    size_t sep = full.find("；");
    std::string one = (sep == std::string::npos) ? full : full.substr(0, sep);
    char buf[160];
    snprintf(buf, sizeof(buf), "! %s（按 X 导出前建议先关掉一条）", one.c_str());
    return buf;
}
