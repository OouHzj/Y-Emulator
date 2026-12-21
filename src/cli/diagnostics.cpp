// ============================================================================
// src/cli/diagnostics.cpp —— R1799: 从 src/main.cpp 拆出的自检/基准/ROM预检/包校验/核状态/工具
// ============================================================================
#include "cli/cli_decls.h"
#include "version.h"
#include "exams/exams_decls.h"
#include "core/nds.h"
#include "core/core_api.h"
#include "core/core_registry.h"
#include "core/json.h"
#include "core/zipfile.h"
#include "core/dos.h"
#include "core/sfc.h"
#include "core/ss.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

struct CoreClaimEntry { const char* id; const char* claim; };
static const CoreClaimEntry kCoreClaims[] = {
    { "nds", "是（实测）" },
    { "gba", "是（样例）" },
    { "gb",  "是（样例）" },
    { "nes", "未验证" },
    { "md",  "未验证" },
    { "pce", "未验证" },
    { "wsc", "未验证" },
    { "sfc", "是（样例）" },     // R351：与 --sfc-status 的"可玩级"对齐（此前这里写"未验证"，两处矛盾）
    { "n64", "否（演示）" },
    { "dos", "否（演示）" },
    { "ss",  "否（演示）" },     // ★ R594：土星——寄存器级考卷可跑，商业光盘不承诺
    { "cps1", "否（演示）" },    // ★ R594：CPS1——考卷可跑，商业 ROM 不承诺
    { "sms",  "否（演示）" },     // ★ R604：SMS/GG——骨架+背景/精灵，商业卡带不承诺
    { "psx",  "否（演示）" },     // R1158：PS1——188 条考卷与 demo，商业光盘不承诺
    { "msx",  "否（演示）" },   // R1345：四口径齐全（156 考卷 / 7 部件 / 3 个真实 ROM 闸门）；"脚手架"是四口径不达标的专用词，此处口径失真
    { "zx",   "否（演示）" },   // R1345：四口径齐全（163 考卷 / 11 部件 / 34 道闸门 / 6 个样例 ROM）
    // R1292 起，R1293-R1298 补了 FM 4 通道 + 真实 EG + 中断 + BIOS 映射；
    //   **仍是"脚手架"**：没跑过任何商业卡带。
    { "neogeo", "否（脚手架）" },
    // R1313：CPS2——九层齐备（加密检测/68K/三层/精灵/QSound/中断/存档/内存访问/接入），
    //   54 条考卷；**仍是"未验证"**：CPS-B 行滚动表指针位宽简化，且**没跑过任何商业 ROM**。
    //   显式登记而不是靠回退默认 —— 让读者能区分"评估过"与"忘了登记"。
    { "cps2", "未验证" },
};
const char* ClaimFor(const char* id)
{
    for (const CoreClaimEntry& e : kCoreClaims)
        if (id && strcmp(e.id, id) == 0) return e.claim;
    return "未验证";
}
int RunCoreTiers()
{
    for (const CoreClaimEntry& e : kCoreClaims) std::printf("%s\t%s\n", e.id, e.claim);
    return 0;
}
struct CoreStatusSpec {
    const char* id = "";
    const char* screenNote = "";                  // 画面说明（如 "CGA 文本 80×25，5×7 字库"）
    std::vector<const char*> implemented;         // 已实现（逐条对应代码）
    std::vector<const char*> missing;             // 未实现（明确不承诺）
    const char* gates = "";                       // 证据闸门
    const char* scope = "";                       // 口径
};
static int PrintCoreStatus(const CoreStatusSpec& spec)
{
    SetConsoleOutputCP(CP_UTF8);
    IEmulatorCore* c = CoreById(spec.id);
    if (!c) { printf("找不到 %s 核\n", spec.id); return 3; }
    printf("=== %s 内核自检 ===\n", spec.id);
    printf("核名        : %s\n", c->CoreName());
    printf("画面        : %dx%d · %d 屏 · 采样率 %d", c->ScreenWidth(), c->ScreenHeight(),
           c->ScreenCount(), c->SampleRate());
    if (spec.screenNote && *spec.screenNote) printf("（%s）", spec.screenNote);
    printf("\n");
    printf("能力（已实现，逐条对应代码）:\n");
    for (const char* line : spec.implemented) printf("  · %s\n", line);
    printf("未实现（明确不承诺）:\n");
    for (const char* line : spec.missing) printf("  · %s\n", line);
    printf("商业卡带    : %s（与 --list-cores 同一来源）\n", ClaimFor(spec.id));
    printf("证据闸门    : %s\n", spec.gates);
    printf("口径        : %s\n", spec.scope);
    if (spec.scope) {
        const std::string sc(spec.scope);
        if (sc.find("演示级") == std::string::npos && sc.find("可玩级") == std::string::npos)
            printf("（注：口径里必须标明是演示级还是可玩级）\n");
    }
    LOGI("%s 自检: %dx%d 屏%d 采样率%d", spec.id, c->ScreenWidth(), c->ScreenHeight(),
         c->ScreenCount(), c->SampleRate());
    return 0;
}
// ============================================================================
// ★ 第 352 轮：ROM 预检（--check-rom <文件>）
//   用户最常问的三个问题一次答完：① 认成哪个核？② 载得进去吗？③ 首帧有没有画面？
//   实现上**复用真实装载路径**（CreateCoreForPath + LoadROM + RunFrame），不是另写一套判断。
// ============================================================================
// ★ 第 354 轮：入口 —— 目录则批量，文件则单检
static int CheckOneRom(const std::string& path, bool verbose, bool jsonOut,
                       bool* hdrOkOut = nullptr);   // ★ 第 388 轮   // 前置声明（定义在下面）
