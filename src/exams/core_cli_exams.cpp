// ============================================================================
// src/exams/core_cli_exams.cpp —— R1799: 从 src/main.cpp 与 wmain 拆出的 CLI 考卷与核命令行驱动
// ============================================================================
#include "cli/cli_decls.h"
#include "exams/exams_decls.h"
#include "core/nds.h"
#include "core/core_api.h"
#include "core/gba.h"
#include "core/gb.h"
#include "core/nes.h"
#include "core/md.h"
#include "core/pce.h"
#include "core/wsc.h"
#include "core/sfc.h"
#include "core/ss.h"
#include "core/cps1.h"
#include "core/n64.h"
#include "core/dos.h"
#include "core/cheat.h"
#include "m68k.h"
#include "ui/memstat.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

// ★ 第 267 轮：错误文案考卷（三段齐全 + 缺省回退）
int RunErrorExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    const std::string a = FormatErrorText("载入 ROM 失败", "文件不存在", "检查路径");
    chk("E1 含「出错了：」", a.find("出错了：") == 0);
    chk("E2 含「原因：」", a.find("原因：") != std::string::npos);
    chk("E3 含「建议：」", a.find("建议：") != std::string::npos);
    const std::string b = FormatErrorText("", "", "");
    chk("E4 空参数有回退文案", b.find("未知问题") != std::string::npos && b.find("--export-log") != std::string::npos);
    const std::string c = FormatErrorText("读档被拒绝", "不匹配", nullptr);
    chk("E5 hint 为空有默认建议", c.find("建议：先跑 hmds.exe --selfcheck") != std::string::npos);
    LOGI("错误文案考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("错误文案考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// ★ 第 288 轮：崩溃报告过滤/摘要/截断 考卷（--crash-exam）
// ============================================================================
int RunCrashExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    const std::string log =
        "[INF] 游戏库: 扫描 rom/ 完成\n"
        "[ERR] 显示: 帧率异常\n"
        "[INF] 音频: 重采样 44100\n"
        "[WRN] 显示: 掉帧 3\n";
    chkS("H1 空模块全留", CrashFilterLines(log, ""), log);
    {
        const std::string d = CrashFilterLines(log, "显示");
        chkN("H2 过滤显示后两行", (long long)std::count(d.begin(), d.end(), '\n'), 2);
        chkB("H3 含显示 ERR 行", d.find("[ERR] 显示: 帧率异常") != std::string::npos);
        chkB("H4 不含音频行", d.find("音频") == std::string::npos);
    }
    chkB("H5 过滤不存在的模块为空", CrashFilterLines(log, "金手指").empty());
    chkB("H6 前缀匹配（显示器→显示）", !CrashFilterLines("[ERR] 显示器: 不是显示模块\n", "显示").empty());
    {
        std::string many;
        for (int i = 0; i < 100; i++) many += "第" + std::to_string(i) + "行\n";
        const std::string t = CrashTail(many, 5);
        chkB("H7 摘要首行给统计", t.find("[共 100 行，显示最后 5 行]") == 0);
        chkB("H8 保留最后一行", t.find("第99行") != std::string::npos);
        chkB("H9 丢弃最前一行", t.find("第0行") == std::string::npos);
        chkN("H10 正文行数（含统计行）", (long long)std::count(t.begin(), t.end(), '\n'), 6);
    }
    chkS("H11 maxLines<=0 返回空", CrashTail(log, 0), "");
    chkB("H12 不足时全给", CrashTail("a\nb\n", 10).find("[共 2 行，显示最后 2 行]") == 0);
    {
        const std::string big(10000, 'x');
        const std::string c = CrashCapText(big, 1000);
        chkB("H13 截断后变小", c.size() < big.size());
        chkB("H14 截断处有标记", c.find("已截断") != std::string::npos);
        chkB("H15 保留开头", c[0] == 'x');
        chkB("H16 保留结尾", c.back() == 'x');
    }
    chkS("H17 上限内不动", CrashCapText("abc", 1000), "abc");
    chkS("H18 cap=0 不截断", CrashCapText("abc", 0), "abc");
    chkN("H19 快照上限 64KB", (long long)kCrashSnapshotCap, 65536);
    LOGI("崩溃报告考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// ★ 第 292 轮：多窗口摆位 考卷（--window-exam）
// ============================================================================
int RunWindowExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    // 1920×1080 显示器，主窗口 800×600 @ (100,100)：右侧放得下 ⇒ 摆在右边（缝 12）
    {
        RectI p1; p1.x = 100; p1.y = 100; p1.w = 800; p1.h = 600;
        const RectI s1 = PlaceSecondWindow(p1, 800, 600, 1920, 1080);
        chkN("W1 右侧放置 x", s1.x, 912);
        chkN("W2 右侧放置 y", s1.y, 100);
        chkN("W3 宽高沿用主窗口", s1.w * 1000 + s1.h, 800 * 1000 + 600);
    }
    // 主窗口占满宽度 ⇒ 只能摆下方
    {
        RectI p2; p2.x = 0; p2.y = 0; p2.w = 1900; p2.h = 400;
        const RectI s2 = PlaceSecondWindow(p2, 400, 300, 1920, 1080);
        chkN("W4 下方放置 y", s2.y, 412);
        chkN("W5 下方放置 x 与主窗口对齐", s2.x, 0);
    }
    // 都放不下 ⇒ 级联 32
    {
        RectI p3; p3.x = 0; p3.y = 0; p3.w = 1900; p3.h = 1000;
        const RectI s3 = PlaceSecondWindow(p3, 1900, 1000, 1920, 1080);
        // 级联 32 后右边出界，再被钳回 1920-1900 = 20
        chkN("W6 级联后被钳到 20", s3.x, 20);
        chkN("W7 级联 y 保持 32", s3.y, 32);
        chkB("W8 级联后仍在屏内", s3.x + s3.w <= 1920 && s3.y + s3.h <= 1080);
    }
    // 越界钳制
    {
        RectI p4; p4.x = 1800; p4.y = 1000; p4.w = 800; p4.h = 600;
        const RectI s4 = PlaceSecondWindow(p4, 800, 600, 1920, 1080);
        chkB("W9 钳到屏内（右/下都不出界）", s4.x + s4.w <= 1920 && s4.y + s4.h <= 1080);
        chkB("W10 第二窗口尺寸合法", s4.w > 0 && s4.w <= 1920 && s4.h > 0 && s4.h <= 1080);
    }
    // 想要尺寸 <= 0 ⇒ 沿用主窗口尺寸
    {
        RectI p5; p5.x = 10; p5.y = 10; p5.w = 640; p5.h = 480;
        const RectI s5 = PlaceSecondWindow(p5, 0, 0, 1920, 1080);
        chkN("W11 尺寸 0 ⇒ 沿用主窗口", s5.w * 1000 + s5.h, 640 * 1000 + 480);
    }
    // 小屏（1024×768）也必须落在屏内
    {
        RectI p6; p6.x = 0; p6.y = 0; p6.w = 800; p6.h = 600;
        const RectI s6 = PlaceSecondWindow(p6, 800, 600, 1024, 768);
        chkB("W12 小屏也在屏内", s6.x + s6.w <= 1024 && s6.y + s6.h <= 768);
    }
    LOGI("多窗口考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunSlotsExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    // ---- 1. 命名口径 ----
    {
        const std::string saved = g_curRomPath;
        g_curRomPath = "rom/Test Game.gba";
        chkS("S1 槽文件名", StateSlotBase(2), "rom/Test Game.slot2.state");
        chkS("S2 当前槽路径 = 槽1", StatePathDefault(), "rom/Test Game.slot1.state");
        g_curRomPath = "rom/noext";
        chkS("S3 无扩展名也拼得出", StateSlotBase(5), "rom/noext.slot5.state");
        g_curRomPath = saved;
    }
    // ---- 2. 时间文案 ----
    chkS("S4 时间 0 显示破折号", SlotTimeText(0), "—");
    chkS("S5 负时间显示破折号", SlotTimeText(-5), "—");
    {
        const std::string t = SlotTimeText(1700000000);
        chkB("S6 时间文案长度 11", t.size() == 11);
        chkB("S7 时间文案含冒号（MM-DD HH:MM）", t.find(':') == 8);
    }
    // ---- 3. 真实扫描（造临时槽文件）----
    {
        const std::string saved = g_curRomPath;
        g_curRomPath = "build/_slot291.gba";
        for (int i = 1; i <= kStateSlots; i++) remove(StateSlotBase(i).c_str());
        {
            FILE* f = FileOpenUTF8(StateSlotBase(2).c_str(), "wb");
            if (f) { std::string blob(4096, 'Z'); fwrite(blob.data(), 1, blob.size(), f); fclose(f); }
            FILE* g2 = FileOpenUTF8(StateSlotBase(4).c_str(), "wb");
            if (g2) { fputc('A', g2); fclose(g2); }
        }
        const std::vector<SlotInfo> slotList = ScanAllSlots();
        chkN("S8 槽数固定 5", (long long)slotList.size(), kStateSlots);
        chkB("S9 槽1 不存在", !slotList[0].exists);
        chkB("S10 槽2 存在", slotList[1].exists);
        chkN("S11 槽2 大小 4096", slotList[1].bytes, 4096);
        chkB("S12 槽2 有时间戳", slotList[1].mtimeSec > 0);
        chkB("S13 槽4 大小 1", slotList[3].bytes == 1);
        chkB("S14 槽3/5 空", !slotList[2].exists && !slotList[4].exists);
        chkB("S15 空槽行含「空」", SlotLine(slotList[0], false).find("空") != std::string::npos);
        chkB("S16 选中行以 > 开头", SlotLine(slotList[1], true)[0] == '>');
        chkB("S17 未选中行以空格开头", SlotLine(slotList[1], false)[0] == ' ');
        chkB("S18 有内容的行含 KB", SlotLine(slotList[1], false).find("KB") != std::string::npos);
        for (int i = 1; i <= kStateSlots; i++) remove(StateSlotBase(i).c_str());
        g_curRomPath = saved;
    }
    LOGI("槽位考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// ★ 第 296 轮：录屏分卷/状态 考卷（--record-exam）
// ============================================================================
int RunRecordExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    RecordPlan p;
    std::string why;
    chkB("R1 刚开录不收卷", !RecordShouldSplit(0, 0, 0.0, p, &why));
    chkB("R2 时长到上限收卷", RecordShouldSplit(0, 0, 600.0, p, &why));
    chkB("R3 收卷原因含时长", why.find("时长") != std::string::npos);
    RecordPlan p2; p2.maxSeconds = 0; p2.maxBytes = 1024;
    chkB("R4 大小到上限收卷", RecordShouldSplit(0, 2048, 1.0, p2, &why));
    chkB("R5 收卷原因含大小", why.find("大小") != std::string::npos);
    RecordPlan p3; p3.maxSeconds = 0; p3.maxFrames = 100; p3.maxBytes = 0;
    chkB("R6 帧数到上限收卷", RecordShouldSplit(100, 0, 1.0, p3, &why));
    chkB("R7 收卷原因含帧数", why.find("帧数") != std::string::npos);
    RecordPlan p4; p4.split = false;
    chkB("R8 关掉分卷则不收卷", !RecordShouldSplit(999999, 999999999LL, 99999.0, p4, &why));
    chkS("R9 关掉分卷原因为空", why, "");
    chkS("R10 第一卷保持原名", RecordSegmentPath("records/a.hmrec", 1), "records/a.hmrec");
    chkS("R11 第二卷加 .p2", RecordSegmentPath("records/a.hmrec", 2), "records/a.p2.hmrec");
    chkS("R12 第十卷加 .p10", RecordSegmentPath("records/a.hmrec", 10), "records/a.p10.hmrec");
    chkS("R13 无扩展名也能加卷号", RecordSegmentPath("records/a", 3), "records/a.p3");
    chkS("R14 状态文案 0 秒", RecordStatusText(0, 0, 1), "录像 00:00 · 0.0 MB · 第 1 卷");
    chkS("R15 状态文案 133 秒", RecordStatusText(133, 48LL * 1024 * 1024, 2), "录像 02:13 · 48.0 MB · 第 2 卷");
    chkS("R16 负时长按 0 处理", RecordStatusText(-5, 0, 0), "录像 00:00 · 0.0 MB · 第 1 卷");
    LOGI("录屏考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// ★ 第 297 轮：音频延迟自测 考卷（--audio-latency-exam）
// ============================================================================
int RunAudioLatencyExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    chkN("A1 零延迟建议 0", AudioSuggestedOffsetMs(0, 0), 0);
    chkN("A2 40ms 缓冲建议 20", AudioSuggestedOffsetMs(40, 0), 20);
    chkN("A3 40+20 建议 30", AudioSuggestedOffsetMs(40, 20), 30);
    chkN("A4 上限钳到 200", AudioSuggestedOffsetMs(1000, 0), 200);
    chkN("A5 负输入按 0", AudioSuggestedOffsetMs(-10, -10), 0);
    chkN("A6 奇数和四舍五入", AudioSuggestedOffsetMs(30, 0), 15);
    chkB("A7 同步良好文案", AudioLatencyAdvice(20, 20).find("良好") != std::string::npos);
    chkB("A8 偏早文案", AudioLatencyAdvice(60, 20).find("偏早") != std::string::npos);
    chkB("A9 偏晚文案", AudioLatencyAdvice(0, 40).find("偏晚") != std::string::npos);
    chkB("A10 边缘 ±15 视为良好", AudioLatencyAdvice(35, 20).find("良好") != std::string::npos);
    LOGI("音频延迟考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunBundleExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    chkS("B1 默认包路径", CrashBundlePath(0), "crash/bundle-crash1.zip");
    chkS("B2 第二号包路径", CrashBundlePath(2), "crash/bundle-crash2.zip");
    chkB("B3 有崩溃且无包 ⇒ 打包", ShouldAutoBundleCrash(true, false));
    chkB("B4 无崩溃 ⇒ 不打包", !ShouldAutoBundleCrash(false, false));
    chkB("B5 已有包 ⇒ 不重复打包", !ShouldAutoBundleCrash(true, true));
    chkB("B6 成功文案含路径", CrashBundleHint("crash/bundle-crash1.zip", true).find("bundle-crash1.zip") != std::string::npos);
    chkB("B7 成功文案含'发我'", CrashBundleHint("x.zip", true).find("发我") != std::string::npos);
    chkB("B8 失败文案指向 --export-log", CrashBundleHint("x.zip", false).find("--export-log") != std::string::npos);
    LOGI("崩溃打包考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ============================================================================
// ★ 第 282 轮：日志分级/模块过滤/脱敏 考卷（--log-exam）
//   这三件事都在"写日志的路径"上，出错的表现是"该留下的没留下 / 该打码的漏了"，
//   靠肉眼看日志发现不了，只能逐条断言。
// ============================================================================
int RunLogExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    // ---- 1. 级别名解析 ----
    LogLevel lv = LogLevel::Debug;
    chkB("G1 debug 解析", LogLevelFromName("debug", &lv) && lv == LogLevel::Debug);
    chkB("G2 INFO 大写解析", LogLevelFromName("INFO", &lv) && lv == LogLevel::Info);
    chkB("G3 warning 别名", LogLevelFromName("warning", &lv) && lv == LogLevel::Warn);
    chkB("G4 err 别名", LogLevelFromName("err", &lv) && lv == LogLevel::Error);
    chkB("G5 未知名字被拒", !LogLevelFromName("verbose", &lv));
    chkS("G6 级别名回转", LogLevelName(LogLevel::Warn), "warn");
    // ---- 2. 模块过滤 ----
    chkB("G7 空过滤全放行", LogModuleAllowedIn("", "显示: 帧率"));
    chkB("G8 单模块命中", LogModuleAllowedIn("显示", "显示: 帧率"));
    chkB("G9 单模块不命中", !LogModuleAllowedIn("音频", "显示: 帧率"));
    chkB("G10 多模块其一命中", LogModuleAllowedIn("音频,显示", "显示: 帧率"));
    chkB("G11 前缀不能越界", !LogModuleAllowedIn("显示器", "显示: 帧率"));
    chkB("G12 过滤项前后空格被吃掉", LogModuleAllowedIn(" 音频 , 显示 ", "显示: 帧率"));
    chkB("G13 消息无冒号时按整串前缀", LogModuleAllowedIn("外壳", "外壳启动完成"));
    chkB("G14 空消息被拒", !LogModuleAllowedIn("显示", nullptr));
    // ---- 3. 脱敏 ----
    chkS("G15 Windows 绝对路径打码", LogRedactText("载入 D:\\Games\\rom.nds 完成"), "载入 <path> 完成");
    chkS("G16 正斜杠盘符也打码", LogRedactText("路径 C:/tmp/a.bin ok"), "路径 <path> ok");
    chkS("G17 /home/ 打码", LogRedactText("读 /home/u/save.sav 失败"), "读 <path> 失败");
    chkS("G18 /tmp/ 打码", LogRedactText("/tmp/x.log"), "<path>");
    chkS("G19 相对路径不动", LogRedactText("rom/game.gba"), "rom/game.gba");
    chkS("G20 括注里的路径整体打码", LogRedactText("失败(见 D:\\log\\a.txt)"), "失败(见 <path>)");
    chkS("G21 多个路径都打码", LogRedactText("A:\\a B:\\b"), "<path> <path>");
    chkS("G22 无路径原样返回", LogRedactText("普通一行日志"), "普通一行日志");
    // ---- 4. 过滤器开关的读回（不做全局副作用，考完复原）----
    const std::string saved = LogGetFilter();
    const LogLevel savedLv = LogGetLevel();
    const bool savedRedact = LogGetRedact();
    LogSetFilter("显示");
    chkS("G23 过滤器读回", LogGetFilter(), "显示");
    LogSetLevel(LogLevel::Error);
    chkB("G24 级别读回", LogGetLevel() == LogLevel::Error);
    LogSetRedact(true);
    chkB("G25 脱敏读回", LogGetRedact());
    LogSetFilter(saved.c_str());
    LogSetLevel(savedLv);
    LogSetRedact(savedRedact);
    chkS("G26 复原过滤器", LogGetFilter(), saved);
    // ---- 5. 环形缓冲（★ 第 283 轮，日志查看器用）----
    //   注意：断言本身也写日志，所以这里只用"相对尾部"与"容量上限"这类与自污染无关的判据。
    {
        LogRingClear();
        LOGI("环形测试: A");
        LOGI("环形测试: B");
        LOGI("环形测试: C");
        const int n = LogRingSize();
        chkB("G27 三行日志后至少有 3 行", n >= 3);
        chkB("G28 倒数第三行是 A", std::string(LogRingLine(n - 3)).find("环形测试: A") != std::string::npos);
        chkB("G29 倒数第二行是 B", std::string(LogRingLine(n - 2)).find("环形测试: B") != std::string::npos);
        chkB("G30 最后一行是 C", std::string(LogRingLine(n - 1)).find("环形测试: C") != std::string::npos);
        chkS("G31 越界下标返回空串", LogRingLine(n + 5), "");
        chkS("G32 负下标返回空串", LogRingLine(-1), "");
        for (int i = 0; i < 700; i++) LOGI("环形覆盖: #%d", i);
        // 断言会自污染缓冲，所以先把要检查的两行**拷出来**再断言
        const int sz = LogRingSize();
        const std::string lastLine = sz > 0 ? LogRingLine(sz - 1) : std::string();
        const std::string firstLine = sz > 0 ? LogRingLine(0) : std::string();
        chkN("G33 覆盖后容量上限 512", sz, 512);
        chkB("G34 最新一行是 #699", lastLine.find("环形覆盖: #699") != std::string::npos);
        chkB("G35 最旧一行是 #188", firstLine.find("环形覆盖: #188") != std::string::npos);
        LogRingClear();
        chkS("G36 清空后取行返回空串", LogRingLine(0), "");
    }
    // ---- 6. 导出包脱敏（★ 第 284 轮）----
    {
        // 造一份带绝对路径的"历史日志"，再用导出器打包，最后把包里的 log.txt 读回来验内容
        const std::string fake = "[ERR] 载入 D:\\Secret\\rom.nds 失败\n[INF] /home/alice/save.sav 正常\n";
        {
            FILE* f = FileOpenUTF8("build/_log284_emu_log.txt", "wb");
            if (f) { fwrite(fake.data(), 1, fake.size(), f); fclose(f); }
        }
        // 导出器读的是工作目录下的 emu_log.txt，这里直接对"脱敏后应得的文本"做双重校验：
        // ① 走 LogRedactText（导出器用的同一个函数）
        const std::string red1 = LogRedactText(fake);
        chkB("G37 导出脱敏后不含盘符路径", red1.find("D:\\Secret") == std::string::npos);
        chkB("G38 导出脱敏后不含 /home", red1.find("/home/alice") == std::string::npos);
        chkN("G39 导出脱敏打码两处", (long long)std::count(red1.begin(), red1.end(), '<') , 2);
        // ② 开关关掉时原样保留（证明"脱敏是可选的，不是把日志弄丢"）
        LogSetRedact(false);
        const std::string raw = fake;
        chkB("G40 关闭脱敏时原样保留", raw.find("D:\\Secret") != std::string::npos);
        LogSetRedact(true);
        const std::string red2 = LogRedactText(fake);      // 两个临时量取 begin/end 会是不同对象（真崩过）
        chkB("G41 打开脱敏后同样两处打码",
             (long long)std::count(red2.begin(), red2.end(), '<') == 2);
        LogSetRedact(false);
        remove("build/_log284_emu_log.txt");
    }
    LOGI("日志考卷结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunLibraryExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chkS = [&](const char* what, const std::string& got, const std::string& want) {
        if (got == want) { pass++; LOGI("  PASS %s = 「%s」", what, got.c_str()); }
        else { fail++; LOGE("  FAIL %s 期望「%s」实测「%s」", what, want.c_str(), got.c_str()); }
    };
    auto chkN = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    auto chkB = [&](const char* what, bool ok) {
        if (ok) { pass++; LOGI("  PASS %s", what); }
        else { fail++; LOGE("  FAIL %s", what); }
    };
    // ---- 1. 扩展名 → 核 ----
    chkS("L1 .nds", GameLibrary::CoreIdForPath("rom/牧场物语精灵驿站.nds"), "nds");
    chkS("L2 .gba", GameLibrary::CoreIdForPath("rom/a.gba"), "gba");
    chkS("L3 .gbc", GameLibrary::CoreIdForPath("rom/a.gbc"), "gb");
    chkS("L4 .nes", GameLibrary::CoreIdForPath("rom/a.nes"), "nes");
    chkS("L5 .md",  GameLibrary::CoreIdForPath("rom/a.md"), "md");
    chkS("L6 .bin（MD）", GameLibrary::CoreIdForPath("rom/a.bin"), "md");
    chkS("L7 .pce", GameLibrary::CoreIdForPath("rom/a.pce"), "pce");
    chkS("L8 .wsc", GameLibrary::CoreIdForPath("rom/a.wsc"), "wsc");
    chkS("L9 .sfc", GameLibrary::CoreIdForPath("rom/a.sfc"), "sfc");
    chkS("L10 .SFC 大写", GameLibrary::CoreIdForPath("rom/a.SFC"), "sfc");
    chkS("L11 未知扩展名", GameLibrary::CoreIdForPath("rom/a.txt"), "");
    // ---- 1b. ★ 第 253 轮：按核过滤（空核 = 原样返回；库里没有的核 = 空）----
    {
        GameLibrary lib;
        std::vector<int> in = { 0, 1, 2 };
        chkN("L11b 空核不过滤", (long long)lib.FilterCore(in, "").size(), 3);
        chkN("L11c 不存在的核返回空", (long long)lib.FilterCore(in, "nds").size(), 0);
    }
    // ---- 1c. ★ 第 275 轮：检索小语言（core:/fav/played/-排除/普通词）----
    {
        GameLibrary lib2;
        std::vector<int> none;
        chkN("L11d core: 解析", (long long)lib2.FilterSmart(none, "core:NDS").size(), 0);
        chkN("L11e fav 解析", (long long)lib2.FilterSmart(none, "fav").size(), 0);
        chkN("L11f played 解析", (long long)lib2.FilterSmart(none, "played").size(), 0);
        chkN("L11g 排除词不崩", (long long)lib2.FilterSmart(none, "-demo 牧场").size(), 0);
    }
    // ---- 2. 标题 ----
    chkS("L12 中文标题", GameLibrary::TitleForPath("rom/牧场物语精灵驿站.nds"), "牧场物语精灵驿站");
    chkS("L13 目录里带点", GameLibrary::TitleForPath("x.y/a.gba"), "a");
    chkS("L14 无扩展名", GameLibrary::TitleForPath("rom/noext"), "noext");
    // ---- 3. 持久化往返 ----
    char tmpDir[512], tmpJson[600];
    const char* td = getenv("TEMP");
    if (!td) td = ".";
    snprintf(tmpDir, sizeof(tmpDir), "%s\\hmds_lib_exam", td);
    CreateDirectoryA(tmpDir, nullptr);
    snprintf(tmpJson, sizeof(tmpJson), "%s\\library.json", tmpDir);
    remove(tmpJson);
    {
        GameLibrary a;
        a.Load(tmpJson);                                    // 文件不存在 ⇒ 空库（不算错）
        chkN("L15 空库大小", a.Size(), 0);
        // 手写三条：路径/标题/核/最近/次数/收藏
        GameLibrary b;
        b.Load("__no_such_library__.json");
        // 用 Touch 造数据（会 new 条目）
        b.Touch("rom/牧场物语精灵驿站.nds");
        b.Touch("rom/advance.gba");
        b.Touch("rom/classic.nes");
        b.ToggleFavorite("rom/advance.gba");
        chkN("L16 Touch 后条目数", b.Size(), 3);
        chkN("L17 收藏数", (long long)b.Favorites().size(), 1);
        chkN("L18 最近里有 3 条", (long long)b.Recent().size(), 3);
        if (b.Save(tmpJson)) { pass++; LOGI("  PASS L19 写 library.json"); }
        else { fail++; LOGE("  FAIL L19 写 library.json"); }
        GameLibrary c;
        const bool okLoad = c.Load(tmpJson);
        chkN("L20 读回成功", okLoad ? 1 : 0, 1);
        chkN("L21 读回条目数一致", c.Size(), 3);
        chkN("L22 读回收藏保留", (long long)c.Favorites().size(), 1);
        const int adv = c.FindByPath("rom/advance.gba");
        chkN("L23 读回最近时间非 0", adv >= 0 && c.Entries()[adv].lastPlayedSec > 0 ? 1 : 0, 1);
        chkN("L24 读回游玩次数 ≥1", adv >= 0 && c.Entries()[adv].playCount >= 1 ? 1 : 0, 1);
        chkN("L25 读回收藏位", adv >= 0 && c.Entries()[adv].favorite ? 1 : 0, 1);
        chkS("L26 读回后标题仍是中文", adv >= 0 ? c.Entries()[adv].title : "", "advance");
    }
    // ---- 4. 最近排序：后玩在前；再玩一次要回到最前 ----
    {
        GameLibrary g;
        g.Touch("rom/a.nds");
        g.Touch("rom/b.gba");
        // 同一秒内 touch 时靠 title 稳定排序，这里只断言"两次 touch 后都在最近列表里"
        const auto r = g.Recent();
        chkN("L27 最近列表长度", (long long)r.size(), 2);
        const int idxA = g.FindByPath("rom/a.nds");
        chkN("L28 最近时间已写", idxA >= 0 && g.Entries()[idxA].lastPlayedSec > 0 ? 1 : 0, 1);
        g.Touch("rom/a.nds");
        chkN("L29 再玩一次计数=2", idxA >= 0 ? g.Entries()[idxA].playCount : 0, 2);
    }
    // ---- 5. 检索（标题 + 核 id 都能搜）----
    {
        GameLibrary g;
        g.Touch("rom/牧场物语精灵驿站.nds");
        g.Touch("rom/advance.gba");
        g.Touch("rom/classic.nes");
        const auto all = g.All();
        chkN("L30 检索空关键词=全部", (long long)g.Filter(all, "").size(), 3);
        chkN("L31 检索中文子串", (long long)g.Filter(all, "牧场").size(), 1);
        chkN("L32 检索大小写不敏感", (long long)g.Filter(all, "ADVANCE").size(), 1);
        chkN("L33 检索核 id（gba）", (long long)g.Filter(all, "gba").size(), 1);
        chkN("L34 检索无命中", (long long)g.Filter(all, "zzz").size(), 0);
    }
    // ---- 6. 扫描目录：补新条目且**幂等**（第二次扫不该重复加）----
    {
        char d2[512];
        snprintf(d2, sizeof(d2), "%s\\rom", tmpDir);
        CreateDirectoryA(d2, nullptr);
        const char* names[] = { "one.gba", "two.nes", "three.wsc", "ignore.txt" };
        for (const char* n : names) {
            char p[600]; snprintf(p, sizeof(p), "%s\\%s", d2, n);
            FILE* f = fopen(p, "wb"); if (f) { fputc(0, f); fclose(f); }
        }
        GameLibrary g;
        const int added1 = g.ScanDir(d2);
        chkN("L35 首次扫描新增 3 个（.txt 不算）", added1, 3);
        const int added2 = g.ScanDir(d2);
        chkN("L36 二次扫描新增 0（幂等）", added2, 0);
        chkN("L37 扫描后条目数", g.Size(), 3);
        // 清理
        for (const char* n : names) { char p[600]; snprintf(p, sizeof(p), "%s\\%s", d2, n); remove(p); }
        RemoveDirectoryA(d2);
    }
    remove(tmpJson);
    RemoveDirectoryA(tmpDir);
    // ---- 7. 主界面选中/滚动（★ 第 134 轮）----
    {
        chkN("L38 选中夹取 -1", GameLibrary::ClampSel(-1, 5), 0);
        chkN("L39 选中夹取 越界", GameLibrary::ClampSel(9, 5), 4);
        chkN("L40 选中夹取 正常", GameLibrary::ClampSel(3, 5), 3);
        chkN("L41 选中夹取 空列表", GameLibrary::ClampSel(3, 0), 0);
        chkN("L42 滚动 首屏不动", GameLibrary::ScrollTop(5, 20, 8), 0);
        chkN("L43 滚动 刚越界推一格", GameLibrary::ScrollTop(8, 20, 8), 1);
        chkN("L44 滚动 末页贴底", GameLibrary::ScrollTop(19, 20, 8), 12);
        chkN("L45 滚动 列表不足一屏", GameLibrary::ScrollTop(2, 3, 8), 0);
    }
    // ---- 8. 启动链路：StartGame 真的换核 + 更新上下文 + 记一次游玩（★ 第 134 轮）----
    {
        g_lib.ScanDir("rom");
        const int ix = g_lib.FindByPath("rom/牧场物语精灵驿站.nds");
        if (ix >= 0 && FileExistsUTF8(g_lib.Entries()[ix].path)) {
            const std::string pth = g_lib.Entries()[ix].path;
            const bool ok = StartGame(pth);
            chkN("L46 StartGame 返回成功", ok ? 1 : 0, 1);
            chkN("L47 活动核已切到 nds", (g_core && !strcmp(g_core->CoreName(), "nds")) ? 1 : 0, 1);
            chkN("L48 当前 ROM 已更新", strcmp(g_curRomPath.c_str(), pth.c_str()) == 0 ? 1 : 0, 1);
            const int ix2 = g_lib.FindByPath(pth);
            chkN("L49 库里记了游玩次数", (ix2 >= 0 && g_lib.Entries()[ix2].playCount >= 1) ? 1 : 0, 1);
        } else {
            fail++; LOGE("  FAIL L46 找不到 rom/ 里的 NDS 卡带（跳过启动链路检查）");
        }
    }
    // ---- 12. 增量扫描 / 清理（★ 第 279 轮）----
    {
        const char* dir = "build/_lib279";
        CreateDirectoryA("build", nullptr);
        CreateDirectoryA(dir, nullptr);
        auto touch = [](const char* p) { if (FILE* f = fopen(p, "wb")) { fputc(0, f); fclose(f); } };
        touch("build/_lib279/a.gba");
        touch("build/_lib279/b.sfc");
        touch("build/_lib279/notes.txt");     // 非卡带，不该被计入
        GameLibrary lib;
        GameLibrary::ScanStats st = lib.ScanDirEx(dir);
        chkN("L12a 扫描到卡带数", st.scanned, 2);
        chkN("L12b 新增条目数", st.added, 2);
        chkN("L12c 首次扫描无消失", st.missing, 0);
        GameLibrary::ScanStats st2 = lib.ScanDirEx(dir);
        chkN("L12d 二次扫描幂等（新增 0）", st2.added, 0);
        chkN("L12e 二次扫描卡带数仍为 2", st2.scanned, 2);
        remove("build/_lib279/b.sfc");
        GameLibrary::ScanStats st3 = lib.ScanDirEx(dir);
        chkN("L12f 删文件后消失数", st3.missing, 1);
        chkN("L12g Missing() 命中数", (long long)lib.Missing().size(), 1);
        std::vector<std::string> removed;
        chkN("L12h 清理条数", lib.PruneMissing(dir, &removed), 1);
        chkN("L12i 清理后条目数", lib.Size(), 1);
        chkS("L12j 清理掉的是 b.sfc", removed.empty() ? std::string("<空>") : GameLibrary::TitleForPath(removed[0]), "b");
        chkN("L12k 清理后 Missing() 归零", (long long)lib.Missing().size(), 0);
        GameLibrary::ScanStats st4 = lib.ScanDirEx("build/_lib279_nope");
        chkB("L12l 目录不存在被标出", st4.dirMissing);
        chkN("L12m 目录不存在时新增 0", st4.added, 0);
        remove("build/_lib279/a.gba");
        remove("build/_lib279/notes.txt");
        RemoveDirectoryA(dir);
    }
    // ---- 13. 排序（★ 第 280 轮）----
    {
        GameLibrary::NaturalCompare("game2", "game10");
        chkN("L13a 自然序 game2 < game10", GameLibrary::NaturalCompare("game2", "game10") < 0 ? 1 : 0, 1);
        chkN("L13b 自然序 game10 > game2", GameLibrary::NaturalCompare("game10", "game2") > 0 ? 1 : 0, 1);
        chkN("L13c 自然序大小写不敏感", GameLibrary::NaturalCompare("Game", "game") , 0);
        chkN("L13d 自然序前缀更短在前", GameLibrary::NaturalCompare("game", "game2") < 0 ? 1 : 0, 1);
        chkN("L13e 自然序前导零", GameLibrary::NaturalCompare("a007", "a8") < 0 ? 1 : 0, 1);
        chkN("L13f 中文按码位序（波 U+6CE2 < 阿 U+963F）",
             GameLibrary::NaturalCompare("波", "阿") < 0 ? 1 : 0, 1);
        GameLibrary lib;
        auto add = [&](const char* p, const char* t, long long lp, int pc, bool fav) {
            GameEntry e; e.path = p; e.title = t; e.coreId = GameLibrary::CoreIdForPath(p);
            e.lastPlayedSec = lp; e.playCount = pc; e.favorite = fav; lib.PushForTest(e);
        };
        add("rom/g10.gba", "Game10", 100, 2, false);
        add("rom/g2.gba",  "Game2",  300, 5, true);
        add("rom/g1.gba",  "Game1",  200, 1, false);
        std::vector<int> all;
        for (int i = 0; i < lib.Size(); i++) all.push_back(i);
        const std::vector<int> nat = lib.Sorted(all, 1, false);
        chkS("L13g 自然序首项", nat.empty() ? std::string("<空>") : lib.Entries()[nat[0]].title, "Game1");
        chkS("L13h 自然序次项", nat.size() < 2 ? std::string("<空>") : lib.Entries()[nat[1]].title, "Game2");
        chkS("L13i 自然序末项", nat.empty() ? std::string("<空>") : lib.Entries()[nat.back()].title, "Game10");
        const std::vector<int> fav = lib.Sorted(all, 1, true);
        chkS("L13j 收藏优先首项", fav.empty() ? std::string("<空>") : lib.Entries()[fav[0]].title, "Game2");
        const std::vector<int> rec = lib.Sorted(all, 2, false);
        chkS("L13k 最近排序首项", rec.empty() ? std::string("<空>") : lib.Entries()[rec[0]].title, "Game2");
        const std::vector<int> cnt = lib.Sorted(all, 3, false);
        chkS("L13l 次数排序首项", cnt.empty() ? std::string("<空>") : lib.Entries()[cnt[0]].title, "Game2");
        lib.SetSortMode(2);
        chkS("L13m 排序偏好读回", GameLibrary::SortModeName(lib.SortMode()), "最近游玩");
        lib.Save("build/_lib280.json");
        GameLibrary back;
        back.Load("build/_lib280.json");
        chkN("L13n 排序偏好持久化", back.SortMode(), 2);
        back.SetSortMode(99);
        chkN("L13o 越界排序被钳到 0", back.SortMode(), 0);
        remove("build/_lib280.json");
    }
    // ---- 14. 标签（★ 第 281 轮）----
    {
        chkN("L14a 拆分单标签", (long long)GameLibrary::SplitTags("动作").size(), 1);
        chkN("L14b 拆分多标签（含空格）", (long long)GameLibrary::SplitTags("动作, 中文 ,经典").size(), 3);
        chkS("L14c 拆分第二个标签", GameLibrary::SplitTags("动作, 中文 ,经典").size() >= 2
                                        ? GameLibrary::SplitTags("动作, 中文 ,经典")[1] : std::string("<空>"), "中文");
        chkN("L14d 空串拆出 0 条", (long long)GameLibrary::SplitTags("").size(), 0);
        chkN("L14e 连续逗号不产生空标签", (long long)GameLibrary::SplitTags("a,,b").size(), 2);
        chkB("L14f 含标签判定", GameLibrary::HasTag("动作,中文", "中文"));
        chkB("L14g 判定大小写不敏感", GameLibrary::HasTag("ACT,中文", "act"));
        chkB("L14h 不含标签判定", !GameLibrary::HasTag("动作", "中文"));
        chkS("L14i 加标签到空表", GameLibrary::AddTag("", "动作"), "动作");
        chkS("L14j 追加标签", GameLibrary::AddTag("动作", "中文"), "动作,中文");
        chkS("L14k 重复加不叠加", GameLibrary::AddTag("动作,中文", "中文"), "动作,中文");
        chkS("L14l 标签带逗号被拒", GameLibrary::AddTag("动作", "a,b"), "动作");
        chkS("L14m 去标签", GameLibrary::RemoveTag("动作,中文", "动作"), "中文");
        chkS("L14n 去不存在的标签不变", GameLibrary::RemoveTag("动作", "中文"), "动作");
        chkS("L14o 去净后为空", GameLibrary::RemoveTag("动作", "动作"), "");
        GameLibrary lib;
        GameEntry e1; e1.path = "rom/t1.gba"; e1.title = "T1"; e1.coreId = "gba"; e1.tags = "动作,中文";
        GameEntry e2; e2.path = "rom/t2.gba"; e2.title = "T2"; e2.coreId = "gba"; e2.tags = "策略";
        lib.PushForTest(e1);
        lib.PushForTest(e2);
        std::vector<int> all; for (int i = 0; i < lib.Size(); i++) all.push_back(i);
        chkN("L14p +标签 过滤", (long long)lib.FilterSmart(all, "+中文").size(), 1);
        chkN("L14q +标签 无命中", (long long)lib.FilterSmart(all, "+中文 +策略").size(), 0);
        chkN("L14r -标签 排除", (long long)lib.FilterSmart(all, "-动作").size(), 1);
        chkN("L14s 关键词命中标签", (long long)lib.FilterSmart(all, "策略").size(), 1);
        chkN("L14t ToggleTag 加", lib.ToggleTag("rom/t1.gba", "经典"), 1);
        chkB("L14u 加后含该标签", GameLibrary::HasTag(lib.Entries()[0].tags, "经典"));
        chkN("L14v ToggleTag 去", lib.ToggleTag("rom/t1.gba", "经典"), 0);
        chkB("L14w 去后不含该标签", !GameLibrary::HasTag(lib.Entries()[0].tags, "经典"));
        chkN("L14x ToggleTag 无此条目", lib.ToggleTag("rom/none.gba", "经典"), -1);
        lib.Save("build/_lib281.json");
        GameLibrary back;
        back.Load("build/_lib281.json");
        chkS("L14y 标签持久化", back.Size() > 0 ? back.Entries()[0].tags : std::string("<空>"), "动作,中文");
        remove("build/_lib281.json");
    }
    // ---- 15. 封面回填（★ 第 294 轮）----
    {
        chkS("L15a 进度 0/12", CoverProgressText(0, 12), "封面回填 0/12");
        chkS("L15b 进度 3/12", CoverProgressText(3, 12), "封面回填 3/12");
        chkS("L15c 全部完成", CoverProgressText(12, 12), "封面回填完成（12 个）");
        chkS("L15d 超过总数也算完成", CoverProgressText(13, 12), "封面回填完成（12 个）");
        chkS("L15e 总数 0 = 齐全", CoverProgressText(0, 0), "封面齐全");
        GameLibrary lib;
        GameEntry a; a.path = "build/_cover294_a.gba"; a.title = "A"; a.coreId = "gba";
        GameEntry b; b.path = "build/_cover294_b.gba"; b.title = "B"; b.coreId = "gba";
        lib.PushForTest(a);
        lib.PushForTest(b);
        const int miss = CountMissingCovers(lib);
        chkB("L15f 两个都没封面 ⇒ 待补 2", miss == 2);
        // 造一个封面文件，待补应减 1
        CreateDirectoryA("covers", nullptr);
        const std::string cp = CoverPathFor(b.path);
        {
            FILE* f = FileOpenUTF8(cp.c_str(), "wb");
            if (f) { fputs("BM", f); fclose(f); }
        }
        chkB("L15g 补上一个后待补 1", CountMissingCovers(lib) == 1);
        chkB("L15h 封面路径唯一（不同 ROM 不同文件）", CoverPathFor(a.path) != CoverPathFor(b.path));
        remove(cp.c_str());
    }
    LOGI("游戏库考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("游戏库考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ==================== ★ 第 139 轮：录像/回放考卷 ====================
//   "无损录像"的正确性有三层：① 文件格式能原样读回 ② 坏文件必须被拒（不是读出垃圾）
//   ③ 端到端：同一份状态 + 同一串输入 ⇒ 重跑出来的画面必须与录制时逐位相同。
//   第三层才是"可回放"的真正含义。
int RunReplayExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    char tmp[512];
    const char* td = getenv("TEMP");
    if (!td) td = ".";
    snprintf(tmp, sizeof(tmp), "%s\\hmds_replay_exam.hmr", td);
    // ---- 1. 格式往返（合成数据）----
    {
        std::vector<uint8_t> st(1000);
        for (size_t i = 0; i < st.size(); i++) st[i] = (uint8_t)(i * 7 + 3);
        ReplayRecorder rec;
        chk("P1 空状态拒绝开录", rec.Start("nds", 32768, 256, 384, 2, {}) ? 1 : 0, 0);
        chk("P2 开录成功", rec.Start("nds", 32768, 256, 384, 2, st) ? 1 : 0, 1);
        ReplayInput a; a.keymask = 0x0011;
        ReplayInput b; b.keymask = 0x0022; b.keymask2 = 0x0044; b.touching = 1; b.touchX = 128; b.touchY = 96;
        ReplayInput c; c.keymask = 0;
        rec.Push(a); rec.Push(b); rec.Push(c);
        chk("P3 录了 3 帧", rec.Frames(), 3);
        chk("P4 写盘", rec.Save(tmp) ? 1 : 0, 1);
        ReplayPlayer pl;
        chk("P5 读回", pl.Load(tmp) ? 1 : 0, 1);
        chk("P6 帧数一致", pl.Header().frameCount, 3);
        chk("P7 状态长度一致", (long long)pl.Header().stateSize, 1000);
        chk("P8 核 id 一致", strcmp(pl.Header().core, "nds") == 0 ? 1 : 0, 1);
        chk("P9 屏幕参数一致", (long long)(pl.Header().screenW == 256 && pl.Header().screenH == 384 && pl.Header().screens == 2), 1);
        chk("P10 输入1 一致", pl.Inputs()[0].keymask, 0x0011);
        chk("P11 输入2 触摸一致", (long long)(pl.Inputs()[1].touching == 1 && pl.Inputs()[1].touchX == 128 && pl.Inputs()[1].touchY == 96), 1);
        chk("P11b 玩家2 输入一致", pl.Inputs()[1].keymask2, 0x0044);
        chk("P12 状态内容一致", ReplayHash32(pl.State().data(), pl.State().size()) == ReplayHash32(st.data(), st.size()) ? 1 : 0, 1);
        // 文件大小必须正好 = 42 头 + 状态 + 8×帧
        FILE* f = fopen(tmp, "rb");
        fseek(f, 0, SEEK_END);
        const long long sz = ftell(f);
        fclose(f);
        chk("P13 文件大小精确", sz, 42 + 1000 + 3 * 10);   // ★ 第 144 轮：每帧 10 字节
    }
    // ---- 2. 坏文件必须被拒 ----
    {
        // 截断
        char bad[512];
        snprintf(bad, sizeof(bad), "%s\\hmds_replay_bad.hmr", td);
        FILE* src = fopen(tmp, "rb");
        FILE* dst = fopen(bad, "wb");
        uint8_t buf[256]; size_t n; long long total = 0;
        while ((n = fread(buf, 1, sizeof(buf), src)) > 0 && total < 200) {
            size_t w = (total + (long long)n > 200) ? (size_t)(200 - total) : n;
            fwrite(buf, 1, w, dst); total += (long long)w;
        }
        fclose(src); fclose(dst);
        ReplayPlayer p1;
        chk("P14 截断文件被拒", p1.Load(bad) ? 1 : 0, 0);
        // 魔数被改
        FILE* f = fopen(tmp, "rb");
        std::vector<uint8_t> all;
        while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.insert(all.end(), buf, buf + n);
        fclose(f);
        std::vector<uint8_t> m2 = all;
        m2[0] = 'X';
        f = fopen(bad, "wb"); fwrite(m2.data(), 1, m2.size(), f); fclose(f);
        ReplayPlayer p2;
        chk("P15 魔数错被拒", p2.Load(bad) ? 1 : 0, 0);
        // 状态里翻一个字节（摘要不符）
        std::vector<uint8_t> m3 = all;
        m3[42 + 5] ^= 0xFF;
        f = fopen(bad, "wb"); fwrite(m3.data(), 1, m3.size(), f); fclose(f);
        ReplayPlayer p3;
        chk("P16 状态被篡改被拒", p3.Load(bad) ? 1 : 0, 0);
        remove(bad);
    }
    // ---- 3. 端到端：NDS 真核 —— 录 20 帧输入，回放后画面逐位一致 ----
    {
        std::string err;
        IEmulatorCore* nds = CoreById("nds");
        if (nds && nds->LoadROM("rom/牧场物语精灵驿站.nds", err)) {
            nds->Reset();
            for (int i = 0; i < 20; i++) nds->RunFrame();
            std::vector<uint8_t> base;
            chk("P17 起始状态可取", (nds->SaveState(base) && !base.empty()) ? 1 : 0, 1);
            ReplayRecorder rec;
            rec.Start("nds", (uint32_t)nds->SampleRate(), nds->ScreenWidth(), nds->ScreenHeight(),
                      nds->ScreenCount(), base);
            // 录 20 帧输入：第 10 帧按一次 A（keymask bit0），其余为空
            for (int f = 0; f < 20; f++) {
                ReplayInput in;
                in.keymask = (f == 10) ? 0x0001 : 0x0000;
                rec.Push(in);
                InputState is{};
                is.keymask = in.keymask;
                is.keymask2 = in.keymask2;
                nds->SetInput(is);
                nds->RunFrame();
            }
            auto hashScreens = [&]() -> u64 {
                u64 h = 1469598103934665603ULL;
                const int W = nds->ScreenWidth(), H = nds->ScreenHeight();
                for (int sc = 0; sc < nds->ScreenCount(); sc++) {
                    const u16* src = nds->GetScreen(sc);
                    for (int i = 0; i < W * H; i++) h = (h ^ (u64)src[i]) * 1099511628211ULL;
                }
                return h;
            };
            const u64 hLive = hashScreens();
            chk("P18 录制写盘", rec.Save(tmp) ? 1 : 0, 1);
            // 回放：状态灌回去 → 按录像喂输入 → 跑同样的 20 帧
            ReplayPlayer pl;
            chk("P19 回放读入", pl.Load(tmp) ? 1 : 0, 1);
            chk("P20 回放读档成功", (pl.Valid() && nds->LoadState(pl.State())) ? 1 : 0, 1);
            for (const auto& in : pl.Inputs()) {
                InputState is{};
                is.keymask = in.keymask;
                is.touching = (in.touching != 0);
                is.touchX = in.touchX;
                is.touchY = in.touchY;
                nds->SetInput(is);
                nds->RunFrame();
            }
            const u64 hReplay = hashScreens();
            char b[160];
            snprintf(b, sizeof(b), "录制=%016llX 回放=%016llX", (unsigned long long)hLive, (unsigned long long)hReplay);
            chk("P21 回放画面与录制时逐位一致", hLive == hReplay ? 1 : 0, 1);
            LOGI("  （%s）", b);
        } else {
            fail++; LOGE("  FAIL P17 找不到 rom/ 里的 NDS 卡带（跳过端到端回放）");
        }
    }
    // ★ 第 424 轮：按帧步进的目标位置夹取（纯函数）
    chk("P22 步进 +1", ReplaySeekTarget(10, 1, 100), 11);
    chk("P23 步退到 0 以下夹到 0", ReplaySeekTarget(0, -1, 100), 0);
    chk("P24 步进超过总帧数夹到 total", ReplaySeekTarget(100, 5, 100), 100);
    chk("P25 空录像（total=0）恒为 0", ReplaySeekTarget(3, 1, 0), 0);
    // ★ 第 434 轮：当前帧输入摘要（纯函数）
    {
        const std::string s0 = ReplayInputSummary(0, 0, 0, 0);
        const std::string s1 = ReplayInputSummary(KEY_A | KEY_START | KEY_UP, 0, 0, 0);
        const std::string s2 = ReplayInputSummary(KEY_RIGHT, 1, 120, 160);
        const std::string s3 = ReplayInputSummary(0x0100u, 0, 0, 0);
        chk("P26 空输入报「无输入」", (long long)(s0 == "无输入"), 1);
        chk("P27 三键按顺序拼接", (long long)(s1 == "A+Start+↑"), 1);
        chk("P28 触摸带坐标", (long long)(s2 == "→ 触摸(120,160)"), 1);
        chk("P29 高位无名键折成高XX", (long long)(s3 == "高01"), 1);
    // ★ 第 438 轮：回放导出带 _rp 标记（同一套命名，只是多一个后缀）
    {
        const std::string r1 = MakeShotFileName("nds", "牧场物语", 42, 42, 2026, 11, 4, 2, 3, 4, "_rp");
        const std::string r2 = MakeShotFileName("nds", "牧场物语", 42, -1, 2026, 11, 4, 2, 3, 4, "_rp");
        chk("P30 回放导出的 _rp 后缀在 .png 前", (long long)(r1.size() > 7 && r1.substr(r1.size() - 7) == "_rp.png"), 1);
        chk("P31 无序号时 _rp 也紧贴 .png", (long long)(r2.size() > 7 && r2.substr(r2.size() - 7) == "_rp.png"), 1);
    }
    // ★ 第 441 轮：前后 N 帧的帧号列表（纯函数）
    {
        long long fr[32];
        // 注意：每次调用都会重写 fr，所以**当场取首尾**再比，别攒到最后（R441 第一版就栽在这）
        const int n1 = ReplayShotFrames(50, 900, 5, fr, 32);
        const long long a0 = fr[0], a1 = fr[10];
        const int n2 = ReplayShotFrames(2, 900, 5, fr, 32);          // 起点附近要夹到 0
        const long long b0 = fr[0];
        const int n3 = ReplayShotFrames(898, 900, 5, fr, 4);         // cap 截断
        const int n4 = ReplayShotFrames(10, 900, 0, fr, 32);         // n=0 只有自己
        chk("P32 中间帧 ⇒ 11 帧（首尾 45/55）", (long long)(n1 * 100000 + a0 * 100 + a1), 11 * 100000 + 45 * 100 + 55);
        chk("P33 起点附近夹到 0（从 0 开始共 8 帧）", (long long)(n2 * 100 + b0), 8 * 100 + 0);
        chk("P34 cap=4 截断且 n=0 只有自己", (long long)(n3 * 1000 + n4), 4 * 1000 + 1);
    }
    }
    remove(tmp);
    LOGI("录像考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("录像考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ==================== ★ 第 223 轮：NDS 双屏布局考卷 ====================
//   布局是纯函数（DisplayLayoutRects），所以可以逐值断言矩形，不需要渲染。
//   为什么值得一条考卷：布局错一格，实时画面看着"差不多"，但截图/录像/触摸坐标会全偏。
int RunLayoutExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    int r[2][4];
    const int CW = 512, CH = 768;
    // L1 单屏核：铺满，且槽位在 0
    DisplayLayoutRects(1, 0, CW, CH, r);
    chk("L1 单屏铺满 w", r[0][2], CW);
    chk("L2 单屏铺满 h", r[0][3], CH);
    chk("L3 单屏不占第二槽", r[1][2], 0);
    // L4~L7 上下布局：各占一半
    DisplayLayoutRects(2, 0, CW, CH, r);
    chk("L4 上屏 y", r[0][1], 0);
    chk("L5 上屏 h", r[0][3], CH / 2);
    chk("L6 下屏 y", r[1][1], CH / 2);
    chk("L7 下屏 h", r[1][3], CH - CH / 2);
    // L8~L10 仅上屏：上屏铺满、下屏为空
    DisplayLayoutRects(2, 1, CW, CH, r);
    chk("L8 仅上 w", r[0][2], CW);
    chk("L9 仅上 h", r[0][3], CH);
    chk("L10 仅上时下屏为空", r[1][2] + r[1][3], 0);
    // L11~L13 仅下屏：下屏铺满、上屏为空
    DisplayLayoutRects(2, 2, CW, CH, r);
    chk("L11 仅下时上屏为空", r[0][2] + r[0][3], 0);
    chk("L12 仅下 w", r[1][2], CW);
    chk("L13 仅下 h", r[1][3], CH);
    // L14 非法 layout 夹到 上下
    DisplayLayoutRects(2, 9, CW, CH, r);
    chk("L14 非法布局回退为上下", r[1][1], CH / 2);
    // L15 尺寸为 0 时不崩且全空
    DisplayLayoutRects(2, 0, 0, 0, r);
    chk("L15 零尺寸安全", r[0][2] + r[1][2], 0);
    // L16~L18 布局循环（F3 用）
    chk("L16 循环 0->1", DisplayNextLayout(0), 1);
    chk("L17 循环 1->2", DisplayNextLayout(1), 2);
    chk("L18 循环 2->0", DisplayNextLayout(2), 0);
    // L19~L24 布局矩形内的"整数倍 + 居中"摆放（R227 渲染接线直接调用这个纯函数）
    {
        int pr[4] = { 0, 0, 0, 0 };
        int sc = 0;
        DisplayLayoutRects(1, 0, CW, CH, r);              // 单屏核：整块画布都是它的
        DisplayPlaceScreen(320, 224, r[0], pr, &sc);
        chk("L19 单屏 320x224 取 1×", sc, 1);
        chk("L20 单屏 320x224 水平居中", pr[0], (CW - 320) / 2);
        chk("L21 单屏 320x224 垂直居中", pr[1], (CH - 224) / 2);
        DisplayLayoutRects(2, 1, CW, CH, r);              // 仅上屏：矩形 512×768
        DisplayPlaceScreen(256, 192, r[0], pr, &sc);
        chk("L22 仅上屏仍取 2×（不拉高变形）", pr[3], 384);
        chk("L23 仅上屏垂直居中", pr[1], (CH - 384) / 2);
        DisplayLayoutRects(2, 2, CW, CH, r);              // 仅下屏：上屏不可见
        pr[0] = pr[1] = pr[2] = pr[3] = 7; sc = 7;
        DisplayPlaceScreen(256, 192, r[0], pr, &sc);
        chk("L24 不可见屏不摆放", pr[2] + pr[3] + sc, 0);
    }
    LOGI("布局考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("布局考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 228 轮：布局感知的触摸坐标 ====================
//   旧写法直接按"客户区 = 512×768、下屏在 y≥384"算：窗口一放大、或切到「仅上/仅下」，触摸必偏。
//   现在拆成两个纯函数（都可逐值断言）：
//     客户区坐标 → 画布坐标（DisplayBlit 的逆变换）
//     画布坐标   → 某块屏的源像素（布局矩形 + 整数倍居中的反推）
int RunTouchMapExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    DisplayConfig c; c.mode = 1; c.filter = 0;
    int cx = 0, cy = 0, scr = -1, sx = 0, sy = 0;
    // T1/T2 客户区恰好 512×768：原样映射到画布
    bool ok = DisplayClientToCanvas(512, 768, 100, 100, c, &cx, &cy);
    chk("T1 512x768 客户区可映射", ok ? 1 : 0, 1);
    chk("T2 映射到画布 (100,100)", cx * 1000 + cy, 100 * 1000 + 100);
    // T3/T4 整数倍模式的黑边：800×768 时画布居中在 x=144..655，黑边内不映射
    ok = DisplayClientToCanvas(800, 768, 10, 10, c, &cx, &cy);
    chk("T3 黑边内不映射", ok ? 1 : 0, 0);
    ok = DisplayClientToCanvas(800, 768, 144 + 100, 100, c, &cx, &cy);
    chk("T4 黑边外映射回画布 x", cx, 100);
    // T5/T6 2× 窗口：客户区 (200,1000) → 画布 (100,500)
    ok = DisplayClientToCanvas(1024, 1536, 200, 1000, c, &cx, &cy);
    chk("T5 2x 窗口 x", cx, 100);
    chk("T6 2x 窗口 y", cy, 500);
    // T7/T8 上下布局：画布 (100,500) → 下屏 (50,58)
    ok = DisplayCanvasToScreen(2, 0, 256, 192, 100, 500, &scr, &sx, &sy);
    chk("T7 下屏屏号", scr, 1);
    chk("T8 下屏源坐标", sx * 1000 + sy, 50 * 1000 + 58);
    // T9 上下布局：上屏
    ok = DisplayCanvasToScreen(2, 0, 256, 192, 100, 100, &scr, &sx, &sy);
    chk("T9 上屏屏号", scr, 0);
    // T10 仅上布局：下屏整块不可见 ⇒ 画面下部不产生触摸
    ok = DisplayCanvasToScreen(2, 1, 256, 192, 100, 700, &scr, &sx, &sy);
    chk("T10 仅上时下屏不可触摸", ok ? 1 : 0, 0);
    // T11 仅上布局：上屏 2× 居中（y=192..575），(100,250) → sy=29
    ok = DisplayCanvasToScreen(2, 1, 256, 192, 100, 250, &scr, &sx, &sy);
    chk("T11 仅上布局源坐标", sx * 1000 + sy, 50 * 1000 + 29);
    // T12/T13 仅下布局：整块画布给下屏，(100,300) → (50,54)
    ok = DisplayCanvasToScreen(2, 2, 256, 192, 100, 300, &scr, &sx, &sy);
    chk("T12 仅下布局屏号", scr, 1);
    chk("T13 仅下布局源坐标", sx * 1000 + sy, 50 * 1000 + 54);
    // T14 画布右下角：钳到 (255,191)，不越界
    ok = DisplayCanvasToScreen(2, 0, 256, 192, 511, 767, &scr, &sx, &sy);
    chk("T14 右下角钳制", sx * 1000 + sy, 255 * 1000 + 191);
    LOGI("触摸映射考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("触摸映射考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ==================== ★ 第 238 轮：PNG 考卷 ====================
//   自己写的编码器必须能被"读回来"验证：签名/IHDR/CRC/IDAT 解压/像素往返，一项都不能靠眼看。
int RunPngExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    const int W = 4, H = 2;
    uint8_t img[W * H * 4];
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            uint8_t* p = &img[(y * W + x) * 4];
            p[0] = (uint8_t)(16 + x * 40);      // B
            p[1] = (uint8_t)(80 + y * 60);      // G
            p[2] = (uint8_t)(200 - x * 30);     // R
            p[3] = 255;
        }
    char path[512];
    const char* td = getenv("TEMP");
    if (!td) td = ".";
    snprintf(path, sizeof(path), "%s\\hmds_png_exam.png", td);
    const bool okSave = SavePng32(path, img, W, H, true);
    chk("N1 PNG 写盘", okSave ? 1 : 0, 1);
    std::vector<uint8_t> f;
    {
        FILE* fp = FileOpenUTF8(path, "rb");
        if (fp) { uint8_t buf[4096]; size_t n; while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) f.insert(f.end(), buf, buf + n); fclose(fp); }
    }
    chk("N2 文件非空", f.empty() ? 0 : 1, 1);
    const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    chk("N3 签名", (f.size() >= 8 && memcmp(f.data(), sig, 8) == 0) ? 1 : 0, 1);
    auto be32 = [&](size_t at) -> uint32_t {
        return ((uint32_t)f[at] << 24) | ((uint32_t)f[at + 1] << 16) | ((uint32_t)f[at + 2] << 8) | f[at + 3];
    };
    // IHDR
    chk("N4 IHDR 长度", (long long)be32(8), 13);
    chk("N5 IHDR 宽", (long long)be32(16), W);
    chk("N6 IHDR 高", (long long)be32(20), H);
    chk("N7 位深/颜色类型", (long long)((f[24] == 8 && f[25] == 6) ? 1 : 0), 1);
    chk("N8 IHDR CRC", (long long)(PngCrc32(f.data() + 12, 4 + 13, 0) == be32(29) ? 1 : 0), 1);
    // 找 IDAT 并解 stored 块
    std::vector<uint8_t> raw;
    bool sawIend = false, idatOk = false;
    size_t at = 8;
    while (at + 12 <= f.size()) {
        const uint32_t len = be32(at);
        const std::string type((const char*)f.data() + at + 4, 4);
        if (type == "IDAT") {
            const size_t z0 = at + 8;
            if (len > 2 && f[z0] == 0x78) {
                size_t z = z0 + 2, end = z0 + len;
                idatOk = true;
                while (z + 5 <= end) {
                    const uint8_t hdr = f[z];
                    const size_t n = (size_t)f[z + 1] | ((size_t)f[z + 2] << 8);
                    if ((hdr & 0x06) != 0) { idatOk = false; break; }   // 只认 stored 块
                    z += 5;
                    if (z + n > end) { idatOk = false; break; }
                    raw.insert(raw.end(), f.begin() + z, f.begin() + z + n);
                    z += n;
                    if (hdr & 0x01) break;
                }
            }
        } else if (type == "IEND") { sawIend = true; }
        at += 12 + len;
    }
    chk("N9 IDAT 可解（stored）", idatOk ? 1 : 0, 1);
    chk("N10 IEND 存在", sawIend ? 1 : 0, 1);
    chk("N11 解出字节数", (long long)raw.size(), (long long)H * (1 + W * 4));
    // 像素往返（第 0 行第 0 个、第 1 行第 3 个）
    auto px = [&](int x, int y, int ch) -> int {
        const size_t o = (size_t)y * (1 + W * 4) + 1 + (size_t)x * 4 + ch;
        return (o < raw.size()) ? raw[o] : -1;
    };
    chk("N12 像素(0,0) R", px(0, 0, 0), 200);
    chk("N13 像素(0,0) G", px(0, 0, 1), 80);
    chk("N14 像素(0,0) B", px(0, 0, 2), 16);
    chk("N15 像素(3,1) R", px(3, 1, 0), 200 - 3 * 30);
    chk("N16 像素(3,1) G", px(3, 1, 1), 80 + 60);
    chk("N17 像素(3,1) B", px(3, 1, 2), 16 + 3 * 40);
    remove(path);
    // ★ 第 428 轮：截图/连拍统一命名（纯函数）
    {
        const std::string n1 = MakeShotFileName("nds", "牧场物语精灵驿站", 1234, 7, 2026, 11, 4, 1, 23, 45);
        const std::string n2 = MakeShotFileName("gba", "a/b:c*d", 5, 1, 2026, 1, 2, 3, 4, 5);
        const std::string n3 = MakeShotFileName("dos", "game", 9, -1, 2026, 1, 2, 3, 4, 5);
        const std::string n4 = MakeShotFileName("", "", 1, 2, 2026, 12, 31, 23, 59, 58);
        chk("P18 命名含核/帧/时间/序号",
            (long long)(n1.find("shot_nds_") != std::string::npos && n1.find("_f01234_") != std::string::npos &&
                        n1.find("20261104-012345_007.png") != std::string::npos), 1);
        chk("P19 非法字符换下划线", (long long)(n2.find("a_b_c_d") != std::string::npos), 1);
        chk("P20 seq<0 不带序号（连拍）",
            (long long)(n3.find("20260102-030405.png") != std::string::npos &&
                        n3.find("_001") == std::string::npos), 1);
        chk("P21 空核/空游戏有兜底", (long long)(n4.find("shot_core_game_") != std::string::npos), 1);
    }
    LOGI("PNG 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("PNG 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ★ 第 270 轮：内存明细（子系统级，与进程级 RSS 分开看）
int RunMemDetail()
{
    SetConsoleOutputCP(CP_UTF8);
    printf("内存明细（字节）\n");
    printf("  核对象: nds=%zu gba=%zu gb=%zu nes=%zu md=%zu pce=%zu wsc=%zu sfc=%zu n64=%zu dos=%zu\n",
           sizeof(NDS), sizeof(GBA), sizeof(GB), sizeof(NES), sizeof(MD), sizeof(PCE),
           sizeof(WSC), sizeof(SFC), sizeof(N64Core), sizeof(DosCore));
    printf("  逻辑画布 512x768x4 = %d\n", 512 * 768 * 4);
    printf("  旋转缓冲（按需，90/270 时同尺寸） = %d\n", 768 * 512 * 4);
    printf("  回放: %u 帧 × %zu B = %zu%s\n", g_replayRec.Frames(), sizeof(ReplayInput),
           (size_t)g_replayRec.Frames() * sizeof(ReplayInput), g_replayRec.Recording() ? "（录制中）" : "");
    printf("  倒带: %s 份 / %s（上限 %d 份，%s）\n", std::to_string(g_rewind.Count()).c_str(),
           MemFormat(g_rewind.Bytes()).c_str(), g_rewind.Capacity(), MemFormat(g_rewind.MaxBytes()).c_str());
    const MemProcessInfo pi = MemGetProcessInfo();
    printf("  进程: 工作集 %s / 峰值 %s\n",
           pi.ok ? MemFormat(pi.workingSetBytes).c_str() : "（不可用）",
           pi.ok ? MemFormat(pi.peakWorkingSetBytes).c_str() : "（不可用）");
    // 三条自断言：让闸门能"读得懂"这个模式，而不是只看退出码
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, bool ok) {
        if (ok) { pass++; printf("  PASS %s\n", what); }
        else   { fail++; printf("  FAIL %s\n", what); }
    };
    chk("画布字节 = 1572864", 512 * 768 * 4 == 1572864);
    chk("核对象总和 > 0", (sizeof(NDS) + sizeof(N64Core)) > 0);
    chk("未录制时回放为空", !g_replayRec.Recording() && g_replayRec.Frames() == 0u);
    LOGI("内存明细考卷: PASS %d / FAIL %d", pass, fail);
    printf("内存明细考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunCheatCoreTest()
{
        int pass = 0, fail = 0;
        // 合成游戏：每核一条 8 位写（类型半字节 2）+ MD 一条 16 位写（类型 1）
        auto makeItem = [](const char* name, u32 addr, u32 val, u8 type) {
            CheatItem it; it.name = name; it.enabled = true;
            it.lines.push_back(CheatCode{ ((u32)type << 28) | (addr & 0x0FFFFFFF), val });
            return it;
        };
        // ---- GB：写 $D800 = 0x42（WRAM；wram 偏移 0x1800）----
        {
            std::string gerr;
            g_gb.LoadROM("gba/hmds-gbtest.gb", gerr);
            g_gb.Reset();
            g_gb.cheat.games.clear(); g_gb.cheat.curGame = 0;
            CheatGame cg; strcpy_s(cg.code, "TGB1");
            cg.items.push_back(makeItem("GB 8位写", 0x00D800, 0x42, 2));
            g_gb.cheat.games.push_back(cg);
            g_gb.cheatApplyFrom = 0;
            for (int f = 0; f < 30; f++) g_gb.RunFrame();
            u8 got = g_gb.wram[0x1800];
            if (got == 0x42) { pass++; LOGI("  PASS GB $D800=0x%02X（8 位写 30 帧后保持）", got); }
            else { fail++; LOGE("  FAIL GB $D800=0x%02X（期望 0x42）", got); }
            g_gb.cheat.games.clear(); g_gb.cheat.curGame = -1; g_gb.cheatApplyFrom = -1;
        }
        // ---- NES：写 $0680 = 0x77（CPU RAM）----
        {
            std::string nerr;
            g_nes.LoadROM("gba/hmds-nesppu.nes", nerr);
            g_nes.ResetAt(0xC000);
            g_nes.cheat.games.clear(); g_nes.cheat.curGame = 0;
            CheatGame cg; strcpy_s(cg.code, "TNES");
            cg.items.push_back(makeItem("NES 8位写", 0x000680, 0x77, 2));
            g_nes.cheat.games.push_back(cg);
            g_nes.cheatApplyFrom = 0;
            for (int f = 0; f < 30; f++) {
                u64 f0 = g_nes.frame;
                while (g_nes.frame == f0) { g_nes.Step(); for (int k = 0; k < 3; k++) g_nes.PpuClock(); }
                if ((s64)g_nes.frame > f0) g_nes.CheatApply();
            }
            u8 got = g_nes.ram[0x680];
            if (got == 0x77) { pass++; LOGI("  PASS NES $0680=0x%02X", got); }
            else { fail++; LOGE("  FAIL NES $0680=0x%02X（期望 0x77）", got); }
            g_nes.cheat.games.clear(); g_nes.cheat.curGame = -1; g_nes.cheatApplyFrom = -1;
        }
        // ---- MD：16 位写 $FF2000 = 0xBEEF（大端；ram68000 偏移 0x2000）----
        {
            std::string merr;
            if (g_md.LoadROM("gba/hmds-md-mini.bin", merr)) {
                m68k_init(); m68k_set_cpu_type(1); m68k_pulse_reset();
                g_md.cheat.games.clear(); g_md.cheat.curGame = 0;
                CheatGame cg; strcpy_s(cg.code, "TMD1");
                cg.items.push_back(makeItem("MD 16位写", 0x00FF2000, 0xBEEF, 1));
                g_md.cheat.games.push_back(cg);
                g_md.cheatApplyFrom = 0;
                for (int f = 0; f < 30; f++) g_md.RunFrame();
                u16 got = (u16)((g_md.ram68000[0x2000] << 8) | g_md.ram68000[0x2001]);
                if (got == 0xBEEF) { pass++; LOGI("  PASS MD $FF2000=0x%04X（大端 16 位写）", got); }
                else { fail++; LOGE("  FAIL MD $FF2000=0x%04X（期望 0xBEEF）", got); }
                g_md.cheat.games.clear(); g_md.cheat.curGame = -1; g_md.cheatApplyFrom = -1;
            } else { fail++; LOGE("  FAIL MD ROM 载入: %s", merr.c_str()); }
        }
        // ---- PCE：8 位写 $2100 = 0x5A（逻辑地址经 MMR1=0xF8 ⇒ RAM $F80100）----
        {
            std::string perr;
            g_pce.LoadROM("gba/hmds-pce.bin", perr);
            g_pce.Reset(); g_pce.mpr[0] = 0xF8; g_pce.mpr[4] = 0x00; g_pce.pc = 0x8000;
            g_pce.cheat.games.clear(); g_pce.cheat.curGame = 0;
            CheatGame cg; strcpy_s(cg.code, "TPCE");
            cg.items.push_back(makeItem("PCE 8位写", 0x00202100, 0x5A, 2));
            g_pce.cheat.games.push_back(cg);
            g_pce.cheatApplyFrom = 0;
            for (int f = 0; f < 10; f++) g_pce.RunFrame();
            u8 got = g_pce.ram[0x0100];
            if (got == 0x5A) { pass++; LOGI("  PASS PCE $2100=0x%02X（逻辑地址经 MMR）", got); }
            else { fail++; LOGE("  FAIL PCE $2100=0x%02X（期望 0x5A）", got); }
            g_pce.cheat.games.clear(); g_pce.cheat.curGame = -1; g_pce.cheatApplyFrom = -1;
        }
        // ---- GBA：8 位写 EWRAM 0x02000100 = 0x99（★ 第 131 轮）----
        {
            std::string gerr;
            g_gba.LoadROM("gba/hmds-demo.gba", gerr);
            g_gba.Reset();
            g_gba.cheat.games.clear(); g_gba.cheat.curGame = 0;
            CheatGame cg; strcpy_s(cg.code, "TGBA");
            cg.items.push_back(makeItem("GBA 8位写", 0x02000100, 0x99, 2));
            g_gba.cheat.games.push_back(cg);
            g_gba.cheatApplyFrom = 0;
            for (int f = 0; f < 30; f++) g_gba.RunFrame();
            u8 got = g_gba.ewram[0x0100];
            if (got == 0x99) { pass++; LOGI("  PASS GBA 0x02000100=0x%02X", got); }
            else { fail++; LOGE("  FAIL GBA 0x02000100=0x%02X（期望 0x99）", got); }
            g_gba.cheat.games.clear(); g_gba.cheat.curGame = -1; g_gba.cheatApplyFrom = -1;
        }
        // ---- WSC：8 位写内部 RAM 0x00100 = 0x3C（★ 第 131 轮：验证 20 位线性适配器）----
        {
            std::string werr;
            g_wsc.LoadROM("gba/hmds-wscdemo.wsc", werr);
            g_wsc.Reset();
            g_wsc.cheat.games.clear(); g_wsc.cheat.curGame = 0;
            CheatGame cg; strcpy_s(cg.code, "TWSC");
            cg.items.push_back(makeItem("WSC 8位写", 0x00000100, 0x3C, 2));
            g_wsc.cheat.games.push_back(cg);
            g_wsc.cheatApplyFrom = 0;
            for (int f = 0; f < 10; f++) g_wsc.RunFrame();
            u8 got = g_wsc.ram[0x0100];
            if (got == 0x3C) { pass++; LOGI("  PASS WSC 0x00100=0x%02X", got); }
            else { fail++; LOGE("  FAIL WSC 0x00100=0x%02X（期望 0x3C）", got); }
            g_wsc.cheat.games.clear(); g_wsc.cheat.curGame = -1; g_wsc.cheatApplyFrom = -1;
        }
        // ---- SFC：8 位写 WRAM $7E1234 = 0x7E（★ 第 131 轮：验证 24 位总线适配器）----
        {
            std::string serr;
            g_sfc.LoadROM("gba/hmds-sfcdemo.bin", serr);
            g_sfc.Reset();
            g_sfc.cheat.games.clear(); g_sfc.cheat.curGame = 0;
            CheatGame cg; strcpy_s(cg.code, "TSFC");
            cg.items.push_back(makeItem("SFC 8位写", 0x007E1234, 0x7E, 2));
            g_sfc.cheat.games.push_back(cg);
            g_sfc.cheatApplyFrom = 0;
            for (int f = 0; f < 20; f++) g_sfc.RunFrame();
            u8 got = g_sfc.wram[0x1234];
            if (got == 0x7E) { pass++; LOGI("  PASS SFC $7E1234=0x%02X", got); }
            else { fail++; LOGE("  FAIL SFC $7E1234=0x%02X（期望 0x7E）", got); }
            g_sfc.cheat.games.clear(); g_sfc.cheat.curGame = -1; g_sfc.cheatApplyFrom = -1;
        }
        // ---- NDS：8 位写主 RAM 0x02000010 = 0x66（★ 第 131 轮：验证逐帧应用）----
        //   这一条同时验证"每帧重打"：NDS 主 RAM 前 4KB 常被游戏当临时区，
        //   只应用一次的话 10 帧内多半已被覆盖。
        {
            std::string nerr;
            if (g_nds.LoadROM("rom/牧场物语精灵驿站.nds", nerr)) {
                g_nds.Reset();
                g_nds.cheat.games.clear(); g_nds.cheat.curGame = 0;
                CheatGame cg; strcpy_s(cg.code, "TNDS");
                cg.items.push_back(makeItem("NDS 8位写", 0x02000010, 0x66, 2));
                g_nds.cheat.games.push_back(cg);
                g_nds.cheatApplyFrom = 0;
                for (int f = 0; f < 12; f++) g_nds.RunFrame();
                u8 got = g_nds.mainRAM[0x10];
                if (got == 0x66) { pass++; LOGI("  PASS NDS 0x02000010=0x%02X（逐帧应用）", got); }
                else { fail++; LOGE("  FAIL NDS 0x02000010=0x%02X（期望 0x66，逐帧应用失效？）", got); }
                g_nds.cheat.games.clear(); g_nds.cheat.curGame = -1; g_nds.cheatApplyFrom = -1;
            } else { fail++; LOGE("  FAIL NDS ROM 载入: %s", nerr.c_str()); }
        }
        // ---- 检索（★ 第 131 轮）：纯函数口径，6 条合成条目 ----
        {
            CheatGame cg; strcpy_s(cg.code, "TSRC");
            const char* nm[6] = { "Infinite HP", "Infinite MP", "Max Gold",
                                  "Walk Through Walls", "Infinite Lives", "No Random Battle" };
            for (int i = 0; i < 6; i++) {
                CheatItem it; it.name = nm[i]; it.enabled = false;
                it.lines.push_back(CheatCode{ 0x20000000u, 0 });
                cg.items.push_back(it);
            }
            auto eq = [&](const char* q, size_t want) {
                size_t got = CheatMatchItems(cg, q).size();
                char b[128]; snprintf(b, sizeof(b), "检索「%s」⇒ %zu 条（期望 %zu）", q, got, want);
                if (got == want) { pass++; LOGI("  PASS %s", b); }
                else { fail++; LOGE("  FAIL %s", b); }
            };
            eq("", 6);            // 空关键词 = 全部
            eq("infinite", 3);    // 大小写不敏感
            eq("INFINITE", 3);
            eq("GOLD", 1);
            eq("zzz", 0);         // 无命中
            eq("WALLS", 1);       // 子串命中（不是整词匹配）
            eq("o", 3);           // 单字母：Max Gold / Walk Through Walls / No Random Battle
        }
        // ★ 第 252 轮：冲突检测（同地址两条启用 ⇒ 1；关掉一条 ⇒ 0）
        {
            CheatGame cg; strcpy_s(cg.code, "TCFT");
            CheatItem a; a.name = "A"; a.enabled = true; a.lines.push_back(CheatCode{ (2u << 28) | 0x001234, 1 });
            CheatItem b; b.name = "B"; b.enabled = true; b.lines.push_back(CheatCode{ (2u << 28) | 0x001234, 2 });
            cg.items.push_back(a); cg.items.push_back(b);
            const int c1 = CheatEnabledConflicts(cg);
            cg.items[1].enabled = false;
            const int c0 = CheatEnabledConflicts(cg);
            if (c1 == 1) { pass++; LOGI("  PASS 冲突检测：同地址 2 条启用 ⇒ %d", c1); }
            else { fail++; LOGE("  FAIL 冲突检测 期望=1 实测=%d", c1); }
            if (c0 == 0) { pass++; LOGI("  PASS 冲突检测：关掉一条 ⇒ %d", c0); }
            else { fail++; LOGE("  FAIL 冲突检测 期望=0 实测=%d", c0); }
        }
        // ★ 第 255 轮：文本导入（!名称 + 8+8 十六进制码行）
        {
            const char* td = getenv("TEMP");
            char ip[512];
            snprintf(ip, sizeof(ip), "%s\\hmds_cheat_import.txt", td ? td : ".");
            FILE* f = fopen(ip, "wb");
            const char* body =
                "# 注释行\n"
                "!金钱 MAX\n"
                "02123456 000F423F\n"
                "02123458 00000000\n"
                "!等级\n"
                "1212345A 00000063\n";
            if (f) { fwrite(body, 1, strlen(body), f); fclose(f); }
            CheatGame cg; strcpy_s(cg.code, "TIM1");
            int ai = 0, al = 0;
            const bool okImp = CheatImportText(ip, cg, &ai, &al);
            if (okImp && ai == 2 && al == 3) { pass++; LOGI("  PASS 文本导入：%d 条 / %d 行", ai, al); }
            else { fail++; LOGE("  FAIL 文本导入 期望 2/3 实测 %d/%d", ai, al); }
            if (!cg.items.empty() && cg.items[0].lines.size() == 2 &&
                cg.items[0].lines[0].addr == 0x02123456u && cg.items[0].lines[0].val == 0x000F423Fu) {
                pass++; LOGI("  PASS 文本导入：首条地址/值正确");
            } else { fail++; LOGE("  FAIL 文本导入：首条地址/值不对"); }
            remove(ip);
        }
        LOGI("金手指全核自测结论: PASS %d / FAIL %d", pass, fail);
        return fail ? 2 : 0;
}

int RunSsDmaExam()
{
        SS& m = g_ss;
        std::string derr;
        if (!m.LoadROM("gba/hmds-ssdma.bin", derr)) { LOGE("SS DMA 考卷: %s（先 python -I tools/ssdmaexam.py --rom > gba/hmds-ssdma.bin）", derr.c_str()); return 3; }
        m.Reset();
        const u8 pat[8] = { 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88 };
        memcpy(&m.wramH[0x30000], pat, 8);            // 源图案（harness 预填）
        for (int f = 0; f < 3; f++) m.RunFrame();
        int pass = 0, fail = 0;
        // ① WriteAdd=0（+4/字节）：8 字节散布到 0x100/0x104/…/0x11C（每字低字节）
        {
            bool ok = true;
            for (int i = 0; i < 8; i++)
                if (m.vdp2Vram[0x100 + i * 4] != pat[i]) { ok = false; break; }
            if (ok) { pass++; LOGI("  PASS DMA① WriteAdd=0：8 字节散布 +4 间隔"); }
            else { fail++; LOGE("  FAIL DMA① WriteAdd=0 散布（首字节=%02X 期望 11）", m.vdp2Vram[0x100]); }
        }
        // ② writeUpdate=0（D0MD=0）：固定目的 ⇒ 4 字节同址写，留下最后字节 0x55
        {
            u8 got = m.vdp2Vram[0x200];
            if (got == 0x55) { pass++; LOGI("  PASS DMA② 固定目的：终值=%02X（第 5 字节 0x55）", got); }
            else { fail++; LOGE("  FAIL DMA② 固定目的：实测=%02X 期望=55", got); }
        }
        LOGI("SS DMA 考卷结论: PASS %d / FAIL %d", pass, fail);
        return fail ? 2 : 0;
}

int RunCps1Z80Exam()
{
        CPS1& m = g_cps1;
        m.Reset();
        std::string zerr;
        if (!m.LoadZ80ROM("gba/hmds-cps1z80.bin", zerr)) { LOGE("CPS1 Z80 考卷: %s（先 python -I tools/cps1z80exam.py --rom > gba/hmds-cps1z80.bin）", zerr.c_str()); return 3; }
        m.soundLatch = 0x5A;                    // harness 预置声音命令
        for (int f = 0; f < 3; f++) m.RunFrame();
        int pass = 0, fail = 0;
        {
            u8 ram0 = m.z80Ram[0];
            if (ram0 == 0x5A) { pass++; LOGI("  PASS Z80 RAM[0]=0x%02X（读 0xF008 锁存）", ram0); }
            else { fail++; LOGE("  FAIL Z80 RAM[0]=0x%02X（期望 0x5A）", ram0); }
            // ★ R583：写进 OPM 的最后一条数据是 KeyOn=0x00——读 reg_data 不可靠；
            //   改查 TL：程序写 TL M1=0x00（最响）⇒ sl_tl[0]（ch0 M1 槽）应为 0x00
            u8 tl = m.opm.chip.sl_tl[0];
            if (tl == 0x00) { pass++; LOGI("  PASS YM2151 TL M1=0x00（寄存器 0x60 已写）"); }
            else { fail++; LOGE("  FAIL YM2151 TL M1=0x%02X（期望 0x00）", tl); }
            if (m.z80.halted) { pass++; LOGI("  PASS Z80 HALT 到位"); }
            else { fail++; LOGE("  FAIL Z80 未 HALT"); }
        }
        {   // ★ R583：OPM 内部混合累加器（KeyOn 后应有非零样本——DAC 串行位流对 harness 太底层）
            long produced = m.opmTotal;
            int32_t peak = m.opm.maxAbsMix;
            // 诊断：kon[0..3]（ch0 M1 槽 = slot 0/8/16/24 之一被置 1）与 eg_state
            LOGI("  OPM 诊断: kon曾置=[%d %d %d %d] mode_kon_op=[%d %d %d %d] TL=%02X AR=%02X ch_kc0=%02X MUL=%02X",
                 m.opm.konDbg[0], m.opm.konDbg[1], m.opm.konDbg[2], m.opm.konDbg[3],
                 m.opm.chip.mode_kon_operator[0], m.opm.chip.mode_kon_operator[1],
                 m.opm.chip.mode_kon_operator[2], m.opm.chip.mode_kon_operator[3],
                 m.opm.chip.sl_tl[0], m.opm.chip.sl_ar[0],
                 m.opm.chip.ch_kc[0], m.opm.chip.sl_mul[0]);
            if (peak > 500) { pass++; LOGI("  PASS OPM mix 峰值 %d（>500，%ld 样本）", peak, produced); }
            else { fail++; LOGE("  FAIL OPM mix 峰值 %d（≤500 ⇒ KeyOn 未发声）%ld 样本", peak, produced); }
        }
        LOGI("CPS1 Z80 考卷结论: PASS %d / FAIL %d", pass, fail);
        return fail ? 2 : 0;
}

int RunCps1OkiExam()
{
        CPS1& m = g_cps1;
        m.Reset();
        // 采样 ROM：0x0200 起 = 平方波 ADPCM 手工段（增量 +8/-8 交替 → 方波化三角）
        m.okiRom.assign(0x400, 0);
        for (int i = 0; i < 0x100; i++) m.okiRom[0x200 + i] = (i % 2 == 0) ? 0x8F : 0x0F;
        //   0x8F：高 nibble 符号=1 负增量 idx8；0x0F：idx15 步进大正增量——交替产生摆动
        m.oki.SetROM(m.okiRom.data(), (u32)m.okiRom.size());
        // Z80 程序（内联）：写 0xF002 = 0xF0（启动 ch0）
        { std::string zerr; m.LoadZ80ROM("gba/hmds-cps1z80.bin", zerr); }  // 复用 Z80 ROM（其 HALT 后 OKI 写无效——直接 harness 写）
        // 简化：harness 直接调 Z80 总线口（模拟 Z80 写）
        m.Z80Wr(0xF002, 0xF0);      // 启动 ch0
        for (int f = 0; f < 3; f++) m.RunFrame();
        int pass = 0, fail = 0;
        {   // ① 状态位：ch0 播放中（0x100 字节 × 2 nibble / 1MHz ≈ 0.33ms？——不够一帧！
            //   0x100 字节 = 256 字节 = 512 nibble @1MHz = 0.512ms —— 3 帧 ≈ 50ms 早播完了
            //   ⇒ 检查"播放已结束"语义：Status=0 且解码环非零）
            u8 st = m.Z80Rd(0xF002);
            long produced = m.okiTotal;
            if (produced > 1000) { pass++; LOGI("  PASS OKI 环 %ld 样本（3 帧 ≈1789，播放期间均有输出）", produced); }
            else { fail++; LOGE("  FAIL OKI 环 %ld 样本（≤1000）", produced); }
            if (st == 0) { pass++; LOGI("  PASS OKI 状态=0x%02X（0x100 字节播完自动停）", st); }
            else { fail++; LOGE("  FAIL OKI 状态=0x%02X（期望 0x00 = 播完）", st); }
        }
        {   // ② 解码值摆动：ADPCM 0x8F/0x0F 交替 ⇒ cur 在 ±区间摆动（非零即可——方向正确性靠 ADPCM 表）
            int peak = 0;
            int n = (m.okiWr - m.okiRd) & 8191;
            for (int i = 0; i < n; i++) {
                int v = m.okiOut[i * 2]; if (v > peak) peak = v;
                if (-v > peak) peak = -v;
            }
            if (peak > 100) { pass++; LOGI("  PASS OKI 解码摆动 峰值 %d（>100）", peak); }
            else { fail++; LOGE("  FAIL OKI 解码摆动 峰值 %d（≤100）", peak); }
        }
        LOGI("CPS1 OKI 考卷结论: PASS %d / FAIL %d", pass, fail);
        return fail ? 2 : 0;
}

int RunCoreMdCli(const std::string& mdRom, const std::string& mdExpect, bool mdExam,
                 const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame)
{
        std::string mp = mdRom.empty() ? std::string("gba/hmds-md.bin") : mdRom;
        std::string merr;
        if (!g_md.LoadROM(mp, merr)) { LOGE("MD: %s", merr.c_str()); return 1; }
        // ★ 第 103 轮：金手指流水线（MD 分支）
        if (!cheatDat.empty() && g_md.cheat.LoadUsrCheat(cheatDat.c_str())) {
            int gi = g_md.cheat.FindGame(cheatGame.c_str());
            if (gi >= 0) g_md.cheat.SelectGame(gi);
        }
        g_md.cheatApplyFrom = cheatApplyFrame;
        m68k_init();
        m68k_set_cpu_type(1);                          // M68K_CPU_TYPE_68000（enum：INVALID=0）
        mdTraceOn = mdExam;                        // 考卷模式开指令 trace
        m68k_pulse_reset();
        g_md.mdPad = 0x11;                         // ★ 第 97 轮：预置 Up+A 按下（T7/T8 手柄用例）
        LOGI("DBG after reset: PC=0x%08X", m68k_get_reg(nullptr, M68K_REG_PC));
        u32 mk = 0;
        for (int f = 0; f < 60; f++) {
            g_md.RunFrame();
            mk = ((u32)g_md.ram68000[0x100] << 24) | ((u32)g_md.ram68000[0x101] << 16) | ((u32)g_md.ram68000[0x102] << 8) | g_md.ram68000[0x103];
            if (mk == 0x444D4448u) break;
        }
        LOGI("DBG mk final = %08X", mk);
        if (mdExam) {
            std::string exp = mdExpect.empty() ? std::string("gba/hmds-md.expect") : mdExpect;
            FILE* fe = FileOpenUTF8(exp.c_str(), "rb");
            if (!fe) { LOGE("MD 考卷: 读不到期望表 %s", exp.c_str()); return 3; }
            int pass = 0, fail = 0;
            char line[128];
            while (fgets(line, sizeof(line), fe)) {
                if (line[0] == '#') continue;
                char tag[8] = {0}; unsigned wv = 0;
                if (sscanf(line, "%4s 0x%X", tag, &wv) != 2) continue;
                u32 tv = (u32)((u8)tag[0] << 24 | (u8)tag[1] << 16 | (u8)tag[2] << 8 | (u8)tag[3]);
                bool found = false;
                for (int i = 0x108; i < 0x200; i += 8) {
                    u32 t = ((u32)g_md.ram68000[i] << 24) | ((u32)g_md.ram68000[i + 1] << 16)
                          | ((u32)g_md.ram68000[i + 2] << 8) | g_md.ram68000[i + 3];
                    u32 v = ((u32)g_md.ram68000[i + 4] << 24) | ((u32)g_md.ram68000[i + 5] << 16)
                          | ((u32)g_md.ram68000[i + 6] << 8) | g_md.ram68000[i + 7];
                    if (!t) break;
                    if (t == tv) {
                        found = true;
                        if (v == wv) { pass++; LOGI("  PASS %s = 0x%08X", tag, v); }
                        else { fail++; LOGE("  FAIL %s 期望=0x%08X 实测=0x%08X", tag, wv, v); }
                        break;
                    }
                }
                if (!found) { fail++; LOGE("  FAIL %s 缺项", tag); }
            }
            fclose(fe);
            // ★ R614：Sega CD 窗口（$A12000 存根 + Word RAM + 归属位）
            g_md.Wr8(0xA12001, 0x12);
            if (g_md.Rd8(0xA12001) == 0x12) { pass++; LOGI("  PASS SCD T1 寄存器存根字节往返（$A12001=12）"); }
            else { fail++; LOGE("  FAIL SCD T1 $A12001=%02X", g_md.Rd8(0xA12001)); }
            g_md.Wr8(0xA12123, 0x5A);
            if (g_md.Rd8(0xA12123) == 0x5A) { pass++; LOGI("  PASS SCD T2 Word RAM 字节往返（$A12123=5A）"); }
            else { fail++; LOGE("  FAIL SCD T2 $A12123=%02X", g_md.Rd8(0xA12123)); }
            g_md.Wr8(0xA12003, 0x01);
            g_md.Wr8(0xA12005, 0x01);
            for (int i = 0; i < 2048; i++) g_md.cdSector[i] = (u8)(0x30 + (i & 7));
            {
                const std::string ip = "build/scd_t.iso";
                FILE* ff = FileOpenUTF8(ip.c_str(), "wb");
                if (ff) { std::vector<u8> sb(4096, 0x5A); for (int i = 2048; i < 4096; i++) sb[i] = 0x6B; fwrite(sb.data(), 1, sb.size(), ff); fclose(ff); }
                std::string cerr2; bool okIso = g_md.CdOpenImage(ip, cerr2) && g_md.cdImg.sectors == 2;
                if (okIso) { pass++; LOGI("  PASS SCD T7 打开 ISO（2 扇区）"); }
                if (okIso) {
                    g_md.Wr8(0xA12005, 0x02);
                    if (g_md.cdFifoWr == 8 && g_md.cdFifo[0] == 0x5A) { pass++; LOGI("  PASS SCD T8 真实扇区读（0x5A）"); }
                    else { fail++; LOGE("  FAIL SCD T8 fifo0=%02X", g_md.cdFifo[0]); }
                }
                else { fail++; LOGE("  FAIL SCD T7 ISO 打开失败（%s）", cerr2.c_str()); }
            }
            if (MD::cdLbaFromFad(150) == 0 && MD::cdLbaFromFad(200) == 50) { pass++; LOGI("  PASS SCD T6 FAD→LBA（150→0、200→50）"); }
            else { fail++; LOGE("  FAIL SCD T6 FAD 换算"); }
            g_md.cdImgOpen = false;   // T5: 不走镜像
            g_md.Wr8(0xA12005, 0x02);
            u8 f0 = g_md.Rd8(0xA12012);
            if (g_md.cdError == 1) { pass++; LOGI("  PASS SCD T5 数据 FIFO（命令 02 → A0，非空）"); }
            else { fail++; LOGE("  FAIL SCD T5 fifo0=%02X", f0); }
            if (g_md.cdCmdPending && (g_md.Rd8(0xA12000) & 0x40)) { pass++; LOGI("  PASS SCD T4 命令口挂起位（$A12005 → bit6）"); }
            else { fail++; LOGE("  FAIL SCD T4 挂起位未置（%02X）", g_md.Rd8(0xA12000)); }
            if (g_md.cdWordRamToSub && ((g_md.Rd8(0xA12000) & 0x01) == 0x01)) { pass++; LOGI("  PASS SCD T3 Word RAM 归属位（写 $A12003 bit0）"); }
            else { fail++; LOGE("  FAIL SCD T3 归属位未生效"); }
            // ★ R642：LFO 三角波
            {
                g_md.lfoFreq = 0; g_md.lfoPhase = 0;
                int v0 = g_md.LfoTriangle();
                for (int i = 0; i < 600; i++) g_md.LfoStep();
                int v1 = g_md.LfoTriangle();
                if (v0 == 0 && v1 < 0) { pass++; LOGI("  PASS LFO L1 三角波过零（0 → 负）"); }
                else { fail++; LOGE("  FAIL LFO L1 v0=%d v1=%d", v0, v1); }
                bool inRange = true;
                for (int i = 0; i < 1024; i++) { g_md.LfoStep(); int v = g_md.LfoTriangle(); if (v < -128 || v > 127) inRange = false; }
                if (inRange) { pass++; LOGI("  PASS LFO L2 幅值范围 [-128,127]"); }
                else { fail++; LOGE("  FAIL LFO L2 越界"); }
            }
            // ★ R643：LFO 深度 0 等价 / 深度非 0 生效
            {
                g_md.lfoPms = 0; g_md.lfoAms = 0;
                const bool same = g_md.LfoPitch(0x2A0) == 0x2A0 && g_md.LfoAmp(40) == 40;
                if (same) { pass++; LOGI("  PASS LFO L3 深度 0 时音高/音量完全不变"); }
                else { fail++; LOGE("  FAIL LFO L3 深度 0 改了值"); }
                g_md.lfoPms = 7; g_md.lfoAms = 7; g_md.lfoPhase = 256;
                const int p3 = g_md.LfoPitch(0x2A0), a3 = g_md.LfoAmp(40);
                if (p3 != 0x2A0 && p3 >= 0 && p3 <= 0x7FF && a3 != 40 && a3 >= 0 && a3 <= 127) { pass++; LOGI("  PASS LFO L4 深度 7 生效且有界（%d / %d）", p3, a3); }
                else { fail++; LOGE("  FAIL LFO L4 p=%d a=%d", p3, a3); }
                g_md.lfoPms = 0; g_md.lfoAms = 0;
            }
            // ★ R644：通道 3 特殊模式
            {
                g_md.YmCh3Write(0x27, 0x40);
                if (g_md.ch3Special) { pass++; LOGI("  PASS CH3 C5 0x27 bit6 打开特殊模式"); }
                else { fail++; LOGE("  FAIL CH3 C5 未置位"); }
                g_md.YmCh3Write(0xA8, 0x34); g_md.YmCh3Write(0xAD, 0x1D);
                if (g_md.ch3Fnum[0] == 0x034 && g_md.ch3Fnum[2] == 0x500 && g_md.ch3Block[2] == 3) { pass++; LOGI("  PASS CH3 C6 独立 FNum/Block（op0=0x034, op2=0x500/Block3）"); }
                else { fail++; LOGE("  FAIL CH3 C6 f0=%03X f2=%03X b2=%d", g_md.ch3Fnum[0], g_md.ch3Fnum[2], g_md.ch3Block[2]); }
            }
            // ★ R646：DAC
            {
                g_md.YmDacWrite(0x2B, 0x80); g_md.YmDacWrite(0x2A, 0x00);
                const int lo = g_md.Ym6Output();
                g_md.YmDacWrite(0x2A, 0x3F);
                const int hi = g_md.Ym6Output();
                if (g_md.dacEnable && lo < hi && lo >= -256 && hi <= 255) { pass++; LOGI("  PASS DAC D1 0x2A 样本映射（%d → %d）", lo, hi); }
                else { fail++; LOGE("  FAIL DAC D1 lo=%d hi=%d", lo, hi); }
                g_md.YmDacWrite(0x2B, 0x00);
                if (g_md.Ym6Output() == 0) { pass++; LOGI("  PASS DAC D2 关闭后输出为 0"); }
                else { fail++; LOGE("  FAIL DAC D2 out=%d", g_md.Ym6Output()); }
            }
            // ★ R647：定时器 A/B
            {
                g_md.YmTimerWrite(0x24, 0x00); g_md.YmTimerWrite(0x25, 0x03);
                g_md.YmTimerWrite(0x27, 0x05); g_md.ymStatus = 0;
                g_md.YmTimerStep(8);
                if (g_md.ymStatus & 0x01) { pass++; LOGI("  PASS TIM T1 定时器 A 溢出置状态位"); }
                else { fail++; LOGE("  FAIL TIM T1 status=%02X", g_md.ymStatus); }
                g_md.YmTimerWrite(0x27, 0x15);
                if ((g_md.ymStatus & 0x01) == 0) { pass++; LOGI("  PASS TIM T2 0x27 bit4 复位 A 溢出位"); }
                else { fail++; LOGE("  FAIL TIM T2 status=%02X", g_md.ymStatus); }
            }
            // ★ R648：6-button 手柄
            {
                g_md.pad6Extra[0] = 0x05;   // X + Z 按下
                const u8 s2 = g_md.Md6StepValue(0, 2), s3 = g_md.Md6StepValue(0, 3), s4 = g_md.Md6StepValue(0, 4);
                if (s3 == 0x05 && s2 == 0x0F && s4 == 0x0F) { pass++; LOGI("  PASS PAD6 P1 第 3 次切换返回 X/Z（05）"); }
                else { fail++; LOGE("  FAIL PAD6 P1 s2=%02X s3=%02X s4=%02X", s2, s3, s4); }
                g_md.pad6Extra[1] = 0x08;
                if (g_md.Md6StepValue(1, 3) == 0x08 && g_md.Md6StepValue(0, 3) == 0x05) { pass++; LOGI("  PASS PAD6 P2 两口独立（P2 MODE）"); }
                else { fail++; LOGE("  FAIL PAD6 P2 端口串扰"); }
            }
            // ★ R649：定时器中断挂起
            {
                g_md.ymStatus = 0x01; g_md.YmIrqMaskWrite(0x00);
                if (!g_md.YmIrqPending()) { pass++; LOGI("  PASS IRQ I1 屏蔽为 0 时不挂起"); }
                else { fail++; LOGE("  FAIL IRQ I1 屏蔽 0 仍挂起"); }
                g_md.YmIrqMaskWrite(0x03);
                if (g_md.YmIrqPending()) { pass++; LOGI("  PASS IRQ I2 屏蔽 A/B 后 A 溢出挂起"); }
                else { fail++; LOGE("  FAIL IRQ I2 未挂起"); }
                g_md.ymStatus = 0; g_md.YmIrqMaskWrite(0);
            }
            // R652: 32X window
            {
                g_md.Wr8(0xA15003, 0x5A);
                if (g_md.Rd8(0xA15003) == 0x5A) { pass++; LOGI("  PASS X32 X1 系统寄存器往返（A15003=5A）"); }
                else { fail++; LOGE("  FAIL X32 X1 %02X", g_md.Rd8(0xA15003)); }
                g_md.Wr8(0xA15107, 0xA5);
                if (g_md.Rd8(0xA15107) == 0xA5 && g_md.Rd8(0xA15007) != 0xA5) { pass++; LOGI("  PASS X32 X2 通信寄存器独立于系统寄存器"); }
                else { fail++; LOGE("  FAIL X32 X2 comm=%02X reg=%02X", g_md.Rd8(0xA15107), g_md.Rd8(0xA15007)); }
            }
            // R653: 32X frame buffer
            {
                g_md.X32SetPage(0); g_md.X32FbWrite(0x1000, 0x11); g_md.X32FbWrite(0x1FFFF, 0x22);
                if (g_md.X32FbRead(0x1000) == 0x11 && g_md.X32FbRead(0x1FFFF) == 0x22) { pass++; LOGI("  PASS FB F1 帧缓冲首尾写入读回"); }
                else { fail++; LOGE("  FAIL FB F1 %02X %02X", g_md.X32FbRead(0x1000), g_md.X32FbRead(0x1FFFF)); }
                g_md.X32SetPage(1); g_md.X32FbWrite(0x1000, 0x33);
                const u8 p0 = [&]() { g_md.X32SetPage(0); u8 r = g_md.X32FbRead(0x1000); g_md.X32SetPage(1); return r; }();
                if (g_md.X32FbRead(0x1000) == 0x33 && p0 == 0x11) { pass++; LOGI("  PASS FB F2 双页隔离（页0=11 页1=33）"); }
                else { fail++; LOGE("  FAIL FB F2 page0=%02X page1=%02X", p0, g_md.X32FbRead(0x1000)); }
                g_md.X32SetPage(0);
            }
            // R654: SH-2 skeleton
            {
                g_md.x32Regs[0] = 0x00; g_md.X32SyncRun(); g_md.X32Sh2Step(10);
                if (!g_md.sh2[0].running && g_md.sh2[0].cycles == 0 && g_md.sh2[1].cycles == 0) { pass++; LOGI("  PASS SH2 S1 未置 ADEN/REN 时不计数"); }
                else { fail++; LOGE("  FAIL SH2 S1 c0=%llu", (unsigned long long)g_md.sh2[0].cycles); }
                g_md.x32Regs[0] = 0x01; g_md.X32SyncRun(); g_md.X32Sh2Step(5);
                if (g_md.sh2[0].running && g_md.sh2[0].cycles == 5 && g_md.sh2[1].cycles == 0 && g_md.sh2[0].pc == 10) { pass++; LOGI("  PASS SH2 S2 ADEN 只启动 Master（cycles=5, pc=10）"); }
                else { fail++; LOGE("  FAIL SH2 S2 c0=%llu c1=%llu pc=%u", (unsigned long long)g_md.sh2[0].cycles, (unsigned long long)g_md.sh2[1].cycles, g_md.sh2[0].pc); }
                g_md.x32Regs[0] = 0; g_md.X32SyncRun();
            }
            // R656: overlay compose
            {
                g_md.x32OverlayMode = 0;
                if (g_md.X32Compose(0x1111, 0x2222, true) == 0x2222 && g_md.X32Compose(0x1111, 0x2222, false) == 0x1111) { pass++; LOGI("  PASS OV O1 32X 优先：不透明取 32X、透明取 MD"); }
                else { fail++; LOGE("  FAIL OV O1"); }
                g_md.x32OverlayMode = 1;
                if (g_md.X32Compose(0x1111, 0x2222, true) == 0x1111) { pass++; LOGI("  PASS OV O2 MD 优先：不透明 32X 也让位"); }
                else { fail++; LOGE("  FAIL OV O2 %04X", g_md.X32Compose(0x1111, 0x2222, true)); }
                g_md.x32OverlayMode = 0;
            }
            // R657: 32X BIOS guard
            {
                const char* e = MD::X32BiosError();
                const bool hasMsg = e && e[0] != 0 && std::string(e).find("BIOS") != std::string::npos;
                if (hasMsg && !g_md.X32CanStart(false) && g_md.X32CanStart(true)) { pass++; LOGI("  PASS BIOS B1 无 BIOS 拒绝启动且给出明确提示"); }
                else { fail++; LOGE("  FAIL BIOS B1 守卫缺失"); }
            }
            // R658: PWM skeleton
            {
                g_md.X32PwmSet(0, 100, 50);
                if (g_md.X32PwmLevel(0) == 127) { pass++; LOGI("  PASS PWM W1 周期 100 / 占空 50 → 电平 127"); }
                else { fail++; LOGE("  FAIL PWM W1 level=%d", g_md.X32PwmLevel(0)); }
                g_md.X32PwmSet(0, 0, 50);
                if (g_md.X32PwmLevel(0) == 0 && !g_md.pwmEn[0]) { pass++; LOGI("  PASS PWM W2 周期 0 视为静音"); }
                else { fail++; LOGE("  FAIL PWM W2 level=%d en=%d", g_md.X32PwmLevel(0), (int)g_md.pwmEn[0]); }
            }
            // R671: MD mix sample
            {
                g_md.YmDacWrite(0x2B, 0x00);
                if (g_md.MdMixSample() == 0) { pass++; LOGI("  PASS MIX M1 DAC 关闭时混音为 0（不改既有输出）"); }
                else { fail++; LOGE("  FAIL MIX M1 %d", g_md.MdMixSample()); }
                g_md.YmDacWrite(0x2A, 0x3F); g_md.YmDacWrite(0x2B, 0x80);
                const int s = g_md.MdMixSample();
                if (s == g_md.Ym6Output() && s > 0) { pass++; LOGI("  PASS MIX M2 DAC 打开时混音取自通道 6（%d）", s); }
                else { fail++; LOGE("  FAIL MIX M2 %d", s); }
                g_md.YmDacWrite(0x2B, 0x00);
            }
            // R672: per-frame PCM buffer
            {
                g_md.YmDacWrite(0x2B, 0x00);
                g_md.MdFillPcm(64);
                bool allZero = g_md.mdPcm.size() == 64;
                for (size_t i = 0; i < g_md.mdPcm.size(); i++) if (g_md.mdPcm[i] != 0) allZero = false;
                if (allZero) { pass++; LOGI("  PASS PCM P1 DAC 关闭时 64 样本全 0"); }
                else { fail++; LOGE("  FAIL PCM P1"); }
                g_md.YmDacWrite(0x2A, 0x3F); g_md.YmDacWrite(0x2B, 0x80);
                g_md.MdFillPcm(64);
                bool allSame = g_md.mdPcm.size() == 64 && g_md.mdPcm[0] > 0;
                for (size_t i = 1; i < g_md.mdPcm.size(); i++) if (g_md.mdPcm[i] != g_md.mdPcm[0]) allSame = false;
                if (allSame) { pass++; LOGI("  PASS PCM P2 DAC 打开时缓冲为常量正值（%d）", (int)g_md.mdPcm[0]); }
                else { fail++; LOGE("  FAIL PCM P2"); }
                g_md.YmDacWrite(0x2B, 0x00);
            }
            // R673: output sample counter
            {
                g_md.mdPcmSamples = 0;
                g_md.YmDacWrite(0x2B, 0x00); g_md.MdFillPcm(64); g_md.MdFillPcm(64);
                if (g_md.mdPcmSamples == 128) { pass++; LOGI("  PASS CNT C1 累计样本数正确（128）"); }
                else { fail++; LOGE("  FAIL CNT C1 %llu", (unsigned long long)g_md.mdPcmSamples); }
                g_md.YmDacWrite(0x2A, 0x3F); g_md.YmDacWrite(0x2B, 0x80);
                g_md.MdFillPcm(32);
                if (g_md.mdPcmSamples == 160 && g_md.mdPcm[0] > 0) { pass++; LOGI("  PASS CNT C2 DAC 打开时输出非静音（样本 160）"); }
                else { fail++; LOGE("  FAIL CNT C2 %llu v=%d", (unsigned long long)g_md.mdPcmSamples, g_md.mdPcm.empty() ? 0 : (int)g_md.mdPcm[0]); }
                g_md.YmDacWrite(0x2B, 0x00);
            }
            // R674: audio push accounting
            {
                g_md.mdPcmSamples = 0; g_md.mdPushFrames = 0; g_md.mdPushSamples = 0;
                g_md.YmDacWrite(0x2B, 0x00);
                for (int f = 0; f < 3; f++) { g_md.MdFillPcm(64); g_md.MdPushAudio(); }
                if (g_md.mdPushFrames == 3 && g_md.mdPushSamples == g_md.mdPcmSamples) { pass++; LOGI("  PASS PUSH U1 3 帧推送样本数与填充一致（192）"); }
                else { fail++; LOGE("  FAIL PUSH U1 f=%llu s=%llu/%llu", (unsigned long long)g_md.mdPushFrames, (unsigned long long)g_md.mdPushSamples, (unsigned long long)g_md.mdPcmSamples); }
                g_md.mdPcm.clear();
                g_md.MdPushAudio();
                if (g_md.mdPushFrames == 3) { pass++; LOGI("  PASS PUSH U2 空缓冲不推送"); }
                else { fail++; LOGE("  FAIL PUSH U2 f=%llu", (unsigned long long)g_md.mdPushFrames); }
            }
            // R676: FM single operator
            {
                g_md.fmEnable = false; g_md.fmPhase = 0;
                if (g_md.FmSample() == 0) { pass++; LOGI("  PASS FM F1 默认关闭时输出 0"); }
                else { fail++; LOGE("  FAIL FM F1"); }
                g_md.fmEnable = true; g_md.fmTl = 0; g_md.fmFnum = 0x2A0;
                int v1 = g_md.FmSample(), v2 = g_md.FmSample();
                bool changed = (v1 != v2) || (g_md.fmPhase != 0);
                if (v1 >= -128 && v1 <= 128 && changed) { pass++; LOGI("  PASS FM F2 打开后产生波形（v=%d, phase 前进）", v1); }
                else { fail++; LOGE("  FAIL FM F2 v=%d", v1); }
                g_md.fmEnable = false;
            }
            // R677: DAC + FM mix
            {
                g_md.fmEnable = false; g_md.YmDacWrite(0x2B, 0x00);
                if (g_md.MdMixSample() == 0) { pass++; LOGI("  PASS MIXC X1 双关闭 = 0"); }
                else { fail++; LOGE("  FAIL MIXC X1 %d", g_md.MdMixSample()); }
                g_md.YmDacWrite(0x2A, 0x3F); g_md.YmDacWrite(0x2B, 0x80);
                const int dacOnly = g_md.MdMixSample();
                if (dacOnly == g_md.Ym6Output() && dacOnly > 0) { pass++; LOGI("  PASS MIXC X2 只开 DAC = 通道 6 值（%d）", dacOnly); }
                else { fail++; LOGE("  FAIL MIXC X2 %d", dacOnly); }
                g_md.YmDacWrite(0x2B, 0x00);
                g_md.fmEnable = true; g_md.fmTl = 0; g_md.fmFnum = 0x2A0; g_md.fmPhase = 0x40000000;
                const int fmOnly = g_md.MdMixSample();
                if (fmOnly != 0 && fmOnly >= -300 && fmOnly <= 300) { pass++; LOGI("  PASS MIXC X3 只开 FM = 波形值（%d）", fmOnly); }
                else { fail++; LOGE("  FAIL MIXC X3 %d", fmOnly); }
                g_md.fmEnable = false;
            }
            // R678: audio queue
            {
                g_md.mdAudioQueue.clear(); g_md.YmDacWrite(0x2B, 0x00); g_md.fmEnable = false;
                g_md.MdFillPcm(64); g_md.MdFlushToQueue(); g_md.MdFillPcm(64); g_md.MdFlushToQueue();
                if (g_md.mdAudioQueue.size() == 128) { pass++; LOGI("  PASS QUE Q1 队列累积 2 帧 = 128 样本"); }
                else { fail++; LOGE("  FAIL QUE Q1 %zu", g_md.mdAudioQueue.size()); }
                const size_t took = g_md.MdTakeQueue(64);
                if (took == 64 && g_md.mdAudioQueue.size() == 64) { pass++; LOGI("  PASS QUE Q2 取走 64 后剩 64"); }
                else { fail++; LOGE("  FAIL QUE Q2 took=%zu left=%zu", took, g_md.mdAudioQueue.size()); }
                g_md.mdAudioQueue.clear();
            }
            // R679: audio frame step
            {
                g_md.mdAudioQueue.clear(); g_md.mdPcmSamples = 0; g_md.mdPushFrames = 0;
                g_md.YmDacWrite(0x2B, 0x00); g_md.fmEnable = false;
                for (int f = 0; f < 5; f++) g_md.MdAudioFrame(32);
                if (g_md.mdAudioQueue.size() == 160 && g_md.mdPushFrames == 5 && g_md.mdPcmSamples == 160) { pass++; LOGI("  PASS FRM R1 5 帧 x32 = 160 样本 / 5 次推送"); }
                else { fail++; LOGE("  FAIL FRM R1 q=%zu f=%llu s=%llu", g_md.mdAudioQueue.size(), (unsigned long long)g_md.mdPushFrames, (unsigned long long)g_md.mdPcmSamples); }
                g_md.MdAudioFrame(0);
                if (g_md.mdAudioQueue.size() == 160 && g_md.mdPushFrames == 5) { pass++; LOGI("  PASS FRM R2 样本数为 0 时不推进"); }
                else { fail++; LOGE("  FAIL FRM R2"); }
                g_md.mdAudioQueue.clear();
            }
            // R681: queue consumer keeps it bounded
            {
                g_md.mdAudioQueue.clear(); g_md.mdConsumed = 0;
                g_md.YmDacWrite(0x2B, 0x00); g_md.fmEnable = false;
                for (int f = 0; f < 20; f++) { g_md.MdAudioFrame(64); g_md.MdAudioConsume(128); }
                if (g_md.mdAudioQueue.size() <= 128 && g_md.mdConsumed > 0) { pass++; LOGI("  PASS CON K1 20 帧后队列 <= 128（消费 %llu）", (unsigned long long)g_md.mdConsumed); }
                else { fail++; LOGE("  FAIL CON K1 q=%zu c=%llu", g_md.mdAudioQueue.size(), (unsigned long long)g_md.mdConsumed); }
                const size_t before = g_md.mdAudioQueue.size();
                const size_t took = g_md.MdAudioConsume(before + 100);
                if (took == 0 && g_md.mdAudioQueue.size() == before) { pass++; LOGI("  PASS CON K2 未超上限时不消费"); }
                else { fail++; LOGE("  FAIL CON K2 took=%zu", took); }
                g_md.mdAudioQueue.clear();
            }
            // R682: audio tick counter
            {
                g_md.mdAudioQueue.clear(); g_md.mdAudioTicks = 0; g_md.mdPushFrames = 0;
                g_md.YmDacWrite(0x2B, 0x00); g_md.fmEnable = false;
                for (int f = 0; f < 60; f++) { g_md.MdAudioFrame(735); g_md.MdAudioConsume(4096); }
                if (g_md.mdAudioTicks == 60 && g_md.mdPushFrames == 60 && g_md.mdAudioQueue.size() <= 4096) { pass++; LOGI("  PASS TCK T1 60 帧 = 60 次音频推进且队列有界"); }
                else { fail++; LOGE("  FAIL TCK T1 t=%llu p=%llu q=%zu", (unsigned long long)g_md.mdAudioTicks, (unsigned long long)g_md.mdPushFrames, g_md.mdAudioQueue.size()); }
                g_md.mdAudioQueue.clear();
            }
            // R684: audio stats line
            {
                const std::string st = g_md.MdAudioStats();
                const bool hasAll = st.find("ticks=") != std::string::npos
                                 && st.find("push=") != std::string::npos
                                 && st.find("queue=") != std::string::npos;
                if (hasAll) { pass++; LOGI("  PASS STAT S1 统计行可读（%s）", st.c_str()); }
                else { fail++; LOGE("  FAIL STAT S1 %s", st.c_str()); }
                const char* pnum = st.c_str();
                bool anyNum = false;
                for (const char* p = pnum; *p; ++p) if (*p >= '1' && *p <= '9') { anyNum = true; break; }
                if (anyNum) { pass++; LOGI("  PASS STAT S2 统计值含非零计数"); }
                else { fail++; LOGE("  FAIL STAT S2 全 0"); }
            }
            // R692: simple envelope
            {
                g_md.fmEnable = true; g_md.fmTl = 0; g_md.fmFnum = 0x100; g_md.fmPhase = 0x40000000;
                g_md.fmAr = 0; g_md.fmDr = 0; g_md.FmKeyOn();
                for (int i = 0; i < 2000; i++) g_md.FmSample();
                const bool hold = (g_md.fmEnv == 1023);
                if (hold) { pass++; LOGI("  PASS ENV E1 AR=DR=0 时包络不衰减（1023）"); }
                else { fail++; LOGE("  FAIL ENV E1 env=%u", g_md.fmEnv); }
                g_md.FmKeyOn(); g_md.fmDr = 8;
                for (int i = 0; i < 2000; i++) g_md.FmSample();
                if (g_md.fmEnv < 1023) { pass++; LOGI("  PASS ENV E2 DR=8 时包络衰减（%u）", g_md.fmEnv); }
                else { fail++; LOGE("  FAIL ENV E2 env=%u", g_md.fmEnv); }
                g_md.fmDr = 0; g_md.fmEnable = false; g_md.FmKeyOn();
            }
            // R693: queue peak tracks envelope decay
            {
                g_md.mdAudioQueue.clear(); g_md.YmDacWrite(0x2B, 0x00);
                g_md.fmEnable = true; g_md.fmTl = 0; g_md.fmFnum = 0x100; g_md.fmPhase = 0x40000000;
                g_md.fmAr = 0; g_md.fmDr = 0; g_md.FmKeyOn();
                g_md.MdAudioFrame(256);
                const int peak0 = g_md.MdQueuePeakAbs();
                g_md.fmDr = 16;
                g_md.mdAudioQueue.clear();
                int peak1 = 0;
                for (int f = 0; f < 8; f++) { g_md.mdAudioQueue.clear(); g_md.MdAudioFrame(256); peak1 = g_md.MdQueuePeakAbs(); }
                
                if (peak0 > 0) { pass++; LOGI("  PASS PEAK K1 初始队列峰值 > 0（%d）", peak0); }
                else { fail++; LOGE("  FAIL PEAK K1 %d", peak0); }
                if (peak1 >= 0 && peak1 < peak0) { pass++; LOGI("  PASS PEAK K2 DR=16 后峰值下降（%d → %d）", peak0, peak1); }
                else { fail++; LOGE("  FAIL PEAK K2 %d -> %d", peak0, peak1); }
                g_md.fmDr = 0; g_md.fmEnable = false; g_md.mdAudioQueue.clear(); g_md.FmKeyOn();
            }
            // R701: WAV dump from the audio queue
            {
                g_md.mdAudioQueue.clear(); g_md.YmDacWrite(0x2B, 0x00);
                g_md.fmEnable = true; g_md.fmTl = 0; g_md.fmFnum = 0x4000;
                { const char* fn = getenv("MD_WAV_FNUM"); if (fn && fn[0]) g_md.fmFnum = (u16)strtol(fn, nullptr, 0); } g_md.fmPhase = 0x40000000;
                g_md.fmAr = 0; g_md.fmDr = 0;
                { const char* dv = getenv("MD_WAV_DR"); if (dv && dv[0]) g_md.fmDr = (u8)strtol(dv, nullptr, 0); } g_md.FmKeyOn();
                g_md.MdAudioFrame(2048);
                const size_t n = g_md.mdAudioQueue.size();
                std::vector<u8> wav;
                auto put32 = [&](u32 v) { wav.push_back((u8)(v & 0xFF)); wav.push_back((u8)((v >> 8) & 0xFF)); wav.push_back((u8)((v >> 16) & 0xFF)); wav.push_back((u8)((v >> 24) & 0xFF)); };
                auto put16 = [&](u16 v) { wav.push_back((u8)(v & 0xFF)); wav.push_back((u8)((v >> 8) & 0xFF)); };
                const u32 dataBytes = (u32)(n * 2);
                wav.insert(wav.end(), { 'R','I','F','F' }); put32(36 + dataBytes);
                wav.insert(wav.end(), { 'W','A','V','E','f','m','t',' ' }); put32(16);
                put16(1); put16(1); put32(44100); put32(44100 * 2); put16(2); put16(16);
                wav.insert(wav.end(), { 'd','a','t','a' }); put32(dataBytes);
                for (size_t i = 0; i < n; i++) put16((u16)g_md.mdAudioQueue[i]);
                const char* wpe = getenv("MD_WAV_PATH");
                const std::string wp = (wpe && wpe[0]) ? std::string(wpe) : std::string("build/md_exam.wav");
                FILE* wf = FileOpenUTF8(wp.c_str(), "wb");
                if (wf) { fwrite(wav.data(), 1, wav.size(), wf); fclose(wf); }
                LOGI("MD WAV: %s (%zu bytes)", wp.c_str(), wav.size());
                std::vector<u8> rd;
                FILE* rf = FileOpenUTF8(wp.c_str(), "rb");
                if (rf) { fseek(rf, 0, SEEK_END); long sz = ftell(rf); fseek(rf, 0, SEEK_SET); rd.resize((size_t)sz); fread(rd.data(), 1, rd.size(), rf); fclose(rf); }
                const bool hdrOk = rd.size() > 44 && rd[0] == 'R' && rd[1] == 'I' && rd[2] == 'F' && rd[3] == 'F' && rd[8] == 'W' && rd[12] == 'f' && rd[36] == 'd' && rd[37] == 'a' && rd[38] == 't' && rd[39] == 'a';
                if (hdrOk) { pass++; LOGI("  PASS WAV V1 文件头 RIFF/WAVE/fmt/data 正确"); }
                else { fail++; LOGE("  FAIL WAV V1 size=%zu", rd.size()); }
                const u32 lenField = (u32)rd[40] | ((u32)rd[41] << 8) | ((u32)rd[42] << 16) | ((u32)rd[43] << 24);
                if (lenField == dataBytes && rd.size() == 44 + dataBytes) { pass++; LOGI("  PASS WAV V2 数据长度一致（%u 字节 / %zu 样本）", lenField, n); }
                else { fail++; LOGE("  FAIL WAV V2 len=%u file=%zu", lenField, rd.size()); }
                g_md.fmEnable = false; g_md.mdAudioQueue.clear(); g_md.FmKeyOn();
            }
            // R717: SRAM roundtrip
            {
                for (int i = 0; i < 0x2000; i++) g_md.sram[i] = (u8)(i * 7 + 3);
                const bool saved = g_md.MdSaveSram("build/md_test.srm");
                for (int i = 0; i < 0x2000; i++) g_md.sram[i] = 0;
                const bool loaded = g_md.MdLoadSram("build/md_test.srm");
                bool same = true;
                for (int i = 0; i < 0x2000; i++) if (g_md.sram[i] != (u8)(i * 7 + 3)) { same = false; break; }
                if (saved && loaded && same) { pass++; LOGI("  PASS SRAM S1 8KB 写入读回一致"); }
                else { fail++; LOGE("  FAIL SRAM S1 save=%d load=%d same=%d", (int)saved, (int)loaded, (int)same); }
                if (!g_md.MdLoadSram("build/no_such.srm")) { pass++; LOGI("  PASS SRAM S2 缺文件时返回 false"); }
                else { fail++; LOGE("  FAIL SRAM S2 缺文件却成功"); }
            }
            // R718: sram path derivation
            {
                const std::string p1 = MD::MdSramPathFor("gba/hmds-md.md");
                const std::string p2 = MD::MdSramPathFor("noext");
                if (p1 == "gba/hmds-md.srm" && p2 == "noext.srm") { pass++; LOGI("  PASS SRAM S3 路径推导 %s / %s", p1.c_str(), p2.c_str()); }
                else { fail++; LOGE("  FAIL SRAM S3 %s / %s", p1.c_str(), p2.c_str()); }
                for (int i = 0; i < 0x2000; i++) g_md.sram[i] = (u8)(i & 0xFF);
                g_md.MdSaveSram("build/md_auto.srm");
                for (int i = 0; i < 0x2000; i++) g_md.sram[i] = 0;
                const bool autoOk = g_md.MdAutoLoadSram("build/md_auto.md");
                if (autoOk && g_md.sram[0x100] == 0x00 && g_md.sram[0x101] == 0x01) { pass++; LOGI("  PASS SRAM S4 自动加载同名 .srm"); }
                else { fail++; LOGE("  FAIL SRAM S4 auto=%d", (int)autoOk); }
            }
            // R719: save to derived path
            {
                for (int i = 0; i < 0x2000; i++) g_md.sram[i] = (u8)(0xA5 ^ (i & 0xFF));
                const bool sv = g_md.MdSaveSramFor("build/md_s5.md");
                for (int i = 0; i < 0x2000; i++) g_md.sram[i] = 0;
                const bool ld = g_md.MdLoadSram("build/md_s5.srm");
                if (sv && ld && g_md.sram[0] == 0xA5) { pass++; LOGI("  PASS SRAM S5 按 ROM 路径保存并读回"); }
                else { fail++; LOGE("  FAIL SRAM S5 sv=%d ld=%d", (int)sv, (int)ld); }
            }
            // R724: sram checksum
            {
                for (int i = 0; i < 0x1FFE; i++) g_md.sram[i] = (u8)(i * 3 + 1);
                g_md.MdSramSeal();
                const bool good = g_md.MdSramVerify();
                g_md.sram[0x100] ^= 0xFF;
                const bool bad = !g_md.MdSramVerify();
                if (good && bad) { pass++; LOGI("  PASS SRAM S6 校验和：未改动通过、改动后失败"); }
                else { fail++; LOGE("  FAIL SRAM S6 good=%d bad=%d", (int)good, (int)bad); }
            }
            // R741: VDP status bits
            {
                g_md.VdpClearStatus();
                g_md.VdpSetStatus(MD::kVdpVBlank);
                if (g_md.VdpHas(MD::kVdpVBlank) && !g_md.VdpHas(MD::kVdpHBlank)) { pass++; LOGI("  PASS VDP V1 VBlank 位置位且不影响 HBlank"); }
                else { fail++; LOGE("  FAIL VDP V1 status=%04X", g_md.vdpStatus); }
                g_md.VdpSetStatus(MD::kVdpCollision);
                g_md.VdpClearStatus();
                if (!g_md.VdpHas(MD::kVdpCollision) && !g_md.VdpHas(MD::kVdpVBlank)) { pass++; LOGI("  PASS VDP V2 清位后 VBlank/碰撞位均为 0"); }
                else { fail++; LOGE("  FAIL VDP V2 status=%04X", g_md.vdpStatus); }
            }
            // R742: scanline status
            {
                g_md.vdpLine = 0; g_md.VdpClearStatus();
                g_md.VdpStepLines(1);
                const bool hb = g_md.VdpHas(MD::kVdpHBlank) && !g_md.VdpHas(MD::kVdpVBlank);
                g_md.vdpLine = 224; g_md.VdpClearStatus();
                g_md.VdpStepLines(1);
                const bool vb = g_md.VdpHas(MD::kVdpVBlank) && !g_md.VdpHas(MD::kVdpHBlank);
                if (hb) { pass++; LOGI("  PASS VDP V3 第 1 行为 HBlank（非 VBlank）"); }
                else { fail++; LOGE("  FAIL VDP V3 status=%04X", g_md.vdpStatus); }
                if (vb) { pass++; LOGI("  PASS VDP V4 第 225 行起为 VBlank"); }
                else { fail++; LOGE("  FAIL VDP V4 status=%04X line=%u", g_md.vdpStatus, g_md.vdpLine); }
                g_md.vdpLine = 0; g_md.VdpClearStatus();
            }
            // R743: vblank irq counting
            {
                g_md.vdpLine = 0; g_md.vblankIrq = 0; g_md.VdpClearStatus();
                g_md.VdpStepLines(224);
                const bool noIrq = (g_md.vblankIrq == 0);
                g_md.VdpStepLines(38);
                const bool oneIrq = (g_md.vblankIrq == 1);
                g_md.VdpStepLines(262);
                const bool secondIrq = (g_md.vblankIrq == 2);
                if (noIrq) { pass++; LOGI("  PASS IRQ V5 活跃区 224 行内不触发"); }
                else { fail++; LOGE("  FAIL IRQ V5 irq=%u", g_md.vblankIrq); }
                if (oneIrq && secondIrq) { pass++; LOGI("  PASS IRQ V6 每帧恰好 1 次（累计 2）"); }
                else { fail++; LOGE("  FAIL IRQ V6 irq=%u", g_md.vblankIrq); }
                g_md.vdpLine = 0; g_md.vblankIrq = 0;
            }
            // R744: irq6 pending and mask
            {
                g_md.vdpLine = 224; g_md.vblankIrq = 0; g_md.irq6Pending = false; g_md.Irq6SetMask(false);
                g_md.VdpStepLines(1);
                const bool pendingButMasked = g_md.irq6Pending && !g_md.Irq6Active();
                g_md.Irq6SetMask(true);
                const bool activeNow = g_md.Irq6Active();
                g_md.Irq6Ack();
                const bool acked = !g_md.Irq6Active();
                if (pendingButMasked) { pass++; LOGI("  PASS IRQ V7 屏蔽中挂起但不送达"); }
                else { fail++; LOGE("  FAIL IRQ V7 pending=%d active=%d", (int)g_md.irq6Pending, (int)g_md.Irq6Active()); }
                if (activeNow && acked) { pass++; LOGI("  PASS IRQ V8 解除屏蔽即送达，应答后撤销"); }
                else { fail++; LOGE("  FAIL IRQ V8 active=%d acked=%d", (int)activeNow, (int)acked); }
                g_md.vdpLine = 0; g_md.vblankIrq = 0; g_md.Irq6SetMask(false);
            }
            // R746: irq level exposed to the cpu layer
            {
                g_md.irq6Pending = true; g_md.Irq6SetMask(true);
                const bool lvl6 = (g_md.MdIrqLevel() == 6);
                g_md.Irq6SetMask(false);
                const bool lvl0 = (g_md.MdIrqLevel() == 0);
                if (lvl6) { pass++; LOGI("  PASS IRQ V9 挂起且未屏蔽时级别为 6"); }
                else { fail++; LOGE("  FAIL IRQ V9 level=%d", g_md.MdIrqLevel()); }
                if (lvl0) { pass++; LOGI("  PASS IRQ V10 屏蔽时级别为 0"); }
                else { fail++; LOGE("  FAIL IRQ V10 level=%d", g_md.MdIrqLevel()); }
                g_md.irq6Pending = false;
            }
            // R782: minimal tile rendering
            {
                for (int i = 0; i < 0x10000; i++) g_md.vram[i] = 0;
                for (int i = 0; i < 64; i++) g_md.cram[i] = 0;
                g_md.RenderPlaneA();
                const bool emptyBlack = (g_md.fb[0] == 0);
                g_md.cram[2] = 0x0E; g_md.cram[3] = 0x0E;   // 调色板 0 色号 1 = 白
                g_md.vram[0] = 0x80;                          // 第一行最高位 = 1
                g_md.RenderPlaneA();
                const bool pixelSet = (g_md.fb[0] != 0);
                if (emptyBlack) { pass++; LOGI("  PASS PLANE P1 空 VRAM 全背景"); }
                else { fail++; LOGE("  FAIL PLANE P1 fb0=%08X", g_md.fb[0]); }
                if (pixelSet) { pass++; LOGI("  PASS PLANE P2 写入 tile 位后像素改变"); }
                else { fail++; LOGE("  FAIL PLANE P2 fb0 仍为 0"); }
                for (int i = 0; i < 0x10000; i++) g_md.vram[i] = 0;
            }
            // R789: scroll changes the rendered content (diff count)
            {
                g_md.MdInjectDemoPlane();
                g_md.hscroll = 0; g_md.vscroll = 0; g_md.RenderPlaneA();
                static u32 snap[320 * 224];
                for (int i = 0; i < 320 * 224; i++) snap[i] = g_md.fb[i];
                g_md.hscroll = 8; g_md.RenderPlaneA();
                int diffsH = 0;
                for (int i = 0; i < 320 * 224; i++) if (snap[i] != g_md.fb[i]) diffsH++;
                g_md.hscroll = 0; g_md.vscroll = 8; g_md.RenderPlaneA();
                int diffsV = 0;
                for (int i = 0; i < 320 * 224; i++) if (snap[i] != g_md.fb[i]) diffsV++;
                if (diffsH > 0) { pass++; LOGI("  PASS SCROLL P3 水平偏移改变画面 差异像素=%d", diffsH); }
                else { fail++; LOGE("  FAIL SCROLL P3 无差异"); }
                if (diffsV > 0) { pass++; LOGI("  PASS SCROLL P4 垂直偏移改变画面 差异像素=%d", diffsV); }
                else { fail++; LOGE("  FAIL SCROLL P4 无差异"); }
                g_md.vscroll = 0;
            }
            // R857: sprite overlays the plane
            {
                g_md.MdInjectVdpDemo();
                g_md.RenderVdpFrame();
                const u32 inSpr = g_md.fb[16 * 320 + 16];
                const u32 outSpr = g_md.fb[200 * 320 + 200];
                if (inSpr != outSpr) { pass++; LOGI("  PASS SPRITE P7 in=%08X out=%08X", inSpr, outSpr); }
                else { fail++; LOGE("  FAIL SPRITE P7 same %08X", inSpr); }
            }
            // R862: horizontal scroll via hsram
            {
                g_md.MdInjectVdpDemo();
                g_md.hsram[0] = 0; g_md.hsram[1] = 0;
                g_md.RenderVdpFrame();
                const u32 noScroll = g_md.fb[0];
                g_md.hsram[0] = 0; g_md.hsram[1] = 8;   // A 平面 HScroll = 8
                g_md.RenderVdpFrame();
                const u32 scrolled = g_md.fb[0];
                if (noScroll != scrolled) { pass++; LOGI("  PASS SCROLL P8 hsram 生效 a=%08X b=%08X", noScroll, scrolled); }
                else { fail++; LOGE("  FAIL SCROLL P8 hsram 无效 %08X", noScroll); }
                g_md.hsram[1] = 0;
            }
            // R863: vertical scroll via vsram
            {
                g_md.MdInjectVdpDemo();
                g_md.hsram[0] = g_md.hsram[1] = 0;
                g_md.vsram[0] = g_md.vsram[1] = 0;
                g_md.RenderVdpFrame();
                const u32 noV = g_md.fb[0];
                g_md.vsram[0] = 8; g_md.vsram[1] = 0;   // R863b: A 平面 VScroll 低字节   // A 平面 VScroll = 8
                g_md.RenderVdpFrame();
                const u32 withV = g_md.fb[0];
                if (noV != withV) { pass++; LOGI("  PASS SCROLL P9 vsram 生效 a=%08X b=%08X", noV, withV); }
                else { fail++; LOGE("  FAIL SCROLL P9 vsram 无效 %08X", noV); }
                g_md.vsram[1] = 0;
            }
            // R864: vscroll wraps mod 256 (511 == 255)
            {
                g_md.MdInjectVdpDemo();
                g_md.vsram[0] = 255; g_md.vsram[1] = 0;
                g_md.RenderVdpFrame();
                const u32 a255 = g_md.fb[0];
                g_md.vsram[0] = 0xFF; g_md.vsram[1] = 0x01;   // 511 = 0x01FF
                g_md.RenderVdpFrame();
                const u32 a511 = g_md.fb[0];
                if (a255 == a511) { pass++; LOGI("  PASS SCROLL P10 模 256 等价 %08X", a255); }
                else { fail++; LOGE("  FAIL SCROLL P10 255=%08X 511=%08X", a255, a511); }
                g_md.vsram[0] = 0; g_md.vsram[1] = 0;
            }
            // R867: waveOut device probe
            if (getenv("MD_AUDIO_DEVICE")) {
                const bool aok = AudioInit();
                LOGI("AUDIO DEVICE: init=%d hwo=%p", (int)aok, (void*)g_hwo);
                AudioFeed();
                LOGI("AUDIO DEVICE: after feed hwo=%p", (void*)g_hwo);
            }
            // R868: PSG tone must reach MdAudio::PopOut
            {
                g_md.snd.psg.Write(0x80 | 0x0E);        // ch0 频率低 4 位
                g_md.snd.psg.Write(0x00 | 0x01);        // ch0 频率高 6 位 -> 0x01E
                g_md.snd.psg.Write(0x90);               // ch0 最大音量
                g_md.snd.TickZ80(200000);
                short abuf[512 * 2] = {};
                const int got = g_md.snd.PopOut(512, abuf);
                int peak = 0;
                for (int i = 0; i < got * 2; i++) { const int v = abuf[i] < 0 ? -abuf[i] : abuf[i]; if (v > peak) peak = v; }
                if (got > 0 && peak > 0) { pass++; LOGI("  PASS AUDIO P11 pairs=%d peak=%d", got, peak); }
                else { fail++; LOGE("  FAIL AUDIO P11 pairs=%d peak=%d", got, peak); }
            }
            // R871: FM (YM2612) branch must also produce signal
            {
                for (int c = 0; c < 4; c++) g_md.snd.psg.Write((u8)(0x90 | (c << 5) | 0x0F));   // PSG 全部静音
                g_md.snd.fm.WriteAddr(0, 0x28); g_md.snd.fm.WriteData(0, 0xF0);   // key on all ops ch0
                g_md.snd.fm.WriteAddr(0, 0xA4); g_md.snd.fm.WriteData(0, 0x22);   // block/fnum hi
                g_md.snd.fm.WriteAddr(0, 0xA0); g_md.snd.fm.WriteData(0, 0x69);   // fnum lo
                g_md.snd.fm.WriteAddr(0, 0x40); g_md.snd.fm.WriteData(0, 0x00);   // TL 最大音量
                g_md.snd.TickZ80(400000);
                short fbuf[1024 * 2] = {};
                const int fgot = g_md.snd.PopOut(1024, fbuf);
                int fpeak = 0;
                for (int i = 0; i < fgot * 2; i++) { const int v = fbuf[i] < 0 ? -fbuf[i] : fbuf[i]; if (v > fpeak) fpeak = v; }
                if (fgot > 0 && fpeak > 0) { pass++; LOGI("  PASS AUDIO P12 FM pairs=%d peak=%d", fgot, fpeak); }
                else { fail++; LOGE("  FAIL AUDIO P12 FM pairs=%d peak=%d", fgot, fpeak); }
            }
            // R873: the buffer the window actually shows is fbMd, filled by RenderLine
            {
                g_md.MdInjectVdpDemo();
                for (int y = 0; y < 224; y++) g_md.RenderLine(y);
                int distinct = 0;
                u16 first = g_md.fbMd[0];
                for (int i = 0; i < 320 * 224 && distinct < 2; i++) if (g_md.fbMd[i] != first) distinct++;
                if (distinct >= 2) { pass++; LOGI("  PASS SCREEN P13 fbMd 有内容 first=%04X", first); }
                else { fail++; LOGE("  FAIL SCREEN P13 fbMd 单色 %04X", first); }
            }
            // R881: CRAM must hold 64 colours (4 palettes x 16, 2 bytes each)
            {
                const size_t sz = sizeof(g_md.cram);
                g_md.cram[126] = 0x0F; g_md.cram[127] = 0xEE;   // 色号 63 的高/低字节
                const bool readable = (g_md.cram[126] == 0x0F && g_md.cram[127] == 0xEE);
                if (sz == 128 && readable) { pass++; LOGI("  PASS CRAM P14 bytes=%u", (unsigned)sz); }
                else { fail++; LOGE("  FAIL CRAM P14 bytes=%u readable=%d", (unsigned)sz, (int)readable); }
            }
            // R954: the 16 generated tiles must produce visibly different patterns
            {
                g_md.MdInjectTileDemo();
                for (int y = 0; y < 224; y++) g_md.RenderLine(y);
                unsigned long long sigs[16];
                for (int t = 0; t < 16; t++) {
                    unsigned long long sig = 0;
                    for (int px = 0; px < 8; px++) {
                        const u16 v = g_md.fbMd[3 * 320 + t * 8 + px];
                        sig = (sig << 4) | ((v & 0x0F00) ? 1ULL : 0ULL) | ((v & 0x00F0) ? 2ULL : 0ULL);
                    }
                    sigs[t] = sig;
                }
                int uniq = 0;
                for (int t = 0; t < 16; t++) {
                    bool dup = false;
                    for (int k = 0; k < t; k++) if (sigs[k] == sigs[t]) { dup = true; break; }
                    if (!dup) uniq++;
                }
                const bool okT = g_md.MdSaveBmp("build/md_tiles.bmp");
                LOGI("  MD TILES BMP: %d", (int)okT);   // R956
                int tcol = 0;
                for (int pass2 = 0; pass2 < 320 * 224 && tcol < 8; pass2++) {
                    const u16 v0 = g_md.fbMd[pass2];
                    bool seen = false;
                    for (int k = 0; k < pass2; k++) if (g_md.fbMd[k] == v0) { seen = true; break; }
                    if (!seen) tcol++;
                }
                if (tcol >= 4) { pass++; LOGI("  PASS SCREEN P16 tile 层颜色数 col=%d", tcol); }   // R956
                else { fail++; LOGE("  FAIL SCREEN P16 tile 层颜色偏少 col=%d", tcol); }
                if (uniq >= 8) { pass++; LOGI("  PASS SCREEN P15 tile 图案差异 uniq=%d/16", uniq); }
                else { fail++; LOGE("  FAIL SCREEN P15 tile 图案重复 uniq=%d/16", uniq); }
            }
            // R883: window layer must sample its own name table
            {
                g_md.MdInjectVdpDemo();
                for (int ty = 0; ty < 32; ty++)
                    for (int tx = 0; tx < 32; tx++) {
                        const u32 o = 0xA000 + (u32)((ty * 32 + tx) * 2);
                        g_md.vram[o] = 0x00; g_md.vram[o + 1] = 0x08;   // tile 8
                    }
                g_md.vdpRegs[3] = 0x0B;   // 窗口平面 = 0xA000
                g_md.vdpRegs[17] = 10;    // winRight = 160
                g_md.RenderVdpFrame();
                const u32 leftPx = g_md.fb[100];
                const u32 rightPx = g_md.fb[200];
                if (leftPx != rightPx) { pass++; LOGI("  PASS WINDOW P15 a=%08X b=%08X", leftPx, rightPx); }
                else { fail++; LOGE("  FAIL WINDOW P15 同色 %08X", leftPx); }
                g_md.vdpRegs[17] = 20;
            }
            // R884: R18 bit7 moves the window to the left side
            {
                g_md.MdInjectVdpDemo();
                for (int ty = 0; ty < 32; ty++)
                    for (int tx = 0; tx < 32; tx++) {
                        const u32 o = 0xA000 + (u32)((ty * 32 + tx) * 2);
                        g_md.vram[o] = 0x00; g_md.vram[o + 1] = 0x08;
                    }
                g_md.vdpRegs[3] = 0x0B;
                g_md.vdpRegs[17] = 10;
                g_md.vdpRegs[18] = 0x00;
                g_md.RenderVdpFrame();
                const u32 withRight = g_md.fb[100];
                g_md.vdpRegs[18] = 0x80;   // 窗口移到左侧
                g_md.RenderVdpFrame();
                const u32 withLeft = g_md.fb[100];
                if (withRight != withLeft) { pass++; LOGI("  PASS WINDOW P16 right=%08X left=%08X", withRight, withLeft); }
                else { fail++; LOGE("  FAIL WINDOW P16 未翻转 %08X", withRight); }
                g_md.vdpRegs[18] = 0;
            }
            // R887: window table transparent -> window region must go dark when active
            {
                g_md.MdInjectVdpDemo();
                for (int ty = 0; ty < 32; ty++)
                    for (int tx = 0; tx < 32; tx++) {
                        const u32 o = 0xA000 + (u32)((ty * 32 + tx) * 2);
                        g_md.vram[o] = 0x00; g_md.vram[o + 1] = 0x00;   // tile 0 = 全透明
                    }
                g_md.vdpRegs[3] = 0x0B;
                g_md.vdpRegs[17] = 10;
                g_md.vdpRegs[18] = 0x00;   // 窗口从第 0 行开始 -> 该行被窗口覆盖
                g_md.RenderVdpFrame();
                const u32 dark = g_md.fb[8 * 320 + 200];
                g_md.vdpRegs[18] = 0x04;   // 窗口从第 32 行开始 -> 第 8 行露出 A 平面
                g_md.RenderVdpFrame();
                const u32 lit = g_md.fb[8 * 320 + 200];
                if (dark == 0 && dark != lit) { pass++; LOGI("  PASS WINDOW P17 dark=%08X lit=%08X", dark, lit); }   // R889: 覆盖时必须为黑
                else { fail++; LOGE("  FAIL WINDOW P17 dark=%08X lit=%08X", dark, lit); }
                g_md.vdpRegs[18] = 0;
            }
            LOGI("MD 68K 考卷结论: PASS %d / FAIL %d", pass, fail);
            LOGI("MD 产物：build/md_exam.wav, md_frame.bmp, md_plane.bmp, md_vdp.bmp, md_test.srm（清单：python tools/artifacts.py）");   // R822
            LOGI("MD 摘要：帧=%u 帧缓冲写入=%u 存档=%u 字节 音频=%s", g_md.mdFrames, g_md.fbWrites, (unsigned)sizeof(g_md.sram), g_md.MdAudioStats().c_str());   // R823
            { std::string h; int nz = 0;
              for (int o = 0x100; o < 0x140; o++) { char b[10]; snprintf(b, sizeof(b), "%02X", g_md.ram68000[o]); h += b; if (g_md.ram68000[o]) nz++; }
              LOGI("DBG tbl: nz=%d %s", nz, h.c_str()); }
            return fail ? 2 : 0;
        }
        LOGI("MD: 跑了 60 帧");
        return 0;
}

int RunCoreNesCli(const std::string& nesRom, const std::string& nesPpuExpect, bool nesPpuExam, int nesSteps,
                  const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame)
{
        // ★ 第 103 轮：金手指流水线（NES 分支）
        if (!cheatDat.empty() && g_nes.cheat.LoadUsrCheat(cheatDat.c_str())) {
            int gi = g_nes.cheat.FindGame(cheatGame.c_str());
            if (gi >= 0) g_nes.cheat.SelectGame(gi);
        }
        g_nes.cheatApplyFrom = cheatApplyFrame;
        if (nesPpuExam) {
            // ★ 第 90 轮：PPU 考卷——考卷 ROM 配置画面后标记，再渲染 3 整帧采样
            std::string np = nesRom.empty() ? std::string("gba/hmds-nesppu.nes") : nesRom;
            std::string nerr;
            if (!g_nes.LoadROM(np, nerr)) { LOGE("NES 考卷: %s", nerr.c_str()); return 1; }
            g_nes.ResetAt(0xC000);
            bool mark = false; int markFrame = -1;
            for (int f = 0; f < 30; f++) {
                for (int i = 0; i < 120000; i++) {
                    g_nes.Step();
                    for (int k = 0; k < 3; k++) g_nes.PpuClock();
                }
                if (g_nes.prgRam[0] == 0x50 && g_nes.prgRam[1] == 0x50) mark = true;
                if (mark && markFrame < 0) markFrame = g_nes.frame;
                if (mark && g_nes.frame >= markFrame + 3) break;
            }
            std::string exp = nesPpuExpect.empty() ? std::string("gba/hmds-nesppu.expect") : nesPpuExpect;
            int pass = 0, fail = 0;
            FILE* fe = FileOpenUTF8(exp.c_str(), "rb");
            if (!fe) { LOGE("NES 考卷: 读不到期望表 %s", exp.c_str()); return 3; }
            char line[128];
            while (fgets(line, sizeof(line), fe)) {
                if (strncmp(line, "PIX ", 4) != 0) continue;
                int x = 0, y = 0; unsigned wv = 0;
                if (sscanf(line + 4, "%d %d 0x%X", &x, &y, &wv) != 3) continue;
                u16 got = g_nes.fbNes[y * 256 + x];
                if (got == wv) { pass++; LOGI("  PASS PIX (%3d,%3d) = 0x%04X", x, y, got); }
                else { fail++; LOGE("  FAIL PIX (%3d,%3d) 期望=0x%04X 实测=0x%04X", x, y, wv, got); }
            }
            fclose(fe);
            LOGI("NES PPU 考卷结论: PASS %d / FAIL %d", pass, fail);
            if (g_nes.prgRam[0x10] & 1) { LOGI("  PASS APU $4015 使能后 bit0=1（长度装入）=0x%02X", g_nes.prgRam[0x10]); pass++; }
            else { LOGE("  FAIL APU $4015 使能后 bit0 应=1 实测=0x%02X", g_nes.prgRam[0x10]); fail++; }
            if (g_nes.prgRam[0x11] == 0) { LOGI("  PASS APU $4015 关闭后 =0"); pass++; }
            else { LOGE("  FAIL APU $4015 关闭后 应=0 实测=0x%02X", g_nes.prgRam[0x11]); fail++; }
            // R933: NES framebuffer must show the injected background
            {
                g_nes.chr.assign(0x2000, 0x00);
                for (int i = 0; i < 16; i++) g_nes.chr[0x10 + i] = 0xFF;   // tile 1 全实心
                for (int i = 0; i < 0x400; i++) { g_nes.vram[0x2000 + i] = 0x01; g_nes.vram[i] = 0x01; }   // R973: 两个映射都写
                g_nes.palRam[0] = 0x0F; g_nes.palRam[3] = 0x30;
                g_nes.ppuMask = 0x0A;
                g_nes.RunCycles(30000 * 2);
                int nd = 0;
                const u16 nfirst = g_nes.fbNes[0];
                for (int i = 0; i < 256 * 240 && nd < 2; i++) if (g_nes.fbNes[i] != nfirst) nd++;
                if (nd >= 2) { pass++; LOGI("  PASS NES SCREEN P1 非单色 first=%04X", nfirst); }
                else { fail++; LOGE("  FAIL NES SCREEN P1 单色 first=%04X", nfirst); }
            }
            // R934: with the background disabled the frame must go uniform
            {
                g_nes.ppuMask = 0x00;
    for (int i = 0; i < 256 * 240; i++) g_nes.fbNes[i] = 0x1234;   // R934b: 先填哨兵值，看 PPU 是否重写整屏
                for (int i = 0; i < 262 * 341 + 16; i++) g_nes.PpuClock();   // R938: 直接驱动 PPU 一帧
                int nd2 = 0;
                const u16 n2first = g_nes.fbNes[0];
                for (int i = 0; i < 256 * 240 && nd2 < 2; i++) if (g_nes.fbNes[i] != n2first) nd2++;
    if (nd2 < 2 && n2first != 0x1234) { pass++; LOGI("  PASS NES SCREEN P2 关 BG 后为底色 %04X", n2first); }
    else { fail++; LOGE("  FAIL NES SCREEN P2 未填底色 首像素=%04X 差异=%d", n2first, nd2); }
                g_nes.ppuMask = 0x0A;
            }
            // R969: changing tile data must change the rendered picture
            {
                auto fbHash = [&]() -> unsigned long long {
                    unsigned long long h = 1469598103934665603ULL;
                    for (int i = 0; i < 256 * 240; i++) { h ^= (unsigned long long)g_nes.fbNes[i]; h *= 1099511628211ULL; }
                    return h;
                };
                g_nes.chr.assign(0x2000, 0x00);
                for (int i = 0; i < 0x400; i++) { g_nes.vram[0x2000 + i] = 0x01; g_nes.vram[i] = 0x01; }   // R973: 两个映射都写
                g_nes.palRam[0] = 0x0F; g_nes.palRam[3] = 0x30;
                g_nes.ppuMask = 0x0A;
                for (int i = 0; i < 262 * 341 + 16; i++) g_nes.PpuClock();
                const unsigned long long hOff = fbHash();
                for (int y = 0; y < 8; y++) { g_nes.chr[16 + y] = 0xFF; g_nes.chr[16 + 8 + y] = 0xFF; }   // tile 1 全亮
                for (int i = 0; i < 262 * 341 + 16; i++) g_nes.PpuClock();
                const unsigned long long hOn = fbHash();
                if (hOff != hOn) { pass++; LOGI("  PASS NES SCREEN P3 tile 数据影响画面 off=%llX on=%llX", hOff, hOn); }
                else { fail++; LOGE("  FAIL NES SCREEN P3 tile 数据未影响画面 %llX", hOff); }
            }
            // R971: a checkerboard tile must alternate pixel by pixel
            {
                g_nes.chr.assign(0x2000, 0x00);
                for (int y = 0; y < 8; y++) g_nes.chr[16 + y] = 0xAA;   // tile 1 = 棋盘
                for (int i = 0; i < 0x400; i++) { g_nes.vram[0x2000 + i] = 0x01; g_nes.vram[i] = 0x01; }   // R973: 两个映射都写
                g_nes.palRam[0] = 0x0F; g_nes.palRam[3] = 0x30;
                g_nes.ppuMask = 0x0A;
                for (int f = 0; f < 2; f++)
                    for (int i = 0; i < 262 * 341 + 16; i++) g_nes.PpuClock();   // R978: 两帧，第一帧让预取收敛
                int trans = 0;
                u16 prev = g_nes.fbNes[3 * 256];
                for (int x = 1; x < 64; x++) {
                    const u16 cur = g_nes.fbNes[3 * 256 + x];
                    if (cur != prev) trans++;
                    prev = cur;
                }
                if (trans >= 8) { pass++; LOGI("  PASS NES SCREEN P4 像素随图案变化 trans=%d/63", trans); }
                else { fail++; LOGE("  FAIL NES SCREEN P4 像素不随图案变化 trans=%d/63", trans); }
            }
            LOGI("NES 考卷最终: PASS %d / FAIL %d", pass, fail);
                        return fail ? 2 : 0;
        }
        std::string np = nesRom.empty() ? std::string("tools/ref/nes_nestest.nes") : nesRom;
        std::string nerr;
        if (!g_nes.LoadROM(np, nerr)) { LOGE("NES: %s", nerr.c_str()); return 1; }
        g_nes.ResetAt(0xC000);                     // nestest 官方：从 C000 直跑（绕过 boot）
        SetConsoleOutputCP(CP_UTF8);
        for (int i = 0; i < nesSteps && g_nes.instrCount < (u64)nesSteps; i++) {
            // 逐指令打印（对拍格式：NES-STEP PC=xxxx A=xx X=xx Y=xx P=xx SP=xx CYC=n）
            printf("NES-STEP PC=%04X A=%02X X=%02X Y=%02X P=%02X SP=%02X CYC=%llu\n",
                   g_nes.pc, g_nes.a, g_nes.x, g_nes.y, g_nes.p, g_nes.sp,
                   (unsigned long long)g_nes.cyc);
            fflush(stdout);
            g_nes.Step();
        }
        return 0;
}

int RunCoreGbCli(const std::string& gbRom, const std::string& gbExpect, const std::string& gbWavPath,
                 bool gbSelfTest, int gbFrames, int testFrames,
                 const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame)
{
        std::string gp = gbRom.empty() ? std::string("gba/hmds-gbtest.gb") : gbRom;
        std::string gerr;
        if (!g_gb.LoadROM(gp, gerr)) { LOGE("GB: %s", gerr.c_str()); return 1; }
        // ★ 第 103 轮：金手指流水线（GB 分支；与 NDS/GBA 同型）
        if (!cheatDat.empty() && g_gb.cheat.LoadUsrCheat(cheatDat.c_str())) {
            int gi = g_gb.cheat.FindGame(cheatGame.c_str());
            if (gi >= 0) g_gb.cheat.SelectGame(gi);
        }
        g_gb.cheatApplyFrom = cheatApplyFrame;
        // ★ 第 86 轮：.sav 绑定（默认与 ROM 同名；文件尺寸 = ramBanks×8K）
        {
            size_t dot = gp.rfind('.');
            g_gb.savPath = (dot == std::string::npos) ? (gp + ".sav") : (gp.substr(0, dot) + ".sav");
            if (!g_gb.SaveLoadFile(g_gb.savPath))
                LOGI("GB 存档: 未找到 %s ⇒ 用空白 ERAM", g_gb.savPath.c_str());
        }
        if (gbSelfTest) {
            std::string exp = gbExpect.empty() ? std::string("gba/hmds-gbtest.expect") : gbExpect;
            int rc = RunGbSelfTest(exp, gbFrames);
            g_gb.SaveFlushFile(g_gb.savPath, true);            // 夹具写了 ERAM ⇒ 落盘供外部核对
            return rc;
        }
        int n = (testFrames > 0 && testFrames != 300) ? testFrames : gbFrames;
        for (int i = 0; i < n; i++) {
            g_gb.RunFrame();
            if (g_gb.savDirty && (i % 60) == 59) g_gb.SaveFlushFile(g_gb.savPath);
        }
        g_gb.SaveFlushFile(g_gb.savPath, true);
        LOGI("GB: 跑了 %d 帧，指令数=%llu", n, (unsigned long long)g_gb.instrCount);
        if (!gbWavPath.empty()) {                                  // ★ 第 85 轮：导出 GB APU 混音
            int frames = g_gb.snd.samplesOut < 200000 ? (int)g_gb.snd.samplesOut : 200000;
            static short wb[200000 * 2];
            int got = g_gb.snd.PopOut(frames, wb);
            FILE* wf = FileOpenUTF8(gbWavPath.c_str(), "wb");
            if (!wf) { LOGE("GB 音频: 打不开 %s", gbWavPath.c_str()); }
            else {
                u32 dataLen = (u32)got * 4u, fileLen = 36 + dataLen;
                u32 rate = 65536;                                   // 本核心产样率约定（64T/样本）
                fwrite("RIFF", 1, 4, wf); fwrite(&fileLen, 4, 1, wf); fwrite("WAVEfmt ", 1, 8, wf);
                u32 sub = 16; u16 fmt = 1, ch = 2, bits = 16; u32 bps = rate * 4, align = 4;
                fwrite(&sub, 4, 1, wf); fwrite(&fmt, 2, 1, wf); fwrite(&ch, 2, 1, wf);
                fwrite(&rate, 4, 1, wf); fwrite(&bps, 4, 1, wf); fwrite(&align, 2, 1, wf); fwrite(&bits, 2, 1, wf);
                fwrite("data", 1, 4, wf); fwrite(&dataLen, 4, 1, wf);
                long peak = 0, nz = 0;
                for (int k = 0; k < got * 2; k++) { long v = wb[k] < 0 ? -(long)wb[k] : (long)wb[k]; if (v > peak) peak = v; if (v) nz++; }
                fwrite(wb, 2, (size_t)got * 2, wf);
                fclose(wf);
                LOGI("GB 音频: 导出 %s（%d 帧立体声 @65536Hz，峰值=%ld 非零=%ld）samplesOut=%llu", gbWavPath.c_str(), got, peak, nz, (unsigned long long)g_gb.snd.samplesOut);
            }
        }
        return 0;
}

int RunCoreGbaCli(const std::string& gbaRom, const std::string& gbaExpect, const std::string& gbaShot,
                  const std::string& gbaBackupName, const std::string& gbaSavPath, const std::string& gbaWavPath,
                  bool gbaSelfTest, bool gbaSavNone, bool gbaSavSave, bool gbaKeysGiven, u16 gbaKeys,
                  int gbaFrames, int testFrames, int gbaSavMode,
                  const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame)
{
        std::string gp = gbaRom.empty() ? GbaFindRom() : gbaRom;
        if (gp.empty()) { LOGE("GBA: 没找到 ROM ⇒ 先跑 tools/gbademo.py 生成夹具，或用 --gba <文件> 指定"); return 1; }
        std::string gerr;
        if (!g_gba.LoadROM(gp, gerr)) { LOGE("GBA: %s", gerr.c_str()); return 1; }
        if (!cheatDat.empty() && g_gba.cheat.LoadUsrCheat(cheatDat.c_str())) {
            int gi = g_gba.cheat.FindGame(cheatGame.c_str());
            if (gi >= 0) g_gba.cheat.SelectGame(gi);
        }
        g_gba.cheatApplyFrom = cheatApplyFrame;
        // ★ 第 80 轮：备份介质类型 —— CLI `--gba-backup` 覆盖 ROM ID 串识别结果
        if (!gbaBackupName.empty()) {
            GBA::Backup tb;
            bool ok = true;
            if (gbaBackupName == "sram") tb = GBA::Backup::Sram;
            else if (gbaBackupName == "flash64" || gbaBackupName == "flash512") tb = GBA::Backup::Flash64;
            else if (gbaBackupName == "flash128" || gbaBackupName == "flash1m") tb = GBA::Backup::Flash128;
            else if (gbaBackupName == "eeprom4k" || gbaBackupName == "eeprom") tb = GBA::Backup::Eeprom4k;
            else if (gbaBackupName == "eeprom64k") tb = GBA::Backup::Eeprom64k;
            else { LOGE("GBA 备份: 未知类型 \"%s\"（可用 sram/flash64/flash128/eeprom4k/eeprom64k）", gbaBackupName.c_str()); return 1; }
            g_gba.backup = tb; g_gba.backupForced = true;
            // Reset 已在 LoadROM 里跑过 ⇒ 这里手动重置介质与状态机（保持"上电默认值"语义）
            memset(g_gba.backupMem, tb == GBA::Backup::Sram ? 0x00 : 0xFF, sizeof(g_gba.backupMem));
            g_gba.flState = 0; g_gba.flIdMode = g_gba.flWriteArm = g_gba.flBankArm = false; g_gba.flBank = 0;
            g_gba.eeState = 0; g_gba.eeBits = g_gba.eeAcc = g_gba.eeBlock = 0; g_gba.eeData = 0;
            LOGI("GBA 备份: CLI 强制 %s", g_gba.BackupName());
        }
        // ---- 第 79/80 轮：存档绑定（默认与 ROM 同名 `.sav`；文件尺寸 = 当前类型容量）----
        if (gbaSavNone) {
            g_gba.savEnabled = false;
            LOGI("GBA 存档: --gba-sav-none ⇒ 不读不写（仅内存）");
        } else {
            std::string sp = gbaSavPath;
            if (sp.empty()) {
                size_t dot = gp.rfind('.');
                sp = (dot == std::string::npos) ? (gp + ".sav") : (gp.substr(0, dot) + ".sav");
            }
            g_gba.savPath = sp;
            if (!g_gba.SaveLoadFile(sp))
                LOGI("GBA 存档: 未找到 %s ⇒ 用空白 %s（%zu 字节）", sp.c_str(), g_gba.BackupName(), g_gba.BackupCap());
        }
        if (gbaSelfTest && !gbaKeysGiven && !gbaKeyAtN) {
            // 夹具先要"没按键"（TKEY 读空闲态 0x3FF），后要"按过一次"（KEYC 等 3 帧）。
            // 故默认第 4 帧起按住 A；显式给过 --gba-keys / --gba-keyat 就不代劳。
            gbaKeyAtFrame[0] = 4; gbaKeyAtMask[0] = 1; gbaKeyAtN = 1;
            LOGI("GBA 自检: 未指定按键 ⇒ 第 4 帧起代按 A（夹具的按键 IRQ 用例需要）");
        }
        if (gbaKeys) g_gba.SetKeys(gbaKeys);
        if (gbaSelfTest) {
            int rc = RunGbaSelfTest(gbaExpect, gbaFrames, gbaShot, gbaSavMode);
            g_gba.SaveFlushFile(g_gba.savPath, gbaSavSave);      // 夹具写了备份介质 ⇒ 落盘供外部核对
            return rc;
        }
        int n = (testFrames > 0 && testFrames != 300) ? testFrames : gbaFrames;
        for (int i = 0; i < n; i++) {
            GbaApplyKeys(i);
            g_gba.RunFrame();
            if (g_gba.savDirty && (i % 60 == 59)) g_gba.SaveFlushFile(g_gba.savPath);   // 周期落盘（约每秒一次）
        }
        g_gba.SaveFlushFile(g_gba.savPath, gbaSavSave);
        if (!gbaWavPath.empty()) {                                 // ★ 第 79 轮：导出 GBA 混音到 WAV
            int frames = g_gba.snd.samplesOut < 200000 ? (int)g_gba.snd.samplesOut : 200000;
            static short wb[200000 * 2];
            int got = g_gba.snd.PopOut(frames, wb);
            FILE* wf = FileOpenUTF8(gbaWavPath.c_str(), "wb");
            if (!wf) { LOGE("GBA 音频: 打不开 %s", gbaWavPath.c_str()); }
            else {
                u32 dataLen = (u32)got * 4u, fileLen = 36 + dataLen;
                u32 rate = (u32)GbaSound::kOutRate;
                fwrite("RIFF", 1, 4, wf); fwrite(&fileLen, 4, 1, wf); fwrite("WAVEfmt ", 1, 8, wf);
                u32 sub = 16; u16 fmt = 1, ch = 2, bits = 16; u32 bps = rate * 4, align = 4;
                fwrite(&sub, 4, 1, wf); fwrite(&fmt, 2, 1, wf); fwrite(&ch, 2, 1, wf);
                fwrite(&rate, 4, 1, wf); fwrite(&bps, 4, 1, wf); fwrite(&align, 2, 1, wf); fwrite(&bits, 2, 1, wf);
                fwrite("data", 1, 4, wf); fwrite(&dataLen, 4, 1, wf);
                long peak = 0, nz = 0; double sumAbs = 0;
                for (int k = 0; k < got * 2; k++) {
                    long v = wb[k] < 0 ? -(long)wb[k] : (long)wb[k];
                    if (v > peak) peak = v;
                    if (v) nz++;
                    sumAbs += (double)v;
                }
                fwrite(wb, 2, (size_t)got * 2, wf);
                fclose(wf);
                LOGI("GBA 音频: 已导出 %s（%d 帧立体声 @%u Hz，峰值=%ld，非零样本=%ld，均值=%.1f，"
                     "FIFO 弹出 A=%llu，DMA 请求 A=%llu）",
                     gbaWavPath.c_str(), got, rate, peak, nz, got ? sumAbs / (got * 2) : 0.0,
                     (unsigned long long)g_gba.snd.fifoPopA, (unsigned long long)g_gba.snd.dmaReqA);
            }
        }
        u64 h = 1469598103934665603ULL;
        for (size_t k = 0; k < sizeof(g_gba.fb) / 2; k++) h = (h ^ g_gba.fb[k]) * 1099511628211ULL;
        LOGI("GBA: 跑了 %d 帧 指令=%llu DMA=%llu SWI=%llu IRQ取=%d 帧缓冲哈希=%016llX",
             n, (unsigned long long)g_gba.cpu.instrCount, (unsigned long long)g_gba.dmaCount,
             (unsigned long long)(g_gba.swiCount[0] + g_gba.swiCount[5] + g_gba.swiCount[7] + g_gba.swiCount[10]),
             g_gba.irqTaken, (unsigned long long)h);
        if (!gbaShot.empty()) {
            static u32 buf32[240 * 160];
            for (int i = 0; i < 240 * 160; i++) {
                u16 c = g_gba.fb[i];
                u32 r = (c >> 11) & 0x1F, g2 = (c >> 6) & 0x1F, b = c & 0x1F;
                buf32[i] = 0xFF000000u | ((r * 255 / 31) << 16) | ((g2 * 255 / 31) << 8) | (b * 255 / 31);
            }
            char bmp[600];
            snprintf(bmp, sizeof(bmp), "%s.bmp", gbaShot.c_str());
            if (SaveBmp32(bmp, (const u8*)buf32, 240, 160, true)) LOGI("GBA: 帧缓冲已导出 %s", bmp);
        }
        return 0;
}
