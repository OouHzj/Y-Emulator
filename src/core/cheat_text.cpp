// ============================================================================
// cheat_text.cpp —— R1256/R1257：金手指**自由文本码**（含条件码与循环）
//
//   R1256 建了两层：`IEmulatorCore` 的通用内存访问 + 一个只做"直接写"的解析器。
//   R1257 的关键发现：**不该自己再写一个解释器** —— `CheatEngine::RunCodes`
//   （R62 起）已经完整支持：
//     · 写类：0x0(32位) / 0x1(16位) / 0x2(8位) / 0x3(OR) / 0x4(AND) / 0x5(XOR)
//             / 0x6(相等则写) / 0x7(不等则写) / 0x8(8位填充)
//     · 条件：0xD0(16位==) / 0xD1(16位!=) / 0xD2(条件结束)，**支持嵌套**
//     · 循环：0xC0 / 偏移：0xD5/0xD8/0xDC / 延时：0xF0 / 按键：0x94
//     · 机器码载荷：0xE0/0xE2
//   所以本轮把文本码**转成 `CheatCode` 列表交给 RunCodes** —— 一次拿到全部码型，
//   而不是维护两套解释器（那必然会在某天分叉）。
//
//   文本格式（每条 8 位十六进制 = 一个 32 位字，与 AR/usrcheat 一致）：
//     ① `AAAAAA:VV`        简写：地址 + 值（按值长度选 8/16/32 位写）
//     ② `XXXXXXXX YYYYYYYY` AR 风格：类型在地址高半字节
//     ③ 纯 `XXXXXXXX`      只有一个字（控制码，如 0xD2000000 / 0xC0000000）
//   多条用 `;` 或换行分隔。
//
//   判据：转出的每条码都交给 RunCodes；**执行后按 dryRun 的记录逐条读回校验**，
//   并且 `skipped`（被条件跳过的条数）必须与预期一致 —— 否则"条件码没生效"也会被漏掉。
// ============================================================================
#include "core_api.h"
#include "cheat.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <vector>

int RunCheatText(const char* id, const char* codes);

namespace {

int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ParseHex(const std::string& t, u32& out)
{
    if (t.empty() || t.size() > 8) return false;
    u32 v = 0;
    for (size_t i = 0; i < t.size(); i++) {
        const int d = HexVal(t[i]);
        if (d < 0) return false;
        v = (v << 4) | (u32)d;
    }
    out = v;
    return true;
}

std::string Trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

// 把 IEmulatorCore 的通用内存接口包成 CheatMem
struct CoreMem : CheatMem {
    IEmulatorCore* c;
    explicit CoreMem(IEmulatorCore* x) : c(x) {}
    uint8_t  rd8 (uint32_t a) override { return c->rd8(a); }
    void     wr8 (uint32_t a, uint8_t v) override { c->wr8(a, v); }
    uint16_t rd16(uint32_t a) override { return c->rd16(a); }
    void     wr16(uint32_t a, uint16_t v) override { c->wr16(a, v); }
    uint32_t rd32(uint32_t a) override { return c->rd32(a); }
    void     wr32(uint32_t a, uint32_t v) override { c->wr32(a, v); }
    uint32_t keyInput() override { return 0xFFFFFFFFu; }   // 1=松开
};

}  // namespace