int RunCheckRom(const std::string& path, bool json)
{
    SetConsoleOutputCP(CP_UTF8);
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_directory(fs::path(path), ec)) {
        if (json) SetConsoleOutputCP(CP_UTF8);
        return CheckOneRom(path, !json, json);
    }
    std::vector<std::string> files;
    WIN32_FIND_DATAW fd;
    std::wstring wdir;
    {
        const int n = MultiByteToWideChar(CP_UTF8, 0, (path + "/*").c_str(), -1, nullptr, 0);
        wdir.assign(n > 0 ? n - 1 : 0, L'\0');
        if (n > 0) MultiByteToWideChar(CP_UTF8, 0, (path + "/*").c_str(), -1, &wdir[0], n);
    }
    HANDLE h = FindFirstFileW(wdir.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char name[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, 511, nullptr, nullptr);
            const std::string full = path + "/" + name;
            if (!GameLibrary::CoreIdForPath(full)[0]) continue;   // 不是卡带就跳过
            files.push_back(full);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (files.empty()) {
        printf("目录里没有认得出的卡带：%s\n", path.c_str());
        return 2;
    }
    std::sort(files.begin(), files.end());
    if (json) {
        // ★ 第 355 轮：批量 JSON —— 逐个跑但**只输出数组**（每个元素一行，便于流式解析）
        printf("{\"dir\": \"%s\", \"results\": [\n", JsonEscape(path).c_str());
        int okN0 = 0, blackN0 = 0, badN0 = 0, hdrBadN0 = 0;
        for (size_t i = 0; i < files.size(); i++) {
            bool hdrOkI = true;
            const int rc = CheckOneRom(files[i], false, true, &hdrOkI);
            if (!hdrOkI) hdrBadN0++;                       // ★ 第 388 轮：头部不符计数
            if (rc == 0) okN0++; else if (rc == 1) blackN0++; else badN0++;
            if (i + 1 < files.size()) printf(",");
        }
        printf("], \"ok\": %d, \"black\": %d, \"failed\": %d, \"headerBad\": %d}\n",
               okN0, blackN0, badN0, hdrBadN0);
        LOGI("预检(批量json): %d 个 —— OK %d 黑屏 %d 失败 %d", (int)files.size(), okN0, blackN0, badN0);
        return badN0 == 0 ? 0 : 2;
    }
    printf("批量预检：%s（%d 个卡带）\n", path.c_str(), (int)files.size());
    printf("  %-34s %-6s %-6s %s\n", "文件", "核", "结果", "首帧");
    int okN = 0, blackN = 0, badN = 0;
    int hdrBadN = 0;
    for (const std::string& f : files) {
        char line[512];
        bool hdrOkI = true;
        const int rc = CheckOneRom(f, false, false, &hdrOkI);
        // 取核名做摘要（不重复装载）
        const char* cid = GameLibrary::CoreIdForPath(f);
        const size_t sl = f.find_last_of("/\\");
        const std::string base = (sl == std::string::npos) ? f : f.substr(sl + 1);
        const char* verdict = (rc == 0) ? "OK" : (rc == 1 ? "黑屏" : "失败");
        if (rc == 0) okN++; else if (rc == 1) blackN++; else badN++;
        if (!hdrOkI) hdrBadN++;
        snprintf(line, sizeof(line), "  %-34s %-6s %-6s %s", base.c_str(), cid, verdict,
                 rc == 0 ? "有画面" : (rc == 1 ? "几乎全黑" : "见单文件模式"));
        printf("%s\n", line);
    }
    printf("小结：能跑有画面 %d · 能跑但黑屏 %d · 失败 %d · 头部不符 %d\n",
           okN, blackN, badN, hdrBadN);
    LOGI("预检(批量): %d 个 —— OK %d 黑屏 %d 失败 %d", (int)files.size(), okN, blackN, badN);
    return badN == 0 ? 0 : 2;
}
// ★ 第 354 轮：单文件检查抽成 CheckOneRom（批量模式逐文件调用它）。
//   返回：0 = 能跑且有画面；1 = 能跑但首帧几乎全黑；2 = 打不开/认不出/载入失败
// ★ 第 355 轮：jsonOut=true 时把结果打到 stdout 的 JSON（供脚本消费）；
//   为了不让两套输出互相污染，json 模式下**整段人类可读文案都不打印**。
// ★ 第 377 轮：卡带头校验（纯函数，读前 64 KB 就够）。
//   为什么值得做：用户拿到一个"打不开/黑屏"的 ROM 时，第一个要回答的问题是
//   **文件本身是不是坏的/被改过/是带 header 的**——这跟模拟器实现没关系。
//   以前 `--check-rom` 只看"核能不能装载 + 首帧有没有画面"，坏 ROM 与"核没实现"分不开。
//   这里按各核自己的口径查头部，返回一句人话 + 是否通过：
//     · SFC：LoROM(0x7FC0)/HiROM(0xFFC0) 两处都试，判"标题可打印字符数 + 校验和补码对"；
//     · GB ：0x104 起的 48 字节 Nintendo logo + 0x14D 头校验和（x = x - b - 1）；
//     · MD ：0x100 处 "SEGA"；NES：0 处 "NES\x1A"；
//     · 其它核：只报大小（不猜）。
// ★ 第 393 轮：容器格式探测（zip/rar/7z/gz）——用户最常见的错误就是"把 .zip 改成 .nds"。
//   以前只有装载失败后才含糊说一句"没有被压缩成 zip 后改扩展名"，现在**一开始就说明白**。
static const char* DetectArchiveMagic(const std::string& path)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return nullptr;
    u8 b[8] = {0};
    const size_t n = fread(b, 1, sizeof(b), f);
    fclose(f);
    if (n >= 4 && b[0] == 'P' && b[1] == 'K' && (b[2] == 3 || b[2] == 5 || b[2] == 7)) return "ZIP";
    if (n >= 7 && b[0] == 'R' && b[1] == 'a' && b[2] == 'r' && b[3] == '!' && b[4] == 0x1A && b[5] == 0x07) return "RAR";
    if (n >= 6 && b[0] == '7' && b[1] == 'z' && b[2] == 0xBC && b[3] == 0xAF && b[4] == 0x27 && b[5] == 0x1C) return "7z";
    if (n >= 2 && b[0] == 0x1F && b[1] == 0x8B) return "GZIP";
    return nullptr;
}
static std::string CheckRomHeader(const std::string& path, const std::string& coreId, bool* okOut)
{
    if (okOut) *okOut = true;
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return "打不开";
    u8 hdr[0x200] = {0};
    const size_t got = fread(hdr, 1, sizeof(hdr), f);
    fseek(f, 0, SEEK_END);
    const long sz = ftell(f);
    fclose(f);
    if (got < 16) return "太小（<16 字节）";
    char b[220];
    if (coreId == "gb" || coreId == "gbc") {
        static const u8 logo[48] = {
            0xCE,0xED,0x66,0x66,0xCC,0x0D,0x00,0x0B,0x03,0x73,0x00,0x83,0x00,0x0C,0x00,0x0D,
            0x00,0x08,0x11,0x1F,0x88,0x89,0x00,0x0E,0xDC,0xCC,0x6E,0xE6,0xDD,0xDD,0xD9,0x99,
            0xBB,0xBB,0x67,0x63,0x6E,0x0E,0xEC,0xCC,0xDD,0xDC,0x99,0x9F,0xBB,0xB9,0x33,0x3E};
        bool logoOk = (got >= 0x150);
        for (int i = 0; i < 48 && logoOk; i++) if (hdr[0x104 + i] != logo[i]) logoOk = false;
        int chk = 0;
        for (int i = 0x134; i <= 0x14C; i++) chk = (chk - hdr[i] - 1) & 0xFF;
        const bool sumOk = (got >= 0x150) && (chk == hdr[0x14D]);
        if (okOut) *okOut = logoOk && sumOk;
        snprintf(b, sizeof(b), "%s · logo=%s · 头校验=%s(%02X/%02X) · 大小 %ld B",
                 (sz % 0x4000 == 0x200) ? "疑似带 512B copier header" : "无 copier header",
                 logoOk ? "对" : "**不符**", sumOk ? "对" : "**不符**", chk, hdr[0x14D], sz);
        return b;
    }
    if (coreId == "sfc") {
        // 两处都评：标题可打印 + 校验和与补码互补
        // ★ 注意：SFC 头在 0x7FC0 / 0xFFC0，前面的 hdr[0x200] 装不下 —— 必须按偏移再读一次。
        int best = -1, bestAt = 0, bestSum = 0;
        u8 sh[0x20];
        FILE* f2 = FileOpenUTF8(path.c_str(), "rb");
        for (int pass = 0; f2 && pass < 2; pass++) {
            const long base = pass ? 0xFFC0 : 0x7FC0;
            if (sz < base + 0x20) continue;
            if (fseek(f2, base, SEEK_SET) != 0) continue;
            if (fread(sh, 1, sizeof(sh), f2) != sizeof(sh)) continue;
            int printable = 0;
            for (int i = 0; i < 21; i++) {
                const u8 c = sh[i];
                if (c >= 0x20 && c < 0x7F) printable++;
            }
            const u16 sum = (u16)(sh[0x1E] | (sh[0x1F] << 8));
            const u16 cmp = (u16)(sh[0x1C] | (sh[0x1D] << 8));
            const int score = printable + (((sum ^ cmp) == 0xFFFF) ? 40 : 0);
            if (score > best) {
                best = score; bestAt = (int)base; bestSum = (sum ^ cmp);
                memcpy(hdr, sh, sizeof(sh));          // 留一份给标题打印
            }
        }
        if (f2) fclose(f2);
        if (best < 0) { if (okOut) *okOut = false; return "太小（<0x7FE0），不像 SFC 卡带"; }
        const bool sumOk = (bestSum == 0xFFFF);
        char title[22] = {0};
        memcpy(title, hdr, 21);
        for (int i = 0; i < 21; i++) if (title[i] < 0x20 || title[i] >= 0x7F) title[i] = '.';
        if (okOut) *okOut = sumOk;
        snprintf(b, sizeof(b), "%s · 标题「%s」 · 校验和补码=%s",
                 (bestAt == 0xFFC0) ? "HiROM" : "LoROM", title, sumOk ? "对" : "**不符**");
        return b;
    }
    if (coreId == "md") {
        const bool sega = (memcmp(hdr + 0x100, "SEGA", 4) == 0);
        if (okOut) *okOut = sega;
        snprintf(b, sizeof(b), "0x100 处 SEGA=%s · 大小 %ld B", sega ? "有" : "**没有**", sz);
        return b;
    }
    if (coreId == "nes") {
        const bool magic = (hdr[0] == 'N' && hdr[1] == 'E' && hdr[2] == 'S' && hdr[3] == 0x1A);
        if (okOut) *okOut = magic;
        snprintf(b, sizeof(b), "iNES 魔数=%s · PRG/CHR=%d/%d 块", magic ? "有" : "**没有**",
                 hdr[4], hdr[5]);
        return b;
    }
    if (coreId == "gba") {
        const u8 ck = hdr[0xB2];
        u8 sum = 0;
        for (int i = 0xA0; i <= 0xBC; i++) sum = (u8)(sum - hdr[i]);
        const bool hdrOk = (u8)(sum - 0x19) == ck;
        if (okOut) *okOut = hdrOk;
        snprintf(b, sizeof(b), "GBA 头校验=%s（算得 %02X / 文件 %02X）", hdrOk ? "对" : "**不符**",
                 (u8)(sum - 0x19), ck);
        return b;
    }
    snprintf(b, sizeof(b), "该核不做头部校验（只报大小 %ld B）", sz);
    return b;
}
// ★ 第 394 轮：尾部零字节比例 —— 用来识别"下载没下完"或"被 dd 截断"的文件。
//   判据只用**末尾 64 KB**：真卡带末尾也可能是填充 0xFF/0x00，但整块全 0 (>=90%) 基本就是截断。
//   为什么值得做：用户拿到这种 ROM，装载往往"成功"但画面全黑，很容易被当成核的问题。
static double TailZeroRatio(const std::string& path, long size)
{
    if (size <= 0) return 0.0;
    const long win = (size < 65536) ? size : 65536;
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return 0.0;
    if (fseek(f, size - win, SEEK_SET) != 0) { fclose(f); return 0.0; }
    std::vector<u8> buf((size_t)win);
    const size_t n = fread(buf.data(), 1, buf.size(), f);
    fclose(f);
    if (n == 0) return 0.0;
    size_t z = 0;
    for (size_t i = 0; i < n; i++) if (buf[i] == 0) z++;
    return (double)z / (double)n;
}
// ★ 第 394 轮（修正）：**只看尾部会误报** —— 真卡带末尾常有成片的 0/0xFF 填充
//   （第一版把本项目的《牧场物语》ROM 直接判成"截断"，闸门当场红）。
//   改成在 25% / 50% / 末尾各取一块，**三块都 >=90% 零**才算"整文件是空洞"。
static double WholeFileZeroRatio(const std::string& path, long size)
{
    if (size <= 0) return 0.0;
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return 0.0;
    const long win = (size < 65536) ? size : 65536;
    const long offs[3] = { size / 4, size / 2, size - win };
    size_t z = 0, tot = 0;
    std::vector<u8> buf((size_t)win);
    for (int i = 0; i < 3; i++) {
        if (fseek(f, offs[i], SEEK_SET) != 0) continue;
        const size_t n = fread(buf.data(), 1, buf.size(), f);
        for (size_t k = 0; k < n; k++) { tot++; if (buf[k] == 0) z++; }
    }
    fclose(f);
    return tot ? (double)z / (double)tot : 0.0;
}
static int CheckOneRom(const std::string& path, bool verbose, bool jsonOut,
                       bool* hdrOkOut)
{
    if (verbose) { SetConsoleOutputCP(CP_UTF8); printf("=== ROM 预检 ===\n"); }
    if (verbose) printf("文件        : %s\n", path.c_str());
    long fileSize = 0;
    {
        FILE* f = FileOpenUTF8(path.c_str(), "rb");
        if (!f) {
            if (verbose) printf("结果        : 打不开（路径/权限问题）\n");
            LOGW("预检: 打不开 %s", path.c_str());
            return 2;
        }
        fseek(f, 0, SEEK_END);
        fileSize = ftell(f);
        fclose(f);
        if (verbose) printf("大小        : %ld 字节（%.1f KB）\n", fileSize, fileSize / 1024.0);
    }
    const std::string coreId = GameLibrary::CoreIdForPath(path);
    if (verbose) printf("扩展名→核   : %s%s\n", coreId.empty() ? "(不认识)" : coreId.c_str(),
           coreId.empty() ? "（可用 --core 指定）" : "");
    if (coreId.empty()) { LOGW("预检: 扩展名不认识 %s", path.c_str()); return 2; }
    // 商业卡带口径（与 --list-cores 同源）
    if (verbose) printf("商业卡带口径: %s\n", ClaimFor(coreId.c_str()));
    // ★ 第 393 轮：先看是不是压缩包（最常见的人为错误）
    if (const char* arc = DetectArchiveMagic(path)) {
        if (verbose) {
            printf("容器        : **这是 %s 压缩包**，不是卡带\n", arc);
            printf("结果        : 先解压，再把里面的 ROM 放进 rom/（改扩展名没有用）\n");
        }
        if (hdrOkOut) *hdrOkOut = false;
        LOGW("预检: 压缩包 %s（%s）", arc, path.c_str());
        if (jsonOut) {
            char js[400];
            snprintf(js, sizeof(js),
                     "{\"file\": \"%s\", \"core\": \"%s\", \"claim\": \"\", "
                     "\"w\": 0, \"h\": 0, \"screens\": 0, \"nonBlackPct\": 0, \"colors\": 0, "
                     "\"hash\": \"00000000\", \"verdict\": 2, \"header\": \"容器=%s\", "
                     "\"headerOk\": false}", JsonEscape(path).c_str(), coreId.c_str(), arc);
            printf("%s\n", js);
        }
        return 2;
    }
    // ★ 第 394 轮：完整性（全零 / 尾部大段 0 ⇒ 疑似截断）
    const char* integrity = "ok";
    {
        double zr = 0.0, whole = 0.0;
        if (fileSize <= 0) {
            integrity = "empty";
        } else {
            zr = TailZeroRatio(path, fileSize);
            whole = WholeFileZeroRatio(path, fileSize);
            // 三处采样都近乎全零 ⇒ 整个文件是空洞（典型的"下载到一半"）
            if (fileSize >= 256 * 1024 && whole >= 0.90) integrity = "truncated";
        }
        const bool bad = (integrity[0] != 'o');
        if (verbose) {
            printf("完整性      : %s（尾部零 %.1f%% · 25/50/尾三处采样零 %.1f%%）\n",
                   (integrity[0] == 'o') ? "正常" :
                   (fileSize <= 0 ? "**空文件（0 字节）**" : "**疑似截断/未下载完整**"), zr * 100.0,
                   whole * 100.0);
            if (bad) printf("              （这类文件装载可能「成功」但画面全黑——先重新下载或换源）\n");
        }
        if (bad) {
            LOGW("预检: 完整性 %s（%s, 零占比 %.1f%%）", integrity, path.c_str(), zr * 100.0);
            if (jsonOut) {
                char js[420];
                snprintf(js, sizeof(js),
                         "{\"file\": \"%s\", \"core\": \"%s\", \"claim\": \"%s\", "
                         "\"w\": 0, \"h\": 0, \"screens\": 0, \"nonBlackPct\": 0, \"colors\": 0, "
                         "\"hash\": \"00000000\", \"verdict\": 2, \"header\": \"未检查（文件不完整）\", "
                         "\"headerOk\": false, \"integrity\": \"%s\", \"tailZeroPct\": %.1f}",
                         JsonEscape(path).c_str(), coreId.c_str(), ClaimFor(coreId.c_str()),
                         integrity, zr * 100.0);
                printf("%s\n", js);
            }
            if (verbose) printf("结果        : 先确认文件完整（重新下载/换源），再谈画面\n");
            return 2;
        }
    }
    // ★ 第 377 轮：先查卡带头（坏 ROM 与"核没实现"必须分得开）
    bool hdrOk = true;
    const std::string hdrTxt = CheckRomHeader(path, coreId, &hdrOk);
    if (hdrOkOut) *hdrOkOut = hdrOk;
    if (verbose) printf("头部        : %s\n", hdrTxt.c_str());
    if (!hdrOk && verbose)
        printf("              （头部不符不一定是坏文件：也可能是 ROM 被改过/去头方式不同，"
               "但它能解释「为什么画面不对 / 声音不对」）\n");
    IEmulatorCore* c = CoreById(coreId.c_str());
    if (!c) { if (verbose) printf("结果        : 核未注册\n"); return 2; }
    std::string err;
    if (!c->LoadROM(path, err)) {
        if (verbose) printf("载入        : 失败 —— %s\n", err.empty() ? "(无详情)" : err.c_str());
        if (verbose) printf("结果        : 不能跑（先确认文件完整、没有被压缩成 zip 后改扩展名）\n");
        LOGW("预检: 载入失败 %s（%s）", path.c_str(), err.c_str());
        return 2;
    }
    if (verbose) printf("载入        : 成功（%dx%d · %d 屏）\n", c->ScreenWidth(), c->ScreenHeight(), c->ScreenCount());
    c->Reset();
    InputState in;
    for (int k = 0; k < 60; k++) { c->SetInput(in); c->RunFrame(); }
    const u16* px = c->GetScreen(0);
    if (!px) {
        if (verbose) printf("首帧        : 没有画面缓冲\n");
        return 2;
    }
    // 转成 32 位再统计（与 HUD 的"帧统计"同一套口径）
    const int W = c->ScreenWidth(), H = c->ScreenHeight();
    std::vector<uint32_t> buf((size_t)W * H);
    for (int i = 0; i < W * H; i++) {
        const u16 p2 = px[i];
        buf[(size_t)i] = ((uint32_t)g_lut565.r5[(p2 >> 11) & 31] << 16) |
                         ((uint32_t)g_lut565.g6[(p2 >> 5) & 63] << 8) |
                         (uint32_t)g_lut565.b5[p2 & 31];
    }
    FrameStatsInfo st;
    DisplayFrameStats(buf.data(), W, H, &st);
    if (verbose) printf("首帧        : 非黑 %.1f%% · 颜色 %d 种 · 哈希 %08X\n",
           st.nonBlackPct * 1.0, st.colors, st.hash);
    const bool hasPicture = (st.nonBlackPct >= 1 && st.colors >= 2);
    if (jsonOut) {
        char js[768];
        snprintf(js, sizeof(js),
                 "{\"file\": \"%s\", \"core\": \"%s\", \"claim\": \"%s\", "
                 "\"w\": %d, \"h\": %d, \"screens\": %d, \"nonBlackPct\": %d, "
                 "\"colors\": %d, \"hash\": \"%08X\", \"verdict\": %d, "
                 "\"header\": \"%s\", \"headerOk\": %s}",
                 JsonEscape(path).c_str(), coreId.empty() ? "" : coreId.c_str(), ClaimFor(coreId.c_str()),
                 W, H, c->ScreenCount(), st.nonBlackPct, st.colors, st.hash,
                 hasPicture ? 0 : 1, JsonEscape(hdrTxt).c_str(), hdrOk ? "true" : "false");
        printf("%s\n", js);
    }
    if (verbose) printf("结果        : %s\n", hasPicture ? "能跑，且首帧有画面" :
                                             "能跑，但首帧几乎全黑（可能是 ROM 需要更长引导，或该核画面未实现）");
    LOGI("预检: %s 核=%s 非黑=%d%% 颜色=%d 哈希=%08X", path.c_str(), coreId.c_str(),
         st.nonBlackPct, st.colors, st.hash);
    return hasPicture ? 0 : 1;
}
int RunDosStatus()
{
    CoreStatusSpec sp;
    sp.id = "dos";
    sp.screenNote = "CGA 文本 80×25，5×7 字库";
    sp.implemented = {
        "8086 常用指令子集（mov/add/sub/cmp/jcc/jmp/call/ret/int/push/pop/inc/dec/xor…）",
        "装载格式：.COM（装到 PSP+0x100）与 .EXE(MZ)（解析头 + 段重定位 + CS:IP/SS:SP）",
        // ★ 第 416 轮：功能号一览（**与代码逐个对账**，由 dos-status 闸门校验）
        "INT 21h 已实现功能号（AH）：01 02 07 08 09 0A 0E 1A 25 2A 2C 2E 30 33 35 36 39 3A 3B 3C 3D 3E 3F 40 41 42 43 44 45 46 4C 4D 4E 4F 54 56"
        "（共 28 个；AH=31h 为明确拒绝）",
        "INT 10h：AH=0E 电传 / 00 设模式（03h/13h）/ 02 设光标 / **06·07 滚窗（清窗与上下滚）**；10h 设 DAC；0Ch/0Dh 像素读写",
        "INT 16h：**键盘缓冲**（16 槽，AH=00 取键 / 01 探询 / 02 Shift；空缓冲回 AX=0 不阻塞）；INT 33h：鼠标探测（如实回「没有鼠标」）",
        "文本模式渲染：640×400 RGB565（每字符 8×8 单元）",
        "PC Speaker：PIT 通道 2 方波 + 端口 0x61 门控（bit0+bit1 都要）+ 4.77MHz 折算 + 32kHz 立体声环；"
        "`--dos-spk-exam` 8 条（静音/门控/频率/分频/PopAudio）",
        // ★ 第 484 轮：文件系统从「缺口行里夹带已做」改成独立的已实现条目
        "文件系统（沙箱内）：打开 3Dh / 关闭 3Eh / 读 3Fh / 写 40h / 定位 42h / 创建 3Ch / 目录遍历 4Eh·4Fh + 设 DTA 1Ah"
        " / **删除 41h / 属性 43h / 改名 56h**（R1338）"
        "（`dos/` 只读、`dos_out/` 可写；带盘符/绝对路径/`..` 一律按「没有匹配文件」）",
    };
    sp.missing = {
        "其它图形模式（CGA 320×200 / Mode X 等）与位图/精灵绘制 API；真鼠标（INT 33h 只回「没有鼠标」）；**TSR 常驻（AH=31h 明确拒绝）**",
        "覆盖层(OVL)、DOS4GW/保护模式、EMS/XMS 扩展内存",
        "FCB 调用（0F–17h·21h·22h·27h·28h）、磁盘信息 36h 未做（41h/43h/56h 已在 R1338 补上）",
        "宿主**组合键**与文本输入（只映射了 ↑↓←→ / Enter / Esc / Space / A / B 八个；修饰键与中文输入未接）",
    };
    sp.gates = "--dos-exam（111 条）/ --dos-disk-exam（24 条：36h/2Eh/54h/33h + 8086/INT10）/ --dos-dir-exam（16 条：39h/3Ah/44h）/ --dos-dup-exam（16 条：45h/46h）/ --dos-spk-exam（8 条 PC Speaker）";
    sp.scope = "演示级——只保证自写 .COM/.EXE 能跑通并打印/出文本画面，不承诺商业 DOS 游戏";
    return PrintCoreStatus(sp);
}
// ★ R594：SS 内核自检（--ss-status）—— 与 n64/dos 同一骨架，缺口如实写
// ★ R604：SMS/GG 内核自检（--sms-status）
int RunSmsStatus()
{
    CoreStatusSpec sp;
    sp.id = "sms";
    sp.screenNote = "256×192（GG 160×144 视窗待接）";
    sp.implemented = {
        "Z80（复用 md_z80）+ 内存图：卡带 / 8KB RAM / $E000 镜像",
        "Sega mapper：$FFFD-$FFFF 三个 16KB 槽（写控制寄存器同时写 RAM 镜像）",
        "VDP 端口：$3F/$BF 控制（两字节）、$7F 数据、$BF 状态；寄存器/VRAM/CRAM 写",
        "Mode 4 背景：名称表 / 图块 4 平面 / 调色板 / 横纵滚动 / H·V 翻转 / 滚动锁",
        "精灵：64 项×4B、y=$D0 结束、y+1 行、每行 8 个上限、精灵调色板 0 号透明",
        "帧推进（59736 T-state）+ VBlank 状态位 + IE0 帧中断；手柄 $DC/$DD；GG $06 立体声",
        "PSG（SN76489）：三音方波 + 噪声（LFSR）+ 4 位衰减，35795Hz 输出环",
        "存档状态：SerializeState（RAM/VRAM/CRAM/Z80/PSG），`--sms-state-exam` 6 条（R605）",
    };
    sp.missing = {
        "精灵 8×16/16×32 尺寸、x 负坐标、精灵-背景优先级（名称表 bit12）未验证",
        "行中断按扫描线近似（无逐周期竞态）；fifth sprite 字段与碰撞未实现",
        "legacy 模式（TMS9918）未做；PSG 未做噪声精确速率/立体声混音校准",
        "GG 12 位调色板已接；GG 立体声混音未校准",
    };
    sp.gates = "--sms-exam（25 条：mapper/RAM/VDP/帧/背景/精灵/PSG/GG/手柄）/ --sms-state-exam（6 条：RAM/VRAM/CRAM/Z80）";
    sp.scope = "演示级——自造 ROM 与寄存器级考卷可跑，不承诺商业 SMS/GG 卡带";
    return PrintCoreStatus(sp);
}
// ★ R597：CPS1 内核自检（--cps1-status）
int RunCps1Status()
{
    CoreStatusSpec sp;
    sp.id = "cps1";
    sp.screenNote = "384×224，三层卷轴 + 精灵，RGB565 输出";
    sp.implemented = {
        "68K：Musashi（与 MD 核共用）+ 大端总线（ROM / GFX RAM / 主 RAM / IO）",
        "Z80 @3.579545MHz（自研核，复用 MD 侧）+ YM2151（Nuked-OPM）+ OKI MSM6295（最小 ADPCM）",
        "视频：L1 8x8 / L2 16x16 / L3 32x32 三层卷轴（含翻转/调色板段）+ 16x16 精灵块表（bw/bh/翻转）",
        "输入：IN1 低有效（P1/P2 各 7 位）+ DSW + 币控读（MAME cps1 main_map）",
        "调色板：GFX RAM 0x900000 区 → RGB565 缓存（0xC00 项）",
        "金手指引擎（码地址 = 68K 24 位总线）",
    };
    sp.missing = {
        "CPS-B 寄存器（层优先级/alpha/行卷轴）未接；背景色固定黑",
        "精灵仅 16x16 块布局；CPS1 的 32x32 精灵组合/遮挡优先级未验证",
        "DSW 单值镜像（无 DSW1/2/3 位域）；无投币/计数逻辑",
        "存档不含 OPM 内部状态（EG/通道寄存器在 OpmWrap 里未序列化）；QSound/CPS2 无关",
        "逐周期总线时序与 DMA 未做（按帧/VBlank 对齐）",
    };
    sp.gates = "--cps1-exam（12 条）+ --cps1-z80-exam（4 条）+ --cps1-oki-exam（3 条）+ --cps1-oki-full-exam（20 条）+ --cps1-state-exam（5 条）+ cps1-sample（--rom 跑帧）";
    sp.scope = "演示级——自造 GFX/程序可跑并出画，不承诺商业 CPS1 游戏";
    return PrintCoreStatus(sp);
}
int RunSsStatus()
{
    CoreStatusSpec sp;
    sp.id = "ss";
    sp.screenNote = "VDP2 NBG0/RBG0 + VDP1 精灵，320×224";
    sp.implemented = {
        "双 SH-2（主/从独立执行）+ SCU 中断/向量 + VBlank 链",
        "总线：BIOS / WRAM-L / WRAM-H / SCSP RAM / VDP1 VRAM+FB / VDP2 VRAM+CRAM（Mednafen 内存图）",
        "VDP2 NBG0 字符模式（4bpp/8bpp、名称表、调色板、翻转、滚动）",
        "VDP2 RBG0 旋转背景（RPTA 参数表 + 仿射坐标；8bpp 位图近似）",
        "VDP1 命令表（真 32 字节）：Normal/Scaled(1x) 精灵、DIR 翻转、六种颜色模式、用户/系统剪裁、局部坐标、JP 跳转/调用/返回",
        "SCSP 32 slot PCM（KeyOn/循环/16.16 音高/线性包络；5.6448MHz → 35795Hz 输出环）",
        "SCU DMA level-0 直接模式",
        "CD 镜像读取：.iso(2048) / .cue+.bin(MODE1/2352)，按 LBA 读扇区",
    };
    sp.missing = {
        "VDP1 缩放/旋转精灵（缩放系数未接，Scaled 按 1x）、变形精灵/多边形/线、Gouraud/半透明/网格、16bpp 直色位图",
        "VDP2 RBG0 仅 A 组参数 + 8bpp 位图；系数表(KTCTL/KTA)、字符模式、4bpp/16bpp 位图、优先级混合未做",
        "SCSP 无 68EC000 控制核 / DSP 效果 / MIDI / LFO / 短波；EG 为线性近似",
        "CD 块寄存器（HIRQ/CR1-4/CDB）与 FAD→LBA 未接；仅数据轨，MODE2/2352 暂按 MODE1",
        "SMPC（手柄/时钟）、SCU DSP、备份 RAM、商业光盘启动未做",
        "逐周期时序（当前按帧/VBlank 对齐）",
    };
    sp.gates = "--ss-exam（19 条）+ --ss-vdp2-exam（23 条）+ --ss-dma-exam（2 条）+ --ss-cd-exam（7 条）+ --ss-state-exam（5 条）+ ss-sample（--rom 跑帧）";
    sp.scope = "演示级——自写 SH-2 程序与寄存器级考卷可跑，不承诺商业土星光盘";
    return PrintCoreStatus(sp);
}
int RunGbaStatus()
{
    CoreStatusSpec sp;
    sp.id = "gba";
    sp.screenNote = "240×160，BG0-3 文本/仿射 + 窗口/马赛克/混合";
    sp.implemented = {
        "ARM7TDMI 解释器（ARM + Thumb 双指令集）",
        "PPU：BG0-3（文本/仿射）+ 精灵 OBJ + 窗口（WIN0/1/OUT）+ 马赛克 + 混合(BLDCNT/BLDALPHA/BLDY)",
        "DMA0-3（步进 0x0C）、定时器 TM0-3、KEYINPUT/KEYCNT、IE/IF/IME、HALT",
        "音频：4 声道（PSG 方波/波形/噪声 + FIFO 直通）",
        "存档：.sav 电池存档 + 即时存档；金手指与 NDS 共用 CheatEngine",
    };
    sp.missing = {
        "卡带类型子集（EEPROM/Flash 变体识别；部分 homebrew 存档类型不支持）",
        "模式 7 类逐像素边界与冷门混合组合（已知差异记录在 docs/GBA.md）",
        "真机级逐周期时序（当前按扫描线对齐）",
    };
    sp.gates = "gba-selftest（102 条）+ gba-render + java-* 无关";
    sp.scope = "可玩级——样例商业卡带实测；存档类型子集与逐周期时序不承诺";
    return PrintCoreStatus(sp);
}
int RunGbStatus()
{
    CoreStatusSpec sp;
    sp.id = "gb";
    sp.screenNote = "160×144（GB/GBC 共用），DMG 四色 + CGB 调色板";
    sp.implemented = {
        "SM83 指令集全量（周期/标志按 Pan Docs）",
        "内存映射 + ROM 头解析 + **MBC0/1/3/5**（MBC5 **9 位 bank**，512×16KB=8MB，R1340 修 u8 截断） + **MBC3 RTC**（秒/分/时/天，latch 与 0xFF 语义）+ DIV/TIMA 定时器 + KEY/IE/IF + HALT/STOP",
        "PPU：BG/窗口/精灵 + DMG 四色调色 + CGB 彩色（调色板/属性）",
        "APU：4 声道（方波 ×2 / 波形 / 噪声）",
        "存档：.sav 电池存档 + 即时存档",
    };
    sp.missing = {
        "MBC1 的多卡带变体与 MBC2 之外的冷门映射器（MBC3 RTC 与 MBC5 已实现，R1340）",
        "联机线（串口）与 GB Printer 等外设",
        "真机级逐周期时序（当前按扫描线对齐）",
    };
    sp.gates = "gb-selftest（40 条）+ --gb-exam（26 条，含 MBC5/RTC 12 条）+ gb-render";
    sp.scope = "可玩级——样例商业卡带实测；联机/逐周期时序不承诺（MBC3 RTC 已实测）";
    return PrintCoreStatus(sp);
}
int RunSfcStatus()
{
    CoreStatusSpec sp;
    sp.id = "sfc";
    sp.screenNote = "逐扫描线渲染，Mode 0-7 + 精灵/窗口/马赛克";
    sp.implemented = {
        "65816 CPU：外部单步语料 **1490199/1490200**（残余 1，门槛 1），含仿真/原生两种模式",
        "PPU：BG 四层 + Mode 7 旋转缩放 + 精灵(OBJ) + 窗口/马赛克 + 颜色运算(CGADSUB)",
        "DMA / HDMA（逐行生效）、逐扫描线渲染、Mode 5/6 的 512 宽 BG1/BG2 子像素配对、隔行 448 行双场交替",
        "SPC700 + DSP 音频（S-SMP 引导 ROM 握手/上传实测；8 条 snd 考卷）",
        "电池存档(.sav) / 即时存档（各 5 条考卷）",
        "VGA Mode 13h：320×200×256 线性帧缓冲（A000:0000）+ INT 10h 1010h 设 DAC 调色板",
    };
    sp.missing = {
        // ★ 第 392 轮：这条以前被错写在「已实现」里（"512 宽高分辨率与隔行（部分组合）"）——
        //   实际 RenderLine() 只写 256 列（fbSfc[y*256+x]），Mode 5/6 的高分辨率与隔行都没做。
        //   虚报比缺口更糟：用户会以为"开了没效果"是设置问题，其实是核没实现。
        "Mode 5/6 的 8bpp 合成（BG1 低 4 位 + BG2 高 4 位）；478 行 PAL 隔行（448 行已实现）",
        "SuperFX / SA-1 / DSP-1 等协处理器卡带",
        "部分冷门 Mode 7 边界与逐像素马赛克组合（已知残余见 --sfc-cputest 分类）",
        "真机级逐周期时序（当前按扫描线对齐，个别 raster trick 可能不一致）",
    };
    sp.gates = "sfc-exam 33 / sfc-video 12 / sfc-hdma 9 / sfc-irq 9 / sfc-snd 8 / sfc-sav 5 / sfc-state 5 + "
               "sfc-render + sfc-cpu-ext + sfc-cpu-clean";
    sp.scope = "可玩级——自写/测试 ROM 与 65816 语料实测；商业卡带未逐款验证，协处理器卡带不承诺";
    return PrintCoreStatus(sp);
}
int RunN64Status()
{
    CoreStatusSpec sp;
    sp.id = "n64";
    sp.screenNote = "VI 输出 + RDP 最小光栅化";
    sp.implemented = {
        "MIPS III 解释器（64 位运算 / 分支延迟槽 / CP0 基本寄存器）",
        "RDP 最小光栅化：SET_COLOR_IMAGE(0xFF) / SET_FILL_COLOR(0xF7) / FILL_RECT(0xF6)",
        "  + 本项目自定义的平坦着色三角形(0xD1)",
        "RDP TEXRECT(0xE4)：纹理矩形（真字段布局；UV 最近邻）；纹理源 0xD3 指定 addr+行宽+格式，0xD4 指定 TLUT —— 支持 **16bpp / CI4 / CI8**",
        "RDP 组合器**最小实现**：SETPRIMCOLOR(0xFA) + SETCOMBINE(0xFC) 只认「TEXEL0 × PRIMITIVE」RGB 调制 + alpha 与运算（第二周期只计数）",
        "即时存档 / 读档（RDRAM + 通用寄存器）",
    };
    sp.missing = {
        "组合器（combiner）/ 双线性滤波 / 纹理 LOD（mipmap）/ 真 tile+TMEM 状态（CI4/CI8 见「已实现」）",
        "深度测试 / Z 缓冲 / 抗锯齿 / VI 滤波",
        "真 RDP 三角形变长位域命令（0xD1 是本项目自定义）与 tile/TMEM 状态、抗锯齿、雾化",
        "RSP 音频微码（**AI DMA 已实现**，R1248；`--n64-audio-exam` 11 条）、控制器 Pak / Rumble / 存档 Pak",
        "商业卡带头校验（CIC-6102 / EEPROM 变体）",
    };
    sp.gates = "--n64-exam（41 条）/ --n64-tri-exam（10 条：三角形光栅化）/ --n64-audio-exam（11 条：AI DMA）/ --n64-render";
    sp.scope = "演示级——只保证自写 ROM 能跑通并出画面，不承诺商业卡带";
    return PrintCoreStatus(sp);
}
// ★ 第 566 轮：清单可能被改名（发布页单发一份、用户自己存成「清单-备份.txt」）。
//   doctor 以前只认死名 MANIFEST.txt，改名之后就当“没有清单”，包完整性一路 PASS ——
//   这与 --verify-package --manifest 的口径不一致。这里改成按**内容**认：
//   目录顶层 *.txt（≤ 1 MB）开头 256 字节里出现「包清单」
//   或同时出现 sha256 与「个文件」，就认定是清单。
//   多个候选时按文件名排序取第一个（确定性：同一目录跑两次结果一样）。
static std::string FindManifestInDir(const std::string& dir)
{
    const std::string kDef = dir + "/MANIFEST.txt";
    { std::error_code e0; if (std::filesystem::is_regular_file(kDef, e0)) return kDef; }
    std::vector<std::string> cands;
    std::error_code e1;
    for (const auto& ent : std::filesystem::directory_iterator(dir, e1)) {
        if (e1) break;
        std::error_code e2;
        if (!ent.is_regular_file(e2)) continue;
        std::string nm = ent.path().filename().generic_string();
        std::string low = nm;
        for (auto& c : low) c = (char)tolower((unsigned char)c);
        if (low.size() < 5 || low.compare(low.size() - 4, 4, ".txt") != 0) continue;
        std::error_code e3;
        const auto sz = std::filesystem::file_size(ent.path(), e3);
        if (e3 || sz > ((unsigned long long)1 << 20)) continue;
        cands.push_back(nm);
    }
    std::sort(cands.begin(), cands.end());
    for (const auto& nm : cands) {
        const std::string head = ReadWholeFile(dir + "/" + nm, 256);
        if (head.empty()) continue;
        if (head.find("包清单") != std::string::npos ||
            (head.find("sha256") != std::string::npos && head.find("个文件") != std::string::npos))
            return dir + "/" + nm;
    }
    return std::string();
}
// ★ 第 516 轮：--doctor --json —— 文案给眼睛，字段给脚本（CI 里不必正则抠 [PASS]/[FAIL]）。
//   重点：R512 新加的「包校验」结论也一并进 JSON（packageCheck 字段）。
int RunDoctor(bool jsonOut, bool summaryOnly)
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, warn = 0, fail = 0;
    // ★ 第 523 轮：每条结论附一句「下一步该敲什么」（fix）——
    //   人看的时候是建议，CI 看的时候是可直接执行的命令。
    struct DocItem { std::string level, what, detail, fix; };
    // ★ 第 519 轮：--doctor --json 的 perf 段要读 build/perf.json。
    //   只取 "key": 数值 这一种形态（perf.json 是自己写的，格式稳定），不为此引第三方解析器。
    auto jnum = [](const std::string& txt, const char* key, double* out) -> bool {
        if (!out) return false;
        const std::string pat = std::string("\"") + key + "\":";
        size_t p = txt.find(pat);
        if (p == std::string::npos) return false;
        p += pat.size();
        while (p < txt.size() && (txt[p] == ' ' || txt[p] == '\t')) p++;
        char* end = nullptr;
        const double v = strtod(txt.c_str() + p, &end);
        if (end == txt.c_str() + p) return false;
        *out = v;
        return true;
    };
    std::vector<DocItem> items;
    // 包校验的机读结论（R516）
    bool pkgPresent = false, pkgOk = false;
    std::string pkgProblem;
    // ★ 第 568 轮：再说清“用的是哪一份清单”—— 清单可能被改名，
    //   只回 ok=false 而不说哪份清单对不上，CI 无法判断是“没清单”还是“清单不对”。
    std::string pkgManifest;
    // ★ 第 530 轮：「提示」不是检查项 —— 它只是一句路标，
    //   不该让 items 从 14 变成 15，也不该把 WARN 计数。它只打印。
    auto hint = [&](const char* level, const char* what, const std::string& detail,
                    const char* = "") {
        if (!jsonOut && !summaryOnly) printf("[%s] %-22s %s\n", level, what, detail.c_str());
    };
    auto line = [&](const char* level, const char* what, const std::string& detail,
                    const char* fix = "") {
        items.push_back(DocItem{ level, what, detail, fix ? fix : "" });
        if (!jsonOut && !summaryOnly) printf("[%s] %-22s %s\n", level, what, detail.c_str());
        if (!strcmp(level, "PASS")) pass++;
        else if (!strcmp(level, "WARN")) warn++;
        else fail++;
    };
    if (!jsonOut && !summaryOnly) printf("=== HMDS 环境自检（%s / R%d）===\n", HMDS_VERSION, HMDS_ROUND);
    // 1) 版本与构建
    {
        char b[128];
        snprintf(b, sizeof(b), "版本 %s（R%d · %s）", HMDS_VERSION, HMDS_ROUND, HMDS_CHANNEL);
        line("PASS", "程序版本", b);
    }
    // 2) 工作目录可写（配置/截图/封面都靠它）
    {
        const char* probe = "crash/.doctor_write_probe";
        CreateDirectoryA("crash", nullptr);
        FILE* f = FileOpenUTF8(probe, "wb");
        if (f) { fputc('x', f); fclose(f); remove(probe); line("PASS", "工作目录可写", "crash/ 可写入"); }
        else line("FAIL", "工作目录可写", "crash/ 写不进去 → 换个目录再试（或检查杀软拦截）",
                  "\u628a\u7a0b\u5e8f\u6362\u5230\u53ef\u5199\u76ee\u5f55\uff08\u5982 D:/emu\uff09\u518d\u8dd1");
    }
    // 3) 配置文件解析
    {
        const char* cfg[] = { "display.json", "window.json", "library.json", "keymap.json",
                              "i18n.json", "audio.json", "pad.json", "theme.json" };
        int have = 0, bad = 0;
        std::string badList;
        for (const char* c : cfg) {
            FILE* f = FileOpenUTF8(c, "rb");
            if (!f) continue;
            have++;
            char buf[4096];
            const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
            buf[n] = 0;
            fclose(f);
            // 极简合法性：能读到 `{` 且不是空文件
            if (n < 4 || !strchr(buf, '{')) { bad++; badList += std::string(c) + " "; }
        }
        char b[192];
        snprintf(b, sizeof(b), "存在 %d/8 个%s", have, bad ? "（可疑见下）" : "（缺的用默认值）");
        line(bad ? "WARN" : "PASS", "配置文件", b);
        if (bad) line("WARN", "配置文件内容", "疑似损坏: " + badList + "→ 删掉它程序会用默认值重建",
                          "\u5220\u6389\u62a5\u9519\u7684 json \u540e\u91cd\u542f");
    }
    // 4) rom/ 与卡带
    {
        GameLibrary lib;
        lib.Load(GameLibrary::DefaultPath());
        const GameLibrary::ScanStats st = lib.ScanDirEx("rom");
        char b[192];
        if (st.dirMissing) {
            line("WARN", "rom/ 目录", "不存在 → 建一个 rom/ 并把卡带放进去（程序也会自动建）",
                      "mkdir rom");
        } else {
            snprintf(b, sizeof(b), "认得出 %d 个卡带（库内 %d 条）", st.scanned, lib.Size());
            line(st.scanned > 0 ? "PASS" : "WARN", "rom/ 目录", b);
        }
    }
    // 5) 显示与 DPI
    {
        // GetDeviceCaps 返回的是"系统 DPI"，在每显示器 DPI 场景下会偏低；优先用 GetDpiForSystem。
        int dpi = 96;
        {
            // GetDpiForSystem 在 Win10 1607+ 才有，MinGW 的头不一定声明它 ⇒ 动态解析；
            // 解析不到就退回 GetDeviceCaps（系统 DPI）。
            typedef UINT (WINAPI* GetDpiForSystemFn)(void);
            HMODULE u32 = GetModuleHandleA("user32.dll");
            GetDpiForSystemFn fn = u32 ? (GetDpiForSystemFn)GetProcAddress(u32, "GetDpiForSystem") : nullptr;
            const UINT sysDpi = fn ? fn() : 0;
            if (sysDpi > 0) dpi = (int)sysDpi;
            else {
                HDC dc = GetDC(nullptr);
                if (dc) { dpi = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(nullptr, dc); }
            }
        }
        char b[200];
        // 说明：进程未声明 per-monitor DPI aware 时，DPI 相关 API 会报 96（虚拟化）。
        // 这里如实写出来，避免用户按这个数字判断"我的 150% 没生效"。
        snprintf(b, sizeof(b), "系统 DPI %d（%d%%）%s · 建议窗口缩放 %s", dpi, dpi * 100 / 96,
                 (dpi == 96) ? "（未开启 DPI 感知时 API 恒报 96，不代表实际缩放）" : "",
                 dpi >= 144 ? "150%（默认即可）" : "100%/125%");
        line((dpi >= 96 && dpi <= 384) ? "PASS" : "WARN", "显示与 DPI", b);
    }
    // 6) 即时存档槽（当前 ROM 视角）
    {
        int used = 0;
        for (int i = 1; i <= kStateSlots; i++) if (ScanSlot(i).exists) used++;
        char b[128];
        snprintf(b, sizeof(b), "已用 %d/%d 个槽（F8 查看）", used, kStateSlots);
        line("PASS", "存档槽", b);
    }
    // 8) ★ 第 358 轮：包完整性（在包目录里跑才有意义；仓库里跑会提示"不在包内"）
    {
        const bool hasVersion = FileExistsUTF8("VERSION.txt");
        const bool hasRoms = FileExistsUTF8("roms.json");
        const bool hasReadme = FileExistsUTF8("README.txt");
        char b[220];
        if (hasVersion || hasReadme) {
            std::string verLine;
            if (hasVersion) {
                FILE* f = FileOpenUTF8("VERSION.txt", "rb");
                if (f) {
                    char line[160] = {0};
                    if (fgets(line, sizeof(line) - 1, f)) verLine = line;
                    fclose(f);
                    while (!verLine.empty() && (verLine.back() == '\n' || verLine.back() == '\r')) verLine.pop_back();
                }
            }
            snprintf(b, sizeof(b), "VERSION=%s · roms.json=%s · README=%s",
                     hasVersion ? verLine.c_str() : "缺",
                     hasRoms ? "有" : "缺", hasReadme ? "有" : "缺");
            const bool okPkg = hasVersion && hasRoms && hasReadme && !verLine.empty();
            line(okPkg ? "PASS" : "WARN", "包完整性", b);
            if (!okPkg) hint("WARN", "包完整性提示", "缺件说明这不是完整内测包（仓库目录里跑属正常）");
            // ★ 第 512 轮：有清单就顺手校一遍 —— 以前只查"文件在不在"，
            //   而内测用户跑不起来的常见原因恰恰是"包被截断/被改过"。
            // ★ 第 566 轮：清单按内容认（可能叫「清单-备份.txt」），
            //   与 --verify-package --manifest 同一套认定规则。
            const std::string manUse = FindManifestInDir(".");
            if (!manUse.empty()) {
                std::string manName = manUse;
                { const size_t sl = manName.find_last_of("/\\");
                  if (sl != std::string::npos) manName = manName.substr(sl + 1); }
                const bool manRenamed = (manName != "MANIFEST.txt");
                pkgManifest = manName;          // ★ 第 568 轮：JSON 要能回答“用的哪份”
                std::string firstProb;
                const int rcM = RunVerifyPackage(".", false, false, true, &firstProb, manUse, false);
                pkgPresent = true;
                pkgOk = (rcM == 0);
                pkgProblem = firstProb;
                if (rcM == 0) {
                    std::string det = "清单与文件一致（逐条比大小 + exe sha256）";
                    if (manRenamed) det += "· 用改名清单 " + manName;
                    line("PASS", "包校验", det, "hmds.exe --verify-package .");
                } else {
                    std::string fp = firstProb.empty() ? "见 --verify-package ." : firstProb;
                    if (fp.size() > 160) fp = fp.substr(0, 160) + "…";
                    std::string det = fp + "（跑 hmds.exe --verify-package . 看全部）";
                    if (manRenamed) det += "· 用改名清单 " + manName;
                    line("FAIL", "包校验", det, "hmds.exe --verify-package .");
                }
            }
        } else {
            line("PASS", "包完整性", "不在内测包目录内（仓库/源码目录，跳过）",
                    "hmds.exe --verify-package .");
        }
    }
    // 7) 上次是否异常退出
    {
        if (FileExistsUTF8("crash/crash.txt")) {
            line("WARN", "上次退出", "检测到崩溃报告 → hmds.exe --crash-report 查看；下次启动会自动打包",
                          "hmds.exe --crash-copy");
        } else {
            line("PASS", "上次退出", "没有崩溃报告");
        }
    }
    // 9) ★ 第 373 轮：文档与台账（只在开发目录里有意义；内测包里没有 docs/，直接标"跳过"）
    //   为什么放进 --doctor：R369 才发现台账连续几十轮的「目标」是占位串——
    //   这类"文档烂了但闸门全绿"的问题，用户报障时最需要当场看见。这里做两条最便宜的：
    //     · docs/STATE.md 不许超过 200 行、标题不许重名（否则它已经不"短"了，没人会读）；
    //     · docs/ROUNDS.md 最后一个目标不许是占位串（"下一步清单为空"就是 R360–R368 的样子）。
    {
        const bool hasState = FileExistsUTF8("docs/STATE.md");
        const bool hasRounds = FileExistsUTF8("docs/ROUNDS.md");
        if (!hasState && !hasRounds) {
            line("PASS", "文档与台账", "非开发目录（无 docs/），跳过", "python tools/check_docs.py");
        } else {
            int stateLines = 0, dupHead = 0;
            std::vector<std::string> heads;
            if (hasState) {
                FILE* f = FileOpenUTF8("docs/STATE.md", "rb");
                if (f) {
                    char buf[4096];
                    while (fgets(buf, sizeof(buf) - 1, f)) {
                        stateLines++;
                        std::string ln(buf);
                        while (!ln.empty() && (ln.back() == '\n' || ln.back() == '\r')) ln.pop_back();
                        if (ln.compare(0, 3, "## ") == 0) {
                            for (const std::string& h : heads) if (h == ln) { dupHead++; break; }
                            heads.push_back(ln);
                        }
                    }
                    fclose(f);
                }
            }
            bool roundsBad = false;
            std::string lastGoal;
            if (hasRounds) {
                FILE* f = FileOpenUTF8("docs/ROUNDS.md", "rb");
                if (f) {
                    char buf[4096];
                    const std::string kGoalPref = "- 目标：";   // UTF-8 下是 13 字节，不能写死 compare(0,9,…)
                    while (fgets(buf, sizeof(buf) - 1, f)) {
                        std::string ln(buf);
                        if (ln.compare(0, kGoalPref.size(), kGoalPref) == 0) lastGoal = ln.substr(kGoalPref.size());
                    }
                    fclose(f);
                    while (!lastGoal.empty() && (lastGoal.back() == '\n' || lastGoal.back() == '\r')) lastGoal.pop_back();
                    roundsBad = (lastGoal.find("下一步清单为空") != std::string::npos ||
                                 lastGoal.find("未写说明") != std::string::npos || lastGoal.empty());
                }
            }
            char b[260];
            snprintf(b, sizeof(b), "STATE %d 行/重复标题 %d · ROUNDS 末条目标%s",
                     stateLines, dupHead,
                     hasRounds ? (roundsBad ? "是占位串" : "正常") : "缺");
            const bool okDoc = (stateLines > 0 && stateLines <= 200 && dupHead == 0 && !roundsBad);
            line(okDoc ? "PASS" : "WARN", "文档与台账", b);
            if (!okDoc) hint("WARN", "文档与台账提示", "跑 python tools/check_docs.py 与 python tools/round.py status 对齐",
                              "python tools/check_docs.py");
        }
    }
    // 10) ★ 第 382 轮：性能基线（读 build/perf.json，看这台机器上"一帧要多少"）
    //   为什么要进 doctor：用户说"卡"时，先要分清是**呈现**慢还是**核**慢。
    //   perf.json 由 `hmds.exe --perf-bench 40` 生成（五轮采样中位数），这里只读不跑，
    //   所以 doctor 仍然是"秒出"；没有这份文件就明确说"先跑 --perf-bench"。
    {
        FILE* f = FileOpenUTF8("build/perf.json", "rb");
        if (!f) {
            line("PASS", "性能基线", "还没有 build/perf.json（先跑 hmds.exe --perf-bench 40）",
                      "hmds.exe --perf-bench 40");
        } else {
            std::string txt;
            char buf[4096];
            while (fgets(buf, sizeof(buf) - 1, f)) txt += buf;
            fclose(f);
            Json j;
            std::string jerr;
            double place = -1, blit2x = -1, stats = -1, total2x = -1;
            if (JsonParse(txt, j, jerr)) {
                auto numOf = [&](const char* k) {
                    for (const auto& kv : j.obj) if (kv.first == k && kv.second.isNum()) return kv.second.num;
                    return -1.0;
                };
                // ★ 第 447 轮：`--bench-only` 生成的半份基准要标出来
                bool partial = false;
                for (const auto& kv : j.obj)
                    if (kv.first == "partial") partial = kv.second.asBool(false);
                if (partial) {
                    hint("WARN", "性能基线", "build/perf.json 是 --bench-only 生成的**半份**基准（跑完整 --perf-bench 40 再看）",
                          "hmds.exe --perf-bench 40");
                }
                place = numOf("placeMs");
                blit2x = numOf("blit2xMs");
                stats = numOf("statsMs");
                total2x = numOf("total2xMs");
            }
            char b[240];
            if (total2x < 0) {
                snprintf(b, sizeof(b), "build/perf.json 读不出来（%s）——删掉重跑 --perf-bench 40",
                         jerr.empty() ? "缺字段" : jerr.c_str());
                line("WARN", "性能基线", b);
            } else {
                const bool inBudget = (total2x <= 16.7);
                snprintf(b, sizeof(b),
                         "摆屏 %.2f + 2× 放大 %.2f + 统计 %.2f = **%.2f ms/帧**（60fps 预算 16.7）%s",
                         place, blit2x, stats, total2x,
                         inBudget ? "" : " ← 超预算，先换「最近邻」并把窗口缩小一档");
                line(inBudget ? "PASS" : "WARN", "性能基线", b);
            }
        }
    }
    // 11) ★ 第 389 轮：DOS 沙箱目录（R383/R387 的只读 `dos/` 与可写 `dos_out/`）
    //   为什么要查：DOS 程序打开文件失败时，用户第一反应是"模拟器坏了"，
    //   其实多半是"dos/ 里根本没有那个文件"或"dos_out/ 不可写（只读介质/权限）"。
    {
        char b[220];
        std::error_code ec;
        const bool haveDos = std::filesystem::is_directory("dos", ec);
        int readable = 0, total = 0;
        if (haveDos) {
            for (const auto& e2 : std::filesystem::directory_iterator("dos", ec)) {
                if (!e2.is_regular_file()) continue;
                total++;
                FILE* f2 = FileOpenUTF8(e2.path().string().c_str(), "rb");
                if (f2) { readable++; fclose(f2); }
            }
        }
        // dos_out/：能建就能写（用完立刻删，别在用户目录留垃圾）
        bool outWritable = false;
        {
            std::filesystem::create_directories("dos_out", ec);
            FILE* f2 = FileOpenUTF8("dos_out/_doctor_probe.tmp", "wb");
            if (f2) {
                fwrite("x", 1, 1, f2);
                fclose(f2);
                remove("dos_out/_doctor_probe.tmp");
                outWritable = true;
            }
        }
        snprintf(b, sizeof(b), "dos/ %s（可读 %d/%d 个文件）· dos_out/ %s",
                 haveDos ? "在" : "**不在**", readable, total,
                 outWritable ? "可写" : "**不可写**");
        line((!haveDos || (readable == total)) && outWritable ? "PASS" : "WARN", "DOS 沙箱", b);
    }
    // 12) ★ 第 399 轮：ROM 目录体检（复用 --check-rom 的判据，但**只读头部/采样**，不装载）
    //   为什么要进 doctor：用户最常见的"跑不起来"其实是文件问题（压缩包/截断/改装版），
    //   而 doctor 是他第一个会跑的命令——这里一次扫完，只报有问题的文件。
    // ★ 第 432 轮：再加「按核分组」——用户常"一个核放一堆"，总数看不出是哪个核有问题。
    {
        std::error_code ec;
        int total = 0, badHdr = 0, trunc = 0, arc = 0, emptyN = 0;
        struct CoreCnt { std::string id; int n; int bad; };
        std::vector<CoreCnt> byCore;
        std::string firstBad;
        auto bumpCore = [&](const char* cid, bool bad) {
            for (CoreCnt& e3 : byCore) {
                if (e3.id == cid) { e3.n++; if (bad) e3.bad++; return; }
            }
            byCore.push_back(CoreCnt{ std::string(cid), 1, bad ? 1 : 0 });
        };
        if (!std::filesystem::is_directory("rom", ec)) {
            line("PASS", "ROM 体检", "没有 rom/ 目录（跳过）");
        } else {
            // ★ 第 418 轮：递归扫子目录（用户常按机种分目录放 ROM），上限 500 个防卡死
            int scanned = 0;
            for (const auto& e2 : std::filesystem::recursive_directory_iterator(
                     "rom", std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (++scanned > 500) break;
                if (!e2.is_regular_file()) continue;
                const std::string p2 = e2.path().string();
                const char* cid = GameLibrary::CoreIdForPath(p2);
                if (!cid || !cid[0]) continue;                  // 不是卡带就不算
                total++;
                if (DetectArchiveMagic(p2)) {                            // 压缩包
                    arc++; bumpCore(cid, true);
                    if (firstBad.empty()) firstBad = p2;
                    continue;
                }
                long fs = 0;
                { FILE* f2 = FileOpenUTF8(p2.c_str(), "rb"); if (f2) { fseek(f2, 0, SEEK_END); fs = ftell(f2); fclose(f2); } }
                if (fs <= 0) { emptyN++; bumpCore(cid, true);           // 空文件
                    if (firstBad.empty()) firstBad = p2; continue; }
                if (fs >= 256 * 1024 && WholeFileZeroRatio(p2, fs) >= 0.90) {
                    trunc++; bumpCore(cid, true);                       // 疑似截断
                    if (firstBad.empty()) firstBad = p2; continue;
                }
                bool hok = true;
                CheckRomHeader(p2, cid, &hok);
                bumpCore(cid, !hok);
                if (!hok) { badHdr++; if (firstBad.empty()) firstBad = p2; }
            }
            char b[260];
            const int bad = badHdr + trunc + arc + emptyN;
            if (total == 0) {
                snprintf(b, sizeof(b), "rom/ 里没有认得出的卡带（放进去后按 R 重扫）");
                line("PASS", "ROM 体检", b, "hmds.exe --check-rom rom");
            } else if (bad == 0) {
                snprintf(b, sizeof(b), "%d 个卡带全部正常（头部/完整性/容器都没问题）", total);
                line("PASS", "ROM 体检", b);
            } else {
                snprintf(b, sizeof(b), "%d 个卡带里有 %d 个可疑：头部 %d · 截断 %d · 压缩包 %d · 空 %d（例：%s）",
                         total, bad, badHdr, trunc, arc, emptyN, firstBad.c_str());
                line("WARN", "ROM 体检", b);
                line("WARN", "ROM 体检提示", "逐个查：hmds.exe --check-rom \"<文件>\"；压缩包先解压、截断先重下");
            }
            // ★ 第 432 轮：按核分组（最多列 6 个核，其余折成"等 N 个核"）
            if (!byCore.empty()) {
                std::sort(byCore.begin(), byCore.end(), [](const CoreCnt& a, const CoreCnt& c) { return a.id < c.id; });
                char cb[260];
                size_t used = 0;
                used += (size_t)snprintf(cb, sizeof(cb), "按核：");
                int shown = 0;
                for (const CoreCnt& e3 : byCore) {
                    if (shown >= 6) break;
                    const int room = (int)sizeof(cb) - (int)used;
                    if (room < 24) break;
                    used += (size_t)snprintf(cb + used, (size_t)room, "%s%s %d%s", shown ? " · " : "",
                                             e3.id.c_str(), e3.n, e3.bad ? "（有可疑）" : "");
                    shown++;
                }
                if ((int)byCore.size() > shown)
                    snprintf(cb + used, sizeof(cb) - used, " · 等 %d 个核", (int)byCore.size());
                line("PASS", "ROM 按核", cb);
            }
        }
    }
    // 13) ★ 第 426 轮：快捷键冲突（把 --keymap-conflicts 的结论带进 doctor）
    //   为什么值得一项：改键/手改 keymap.json 撞车后，表现是"按了没反应"或"按一个键跳两个地方"，
    //   用户很难自己定位。这里一次说清"几组冲突、分别是哪个键被谁抢了"。
    {
        std::vector<std::string> groups;
        const int n = g_keys.Conflicts(&groups);
        char b[300];
        if (n == 0) {
            snprintf(b, sizeof(b), "无冲突（%d 个动作）", (int)g_keys.Bindings().size());
            line("PASS", "快捷键", b, "hmds.exe --keymap-conflicts");
        } else {
            std::string first = groups.empty() ? "" : groups[0];
            if (first.size() > 120) first = first.substr(0, 120) + "…";
            snprintf(b, sizeof(b), "%d 组冲突：%s", n, first.c_str());
            line("WARN", "快捷键", b);
            hint("WARN", "快捷键提示", "hmds.exe --keymap-conflicts 看全部；改 keymap.json 或删掉它回默认",
                                "hmds.exe --keymap-conflicts");
        }
    }
    // ★ 第 537 轮：summary 提到分支之外先算好 —— 文本模式也要用同一份字符串。
    std::string dsum = "体检 " + std::to_string((int)items.size()) + " 项：" +
                       std::to_string(pass) + " PASS / " + std::to_string(warn) + " WARN / " +
                       std::to_string(fail) + " FAIL";
    if (pkgPresent) dsum += pkgOk ? "，包校验通过" : "，包校验未通过";
    // ★ 第 542 轮：--summary-only 只吐一行
    if (summaryOnly) {
        printf("%s\n", dsum.c_str());
        return fail == 0 ? 0 : 2;
    }
    if (jsonOut) {
        // ★ 第 523 轮：fix 按条目名兜底 —— 不依赖各分支有没有传，
        //   保证「知道该怎么办的那些」每条都带上下一步命令。
        auto fixFor = [](const std::string& nm) -> std::string {
            if (nm == "包完整性" || nm == "包校验" || nm == "包完整性提示")
                return "hmds.exe --verify-package .";
            if (nm == "文档与台账" || nm == "文档与台账提示")
                return "python tools/check_docs.py";
            if (nm == "性能基线") return "hmds.exe --perf-bench 40";
            if (nm == "ROM 体检") return "hmds.exe --check-rom rom";
            if (nm == "快捷键" || nm == "快捷键提示")
                return "hmds.exe --keymap-conflicts";
            if (nm == "上次退出") return "hmds.exe --crash-copy";
            if (nm == "DOS 沙箱") return "hmds.exe --dos-status";
            if (nm == "ROM 按核") return "hmds.exe --list-cores";
            if (nm == "N64 自检") return "hmds.exe --n64-status";
            if (nm == "配置文件内容") return "删掉报错的 json 后重启";
            return "";
        };
        // ★ 第 519 轮：perf 段（读 build/perf.json；没有就写 available:false，不编数字）
        const std::string pj = ReadWholeFile("build/perf.json", (size_t)1 << 20);
        double vPlace = -1, vBlit = -1, vConv = -1, vTotal = -1, v2x = -1, vBudget = -1;
        const bool havePerf = !pj.empty() &&
            jnum(pj, "placeMs", &vPlace) && jnum(pj, "blitMs", &vBlit) &&
            jnum(pj, "convertMs", &vConv) && jnum(pj, "totalMs", &vTotal);
        if (!jnum(pj, "total2xMs", &v2x)) v2x = -1;
        if (!jnum(pj, "ofBudget", &vBudget)) vBudget = -1;
        // ★ 第 527 轮：自我一致性 —— 包校验不通过就必须有 FAIL 计数，
        //   否则就是「知道包坏了却说没问题」（未来有人把 FAIL 改成 WARN 就会发生）。
        const bool consistent = (!pkgPresent || pkgOk) ? true : (fail >= 1);
        // ★ 第 532 轮：summary（已在分支之外算好，见上）
        printf("{\"version\": \"%s\", \"round\": %d, \"programVersion\": \"%s\", \"programRound\": %d,"
               " \"pass\": %d, \"warn\": %d, \"fail\": %d, \"consistent\": %s,"
               " \"summary\": \"%s\", \"verdict\": %d,"
               " \"packageCheck\": {\"present\": %s, \"ok\": %s, \"problem\": \"%s\","
               " \"manifest\": \"%s\"},"
               " \"perf\": {\"available\": %s, \"placeMs\": %.3f, \"blitMs\": %.3f,"
               " \"convertMs\": %.3f, \"totalMs\": %.3f, \"total2xMs\": %.3f, \"ofBudget\": %.2f},"
               " \"items\": [",
               HMDS_VERSION, HMDS_ROUND, HMDS_VERSION, HMDS_ROUND,
               pass, warn, fail, consistent ? "true" : "false", JsonEscape(dsum).c_str(),
               fail == 0 ? 0 : 2,
               pkgPresent ? "true" : "false", pkgOk ? "true" : "false",
               JsonEscape(pkgProblem).c_str(), JsonEscape(pkgManifest).c_str(),
               havePerf ? "true" : "false",
               vPlace, vBlit, vConv, vTotal, v2x,
               vTotal > 0 ? vTotal * 100.0 / 16.7 : -1.0);
        for (size_t i = 0; i < items.size(); i++) {
            printf("%s{\"name\": \"%s\", \"level\": \"%s\", \"detail\": \"%s\", \"fix\": \"%s\"}",
                   i ? ", " : "", JsonEscape(items[i].what).c_str(), items[i].level.c_str(),
                   JsonEscape(items[i].detail).c_str(),
                   JsonEscape(items[i].fix.empty() ? fixFor(items[i].what) : items[i].fix).c_str());
        }
        printf("]}\n");
        LOGI("自检环境(JSON): PASS %d WARN %d FAIL %d", pass, warn, fail);
        return fail == 0 ? 0 : 2;
    }
    if (pkgPresent && !pkgOk && fail == 0) {
        printf("[WARN] 自检不一致：包校验没过但 FAIL 计数为 0 —— 这是程序 bug，请报回。\n");
    }
    printf("\n结论：PASS %d / WARN %d / FAIL %d\n", pass, warn, fail);
    // ★ 第 537 轮：终端也给一行摘要（与 JSON 的 summary 同一份字符串）。
    //   叫「摘要」而不叫「结论」：结论行已经在上面，两者取值源不同
    //   （结论行是计数，摘要含包校验结论），同名反而会让人以为重复。
    printf("摘要：%s\n", dsum.c_str());
    if (fail) printf("有 FAIL 项：先处理它们，再跑 hmds.exe --export-log out.zip 把日志发回。\n");
    LOGI("自检环境: PASS %d WARN %d FAIL %d", pass, warn, fail);
    return fail == 0 ? 0 : 2;
}
// ★ 第 329 轮：基准用 QueryPerformanceCounter（GetTickCount64 粒度约 15.6 ms，
//   把"21 次 6 MB 拷贝"整段测成了 0.000 ms —— 这种分辨率下的数字没有意义）。
static double PerfNowMs()
{
    static LARGE_INTEGER freq = {};
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1000.0 / (double)freq.QuadPart;
}
// ★ 第 363 轮：中位数（不修改入参）。
//   为什么不用平均值：单次卡顿（降频、后台进程、页错误）会把平均值拉高一个量级，
//   而中位数对"五轮里有一两轮抽风"免疫。n 为偶数时取中间两个的平均。
double MedianOf(const double* v, int n)
{
    if (!v || n <= 0) return 0.0;
    double t[16];
    if (n > 16) n = 16;
    for (int i = 0; i < n; i++) t[i] = v[i];
    for (int i = 1; i < n; i++) {                 // 插入排序：n ≤ 16，比调库更省事
        const double x = t[i];
        int j = i - 1;
        while (j >= 0 && t[j] > x) { t[j + 1] = t[j]; j--; }
        t[j + 1] = x;
    }
    return (n & 1) ? t[n / 2] : (t[n / 2 - 1] + t[n / 2]) * 0.5;
}
// ★ 第 366 轮：把"五轮采样取中位"抽成一个模板，供档位扫描 / 滤镜分组 / 每核摆屏共用。
//   为什么现在才抽：R363 只给四段主指标做了采样，三段明细表仍是单次测量——
//   于是同一次运行里"主表说 2× 是 0.50 ms、明细表说 0.39 ms"，读的人会以为其中一个是错的。
//   现在所有表统一口径：同一份 body 跑 5 轮，取中位数，同时回填最小/最大。
template <typename F>
static double BenchMedian5(F&& body, int n, double* outLo, double* outHi)
{
    double s[5];
    if (n < 1) n = 1;
    for (int i = 0; i < 5; i++) {
        const double t = PerfNowMs();
        for (int k = 0; k < n; k++) body();
        s[i] = (PerfNowMs() - t) / n;
    }
    double lo = s[0], hi = s[0];
    for (int i = 1; i < 5; i++) {
        if (s[i] < lo) lo = s[i];
        if (s[i] > hi) hi = s[i];
    }
    if (outLo) *outLo = lo;
    if (outHi) *outHi = hi;
    return MedianOf(s, 5);
}
// ★ 第 443 轮：按**显示宽度**补空格（CJK/全角算 2 格，其余 1 格）。
//   为什么需要：`%-6s` 按**字节**补，中文名（最近邻=9 字节）早就超了，列永远对不齐；
//   而表格里有中文（滤镜名）又有数字（倍速），只能按显示格数算。
std::string PadCells(const char* s, int cells)
{
    std::string out = s ? s : "";
    int w = 0;
    for (size_t i = 0; i < out.size();) {
        const unsigned char c = (unsigned char)out[i];
        if (c < 0x80) { w += 1; i += 1; }
        else if ((c >> 5) == 0x06) { w += 1; i += 2; }       // 2 字节（拉丁扩展）
        else if ((c >> 4) == 0x0E) { w += 2; i += 3; }       // 3 字节（CJK/全角）
        else { w += 2; i += 4; }                             // 4 字节（emoji 等）
    }
    while (w < cells) { out.push_back(' '); w++; }
    return out;
}
// ★ 第 444 轮：--bench-only 只跑指定表（调试单张表时省时间；空 = 全跑）
std::string g_benchOnly;
static bool BenchWanted(const char* name)
{
    if (g_benchOnly.empty()) return true;
    const std::string needle(name);
    size_t p = 0;
    while (p <= g_benchOnly.size()) {
        const size_t q = g_benchOnly.find(',', p);
        const std::string tok = g_benchOnly.substr(p, (q == std::string::npos ? g_benchOnly.size() : q) - p);
        if (!tok.empty() && needle.find(tok) != std::string::npos) return true;
        if (q == std::string::npos) break;
        p = q + 1;
    }
    return false;
}
static const double kFrameBudgetMs = 16.7;   // ★ 第 433 轮：60fps 预算（与闸门口径一致）
int RunPerfBench(int iters)
{
    SetConsoleOutputCP(CP_UTF8);
    if (iters < 1) iters = 30;
    if (iters > 2000) iters = 2000;
    const int CW = 512, CH = 768;
    const int SW = 256, SH = 192;
    static std::vector<uint32_t> canvas((size_t)CW * CH);
    static std::vector<uint16_t> src((size_t)SW * SH);
    static std::vector<uint32_t> out((size_t)CW * CH);
    for (size_t i = 0; i < src.size(); i++) src[i] = (uint16_t)((i * 31) & 0xFFFF);
    for (size_t i = 0; i < canvas.size(); i++) canvas[i] = 0xFF101010u;
    // ① 摆屏（NDS 双屏布局）：算矩形 + 逐像素 RGB565→BGRA 写入画布（与 RenderBackBuffer 同路径）
    int lrect[2][4];
    DisplayLayoutRects(2, g_disp.screenLayout, CW, CH, lrect);
    g_placeRowsConv = g_placeRowsCopy = g_placePixels = 0;
    const double t0 = PerfNowMs();
    for (int k = 0; k < iters; k++) {
        for (int sc = 0; sc < 2; sc++)
            PlaceScreenRegion(canvas.data(), CW, lrect[sc], src.data(), SW, SH);
    }
    const double placeMs = (PerfNowMs() - t0) / iters;
    // ★ 第 359 轮：行复用统计（NDS 256×192 双屏、2 倍 ⇒ 每屏转换 192 行、搬 384 行）
    const long long placeConvRows = g_placeRowsConv, placeCopyRows = g_placeRowsCopy;
    const long long placePixels   = g_placePixels;
    // ② 放大到窗口
    //   ★ 第 359 轮修正：原先 blitMs/convMs/statsMs 都从 t0 起算，等于把前面几段重复计入
    //   （"画布 → 窗口"里含着摆屏、"RGB565 → BGRA"里含着摆屏+放大），三段相加是重复统计。
    //   现在每段各自取起点，合计才是真实成本。
    const double t1 = PerfNowMs();
    for (int k = 0; k < iters; k++) DisplayBlit(canvas.data(), CW, CH, out.data(), CW, CH, g_disp);
    const double blitMs = (PerfNowMs() - t1) / iters;
    // ③ 像素转换（RGB565 → BGRA，与真实呈现一致）
    std::vector<uint8_t> bgra((size_t)SW * SH * 4);
    const double t2 = PerfNowMs();
    for (int k = 0; k < iters; k++) {
        for (size_t i = 0; i < src.size(); i++) {
            const uint16_t px = src[i];
            uint8_t* q = &bgra[i * 4];
            q[0] = g_lut565.b5[px & 0x1F];
            q[1] = g_lut565.g6[(px >> 5) & 0x3F];
            q[2] = g_lut565.r5[(px >> 11) & 0x1F];
            q[3] = 255;
        }
    }
    const double convMs = (PerfNowMs() - t2) / iters;
    // ⑤ 画面统计（开启"帧统计"时每帧都要跑一次：哈希 + 非黑比例 + 颜色数）
    FrameStatsInfo fsi;
    const double t3 = PerfNowMs();
    for (int k = 0; k < iters; k++) DisplayFrameStats(canvas.data(), CW, CH, &fsi);
    const double statsMs = (PerfNowMs() - t3) / iters;
    // ④ 2× 放大（整数倍）：这是真实放大的成本，1× 同尺寸会走直通看不出来
    static std::vector<uint32_t> out2x((size_t)CW * 2 * CH * 2);
    DisplayConfig twoX = g_disp;
    twoX.mode = 1;
    twoX.filter = 0;
    const double t4 = PerfNowMs();
    for (int k = 0; k < iters / 2 + 1; k++) DisplayBlit(canvas.data(), CW, CH, out2x.data(), CW * 2, CH * 2, twoX);
    const double blit2xMs = (PerfNowMs() - t4) / (iters / 2 + 1);
    printf("渲染基准（%d 次平均，display.json: mode=%d filter=%d scanline=%d）\n",
           iters, g_disp.mode, g_disp.filter, g_disp.scanline);
    printf("  摆屏 双屏 → 画布 : %.3f ms\n", placeMs);
    printf("  画布 → 窗口      : %.3f ms\n", blitMs);
    printf("  RGB565 → BGRA    : %.3f ms\n", convMs);
    printf("  2× 放大（真实成本）: %.3f ms\n", blit2xMs);
    printf("  合计（1× 口径）   : %.3f ms/帧（60fps 预算 16.7 ms）\n", placeMs + blitMs + convMs);
    printf("  合计（2× 口径）   : %.3f ms/帧\n", placeMs + blit2xMs + convMs);
    printf("  画面统计（可关）  : %.3f ms（**单次**；真实链路 1 Hz 调一次，见下）\n", statsMs);
    printf("  摆屏行复用        : 转换 %lld 行 / 搬 %lld 行（%.2f 倍；%lld 像素）\n",
           placeConvRows, placeCopyRows,
           placeConvRows > 0 ? (double)placeCopyRows / (double)placeConvRows : 0.0, placePixels);
    // ★ 第 534 轮：三段占比也在终端给一行（与 JSON 的 stageShare 同口径：按三段之和归一）。
    //   为什么：只给三个 ms 值时，读的人得自己按总账去分；而「谁是大头」恰恰决定优化该往哪打。
    {
        const double sum3 = placeMs + blitMs + convMs;
        const double inv3 = (sum3 > 0.0) ? (100.0 / sum3) : 0.0;
        printf("  三段占比        : 摆屏 %.1f%% / 放大 %.1f%% / 转换 %.1f%%（按三段之和归一）\n",
               placeMs * inv3, blitMs * inv3, convMs * inv3);
    }
    // ★ 第 363 轮：五轮采样 + 中位数 + 端到端一帧。
    //   为什么必须做：单次测量在本机能差 ±30%（降频/后台进程），只报一个数就是骗人；
    //   `COMPAT.md` 之前只能写区间，正是因为测不出稳定值。这里每段采 5 轮取中位数，
    //   同时给最小/最大（"抖动多大"和"典型多快"是两件事）。
    //   端到端单列：摆屏 + 2× 放大（± 帧统计）串起来才是用户真正感受到的一帧。
    // ★ 第 371 轮：采样表补齐到 6 段——`RGB565→BGRA` 与 `画面统计` 两段以前只有单次值，
    //   于是同一张报告里"主表 0.03 ms / 采样表没有它"并存，谁也不知道哪个可信。
    //   现在 6 段全走五轮中位：摆屏 / 1× 放大 / 565→BGRA / 帧统计 / 端到端 / 端到端含统计。
    double sample[7][3];          // [段][0=最小 1=中位 2=最大]，段序同下面的名字表
    {
        static const char* kSampleName[7] = {
            "摆屏双屏 → 画布          ",
            "画布 → 窗口 1×           ",
            "RGB565 → BGRA            ",
            "画面统计（单次，画布上） ",
            "端到端（摆屏+1×，统计关）",   // ★ 第 391 轮：1× 口径，和 2× 对照
            "端到端（摆屏+2×，统计关）",
            "端到端（+每帧统计=最坏）",
        };
        double sv[7][5];
        DisplayConfig twoXb = g_disp;
        twoXb.mode = 1;
        for (int s = 0; s < 5; s++) {
            double t = PerfNowMs();
            for (int k = 0; k < iters; k++)
                for (int sc = 0; sc < 2; sc++)
                    PlaceScreenRegion(canvas.data(), CW, lrect[sc], src.data(), SW, SH);
            sv[0][s] = (PerfNowMs() - t) / iters;
            t = PerfNowMs();
            for (int k = 0; k < iters; k++) DisplayBlit(canvas.data(), CW, CH, out.data(), CW, CH, g_disp);
            sv[1][s] = (PerfNowMs() - t) / iters;
            t = PerfNowMs();
            for (int k = 0; k < iters; k++) {
                for (size_t i = 0; i < src.size(); i++) {
                    const uint16_t px = src[i];
                    uint8_t* q = &bgra[i * 4];
                    q[0] = g_lut565.b5[px & 0x1F];
                    q[1] = g_lut565.g6[(px >> 5) & 0x3F];
                    q[2] = g_lut565.r5[(px >> 11) & 0x1F];
                    q[3] = 255;
                }
            }
            sv[2][s] = (PerfNowMs() - t) / iters;
            t = PerfNowMs();
            for (int k = 0; k < iters; k++) DisplayFrameStats(canvas.data(), CW, CH, &fsi);
            sv[3][s] = (PerfNowMs() - t) / iters;
            // ★ 第 391 轮：1× 端到端（摆屏 + 1:1 放大），与 2× 对照
            t = PerfNowMs();
            for (int k = 0; k < iters; k++) {
                for (int sc = 0; sc < 2; sc++)
                    PlaceScreenRegion(canvas.data(), CW, lrect[sc], src.data(), SW, SH);
                DisplayBlit(canvas.data(), CW, CH, out.data(), CW, CH, g_disp);
            }
            sv[4][s] = (PerfNowMs() - t) / iters;
            t = PerfNowMs();
            for (int k = 0; k < iters; k++) {
                for (int sc = 0; sc < 2; sc++)
                    PlaceScreenRegion(canvas.data(), CW, lrect[sc], src.data(), SW, SH);
                DisplayBlit(canvas.data(), CW, CH, out2x.data(), CW * 2, CH * 2, twoXb);
            }
            sv[5][s] = (PerfNowMs() - t) / iters;
            t = PerfNowMs();
            for (int k = 0; k < iters; k++) {
                for (int sc = 0; sc < 2; sc++)
                    PlaceScreenRegion(canvas.data(), CW, lrect[sc], src.data(), SW, SH);
                DisplayBlit(canvas.data(), CW, CH, out2x.data(), CW * 2, CH * 2, twoXb);
                // ★ 第 367 轮：统计对象是**画布**（512×768），不是放大后的窗口缓冲——
                //   真实链路 RenderBackBuffer 里就是 `DisplayFrameStats(g_backBits, 512, 768, …)`。
                //   之前这里拿 out2x（1024×1536）测，把代价算大了 4 倍，还误导"统计很贵"。
                DisplayFrameStats(canvas.data(), CW, CH, &fsi);
            }
            sv[6][s] = (PerfNowMs() - t) / iters;
        }
        for (int i = 0; i < 7; i++) {
            sample[i][0] = sv[i][0]; sample[i][2] = sv[i][0];
            for (int s = 1; s < 5; s++) {
                if (sv[i][s] < sample[i][0]) sample[i][0] = sv[i][s];
                if (sv[i][s] > sample[i][2]) sample[i][2] = sv[i][s];
            }
            sample[i][1] = MedianOf(sv[i], 5);
        }
        printf("\n  五轮采样（每段每轮 %d 次；最小 / 中位 / 最大）：\n", iters);
        for (int i = 0; i < 7; i++)
            printf("    %s : %.3f / %.3f / %.3f ms\n",
                   kSampleName[i], sample[i][0], sample[i][1], sample[i][2]);
    }
    // ★ 第 376 轮：画面统计的**分项成本**（哈希 / 非黑 / 颜色去重各自多贵）
    //   融合循环只给"总共 0.33 ms"，看不出优化该往哪使劲；这里分三条循环分别测。
    FrameStatsCost sparts;
    DisplayFrameStatsParts(canvas.data(), CW, CH, &sparts, (iters / 8) + 4);
    {
        const double sumParts = sparts.hashMs + sparts.nonBlackMs + sparts.colorMs;
        printf("\n  帧统计分项（三条独立循环，比例参考；以融合值 %.3f ms 为准）：\n", sample[3][1]);
        printf("    哈希 FNV-1a   : %.3f ms（%.0f%%）\n", sparts.hashMs,
               sumParts > 0 ? sparts.hashMs * 100.0 / sumParts : 0.0);
        printf("    非黑计数      : %.3f ms（%.0f%%）\n", sparts.nonBlackMs,
               sumParts > 0 ? sparts.nonBlackMs * 100.0 / sumParts : 0.0);
        printf("    颜色去重      : %.3f ms（%.0f%%）\n", sparts.colorMs,
               sumParts > 0 ? sparts.colorMs * 100.0 / sumParts : 0.0);
    }
    // ★ 第 331 轮：缩放档位扫描（1×~4×）——回答"窗口放大到几倍开始吃力"
    // ★ 第 366 轮：改成五轮采样取中位（与 R363 的四段口径统一），并给 min/max
    struct SweepRow { int scale; double ms; double lo, hi; };
    std::vector<SweepRow> sweep;
    {
        DisplayConfig sc = g_disp;
        sc.mode = 1;
        sc.filter = 0;
        sc.scanline = 0;
        sc.scanStyle = 0;
        sc.brightness = sc.contrast = sc.saturation = 0;
        const bool wantSweep = BenchWanted("sweep");        // ★ 第 444 轮
        for (int scale = 1; wantSweep && scale <= 4; scale++) {
            static std::vector<uint32_t> dst;
            const size_t need = (size_t)CW * scale * CH * scale;
            if (dst.size() < need) dst.resize(need);
            const int n = (iters / 8) + 8;   // 样本至少 8 次：太少时缓存预热会主导中位数
            double lo = 0.0, hi = 0.0;
            const double ms = BenchMedian5([&] {
                DisplayBlit(canvas.data(), CW, CH, dst.data(), CW * scale, CH * scale, sc);
            }, n, &lo, &hi);
            sweep.push_back(SweepRow{ scale, ms, lo, hi });
        }
        printf("    注：画面统计在真实链路里**每秒只算一次**（标题栏 fps 那一秒刷新时），"
               "所以上表最后一行是「若每帧都算」的最坏情况。\n");
        if (wantSweep) printf("\n  缩放档位扫描（画布 512×768 → 窗口，最近邻；五轮中位）：\n");
        for (const SweepRow& r : (wantSweep ? sweep : std::vector<SweepRow>{}))
            printf("    %2d×  %6.3f ms（%.3f–%.3f，预算 %4.1f%%，像素 %.1f M）\n", r.scale, r.ms, r.lo, r.hi,
                   r.ms * 100.0 / kFrameBudgetMs, (double)CW * r.scale * CH * r.scale / 1e6);
    }
    // ★ 第 332 轮：滤镜 × 扫描线的边际成本（回答"开双线性/扫描线贵多少"）
    // ★ 第 366 轮：同样五轮取中位 + min/max
    struct FilterRow { int filter; int scanline; double ms; double lo, hi; };
    std::vector<FilterRow> frows;
    {
        static std::vector<uint32_t> dst2;
        const size_t need = (size_t)CW * 2 * CH * 2;
        if (dst2.size() < need) dst2.resize(need);
        const int filters[3] = { 0, 1, 2 };          // 最近邻 / 双线性 / 锐化
        const int scans[2] = { 0, 20 };
        const bool wantFilters = BenchWanted("filters");   // ★ 第 444 轮
        for (int fi = 0; wantFilters && fi < 3; fi++) {
            for (int si = 0; si < 2; si++) {
                DisplayConfig fc = g_disp;
                fc.mode = 1;
                fc.filter = filters[fi];
                fc.scanline = scans[si];
                fc.scanStyle = 0;
                fc.brightness = fc.contrast = fc.saturation = 0;
                const int n = (iters / 8) + 8;   // 样本至少 8 次：太少时缓存预热会主导中位数
                double lo = 0.0, hi = 0.0;
                const double ms = BenchMedian5([&] {
                    DisplayBlit(canvas.data(), CW, CH, dst2.data(), CW * 2, CH * 2, fc);
                }, n, &lo, &hi);
                frows.push_back(FilterRow{ filters[fi], scans[si], ms, lo, hi });
            }
        }
        const char* fname[3] = { "最近邻", "双线性", "锐化" };
        if (wantFilters) printf("\n  滤镜 × 扫描线（2× 放大；五轮中位）：\n");
        for (const FilterRow& r : (wantFilters ? frows : std::vector<FilterRow>{}))
            printf("    %s 扫描线%2d%%  %6.3f ms（%.3f–%.3f，预算 %4.1f%%）\n",
                   PadCells(fname[r.filter], 8).c_str(), r.scanline, r.ms, r.lo, r.hi,
                   r.ms * 100.0 / kFrameBudgetMs);
    }
    // ★ 第 342 轮：每核呈现成本（各核画面尺寸/屏数不同 ⇒ 摆屏进画布的成本不同）
    struct CoreRow { std::string core; int w, h, screens; double placeMs; double lo, hi; };
    std::vector<CoreRow> crows;
    {
        const char* ids[] = { "nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc", "n64", "dos" };
        DisplayConfig pc2 = g_disp;
        pc2.mode = 1; pc2.filter = 0; pc2.scanline = 0; pc2.scanStyle = 0;
        pc2.brightness = pc2.contrast = pc2.saturation = 0;
        for (const char* id : ids) {
            IEmulatorCore* c = CoreById(id);
            if (!c) continue;
            const int w = c->ScreenWidth(), h = c->ScreenHeight();
            const int sc = (c->ScreenCount() > 1) ? c->ScreenCount() : 1;
            if (w <= 0 || h <= 0) continue;
            static std::vector<uint16_t> csrc;
            csrc.assign((size_t)w * h, 0x1234);
            int lrect[2][4];
            DisplayLayoutRects(sc, g_disp.screenLayout, CW, CH, lrect);
            const int n = (iters / 8) + 8;   // 样本至少 8 次：太少时缓存预热会主导中位数
            double lo = 0.0, hi = 0.0;
            const double ms = BenchMedian5([&] {
                for (int i2 = 0; i2 < sc && i2 < 2; i2++)
                    PlaceScreenRegion(canvas.data(), CW, lrect[i2], csrc.data(), w, h);
            }, n, &lo, &hi);
            crows.push_back(CoreRow{ std::string(id), w, h, sc, ms, lo, hi });
        }
        const bool wantCore = BenchWanted("percore");      // ★ 第 444 轮
        // ★ 第 419 轮：补两个「模式变体」行 —— DOS 进 13h（320×200）、SFC 进 Mode 5（宽 512）
        if (wantCore) {
            static std::vector<uint16_t> vsrc;
            struct Variant { const char* label; const char* core; int w, h; int screens; };
            const Variant vars[2] = {
                { "dos@13h", "dos", 320, 200, 1 },
                { "sfc@m5 ", "sfc", 512, 224, 1 },
            };
            for (const Variant& v : vars) {
                IEmulatorCore* c = CoreById(v.core);
                if (!c) continue;
                // 切到对应模式（只影响 ScreenWidth/Height，不跑程序）
                if (!strcmp(v.core, "dos")) {
                    static_cast<DosCore*>(c)->SetVideoModeForBench(0x13);
                } else {
                    g_sfc.bgmode = 5;
                }
                const int w = c->ScreenWidth(), h = c->ScreenHeight();
                vsrc.assign((size_t)w * h, 0x2345);
                int lr[2][4];
                DisplayLayoutRects(v.screens, g_disp.screenLayout, CW, CH, lr);
                const int n2 = (iters / 8) + 3;
                double lo2 = 0.0, hi2 = 0.0;
                const double ms2 = BenchMedian5([&] {
                    PlaceScreenRegion(canvas.data(), CW, lr[0], vsrc.data(), w, h);
                }, n2, &lo2, &hi2);
                crows.push_back(CoreRow{ std::string(v.label), w, h, v.screens, ms2, lo2, hi2 });
                // 还原默认模式
                if (!strcmp(v.core, "dos")) static_cast<DosCore*>(c)->SetVideoModeForBench(0x03);
                else g_sfc.bgmode = 0;
            }
        }
        if (wantCore) printf("\n  每核摆屏成本（画面 → 512×768 画布，最近邻；五轮中位）：\n");
        for (const CoreRow& r : (wantCore ? crows : std::vector<CoreRow>{}))
            printf("    %-4s %3dx%-3d 屏%d  %6.3f ms（%.3f–%.3f）\n",
                   r.core.c_str(), r.w, r.h, r.screens, r.placeMs, r.lo, r.hi);
        // ★ 第 409 轮：这两核的画面尺寸会随**模式**变，表里给的是默认模式
        printf("    注：DOS 默认文本模式 640×400，Mode 13h 下是 320×200；"
               "SFC 默认 256×224，Mode 5/6 下宽 512、隔行高 448。\n");
    }
    // 落盘（给下次对比用）
    CreateDirectoryA("build", nullptr);
    FILE* f = FileOpenUTF8("build/perf.json", "wb");
    if (f) {
        fprintf(f, "{\n  \"iters\": %d,\n  \"placeMs\": %.3f,\n  \"blitMs\": %.3f,\n"
                   "  \"blit2xMs\": %.3f,\n  \"convertMs\": %.3f,\n  \"totalMs\": %.3f,\n"
                   "  \"total2xMs\": %.3f,\n  \"statsMs\": %.3f,\n  \"mode\": %d,\n"
                   "  \"filter\": %d,\n  \"scanline\": %d,\n  \"sweep\": [",
                iters, placeMs, blitMs, blit2xMs, convMs, placeMs + blitMs + convMs,
                placeMs + blit2xMs + convMs, statsMs, g_disp.mode, g_disp.filter, g_disp.scanline);        for (size_t i = 0; i < sweep.size(); i++)
            fprintf(f, "%s{\"scale\": %d, \"ms\": %.3f, \"min\": %.3f, \"max\": %.3f, \"pct\": %.2f}",
                    i ? "," : "", sweep[i].scale, sweep[i].ms, sweep[i].lo, sweep[i].hi,
                    sweep[i].ms * 100.0 / kFrameBudgetMs);
        fprintf(f, "],\n  \"filterGroups\": [");
        for (size_t i = 0; i < frows.size(); i++)
            fprintf(f, "%s{\"filter\": %d, \"scanline\": %d, \"ms\": %.3f, \"min\": %.3f, \"max\": %.3f, \"pct\": %.2f}",
                    i ? "," : "", frows[i].filter, frows[i].scanline, frows[i].ms, frows[i].lo, frows[i].hi,
                    frows[i].ms * 100.0 / kFrameBudgetMs);
        fprintf(f, "],\n  \"perCore\": [");
        for (size_t i = 0; i < crows.size(); i++)
            fprintf(f, "%s{\"core\": \"%s\", \"w\": %d, \"h\": %d, \"screens\": %d, "
                       "\"ms\": %.3f, \"min\": %.3f, \"max\": %.3f}",
                    i ? "," : "", crows[i].core.c_str(), crows[i].w, crows[i].h, crows[i].screens,
                    crows[i].placeMs, crows[i].lo, crows[i].hi);
        fprintf(f, "],\n  \"placeStats\": {\"convRows\": %lld, \"copyRows\": %lld, \"pixels\": %lld},\n",
                placeConvRows, placeCopyRows, placePixels);
        // ★ 第 363 轮：五轮采样的 [最小, 中位, 最大]。
        // ★ 第 371 轮：段序扩到 6 —— 摆屏 / 1× 放大 / 565→BGRA / 帧统计 / 端到端 / 端到端含统计。
        // ★ 第 376 轮：帧统计分项（哈希/非黑/颜色）
        // ★ 第 409 轮：尺寸口径说明（DOS/SFC 的画面尺寸随模式变）
        fprintf(f, "  \"statsNote\": \"live path computes frame stats once per second (title bar); "
                "the per-frame figure is a worst case\",\n");
        fprintf(f, "  \"partial\": %s,\n", g_benchOnly.empty() ? "false" : "true");   // ★ 第 447 轮
        fprintf(f, "  \"sizesNote\": \"DOS 640x400@text / 320x200@13h; SFC 256x224 / 512x224@mode5,6 / 512x448@interlace\",\n");
        // ★ 第 437 轮：分项也加占比与占预算（与 sweep/filters 的 pct 口径统一）
        {
            const double sumParts = sparts.hashMs + sparts.nonBlackMs + sparts.colorMs;
            const double inv = (sumParts > 0.0) ? (100.0 / sumParts) : 0.0;
            fprintf(f, "  \"statsParts\": {\"hashMs\": %.3f, \"nonBlackMs\": %.3f, \"colorMs\": %.3f, "
                       "\"hashPct\": %.1f, \"nonBlackPct\": %.1f, \"colorPct\": %.1f, \"ofBudget\": %.2f},\n",
                    sparts.hashMs, sparts.nonBlackMs, sparts.colorMs,
                    sparts.hashMs * inv, sparts.nonBlackMs * inv, sparts.colorMs * inv,
                    sample[3][1] * 100.0 / kFrameBudgetMs);
        }
        // ★ 第 509 轮：三段各占一帧多少（百分比按三段之和归一，与 statsParts 口径一致）。
        //   为什么要有：只给三个 ms 值时，读者得自己按总账去分；而「谁是大头」恰恰决定优化该往哪打。
        {
            const double sum3 = placeMs + blitMs + convMs;
            const double inv3 = (sum3 > 0.0) ? (100.0 / sum3) : 0.0;
            fprintf(f, "  \"stageShare\": {\"placeMs\": %.3f, \"blitMs\": %.3f, \"convertMs\": %.3f, "
                       "\"placePct\": %.1f, \"blitPct\": %.1f, \"convertPct\": %.1f, "
                       "\"sumMs\": %.3f, \"ofBudget\": %.2f},\n",
                    placeMs, blitMs, convMs,
                    placeMs * inv3, blitMs * inv3, convMs * inv3,
                    sum3, sum3 * 100.0 / kFrameBudgetMs);
        }
        fprintf(f, "  \"sampling\": [");
        for (int i = 0; i < 7; i++)
            fprintf(f, "%s{\"min\": %.3f, \"med\": %.3f, \"max\": %.3f}",
                    i ? ", " : "", sample[i][0], sample[i][1], sample[i][2]);
        fprintf(f, "]\n}\n");
        fclose(f);
    }
    LOGI("性能: 基准 摆屏 %.3fms 放大 %.3fms 转换 %.3fms 合计 %.3fms（%d 次）",
         placeMs, blitMs, convMs, placeMs + blitMs + convMs, iters);
    return 0;
}

int RunClaimAudit()
{
        // R1314e: 改用唯一数据源 —— 这个命令本该审计"每个注册核"，
        //   却自带 16 核列表 ⇒ CPS2 与 NeoGeo 永远不会被审计
        static const char* const* kAll = kAllCoreIds;
        static const int kAllCount = kAllCoreCount;
        SetConsoleOutputCP(CP_UTF8);
        int missing = 0;
        for (int ai = 0; ai < kAllCount; ai++) {
            const char* id = kAll[ai];
            bool found = false;
            for (const CoreClaimEntry& e : kCoreClaims) {
                if (strcmp(e.id, id) == 0) { found = true; break; }
            }
            if (!found) { printf("MISSING %s\n", id); missing++; }
        }
        printf("claim-audit: %d 个核，缺显式口径 %d 个\n", kAllCount, missing);   // R1314f: 不能用 sizeof(指针)
        return missing ? 2 : 0;
}

static u32 Sha256Ror(u32 x, int n) { return (x >> n) | (x << (32 - n)); }
static void Sha256Block(u32 h[8], const u8* p)
{
    static const u32 K[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u };
    u32 w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((u32)p[i * 4] << 24) | ((u32)p[i * 4 + 1] << 16) | ((u32)p[i * 4 + 2] << 8) | (u32)p[i * 4 + 3];
    }
    for (int i = 16; i < 64; i++) {
        const u32 s0 = Sha256Ror(w[i - 15], 7) ^ Sha256Ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const u32 s1 = Sha256Ror(w[i - 2], 17) ^ Sha256Ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    u32 a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
        const u32 S1 = Sha256Ror(e, 6) ^ Sha256Ror(e, 11) ^ Sha256Ror(e, 25);
        const u32 ch = (e & f) ^ (~e & g);
        const u32 t1 = hh + S1 + ch + K[i] + w[i];
        const u32 S0 = Sha256Ror(a, 2) ^ Sha256Ror(a, 13) ^ Sha256Ror(a, 22);
        const u32 mj = (a & b) ^ (a & c) ^ (b & c);
        const u32 t2 = S0 + mj;
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}
static std::string Sha256Hex(const std::vector<u8>& data)
{
    u32 h[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    std::vector<u8> buf(data);
    const u64 bits = (u64)data.size() * 8ull;
    buf.push_back((u8)0x80);
    while (buf.size() % 64 != 56) buf.push_back((u8)0);
    for (int i = 7; i >= 0; i--) buf.push_back((u8)(bits >> (8 * i)));
    for (size_t off = 0; off + 64 <= buf.size(); off += 64) Sha256Block(h, buf.data() + off);
    char out[65];
    for (int i = 0; i < 8; i++) snprintf(out + i * 8, 9, "%08x", h[i]);
    return std::string(out, 64);
}
// ★ 第 504 轮：strict = 把「运行产物」（emu_log.txt / crash/ …）也算问题。
//   默认宽松：这些是程序自己写的，用户先自检再校验不该被判坏；
//   严格：给「我要一个出厂状态的包」用（发版前解压后跑一遍 --strict）。
// ★ 第 517 轮：manifestPath 非空 ⇒ 用指定清单校验（默认 <dir>/MANIFEST.txt）。
//   用途：清单单独发布（release 页给的 MANIFEST.txt），或清单被改名后仍能校验。
int RunVerifyPackage(const std::string& dir, bool jsonOut, bool strict,
                             bool quiet, std::string* firstProblem,
                             const std::string& manifestPath, bool summaryOnly)
{
    SetConsoleOutputCP(CP_UTF8);
    // ★ 第 501 轮：--json —— 文案留给眼睛，字段留给脚本（CI 里不用正则抠中文）。
    std::vector<std::string> probs;
    // ★ 第 513 轮：人话（problems）之外再留一份**机读**的问题表 ——
    //   CI 不该靠正则去抠中文；kind 固定取值：dir/manifest/parse/size/missing/extra/artifact/hash/version，
    //   listed/actual 只在有数值意义时填（-1 表示不适用）。
    struct VpProblem { std::string kind, file; long long listed, actual; };
    std::vector<VpProblem> probKinds;
    auto failK = [&](const char* kind, const std::string& file, long long listed, long long actual,
                     const std::string& msg) {
        VpProblem q;
        q.kind = kind; q.file = file; q.listed = listed; q.actual = actual;
        probKinds.push_back(q);
        probs.push_back(msg);
        if (firstProblem && firstProblem->empty()) *firstProblem = msg;
        if (!jsonOut && !quiet && !summaryOnly) printf("[FAIL] %s\n", msg.c_str());
    };
    auto fail = [&](const std::string& msg) { failK("other", "", -1, -1, msg); };
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) {
        failK("dir", dir, -1, -1, "目录不存在: " + dir);
        if (quiet) return 2;
        // ★ 第 563 轮：这条早退以前三个出口各说各话 —— --summary-only 一个字都不打、
        //   --json 没有 summary（违反 §3.7「文本与 JSON 共用一份 summary」）、
        //   文本又没告诉用户参数该指向哪儿。现在三条出口共用同一份 summary。
        const std::string dsum = "包不完整：1 处问题（" + probs[0] + "）";
        if (summaryOnly) { printf("%s\n", dsum.c_str()); return 2; }
        if (jsonOut) {
            printf("{\"dir\": \"%s\", \"ok\": false, \"summary\": \"%s\","
                   " \"problemCount\": 1, \"problems\": [\"%s\"],"
                   " \"problemKinds\": [{\"kind\": \"%s\", \"file\": \"%s\", \"listed\": -1, \"actual\": -1}],"
                   " \"verdict\": 2}\n",
                   JsonEscape(dir).c_str(), JsonEscape(dsum).c_str(), JsonEscape(probs[0]).c_str(),
                   JsonEscape(probKinds[0].kind).c_str(), JsonEscape(probKinds[0].file).c_str());
            return 2;
        }
        printf("包校验: 结论 不通过 — %s\n", dsum.c_str());
        printf("提示: 参数要指向**解压出来的包目录**（含 MANIFEST.txt 那一层），照抄示例：\n");
        printf("  hmds.exe --verify-package .                      （就在解压目录里跑）\n");
        printf("  hmds.exe --verify-package dist\\Y-20261104-win64  （从仓库根跑）\n");
        return 2;
    }
    auto trim = [](const std::string& x) {
        size_t b = 0, e = x.size();
        while (b < e && (unsigned char)x[b] <= (unsigned char)' ') b++;
        while (e > b && (unsigned char)x[e - 1] <= (unsigned char)' ') e--;
        return x.substr(b, e - b);
    };
    const char* kMan = "MANIFEST.txt";
    const std::string manPath = manifestPath.empty() ? (dir + "/" + kMan) : manifestPath;
    // 跳过清单自身时要按**它的文件名**比较（清单可能叫别的名字）
    std::string manBase = manPath;
    { const size_t sl = manBase.find_last_of("\\/");
      if (sl != std::string::npos) manBase = manBase.substr(sl + 1); }
    if (manBase.empty()) manBase = kMan;
    std::string mtxt = ReadWholeFile(manPath, (size_t)1 << 20);
    if (mtxt.empty()) {
        failK("manifest", manPath, -1, -1, "缺清单: " + manPath);
    }
    if (mtxt.size() >= 3 && (u8)mtxt[0] == 0xEF && (u8)mtxt[1] == 0xBB && (u8)mtxt[2] == 0xBF) {
        mtxt = mtxt.substr(3);          // 别人用记事本另存会带 BOM，不该因此判坏
    }
    std::string headVer, headSha, realSha;
    int headRound = -1, headCount = -1;
    std::vector<std::pair<std::string, long long>> listed;
    size_t pos = 0;
    while (pos < mtxt.size()) {
        size_t nl = mtxt.find('\n', pos);
        std::string ln = trim(nl == std::string::npos ? mtxt.substr(pos) : mtxt.substr(pos, nl - pos));
        pos = (nl == std::string::npos) ? mtxt.size() : nl + 1;
        if (ln.empty()) continue;
        if (headVer.empty() && ln.find("包清单") != std::string::npos) {
            // 「HMDS 包清单 1.3.0 (R491)」——版本取最后一个空白后的 token，轮次取 (R 之后的数字
            const size_t lp = ln.find('(');
            const std::string head = trim(lp == std::string::npos ? ln : ln.substr(0, lp));
            const size_t sp = head.find_last_of(" \t");
            headVer = (sp == std::string::npos) ? head : head.substr(sp + 1);
            if (lp != std::string::npos) {
                const size_t rp = ln.find('R', lp);
                if (rp != std::string::npos) headRound = atoi(ln.c_str() + rp + 1);
            }
            continue;
        }
        if (headCount < 0 && ln.find("个文件") != std::string::npos) {
            const size_t dg = ln.find_first_of("0123456789");
            if (dg != std::string::npos) headCount = atoi(ln.c_str() + dg);
            continue;
        }
        if (headSha.empty() && ln.find("sha256") != std::string::npos) {
            const size_t cp = ln.find(':');
            if (cp != std::string::npos) headSha = trim(ln.substr(cp + 1));
            continue;
        }
        // 数据行：「名字（可含空格） + 右对齐大小」——从右边剥数字比找分隔符稳
        size_t e = ln.size(), b = e;
        while (b > 0 && ln[b - 1] >= '0' && ln[b - 1] <= '9') b--;
        if (b == e || b == 0) {
            failK("parse", ln, -1, -1, "清单行无法解析: " + ln);
            continue;
        }
        const std::string nm = trim(ln.substr(0, b));
        if (nm.empty()) {
            failK("parse", ln, -1, -1, "清单行没有文件名: " + ln);
            continue;
        }
        listed.push_back(std::make_pair(nm, (long long)atoll(ln.c_str() + b)));
    }
    // 实际文件（递归，跳过清单自身，路径统一成 a/b 形式）
    std::vector<std::pair<std::string, long long>> actual;
    ec = std::error_code();
    for (std::filesystem::recursive_directory_iterator it(dir, ec), last;
         !ec && it != last; it.increment(ec)) {
        std::error_code e2;
        if (!it->is_regular_file(e2)) continue;
        const std::string rel = std::filesystem::relative(it->path(), dir, e2).generic_string();
        if (e2) { continue; }
        if (rel == manBase) continue;
        const std::string full = dir + "/" + rel;
        const long long sz = (long long)std::filesystem::file_size(full, e2);
        if (e2) { continue; }
        actual.push_back(std::make_pair(rel, sz));
    }
    // ③④ 双向一致 + 大小
    // ★ 第 508 轮：顺手记下每个清单项的结果（JSON 的 files 明细用它）——
    //   "包不对"只是结论，CI 还需要知道"哪个文件、多大、对不对"。
    std::vector<bool> listedOk(listed.size(), false);
    // ★ 第 524 轮：实际字节数（缺失记 -1）—— 只知道「不一致」不够，还要能看「差多少」
    std::vector<long long> listedActual(listed.size(), -1);
    for (size_t i = 0; i < listed.size(); i++) {
        bool found = false;
        for (size_t j = 0; j < actual.size(); j++) {
            if (actual[j].first != listed[i].first) continue;
            found = true;
            listedActual[i] = actual[j].second;
            if (actual[j].second != listed[i].second) {
                failK("size", listed[i].first, listed[i].second, actual[j].second,
                      "大小不符: " + listed[i].first + " 清单 " +
                      std::to_string(listed[i].second) + " 实际 " + std::to_string(actual[j].second));
            } else {
                listedOk[i] = true;
            }
            break;
        }
        if (!found) failK("missing", listed[i].first, listed[i].second, -1, "缺文件: " + listed[i].first);
    }
    // ★ 第 496 轮：程序自己会在包目录里写运行产物（日志 / 崩溃包 / 显示设置备份）。
    //   这些不是「包不完整」，豁免掉；否则用户先自检再校验，必然被自己的日志判红。
    auto isRuntimeArtifact = [](const std::string& rel) {
        if (rel == "emu_log.txt" || rel == "emu_log.prev.txt" || rel == "display.json.bak") return true;
        if (rel.size() > 6 && rel.compare(0, 6, "crash/") == 0) return true;
        return false;
    };
    int artifacts = 0;
    for (size_t j = 0; j < actual.size(); j++) {
        bool inList = false;
        for (size_t i = 0; i < listed.size(); i++) {
            if (listed[i].first == actual[j].first) { inList = true; break; }
        }
        if (inList) continue;
        if (isRuntimeArtifact(actual[j].first)) {
            artifacts++;
            if (strict) failK("artifact", actual[j].first, actual[j].second, actual[j].second,
                              "运行产物（--strict 不放行）: " + actual[j].first);
            continue;
        }
        failK("extra", actual[j].first, -1, actual[j].second, "清单外多余文件: " + actual[j].first);
    }
    // ① 头部版本 / 轮次 / 文件数
    if (headVer.empty()) {
        failK("version", "", -1, -1, "清单头部没有版本号");
    } else if (headVer != HMDS_VERSION) {
        failK("version", "hmds.exe", -1, -1,
              "清单版本 " + headVer + " != 本程序 " + HMDS_VERSION +
              "（包里的 exe 与清单不是同一版）");
    }
    if (headRound != HMDS_ROUND) {
        failK("version", "", -1, -1,
              "清单轮次 R" + std::to_string(headRound) + " != 本程序 R" +
              std::to_string(HMDS_ROUND));
    }
    if (headCount != (int)listed.size()) {
        failK("parse", "MANIFEST.txt", headCount, (long long)listed.size(),
              "清单头部说共 " + std::to_string(headCount) + " 个文件，实际列了 " +
              std::to_string((int)listed.size()) + " 行");
    }
    // ② hmds.exe 的 sha256
    bool shaOk = false;
    std::vector<u8> exeBytes;
    if (!ReadWholeFileBytes((dir + "/hmds.exe").c_str(), exeBytes) || exeBytes.empty()) {
        failK("manifest", "hmds.exe", -1, -1, "读不到 hmds.exe（" + dir + "/hmds.exe）");
    } else {
        realSha = Sha256Hex(exeBytes);
        if (headSha.empty()) {
            failK("hash", "hmds.exe", -1, -1, "清单没写 hmds.exe sha256");
        } else if (realSha != headSha) {
            failK("hash", "hmds.exe", -1, -1, "sha256 不符: 清单 " + headSha + " 实际 " + realSha);
        } else {
            shaOk = true;
            if (!jsonOut && !quiet && !summaryOnly) printf("包校验: hmds.exe sha256=%s 一致\n", realSha.c_str());
        }
    }
    if (quiet) return probs.empty() ? 0 : 2;      // ★ 第 512 轮：doctor 只问结论
    // ★ 第 529 轮：summary —— 一句话结论，日志/邮件里直接可用。
    //   刻意不把 11 条明细塞进去（那是 files[] 的事），只给「结论 + 首个问题」。
    // ★ 第 564 轮：strict 要在 summary 里自报家门 ——
    //   summary 是被贴进日志/邮件的那一句，脱离了 JSON 的 "strict" 字段也得看得出口径。
    const char* modeTag = strict ? "（严格）" : "";
    std::string summary;
    if (probs.empty()) {
        summary = std::string("包完整") + modeTag + "：" + std::to_string((int)listed.size()) + " 个文件与清单一致";
        if (shaOk) summary += "，exe sha256 匹配";
        if (artifacts > 0) summary += "（另有 " + std::to_string(artifacts) + " 个运行产物已豁免）";
    } else {
        summary = std::string("包不完整") + modeTag + "：" + std::to_string((int)probs.size()) + " 处问题（" + probs[0] + "）";
    }
    // ★ 第 541 轮：--summary-only 只吐一行（给脚本：不用再从多行输出里抽取）
    if (summaryOnly) {
        printf("%s\n", summary.c_str());
        return probs.empty() ? 0 : 2;
    }
    if (jsonOut) {
        // ★ 第 569 轮：“manifest” 是条数，看不出用的是哪份清单 —— 补 manifestPath，
        //   与 doctor 的 packageCheck.manifest、--rms-verify 的 dir 同一口径。
        printf("{\"dir\": \"%s\", \"ok\": %s, \"strict\": %s, \"manifest\": %d, \"manifestPath\": \"%s\","
               " \"actual\": %d,"
               " \"artifacts\": %d, \"sha256\": \"%s\", \"sha256Ok\": %s,"
               " \"programVersion\": \"%s\", \"programRound\": %d,"
               " \"manifestVersion\": \"%s\", \"manifestRound\": %d,"
               " \"summary\": \"%s\", \"version\": \"%s\", \"round\": %d,"
               " \"problemCount\": %d, \"problems\": [",
               JsonEscape(dir).c_str(), probs.empty() ? "true" : "false", strict ? "true" : "false",
               (int)listed.size(), JsonEscape(manPath).c_str(), (int)actual.size(), artifacts,
               realSha.c_str(), shaOk ? "true" : "false",
               HMDS_VERSION, HMDS_ROUND,                       // 本程序
               JsonEscape(headVer).c_str(), headRound,          // 清单头部自称
               JsonEscape(summary).c_str(),                     // ★ 第 529 轮：summary（格式串里它在旧键之前）
               JsonEscape(headVer).c_str(), headRound,          // 旧键（保留兼容）
               (int)probs.size());                              // ★ 第 528 轮：problemCount
        for (size_t i = 0; i < probs.size(); i++) {
            printf("%s\"%s\"", i ? ", " : "", JsonEscape(probs[i]).c_str());
        }
        printf("], \"problemKinds\": [");
        for (size_t i = 0; i < probKinds.size(); i++) {
            printf("%s{\"kind\": \"%s\", \"file\": \"%s\", \"listed\": %lld, \"actual\": %lld}",
                   i ? ", " : "", JsonEscape(probKinds[i].kind).c_str(),
                   JsonEscape(probKinds[i].file).c_str(), probKinds[i].listed, probKinds[i].actual);
        }
        printf("], \"files\": [");
        for (size_t i = 0; i < listed.size(); i++) {
            printf("%s{\"name\": \"%s\", \"size\": %lld, \"actual\": %lld, \"ok\": %s}", i ? ", " : "",
                   JsonEscape(listed[i].first).c_str(), listed[i].second, listedActual[i],
                   listedOk[i] ? "true" : "false");
        }
        printf("], \"verdict\": %d}\n", probs.empty() ? 0 : 2);
        return probs.empty() ? 0 : 2;
    }
    printf("包校验%s: 清单 %d 个文件 / 实际 %d 个文件·运行产物 %d 个（%s）\n",
           strict ? "（严格）" : "", (int)listed.size(), (int)actual.size(), artifacts, dir.c_str());
    // ★ 第 536 轮：终端也给一句话结论（与 JSON 的 summary 同一份字符串）。
    //   保留「结论 OK / 不通过」前缀，旧脚本与旧断言照样成立。
    if (probs.empty()) {
        printf("包校验: 结论 OK — %s\n", summary.c_str());
        return 0;
    }
    printf("包校验: 结论 不通过 — %s\n", summary.c_str());
    return 2;
}