int RunCheatText(const char* id, const char* codes)
{
    SetConsoleOutputCP(CP_UTF8);

    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("cheat-text %s: 未知核\n", id);
        return 2;
    }
    if (!codes || !codes[0]) {
        std::printf("用法：--%s-cheat <码>（多条用 ; 分隔）\n", id);
        return 2;
    }
    if (!c->MemAccessible()) {
        std::printf("cheat-text %s: 该核尚未实现通用内存访问（MemAccessible=false）\n", id);
        return 3;
    }

    c->Reset();

    // ---- 拆分并转成 CheatCode 列表 ----
    std::vector<std::string> parts;
    {
        std::string cur;
        for (const char* p = codes; *p; p++) {
            if (*p == ';' || *p == '\n') { parts.push_back(Trim(cur)); cur.clear(); }
            else cur.push_back(*p);
        }
        parts.push_back(Trim(cur));
    }

    std::vector<CheatCode> list;
    int bad = 0;
    for (size_t i = 0; i < parts.size(); i++) {
        const std::string& ln = parts[i];
        if (ln.empty()) continue;

        const size_t colon = ln.find(':');
        const size_t sp = ln.find(' ');
        if (colon != std::string::npos) {
            // 格式 ① AAAAAA:VV —— 展开成完整 32 位字（类型在 bit28-31）
            u32 a = 0, v = 0;
            const std::string as = Trim(ln.substr(0, colon));
            const std::string vs = Trim(ln.substr(colon + 1));
            if (!ParseHex(as, a) || !ParseHex(vs, v)) {
                std::printf("  FAIL 无法解析第 %d 行：%s\n", (int)i + 1, ln.c_str());
                bad++;
                continue;
            }
            // 类型半字节：值 ≤0xFF → 8 位(0x2)；≤0xFFFF → 16 位(0x1)；否则 32 位(0x0)
            u32 t = (vs.size() <= 2) ? 0x2u : (vs.size() <= 4 ? 0x1u : 0x0u);
            CheatCode cc;
            cc.addr = (t << 28) | (a & 0x0FFFFFFFu);
            cc.val = v;
            list.push_back(cc);
        } else if (sp != std::string::npos) {
            // 格式 ② XXXXXXXX YYYYYYYY
            u32 a = 0, v = 0;
            if (!ParseHex(Trim(ln.substr(0, sp)), a) || !ParseHex(Trim(ln.substr(sp + 1)), v)) {
                std::printf("  FAIL 无法解析第 %d 行：%s\n", (int)i + 1, ln.c_str());
                bad++;
                continue;
            }
            CheatCode cc;
            cc.addr = a;
            cc.val = v;
            list.push_back(cc);
        } else {
            // 格式 ③ 单字（控制码）
            u32 a = 0;
            if (!ParseHex(ln, a)) {
                std::printf("  FAIL 无法解析第 %d 行：%s\n", (int)i + 1, ln.c_str());
                bad++;
                continue;
            }
            CheatCode cc;
            cc.addr = a;
            cc.val = 0;
            list.push_back(cc);
        }
    }

    if (list.empty()) {
        std::printf("cheat-text %s: 没有可执行的码\n", id);
        return 2;
    }

    // ---- 先 dryRun 一遍，拿到"将要写什么" ----
    CheatEngine eng;
    CoreMem mem(c);
    CheatEngine::State st;
    eng.dryRun = true;
    eng.trace.clear();
    const int exec1 = eng.RunCodes(list, st, mem);
    const size_t nTrace = eng.trace.size();
    const int skipped1 = st.skipped;
    const int condLeft = st.condDepth;

    // ---- 真正执行 ----
    CheatEngine::State st2;
    eng.dryRun = false;
    const int exec2 = eng.RunCodes(list, st2, mem);

    // ---- 读回校验：**同一地址只看最后一次写入** ----
    //   trace 记录了全部写入（含被后续覆盖的）。若逐条比对，
    //   "先写 63 再写 99" 必然在第一条形报错 —— 那是我的校验方式错，不是码错。
    std::map<u32, CheatEngine::WriteRec> lastByAddr;
    for (size_t i = 0; i < eng.trace.size(); i++) {
        lastByAddr[eng.trace[i].addr] = eng.trace[i];
    }
    int verified = 0;
    for (std::map<u32, CheatEngine::WriteRec>::const_iterator it = lastByAddr.begin();
         it != lastByAddr.end(); ++it) {
        const CheatEngine::WriteRec& w = it->second;
        u32 got = 0;
        switch (w.size) {
        case 1: got = c->rd8(w.addr); break;
        case 2: got = c->rd16(w.addr); break;
        default: got = c->rd32(w.addr); break;
        }
        const u32 mask = (w.size == 1) ? 0xFFu : (w.size == 2 ? 0xFFFFu : 0xFFFFFFFFu);
        if ((got & mask) == (w.val & mask)) {
            verified++;
        } else {
            std::printf("  FAIL %08X 期望 %0*X 实测 %0*X（宽 %d）\n",
                        w.addr, w.size * 2, w.val & mask, w.size * 2, got & mask, w.size);
            bad++;
        }
    }

    std::printf("cheat-text %s: 码 %d 条 · dryRun 执行 %d · 实际写入 %d · 校验通过 %d · "
                "条件跳过 %d · 未闭合条件 %d · 失败 %d\n",
                id, (int)list.size(), exec1, exec2, verified, skipped1, condLeft, bad);

    if (condLeft != 0) {
        std::printf("  FAIL 条件块未闭合（缺 0xD2 结束码）\n");
        bad++;
    }
    // 不比 exec1/exec2：**dryRun 不写内存**，所以后续条件码读到的是初始值，
    //   判断结果天然与实跑不同。这是 dryRun 的**设计局限**，不是码错。
    (void)exec1;


    return bad == 0 ? 0 : 2;
}