// R1620: 诊断用 —— 打印 VDP2 寄存器、VRAM/CRAM 前几个字与非零像素数
int RunSsDumpCli(const char* rom, int frames)
{
    extern SS g_ss;
    std::string err;
    if (!g_ss.LoadROM(rom, err)) { std::printf("ss-dump: %s\n", err.c_str()); return 2; }
    g_ss.Reset();
    for (int i = 0; i < frames; i++) g_ss.RunFrame();
    std::printf("ss-dump rom=%s frames=%d pc=%08X sp=%08X halted=%d\n",
                rom, frames, g_ss.master.pc, g_ss.master.r[15], (int)g_ss.master.halted);
    std::printf("  regs[00]=%04X regs[20]=%04X regs[28]=%04X regs[30]=%04X\n",
                g_ss.vdp2Regs[0x00], g_ss.vdp2Regs[0x20], g_ss.vdp2Regs[0x28], g_ss.vdp2Regs[0x30]);
    std::printf("  vram[0..7]=");
    for (int i = 0; i < 8; i++) std::printf("%02X", g_ss.vdp2Vram[i]);
    std::printf("  vram[20000..07]=");
    for (int i = 0; i < 8; i++) std::printf("%02X", g_ss.vdp2Vram[0x20000 + i]);
    std::printf("  cram[0..5]=");
    for (int i = 0; i < 6; i++) std::printf("%02X", g_ss.vdp2Cram[i]);
    long nz = 0;
    for (int i = 0; i < 320 * 224; i++) if (g_ss.fbSs[i]) nz++;
    std::printf("  fb_nz=%ld\n", nz);
    return 0;
}

// R1625: GE \u547d\u4ee4\u6d41\u56de\u653e \u2014\u2014 \u628a samples/nds-3d-cmd.bin \u76f4\u63a5\u5582\u8fdb GE FIFO
//   \u6587\u4ef6\u683c\u5f0f\uff1au32 n\uff08\u5b57\u6570\uff09+ n \u4e2a u32 \u547d\u4ee4\u5b57\uff08\u5747\u5c0f\u7aef\uff09
int RunNdsGeReplayCli(const char* path, bool flushEach, const char* dump)
{
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) { std::printf("nds-ge-replay: \u6253\u4e0d\u5f00 %s\n", path); return 2; }
    unsigned char hdr[4];
    if (fread(hdr, 1, 4, f) != 4) { std::fclose(f); std::printf("nds-ge-replay: \u5934\u592a\u77ed\n"); return 2; }
    const u32 n = (u32)hdr[0] | ((u32)hdr[1] << 8) | ((u32)hdr[2] << 16) | ((u32)hdr[3] << 24);
    std::vector<u32> words;
    words.reserve(n);
    for (u32 i = 0; i < n; i++) {
        unsigned char b[4];
        if (fread(b, 1, 4, f) != 4) { std::fclose(f); std::printf("nds-ge-replay: \u6570\u636e\u4e0d\u8db3 n=%u\n", n); return 2; }
        words.push_back((u32)b[0] | ((u32)b[1] << 8) | ((u32)b[2] << 16) | ((u32)b[3] << 24));
    }
    std::fclose(f);

    g_nds.Reset();
    for (u32 i = 0; i < words.size(); i++) {
        g_nds.WriteIO(0, 0x04000444u, words[i], 4);
        if (flushEach) g_nds.GeFlushAll();   // R1626: 逐字 flush 实验
    }
    g_nds.GeFlushAll();

    u32 h = 2166136261u;
    int nz = 0, g = 0, r = 0;
    for (int i = 0; i < 256 * 192; i++) {
        const unsigned short v = g_nds.geFrame[i];
        h = (h ^ (u32)v) * 16777619u;
        if (v) nz++;
        if (v == 0x03E0) g++;
        if (v == 0x001F) r++;
    }
    std::printf("nds-ge-replay words=%u mode=%s retained=%d nz=%d green=%d red=%d hash=%08X tris=%d vtx=%d\n",
                n, flushEach ? "each" : "once", (int)g_nds.geRender.retained, nz, g, r, h, g_nds.geTriDrawn, g_nds.geRender.vtxPushed);
    std::printf("nds-ge-replay trace words=%u hash=%08X\n",
                g_nds.geTraceCount, g_nds.geTraceHash);
    if (dump && dump[0]) {
        FILE* df = std::fopen(dump, "wb");
        if (df) { std::fwrite(g_nds.geFrame, 2, 256 * 192, df); std::fclose(df);
                  std::printf("nds-ge-replay dump -> %s\n", dump); }
    }
    return 0;
}

// ==================== ★ 第 272 轮：存档批量导出/导入（zip，STORE 不压缩） ====================
//   导出内容：<rom>.slot1..5.state / .auto.state / <rom>.sav + meta.json（核、ROM、清单）
//   导入：把 zip 里的 .state/.sav 写回当前 ROM 同目录（同名覆盖；先备份旧档为 .bak）
static void ZipPushU16(std::vector<u8>& v, u16 x) { v.push_back((u8)x); v.push_back((u8)(x >> 8)); }
static void ZipPushU32(std::vector<u8>& v, u32 x)
{
    v.push_back((u8)x); v.push_back((u8)(x >> 8)); v.push_back((u8)(x >> 16)); v.push_back((u8)(x >> 24));
}
static u32 ZipCrc32(const std::vector<u8>& d)
{
    u32 crc = 0xFFFFFFFFu;
    for (u8 c : d) {
        crc ^= c;
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (u32)(-(s32)(crc & 1)));
    }
    return crc ^ 0xFFFFFFFFu;
}
static bool ZipWriteStore(const char* path, const std::vector<std::pair<std::string, std::vector<u8>>>& files)
{
    std::vector<u8> out;
    struct Rec { std::string name; u32 crc, size, off; };
    std::vector<Rec> recs;
    for (const auto& f : files) {
        Rec r; r.name = f.first; r.crc = ZipCrc32(f.second); r.size = (u32)f.second.size(); r.off = (u32)out.size();
        recs.push_back(r);
        ZipPushU32(out, 0x04034b50u); ZipPushU16(out, 20); ZipPushU16(out, 0); ZipPushU16(out, 0);
        ZipPushU16(out, 0); ZipPushU16(out, 0);
        ZipPushU32(out, r.crc); ZipPushU32(out, r.size); ZipPushU32(out, r.size);
        ZipPushU16(out, (u16)r.name.size()); ZipPushU16(out, 0);
        out.insert(out.end(), r.name.begin(), r.name.end());
        out.insert(out.end(), f.second.begin(), f.second.end());
    }
    const u32 cdOff = (u32)out.size();
    for (const auto& r : recs) {
        ZipPushU32(out, 0x02014b50u); ZipPushU16(out, 20); ZipPushU16(out, 20); ZipPushU16(out, 0); ZipPushU16(out, 0);
        ZipPushU16(out, 0); ZipPushU16(out, 0);
        ZipPushU32(out, r.crc); ZipPushU32(out, r.size); ZipPushU32(out, r.size);
        ZipPushU16(out, (u16)r.name.size()); ZipPushU16(out, 0); ZipPushU16(out, 0); ZipPushU16(out, 0); ZipPushU16(out, 0);
        ZipPushU32(out, 0); ZipPushU32(out, r.off);
        out.insert(out.end(), r.name.begin(), r.name.end());
    }
    const u32 cdSize = (u32)out.size() - cdOff;
    ZipPushU32(out, 0x06054b50u); ZipPushU16(out, 0); ZipPushU16(out, 0);
    ZipPushU16(out, (u16)recs.size()); ZipPushU16(out, (u16)recs.size());
    ZipPushU32(out, cdSize); ZipPushU32(out, cdOff); ZipPushU16(out, 0);
    FILE* f = FileOpenUTF8(path, "wb");
    if (!f) return false;
    const bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
    fclose(f);
    return ok;
}
int RunSavesTool(bool exportMode, const std::string& path)
{
    SetConsoleOutputCP(CP_UTF8);
    if (g_curRomPath.empty()) {
        ReportError(exportMode ? "导出存档失败" : "导入存档失败", "还没有载入 ROM",
                    "先带一个 ROM 启动（例如 hmds.exe rom/xxx.nds --saves-export out.zip）", false);
        return 2;
    }
    std::string base = g_curRomPath;
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos) base = base.substr(0, dot);
    if (exportMode) {
        std::vector<std::pair<std::string, std::vector<u8>>> files;
        for (int i = 1; i <= kStateSlots; i++) {
            const std::string p2 = StateSlotBase(i);
            std::vector<u8> d;
            if (ReadWholeFileBytes(p2.c_str(), d) && !d.empty()) {
                const size_t sl = p2.find_last_of("\\/");
                files.push_back({ sl == std::string::npos ? p2 : p2.substr(sl + 1), d });
            }
        }
        {
            std::vector<u8> d;
            const std::string ap = base + ".auto.state";
            if (ReadWholeFileBytes(ap.c_str(), d) && !d.empty()) files.push_back({ "auto.state", d });
            std::vector<u8> sv;
            if (ReadWholeFileBytes((base + ".sav").c_str(), sv) && !sv.empty()) files.push_back({ "battery.sav", sv });
        }
        char meta[512];
        snprintf(meta, sizeof(meta),
                 "{\n  \"rom\": \"%s\",\n  \"core\": \"%s\",\n  \"files\": %d,\n  \"by\": \"hmds saves-export (R272)\"\n}\n",
                 g_curRomPath.c_str(), g_core ? g_core->CoreName() : "-", (int)files.size());
        files.push_back({ "meta.json", std::vector<u8>(meta, meta + strlen(meta)) });
        const bool ok = ZipWriteStore(path.c_str(), files);
        LOGI("存档导出: %s（%d 个文件，%s）", path.c_str(), (int)files.size(), ok ? "OK" : "失败");
        printf("存档导出: %s（%d 个文件）%s\n", path.c_str(), (int)files.size(), ok ? "OK" : "失败");
        return ok ? 0 : 2;
    }
    std::vector<u8> z;
    if (!ReadWholeFileBytes(path.c_str(), z) || z.empty()) {
        ReportError("导入存档失败", path.c_str(), "确认 zip 存在且是 --saves-export 导出的包", false);
        return 2;
    }
    ZipArchive za;
    if (!ZipOpen(z.data(), z.size(), za)) {
        ReportError("导入存档失败", "不是合法 zip", "用 --saves-export 重新导出", false);
        return 2;
    }
    int n = 0;
    for (const auto& e : za.entries) {
        const bool isState = e.name.size() > 6 && e.name.compare(e.name.size() - 6, 6, ".state") == 0;
        const bool isSav = e.name.size() > 4 && e.name.compare(e.name.size() - 4, 4, ".sav") == 0;
        if (!isState && !isSav) continue;
        std::vector<u8> data; std::string err;
        if (!ZipExtract(z.data(), z.size(), e, data, &err)) { LOGW("导入: 跳过 %s（%s）", e.name.c_str(), err.c_str()); continue; }
        std::string dst;
        if (isSav) dst = base + ".sav";
        else {
            int slot = 0;
            const size_t p3 = e.name.find("slot");
            if (p3 != std::string::npos && p3 + 4 < e.name.size()) slot = e.name[p3 + 4] - '0';
            dst = (slot >= 1 && slot <= kStateSlots) ? StateSlotBase(slot) : (base + ".auto.state");
        }
        std::vector<u8> old;
        if (ReadWholeFileBytes(dst.c_str(), old) && !old.empty()) {
            FILE* b = FileOpenUTF8((dst + ".bak").c_str(), "wb");
            if (b) { fwrite(old.data(), 1, old.size(), b); fclose(b); }
        }
        FILE* f = FileOpenUTF8(dst.c_str(), "wb");
        if (!f || fwrite(data.data(), 1, data.size(), f) != data.size()) {
            if (f) fclose(f);
            LOGW("导入: 写入失败 %s", dst.c_str());
            continue;
        }
        fclose(f);
        LOGI("导入存档: %s ← %s（%zu 字节）", dst.c_str(), e.name.c_str(), data.size());
        n++;
    }
    printf("存档导入: 写入 %d 个文件\n", n);
    return n > 0 ? 0 : 2;
}
// ==================== ★ 第 273 轮：配置迁移（旧 json → 当前格式） ====================
//   口径：**读一次、写一次**。Load 会把缺失字段留默认、越界值夹紧；Save 按当前格式重写。
//   每个被改写的文件先留一份 .bak；全部只动"已知配置"，不碰存档/ROM/截图。
int RunConfigMigrate()
{
    SetConsoleOutputCP(CP_UTF8);
    struct Item { const char* path; const char* what; };
    const Item items[] = {
        { "display.json", "显示" },
        { "window.json",  "窗口几何" },
        { "keymap.json",  "快捷键" },
        { "i18n.json",    "语言" },
        { "library.json", "游戏库" },
    };
    int migrated = 0, skipped = 0, failed = 0;
    printf("配置迁移（读一次 → 按当前格式重写；原文件留 .bak）\n");
    for (const auto& it : items) {
        if (GetFileAttributesA(it.path) == INVALID_FILE_ATTRIBUTES) { skipped++; continue; }
        bool ok = false;
        if (!strcmp(it.path, "display.json")) {
            DisplayConfig c;
            if (c.Load(it.path)) {
                std::string bak = std::string(it.path) + ".bak";
                CopyFileA(it.path, bak.c_str(), FALSE);
                ok = c.Save(it.path);
                LOGI("迁移: %s（%s）⇒ %s", it.path, it.what, ok ? "已重写" : "写盘失败");
            }
        } else if (!strcmp(it.path, "window.json")) {
            WindowConfig c;
            if (c.Load(it.path)) {
                std::string bak = std::string(it.path) + ".bak";
                CopyFileA(it.path, bak.c_str(), FALSE);
                ok = c.Save(it.path);
                LOGI("迁移: %s（%s）⇒ %s", it.path, it.what, ok ? "已重写" : "写盘失败");
            }
        } else {
            // 其余配置由各自模块的加载器容错；这里只做"能被读出来"的体检
            std::vector<u8> d;
            ok = ReadWholeFileBytes(it.path, d) && !d.empty();
            LOGI("迁移: %s（%s）⇒ %s", it.path, it.what, ok ? "可读（无需改写）" : "读取失败");
        }
        if (ok) migrated++; else failed++;
        printf("  %-14s %s\n", it.path, ok ? "OK" : "失败");
    }
    printf("配置迁移: 处理 %d 个，缺省 %d 个，失败 %d 个\n", migrated, skipped, failed);
    LOGI("配置迁移: 处理 %d / 缺省 %d / 失败 %d", migrated, skipped, failed);
    return failed == 0 ? 0 : 2;
}
// ==================== ★ 第 274 轮：首帧封面批量生成（--cover-scan [帧数]） ====================
//   为什么需要：封面只在"玩过一次"后生成；新机器/新库时游戏库是纯文字。
//   做法：扫 rom/，对每个没有 covers/<名>.bmp 的条目：载核 → 跑 N 帧（默认 180）→ 取屏 0 → 128×96 → 存 BMP。
//   注意：只读 ROM、只写 covers/；已有的封面绝不覆盖。
// ============================================================================
// ★ 第 279 轮：游戏库增量扫描（--library-scan / --library-prune）
//   为什么要它：rom/ 目录经常被用户直接拷进新卡带，主界面若不重扫就"看不见新游戏"。
//   这里把"扫到什么、补了几条、有几条文件已消失"变成可打印、可断言的一行。
// ============================================================================
int RunLibraryScan(bool prune)
{
    SetConsoleOutputCP(CP_UTF8);
    GameLibrary lib;
    lib.Load(GameLibrary::DefaultPath());
    const int before = lib.Size();
    const GameLibrary::ScanStats st = lib.ScanDirEx("rom");
    std::vector<std::string> removed;
    int pruned = 0;
    if (prune) pruned = lib.PruneMissing("rom", &removed);
    if (st.added > 0 || pruned > 0) lib.Save(GameLibrary::DefaultPath());
    printf("游戏库扫描: 卡带 %d / 新增 %d / 消失 %d / 清理 %d / 条目 %d→%d\n",
           st.scanned, st.added, st.missing, pruned, before, lib.Size());
    for (const std::string& r : removed) printf("  已清理: %s\n", r.c_str());
    LOGI("游戏库: 扫描 rom/ ⇒ 卡带 %d 新增 %d 消失 %d 清理 %d（条目 %d→%d）",
         st.scanned, st.added, st.missing, pruned, before, lib.Size());
    return st.dirMissing ? 1 : 0;
}
int RunCoverScan(int frames)
{
    SetConsoleOutputCP(CP_UTF8);
    if (frames < 1) frames = 1;
    if (frames > 3600) frames = 3600;
    GameLibrary lib;
    lib.Load(GameLibrary::DefaultPath());
    lib.ScanDir("rom");
    CreateDirectoryA("covers", nullptr);
    int made = 0, skipped = 0, failed = 0;
    printf("封面扫描（每条跑 %d 帧）\n", frames);
    for (const auto& e : lib.Entries()) {
        const std::string cp = CoverPathFor(e.path);
        if (FileExistsUTF8(cp.c_str())) { skipped++; continue; }   // ★ 中文路径不能用 GetFileAttributesA
        IEmulatorCore* c = CreateCoreForPath(e.path);
        std::string err;
        if (!c || !c->LoadROM(e.path, err)) { failed++; LOGW("封面: 载入失败 %s（%s）", e.path.c_str(), err.c_str()); continue; }
        c->Reset();
        InputState in;
        for (int k = 0; k < frames; k++) { c->SetInput(in); c->RunFrame(); }
        const int W = c->ScreenWidth(), H = c->ScreenHeight();
        const u16* src = c->GetScreen(0);
        if (!src || W <= 0 || H <= 0) { failed++; continue; }
        const int TW = 128, TH = 96;
        std::vector<uint8_t> buf((size_t)TW * TH * 4, 0);
        for (int y = 0; y < TH; y++) {
            for (int x = 0; x < TW; x++) {
                const u16 px = src[(size_t)(y * H / TH) * W + (x * W / TW)];
                const u32 r5 = (px >> 11) & 31, g6 = (px >> 5) & 63, b5 = px & 31;
                uint8_t* q = &buf[((size_t)y * TW + x) * 4];
                q[0] = (uint8_t)(b5 * 255 / 31); q[1] = (uint8_t)(g6 * 255 / 63);
                q[2] = (uint8_t)(r5 * 255 / 31); q[3] = 255;
            }
        }
        if (SaveBmp32(cp.c_str(), buf.data(), TW, TH, true)) {
            made++;
            printf("  %-28s → %s\n", e.title.c_str(), cp.c_str());
            LOGI("封面: 生成 %s（核 %s，%d 帧）", cp.c_str(), c->CoreName(), frames);
        } else failed++;
    }
    printf("封面扫描: 新生成 %d，已有 %d，失败 %d\n", made, skipped, failed);
    LOGI("封面扫描: 新生成 %d / 已有 %d / 失败 %d", made, skipped, failed);
    return failed == 0 ? 0 : 2;
}
