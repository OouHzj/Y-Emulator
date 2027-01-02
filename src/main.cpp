extern unsigned g_mdIrqAcks;   // R756: CPU IRQ ack count
// main.cpp - 模拟器入口（控制台测试模式 + Win32 窗口模式）
#include "common.h"
#include <shellapi.h>
#include <utility>
#include "version.h"
#include "exams/exams_decls.h"
#include "cli/cli_decls.h"
#include "core/nds.h"
#include "core/nds_hd.h"
#include "core/retro_hd.h"
#include "core/core_api.h"
#include "core/core_registry.h"   // R1306
#include "core/ss_cd.h"   // ★ R593：SS CD 镜像（iso/cue）
#include "core/sms.h"
#include "core/msx_exam.h"
#include "core/android_bridge.h"   // R1861: 桌面端同源支持 .7z / .zip / .cso / GBA-VC .cia 容器直读

int RunNdsRenderExam();   // R1476: NDS RenderScreens 语义
int RunNdsDualScreenExam();   // R1467: NDS 双屏缓冲区
int RunPsxGteMxExam();   // R1463: GTE MVMVA mx 选择器
int RunZxExam();   // R1181: ZX Spectrum 考卷
int RunYuvExam();
int RunSsDumpCli(const char* rom, int frames);   // R1620: 诊断
int RunNdsGeReplayCli(const char* path, bool flushEach, const char* dump);   // R1625: GE 命令流回放   // R1232: RGB565 -> NV12 考卷
int RunResetProbe(const char* id);   // R1238
int RunSaveProbe(const char* id);    // R1239: 存档往返自检
int RunZxRomTest(const char* path);   // R1183
int RunZxStatus();   // R1197
int RunZxAudio(const char* path, int frames);   // R1207
int RunMsxAudio(const char* path, int frames);   // R1243: MSX PSG 输出
int RunZxSample();                                 // R1243: ZX 画面样例
int RunCoreStatus(const char* id);   // R1209: 通用 --<核>-status
int RunCoreSoak(const char* id, const char* rom, int frames);        // R1210
int RunCoreRoundtrip(const char* id, const char* rom, int frames);   // R1210
int RunCoreAudio(const char* id, const char* rom, int frames);   // R1244
int RunCoreSample(const char* id, const char* rom, int frames);   // R1252
int RunCoreRomTest(const char* id, const char* rom, int frames);   // R1253
int RunNdsSpuExam();
int RunNds3DExam();
int RunNds3DBench();   // R1603   // R1564
int RunNds3DRom(const wchar_t* path);   // R1585   // R1250
int RunNdsExam();      // R1251: NDS 总考卷
int RunGbaExam();
int RunGbaBackupExam();   // R1341: GBA FLASH/EEPROM 命令级考卷
int RunSfcHiresExam();     // R1342: SFC Mode 5/6 高分辨率与隔行
int RunN64TriExam();       // R1343: N64 RDP 三角形光栅化
int RunN64AudioExam();     // R1347: N64 AI DMA 音频
int RunDosDiskExam();      // R1348: DOS INT21 36h/2Eh/54h/33h
int RunDosDirExam();       // R1349: DOS INT21 39h/3Ah/44h
int RunDosDupExam();       // R1350: DOS INT21 45h/46h
int RunPceAdpcmExam();     // R1352: PCE ADPCM 解码与播放
int RunWscRotateExam();    // R1353: WSC 横竖屏切换
int RunGbaAudioExam();     // R1354: GBA 音频 FIFO + 四通道
int RunNesDmcExam();       // R1355: NES DMC 采样通道
int RunMdPsgFullExam();    // R1356: MD PSG 锁存/频率/衰减/噪声
int RunCps1OkiFullExam();  // R1357: OKI MSM6295 完整考卷
int RunPcePsgFullExam();   // R1358: PCE PSG LFO 与通道选择
int RunMdYmCtlExam();      // R1363: MD YM2612 Timer/DAC/Ch3 接线
int RunPceIrqExam();       // R1364: PCE IRQ1/IRQ2 触发与向量
int RunWscIrqExam();       // R1365: WSC 8 个中断源
int RunNesNmiExam();       // R1366: NES NMI/IRQ 向量与压栈
int RunCps1IrqExam();      // R1367: CPS1 VBlank 中断
int RunN64IrqExam();       // R1369: N64 CP0 中断
int RunSsScuIrqExam();     // R1370: SS SCU 中断源
int RunCps1SaveIrqExam();  // R1371: CPS1 存档保留中断状态
int RunMdSaveYmExam();     // R1372: MD 存档保留 YM2612 状态
int RunMdSaveBatch2Exam(); // R1374: MD 存档第二批（VDP/IRQ6/32X/PWM/LFO）
int RunMdSaveBatch3Exam(); // R1375: MD 存档第三批（滚动/精灵/FM/CD）
int RunPceSaveAdpcmExam(); // R1376: PCE 存档保留 ADPCM 解码状态
int RunPceSaveIrqExam();   // R1377: PCE 存档保留中断/LFO/手柄
int RunSsSaveScuExam();    // R1377: SS 存档保留 SCU 中断与定时器
int RunNesPad2Exam();      // R1378: NES 玩家 2 手柄
int RunGbaSaveIoExam();    // R1379: GBA IO 寄存器组存档
int RunWscSaveTimerExam(); // R1380: WSC 定时器/行比较存档
int RunSfcSavePad2Exam();  // R1380: SFC 手柄2/隔行存档
int RunCps1SaveAudioExam(); // R1381: CPS1 音频重采样相位存档
int RunSmsSaveLineExam();  // R1381: SMS 行中断存档
int RunGbaDmaExam();       // R1382: GBA DMA 三种触发
int RunMdDmaExam();        // R1383: MD 68000→VDP DMA
int RunNdsDmaModeExam();   // R1384: NDS VBlank/HBlank DMA 触发
int RunSsDma3Exam();       // R1385: SCU 三通道 DMA
int RunGbOamDmaExam();     // R1386: GB OAM DMA（$FF46）
int RunPceSatbDmaExam();   // R1387: PCE VDC SATB 传送状态
int RunSmsCollisionExam(); // R1388: SMS 精灵碰撞/溢出
int RunNesSprFlagsExam();  // R1389: NES 溢出/碰撞
int RunGbStatExam();       // R1390: GB STAT 四中断源
int RunWscLineCmpExam();   // R1391: WSC 行比较逐行触发
int RunNdsCascadeExam();   // R1392: NDS 定时器级联
int RunPceTimerExam();     // R1393: PCE HuC6280 定时器
int RunSmsPsgExam();       // R1394: SMS PSG 音量表/通道模式
int RunGbApuMixExam();     // R1395: GB APU 声道分配/噪声周期
int RunGbaPanExam();       // R1396: GBA Sound3 左使能位
int RunNdsSpuPanExam();    // R1397: NDS SPU 声像/分频
int RunPsgTaperExam();     // R1398: 跨核 SN76489 音量表
int RunDutyTableExam();    // R1399: 跨核方波占空比表
int RunNoiseLfsrExam();    // R1401: 跨核噪声 LFSR 抽头
int RunPsxSpuMixExam();    // R1402: PSX SPU 声部循环完整性
int RunGbLoudnessExam();    // R1404: GB 四声道响度基准
int RunGbaLoudnessExam();   // R1405: GBA 四声道响度基准
int RunNdsLoudnessExam();   // R1406: NDS SPU 响度基线
int RunPsxLoudnessExam();   // R1407: PSX SPU 响度基线
int RunNesLoudnessExam();   // R1409: NES 五通道响度 + 包络
int RunMdLoudnessExam();    // R1410: MD PSG/FM 响度 + 跨核对照
int RunPceLoudnessExam();   // R1412: PCE 6 通道波表 + 左右独立音量
int RunWscLoudnessExam();   // R1413: WSC 4 通道 + 每通道左右 4 位音量
int RunCps1LoudnessExam();  // R1415: CPS1 YM2151 + OKI 电平基线
int RunSsLoudnessExam();    // R1416: SS SCSP 32 slot 电平基线
int RunN64LoudnessExam();   // R1417: N64 AI DMA 电平基线
int RunPanContractExam();   // R1418: 八核声像类内一致性契约
int RunGbRwLoopbackExam();  // R1420: GB 写-读回系统扫描
int RunGbaRwLoopbackExam(); // R1421: GBA 写-读回扫描
int RunNdsRwLoopbackExam(); // R1423: NDS 写-读回扫描
int RunNdsRwbLoopbackExam(); // R1424: NDS 引擎 B 窗口写-读回
int RunNdsVramExam();       // R1457: NDS VRAM bank 边界
int RunSfcSdspExam();       // R1434: 测真正接线的 SDSP
int RunSfcSdspBrrExam();    // R1436: SDSP BRR 位域/滤波器
int RunSfcSdspEnvExam();    // R1437: SDSP ADSR/GAIN 包络
int RunSfcSdspEchoExam();   // R1438: SDSP 回声 FIR
int RunSfcSdspInterpExam(); // R1440: SDSP 插值 + 声像
int RunSfcSdspRegExam();    // R1441: SDSP 寄存器接口
int RunSfcSdspMixExam();    // R1442: SDSP 混音/响度
int RunSfcSdspFineExam();   // R1443: SDSP 小项（包络独立性等）
int RunSfcSdspLastExam();   // R1444: SDSP 最后 10 条
int RunSfcSdspClockExam();  // R1446: SDSP 时钟边界
int RunWscSndFullExam();   // R1359: WSC 波表寻址与四通道独立      // R1254: GBA 总考卷
int RunGbExam();       // R1254: GB 总考卷
int RunNesExam();      // R1254: NES 总考卷
int RunPsxExam();      // R1254: PSX 总考卷
int RunCoreContract();  // R1255: 跨核契约考卷
int RunCheatText(const char* id, const char* codes);   // R1256
int RunSaveContract();  // R1259: 存档格式契约
int RunYengSelfCheck();   // R1271: engine 层自检（手机端同源）
int RunMdFmExam();        // R1280: 4 操作器 FM 考卷
int RunMdFmRegExam();     // R1281: 寄存器→4op 接线考卷
int RunMdEgExam();        // R1282: 包络考卷
int RunMdFbPanExam();     // R1283: 反馈+立体声考卷
int RunMdSsgExam();       // R1284: SSG-EG 考卷
int RunNeoGeoExam();      // R1286: NeoGeo 考卷
int RunNeoGeoStatus();    // R1286: NeoGeo 缺口表
int RunNeoGeoCpuExam();   // R1287: NeoGeo 68000 执行考卷
int RunNeoGeoVideoExam(); // R1288: NeoGeo 固定层渲染考卷
int RunNeoGeoSpriteExam();// R1289: NeoGeo 精灵层考卷
int RunNeoGeoAdpcmExam(); // R1290: NeoGeo ADPCM 考卷
int RunNeoGeoCartExam();  // R1291: NeoGeo 卡带载入考卷
int RunNeoGeoBootExam();  // R1292: NeoGeo 启动考卷
int RunNeoGeoFmExam();    // R1293: NeoGeo FM 考卷
int RunNeoGeoIrqExam();   // R1294: NeoGeo 中断考卷
int RunCps2Exam();        // R1296: CPS2 考卷
int RunNeoGeoEgExam();    // R1298: NeoGeo FM EG 考卷
int RunCps2CpuExam();     // R1299: CPS2 68K 考卷
int RunCps2VideoExam();   // R1301: CPS2 图形层考卷
int RunCps2SpriteExam();  // R1302: CPS2 精灵层考卷
int RunCps2QsoundExam();  // R1303: CPS2 QSound 考卷
int RunCps2IrqExam();     // R1304: CPS2 中断考卷
int RunCps2RowPriExam();  // R1316: CPS2 逐行优先级考卷
int RunNeoGeoPanExam();   // R1317: NeoGeo FM 立体声考卷
int RunCps2Status();      // R1296: CPS2 缺口表
int RunNeoGeoShot();      // R1288: NeoGeo 固定层 BMP 样例
int RunCorePerf(const char* id, const char* rom, int frames);   // R1262
int RunZxRoundTrip(const char* rom, const char* file, int frames);   // R1185
int RunZxSoak(const char* path, int frames);   // R1185   // R1142: MSX1 考卷/样例      // ★ R602：SMS/GG 骨架
#include "core/psx.h"
#include "core/psx_sweep.h"   // R1108
#include "core/psx_wav.h"      // R1113
#include "core/psx_gte.h"   // R1001: GTE
#include "core/psx_gpu.h"   // R1006: GPU
#include "core/psx_spu.h"   // R1027: SPU
#include "core/psx_cd.h"   // R1031: CD-ROM   // R991: PS1 R3000A 骨架
#include "core/md_tiles_gen.h"   // R953: 由 tools/gen_tiles.py 生成的 16 个 tile
#include "core/sfc_tiles_gen.h"   // R958: SFC 2bpp 16 个 tile
extern SMS g_sms;   // R944: main.cpp 里显式声明，头文件未导出
#include "core/scanner.h"
#include "core/memlib.h"   // ★ 第 74 轮：金手指长期记忆库（流水线 3/3）
#include "core/gba.h"      // ★ 第 75 轮：GBA 核心（多机种第二核）
#include "core/gb.h"       // ★ 第 83 轮：GB/GBC 核心（多机种第三核）
#include "core/nes.h"      // ★ 第 89 轮：NES 核心（多机种第四核；nestest 黄金对拍）
#include "core/md.h"       // ★ 第 93 轮：MD 核心（多机种第五核；Musashi 68000 MIT）
#include "m68k.h"          // Musashi API（m68k_get_reg 等）
#include <tuple>
#include "ui/shell.h"   // ★ 第 65 轮：iOS 风格外壳（主题驱动自绘）
#include "ui/display.h" // ★ 第 126 轮：显示设置（缩放/滤波/扫描线，全部可关；纯函数可单测）
#include "core/library.h" // ★ 第 133 轮：游戏库（最近/收藏/全部/检索）
#include "ui/keymap.h"  // ★ 第 136 轮：快捷键表（可改键/可禁用/冲突检测）
#include "core/rewind.h"  // ★ 第 137 轮：倒带（环形快照）
#include "ui/audio.h"   // ★ 第 138 轮：音频统一（音量/重采样/WAV 导出）
#include "ui/replay.h"  // ★ 第 139 轮：录像 / 确定性回放（录输入 + 起始状态）
#include "ui/pad.h"     // ★ 第 140 轮：手柄（XInput）+ 重映射
#include "ui/home_edit.h"
#include "ui/i18n.h"    // ★ 第 141 轮：多语言（中/英；界面文字走字符串表）
#include "ui/themeedit.h" // ★ 第 142 轮：主题可视化改色
#include "ui/memstat.h"   // ★ 第 143 轮：内存 HUD / 预算
#include "core/classfile.h" // ★ 第 146 轮：Java class 解析（J2ME 预研第 1 步）
#include "core/zipfile.h"   // ★ 第 147 轮：JAR/zip 读取 + DEFLATE
#include "core/jvm.h"       // ★ 第 148 轮：字节码解释器（J2ME 预研第 3 步）
#include "core/midp.h"      // ★ 第 152 轮：最小 MIDP 壳（MIDlet 生命周期 + 帧缓冲）
#include "core/rms.h"       // ★ 第 456 轮：RecordStore（RMS）核心逻辑
#include "core/engine.h"    // ★ 第 157 轮：平台无关门面（Android/macOS/Linux 共用）
#include "core/n64.h"       // ★ 第 159 轮：N64（MIPS III 解释器骨架）
#include "core/dos.h"       // ★ 第 161 轮：DOS（8086）
int RunDosSpkExam();            // R1339: DOS PC Speaker 考卷
static int RunListCores();     // ★ 第 168 轮：--list-cores
// ★ 第 512 轮：--doctor 里要顺手校一次包（定义在文件后半段，故先声明）
// ★ 第 517 轮：加 --manifest 后参数表变成 6 个 —— 默认值**只**写在这里，定义处不重复，
//   否则两处默认值会打架（更糟的是声明 5 参、定义 6 参 ⇒ 链接期找不到符号）。
// ★ 第 519 轮：doctor 的 perf 段要读 build/perf.json（定义在文件后半段，故先声明）
#include <windows.h>
#include <commdlg.h>
#include <mmsystem.h>   // ★ 第 61 轮：waveOut 音频输出
#include <string>
#include <cstdio>
#include <vector>
#include <algorithm>    // ★ 第 107 轮：SFC 逐指令对拍的文件排序
#include <filesystem>   // ★ 第 107 轮：--sfc-cputest 目录遍历
#include <csignal>      // ★ 第 128 轮：崩溃兜底（signal 回调）
#include <cctype>       // ★ 第 256 轮：--log-level 名字转小写
#include <exception>    // ★ 第 128 轮：std::set_terminate
#include "core/json.h"  // ★ 第 107 轮：读 SingleStepTests 65816 的 JSON 用例
// ============================ 日志 ============================
static FILE* g_log = nullptr;
void LogInit(const char* path)
{
    g_log = fopen(path, "w");
    if (!g_log) g_log = stdout;
}
// ★ 第 256 轮：日志分级（默认 Debug，行为与旧版一致；--log-level 可降到 info/warn/error）
static LogLevel g_logLevel = LogLevel::Debug;
void LogSetLevel(LogLevel lv) { g_logLevel = lv; }
LogLevel LogGetLevel() { return g_logLevel; }
bool LogLevelFromName(const char* name, LogLevel* out)
{
    if (!name || !out) return false;
    std::string s(name);
    for (auto& c : s) c = (char)tolower((unsigned char)c);
    if (s == "debug") { *out = LogLevel::Debug; return true; }
    if (s == "info")  { *out = LogLevel::Info;  return true; }
    if (s == "warn" || s == "warning") { *out = LogLevel::Warn; return true; }
    if (s == "error" || s == "err")    { *out = LogLevel::Error; return true; }
    return false;
}
static std::string g_logFilter;      // ★ 第 258 轮：模块过滤（逗号分隔）
void LogSetFilter(const char* prefixes) { g_logFilter = prefixes ? prefixes : ""; }
const char* LogGetFilter() { return g_logFilter.c_str(); }
// 取"模块名"= 首个 ':' 之前的部分（日志格式是 "显示: ..."）
// ★ 第 282 轮：抽成"给定过滤器 + 给定消息"的纯函数，考卷可直接断言（不依赖全局状态）
bool LogModuleAllowedIn(const std::string& filter, const char* msg)
{
    if (filter.empty()) return true;
    if (!msg) return false;
    const char* colon = strstr(msg, ":");
    const size_t n = colon ? (size_t)(colon - msg) : strlen(msg);
    size_t pos = 0;
    while (pos < filter.size()) {
        size_t e = filter.find(',', pos);
        std::string item = filter.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos);
        while (!item.empty() && (item.back() == ' ' || item.back() == '\t')) item.pop_back();
        while (!item.empty() && (item.front() == ' ' || item.front() == '\t')) item.erase(item.begin());
        if (!item.empty() && item.size() <= n && memcmp(item.data(), msg, item.size()) == 0) return true;   // 前缀匹配
        if (e == std::string::npos) break;
        pos = e + 1;
    }
    return false;
}
static bool LogModuleAllowed(const char* msg) { return LogModuleAllowedIn(g_logFilter, msg); }
const char* LogLevelName(LogLevel lv)
{
    switch (lv) {
        case LogLevel::Debug: return "debug";
        case LogLevel::Info:  return "info";
        case LogLevel::Warn:  return "warn";
        default:              return "error";
    }
}
static bool g_logRedact = false;      // ★ 第 269 轮：日志脱敏开关
void LogSetRedact(bool on) { g_logRedact = on; }
bool LogGetRedact() { return g_logRedact; }
// 把 "X:\..." 或 "/home/..." 这类绝对路径替换成 <path>（只处理"路径整段"，不动其余文字）
// ★ 第 282 轮：脱敏的纯函数版本（考卷可断言，不碰全局开关）
std::string LogRedactText(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        const bool drivePath = (i + 2 < in.size() && isalpha((unsigned char)in[i]) && in[i + 1] == ':' &&
                                (in[i + 2] == '\\' || in[i + 2] == '/'));
        const bool unixPath  = (in[i] == '/' && i + 1 < in.size() && isalpha((unsigned char)in[i + 1]) &&
                                (in.compare(i, 6, "/home/" ) == 0 || in.compare(i, 5, "/tmp/") == 0 ||
                                 in.compare(i, 6, "/root/") == 0));
        if (drivePath || unixPath) {
            size_t j = i;
            while (j < in.size() && in[j] != ' ' && in[j] != '"' && in[j] != '\'' &&
                   in[j] != ',' && in[j] != ')' && in[j] != ']' && in[j] != '\n') j++;
            out += "<path>";
            i = j;
        } else {
            out += in[i++];
        }
    }
    return out;
}
static void LogRedactInPlace(char* s, size_t cap)
{
    std::string in(s), out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();) {
        const bool drivePath = (i + 2 < in.size() && isalpha((unsigned char)in[i]) && in[i + 1] == ':' && (in[i + 2] == '\\' || in[i + 2] == '/'));
        const bool unixPath  = (in[i] == '/' && i + 1 < in.size() && isalpha((unsigned char)in[i + 1]) &&
                                (in.compare(i, 6, "/home/" ) == 0 || in.compare(i, 5, "/tmp/") == 0 || in.compare(i, 6, "/root/") == 0));
        if (drivePath || unixPath) {
            size_t j = i;
            while (j < in.size() && in[j] != ' ' && in[j] != '"' && in[j] != '\'' &&
                   in[j] != ',' && in[j] != ')' && in[j] != ']' && in[j] != '\n') j++;
            out += "<path>";
            i = j;
        } else {
            out += in[i++];
        }
    }
    snprintf(s, cap, "%s", out.c_str());
}
// ★ 第 283 轮：内存环形缓冲（最近 512 行），供面板内日志查看器使用。
//   为什么不全量读文件：日志文件可能有几十 MB，查看器要的是"刚刚发生了什么"。
static const int kLogRingCap = 512;
static std::string g_logRing[kLogRingCap];
static int g_logRingCount = 0;      // 已写入总行数（用于取模定位）
static void LogRingPush(const char* tag, const char* msg)
{
    char line[4200];
    snprintf(line, sizeof(line), "[%s] %s", tag ? tag : "INF", msg ? msg : "");
    g_logRing[g_logRingCount % kLogRingCap] = line;
    g_logRingCount++;
}
int LogRingSize() { return g_logRingCount < kLogRingCap ? g_logRingCount : kLogRingCap; }
// i = 0 是**最旧**的一条
const char* LogRingLine(int i)
{
    const int n = LogRingSize();
    if (i < 0 || i >= n) return "";
    const int base = (g_logRingCount > kLogRingCap) ? (g_logRingCount - kLogRingCap) : 0;
    return g_logRing[(base + i) % kLogRingCap].c_str();
}
void LogRingClear() { g_logRingCount = 0; for (int i = 0; i < kLogRingCap; i++) g_logRing[i].clear(); }
void LogWrite(LogLevel lv, const char* fmt, ...)
{
    if (!g_log) return;
    if (lv < g_logLevel) return;          // ★ 第 256 轮：级别过滤
    const char* tag = "INFO";
    switch (lv) {
        case LogLevel::Debug: tag = "DBG"; break;
        case LogLevel::Info:  tag = "INF"; break;
        case LogLevel::Warn:  tag = "WRN"; break;
        case LogLevel::Error: tag = "ERR"; break;
    }
    va_list ap;
    va_start(ap, fmt);
    // ★ 第 258 轮：模块过滤（先格式化到缓冲再判断，避免丢弃时白算两次）
    char msg[4096];
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (!LogModuleAllowed(msg)) return;
    if (g_logRedact) LogRedactInPlace(msg, sizeof(msg));   // ★ 第 269 轮
    fprintf(g_log, "[%s] ", tag);
    fputs(msg, g_log);
    fprintf(g_log, "\n");
    fflush(g_log);
    LogRingPush(tag, msg);           // ★ 第 283 轮：同时进内存环形缓冲（日志查看器用）
}
// ★ 第 259 轮：崩溃报告查看/复制（crash/crash.txt + crash/emu_log_snapshot.txt）
static std::string g_crashFilter;      // ★ 第 288 轮：--crash-view 的模块名
static bool CopyTextToClipboard(const char* text)
{
    if (!text || !*text) return false;
    if (!OpenClipboard(nullptr)) return false;
    EmptyClipboard();
    const int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, nullptr, 0);
    HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)n * sizeof(wchar_t));
    bool ok = false;
    if (h) {
        wchar_t* dst = (wchar_t*)GlobalLock(h);
        if (dst) {
            MultiByteToWideChar(CP_UTF8, 0, text, -1, dst, n);
            GlobalUnlock(h);
            ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
        }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}
// R1799: RunErrorExam 已拆至 src/exams/core_cli_exams.cpp
// ★ 第 288 轮：崩溃报告的过滤/摘要/截断（纯函数，可断言）
//   `crash.txt` 是十几行固定抬头 + 寄存器 + 栈；`emu_log_snapshot.txt` 可能上万行。
//   "复制给别人"需要的其实是：抬头 + 最后 N 行日志 + 一句统计。
// 保留"模块名（首个 ':' 前）等于 module 或以其为前缀"的行；module 为空 ⇒ 全留
std::string CrashFilterLines(const std::string& text, const std::string& module)
{
    if (module.empty()) return text;
    std::string out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t e = text.find('\n', pos);
        std::string line = text.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos);
        pos = (e == std::string::npos) ? text.size() + 1 : e + 1;
        if (line.empty() && pos > text.size()) break;
        // 去前缀 [ERR]/[INF] 后再看模块名
        size_t b = 0;
        if (line.size() > 2 && line[0] == '[') {
            const size_t rb = line.find(']');
            if (rb != std::string::npos) b = rb + 1;
            while (b < line.size() && line[b] == ' ') b++;
        }
        if (line.compare(b, module.size(), module) == 0) {
            out += line;
            out += "\n";
        }
        if (e == std::string::npos) break;
    }
    return out;
}
// 取最后 maxLines 行（行数不足则全给）；带一句 "[共 N 行，显示最后 M 行]"
std::string CrashTail(const std::string& text, int maxLines)
{
    if (maxLines <= 0) return std::string();
    std::vector<std::string> lines;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t e = text.find('\n', pos);
        std::string line = text.substr(pos, (e == std::string::npos) ? std::string::npos : e - pos);
        pos = (e == std::string::npos) ? text.size() : e + 1;
        if (!line.empty()) lines.push_back(line);
    }
    const int total = (int)lines.size();
    const int from = (total > maxLines) ? (total - maxLines) : 0;
    std::string out;
    char hdr[96];
    snprintf(hdr, sizeof(hdr), "[共 %d 行，显示最后 %d 行]\n", total, total - from);
    out += hdr;
    for (int i = from; i < total; i++) { out += lines[i]; out += "\n"; }
    return out;
}
// 超上限时保留"开头 1/4 + 结尾 3/4"（抬头与最后的现场两头都要）
std::string CrashCapText(const std::string& text, size_t cap)
{
    if (cap == 0 || text.size() <= cap) return text;
    const size_t head = cap / 4;
    const size_t tail = cap - head;
    std::string out = text.substr(0, head);
    out += "\n…[已截断 " + std::to_string(text.size() - cap) + " 字节]…\n";
    out += text.substr(text.size() - tail);
    return out;
}
// R1799: RunCrashExam 已拆至 src/exams/core_cli_exams.cpp
static int RunCrashReport(bool copy)
{
    SetConsoleOutputCP(CP_UTF8);
    std::string path = "crash/crash.txt";
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) {
        printf("没有崩溃报告（crash/crash.txt 不存在）\n");
        LOGI("崩溃报告: 没有找到 crash/crash.txt");
        return 0;
    }
    std::string body;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) body.append(buf, n);
    fclose(f);
    if (!g_crashFilter.empty()) {           // ★ 第 288 轮：只留某模块的行
        const std::string filtered = CrashFilterLines(body, g_crashFilter);
        printf("崩溃报告（过滤模块「%s」）：%zu → %zu 字节\n%s\n",
               g_crashFilter.c_str(), body.size(), filtered.size(), filtered.c_str());
        LOGI("崩溃报告: 过滤模块「%s」后 %zu 字节", g_crashFilter.c_str(), filtered.size());
        body = filtered;
        if (body.empty()) printf("（该模块没有留下日志行）\n");
    } else {
        printf("崩溃报告：%s（%zu 字节）\n%s\n", path.c_str(), body.size(), body.c_str());
        LOGI("崩溃报告: 已读取 %s（%zu 字节）", path.c_str(), body.size());
    }
    if (copy) {
        const bool ok = CopyTextToClipboard(body.c_str());
        LOGI("崩溃报告: 复制到剪贴板 ⇒ %s", ok ? "OK" : "失败");
        printf("复制到剪贴板：%s\n", ok ? "OK" : "失败");
    }
    return 0;
}
// ★ 第 262 轮：便携模式 —— exe 同目录存在 portable.flag（或 --portable）时，
//   把工作目录切到 exe 所在目录，等于"配置/存档/截图都跟着 exe 走"。
static bool ApplyPortableMode(bool forced)
{
    wchar_t exe[32768];
    const DWORD size = GetModuleFileNameW(nullptr, exe, 32768);
    if (!size || size >= 32768) return false;
    std::wstring dir(exe, size);
    const size_t sp = dir.find_last_of(L"\\/");
    if (sp == std::wstring::npos) return false;
    dir.resize(sp + 1);
    if (!forced && GetFileAttributesW((dir + L"portable.flag").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    if (!SetCurrentDirectoryW(dir.c_str())) return false;
    printf("便携模式：使用程序所在目录\n");
    return true;
}
// ★ 第 267 轮：统一错误提示（人话 + 原因 + 建议操作），并支持"复制详情"
std::string FormatErrorText(const char* what, const char* detail, const char* hint)
{
    std::string s = "出错了：";
    s += (what && *what) ? what : "未知问题";
    s += "\n原因：";
    s += (detail && *detail) ? detail : "（没有更多信息，可跑 --export-log out.zip 带上日志）";
    s += "\n建议：";
    s += (hint && *hint) ? hint : "先跑 hmds.exe --selfcheck；仍然失败就把日志发回";
    return s;
}
// 报告一次错误：写日志 + （窗口模式）弹框；返回原文本便于调用方复用
std::string ReportError(const char* what, const char* detail, const char* hint, bool gui)
{
    const std::string text = FormatErrorText(what, detail, hint);
    LOGE("%s", text.c_str());
    if (gui) MessageBoxA(nullptr, text.c_str(), "模拟器提示", MB_OK | MB_ICONWARNING);
    else     printf("%s\n", text.c_str());
    return text;
}
// ============================ 全局 ============================
// ★ 第 96 轮：五核实例移至 core_api.cpp（统一接口持有）；本文件经 core_api.h 的 extern 引用
IEmulatorCore* g_core = nullptr;      // ★ 第 96/97 轮：当前活动核（窗口与音频共用）
static int g_audioRate = 32768;              // ★ 第 97 轮：**核**的采样率（与输出率可能不同，见 R138）
static AudioConfig g_audioCfg;                // ★ 第 138 轮：音量/静音/统一输出率
static bool g_running = true;
static HWND g_hwnd = nullptr;
// ============================ 输入映射 ============================
static u16 ReadKeyboard()
{
    u16 m = 0x0FFF;   // 1=未按下
    auto kd = [](int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; };
    struct { int vk; u16 bit; } map[] = {
        { VK_RIGHT, KEY_RIGHT }, { VK_LEFT, KEY_LEFT }, { VK_UP, KEY_UP }, { VK_DOWN, KEY_DOWN },
        { 'X', KEY_A }, { 'Z', KEY_B }, { 'S', KEY_X }, { 'A', KEY_Y },
        { 'Q', KEY_L }, { 'W', KEY_R }, { VK_RETURN, KEY_START }, { VK_BACK, KEY_SELECT },
    };
    for (auto& e : map) if (kd(e.vk)) m &= ~e.bit;
    return m;
}
// ============================================================================
// ★ 第 67 轮：外壳 UI 状态（提前声明，供 WndProc 判断"面板是否开着"）
// ============================================================================
static Theme     g_theme;
static ShellPage g_page = PAGE_NONE;
static float     g_panelT = 0.f;
static int       g_sel = 0, g_cheatTop = 0;
// ★ 第 131 轮：金手指检索（'/' 进入检索模式后按字母数字输入）
static std::string g_cheatQuery;
// ★ 第 277 轮：导入面板状态（I 键打开；列表由 RebuildCheatImportList 扫描 cheats/*.txt 填充）
static bool g_cheatImportOpen = false;
static int  g_cheatImportSel = 0, g_cheatImportTop = 0;
static std::vector<CheatImportCandidate> g_cheatImportCands;
static std::vector<std::string> g_cheatImportLabel, g_cheatImportInfo;
static std::vector<char> g_cheatImportDup;
// ★ 第 281 轮：标签面板（G 键，作用于主界面当前选中的游戏）
// ★ 第 283 轮：日志查看器（L 键）滚动位置与过滤器
static int  g_logViewSel = 0;        // 选中行（相对缓冲尾部：0 = 最新）
static int  g_logViewFilter = 0;     // 0 全部 1 显示 2 音频 3 金手指
static bool g_tagOpen = false;
static int  g_tagSel = 0;
static std::string g_tagTitle;
// ★ 第 278 轮：条目编辑态（0=无，1=改名，2=改码）
static int         g_cheatEditMode = 0;
static std::string g_cheatEditBuf;
static std::string g_cheatToast;     // 面板底栏的一次性反馈（几秒后失效由绘制方忽略即可）
static double      g_cheatToastAt = 0.0;
// ★ 第 136 轮：快捷键表（可改键/可禁用/冲突检测）+ 快进/单帧步进状态
static bool        KeyEdge(int vk);   // 定义在后面（键盘边沿检测）
// ★ 第 136 轮：帧间隔（ms）与"本帧是否推进"都抽成纯函数 —— 快进/步进这种时序逻辑
//   埋在循环里最容易写错，抽出来后考卷可以直接断言。
int FrameIntervalMs(bool turbo, float speed)
{
    if (turbo) return 0;                        // 不限速
    if (speed <= 0.f) speed = 1.f;
    int ms = (int)(16.f / speed);
    return (ms < 1) ? 1 : ms;
}
bool ShouldRunFrame(bool paused, int& stepReq)
{
    if (!paused) return true;
    if (stepReq <= 0) return false;
    stepReq--;
    return true;
}
// ★ 第 295 轮：VK 短名（主程序侧用；keymap 内部的 VkName 是文件内 static）
static std::string KeyShortName(int vk)
{
    char b[24];
    if (vk >= VK_F1 && vk <= VK_F12) snprintf(b, sizeof(b), "F%d", vk - VK_F1 + 1);
    else if (vk >= 'A' && vk <= 'Z') snprintf(b, sizeof(b), "%c", (char)vk);
    else if (vk >= '0' && vk <= '9') snprintf(b, sizeof(b), "%c", (char)vk);
    else if (vk == VK_SPACE) snprintf(b, sizeof(b), "Space");
    else if (vk == VK_TAB) snprintf(b, sizeof(b), "Tab");
    else if (vk == VK_ESCAPE) snprintf(b, sizeof(b), "Esc");
    else if (vk == VK_OEM_2) snprintf(b, sizeof(b), "/");
    else snprintf(b, sizeof(b), "VK%02X", vk);
    return b;
}
KeyMap      g_keys;
static bool        g_turbo = false;         // 快进：不限速
RewindBuffer  g_rewind;              // ★ 第 137 轮：倒带环（默认关）
ReplayRecorder g_replayRec;          // ★ 第 139 轮：录像（录输入 + 起始状态）
static std::string   g_recordPath;          // ★ 第 139 轮：--record <路径>
// ★ 第 242 轮：回放播放器（--play <文件>；Space 暂停，←→ 跳 ±60 帧，↑↓ 倍速）
static ReplayPlayer   g_play;
static bool           g_playActive = false;
static size_t         g_playPos = 0;
static bool           g_playPaused = false;
static int            g_playSpeed = 1;
// ★ 第 441 轮：回放「前后 N 帧」要导出哪些帧（纯函数，考卷可断言）。
//   返回写入 out 的个数：范围 [cur-n, cur+n] ∩ [0, total]，且不超过 cap。
//   为什么要这个：一帧截图常常看不出问题（比如刚跳帧的那一瞬），前后各几帧连起来才看得出"从哪帧开始歪"。
int ReplayShotFrames(long long cur, long long total, int n, long long* out, int cap)
{
    if (!out || cap <= 0) return 0;
    if (n < 0) n = 0;
    if (total < 0) total = 0;
    long long lo = cur - n, hi = cur + n;
    if (lo < 0) lo = 0;
    if (hi > total) hi = total;
    int cnt = 0;
    for (long long f = lo; f <= hi && cnt < cap; f++) out[cnt++] = f;
    return cnt;
}
// ★ 第 434 轮：回放「当前帧输入摘要」（纯函数，考卷可断言）。
//   为什么要：回放到第 N 帧发现画面不对时，第一件事是问"这一帧到底按了什么"。
//   以前只能翻录像文件，现在标题栏第二行直接给：方向+按键+触摸点。
std::string ReplayInputSummary(unsigned keymask, int touching, int tx, int ty)
{
    std::string s;
    struct Bit { unsigned bit; const char* name; };
    static const Bit bits[] = {
        { KEY_A, "A" }, { KEY_B, "B" }, { KEY_SELECT, "Sel" }, { KEY_START, "Start" },
        { KEY_RIGHT, "→" }, { KEY_LEFT, "←" }, { KEY_UP, "↑" }, { KEY_DOWN, "↓" },
    };
    for (const Bit& b : bits) {
        if (keymask & b.bit) { if (!s.empty()) s += "+"; s += b.name; }
    }
    if (keymask & 0xFF00u) {                       // 未命名的高位（X/Y/L/R 由核自己解释）
        char hb[16];
        snprintf(hb, sizeof(hb), "%s高%02X", s.empty() ? "" : "+", (keymask >> 8) & 0xFF);
        s += hb;
    }
    if (touching) {
        char tb[40];
        snprintf(tb, sizeof(tb), "%s触摸(%d,%d)", s.empty() ? "" : " ", tx, ty);
        s += tb;
    }
    return s.empty() ? std::string("无输入") : s;
}
// ★ 第 428 轮：截图/连拍**统一命名**（纯函数，考卷可断言）
//   以前两处各写一份 snprintf（截图 <游戏名>_f帧_序号、连拍 burst_f帧_everyN），排序乱、
//   也看不出是哪个核、什么时候拍的。统一成：
//     shot_<核>_<游戏>_f<帧>_<YYYYMMDD-HHMMSS>[_<序号>].png
//   游戏名里的非法字符/空格换 '_'、截到 24 字节；seq < 0 表示不带序号（连拍用）。
std::string MakeShotFileName(const char* core, const char* game, long long frame,
                                    int seq, int y, int mo, int d, int h, int mi, int s,
                                    const char* tag)
{
    std::string g;
    if (game) {
        for (const char* p = game; *p && g.size() < 24; p++) {
            char c = *p;
            if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' ||
                c == '<' || c == '>' || c == '|' || c == ' ') c = '_';
            g.push_back(c);
        }
    }
    if (g.empty()) g = "game";
    char buf[320];
    const char* sfx = (tag && tag[0]) ? tag : "";      // ★ 第 438 轮：用途标记（回放导出 = "rp"）
    if (seq < 0)
        snprintf(buf, sizeof(buf), "screenshots/shot_%s_%s_f%05lld_%04d%02d%02d-%02d%02d%02d%s.png",
                 (core && core[0]) ? core : "core", g.c_str(), frame, y, mo, d, h, mi, s, sfx);
    else
        snprintf(buf, sizeof(buf), "screenshots/shot_%s_%s_f%05lld_%04d%02d%02d-%02d%02d%02d_%03d%s.png",
                 (core && core[0]) ? core : "core", g.c_str(), frame, y, mo, d, h, mi, s, seq, sfx);
    return std::string(buf);
}
static Gamepad       g_pad;                  // ★ 第 140 轮：手柄 1（XInput 索引 0）
static Gamepad       g_pad2;                 // ★ 第 144 轮：手柄 2（索引 1）→ 玩家 2
static PadMap        g_padMap;               // ★ 第 140 轮：手柄映射表
static int           g_themeSel = 0;            // ★ 第 142 轮：主题编辑器选中行
static ThemeRow      g_themeRows[TF_COUNT + 3];
static std::string   g_themeHint;
static int         g_stepReq = 0;           // 待步进的帧数
static bool        KeyAct(KeyAction a)      // 统一入口：查表 + 查启用 + 查按键沿
{
    if (!g_keys.Enabled(a)) return false;
    return KeyEdge(g_keys.Vk(a));
}
static bool        g_cheatSearchMode = false;
// ★ 第 134 轮：主界面（游戏库视图）状态 —— 声明放在这里是因为 UiUpdate 早于其定义使用
GameLibrary       g_lib;
static int               g_homeTab = 0;          // 0=最近 1=收藏 2=全部
static int               g_homeSel = 0;
static std::string       g_homeQuery;
static bool              g_homeSearchMode = false;
static std::vector<int>  g_homeView;
static std::string       g_homeStatus;
static bool              g_homeActivate = false;
static bool              g_artEnabled = false;
static bool              g_homeDirty = true, g_trackingHome = false, g_homeSkipKeys = false;
static int               g_homeHover = HomeNone, g_homeCounts[3] = {};
static LibrarySearch     g_librarySearch;
static bool              g_quickOpen = false, g_artToggled = false;
static int               g_quickGroup = 0, g_quickSel = 0;
static void LibrarySettingAction(int id, int dir = 0);
static bool              g_artRaisedScale = false;
static std::string       g_homeSubs[HomeLayout::maxCards];
static HomeRow           g_homeRows[HomeLayout::maxCards];
static std::string       g_homeCovers[HomeLayout::maxCards];   // ★ 第 248 轮：行封面路径（BuildHomeRows 填）
static bool              g_coverTried = false;  // ★ 第 248 轮：本次启动是否已尝试生成封面
static bool              g_secondary = false;   // ★ 第 257 轮：第二实例（多窗口最小落地）
static int               g_winPosX = 0, g_winPosY = 0;   // ★ 第 292 轮：--pos 指定的窗口位置
static bool              g_winPosForced = false;
// ★ 第 292 轮：第二窗口的摆位（纯函数，可断言）
//   规则：优先摆到主窗口右侧（留 12px 缝）；右侧放不下就摆下方；都放不下就级联偏移 32px。
//   最后统一钳进显示器工作区，避免"第二个窗口跑到屏幕外，用户以为没打开"。
RectI PlaceSecondWindow(const RectI& primary, int wantW, int wantH, int screenW, int screenH)
{
    const int gap = 12, cascade = 32;
    RectI r;
    r.w = (wantW > 0) ? wantW : primary.w;
    r.h = (wantH > 0) ? wantH : primary.h;
    if (primary.x + primary.w + gap + r.w <= screenW) {           // 右侧
        r.x = primary.x + primary.w + gap;
        r.y = primary.y;
    } else if (primary.y + primary.h + gap + r.h <= screenH) {    // 下方
        r.x = primary.x;
        r.y = primary.y + primary.h + gap;
    } else {                                                      // 级联
        r.x = primary.x + cascade;
        r.y = primary.y + cascade;
    }
    if (r.x + r.w > screenW) r.x = screenW - r.w;
    if (r.y + r.h > screenH) r.y = screenH - r.h;
    if (r.x < 0) r.x = 0;
    if (r.y < 0) r.y = 0;
    return r;
}
// ★ 第 257 轮：用独立进程开第二个窗口（多窗口的最小落地）
//   为什么用独立进程而不是同进程双核：核/音频/输入/配置都是全局单例，同进程双核要先全部多实例化；
//   独立进程能立刻用，代价是两份全局状态（配置/存档各自独立）。
static bool SpawnSecondWindow(const std::string& romPath)
{
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    // ★ 第 292 轮：按 PlaceSecondWindow 算好位置，再传给第二实例
    RECT prc = {};
    if (g_hwnd) GetWindowRect(g_hwnd, &prc);
    RectI prim;
    prim.x = prc.left; prim.y = prc.top;
    prim.w = prc.right - prc.left; prim.h = prc.bottom - prc.top;
    if (prim.w <= 0) { prim.w = 512; prim.h = 768; }
    const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    const RectI pos = PlaceSecondWindow(prim, prim.w, prim.h, sw, sh);
    char posArg[64];
    snprintf(posArg, sizeof(posArg), " --pos %d,%d", pos.x, pos.y);
    std::string cmd = std::string("\"") + exe + "\" \"" + romPath + "\" --secondary" + posArg;
    STARTUPINFOA si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    const bool ok = CreateProcessA(nullptr, (LPSTR)cmd.c_str(), nullptr, nullptr, FALSE,
                                   0, nullptr, nullptr, &si, &pi) != 0;
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        LOGI("多窗口: 已启动第二实例（%s）", romPath.c_str());
    } else {
        LOGW("多窗口: 启动失败（错误码 %lu）", (unsigned long)GetLastError());
    }
    return ok;
}
struct HomeRow;                                  // 定义在 ui/shell.h
static bool SaveStateThumb(const std::string& path);
static int  BuildOverlayRows();
static int  BuildThemeRows();
static int  NextStateSlot(int cur);
static bool ShouldPauseGame(ShellPage p);
static void OverlayActivate(int row);
static int  g_overlaySel;
static std::string g_overlaySub;
static void CrashSetContext(const char* rom, const char* core);
static void RebuildHomeView();
static int  BuildHomeRows(int top, int capacity);
// ★ 第 294 轮：封面回填（定义在窗口段）
static int ExportLogBundle(const std::string& outPath, const std::string& argvJoined);   // ★ 第 298 轮
static float     g_fps = 0.f;
// ★ 第 127 轮：帧统计（掉帧 = 真正没画出来的帧；仿真耗时用于分清"模拟慢"还是"呈现慢"）
static int       g_dropFrames = 0;
static long long g_framesDrawn = 0;
static float     g_emuMs = 0.f, g_emuMsMax = 0.f;
static double    g_emuUsSum = 0.0;
static std::string g_cheatCfgPath;      // `--cheat-cfg` 的值（F5 立即落盘用）
// ★ 第 74 轮：面板表头要说实话 —— 条目来自 R4 库、来自记忆库合成，还是没有库
static const char* g_cheatSource = "cheats.db";
static char g_cheatCode[8] = "????";
// ★ 第 71 轮：窗口体验包 —— 调速 / 截图 / 音量 / 全屏
static float g_speed = 1.f;             // 运行速度倍率（0.25 / 0.5 / 1 / 2 / 4）
static int   g_volume = 80;             // 音量 0..100（waveOutSetVolume）
static bool  g_fullscreen = false;
static bool  g_borderless = false;      // ★ 第 231 轮：无边框窗口（与全屏分开，可单独开）
static RECT  g_winRectBackup = {0,0,0,0};
static bool LoadThemeSmart(std::string* hit);   // 主题查找（定义见窗口段；UiInit 需要）
// ==================== ★ 第 129 轮：多槽位即时存档 ====================
//   口径：槽位是**内核无关**的 —— 一律走 IEmulatorCore::SaveState/LoadState 的字节流，
//   所以 NDS/SFC/WSC/NES/PCE 用同一套 F6/F7/槽位切换，读档时由各核自己验魔数与尺寸。
std::string g_curRomPath;                 // 当前 ROM（槽位文件与缩略图的命名依据）
static int         g_stateSlot = 1;              // 当前槽 1..5
std::string StateSlotBase(int slot)
{
    std::string base = g_curRomPath.empty() ? std::string("rom/game") : g_curRomPath;
    size_t dot = base.find_last_of('.');
    size_t sep = base.find_last_of("\\/");
    if (dot != std::string::npos && (sep == std::string::npos || dot > sep)) base = base.substr(0, dot);
    char b[32];
    snprintf(b, sizeof(b), ".slot%d.state", slot);
    return base + b;
}
std::string StatePathDefault()
{
    // 旧接口保留：等同"当前槽"（历史键 F6/F7 的语义不变）
    return StateSlotBase(g_stateSlot);
}
// ★ 第 291 轮：存档槽位面板 —— 把"5 个槽各自有没有、多大、什么时候存的"变成可断言的数据
// 时间戳 → "MM-DD HH:MM"（本地时区）；0 返回 "—"
std::string SlotTimeText(long long mtimeSec)
{
    if (mtimeSec <= 0) return "—";
    time_t t = (time_t)mtimeSec;
    struct tm tmv;
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    char b[32];
    snprintf(b, sizeof(b), "%02d-%02d %02d:%02d", tmv.tm_mon + 1, tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
    return b;
}
SlotInfo ScanSlot(int slot)
{
    SlotInfo si;
    si.index = slot;
    const std::string path = StateSlotBase(slot);
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return si;
    si.exists = true;
    fseek(f, 0, SEEK_END);
    si.bytes = (long long)ftell(f);
    fclose(f);
    struct _stat64 st;
#ifdef _WIN32
    const int wn = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    std::wstring wp(wn > 0 ? wn - 1 : 0, L'\0');
    if (wn > 0) MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wp[0], wn);
    if (_wstat64(wp.c_str(), &st) == 0) si.mtimeSec = (long long)st.st_mtime;
#else
    if (stat(path.c_str(), &st) == 0) si.mtimeSec = (long long)st.st_mtime;
#endif
    return si;
}
std::vector<SlotInfo> ScanAllSlots()
{
    std::vector<SlotInfo> out;
    for (int i = 1; i <= kStateSlots; i++) out.push_back(ScanSlot(i));
    return out;
}
// 行文本（面板与 CLI 共用同一口径）
std::string SlotLine(const SlotInfo& si, bool selected)
{
    char b[160];
    if (!si.exists)
        snprintf(b, sizeof(b), "%s 槽%d  空（未存过）", selected ? ">" : " ", si.index);
    else
        snprintf(b, sizeof(b), "%s 槽%d  %s  %lld KB", selected ? ">" : " ", si.index,
                 SlotTimeText(si.mtimeSec).c_str(), si.bytes / 1024);
    return b;
}
// ============================================================================
// ★ 第 291 轮：即时存档槽位 考卷（--slots-exam）
//   槽位面板的价值全在"这 5 个槽各自是什么状态"，所以断言全落在这件事上。
// ============================================================================
// R1799: RunWindowExam/RunSlotsExam 已拆至 src/exams/core_cli_exams.cpp
// ============================ 窗口 ============================
DisplayConfig g_disp;                     // ★ 第 126 轮：显示设置（display.json 持久化）
static int g_setTop = 0;
static int g_preset = 0;                         // ★ 第 245 轮：当前显示预设（0=自定义）
static bool g_inputViz = false;                  // ★ 第 290 轮：输入可视化（画布十字线 + 坐标）
static int  g_themePreset = 0;                    // ★ 第 293 轮：主题预设（0=自定义）
// ★ 第 296 轮：录屏分卷策略（纯函数，可断言）
//   长时间录制会把单个 .hmrec 撑到几百 MB，出了事既难传也难定位；这里给三条上限。
// 该不该收卷；reason 给出人话原因（"" = 不用收）
bool RecordShouldSplit(int frames, long long bytes, double seconds, const RecordPlan& p, std::string* reason)
{
    if (reason) reason->clear();
    if (!p.split) return false;
    if (p.maxSeconds > 0 && seconds >= p.maxSeconds) {
        if (reason) *reason = "达到时长上限 " + std::to_string(p.maxSeconds) + " 秒";
        return true;
    }
    if (p.maxFrames > 0 && frames >= p.maxFrames) {
        if (reason) *reason = "达到帧数上限 " + std::to_string(p.maxFrames);
        return true;
    }
    if (p.maxBytes > 0 && bytes >= p.maxBytes) {
        char b[96];
        snprintf(b, sizeof(b), "达到大小上限 %lld MB", p.maxBytes / (1024 * 1024));
        if (reason) *reason = b;
        return true;
    }
    return false;
}
// 分卷文件名：xxx.hmrec → xxx.p2.hmrec（第一份保持原名）
std::string RecordSegmentPath(const std::string& first, int index)
{
    if (index <= 1) return first;
    const size_t dot = first.find_last_of('.');
    const std::string stem = (dot == std::string::npos) ? first : first.substr(0, dot);
    const std::string ext = (dot == std::string::npos) ? std::string() : first.substr(dot);
    return stem + ".p" + std::to_string(index) + ext;
}
// 状态行文案："录像 02:13 · 48.2 MB · 第 2 卷"
std::string RecordStatusText(double seconds, long long bytes, int segment)
{
    const int total = (seconds < 0) ? 0 : (int)seconds;
    char b[128];
    snprintf(b, sizeof(b), "录像 %02d:%02d · %.1f MB · 第 %d 卷",
             total / 60, total % 60, bytes / (1024.0 * 1024.0), segment < 1 ? 1 : segment);
    return b;
}
// R1799: RunRecordExam 已拆至 src/exams/core_cli_exams.cpp
// ★ 第 297 轮：音频延迟自测（纯函数）
//   输入：缓冲毫秒数（驱动侧）与写前量（我们自己的环形缓冲深度），输出建议 avOffsetMs。
//   口径：音频比画面"晚到" 时要把画面也往后推，所以建议值 = 音频总延迟的一半取整（经验系数 0.5）。
int AudioSuggestedOffsetMs(int bufferMs, int writeAheadMs)
{
    if (bufferMs < 0) bufferMs = 0;
    if (writeAheadMs < 0) writeAheadMs = 0;
    const int total = bufferMs + writeAheadMs;
    int v = (total * 5 + 5) / 10;        // 四舍五入的 0.5 倍
    if (v > 200) v = 200;                // 与 --av-offset 的取值范围一致
    if (v < -200) v = -200;
    return v;
}
// 现状诊断文案
std::string AudioLatencyAdvice(int currentOffsetMs, int suggestedMs)
{
    const int d = currentOffsetMs - suggestedMs;
    char b[160];
    if (d > 15)       snprintf(b, sizeof(b), "声音偏早 %d ms：把 --av-offset 调到 %d", d, suggestedMs);
    else if (d < -15) snprintf(b, sizeof(b), "声音偏晚 %d ms：把 --av-offset 调到 %d", -d, suggestedMs);
    else              snprintf(b, sizeof(b), "音画同步良好（当前 %d ms，建议 %d ms）", currentOffsetMs, suggestedMs);
    return b;
}
// ★ 第 298 轮：崩溃自动打包（纯函数）
//   崩溃现场只有 crash/crash.txt + 快照；用户不会主动跑 --export-log，
//   所以"下次启动时自动打一个包并把路径写在日志/提示里"才是真正能收到材料的方式。
std::string CrashBundlePath(int seq)
{
    char b[96];
    snprintf(b, sizeof(b), "crash/bundle-crash%d.zip", seq < 1 ? 1 : seq);
    return b;
}
// 已有 crash.txt 且还没打过包 ⇒ 该打
bool ShouldAutoBundleCrash(bool crashExists, bool bundleExists)
{
    return crashExists && !bundleExists;
}
// 给用户看的一句话
std::string CrashBundleHint(const std::string& path, bool made)
{
    if (made) return "上次异常退出：已自动打包崩溃材料 → " + path + "（直接把这个文件发我）";
    return "上次异常退出：崩溃材料在 crash/ 目录（可跑 --export-log out.zip 打包）";
}
// R1799: RunAudioLatencyExam 已拆至 src/exams/core_cli_exams.cpp
// ============================================================================
// ★ 第 298 轮：崩溃自动打包 考卷（--bundle-exam）
// ============================================================================
// ============================================================================
// ★ 第 299 轮：多语言覆盖 考卷（--i18n-cover-exam）
// ============================================================================
// R1799: RunBundleExam 已拆至 src/exams/core_cli_exams.cpp
// ============================================================================
// ★ 第 306 轮：渲染基准（--perf-bench [iters]）
//   测的是**呈现链路**的三段，不含模拟器本身（那部分随 ROM 变化太大）：
//     ① 屏内容摆进画布（DisplayPlaceScreen）
//     ② 画布放大到窗口（DisplayBlit，按当前 display.json 的 mode/filter）
//     ③ RGB565 → BGRA 的像素转换（真实链路里每帧都要做一次）
//   结果写到 build/perf.json，供"改完有没有变快"对比。
// ============================================================================
// ★ 第 307 轮：RGB565 分量 → 8 位的查表（x*255/31 与 x*255/63 的整数结果，与逐点公式**逐位相同**）
//   为什么要表：每帧要转 512×768 个像素、每个像素 3 次除法；查表把除法换成两次数组访问。
const Rgb565Lut g_lut565;
// ★ 第 359 轮：整像素查表（65536 项 × 4 B = 256 KB；结构定义在 src/exams/exams_decls.h）
const Rgb565Lut32 g_lut565_32(g_lut565);
// ★ 第 359 轮：摆屏行复用计数（程序生命周期内累加，基准在计时前后自行清零/读取）
//   为什么要留这个计数：行缓存是"只影响速度、不影响画面"的优化——错了不会有人发现，
//   退回去了也不会有闸门红。把"转换行数 / 搬运行数"写进 perf.json，
//   就能用一条与机器快慢无关的等式（k 倍缩放 ⇒ 搬 k 行只转 1 行）把优化钉死。
long long g_placeRowsConv = 0;   // 真正做了 565→BGRA 转换的行数
long long g_placeRowsCopy = 0;   // 整行搬进画布的行数
long long g_placePixels   = 0;   // 转换过的像素数
// ============================================================================
// ★ 第 315 轮：环境自检（--doctor）
//   为什么需要：用户报"跑不起来"时，最常见的原因不是程序 bug，而是
//     · 当前目录不可写（配置/截图/封面全写不进去）
//     · 配置 json 被手改坏（解析失败 → 用默认值，但用户以为设置没生效）
//     · rom/ 不存在或里面没有认得出的卡带
//     · DPI 缩放极端值导致窗口看起来"太小/太大"
//   这里一次性把这几件事查清楚，每项给 PASS/WARN/FAIL 与**下一步动作**。
// ============================================================================
// ============================================================================
// ★ 第 328 轮：N64 内核自检（--n64-status）
//   目标：把"这个核到底做到什么程度"一次性说清（能力 / 画面 / 已知缺口 / 证据闸门），
//   避免用户拿演示级能力当商业卡带支持。输出可被闸门逐项断言。
// ============================================================================
// ============================================================================
// ============================================================================
// ★ 第 346 轮：内核自检的**公共骨架**（N64/DOS 已用，后续加核只填表）
//   输出格式固定为：核名 → 画面 → 能力（已实现） → 未实现（明确不承诺） → 证据闸门 → 口径。
//   闸门 n64-status / dos-status 依赖这些**关键字**（未实现（明确不承诺）/ 演示级 / 关键缺口词），
//   所以格式不许随手改；要加核就在下面再写一张表。
// ============================================================================
// ★ 第 351 轮：**商业卡带口径的单一来源**。
//   `--list-cores` 的这一列与 `--*-status` 的口径必须一致，否则用户会在两处看到互相矛盾的说法
//   （R351 之前就真的不一致：sfc 的 status 说"可玩级"，list-cores 却写"未验证"）。
//   四档含义：
//     是（实测）  —— 有真实商业卡带实跑并留证（NDS 双哈希黄金）
//     是（样例）  —— 有真实商业卡带样例跑通，但未逐款验证
//     未验证      —— 只跑过自写/测试 ROM
//     否（演示）  —— 明确不承诺（演示级）
// R1799: CoreClaims/Status/CheckRom/Doctor/PerfBench 已拆至 src/cli/diagnostics.cpp
static RecordPlan g_recordPlan;                    // ★ 第 296 轮：录屏上限
static double     g_recordSeconds = 0.0;           // 本卷已录时长
static long long  g_recordBytes = 0;               // 本卷已写字节
static int        g_recordSegment = 1;             // 当前卷号
static int  g_slotPanelSel = 1;                   // ★ 第 291 轮：槽位面板选中槽（1..kStateSlots）
static int  g_inputVizX = -1, g_inputVizY = -1;  // 最近一次鼠标客户区坐标（-1 = 还没动过）
static InputMapInfo g_inputVizInfo;              // 对应的映射结果（每帧更新）
static std::string g_homeCore;                   // ★ 第 253 轮：游戏库按核过滤（空 = 全部）
static int g_homeSort = 1;                        // ★ 第 254 轮：排序 0=标题 1=最近 2=游玩次数
static std::string g_setQuery;                   // ★ 第 251 轮：设置检索关键词

// 触摸和绘制共用高清路径的启用条件，面板、旋转和镜像沿用外壳画布。
static bool HdNdsView()
{
    return g_core && !strcmp(g_core->CoreName(), "nds") && g_disp.ndsHdScale > 1 &&
           !g_disp.rotate && !g_disp.mirror && g_page == PAGE_NONE;
}

// 单屏复古核高清直出路径（绕过 512×768 竖屏外壳画布，按真实宽高比铺满窗口）
static int         g_retroHdScale = 1;       // Ctrl+H 循环 1→2→3→4→1
static std::string g_osdMsg;                 // 短时标题栏 + 画面角标提示
static ULONGLONG   g_osdUntilTick = 0;
static bool        g_titleForceRefresh = false;
static bool        g_inTestMode = false;

static void InvalidateSettingsRowsCache();

static void SetWinOsd(const char* msg)
{
    g_osdMsg = (msg && *msg) ? msg : "";
    g_osdUntilTick = GetTickCount64() + 2500ULL;
    g_titleForceRefresh = true;
}

static bool HdRetroView()
{
    return g_core && g_core->ScreenCount() == 1 &&
           !g_disp.rotate && !g_disp.mirror && g_page == PAGE_NONE && !g_inputViz;
}

static const uint16_t* GetRetroSourceFb(int& sw, int& sh)
{
    sw = 0;
    sh = 0;
    if (!g_core) return nullptr;
    const char* cn = g_core->CoreName();
    if (cn && !strcmp(cn, "psx") && yeng::GetPsxGpuScale() == 2) {
        const u16* hi = PsxGetHiResFb(sw, sh);
        if (hi && sw > 0 && sh > 0) return hi;
    }
    const u16* fb = g_core->GetScreen(0);
    sw = g_core->ScreenWidth();
    sh = g_core->ScreenHeight();
    return (fb && sw > 0 && sh > 0) ? fb : nullptr;
}

static DisplayConfig HdRetroDisplayCfg(int sw, int sh, int cw, int ch, bool hiRes)
{
    DisplayConfig c = g_disp;
    if (c.mode == 1) {
        // 整数倍模式下，若源经过高清放大或窗口仅够 1× 且留黑过大（如 320×240 在 512×768 窗口或 PS1 640×480），
        // 自动退回等比铺满，彻底消除大片黑边并保持真实宽高比。
        const bool tightInt = (sw > cw || sh > ch) ||
                              (cw / sw < 2 && cw > sw * 5 / 4) ||
                              (ch / sh < 2 && ch > sh * 5 / 4);
        if (hiRes || tightInt) c.mode = 0;
    }
    if (hiRes && c.filter == 0) {
        int ox = 0, oy = 0, ow = 0, oh = 0;
        DisplayFitRect(sw, sh, cw, ch, c, &ox, &oy, &ow, &oh);
        if (ow > 0 && oh > 0 && ((ow % sw) != 0 || (oh % sh) != 0)) {
            c.filter = 1;
        }
    }
    return c;
}

static DisplayConfig HdDisplayCfg(int clientW = 0, int clientH = 0)
{
    DisplayConfig c = g_disp;
    if (c.mode == 1) c.mode = 0;   // 高清源 768×1152 在 1080p 窗口需要 0.94× 非整数缩放，整数档会裁切
    if (c.filter == 0) {
        // 按实际贴图大小选滤镜。宽屏留有左右黑边时，窗口较宽也可能在缩小画面。
        const int sw = 256 * c.ndsHdScale, sh = 384 * c.ndsHdScale;
        int x, y, w, h;
        DisplayFitRect(sw, sh, clientW, clientH, c, &x, &y, &w, &h);
        c.filter = (w > sw || h > sh) ? 2 : 1;
    }
    return c;
}

static bool HdNdsTouchFromClient(int cw, int ch, int wx, int wy, int* tx, int* ty)
{
    if (!tx || !ty || cw <= 0 || ch <= 0 || !g_core) return false;
    const int scale = g_disp.ndsHdScale;
    if (scale <= 1) return false;
    const int canvasW = 256 * scale;
    const int canvasH = 384 * scale;
    const DisplayConfig hd = HdDisplayCfg();
    int ox = 0, oy = 0, ow = 0, oh = 0;
    DisplayFitRect(canvasW, canvasH, cw, ch, hd, &ox, &oy, &ow, &oh);
    if (wx < ox || wy < oy || wx >= ox + ow || wy >= oy + oh) return false;
    const int X = (int)((long long)(wx - ox) * canvasW / ow);
    const int Y = (int)((long long)(wy - oy) * canvasH / oh);
    int lrect[2][4];
    DisplayLayoutRects(2, g_disp.screenLayout, canvasW, canvasH, lrect);
    for (int i = 0; i < 2; ++i) {
        if (i != 1) continue;                       // 触摸只在下屏
        if (lrect[i][2] <= 0 || lrect[i][3] <= 0) continue;
        int dst[4] = {0, 0, 0, 0};
        int k = 0;
        DisplayPlaceScreen(256 * scale, 192 * scale, lrect[i], dst, &k);
        if (X < dst[0] || Y < dst[1] || X >= dst[0] + dst[2] || Y >= dst[1] + dst[3]) continue;
        const int sx = (int)((long long)(X - dst[0]) * (256 * scale) / dst[2]);
        const int sy = (int)((long long)(Y - dst[1]) * (192 * scale) / dst[3]);
        *tx = sx / scale;
        *ty = sy / scale;
        return true;
    }
    return false;
}
static bool g_setSearch = false;                 // ★ 第 251 轮：设置检索模式（字母进关键词）                         // ★ 第 241 轮：设置面板滚动窗口首行（行数已超一屏）
// The last complete client frame is also used by Windows window previews.
// Artwork is opt-in for the running desktop session. Only raise 1x when a
// pack matches this exact ROM. Never save that temporary scale as a preference.
static void ApplyLibraryArtwork()
{
    if (g_artRaisedScale) {
        g_disp.ndsHdScale = 1;
        NdsSetHdScale(1);
        g_artRaisedScale = false;
    }
    if (!g_core || g_core != CoreById("nds")) return;
    const int count = ndshd::LoadPack(g_artEnabled ? "nds-hd" : "");
    if (count > 0 && g_disp.ndsHdScale == 1) {
        const int target = (ndshd::PackTileWidth() >= 48) ? 6 : 3;
        g_disp.ndsHdScale = target;
        NdsSetHdScale(target);
        g_artRaisedScale = true;
    }
    LOGI("游戏库: 高清图块 %d（%dpx），显示 %d×", count, ndshd::PackTileWidth(), g_disp.ndsHdScale);
}
static bool SaveDisplayPreferences()
{
    DisplayConfig saved = g_disp;
    if (g_artRaisedScale) saved.ndsHdScale = 1;
    return saved.Save(DisplayConfig::DefaultPath());
}
static HomeLayout CurrentLibraryLayout()
{
    RECT rc{};
    if (g_hwnd) GetClientRect(g_hwnd, &rc);
    return HomeLayout(HomeLayout::Width(rc.right, rc.bottom));
}
static void SelectLibraryItem(int position)
{
    g_homeSel = GameLibrary::ClampSel(position, (int)g_homeView.size());
    g_homeDirty = true;
    g_homeStatus.clear();
}
static void EndLibrarySearch(bool clear)
{
    g_homeSearchMode = false;
    g_librarySearch.Hide();
    g_homeDirty = true;
    if (clear) {
        g_homeQuery.clear();
        g_homeSel = 0;
        RebuildHomeView();
    }
}
static bool LibraryEditKey(const MSG& msg)
{
    if (!g_homeSearchMode || !g_librarySearch.Owns(msg.hwnd) || msg.message != WM_KEYDOWN) return false;
    switch (msg.wParam) {
    case VK_UP: case VK_DOWN:
        SelectLibraryItem(g_homeSel + (msg.wParam == VK_UP ? -1 : 1));
        return true;
    case VK_RETURN: case VK_ESCAPE: case VK_TAB:
        // Avoid converting the very same Enter/Esc into a second action in UiUpdate.
        EndLibrarySearch(msg.wParam == VK_ESCAPE);
        g_homeSkipKeys = true;
        g_homeActivate = msg.wParam == VK_RETURN && !g_homeView.empty();
        return true;
    }
    return false;
}

static const char* LibraryText(const char* zh, const char* en)
{
    return I18nLang() == LANG_EN ? en : zh;
}
// Adding a game records its existing path. No ROM is moved, opened, or counted as played.
// Supports dropped/selected folders (1 level deep) and .zip/.7z/.cso/.cia containers.
static int AddLibraryFiles(const std::vector<std::wstring>& rawPaths, std::string* outSinglePath = nullptr)
{
    std::vector<std::wstring> paths;
    paths.reserve(rawPaths.size());
    for (const std::wstring& p : rawPaths) {
        const DWORD attrs = GetFileAttributesW(p.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES) continue;
        if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
            WIN32_FIND_DATAW fd{};
            HANDLE fh = FindFirstFileW((p + L"\\*").c_str(), &fd);
            if (fh != INVALID_HANDLE_VALUE) {
                do {
                    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                    paths.push_back(p + L"\\" + fd.cFileName);
                } while (FindNextFileW(fh, &fd));
                FindClose(fh);
            }
        } else {
            paths.push_back(p);
        }
    }
    const int before = g_lib.Size();
    int first = -1, skipped = 0;
    std::string singleCandidate;
    int validCount = 0;
    for (const std::wstring& path : paths) {
        const DWORD attrs = GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) { ++skipped; continue; }
        std::string utf8(path.size()*4, 0);
        const int n = WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,path.data(),(int)path.size(),
                                          utf8.data(),(int)utf8.size(),nullptr,nullptr);
        if (n<=0) { ++skipped; continue; }
        utf8.resize(n);
        std::replace(utf8.begin(),utf8.end(),'\\','/');
        std::string cid = GameLibrary::CoreIdForPath(utf8);
        if (cid.empty() && (yandroid::IsZipPath(utf8.c_str()) || yandroid::Is7zPath(utf8.c_str()) ||
                            yandroid::IsCsoPath(utf8.c_str()) || yandroid::IsCiaPath(utf8.c_str()))) {
            std::string tmpRom, tmpCore, tmpErr;
            if (yandroid::ResolveRomPath(utf8, "zipcache", tmpRom, tmpCore, tmpErr) && !tmpCore.empty()) {
                cid = tmpCore;
            }
        }
        if (cid.empty()) { ++skipped; continue; }
        ++validCount;
        singleCandidate = utf8;
        int existing = g_lib.FindByPath(utf8);
        if (existing >= 0) {
            if (first < 0) first = existing;
            ++skipped;
            continue;
        }
        const int idx = g_lib.UpsertWithMeta(utf8, GameLibrary::TitleForPath(utf8), cid);
        if (first<0) first=idx;
    }
    if (outSinglePath && validCount == 1 && paths.size() == 1) *outSinglePath = singleCandidate;
    const int added = g_lib.Size()-before;
    if (added>0) {
        const bool saved = g_lib.Save(GameLibrary::DefaultPath());
        g_homeTab = 2;
        g_homeQuery.clear();
        g_homeCore.clear();
        RebuildHomeView();
        auto it = std::find(g_homeView.begin(),g_homeView.end(),first);
        if (it != g_homeView.end()) SelectLibraryItem((int)(it-g_homeView.begin()));
        if (!saved) {
            g_homeStatus = LibraryText("已临时添加，游戏库写入失败","Added for this session only. Could not save library");
            return added;
        }
    } else if (first >= 0) {
        g_homeTab = 2;
        g_homeQuery.clear();
        g_homeCore.clear();
        RebuildHomeView();
        auto it = std::find(g_homeView.begin(),g_homeView.end(),first);
        if (it != g_homeView.end()) SelectLibraryItem((int)(it-g_homeView.begin()));
    }
    char message[160];
    snprintf(message,sizeof(message),LibraryText("已添加 %d 款，跳过 %d 个同名或不支持的文件",
        "Added %d games, skipped %d duplicate names or unsupported files"),added,skipped);
    g_homeStatus = message;
    g_homeDirty = true;
    return added;
}
static void ChooseLibraryFiles()
{
    // The native picker handles multiple selection and IME. OFN_NOCHANGEDIR is
    // essential: relative saves, art and configuration belong to the original cwd.
    std::vector<wchar_t> names(65536);
    OPENFILENAMEW picker{};
    picker.lStructSize = sizeof(picker);
    picker.hwndOwner = g_hwnd;
    picker.lpstrFilter = L"ROM / Archive\0*.nds;*.dsi;*.gba;*.gb;*.gbc;*.nes;*.fds;*.md;*.gen;*.smd;*.bin;*.pce;*.tg16;*.sgx;*.ws;*.wsc;*.ngp;*.ngc;*.vb;*.vboy;*.elf;*.prx;*.pbp;*.psp;*.sfc;*.smc;*.swc;*.cue;*.iso;*.chd;*.cso;*.m3u;*.psx;*.n64;*.z64;*.v64;*.sms;*.gg;*.msx;*.tap;*.sna;*.z80;*.com;*.zip;*.7z\0";
    picker.lpstrTitle = I18nLang()==LANG_EN ? L"Add games" : L"添加游戏";
    picker.lpstrFile = names.data();
    picker.nMaxFile = (DWORD)names.size();
    picker.Flags = OFN_EXPLORER | OFN_ALLOWMULTISELECT | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_NOCHANGEDIR | OFN_DONTADDTORECENT | OFN_HIDEREADONLY;
    const BOOL ok = GetOpenFileNameW(&picker);
    g_homeSkipKeys = true;
    if (!ok) {
        if (CommDlgExtendedError()) g_homeStatus = LibraryText("无法打开所选文件","Could not add the selected files");
        return;
    }
    std::vector<std::wstring> files;
    const std::wstring base=names.data();
    const wchar_t* next=names.data()+base.size()+1;
    if (!*next) files.push_back(base);
    else for (; *next; next+=wcslen(next)+1) files.push_back(base+L"\\"+next);
    AddLibraryFiles(files);
}
static void LibraryAction(int id)
{
    g_homeDirty = true;
    const int n = (int)g_homeView.size();
    const int index = g_homeSel >= 0 && g_homeSel < n ? g_homeView[g_homeSel] : -1;
    const GameEntry* item = index >= 0 && index < g_lib.Size() ? &g_lib.Entries()[index] : nullptr;
    if (g_quickOpen) { LibrarySettingAction(id); return; }
    if (g_tagOpen) {
        if (id == HomeClose || id == HomeTags) {
            g_tagOpen = false;
        } else if (item && id >= HomeTag && id-HomeTag < (int)GameLibrary::PresetTags().size()) {
            g_tagSel = id-HomeTag;
            const std::string tag = GameLibrary::PresetTags()[g_tagSel];
            if (g_lib.ToggleTag(item->path, tag) >= 0) {
                g_lib.Save(GameLibrary::DefaultPath());
                RebuildHomeView();
                // A tag filter can remove the game being edited. Never redirect a change to the next game.
                auto it = std::find(g_homeView.begin(), g_homeView.end(), index);
                if (it == g_homeView.end()) g_tagOpen = false;
                else g_homeSel = (int)(it-g_homeView.begin());
            }
        }
        return;
    }
    if (id == HomeSearch) {
        if (!g_homeSearchMode && g_hwnd) {
            g_homeSearchMode = g_librarySearch.Open(g_hwnd, g_homeQuery);
            g_homeStatus.clear();
        }
        return;
    }
    if (g_homeSearchMode || id == HomeClear) EndLibrarySearch(id == HomeClear);
    if (id == HomeClear || id == HomeNone) return;
    g_homeStatus.clear();
    if (id == HomeReset) {
        if (!g_homeQuery.empty() || !g_homeCore.empty()) {
            g_homeCore.clear();
            EndLibrarySearch(true);
            return;
        }
        id = g_lib.Size() ? HomeAll : HomeAdd;
    }
    if (id == HomeAdd) {
        ChooseLibraryFiles();
    } else if (id == HomeArt) {
        g_artToggled = true;
        g_artEnabled = !g_artEnabled;
        ApplyLibraryArtwork();
        if (!g_artEnabled) {
            g_homeStatus = LibraryText("已关闭高清图块","HD art off");
        } else if (!g_core) {
            g_homeStatus = LibraryText("高清图块已开启，启动匹配的游戏后自动启用","HD art on for supported games");
        } else if (g_core != CoreById("nds") || !ndshd::PackSize()) {
            g_homeStatus = LibraryText("当前游戏没有匹配的图块，保留原画","No matching pack for this game");
        } else if (g_disp.rotate || g_disp.mirror) {
            g_homeStatus = LibraryText("请关闭旋转与镜像以显示高清图块","Disable rotation and mirroring for HD art");
        } else {
            char msg[128];
            snprintf(msg, sizeof(msg),
                     LibraryText("高清图块已载入（%d 块 · %d×），按 Tab 返回游戏",
                                 "HD art loaded (%d tiles · %dx). Press Tab to return"),
                     ndshd::PackSize(), g_disp.ndsHdScale);
            g_homeStatus = msg;
        }
    } else if (id == HomeSettings) {
        g_quickOpen = true;
        g_quickGroup = g_quickSel = 0;
        g_homeHover = HomeNone;
    } else if (id >= HomeRecent && id <= HomeAll) {
        g_homeTab = id - HomeRecent;
        g_homeSel = 0;
        RebuildHomeView();
    } else if (id == HomeSort || id == HomeCore) {
        if (id == HomeSort) {
            g_homeSort = (g_homeSort + 1) % 3;
            const char* names[] = {LibraryText("标题","Title"),LibraryText("最近游玩","Recent"),LibraryText("游玩次数","Play count")};
            g_homeStatus = std::string(LibraryText("排序 · ","Sort · ")) + names[g_homeSort];
        } else {
            std::vector<std::string> cores{""};
            for (const auto& e : g_lib.Entries())
                if (std::find(cores.begin(), cores.end(), e.coreId) == cores.end()) cores.push_back(e.coreId);
            auto current = std::find(cores.begin(), cores.end(), g_homeCore);
            g_homeCore = current == cores.end() || ++current == cores.end() ? "" : *current;
            g_homeStatus = g_homeCore.empty() ? LibraryText("全部平台","All systems") :
                std::string(LibraryText("平台 · ","System · ")) + g_homeCore;
        }
        g_homeSel = 0;
        RebuildHomeView();
    } else if (id == HomeScan) {
        const int before = g_lib.Size();
        const int scan = g_lib.ScanDir("rom");
        const int added = g_lib.Size()-before;
        if (added > 0) g_lib.Save(GameLibrary::DefaultPath());
        RebuildHomeView();
        char b[128];
        snprintf(b,sizeof(b),LibraryText("扫描完成，新增 %d 款，共 %d 款","Scan complete. %d added, %d total"),added,g_lib.Size());
        g_homeStatus = scan < 0 ? LibraryText("无法读取 rom 文件夹","Cannot read rom folder") : b;
        LOGI("主界面: %s",g_homeStatus.c_str());
    } else if (id == HomePrev || id == HomeNext) {
        const auto layout = CurrentLibraryLayout();
        int next = layout.PageStart(g_homeSel) + (id == HomePrev ? -1 : 1) * layout.Capacity();
        if (next >= 0 && next < n) SelectLibraryItem(next);
    } else if (item) {
        if (id == HomePlay) {
            g_homeActivate = true;
        } else if (id == HomeTags) {
            g_tagOpen = true;
            g_tagSel = 0;
            g_tagTitle = item->title;
        } else if (id == HomeStar) {
            const int result = g_lib.ToggleFavorite(item->path);
            if (result >= 0) {
                g_lib.Save(GameLibrary::DefaultPath());
                RebuildHomeView();
                g_homeStatus = result ? LibraryText("已加入收藏","Added to favorites") : LibraryText("已取消收藏","Removed from favorites");
            }
        } else if (id == HomeSecond) {
            const bool ok = FileExistsUTF8(item->path) && SpawnSecondWindow(item->path);
            g_homeStatus = ok ? LibraryText("已在新窗口打开","Opened in a new window") : LibraryText("新窗口启动失败","Could not open a new window");
        }
    }
}
static bool LibraryStepCheck()
{
    static const bool steps = []() {
        const char* mode = getenv("HMDS_DESKTOP_CHECK");
        return mode && !strcmp(mode, "steps");
    }();
    return steps;
}
static void LibraryPointer(HWND h, UINT msg, LPARAM lp)
{
    RECT rc{};
    GetClientRect(h,&rc);
    if (rc.right<=0 || rc.bottom<=0) return;
    const HomeLayout layout = CurrentLibraryLayout();
    const int x = (short)LOWORD(lp) * layout.width / rc.right;
    const int y = (short)HIWORD(lp) * 768 / rc.bottom;
    const int n = (int)g_homeView.size(), top = layout.PageStart(g_homeSel);
    const int hit = g_quickOpen ? layout.SettingHit(x,y) : layout.Hit(x,y,n-top,g_homeSearchMode || !g_homeQuery.empty(),n>layout.Capacity(),
                               g_tagOpen ? (int)GameLibrary::PresetTags().size() : -1);
    if (msg == WM_MOUSEMOVE) {
        // Posted test moves do not move the real pointer. In this one mode the
        // test posts its own WM_MOUSELEAVE rather than receiving a spurious one.
        if (!g_trackingHome && !LibraryStepCheck()) {
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,h,0};
            g_trackingHome = TrackMouseEvent(&t) != FALSE;
        }
        if (g_homeHover != hit) {
            g_homeHover = hit;
            g_homeStatus.clear();
        }
        SetCursor(LoadCursorW(nullptr, hit == HomeSearch ? IDC_IBEAM : hit == HomeNone ? IDC_ARROW : IDC_HAND));
    } else if (hit >= HomeCard) {
        if (g_homeSearchMode) EndLibrarySearch(false);
        SelectLibraryItem(top + hit - HomeCard);
        g_homeActivate = msg == WM_LBUTTONDBLCLK;
    } else if (msg == WM_LBUTTONDOWN) {
        LibraryAction(hit);
    }
}
static HDC g_presentDC = nullptr;
// Forward declarations for Win32 message handlers
bool StartGame(const std::string& path);
static bool FlushDesktopBattery(IEmulatorCore* core, const std::string& romPath, bool force);

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
        case WM_PAINT:
            if (g_page == PAGE_HOME && g_presentDC && !g_homeDirty) {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(h, &ps);
                const RECT& r = ps.rcPaint;
                BitBlt(dc,r.left,r.top,r.right-r.left,r.bottom-r.top,g_presentDC,r.left,r.top,SRCCOPY);
                EndPaint(h,&ps);
                return 0;
            }
            break;
        case WM_PRINT:
            if (!(lp & PRF_CLIENT) || (lp & PRF_NONCLIENT)) return DefWindowProcW(h, msg, wp, lp);
            // fall through
        case WM_PRINTCLIENT: {
            if (g_presentDC && wp) {
                RECT rc = {};
                GetClientRect(h, &rc);
                BitBlt((HDC)wp, 0, 0, rc.right, rc.bottom, g_presentDC, 0, 0, SRCCOPY);
            }
            return 0;
        }
        case WM_DROPFILES: {
            HDROP hDrop = (HDROP)wp;
            const UINT count = DragQueryFileW(hDrop, 0xFFFFFFFFu, nullptr, 0);
            std::vector<std::wstring> dropped;
            dropped.reserve(count);
            for (UINT i = 0; i < count; ++i) {
                const UINT len = DragQueryFileW(hDrop, i, nullptr, 0);
                if (len == 0) continue;
                std::wstring buf(len + 1, L'\0');
                if (DragQueryFileW(hDrop, i, buf.data(), len + 1) > 0) {
                    buf.resize(len);
                    dropped.push_back(std::move(buf));
                }
            }
            DragFinish(hDrop);
            std::string singleRom;
            AddLibraryFiles(dropped, &singleRom);
            if (!singleRom.empty()) {
                if (g_page == PAGE_HOME) {
                    g_homeActivate = true;
                } else {
                    if (StartGame(singleRom)) g_page = PAGE_NONE;
                }
            }
            return 0;
        }
        case WM_CLOSE: g_running = false; PostQuitMessage(0); return 0;
        case WM_KEYDOWN:
            // ★ 第 67 轮：有外壳面板时 Esc 由 UI 状态机用于"关面板"，不退出程序
            if (wp == VK_ESCAPE && g_page == PAGE_NONE) { g_running = false; PostQuitMessage(0); }
            if ((GetKeyState(VK_CONTROL) < 0) && ((lp & ((LPARAM)1 << 30)) == 0) &&
                !g_homeSearchMode && !g_cheatSearchMode && g_cheatEditMode == 0 && !g_setSearch) {
                if (wp == 'H') {
                    if (g_core && !strcmp(g_core->CoreName(), "nds")) {
                        const int cur = yeng::GetNdsHdScale();
                        const int next = (cur >= 1 && cur < 4) ? (cur + 1) : 1;
                        yeng::SetNdsHdScale(next);
                        g_artRaisedScale = false;
                        g_disp.ndsHdScale = yeng::GetNdsHdScale();
                        InvalidateSettingsRowsCache();
                        char buf[64];
                        snprintf(buf, sizeof(buf), "NDS HD: %dx", g_disp.ndsHdScale);
                        SetWinOsd(buf);
                        LOGI("热键: Ctrl+H ⇒ NDS 高清倍率 %dx", g_disp.ndsHdScale);
                    } else {
                        g_retroHdScale = (g_retroHdScale >= 1 && g_retroHdScale < 4) ? (g_retroHdScale + 1) : 1;
                        char buf[64];
                        snprintf(buf, sizeof(buf), "Retro HD: %dx", g_retroHdScale);
                        SetWinOsd(buf);
                        LOGI("热键: Ctrl+H ⇒ Retro HD 倍率 %dx", g_retroHdScale);
                    }
                    return 0;
                }
                if (wp == 'G') {
                    const bool on = !(yeng::GetGbaColorCorrection() || yeng::GetGbColorCorrection());
                    yeng::SetGbaColorCorrection(on);
                    yeng::SetGbColorCorrection(on);
                    SetWinOsd(on ? "LCD Color: ON" : "LCD Color: OFF");
                    LOGI("热键: Ctrl+G ⇒ GBA/GBC LCD 色彩校正 %s", on ? "开" : "关");
                    return 0;
                }
                if (wp == 'P') {
                    const int cur = yeng::GetPsxGpuScale();
                    const int next = (cur == 2) ? 1 : 2;
                    yeng::SetPsxGpuScale(next);
                    SetWinOsd(next == 2 ? "PS1 3D: 2x (640x480)" : "PS1 3D: 1x (320x240)");
                    LOGI("热键: Ctrl+P ⇒ PS1 内部 3D 分辨率 %s", next == 2 ? "2x (640x480)" : "1x (320x240)");
                    return 0;
                }
                if (wp == 'V') {
                    const int next = (yeng::GetVbPaletteMode() + 1) % 3;
                    yeng::SetVbPaletteMode(next);
                    static const char* kVbNames[3] = { "VB 3D: Red-Black", "VB 3D: Red-Cyan Anaglyph", "VB 3D: Grayscale" };
                    SetWinOsd(kVbNames[next]);
                    LOGI("热键: Ctrl+V ⇒ Virtual Boy 配色 %s", kVbNames[next]);
                    return 0;
                }
            }
            return 0;
        case WM_SIZE:
            g_homeDirty = true;
            if (g_homeSearchMode) g_librarySearch.Resize();
            break;
        case WM_CTLCOLOREDIT:
            if (g_librarySearch.Owns((HWND)lp)) {
                HDC dc = (HDC)wp;
                SetTextColor(dc, RGB(244,248,252));
                SetBkColor(dc, RGB(28,38,51));
                SetDCBrushColor(dc, RGB(28,38,51));
                return (LRESULT)GetStockObject(DC_BRUSH);
            }
            break;
        case WM_COMMAND:
            if (HIWORD(wp)==EN_CHANGE && g_homeSearchMode && g_librarySearch.Owns((HWND)lp)) {
                g_homeQuery = g_librarySearch.Text();
                g_homeSel = 0;
                RebuildHomeView();
                return 0;
            }
            break;
        case WM_MOUSELEAVE:
            g_trackingHome = false;
            g_homeHover = HomeNone;
            return 0;
        case WM_MOUSEWHEEL:
            if (g_page == PAGE_HOME && g_quickOpen) {
                g_quickSel = (g_quickSel + (GET_WHEEL_DELTA_WPARAM(wp)>0 ? -1 : 1) +
                              HomeLayout::settingRows) % HomeLayout::settingRows;
                g_homeDirty = true;
                return 0;
            }
            if (g_page == PAGE_HOME && !g_tagOpen && !g_homeView.empty()) {
                const int dir = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
                SelectLibraryItem(g_homeSel + dir);
                return 0;
            }
            return DefWindowProcW(h, msg, wp, lp);
        case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK:
        case WM_LBUTTONDOWN: case WM_MOUSEMOVE: case WM_LBUTTONUP:
        case WM_RBUTTONDOWN: case WM_RBUTTONUP: {
            if (g_page == PAGE_HOME) {
                if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK)
                    LibraryPointer(h, msg, lp);
                return 0;
            }
            if (msg == WM_LBUTTONDBLCLK) msg = WM_LBUTTONDOWN;
            if (msg == WM_RBUTTONDBLCLK) msg = WM_RBUTTONDOWN;
            // ★ 第 238b 轮：鼠标当触摸 —— 左键（或右键）在下屏按下/拖拽/长按 = 触摸按住；
            //   抬起 = 松手。可在设置面板关掉（鼠标键盘玩家不希望误触）。
            g_inputVizX = LOWORD(lp);
            g_inputVizY = HIWORD(lp);
            const bool isDownMsg = (msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN);
            const bool isUpMsg   = (msg == WM_LBUTTONUP   || msg == WM_RBUTTONUP);
            bool held = (wp & (MK_LBUTTON | MK_RBUTTON)) != 0 || isDownMsg;
            int tx = 0, ty = 0;
            bool hit = false;
            if (g_core == CoreById("nds") && g_disp.mouseTouch && held && !isUpMsg) {
                RECT rc = {};
                GetClientRect(h, &rc);
                int cx = 0, cy = 0, scr = -1;
                if (HdNdsView()) {
                    hit = HdNdsTouchFromClient(rc.right - rc.left, rc.bottom - rc.top,
                                               LOWORD(lp), HIWORD(lp), &tx, &ty);
                } else {
                    hit = DisplayClientToCanvas(rc.right - rc.left, rc.bottom - rc.top,
                                                LOWORD(lp), HIWORD(lp), g_disp, &cx, &cy) &&
                          DisplayCanvasToScreen(2, g_disp.screenLayout, 256, 192,
                                                cx, cy, &scr, &tx, &ty) &&
                          scr == 1;                                    // 触摸只在下屏
                }
            }
            static bool sTouchWasDown = false;
            if (hit) {
                g_nds.SetTouch(true, tx << 4, ty << 4);
                if (!sTouchWasDown) LOGI("触摸: 按下 (%d,%d)", tx, ty);
                sTouchWasDown = true;
                return 0;
            }
            if (sTouchWasDown) LOGI("触摸: 松开");
            sTouchWasDown = false;
            g_nds.SetTouch(false, 0, 0);
            return 0;
        }
    }
    return DefWindowProcW(h, msg, wp, lp);
}
// ==================== ★ 第 231 轮：全屏 / 无边框窗口 ====================
//   口径：
//     · 全屏 = 去掉边框 + 铺满**当前窗口所在的那块显示器**（不是主屏：多显示器时主屏可能不是这块）；
//     · 无边框窗口 = 只去标题栏，尺寸/位置不变（可单独开，退出后恢复原矩形）；
//     · 两个状态都记在 window.json（borderless 字段），下次启动照旧。
static void ApplyWindowStyle(bool fullscreen, bool borderless)
{
    if (!g_hwnd) return;
    LONG st = GetWindowLongW(g_hwnd, GWL_STYLE);
    if (fullscreen || borderless) {
        st &= ~WS_OVERLAPPEDWINDOW;
        st |= WS_POPUP;
    } else {
        st &= ~WS_POPUP;
        st |= WS_OVERLAPPEDWINDOW;
    }
    SetWindowLongW(g_hwnd, GWL_STYLE, st);
}
static void ToggleFullscreen()
{
    if (!g_hwnd) return;
    if (!g_fullscreen) {
        GetWindowRect(g_hwnd, &g_winRectBackup);
        // 选"当前窗口所在显示器"，而不是固定主屏
        HMONITOR mon = MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        int rx = 0, ry = 0, rw = GetSystemMetrics(SM_CXSCREEN), rh = GetSystemMetrics(SM_CYSCREEN);
        if (GetMonitorInfoW(mon, &mi)) {
            rx = mi.rcMonitor.left; ry = mi.rcMonitor.top;
            rw = mi.rcMonitor.right - mi.rcMonitor.left;
            rh = mi.rcMonitor.bottom - mi.rcMonitor.top;
        }
        g_fullscreen = true;
        ApplyWindowStyle(true, g_borderless);
        SetWindowPos(g_hwnd, HWND_TOP, rx, ry, rw, rh, SWP_SHOWWINDOW | SWP_FRAMECHANGED);
        LOGI("外壳: 全屏开（显示器 %d,%d %dx%d；Ctrl+F11 / Alt+Enter 退出）", rx, ry, rw, rh);
    } else {
        g_fullscreen = false;
        ApplyWindowStyle(false, g_borderless);
        const int w = g_winRectBackup.right - g_winRectBackup.left;
        const int h = g_winRectBackup.bottom - g_winRectBackup.top;
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, g_winRectBackup.left, g_winRectBackup.top, w, h,
                     SWP_SHOWWINDOW | SWP_FRAMECHANGED);
        LOGI("外壳: 全屏关");
    }
}
static void SetBorderless(bool on)
{
    g_borderless = on;
    if (g_fullscreen) {
        LOGI("外壳: 无边框窗口 ⇒ %s（全屏中，退出全屏后生效）", on ? "开" : "关");
        return;
    }
    if (!g_hwnd) return;
    RECT rc = {};
    GetWindowRect(g_hwnd, &rc);
    ApplyWindowStyle(false, on);
    SetWindowPos(g_hwnd, HWND_NOTOPMOST, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                 SWP_SHOWWINDOW | SWP_FRAMECHANGED);
    LOGI("外壳: 无边框窗口 ⇒ %s", on ? "开" : "关");
}
// ============================================================================
// ★ 第 67 轮：外壳接入真实窗口
//   架构：**后缓冲（512×768 32bpp DIB）** → ① 把双屏画面按 2× 拉伸画进去
//         ② 用**与 --ui-shot 完全同一份** `ShellDraw()` 叠加外壳 → ③ 一次 `BitBlt` 上屏。
//   ⇒ UI 改动在"离屏验收"与"真机窗口"两条路径上必然一致（同一绘制代码）。
//   键盘：Tab 面板 / F1 设置 / F2 金手指 / Esc 关面板（无面板时退出）/ ↑↓ 选择 /
//         空格·Enter 激活 / ←→ 调值 / F5 立即落盘 / T 重载 theme.json
//   ★ 面板动画由 `animMs` + `easing` 驱动：`panelT` 以 1000/animMs 的速率逼近目标，绘制时再套缓动。
// ============================================================================
static HBITMAP   g_backBmp = nullptr;
static HDC       g_backDC  = nullptr;
static u32*      g_backBits = nullptr;
// （g_disp 在第 228 轮已上移到 WndProc 之前，触摸映射要用它）
static void UiInit()
{
    HDC sdc = GetDC(nullptr);
    BITMAPINFO bmi; memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = 512;
    bmi.bmiHeader.biHeight = -768;              // 自上而下
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    g_backBmp = CreateDIBSection(sdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    g_backBits = (u32*)bits;
    g_backDC = CreateCompatibleDC(sdc);
    SelectObject(g_backDC, g_backBmp);
    ReleaseDC(nullptr, sdc);
    std::string tp;
    if (LoadThemeSmart(&tp)) LOGI("外壳: 已载入主题 %s（标题「%s」动画 %dms 缓动 %d）", tp.c_str(), g_theme.title.c_str(), g_theme.animMs, g_theme.easing);
    else                     LOGI("外壳: 未找到 theme.json ⇒ 使用内置默认主题");
}
// ★ 按键来源二选一：真实窗口用 `GetAsyncKeyState`；`--ui-sim` 用 `g_simKey` 钩子（确定性）。
//   起因：无窗口环境下用 SendInput 注入**扩展键**（方向键）时异步键态会逐帧抖动 ⇒ 边沿检测重复触发；
//   而 F1/F2/Esc 等普通键注入正常。仿真只需确定性地驱动 UI 状态机，故用钩子，真实路径不受影响。
static int g_simKey = 0;      // 非 0 = 仿真正在按住该虚拟键
// 键态表：**文件级**（不用函数内 static；曾出现"函数内 static 每帧被读回 0"的怪象）
static u8  g_keyPrev[256];
static u8  g_keyNow[256];
static const bool g_uiKeyDbg = (getenv("HMDS_UIKEY_DBG") != nullptr);
// 每帧**先**统一采样一次异步键态（读一次即固定），再由各 UI 逻辑查询边沿
static void KeySample()
{
    for (int k = 0; k < 256; k++) g_keyPrev[k] = g_keyNow[k];
    for (int k = 0; k < 256; k++) {
        bool async = ((GetAsyncKeyState(k) & 0x8000) != 0);
        if (!async && k != 0 && g_simKey == k) async = true;      // 仿真钩子
        g_keyNow[k] = async ? 1 : 0;
    }
}
static bool KeyEdge(int vk)
{
    bool now = g_keyNow[vk] != 0, prev = g_keyPrev[vk] != 0;
    bool e = now && !prev;
    if (g_uiKeyDbg && (vk == VK_DOWN || vk == VK_UP))
        LOGI("KeyEdge 探针 vk=0x%02X now=%d prev=%d sim=%d edge=%d", vk, (int)now, (int)prev, g_simKey, (int)e);
    return e;
}
static CheatGame* CurCheatGame() { return const_cast<CheatGame*>(g_nds.cheat.Cur()); }
// ★ 第 68 轮：金手指"常用/全部"视图 —— 功能完整（335 条都在）但 UI 默认只展示常用项。
//   常用视图内容 = 收藏项（首次运行由预置关键词自动标记），"最近启用过的"排在前面。
static std::vector<int> g_cheatView;
static int g_cheatViewMode = 0;      // 0 = 常用（默认），1 = 全部
// ★ 第 131 轮：检索匹配（纯函数，便于考卷断言）
//   口径：空关键词 = 全部；否则名字包含关键词即命中；**大小写不敏感**（金手指名以英文为主，
//   用户不会记得大小写）。中文名按 UTF-8 字节比较——没有输入法时打不出中文，这是诚实的限制。
std::vector<int> CheatMatchItems(const CheatGame& cg, const std::string& q)
{
    std::vector<int> out;
    auto lower = [](std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); return s; };
    const std::string qq = lower(q);
    for (size_t i = 0; i < cg.items.size(); i++) {
        if (qq.empty() || lower(cg.items[i].name).find(qq) != std::string::npos) out.push_back((int)i);
    }
    return out;
}
static void RebuildCheatView()
{
    g_cheatView.clear();
    CheatGame* cg = CurCheatGame();
    if (!cg) return;
    // ★ 第 131 轮：检索优先 —— 有关键词时按名字子串过滤，视图自动覆盖"常用/全部"
    if (!g_cheatQuery.empty()) {
        g_cheatView = CheatMatchItems(*cg, g_cheatQuery);
        return;
    }
    if (g_cheatViewMode == 1) {
        for (size_t i = 0; i < cg->items.size(); i++) g_cheatView.push_back((int)i);
        return;
    }
    for (int r : cg->recent)                       // 最近用过的置顶
        if (r >= 0 && r < (int)cg->items.size() && cg->items[r].favorite) g_cheatView.push_back(r);
    for (size_t i = 0; i < cg->items.size(); i++) {
        if (!cg->items[i].favorite) continue;
        bool dup = false;
        for (int v : g_cheatView) if (v == (int)i) { dup = true; break; }
        if (!dup) g_cheatView.push_back((int)i);
    }
}
// ★ 第 277 轮：扫描 cheats/*.txt（FindFirstFileW 避开中文路径乱码），逐份探测
static void RebuildCheatImportList()
{
    g_cheatImportCands.clear();
    g_cheatImportLabel.clear();
    g_cheatImportInfo.clear();
    g_cheatImportDup.clear();
    CheatGame* cg = CurCheatGame();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(L"cheats/*.txt", &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char name[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, 511, nullptr, nullptr);
            std::string path = std::string("cheats/") + name;
            CheatImportCandidate cand;
            if (!CheatProbeImportFile(path.c_str(), &cand, cg)) continue;
            char info[128];
            snprintf(info, sizeof(info), "%s %d条/%d行 新增%d 重复%d", cand.format.c_str(),
                     cand.items, cand.lines, cand.newItems, cand.dupItems);
            g_cheatImportCands.push_back(cand);
            g_cheatImportLabel.push_back(cand.fileName);
            g_cheatImportInfo.push_back(info);
            g_cheatImportDup.push_back(cand.newItems == 0 ? 1 : 0);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (g_cheatImportSel >= (int)g_cheatImportCands.size())
        g_cheatImportSel = g_cheatImportCands.empty() ? 0 : (int)g_cheatImportCands.size() - 1;
    LOGI("金手指: 导入面板扫描到 %d 份候选文本", (int)g_cheatImportCands.size());
}
static int CurCheatIdx()
{
    if (g_sel < 0 || g_sel >= (int)g_cheatView.size()) return -1;
    return g_cheatView[g_sel];
}
// 主题查找（统一入口）：`./theme.json` → `<exe 目录>/theme.json` → `<exe 目录>/../theme.json`
//   （本工程 exe 在 `build/`、主题在仓库根 ⇒ 第三种候选正好覆盖；用户从任意目录启动都能生效）
static bool LoadThemeSmart(std::string* hit)
{
    const char* cands[3] = { "theme.json", nullptr, nullptr };
    static std::string a, b;
    char exe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    char* sl = strrchr(exe, '\\');
    if (sl) {
        sl[1] = 0;
        a = std::string(exe) + "theme.json";
        b = std::string(exe) + "..\\theme.json";
        cands[1] = a.c_str(); cands[2] = b.c_str();
    }
    static const char* label[3] = { "工作目录/theme.json", "exe 目录/theme.json", "exe 上级目录/theme.json" };
    for (int i = 0; i < 3; i++) if (cands[i] && g_theme.LoadFromFile(cands[i])) {
        // ★ 只回传**标签**而非原始 ANSI 路径：中文路径是 GBK 字节，直接进 UTF-8 日志会让 grep 判为二进制
        if (hit) *hit = label[i];
        return true;
    }
    return false;
}
// ★ 第 127 轮：设置行已改为数据驱动，取值/开关逻辑见下方的 BuildSettingsRows/SettingsActivate。
// ==================== ★ 第 127 轮：设置行（数据驱动） ====================
//   行表是**唯一来源**：索引、名字、取值文本都在这里，shell.cpp 只负责画。
//   加一项设置 = 在这里加一个 enum + 一行填充 + SettingsActivate 里加一个 case，
//   不会出现"shell 画第 3 行、main 改第 4 项"的错位。
enum SetRow {
    SET_THEME = 0, SET_BAR, SET_HUD, SET_CHEATPAGE, SET_ANIM, SET_ELASTIC,
    SET_SCALE, SET_FILTER, SET_NDSHD, SET_SCANLINE, SET_SCANSTYLE, SET_BRIGHT, SET_CONTRAST, SET_SAT, SET_FPSLIMIT, SET_VSYNC, SET_MOUSETOUCH, SET_BURST, SET_AVOFFSET, SET_FRAMESTATS, SET_PRESET, SET_RESET, SET_LAYOUT, SET_FULLSCREEN, SET_BORDERLESS, SET_ROTATE, SET_MIRROR, SET_SLOT, SET_AUTOSAVE, SET_SAVE_DISP, SET_LOAD_DISP, SET_LANG, SET_MEM,
    SET_LOGLEVEL, SET_LOGFILTER, SET_LOGREDACT,   // ★ 第 282 轮：日志分级/模块过滤/脱敏
    SET_INPUTVIZ,                                  // ★ 第 290 轮：输入映射可视化
    SET_THEMEPRESET,                               // ★ 第 293 轮：主题预设（深色/浅色/高对比/护眼）
    SET_COUNT
};
static bool g_autoSaveOnExit = true;   // ★ 第 130 轮：退出自动存档（默认开，可在面板关）
static SettingsRow g_setRows[SET_COUNT];
static int         g_setRowCount = 0;
static void InvalidateSettingsRowsCache() { g_setRowCount = 0; }
static void CopyValue(char* dst, size_t n, const char* s)
{
    snprintf(dst, n, "%s", s ? s : "");
}
// 按当前 Theme / DisplayConfig 填充行表（每帧或改动后调用，幂等）
static int BuildSettingsRows()
{
    for (int i = 0; i < SET_COUNT; i++) {
        g_setRows[i].name = "";
        g_setRows[i].value[0] = 0;
        g_setRows[i].isSwitch = false;
        g_setRows[i].on = false;
        g_setRows[i].editable = true;
    }
    SettingsRow* r = g_setRows;
    r[SET_THEME].name = T(S_ROW_THEME);
    CopyValue(r[SET_THEME].value, sizeof(r[SET_THEME].value), T(S_OPEN_THEME));
    r[SET_BAR].name = T(S_ROW_BAR);
    r[SET_BAR].isSwitch = true; r[SET_BAR].on = g_theme.showBar;
    r[SET_HUD].name = T(S_ROW_HUD);
    r[SET_HUD].isSwitch = true; r[SET_HUD].on = g_theme.showFps;
    r[SET_CHEATPAGE].name = T(S_ROW_CHEATPAGE);
    r[SET_CHEATPAGE].isSwitch = true; r[SET_CHEATPAGE].on = g_theme.showCheatPage;
    r[SET_ANIM].name = T(S_ROW_ANIM);
    snprintf(r[SET_ANIM].value, sizeof(r[SET_ANIM].value), T(S_ANIM_FMT), g_theme.animMs);
    r[SET_ELASTIC].name = T(S_ROW_ELASTIC);
    r[SET_ELASTIC].isSwitch = true; r[SET_ELASTIC].on = (g_theme.easing == 2);
    r[SET_SCALE].name = T(S_ROW_SCALE);
    CopyValue(r[SET_SCALE].value, sizeof(r[SET_SCALE].value),
              g_disp.mode == 1 ? T(S_SCALE_INT)
            : (g_disp.mode == 2 ? T(S_SCALE_COVER) : T(S_SCALE_FIT)));
    r[SET_FILTER].name = T(S_ROW_FILTER);
    CopyValue(r[SET_FILTER].value, sizeof(r[SET_FILTER].value),
              g_disp.filter == 1 ? T(S_FILTER_LINEAR)
            : (g_disp.filter == 2 ? T(S_FILTER_SHARP) : T(S_FILTER_NEAR)));
    r[SET_NDSHD].name = T(S_ROW_NDSHD);
    if (g_disp.ndsHdScale > 3)
        snprintf(r[SET_NDSHD].value, sizeof(r[SET_NDSHD].value), "%d× (3D 3×)", g_disp.ndsHdScale);
    else if (g_disp.ndsHdScale > 1) snprintf(r[SET_NDSHD].value, sizeof(r[SET_NDSHD].value), "%d×", g_disp.ndsHdScale);
    else CopyValue(r[SET_NDSHD].value, sizeof(r[SET_NDSHD].value), T(S_OFF));
    r[SET_SCANLINE].name = T(S_ROW_SCANLINE);
    if (g_disp.scanline > 0) snprintf(r[SET_SCANLINE].value, sizeof(r[SET_SCANLINE].value), "%d%%", g_disp.scanline);
    else                     CopyValue(r[SET_SCANLINE].value, sizeof(r[SET_SCANLINE].value), T(S_SCANLINE_OFF));
    // ★ 第 250 轮：恢复默认显示设置（只重置显示相关，不动存档/金手指/窗口几何）
    r[SET_RESET].name = T(S_ROW_RESET);
    CopyValue(r[SET_RESET].value, sizeof(r[SET_RESET].value), T(S_RESET_HINT));
    // ★ 第 245 轮：显示预设（掌机/电视/像素风），一键改 mode/filter/scanline/色彩
    r[SET_PRESET].name = T(S_ROW_PRESET);
    CopyValue(r[SET_PRESET].value, sizeof(r[SET_PRESET].value), DisplayPresetName(g_preset));
    // ★ 第 244 轮：画面统计 HUD（默认关，调试/内测用）
    r[SET_FRAMESTATS].name = T(S_ROW_FRAMESTATS);
    r[SET_FRAMESTATS].isSwitch = true; r[SET_FRAMESTATS].on = (g_disp.frameStats != 0);
    // ★ 第 243 轮：音视频偏移（-200..200ms）
    r[SET_AVOFFSET].name = T(S_ROW_AVOFFSET);
    snprintf(r[SET_AVOFFSET].value, sizeof(r[SET_AVOFFSET].value), "%d ms", g_disp.avOffsetMs);
    // ★ 第 239 轮：连拍（每 N 帧存一张 PNG）
    r[SET_BURST].name = T(S_ROW_BURST);
    if (g_disp.burstEvery > 0) snprintf(r[SET_BURST].value, sizeof(r[SET_BURST].value), "%d", g_disp.burstEvery);
    else                       CopyValue(r[SET_BURST].value, sizeof(r[SET_BURST].value), T(S_BURST_OFF));
    // ★ 第 238b 轮：鼠标当触摸（默认开；触摸/鼠标党都能用）
    r[SET_MOUSETOUCH].name = T(S_ROW_MOUSETOUCH);
    r[SET_MOUSETOUCH].isSwitch = true; r[SET_MOUSETOUCH].on = (g_disp.mouseTouch != 0);
    // ★ 第 236 轮：帧率限制 / vsync
    r[SET_FPSLIMIT].name = T(S_ROW_FPSLIMIT);
    CopyValue(r[SET_FPSLIMIT].value, sizeof(r[SET_FPSLIMIT].value),
              g_disp.fpsLimit == 60 ? "60" : (g_disp.fpsLimit == 120 ? "120" : (g_disp.fpsLimit == 144 ? "144" : T(S_FPS_UNLIMITED))));
    r[SET_VSYNC].name = T(S_ROW_VSYNC);
    r[SET_VSYNC].isSwitch = true; r[SET_VSYNC].on = (g_disp.vsync != 0);
    // ★ 第 235 轮：色彩调整（-100..100，←→ 步进 10，全 0 = 关）
    r[SET_BRIGHT].name = T(S_ROW_BRIGHT);
    snprintf(r[SET_BRIGHT].value, sizeof(r[SET_BRIGHT].value), "%d", g_disp.brightness);
    r[SET_CONTRAST].name = T(S_ROW_CONTRAST);
    snprintf(r[SET_CONTRAST].value, sizeof(r[SET_CONTRAST].value), "%d", g_disp.contrast);
    r[SET_SAT].name = T(S_ROW_SAT);
    snprintf(r[SET_SAT].value, sizeof(r[SET_SAT].value), "%d", g_disp.saturation);
    // ★ 第 234 轮：扫描线样式（横线 / 栅格）
    r[SET_SCANSTYLE].name = T(S_ROW_SCANSTYLE);
    CopyValue(r[SET_SCANSTYLE].value, sizeof(r[SET_SCANSTYLE].value),
              g_disp.scanStyle == 1 ? T(S_SCAN_GRID) : T(S_SCAN_LINE));
    // ★ 第 227 轮：屏幕布局（双屏核）——只有 F3/←→ 能改，值随时与 display.json 同步
    r[SET_LAYOUT].name = T(S_ROW_LAYOUT);
    CopyValue(r[SET_LAYOUT].value, sizeof(r[SET_LAYOUT].value),
              g_disp.screenLayout == 1 ? T(S_LAYOUT_TOP)
            : (g_disp.screenLayout == 2 ? T(S_LAYOUT_BOTTOM) : T(S_LAYOUT_UP)));
    // ★ 第 231 轮：全屏 / 无边框（两个独立开关；快捷键 Ctrl+F11 / Alt+Enter）
    r[SET_FULLSCREEN].name = T(S_ROW_FULLSCREEN);
    r[SET_FULLSCREEN].isSwitch = true; r[SET_FULLSCREEN].on = g_fullscreen;
    r[SET_BORDERLESS].name = T(S_ROW_BORDERLESS);
    r[SET_BORDERLESS].isSwitch = true; r[SET_BORDERLESS].on = g_borderless;
    // ★ 第 232 轮：旋转 / 水平镜像
    r[SET_ROTATE].name = T(S_ROW_ROTATE);
    snprintf(r[SET_ROTATE].value, sizeof(r[SET_ROTATE].value), "%d°", (g_disp.rotate & 3) * 90);
    r[SET_MIRROR].name = T(S_ROW_MIRROR);
    r[SET_MIRROR].isSwitch = true; r[SET_MIRROR].on = (g_disp.mirror != 0);
    r[SET_SLOT].name = T(S_ROW_SLOT);
    snprintf(r[SET_SLOT].value, sizeof(r[SET_SLOT].value), T(S_SLOT_FMT), g_stateSlot, kStateSlots);
    r[SET_AUTOSAVE].name = T(S_ROW_AUTOSAVE);
    r[SET_AUTOSAVE].isSwitch = true;
    r[SET_AUTOSAVE].on = g_autoSaveOnExit;
    r[SET_SAVE_DISP].name = T(S_ROW_SAVE_DISP);
    r[SET_LANG].name = T(S_ROW_LANG);
    snprintf(r[SET_LANG].value, sizeof(r[SET_LANG].value), "%s", I18nName(I18nLang()));
    r[SET_MEM].name = "内存占用";
    r[SET_MEM].editable = false;
    {
        const MemProcessInfo pi = MemGetProcessInfo();
        if (pi.ok) snprintf(r[SET_MEM].value, sizeof(r[SET_MEM].value), "工作集 %s（--mem-report 看明细）", MemFormat(pi.workingSetBytes).c_str());
        else       snprintf(r[SET_MEM].value, sizeof(r[SET_MEM].value), "（系统未提供）");
    }
    CopyValue(r[SET_SAVE_DISP].value, sizeof(r[SET_SAVE_DISP].value), T(S_WRITE_DISP));
    r[SET_LOAD_DISP].name = T(S_ROW_LOAD_DISP);
    CopyValue(r[SET_LOAD_DISP].value, sizeof(r[SET_LOAD_DISP].value), T(S_READ_DISP));
    g_setRowCount = SET_COUNT;
    r[SET_LOGLEVEL].name = "日志级别";
    r[SET_LOGLEVEL].isSwitch = false;
    CopyValue(r[SET_LOGLEVEL].value, sizeof(r[SET_LOGLEVEL].value), LogLevelName(LogGetLevel()));
    r[SET_LOGFILTER].name = "日志模块";
    r[SET_LOGFILTER].isSwitch = false;
    CopyValue(r[SET_LOGFILTER].value, sizeof(r[SET_LOGFILTER].value),
              LogGetFilter()[0] ? LogGetFilter() : "全部");
    r[SET_THEMEPRESET].name = "主题预设";
    r[SET_THEMEPRESET].isSwitch = false;
    CopyValue(r[SET_THEMEPRESET].value, sizeof(r[SET_THEMEPRESET].value), ThemePresetName(g_themePreset));
    r[SET_INPUTVIZ].name = "输入可视化";
    r[SET_INPUTVIZ].isSwitch = true;
    r[SET_INPUTVIZ].on = g_inputViz;
    r[SET_LOGREDACT].name = "日志脱敏";
    r[SET_LOGREDACT].isSwitch = true;
    r[SET_LOGREDACT].on = LogGetRedact();
    return SET_COUNT;
}
// 设置行的取值/开关（与上面的行表一一对应，靠 enum 而不是魔数）
static void SettingsActivate(int row, int dir)
{
    auto saveDisp = [&](const char* what) {
        const bool ok = SaveDisplayPreferences();
        LOGI("显示: %s ⇒ %s（%s）", what, g_disp.Describe().c_str(), ok ? "已写入 display.json" : "写盘失败");
        BuildSettingsRows();
    };
    switch (row) {
    case SET_THEME:   if (dir == 0) {
        g_page = PAGE_THEME; g_themeSel = 0;
        g_themeHint = "←→ 转色相，Enter 提亮，Backspace 还原这一项";
        LOGI("主题: 进入可视化改色");
        break; }
    case SET_BAR:     if (dir == 0) g_theme.showBar = !g_theme.showBar; break;
    case SET_HUD:     if (dir == 0) g_theme.showFps = !g_theme.showFps; break;
    case SET_LOGLEVEL: {                                     // ★ 第 282 轮：日志级别循环
        static const LogLevel kLv[4] = { LogLevel::Debug, LogLevel::Info, LogLevel::Warn, LogLevel::Error };
        int cur = 0;
        for (int k = 0; k < 4; k++) if (kLv[k] == LogGetLevel()) cur = k;
        cur = (dir >= 0) ? (cur + 1) % 4 : (cur + 3) % 4;
        LogSetLevel(kLv[cur]);
        LOGI("外壳: 日志级别 ⇒ %s", LogLevelName(kLv[cur]));
        break;
    }
    case SET_LOGFILTER: {                                   // ★ 第 282 轮：模块过滤循环
        static const char* kFilters[] = { "", "显示", "音频", "金手指", "游戏库", "外壳" };
        const int n = (int)(sizeof(kFilters) / sizeof(kFilters[0]));
        int cur = 0;
        for (int k = 0; k < n; k++) if (std::string(LogGetFilter()) == kFilters[k]) cur = k;
        cur = (dir >= 0) ? (cur + 1) % n : (cur + n - 1) % n;
        LogSetFilter(kFilters[cur]);
        LOGI("外壳: 日志模块过滤 ⇒ %s", kFilters[cur][0] ? kFilters[cur] : "全部");
        break;
    }
    case SET_LOGREDACT: if (dir == 0) LogSetRedact(!LogGetRedact()); break;   // ★ 第 282 轮：脱敏开关
    case SET_THEMEPRESET: {                   // ★ 第 293 轮：主题预设循环（1..4，0 视为自定义）
        int cur = (g_themePreset <= 0) ? 1 : g_themePreset;
        cur = (dir >= 0) ? (cur % kThemePresetCount) + 1 : ((cur + kThemePresetCount - 2) % kThemePresetCount) + 1;
        g_themePreset = cur;
        ThemeApplyPreset(&g_theme, cur);
        ThemeSave(g_theme, ThemeDefaultPath());
        LOGI("外壳: 主题预设 ⇒ %s（正文对比度 %.1f:1）", ThemePresetName(cur),
             ThemeContrastRatio(g_theme.text, g_theme.bg));
        break;
    }
    case SET_INPUTVIZ:                        // ★ 第 290 轮：输入可视化开关
        if (dir == 0) {
            g_inputViz = !g_inputViz;
            LOGI("外壳: 输入可视化 ⇒ %s", g_inputViz ? "开（画面左下显示鼠标→画布→屏内坐标）" : "关");
        }
        break;
    case SET_CHEATPAGE: if (dir == 0) g_theme.showCheatPage = !g_theme.showCheatPage; break;
    case SET_ANIM: {
        int d = (dir < 0) ? -20 : (dir > 0 ? 20 : 0);
        if (d == 0) d = 20;                       // 空格也当"下一个档"（不至于按了没反应）
        g_theme.animMs += d;
        if (g_theme.animMs < 40) g_theme.animMs = 40;
        if (g_theme.animMs > 1200) g_theme.animMs = 1200;
        LOGI("外壳: 动画时长 ⇒ %d ms", g_theme.animMs);
        break; }
    case SET_ELASTIC: if (dir == 0) g_theme.easing = (g_theme.easing == 2) ? 3 : 2; break;
    case SET_SCALE:   g_disp.mode = DisplayNextMode(g_disp.mode); saveDisp("缩放模式"); break;
    case SET_FILTER:  g_disp.filter = DisplayNextFilter(g_disp.filter); saveDisp("画面滤波"); break;   // ★ 第 233 轮：三档
    case SET_NDSHD: {
        g_artRaisedScale = false;
        g_disp.ndsHdScale += dir < 0 ? -1 : 1;
        if (g_disp.ndsHdScale > kNdsMaxHdScale) g_disp.ndsHdScale = 1;
        if (g_disp.ndsHdScale < 1) g_disp.ndsHdScale = kNdsMaxHdScale;
        NdsSetHdScale(g_disp.ndsHdScale);
        saveDisp("NDS 高清渲染");
        break;
    }
    case SET_SCANLINE: {
        int d = (dir < 0) ? -10 : 10;             // 空格/右键 +10，左键 -10，循环 0..90
        g_disp.scanline += d;
        if (g_disp.scanline > 90) g_disp.scanline = 0;
        if (g_disp.scanline < 0)  g_disp.scanline = 90;
        saveDisp("扫描线");
        break; }
    case SET_RESET: {
        if (dir == 0) {
            const int keepMouse = g_disp.mouseTouch;
            g_disp = DisplayConfig();
            g_disp.mouseTouch = keepMouse;      // 鼠标当触摸是操作习惯，不重置
            NdsSetHdScale(g_disp.ndsHdScale);
            g_preset = 0;
            saveDisp("恢复默认");
        }
        break; }
    case SET_PRESET: {
        g_preset = DisplayNextPreset(g_preset);
        DisplayApplyPreset(&g_disp, g_preset);
        saveDisp("显示预设");
        // ★ 第 423 轮：日志带上"这套预设会动什么"，尤其 7/8 会复位旋转/镜像/色彩
        LOGI("显示: 预设 ⇒ %s · %s（%s）", DisplayPresetName(g_preset),
             DisplayPresetHint(g_preset), g_disp.Describe().c_str());
        break; }
    case SET_FRAMESTATS: { g_disp.frameStats = g_disp.frameStats ? 0 : 1; saveDisp("画面统计"); break; }
    case SET_AVOFFSET: { g_disp.avOffsetMs = DisplayNextAvOffset(g_disp.avOffsetMs, dir); saveDisp("音视频偏移"); break; }
    case SET_BURST:    { g_disp.burstEvery = DisplayNextBurst(g_disp.burstEvery); saveDisp("连拍"); break; }
    case SET_MOUSETOUCH: { g_disp.mouseTouch = g_disp.mouseTouch ? 0 : 1; saveDisp("鼠标当触摸"); break; }
    case SET_FPSLIMIT: { g_disp.fpsLimit = DisplayNextFpsLimit(g_disp.fpsLimit); saveDisp("帧率限制"); break; }
    case SET_VSYNC:    { g_disp.vsync = g_disp.vsync ? 0 : 1; saveDisp("垂直同步"); break; }
    case SET_BRIGHT:   { g_disp.brightness = DisplayNextColorStep(g_disp.brightness, dir); saveDisp("亮度"); break; }
    case SET_CONTRAST: { g_disp.contrast   = DisplayNextColorStep(g_disp.contrast, dir);   saveDisp("对比度"); break; }
    case SET_SAT:      { g_disp.saturation = DisplayNextColorStep(g_disp.saturation, dir); saveDisp("饱和度"); break; }
    case SET_SCANSTYLE: {
        g_disp.scanStyle = DisplayNextScanStyle(g_disp.scanStyle);
        saveDisp("扫描线样式");
        break; }
    case SET_LAYOUT: {
        // ★ 第 227 轮：与 F3 完全同一条路径（设置面板与快捷键不会各改一套）
        g_disp.screenLayout = DisplayNextLayout(g_disp.screenLayout);
        saveDisp("屏幕布局");
        break; }
    case SET_FULLSCREEN: {
        // ★ 第 231 轮：与 Ctrl+F11 / Alt+Enter 同一条路径
        if (dir == 0) ToggleFullscreen();
        g_setRowCount = 0;
        break; }
    case SET_BORDERLESS: {
        if (dir == 0) SetBorderless(!g_borderless);
        g_setRowCount = 0;
        break; }
    case SET_ROTATE: {
        // ★ 第 232 轮：0° → 90° → 180° → 270° → 0°
        g_disp.rotate = DisplayNextRotate(g_disp.rotate);
        saveDisp("旋转");
        break; }
    case SET_MIRROR: {
        g_disp.mirror = g_disp.mirror ? 0 : 1;
        saveDisp("水平镜像");
        break; }
    case SET_SLOT: {
        if (dir > 0)      g_stateSlot = (g_stateSlot >= kStateSlots) ? 1 : (g_stateSlot + 1);
        else if (dir < 0) g_stateSlot = (g_stateSlot <= 1) ? kStateSlots : (g_stateSlot - 1);
        else              g_stateSlot = (g_stateSlot >= kStateSlots) ? 1 : (g_stateSlot + 1);
        BuildSettingsRows();
        LOGI("外壳: 即时存档槽 ⇒ %d/%d（%s）", g_stateSlot, kStateSlots, StatePathDefault().c_str());
        break; }
    case SET_AUTOSAVE: if (dir == 0) {
        g_autoSaveOnExit = !g_autoSaveOnExit;
        BuildSettingsRows();
        LOGI("外壳: 退出自动存档 ⇒ %s", g_autoSaveOnExit ? "开" : "关");
        break; }
    case SET_LANG: {
        I18nSetLang((I18nLang() == LANG_ZH) ? LANG_EN : LANG_ZH);
        I18nSave(I18nDefaultPath());
        BuildSettingsRows();
        LOGI("界面语言 ⇒ %s（已写入 i18n.json）", I18nName(I18nLang()));
        break; }
    case SET_SAVE_DISP: if (dir == 0) { saveDisp("手动保存"); } break;
    case SET_LOAD_DISP: if (dir == 0) {
        const bool ok = g_disp.Load(DisplayConfig::DefaultPath());
        if (ok) NdsSetHdScale(g_disp.ndsHdScale);
        LOGI("显示: 重载 %s ⇒ %s", ok ? "成功" : "失败（文件不存在，保留当前设置）", g_disp.Describe().c_str());
        BuildSettingsRows();
        break; }
    default: break;
    }
}
// ★ 第 135 轮：把 F6/F7 的存读档逻辑抽成函数 —— 覆盖层与快捷键必须走**同一份**实现，
//   否则"F6 能存、菜单存不了"这种不一致迟早出现。
static bool DoSaveStateToSlot()
{
    const std::string sp = StatePathDefault();
    std::vector<u8> st;
    if (!g_core || !g_core->SaveState(st) || st.empty()) { LOGW("存档: 该核不支持或序列化出错"); return false; }
    const bool ok = yandroid::AtomicWriteFile(sp, st.data(), st.size());
    if (!ok) { LOGW("存档: 写盘失败（%s）", sp.c_str()); return false; }
    std::string tp = sp.substr(0, sp.size() - 6) + ".bmp";
    const bool thumb = SaveStateThumb(tp);
    LOGI("存档: 即时存档 → %s（槽 %d，%zu 字节，缩略图%s）", sp.c_str(), g_stateSlot, st.size(), thumb ? "已生成" : "未生成");
    return true;
}
static bool DoLoadStateFromSlot()
{
    const std::string sp = StatePathDefault();
    FILE* f = FileOpenUTF8(sp.c_str(), "rb");
    if (!f) { LOGW("存档: 读档失败（槽 %d 还没有存档：%s）", g_stateSlot, sp.c_str()); return false; }
    std::vector<u8> st;
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) st.insert(st.end(), buf, buf + n);
    fclose(f);
    if (!g_core || !g_core->LoadState(st)) {
        ReportError("读档被拒绝", "存档与当前核/ROM 不匹配，或文件被截断",
                    "先用 hmds.exe <rom> --state-check <存档> 验证兼容性", false);
        return false;
    }
    g_rewind.Clear();
    LOGI("存档: 即时读档 ← %s（槽 %d，%zu 字节）", sp.c_str(), g_stateSlot, st.size());
    return true;
}
// ★ 第 127 轮：掉帧数 = "这次等了 dtMs，本该每 interval 一帧，于是丢了几帧"。
//   做成纯函数是为了能考卷断言：dtMs 恰好等于 interval 不算掉帧，
//   dtMs=32/interval=16 只丢 1 帧（不是 2）—— 这种 off-by-one 在统计里最容易写错。
static int FramesDropped(int dtMs, int interval)
{
    if (interval <= 0 || dtMs <= interval) return 0;
    return dtMs / interval - 1;
}
// 帧间隔 → 游戏帧率（与窗口主循环同一口径：1000/dt × 速度倍率）
static float FpsFromMs(double dtMs, float speed)
{
    if (dtMs <= 0.0) return 0.f;
    return (float)(1000.0 / dtMs) * (speed > 0.f ? speed : 1.f);
}
// 前向声明（UiUpdate 早于定义处使用）
extern HWAVEOUT g_hwo;                                               // 定义：音频段（带初始化）
// ★ 第 129 轮：即时存档缩略图（128×96，最近邻取自核画面；存档槽列表/读档预览用）
static bool SaveStateThumb(const std::string& path)
{
    if (!g_core) return false;
    const int W = g_core->ScreenWidth(), H = g_core->ScreenHeight();
    const u16* src = g_core->GetScreen(0);
    if (!src || W <= 0 || H <= 0) return false;
    const int TW = 128, TH = 96;
    static std::vector<u8> buf;
    buf.resize((size_t)TW * TH * 4);
    for (int y = 0; y < TH; y++) {
        for (int x = 0; x < TW; x++) {
            u16 c = src[(size_t)(y * H / TH) * W + (x * W / TW)];
            u32 r = (u32)((c >> 11) & 31), g6 = (u32)((c >> 5) & 63), b = (u32)(c & 31);
            u8* p = &buf[((size_t)y * TW + x) * 4];
            p[0] = (u8)(b * 255 / 31);
            p[1] = (u8)(g6 * 255 / 63);
            p[2] = (u8)(r * 255 / 31);
            p[3] = 255;
        }
    }
    return SaveBmp32(path.c_str(), buf.data(), TW, TH, true);
}
// ============================================================================
// ★ 第 323 轮：把"一个屏摆进画布"抽成独立函数
//   目的有两个：① RenderBackBuffer 与 --perf-bench 用**同一份实现**（否则基准测的是旧代码）；
//   ② 列索引查表、整数倍行复制这些优化只写一处。
// ============================================================================
void PlaceScreenRegion(u32* dst, int dstStride, const int rect[4],
                              const u16* src, int sw, int sh)
{
    if (!dst || !src || sw <= 0 || sh <= 0 || !rect || rect[2] <= 0 || rect[3] <= 0) return;
    int dstRect[4] = { 0, 0, 0, 0 };
    int k = 0;
    DisplayPlaceScreen(sw, sh, rect, dstRect, &k);
    if (dstRect[2] <= 0 || dstRect[3] <= 0) return;
    // ★ 第 359 轮：整数倍与非整数倍合并成一条路径。
    //   原先整数倍分支每次 memcpy 一行都要重算一次转换（k 倍浪费），
    //   非整数倍分支每行要做一次乘除。现在：列/行索引各查一次表，
    //   同一源行只转换一次（k>0 时连续 k 行同源；非整数倍上行缩放时也会重行）。
    static std::vector<int> colIdx, rowSrc;
    if ((int)colIdx.size() < dstRect[2]) colIdx.resize((size_t)dstRect[2]);
    if ((int)rowSrc.size() < dstRect[3]) rowSrc.resize((size_t)dstRect[3]);
    for (int x = 0; x < dstRect[2]; x++)
        colIdx[(size_t)x] = (k > 0) ? (x / k) : (int)((long long)x * sw / dstRect[2]);
    for (int y = 0; y < dstRect[3]; y++)
        rowSrc[(size_t)y] = (k > 0) ? (y / k) : (int)((long long)y * sh / dstRect[3]);
    static std::vector<u32> rowBuf;
    if ((int)rowBuf.size() < dstRect[2]) rowBuf.resize((size_t)dstRect[2]);
    const uint32_t* lut = g_lut565_32.v;
    int lastSy = -1;
    for (int y = 0; y < dstRect[3]; y++) {
        const int sy = rowSrc[(size_t)y];
        if (sy >= sh) break;
        if (sy != lastSy) {
            lastSy = sy;
            const u16* srow = src + (size_t)sy * sw;
            for (int x = 0; x < dstRect[2]; x++)
                rowBuf[(size_t)x] = lut[srow[colIdx[(size_t)x]]];
            g_placeRowsConv++;
            g_placePixels += dstRect[2];
        }
        g_placeRowsCopy++;
        memcpy(dst + (size_t)(dstRect[1] + y) * dstStride + dstRect[0],
               rowBuf.data(), (size_t)dstRect[2] * sizeof(u32));
    }
}
// 画布由当前 DIB 持有，仅在下一次渲染前有效。窗口显示、截图和连拍共享同一帧及尺寸。
struct CanvasFrame {
    const u32* pixels;
    int width, height;
    bool hd;
    bool SavePng(const char* path) const {
        return SavePng32(path, (const u8*)pixels, width, height, true);
    }
};
static CanvasFrame RenderCanvasFrame();
static void ToggleRecording();                                       // ★ 第 240 轮：定义在窗口段（Ctrl+F9）
// The home dialog is a view of the very same rows as the in-game settings sheet.
// Use existing effects and persistence; no new emulator or display settings.
static int LibrarySetting(int row)
{
    static const SetRow table[3][HomeLayout::settingRows] = {
        {SET_NDSHD,SET_LAYOUT,SET_SCALE,SET_FILTER,SET_SCANLINE,SET_SCANSTYLE,SET_BRIGHT,SET_CONTRAST,SET_SAT},
        {SET_FULLSCREEN,SET_BORDERLESS,SET_ROTATE,SET_MIRROR,SET_FPSLIMIT,SET_VSYNC,SET_MOUSETOUCH,SET_BAR,SET_HUD},
        {SET_LANG,SET_SLOT,SET_AUTOSAVE,SET_AVOFFSET,SET_ANIM,SET_ELASTIC,SET_CHEATPAGE,SET_FRAMESTATS,SET_INPUTVIZ}
    };
    return table[g_quickGroup][row];
}
static void LibrarySettingAction(int id, int dir)
{
    g_homeDirty = true;
    if (id == HomeClose || id == HomeMore) {
        g_quickOpen = false;
        g_homeHover = HomeNone;
        if (id == HomeMore) {
            g_page = PAGE_SETTINGS;
            g_sel = g_setTop = 0;
            g_setSearch = false;
            g_setQuery.clear();
        }
    } else if (id >= HomeGroup && id < HomeGroup+3) {
        g_quickGroup = id-HomeGroup;
        g_quickSel = 0;
    } else if (id >= HomeOption && id < HomeOption+HomeLayout::settingRows) {
        g_quickSel = id-HomeOption;
        const int row = LibrarySetting(g_quickSel);
        BuildSettingsRows();
        if (g_setRows[row].isSwitch) dir = 0;
        SettingsActivate(row,dir);
        BuildSettingsRows();
    }
}

static void PlayLibrarySelection()
{
    if (g_homeSel < 0 || g_homeSel >= (int)g_homeView.size()) return;
    const std::string p = g_lib.Entries()[g_homeView[g_homeSel]].path;
    g_homeDirty = true;
    if (g_core && g_curRomPath == p) {
        // A paused session is already live. Never reset it just to leave the library.
        g_page = PAGE_NONE;
        g_homeStatus.clear();
    } else if (!FileExistsUTF8(p)) {
        g_homeStatus = LibraryText("找不到游戏文件，请检查路径","Game file missing. Check its path");
        LOGW("主界面: %s 不存在", p.c_str());
    } else if (StartGame(p)) {
        g_lib.Save(GameLibrary::DefaultPath());
        g_page = PAGE_NONE;
        g_homeStatus.clear();
    } else {
        g_homeStatus = LibraryText("启动失败，请查看日志","Launch failed. Check the log");
    }
}

static void LibraryKeys()
{
    const int n = (int)g_homeView.size();
    if (KeyEdge(VK_UP) && n) SelectLibraryItem((g_homeSel+n-1)%n);
    if (KeyEdge(VK_DOWN) && n) SelectLibraryItem((g_homeSel+1)%n);
    if (KeyEdge(VK_HOME)) SelectLibraryItem(0);
    if (KeyEdge(VK_END) && n) SelectLibraryItem(n-1);
    if (KeyEdge(VK_PRIOR)) LibraryAction(HomePrev);
    if (KeyEdge(VK_NEXT)) LibraryAction(HomeNext);
    if (KeyEdge(VK_LEFT) || KeyEdge(VK_RIGHT) || KeyEdge(VK_SPACE)) {
        LibraryAction(HomeRecent+(g_homeTab+(KeyEdge(VK_LEFT)?2:1))%3);
        LOGI("主界面: 页签 ⇒ %d（%d 条）", g_homeTab, (int)g_homeView.size());
    }
    if (KeyEdge(VK_OEM_2) || (KeyEdge('F') && g_keyNow[VK_CONTROL])) {
        LibraryAction(HomeSearch);
        return;
    }
    if (KeyEdge('O') && g_keyNow[VK_CONTROL]) { LibraryAction(HomeAdd); return; }
    if (!g_keyNow[VK_CONTROL]) {
        const int commands[][2] = {{'H',HomeArt},{'O',HomeSecond},{'F',HomeStar},{'S',HomeSort},
                                   {'K',HomeCore},{'R',HomeScan},{'G',HomeTags}};
        for (const auto& cmd : commands) {
            if (KeyEdge(cmd[0])) { LibraryAction(cmd[1]); return; }
        }
    }
    if (KeyEdge(VK_RETURN) && !g_keyNow[VK_MENU]) PlayLibrarySelection();
}
static void UiUpdate(float dtMs)
{
    KeySample();
    const bool clicked = g_homeActivate, skip = g_homeSkipKeys;
    g_homeActivate = g_homeSkipKeys = false;
    if (clicked && g_page == PAGE_HOME && !g_quickOpen && !g_tagOpen && !g_homeSearchMode) {
        PlayLibrarySelection();
        return;
    }
    // Neither typing into the native edit nor pressing Enter in another window is a game shortcut.
    if (skip || g_homeSearchMode || (g_hwnd && GetForegroundWindow()!=g_hwnd && !g_simKey)) return;
    if (g_page == PAGE_HOME && g_quickOpen) {
        if (KeyEdge(VK_ESCAPE) || KeyAct(KA_SETTINGS)) LibrarySettingAction(HomeClose);
        else if (KeyEdge(VK_TAB)) LibrarySettingAction(HomeGroup+(g_quickGroup+(g_keyNow[VK_SHIFT]?2:1))%3);
        else if (KeyEdge(VK_UP) || KeyEdge(VK_DOWN)) {
            g_quickSel=(g_quickSel+(KeyEdge(VK_UP)?-1:1)+HomeLayout::settingRows)%HomeLayout::settingRows;
            g_homeDirty=true;
        } else if (KeyEdge(VK_LEFT) || KeyEdge(VK_RIGHT) || KeyEdge(VK_RETURN) || KeyEdge(VK_SPACE)) {
            LibrarySettingAction(HomeOption+g_quickSel, KeyEdge(VK_LEFT)?-1:KeyEdge(VK_RIGHT)?1:0);
        }
        return;
    }
    if (g_page == PAGE_HOME && g_tagOpen) {
        if (KeyEdge(VK_ESCAPE) || KeyEdge('G')) LibraryAction(HomeClose);
        else if (KeyEdge(VK_UP) && g_tagSel>0) { --g_tagSel; g_homeDirty=true; }
        else if (KeyEdge(VK_DOWN) && g_tagSel+1<(int)GameLibrary::PresetTags().size()) { ++g_tagSel; g_homeDirty=true; }
        else if (KeyEdge(VK_RETURN)) LibraryAction(HomeTag+g_tagSel);
        return;
    }
    if (g_page == PAGE_HOME && KeyAct(KA_SETTINGS)) {
        LibraryAction(HomeSettings);
        return;
    }
    // ★ 第 134 轮：Tab = 「主界面（游戏库）」总开关（F1 仍是设置面板）
    if (KeyAct(KA_HOME)) {
        g_page = (g_page == PAGE_HOME && g_core) ? PAGE_NONE : PAGE_HOME;
        g_sel = 0;
        if (g_page == PAGE_HOME) { RebuildHomeView(); g_homeStatus.clear(); }
    }
    if (KeyAct(KA_SETTINGS))   { g_page = (g_page == PAGE_SETTINGS) ? PAGE_NONE : PAGE_SETTINGS; g_sel = 0; g_setTop = 0; }   // ★ 第 241 轮
    if (KeyAct(KA_CHEATS) && g_theme.showCheatPage) { g_page = (g_page == PAGE_CHEATS) ? PAGE_NONE : PAGE_CHEATS; g_sel = 0; }
    // ★ 第 227 轮：F3 循环屏幕布局（只对双屏核生效）；改动立即落盘，重启仍是这个布局。
    //   为什么不做成 KeyMap 动作：F3 在快捷键考卷里是"空闲键"的样本（K20/K25b），改表会连带改考卷口径。
    if (KeyEdge(VK_F3) && g_page == PAGE_NONE && g_core && g_core->ScreenCount() == 2) {
        g_disp.screenLayout = DisplayNextLayout(g_disp.screenLayout);
        const bool okSave = SaveDisplayPreferences();
        g_setRowCount = 0;                                   // 设置面板的「屏幕布局」行立即刷新
        LOGI("显示: 屏幕布局 ⇒ %s（%s）", DisplayLayoutName(g_disp.screenLayout),
             okSave ? "已写入 display.json" : "写盘失败");
    }
    // NDS 硬件外设热键（不改动 KeyMap 枚举与 SET_COUNT）：Ctrl+M 按住吹麦（风车等）、Ctrl+L 合盖、Ctrl+T 切换真实 RTC
    {
        const bool ndsActive = (g_page == PAGE_NONE && g_core == CoreById("nds") && !g_cheatSearchMode);
        const bool ctrlHeld  = ((GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0);
        const bool micNow = ndsActive && ctrlHeld && ((GetAsyncKeyState('M') & 0x8000) != 0);
        if (micNow != NdsGetMicBlow()) {
            NdsSetMicBlow(micNow);
            if (micNow) LOGI("NDS 外设: 吹麦触发 (Ctrl+M)");
        }
        if (ndsActive && ctrlHeld) {
            if (KeyEdge('L')) {
                const bool closed = !NdsGetLidClosed();
                NdsSetLidClosed(closed);
                LOGI("NDS 外设: 合盖状态 ⇒ %s (Ctrl+L)", closed ? "合盖" : "开盖");
            }
            if (KeyEdge('T')) {
                const bool realRtc = !NdsGetRtcUseReal();
                NdsSetRtcConfig(realRtc, NdsGetRtcOffsetSec());
                LOGI("NDS 外设: RTC 实时时钟 ⇒ %s (Ctrl+T)", realRtc ? "系统时间" : "固定基准");
            }
        }
    }
    if (KeyAct(KA_OVERLAY)) {
        // ★ 第 131 轮：检索模式下 Esc 只退出检索，不关面板（免得一次误触把面板也关了）
        if (g_page == PAGE_HOME && !g_homeQuery.empty()) {
            EndLibrarySearch(true);
            LOGI("主界面: 检索已清空");
        } else if (g_cheatSearchMode) {
            g_cheatSearchMode = false;
            g_cheatQuery.clear();
            RebuildCheatView(); g_sel = 0; g_cheatTop = 0;
            LOGI("金手指: 检索已清空");
        } else if (g_page == PAGE_HOME && !g_core && !g_tagOpen) {
            PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
            return;
        } else if (g_page == PAGE_OVERLAY) {
            g_page = PAGE_NONE;
            LOGI("覆盖层: 继续游戏");
        } else if (g_page != PAGE_NONE) {
            g_page = PAGE_NONE;
        } else if (g_core) {
            // ★ 第 135 轮：游戏里按 Esc 不再直接退出程序，而是弹出暂停菜单
            g_overlaySel = 0;
            g_page = PAGE_OVERLAY;
            LOGI("覆盖层: 已暂停");
        } else {
            PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
        }
    }
    // ★ 第 131 轮：'/' 进入/退出检索模式；检索模式下字母数字进查询串、退格删除
    if (KeyEdge(VK_OEM_2) && (g_page == PAGE_CHEATS || g_page == PAGE_NONE)) {   // '/'（★ 第 251 轮：设置页的 '/' 归设置检索）
        g_cheatSearchMode = !g_cheatSearchMode;
        if (!g_cheatSearchMode) { g_cheatQuery.clear(); RebuildCheatView(); g_sel = 0; g_cheatTop = 0; }
        LOGI("金手指: 检索模式 ⇒ %s（当前关键词「%s」）", g_cheatSearchMode ? "开" : "关", g_cheatQuery.c_str());
    }
    if (g_cheatSearchMode && g_page == PAGE_CHEATS) {
        bool changed = false;
        if (KeyEdge(VK_BACK) && !g_cheatQuery.empty()) { g_cheatQuery.pop_back(); changed = true; }
        for (int k = 'A'; k <= 'Z'; k++) if (KeyEdge(k) && g_cheatQuery.size() < 24) { g_cheatQuery.push_back((char)k); changed = true; }
        for (int k = '0'; k <= '9'; k++) if (KeyEdge(k) && g_cheatQuery.size() < 24) { g_cheatQuery.push_back((char)k); changed = true; }
        if (KeyEdge(VK_SPACE) && g_cheatQuery.size() < 24) { g_cheatQuery.push_back(' '); changed = true; }
        if (changed) {
            RebuildCheatView(); g_sel = 0; g_cheatTop = 0;
            LOGI("金手指: 检索「%s」⇒ %d 条匹配", g_cheatQuery.c_str(), (int)g_cheatView.size());
        }
    }
    if (KeyEdge('T')) { if (LoadThemeSmart(nullptr)) LOGI("外壳: 主题已重载"); }
    // ★ 第 291 轮：即时存档槽位面板（F8）
    if (KeyEdge(VK_F8)) {
        g_page = (g_page == PAGE_SLOTS) ? PAGE_NONE : PAGE_SLOTS;
        g_slotPanelSel = g_stateSlot;
        LOGI("外壳: 槽位面板 ⇒ %s（当前槽 %d/%d）", g_page == PAGE_SLOTS ? "开" : "关", g_stateSlot, kStateSlots);
    }
    if (g_page == PAGE_SLOTS) {
        if (KeyEdge(VK_ESCAPE)) g_page = PAGE_NONE;
        else if (KeyEdge(VK_UP))   g_slotPanelSel = (g_slotPanelSel <= 1) ? kStateSlots : g_slotPanelSel - 1;
        else if (KeyEdge(VK_DOWN)) g_slotPanelSel = (g_slotPanelSel >= kStateSlots) ? 1 : g_slotPanelSel + 1;
        else if (KeyEdge(VK_RETURN)) {
            g_stateSlot = g_slotPanelSel;
            DoLoadStateFromSlot();
            LOGI("外壳: 从槽 %d 载入", g_stateSlot);
        } else if (KeyEdge('S')) {
            g_stateSlot = g_slotPanelSel;
            DoSaveStateToSlot();
            LOGI("外壳: 存到槽 %d", g_stateSlot);
        }
    }
    // ★ 第 283 轮：日志查看器（L 键；任何页面都能开，Esc 关）
    if (g_page != PAGE_SETTINGS) {
        if (KeyEdge('L') && !g_cheatSearchMode && !g_tagOpen) {
            g_page = (g_page == PAGE_LOGVIEW) ? PAGE_NONE : PAGE_LOGVIEW;
            g_logViewSel = 0;
            LOGI("外壳: 日志查看器 ⇒ %s（缓冲 %d 行）", g_page == PAGE_LOGVIEW ? "开" : "关", LogRingSize());
        }
        if (g_page == PAGE_LOGVIEW) {
            const int n = LogRingSize();
            if (KeyEdge(VK_UP) && g_logViewSel + 1 < n) g_logViewSel++;
            else if (KeyEdge(VK_DOWN) && g_logViewSel > 0) g_logViewSel--;
            else if (KeyEdge('C')) {
                const int idx = n - 1 - g_logViewSel;
                if (idx >= 0 && idx < n) {
                    CopyTextToClipboard(LogRingLine(idx));
                    LOGI("外壳: 已复制日志行 #%d", idx);
                }
            } else if (KeyEdge(VK_DELETE)) {
                LogRingClear(); g_logViewSel = 0;
                LOGI("外壳: 日志缓冲已清空");
            } else if (KeyEdge(VK_ESCAPE)) {
                g_page = PAGE_NONE;
            }
        }
    }
    // ★ 第 280 轮：主界面 S 键切换排序（0 标题 → 1 自然序 → 2 最近 → 3 次数）
    if (g_page == PAGE_NONE && KeyEdge('S') && !g_cheatSearchMode) {
        g_lib.SetSortMode((g_lib.SortMode() + 1) % 4);
        g_lib.Save(GameLibrary::DefaultPath());
        RebuildHomeView();
        LOGI("外壳: 游戏库排序 ⇒ %s（已存 library.json）", GameLibrary::SortModeName(g_lib.SortMode()));
    }
    if (KeyAct(KA_SAVE_STATE)) {   // ★ 第 129 轮：存到当前槽（逻辑已抽到 DoSaveStateToSlot，覆盖层也用同一份）
        DoSaveStateToSlot();
    }
    if (KeyAct(KA_LOAD_STATE)) {   // ★ 第 129 轮：从当前槽读（逻辑已抽到 DoLoadStateFromSlot）
        DoLoadStateFromSlot();
    }
    if (KeyAct(KA_SLOT_PREV) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {   // 槽位 -（Ctrl+F9 留给录屏）
        g_stateSlot = (g_stateSlot <= 1) ? kStateSlots : (g_stateSlot - 1);
        g_setRowCount = 0;                       // 让设置面板的"存档槽"行立即刷新
        LOGI("外壳: 即时存档槽 ⇒ %d/%d（%s）", g_stateSlot, kStateSlots, StatePathDefault().c_str());
    }
    if (KeyAct(KA_SLOT_NEXT)) {  // 槽位 +
        g_stateSlot = (g_stateSlot >= kStateSlots) ? 1 : (g_stateSlot + 1);
        g_setRowCount = 0;
        LOGI("外壳: 即时存档槽 ⇒ %d/%d（%s）", g_stateSlot, kStateSlots, StatePathDefault().c_str());
    }
    // ★ 第 71 轮：`-`/`=` 调速（0.25→0.5→1→2→4 循环）；`[`/`]` 音量
    if (KeyAct(KA_SPEED_DOWN)) {
        g_speed = (g_speed <= 0.25f) ? 4.f : (g_speed <= 0.5f ? 0.25f : (g_speed <= 1.f ? 0.5f : (g_speed <= 2.f ? 1.f : 2.f)));
        LOGI("外壳: 速度 ⇒ %.2fx", g_speed);
    }
    if (KeyAct(KA_SPEED_UP)) {
        g_speed = (g_speed >= 4.f) ? 0.25f : (g_speed >= 2.f ? 4.f : (g_speed >= 1.f ? 2.f : (g_speed >= 0.5f ? 1.f : 0.5f)));
        LOGI("外壳: 速度 ⇒ %.2fx", g_speed);
    }
    if (KeyAct(KA_VOL_DOWN)) {   // '['
        g_volume -= 10; if (g_volume < 0) g_volume = 0;
        if (g_hwo) waveOutSetVolume(g_hwo, ((DWORD)g_volume * 0xFFFF / 100) * 0x10001);
        LOGI("外壳: 音量 ⇒ %d%%", g_volume);
    }
        if (KeyAct(KA_TURBO) && !(GetAsyncKeyState(VK_CONTROL) & 0x8000)) {   // ★ 第 231 轮：Ctrl+F11 留给全屏
        g_turbo = !g_turbo;
        LOGI("外壳: 快进 ⇒ %s", g_turbo ? "开（不限速）" : "关");
    }
    if (KeyAct(KA_REWIND)) {                      // ★ 第 137 轮：倒带（回退一个快照间隔）
        if (!g_rewind.Enabled()) {
            LOGW("倒带: 未启用（默认关闭；需在启动时打开，见 --rewind）");
        } else if (!g_core) {
            LOGW("倒带: 还没有活动核");
        } else if (const std::vector<u8>* snap = g_rewind.Pop()) {
            if (g_core->LoadState(*snap)) {
                if (!ShouldPauseGame(g_page)) g_page = PAGE_OVERLAY;   // 倒带后停住，方便看清
                LOGI("倒带: 已回退一个间隔（环内还剩 %d 份 / %.1f MB）",
                     g_rewind.Count(), g_rewind.Bytes() / 1024.0 / 1024.0);
            } else LOGW("倒带: 读档被拒绝（与本核/本 ROM 不匹配）");
        } else LOGW("倒带: 环里还没有快照（打开后要先跑一会儿）");
    }
    if (KeyAct(KA_STEP)) {                        // ★ 第 136 轮：逐帧步进（自动先暂停）
        if (!ShouldPauseGame(g_page)) { g_page = PAGE_OVERLAY; LOGI("外壳: 已暂停（准备逐帧步进）"); }
        g_stepReq++;
    }    if (KeyAct(KA_VOL_UP)) {   // ']'
        g_volume += 10; if (g_volume > 100) g_volume = 100;
        if (g_hwo) waveOutSetVolume(g_hwo, ((DWORD)g_volume * 0xFFFF / 100) * 0x10001);
        LOGI("外壳: 音量 ⇒ %d%%", g_volume);
    }
    if (KeyAct(KA_SCREENSHOT)) {   // ★ 第 238 轮：截图 → PNG（screenshots/<游戏名>_f<帧号>_<序号>.png）
        CreateDirectoryA("screenshots", nullptr);
        int shotN = 1;
        {   // 找当前最大编号 +1（避免 static 计数器在仿真/多路径下的不确定性）
            WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA("screenshots/*.png", &fd);
            if (h != INVALID_HANDLE_VALUE) { do { shotN++; } while (FindNextFileA(h, &fd)); FindClose(h); }
        }
        char game[96] = "game";
        if (!g_curRomPath.empty()) {
            const size_t s = g_curRomPath.find_last_of("\\/");
            std::string base = (s == std::string::npos) ? g_curRomPath : g_curRomPath.substr(s + 1);
            const size_t dot = base.find_last_of('.');
            if (dot != std::string::npos) base = base.substr(0, dot);
            snprintf(game, sizeof(game), "%s", base.c_str());
            for (char* q = game; *q; q++)
                if (*q == '\\' || *q == '/' || *q == ':' || *q == '*' || *q == '?' ||
                    *q == '"' || *q == '<' || *q == '>' || *q == '|') *q = '_';
        }
        char sp2[700];
        SYSTEMTIME stShot; GetLocalTime(&stShot);
        snprintf(sp2, sizeof(sp2), "%s",
                 MakeShotFileName(g_core ? g_core->CoreName() : "", game, (long long)g_framesDrawn, shotN,
                                  stShot.wYear, stShot.wMonth, stShot.wDay,
                                  stShot.wHour, stShot.wMinute, stShot.wSecond).c_str());
        const bool ok8 = RenderCanvasFrame().SavePng(sp2);
        if (ok8) LOGI("外壳: F8 截图 ⇒ %s（OK）", sp2);
        else ReportError("截图保存失败", sp2, "确认 screenshots/ 目录可写（便携模式下在 exe 旁边）", false);
    }
    {   // ★ 第 231 轮：全屏切换（Alt+Enter 保留；Ctrl+F11 新增，避免和快进 F11 抢键）
        const bool alt = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        if (KeyEdge(VK_RETURN) && alt) ToggleFullscreen();
        if (KeyEdge(VK_F11) && ctrl)   ToggleFullscreen();
        if (KeyEdge(VK_F9) && ctrl)    ToggleRecording();      // ★ 第 240 轮：Ctrl+F9 录屏开关
    }
    if (KeyEdge(VK_F5)) {
        FlushDesktopBattery(g_core, g_curRomPath, true);
        CheatGame* cg = CurCheatGame();
        if (cg && !g_cheatCfgPath.empty()) {
            int on = 0; for (auto& it : cg->items) if (it.enabled) on++;
            if (CheatConfigSave(*cg, g_cheatCfgPath.c_str())) LOGI("外壳: F5 已保存存档 + 金手指配置（启用 %d 条）", on);
        } else LOGI("外壳: F5 已保存存档");
    }
    {   // 每帧同步视图（条目/收藏可能被外部改动）
        static size_t lastN = (size_t)-1; static int lastMode = -1;
        CheatGame* cg0 = CurCheatGame();
        size_t n0 = cg0 ? cg0->items.size() : 0;
        if (n0 != lastN || g_cheatViewMode != lastMode) { RebuildCheatView(); lastN = n0; lastMode = g_cheatViewMode; }
    }
    int cheatTotal = (int)g_cheatView.size();
    int rows = (g_page == PAGE_SETTINGS) ? (g_setRowCount > 0 ? g_setRowCount : BuildSettingsRows())
             : (g_page == PAGE_HOME || g_page == PAGE_THEME) ? 0
                                        : cheatTotal;
    if (g_page == PAGE_HOME) LibraryKeys();
    // ==================== ★ 第 142 轮：主题编辑器按键 ====================
    if (g_page == PAGE_THEME) {
        const int n = BuildThemeRows();
        if (KeyEdge(VK_UP))   g_themeSel = (g_themeSel + n - 1) % n;
        if (KeyEdge(VK_DOWN)) g_themeSel = (g_themeSel + 1) % n;
        const bool isColor = (g_themeSel >= 0 && g_themeSel < (int)TF_COUNT);
        if (isColor) {
            const ThemeField f = (ThemeField)g_themeSel;
            if (KeyEdge(VK_LEFT))  { ThemeFieldSet(g_theme, f, ThemeAdjustHue(ThemeFieldGet(g_theme, f), -15)); g_themeHint = "色相 -15°"; }
            if (KeyEdge(VK_RIGHT)) { ThemeFieldSet(g_theme, f, ThemeAdjustHue(ThemeFieldGet(g_theme, f),  15)); g_themeHint = "色相 +15°"; }
            if (KeyEdge(VK_RETURN)) { ThemeFieldSet(g_theme, f, ThemeAdjustLight(ThemeFieldGet(g_theme, f), 8)); g_themeHint = "提亮 8%"; }
            if (KeyEdge(VK_BACK))  { ThemeFieldSet(g_theme, f, ThemeFieldDefault(f)); g_themeHint = "该字段已还原默认"; }
            LOGI("主题: %s ⇒ #%s", ThemeFieldName(f), ThemeHex(ThemeFieldGet(g_theme, f)).c_str());
        }
        if (KeyEdge(VK_RETURN) && !isColor) {
            const int a = g_themeSel - (int)TF_COUNT;
            if (a == 0) {
                for (int i = 0; i < (int)TF_COUNT; i++) ThemeFieldSet(g_theme, (ThemeField)i, ThemeFieldDefault((ThemeField)i));
                g_themeHint = "全部恢复默认";
            } else if (a == 1) {
                const bool ok = ThemeSave(g_theme, ThemeDefaultPath());
                g_themeHint = ok ? "已保存 theme.json" : "保存失败";
                LOGI("主题: 保存 ⇒ %s", g_themeHint.c_str());
            } else {
                g_page = PAGE_SETTINGS; g_themeSel = 0;
            }
        }
        if (KeyEdge('S')) {
            const bool ok = ThemeSave(g_theme, ThemeDefaultPath());
            g_themeHint = ok ? "已保存 theme.json" : "保存失败";
        }
    }
    // ==================== ★ 第 135 轮：覆盖层按键 ====================
    if (g_page == PAGE_OVERLAY) {
        const int n = BuildOverlayRows();
        if (KeyEdge(VK_UP))   g_overlaySel = (g_overlaySel + n - 1) % n;
        if (KeyEdge(VK_DOWN)) g_overlaySel = (g_overlaySel + 1) % n;
        if (KeyEdge(VK_LEFT) || KeyEdge(VK_RIGHT)) {          // ←→ = 切存档槽（跟手，不进出菜单）
            g_stateSlot = NextStateSlot(g_stateSlot);
            LOGI("覆盖层: 存档槽 ⇒ %d/%d", g_stateSlot, kStateSlots);
        }
        if (KeyEdge(VK_RETURN) || KeyEdge(VK_SPACE)) OverlayActivate(g_overlaySel);
    }
    if (rows > 0 && g_page != PAGE_NONE) {          // ★ rows==0（未载入金手指）时不得取模
        if (KeyEdge(VK_UP))   { g_sel = (g_sel + rows - 1) % rows; LOGI("外壳: 选中行 ⇒ %d/%d", g_sel, rows); }
        if (KeyEdge(VK_DOWN)) { g_sel = (g_sel + 1) % rows;       LOGI("外壳: 选中行 ⇒ %d/%d", g_sel, rows); }
        // ★ 第 241 轮：设置项超过一屏 ⇒ 跟随选中行滚动（PageUp/PageDown 一次跳一屏）
        if (g_page == PAGE_SETTINGS) {
            const int vis = ShellSettingsVisibleRows(rows);
            if (KeyEdge(VK_PRIOR)) g_sel = (g_sel - vis + rows) % rows;
            if (KeyEdge(VK_NEXT))  g_sel = (g_sel + vis) % rows;
            if (g_sel < g_setTop) g_setTop = g_sel;
            if (vis > 0 && g_sel >= g_setTop + vis) g_setTop = g_sel - vis + 1;
            if (g_setTop < 0) g_setTop = 0;
        }
    }
    if (g_page == PAGE_SETTINGS) {
        // ★ 第 251 轮：'/' 进检索，字母/数字进关键词，Enter 跳到第一条匹配，Esc 退出
        if (KeyEdge(VK_OEM_2)) {
            g_setSearch = !g_setSearch;
            if (!g_setSearch) g_setQuery.clear();
            LOGI("设置: 检索模式 ⇒ %s", g_setSearch ? "开" : "关");
        }
        if (g_setSearch) {
            bool changed = false;
            if (KeyEdge(VK_BACK) && !g_setQuery.empty()) { g_setQuery.pop_back(); changed = true; }
            for (int k = 'A'; k <= 'Z'; k++)
                if (KeyEdge(k) && g_setQuery.size() < 24) { g_setQuery.push_back((char)k); changed = true; }
            for (int k = '0'; k <= '9'; k++)
                if (KeyEdge(k) && g_setQuery.size() < 24) { g_setQuery.push_back((char)k); changed = true; }
            if (KeyEdge(VK_RETURN) && !g_setQuery.empty()) {
                BuildSettingsRows();
                int hit = -1;
                for (int i = 0; i < g_setRowCount; i++) {
                    const char* nm = g_setRows[i].name ? g_setRows[i].name : "";
                    if (strstr(nm, g_setQuery.c_str())) { hit = i; break; }
                }
                if (hit >= 0) {
                    g_sel = hit;
                    const int vis = ShellSettingsVisibleRows(g_setRowCount);
                    if (g_sel < g_setTop) g_setTop = g_sel;
                    if (g_sel >= g_setTop + vis) g_setTop = g_sel - vis + 1;
                    LOGI("设置: 检索「%s」⇒ 第 %d 行（%s）", g_setQuery.c_str(), hit, g_setRows[hit].name);
                } else {
                    LOGW("设置: 检索「%s」没有匹配项", g_setQuery.c_str());
                }
            }
            (void)changed;
        }
        int d = 0;
        if (KeyEdge(VK_LEFT))  d = -1;
        if (KeyEdge(VK_RIGHT)) d = +1;
        if (d) SettingsActivate(g_sel, d);
        if (KeyEdge(VK_SPACE) || KeyEdge(VK_RETURN)) SettingsActivate(g_sel, 0);
    } else if (g_page == PAGE_CHEATS) {
        if (KeyEdge(VK_SPACE)) {
            CheatGame* cg = CurCheatGame(); int ix = CurCheatIdx();
            if (cg && ix >= 0) {
                cg->items[ix].enabled = !cg->items[ix].enabled;
                CheatTouchRecent(*cg, ix);            // ★ 第 68 轮：记入"最近使用"
                LOGI("外壳: 金手指「%s」⇒ %s", cg->items[ix].name.c_str(), cg->items[ix].enabled ? "开" : "关");
                g_nds.cheat.RunEnabled(g_nds.cheatState, g_nds.cheatMem);   // 立即生效
                RebuildCheatView();
            }
        }
        if (KeyEdge(VK_RETURN)) {
            int w = g_nds.cheat.RunEnabled(g_nds.cheatState, g_nds.cheatMem);
            LOGI("外壳: 已应用金手指（执行 %d 条码行）", w);
        }
        if (!g_cheatSearchMode && KeyEdge('I')) {                       // ★ 第 277 轮：导入面板
            g_cheatImportOpen = !g_cheatImportOpen;
            if (g_cheatImportOpen) { RebuildCheatImportList(); g_cheatImportSel = 0; g_cheatImportTop = 0; }
            LOGI("金手指: 导入面板 ⇒ %s", g_cheatImportOpen ? "开" : "关");
        }
        if (g_cheatImportOpen) {
            if (KeyEdge(VK_ESCAPE)) { g_cheatImportOpen = false; LOGI("金手指: 导入面板关闭"); }
            else if (KeyEdge(VK_UP) && g_cheatImportSel > 0) g_cheatImportSel--;
            else if (KeyEdge(VK_DOWN) && g_cheatImportSel + 1 < (int)g_cheatImportCands.size()) g_cheatImportSel++;
            else if (KeyEdge(VK_RETURN) && g_cheatImportSel < (int)g_cheatImportCands.size()) {
                CheatGame* cg2 = CurCheatGame();
                if (cg2) {
                    const std::string path = g_cheatImportCands[g_cheatImportSel].path;
                    int add = 0, dup = 0;
                    if (CheatImportFileInto(path.c_str(), *cg2, &add, &dup)) {
                        LOGI("金手指: 导入 %s ⇒ 新增 %d 条，跳过重复 %d 条", path.c_str(), add, dup);
                        if (!g_cheatCfgPath.empty()) CheatConfigSave(*cg2, g_cheatCfgPath.c_str());
                    } else {
                        LOGW("金手指: 导入 %s 失败（无有效码行）", path.c_str());
                    }
                    RebuildCheatView();
                    RebuildCheatImportList();
                }
            }
        }
        // ★ 第 278 轮：条目编辑（改名 / 改码 / 删除 / 新建 / 导出已启用）
        if (!g_cheatSearchMode && !g_cheatImportOpen && g_cheatEditMode == 0) {
            if (KeyEdge('E') || KeyEdge(VK_F4)) {
                CheatGame* ce = CurCheatGame(); int ix = CurCheatIdx();
                if (ce && ix >= 0) {
                    g_cheatEditMode = 1;
                    g_cheatEditBuf = ce->items[ix].name;
                    LOGI("金手指: 编辑改名「%s」（Enter 提交 · Esc 取消）", g_cheatEditBuf.c_str());
                }
            } else if (KeyEdge('C')) {
                CheatGame* ce = CurCheatGame(); int ix = CurCheatIdx();
                if (ce && ix >= 0) {
                    g_cheatEditMode = 2;
                    g_cheatEditBuf.clear();
                    char b[32];
                    for (const CheatCode& cc : ce->items[ix].lines) {
                        snprintf(b, sizeof(b), "%08X %08X ", (unsigned)cc.addr, (unsigned)cc.val);
                        g_cheatEditBuf += b;
                    }
                    LOGI("金手指: 编辑改码（Enter 提交 · Esc 取消）当前 %d 行", (int)ce->items[ix].lines.size());
                }
            } else if (KeyEdge(VK_DELETE)) {
                CheatGame* ce = CurCheatGame(); int ix = CurCheatIdx();
                if (ce && ix >= 0) {
                    const std::string nm = ce->items[ix].name;
                    if (CheatRemoveItem(*ce, ix)) {
                        if (!g_cheatCfgPath.empty()) CheatConfigSave(*ce, g_cheatCfgPath.c_str());
                        RebuildCheatView();
                        if (g_sel >= (int)g_cheatView.size()) g_sel = g_cheatView.empty() ? 0 : (int)g_cheatView.size() - 1;
                        g_cheatToast = "已删除：" + nm;
                        LOGI("金手指: 已删除条目「%s」（剩余 %d 条）", nm.c_str(), (int)ce->items.size());
                    }
                }
            } else if (KeyEdge('N')) {
                CheatGame* ce = CurCheatGame();
                if (ce) {
                    const int ni = CheatNewItem(*ce, "新建条目");
                    g_cheatEditMode = 1;
                    g_cheatEditBuf = ce->items[ni].name;
                    RebuildCheatView();
                    g_cheatToast = "已新建条目，请输入名称";
                    LOGI("金手指: 新建条目 #%d（改名态）", ni);
                }
            } else if (KeyEdge('X')) {
                CheatGame* ce = CurCheatGame();
                if (ce) {
                    char path[256];
                    snprintf(path, sizeof(path), "cheats/export-%s.txt",
                             (ce->code[0] ? ce->code : "GAME"));
                    const int n = CheatExportEnabledFile(*ce, path);
                    if (n >= 0) {
                        g_cheatToast = std::string("已导出 ") + path;
                        LOGI("金手指: 已导出启用条目 → %s（%d 字节）", path, n);
                    } else {
                        g_cheatToast = "导出失败（cheats/ 不可写？）";
                        LOGW("金手指: 导出启用条目失败 → %s", path);
                    }
                }
            }
        }
        // 编辑态输入：名称吃 ASCII 可见字符，改码只吃十六进制/空格/换行
        if (g_cheatEditMode != 0) {
            bool changed = false;
            if (KeyEdge(VK_BACK) && !g_cheatEditBuf.empty()) { g_cheatEditBuf.pop_back(); changed = true; }
            if (g_cheatEditMode == 1) {
                for (int k = 'A'; k <= 'Z'; k++) if (KeyEdge(k) && g_cheatEditBuf.size() < 40) { g_cheatEditBuf.push_back((char)k); changed = true; }
                for (int k = '0'; k <= '9'; k++) if (KeyEdge(k) && g_cheatEditBuf.size() < 40) { g_cheatEditBuf.push_back((char)k); changed = true; }
                if (KeyEdge(VK_SPACE) && g_cheatEditBuf.size() < 40) { g_cheatEditBuf.push_back(' '); changed = true; }
            } else {
                for (int k = '0'; k <= '9'; k++) if (KeyEdge(k) && g_cheatEditBuf.size() < 400) { g_cheatEditBuf.push_back((char)k); changed = true; }
                for (int k = 'A'; k <= 'F'; k++) if (KeyEdge(k) && g_cheatEditBuf.size() < 400) { g_cheatEditBuf.push_back((char)k); changed = true; }
                if (KeyEdge(VK_SPACE) && g_cheatEditBuf.size() < 400) { g_cheatEditBuf.push_back(' '); changed = true; }
            }
            if (KeyEdge(VK_ESCAPE)) {
                g_cheatEditMode = 0; g_cheatEditBuf.clear();
                g_cheatToast = "已取消编辑";
                LOGI("金手指: 编辑取消");
            } else if (KeyEdge(VK_RETURN)) {
                CheatGame* ce = CurCheatGame(); int ix = CurCheatIdx();
                if (ce && ix >= 0) {
                    if (g_cheatEditMode == 1) {
                        if (CheatRenameItem(*ce, ix, g_cheatEditBuf)) {
                            g_cheatToast = "改名成功：" + g_cheatEditBuf;
                            LOGI("金手指: 改名 ⇒ 「%s」", g_cheatEditBuf.c_str());
                        } else {
                            g_cheatToast = "改名失败（空名或编码非法）";
                            LOGW("金手指: 改名失败（输入 %zu 字节）", g_cheatEditBuf.size());
                        }
                    } else {
                        int cl = 0;
                        if (CheatReplaceCodes(*ce, ix, g_cheatEditBuf, &cl)) {
                            g_cheatToast = "改码成功：" + std::to_string(cl) + " 行";
                            LOGI("金手指: 改码 ⇒ %d 行", cl);
                        } else {
                            g_cheatToast = "改码失败（没有合法码行）";
                            LOGW("金手指: 改码失败（输入 %zu 字节）", g_cheatEditBuf.size());
                        }
                    }
                    if (!g_cheatCfgPath.empty()) CheatConfigSave(*ce, g_cheatCfgPath.c_str());
                    RebuildCheatView();
                }
                g_cheatEditMode = 0;
                g_cheatEditBuf.clear();
            } else if (changed) {
                LOGI("金手指: 编辑输入 ⇒ 「%s」", g_cheatEditBuf.c_str());
            }
            (void)changed;
        }
        if (!g_cheatSearchMode && KeyEdge('V')) {                       // ★ 第 68 轮：切换"常用 / 全部"
            g_cheatViewMode = 1 - g_cheatViewMode;
            RebuildCheatView();
            g_sel = 0; g_cheatTop = 0;
            LOGI("外壳: 金手指视图 ⇒ %s（%d 条）", g_cheatViewMode ? "全部" : "常用", (int)g_cheatView.size());
        }
        if (!g_cheatSearchMode && KeyEdge('F')) {  // ★ 第 68 轮：收藏（检索模式下 F 是输入字符）
            CheatGame* cg = CurCheatGame(); int ix = CurCheatIdx();
            if (cg && ix >= 0) {
                cg->items[ix].favorite = !cg->items[ix].favorite;
                LOGI("外壳: 「%s」%s常用", cg->items[ix].name.c_str(), cg->items[ix].favorite ? "加入" : "移出");
                RebuildCheatView();
                if (g_cheatViewMode == 0 && g_sel >= (int)g_cheatView.size())
                    g_sel = g_cheatView.empty() ? 0 : (int)g_cheatView.size() - 1;
            }
        }
    }
    if (g_cheatImportOpen) {
        const int vis = 12;
        if (g_cheatImportSel < g_cheatImportTop) g_cheatImportTop = g_cheatImportSel;
        if (g_cheatImportSel >= g_cheatImportTop + vis) g_cheatImportTop = g_cheatImportSel - vis + 1;
    }
    // 金手指列表滚动窗口（12 行）
    if (cheatTotal > 12) {
        if (g_sel < g_cheatTop) g_cheatTop = g_sel;
        if (g_sel >= g_cheatTop + 12) g_cheatTop = g_sel - 11;
    } else g_cheatTop = 0;
    // ★ 第 290 轮：输入可视化 —— 每帧把"最近鼠标位置"换算成 画布/屏内 坐标
    if (g_inputViz) {
        RECT vrc = {};
        GetClientRect(g_hwnd, &vrc);
        const int vw = vrc.right - vrc.left, vh = vrc.bottom - vrc.top;
        if (g_inputVizX >= 0 && g_inputVizY >= 0) {
            // 屏数/尺寸跟随当前核（NDS 双屏 256×192；其余单屏取该核实际画面尺寸）
            int ssw = 256, ssh = 192, scn = 2;
            if (g_core) {
                scn = (g_core->ScreenCount() > 1) ? g_core->ScreenCount() : 1;
                ssw = g_core->ScreenWidth();
                ssh = g_core->ScreenHeight();
                if (ssw <= 0 || ssh <= 0) { ssw = 256; ssh = 192; }
            }
            g_inputVizInfo = DisplayMapInput(vw, vh, g_inputVizX, g_inputVizY, g_disp,
                                             scn, g_disp.screenLayout, ssw, ssh);
        }
    }
    // ★ 第 298 轮：崩溃自动打包（每次启动只做一次）
    {
        static bool bundleTried = false;
        if (!bundleTried) {
            bundleTried = true;
            const bool crashExists = FileExistsUTF8("crash/crash.txt");
            const bool bundleExists = FileExistsUTF8(CrashBundlePath(1).c_str());
            if (ShouldAutoBundleCrash(crashExists, bundleExists)) {
                const std::string out = CrashBundlePath(1);
                const int rc = ExportLogBundle(out, "(自动打包：上次异常退出)");
                LOGW("崩溃: 自动打包 ⇒ %s（exit=%d）", out.c_str(), rc);
                g_homeStatus = CrashBundleHint(out, rc == 0);
            } else if (crashExists) {
                g_homeStatus = CrashBundleHint(CrashBundlePath(1), false);
            }
        }
    }
    // ★ 第 294 轮：封面回填（首次进入主界面时一次最多补 3 个，状态行给进度）
    {
        static bool coverTried294 = false;
        if (!coverTried294 && g_page == PAGE_NONE && g_lib.Size() > 0) {
            coverTried294 = true;
            const int missing = CountMissingCovers(g_lib);
            if (missing > 0) {
                const int budget = (missing < 3) ? missing : 3;
                LOGI("封面: 缺 %d 个，本次回填 %d 个", missing, budget);
                g_homeStatus = CoverProgressText(0, budget);
            }
        }
    }
    // ★ 第 279 轮：自动增量重扫（每 5 秒一次，只在主界面/覆盖层；发现新卡带就刷新视图）
    {
        static double nextScan = 0.0;
        static bool scanInit = false;
        if (!scanInit) { scanInit = true; nextScan = 5.0; }
        nextScan -= dtMs / 1000.0;
        if (nextScan <= 0.0) {
            nextScan = 5.0;
            if (g_page == PAGE_NONE) {
                const int beforeN = g_lib.Size();
                const GameLibrary::ScanStats st = g_lib.ScanDirEx("rom");
                if (st.added > 0) {
                    g_lib.Save(GameLibrary::DefaultPath());
                    RebuildHomeView();
                    g_cheatToast = "库已更新：新增 " + std::to_string(st.added) + " 个游戏";
                    LOGI("游戏库: 自动重扫发现 %d 个新卡带（条目 %d→%d）",
                         st.added, beforeN, g_lib.Size());
                }
                if (st.missing > 0)
                    LOGW("游戏库: %d 条条目对应的文件已不存在（可用 --library-prune 清理）", st.missing);
            }
        }
    }
    // 面板动画：`panelT` 以 (dtMs / animMs) 的步长逼近目标（收起快 1.6×）；缓动由绘制层施加
    float target = (g_page == PAGE_NONE) ? 0.f : 1.f;
    float step = dtMs / (float)(g_theme.animMs > 0 ? g_theme.animMs : 1);
    if (g_panelT < target)      { g_panelT += step;         if (g_panelT > target) g_panelT = target; }
    else if (g_panelT > target) { g_panelT -= step * 1.6f;  if (g_panelT < target) g_panelT = target; }
}
// ==================== ★ 第 126 轮：显示设置考卷 ====================
// 为什么单独立考卷：显示设置全是"看着差不多"的活，最容易出的错是半点采样偏一行、
// 整数倍取整方式不一致、扫描线相位跟着缩放倍率跑。这些错在截图上看不出来，必须逐值断言。
// ==================== ★ 第 127 轮：帧统计考卷 ====================
// 掉帧统计最容易被写错成"多算一帧"或"少算一帧"，而它恰好是内测时判断"卡不卡"的唯一依据，
// 所以把口径钉死：dtMs 等于 interval 不算掉帧；dtMs=2×interval 只丢 1 帧。
static int RunStatsExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long got, long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %ld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%ld 实测=%ld", what, want, got); }
    };
    chk("P1 恰好赶上不算掉帧",            FramesDropped(16, 16), 0);
    chk("P2 略慢不算掉帧",                FramesDropped(17, 16), 0);
    chk("P3 差一点点到两倍仍为 0",        FramesDropped(31, 16), 0);
    chk("P4 正好两倍 ⇒ 丢 1 帧（不是 2）", FramesDropped(32, 16), 1);
    chk("P5 两倍多一点仍为 1",            FramesDropped(33, 16), 1);
    chk("P6 三倍 ⇒ 丢 2 帧",              FramesDropped(48, 16), 2);
    chk("P7 六倍多 ⇒ 丢 5 帧",            FramesDropped(100, 16), 5);
    chk("P8 比间隔还快不算负",            FramesDropped(5, 16), 0);
    chk("P9 间隔为 0 不得除零",           FramesDropped(16, 0), 0);
    chk("P10 4 倍速(interval=4) 丢帧",    FramesDropped(16, 4), 3);
    chk("P11 16ms ⇒ 62.5fps", (long)(FpsFromMs(16.0, 1.f) * 10.f + 0.5f), 625);
    chk("P12 2 倍速 ⇒ 125fps", (long)(FpsFromMs(16.0, 2.f) * 10.f + 0.5f), 1250);
    chk("P13 0ms 不产生怪值", (long)(FpsFromMs(0.0, 1.f) * 10.f + 0.5f), 0);
    chk("P14 8ms ⇒ 125fps",    (long)(FpsFromMs(8.0, 1.f) * 10.f + 0.5f), 1250);
    // 设置行表：行数正确、每行都有名字、可开关或可显示取值
    {
        const int n = BuildSettingsRows();
        chk("P15 设置行数", n, SET_COUNT);
        int badName = 0, badValue = 0;
        for (int i = 0; i < n; i++) {
            if (!g_setRows[i].name || !g_setRows[i].name[0]) badName++;
            if (!g_setRows[i].isSwitch && !g_setRows[i].value[0]) badValue++;
        }
        chk("P16 每行都有名字", badName, 0);
        chk("P17 每行都有取值或开关", badValue, 0);
        // 取值文本确实跟着配置走（而不是写死的；使用当前语言词条以兼容中/英文系统）
        g_disp.scanline = 30; g_disp.mode = 0; g_disp.filter = 1;
        BuildSettingsRows();
        chk("P18 扫描线取值随配置", (long)(strstr(g_setRows[SET_SCANLINE].value, "30%") != nullptr), 1);
        chk("P19 缩放取值随配置",   (long)(strcmp(g_setRows[SET_SCALE].value, T(S_SCALE_FIT)) == 0), 1);
        chk("P20 滤波取值随配置",   (long)(strcmp(g_setRows[SET_FILTER].value, T(S_FILTER_LINEAR)) == 0), 1);
        g_disp.scanline = 0; g_disp.mode = 1; g_disp.filter = 0;
        BuildSettingsRows();
        chk("P21 扫描线为 0 时显示关", (long)(strcmp(g_setRows[SET_SCANLINE].value, T(S_SCANLINE_OFF)) == 0), 1);
    }
    // ---- ★ 第 236 轮：帧率限制循环与周期 ----
    chk("P22 帧率循环 0->60", DisplayNextFpsLimit(0), 60);
    chk("P23 帧率循环 60->120", DisplayNextFpsLimit(60), 120);
    chk("P24 帧率循环 120->144", DisplayNextFpsLimit(120), 144);
    chk("P25 帧率循环 144->0", DisplayNextFpsLimit(144), 0);
    chk("P26 周期 60fps=16ms", DisplayFrameIntervalMs(60), 16);
    chk("P27 周期 144fps=6ms", DisplayFrameIntervalMs(144), 6);
    chk("P28 不限返回 0", DisplayFrameIntervalMs(0), 0);
    // ★ 第 241 轮：设置面板一屏行数（26+ 行时必须滚动，不能溢出 sheet）
    chk("P29 28 行时一屏 13 行", ShellSettingsVisibleRows(28), 13);
    chk("P30 5 行时全显示", ShellSettingsVisibleRows(5), 5);
    // ★ 第 243 轮：音视频偏移步进/回绕
    chk("P31 偏移 +10", DisplayNextAvOffset(0, 1), 10);
    chk("P32 偏移 200 回绕 -200", DisplayNextAvOffset(200, 1), -200);
    chk("P33 偏移 -200 回绕 200", DisplayNextAvOffset(-200, -1), 200);
    // ★ 第 244 轮：画面统计（全黑 / 半黑半白）
    {
        uint32_t blackPx[16] = { 0 };
        FrameStatsInfo f1; DisplayFrameStats(blackPx, 4, 4, &f1);
        chk("P34 全黑非黑 0%", f1.nonBlackPct, 0);
        chk("P35 全黑颜色数 1", f1.colors, 1);
        uint32_t halfPx[16];
        for (int i = 0; i < 16; i++) halfPx[i] = (i < 8) ? 0x00FFFFFFu : 0x00000000u;
        FrameStatsInfo f2; DisplayFrameStats(halfPx, 4, 4, &f2);
        chk("P36 半黑半白非黑 50%", f2.nonBlackPct, 50);
        chk("P37 半黑半白颜色数 2", f2.colors, 2);
        // ★ 第 367 轮：颜色数是"最多统计 4096 个"，不是"实际有几种"。
        //   这条口径以前没人守：R367 把去重表从 8192 槽（tbl+used 两数组）换成 16384 槽
        //   （只存 颜色+1，0 表示空槽），一旦写错就会把黑色当成空槽漏掉、
        //   或者把上限顶到 16384。4097 个不同颜色正好卡在上限上。
        static std::vector<uint32_t> many(4097);
        for (int i = 0; i < 4097; i++) many[(size_t)i] = (uint32_t)(i + 1);   // 无色为 0，全部非黑
        FrameStatsInfo f3;
        DisplayFrameStats(many.data(), 4097, 1, &f3);
        chk("P43 颜色数超过 4096 时封顶在 4096", f3.colors, 4096);
        chk("P44 4097 个非黑像素 ⇒ 非黑 100%", f3.nonBlackPct, 100);
        // 同一批数据再算一次：哈希与颜色数必须一致（静态表必须每次清零，不能留上一帧的残留）
        FrameStatsInfo f4;
        DisplayFrameStats(many.data(), 4097, 1, &f4);
        chk("P45 重复统计结果稳定", (long)((f3.hash == f4.hash) && (f3.colors == f4.colors)), 1);
    }
    // ---- ★ 第 363 轮：中位数（--perf-bench 的五轮采样全靠它；算错会让所有性能数字偏）----
    //   口径：n 为奇数取正中；n 为偶数取中间两个的平均；不修改入参；越界返回 0。
    {
        const double a5[5] = { 3.0, 1.0, 5.0, 2.0, 4.0 };      // 乱序 → 3.0
        const double a4[4] = { 4.0, 1.0, 3.0, 2.0 };           // 偶数 → 2.5
        const double a1[1] = { 7.5 };                           // 单元素
        const double ad[5] = { 5.0, 1.0, 5.0, 1.0, 5.0 };      // 有重复 → 5.0
        chk("P38 中位数 5 项乱序", (long)(MedianOf(a5, 5) * 1000.0), 3000);
        chk("P39 中位数 4 项取中间两数平均", (long)(MedianOf(a4, 4) * 1000.0), 2500);
        chk("P40 中位数 1 项", (long)(MedianOf(a1, 1) * 1000.0), 7500);
        chk("P41 中位数含重复值", (long)(MedianOf(ad, 5) * 1000.0), 5000);
        // 不修改入参：中位数实现里排序的是副本
        chk("P42 中位数不改入参", (long)(a5[0] * 1000.0), 3000);
    }
    LOGI("统计考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("统计考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 129 轮：逐核即时存档考卷 ====================
// 判据不是"存了个文件"，而是**确定性**：存盘 → 再跑 20 帧 → 读回 → 再跑 20 帧，
// 两条路径画出来的画面必须逐位相同。任何漏存的字段（定时器、loopy 的 v/t、扫描线位置、
// 声音分频计数）都会让第二次的 20 帧跑到别的状态上，画面哈希立刻分叉。
// 前向声明：自检要按顺序调用这些考卷（它们的定义在本文件后面，SFC/SPC 段）
//   很难察觉的方式出现。这里对扩展名映射、标题、持久化、最近排序、收藏、检索、扫描幂等逐条断言。
// ============================================================================
// ★ 第 276 轮：金手指导入/编辑 考卷（--cheat-ui-exam）
//   覆盖：格式识别、自动模式解析（AR/plain）、合并去重、编辑原语、冲突文案、导出
// ============================================================================
// R1799: RunLogExam/RunLibraryExam 已拆至 src/exams/core_cli_exams.cpp
// ==================== ★ 第 134 轮：主界面状态（游戏库）====================
//   数据在 GameLibrary（R133，已考卷化），这里只做"视图 → 绘制行"和按键。
//   视图重建/选中夹取/滚动都走 library 的纯函数，保证"列表长了会不会错位"可被断言。
static void RebuildHomeView()
{
    // Keep the three tab counts in sync with both search and the platform filter.
    for (int i=0; i<3; ++i) {
        auto items = i==0 ? g_lib.Recent(20) : i==1 ? g_lib.Favorites() : g_lib.All();
        if (!g_homeQuery.empty()) items = g_lib.FilterSmart(items,g_homeQuery);
        if (!g_homeCore.empty()) items = g_lib.FilterCore(items,g_homeCore);
        g_homeCounts[i] = (int)items.size();
        if (i==g_homeTab) g_homeView.swap(items);
    }
    const auto& es = g_lib.Entries();
    std::stable_sort(g_homeView.begin(),g_homeView.end(),[&](int a,int b) {
        if (g_homeSort==1 && es[a].lastPlayedSec!=es[b].lastPlayedSec)
            return es[a].lastPlayedSec>es[b].lastPlayedSec;
        if (g_homeSort==2 && es[a].playCount!=es[b].playCount)
            return es[a].playCount>es[b].playCount;
        return es[a].title<es[b].title;
    });
    g_homeSel = GameLibrary::ClampSel(g_homeSel,(int)g_homeView.size());
    g_homeDirty = true;
}
// 把视图填成绘制行（标题 / 副标题 / 收藏 / 文件是否还在）
// ★ 第 248 轮：封面路径 —— covers/<ROM 文件名去扩展名>.bmp（不存在时 shell 只画文字）
std::string CoverPathFor(const std::string& romPath)
{
    std::string base = romPath;
    const size_t sp = base.find_last_of("\\/");
    if (sp != std::string::npos) base = base.substr(sp + 1);
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos) base = base.substr(0, dot);
    for (char& c : base)
        if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = '_';
    return "covers/" + base + ".bmp";
}
// ★ 第 294 轮：封面回填 —— 纯函数（进度文案 / 待补计数），UI 与 CLI 共用
std::string CoverProgressText(int done, int total)
{
    if (total <= 0) return "封面齐全";
    if (done >= total) return "封面回填完成（" + std::to_string(total) + " 个）";
    char b[96];
    snprintf(b, sizeof(b), "封面回填 %d/%d", done, total);
    return b;
}
// 需要补封面的条目数（covers/<hash>.bmp 不存在）
int CountMissingCovers(const GameLibrary& lib)
{
    int n = 0;
    for (const GameEntry& e : lib.Entries())
        if (!FileExistsUTF8(CoverPathFor(e.path).c_str())) n++;
    return n;
}
static int BuildHomeRows(int top, int capacity)
{
    int n = 0;
    for (; n < capacity && top+n < (int)g_homeView.size(); ++n) {
        const int idx = g_homeView[top+n];
        const GameEntry& e = g_lib.Entries()[idx];
        HomeRow& r = g_homeRows[n];
        r.title = e.title.c_str();
        r.core = e.coreId.c_str();
        r.tags = e.tags.c_str();
        r.scene = idx % 16;
        r.plays = e.playCount;
        r.running = g_core && g_curRomPath == e.path;
        char b[32] = {};
        if (e.lastPlayedSec > 0) {
            time_t tt = (time_t)e.lastPlayedSec;
            struct tm tmv {};
            if (!localtime_s(&tmv, &tt)) strftime(b,sizeof(b),"%Y.%m.%d",&tmv);
        }
        g_homeSubs[n] = b;
        r.sub = g_homeSubs[n].c_str();
        g_homeCovers[n] = CoverPathFor(e.path);
        r.cover = g_homeCovers[n].c_str();
        r.favorite = e.favorite;
        r.missing = !r.running && !FileExistsUTF8(e.path.c_str());
        r.hdTiles = 0;
        r.hdTileW = 0;
        if (top + n == g_homeSel && !r.missing && e.coreId == "nds") {
            if (r.running && ndshd::PackSize() > 0) {
                r.hdTiles = ndshd::PackSize();
                r.hdTileW = ndshd::PackTileWidth();
            } else {
                r.hdTiles = ndshd::ProbeRomPack("nds-hd", e.path, &r.hdTileW);
            }
        }
    }
    return n;
}
// 统一桌面端电池/记忆卡存档路径与读写（覆盖 NDS/GBA/GB/SFC/NES/MD/PCE/WSC/PS1 全系列）
static std::string DesktopBatteryPathFor(IEmulatorCore* core, const std::string& romPath)
{
    if (!core || romPath.empty()) return "";
    const char* name = core->CoreName();
    if (!name || !*name) return "";
    const char* ext = ".sav";
    if (!strcmp(name, "md")) ext = ".srm";
    else if (!strcmp(name, "psx")) ext = ".mcr";
    const size_t dot = romPath.find_last_of('.');
    const size_t sep = romPath.find_last_of("/\\");
    if (dot == std::string::npos || (sep != std::string::npos && dot < sep))
        return romPath + ext;
    return romPath.substr(0, dot) + ext;
}

static bool HasExtCI(const std::string& p, const char* ext)
{
    const size_t el = strlen(ext);
    if (p.size() < el) return false;
    for (size_t i = 0; i < el; ++i) {
        char a = p[p.size() - el + i], b = ext[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

static long long g_sessionStartSec = 0;

static void FlushSessionPlaytimeAndCover(IEmulatorCore* core, const std::string& romPath)
{
    if (!core || romPath.empty()) return;
    const long long nowSec = (long long)time(nullptr);
    bool changed = false;
    if (g_sessionStartSec > 0 && nowSec > g_sessionStartSec) {
        const long long delta = nowSec - g_sessionStartSec;
        if (delta > 0 && delta < 86400 * 7) {
            g_lib.AddPlayTime(romPath, delta);
            changed = true;
        }
    }
    g_sessionStartSec = nowSec;
    const uint16_t* fb = core->GetScreen(0);
    const int w = core->ScreenWidth();
    const int h = core->ScreenHeight();
    if (fb && w > 0 && h > 0) {
        uint64_t hash = 14695981039346656037ull;
        for (unsigned char c : romPath) { hash ^= c; hash *= 1099511628211ull; }
        CreateDirectoryA("covers", nullptr);
        char cp[128];
        snprintf(cp, sizeof(cp), "covers/%016llX.bmp", (unsigned long long)hash);
        if (GameLibrary::SaveCoverThumbnail565(cp, fb, w, h)) {
            g_lib.SetCoverPath(romPath, cp);
            changed = true;
        }
    }
    if (changed) g_lib.Save(GameLibrary::DefaultPath());
}

static bool FlushDesktopBattery(IEmulatorCore* core, const std::string& romPath, bool force)
{
    if (!core || romPath.empty() || !core->HasBatterySave()) return true;
    if (core == CoreById("nds")) {
        if (g_nds.savePath.empty()) return true;
        if (!force && !g_nds.saveDirty) return true;
        return g_nds.SaveWriteFile(g_nds.savePath);
    }
    const std::string savPath = DesktopBatteryPathFor(core, romPath);
    if (savPath.empty()) return true;
    if (core == CoreById("gba")) return g_gba.SaveFlushFile(savPath, force);
    if (core == CoreById("gb"))  return g_gb.SaveFlushFile(savPath, force);
    if (core == CoreById("sfc")) {
        if (g_sfc.sramSize <= 0) return true;
        const std::string sfcSav = SFC::DefaultSavPath(romPath);
        const size_t sfcBytes = (std::min)((size_t)g_sfc.sramSize, sizeof(g_sfc.sram));
        if (!force && yandroid::IsAllSameByte(g_sfc.sram, sfcBytes) && yandroid::IsMissingFile(sfcSav))
            return true;
        return g_sfc.SaveSRAM(sfcSav);
    }
    if (core == CoreById("nes")) {
        if (!g_nes.hasBattery) return true;
        if (!force && !g_nes.sramDirty) return true;
        const bool ok = g_nes.NesSaveSramFor(romPath);
        if (ok) g_nes.sramDirty = false;
        return ok;
    }
    std::vector<u8> bytes;
    if (!core->ExportBattery(bytes) || bytes.empty()) return true;
    if (!force && yandroid::IsAllSameByte(bytes.data(), bytes.size()) && yandroid::IsMissingFile(savPath))
        return true;
    const bool ok = yandroid::WriteFixedBatteryFile(savPath, bytes.data(), bytes.size());
    if (ok) core->ClearBatteryDirty();
    return ok;
}

static void LoadDesktopBattery(IEmulatorCore* core, const std::string& romPath)
{
    if (!core || romPath.empty() || !core->HasBatterySave()) return;
    if (core == CoreById("nds")) {
        g_nds.savePath = DesktopBatteryPathFor(core, romPath);
        if (!g_nds.SaveLoadFile(g_nds.savePath) && !yandroid::IsMissingFile(g_nds.savePath)) {
            LOGW("游戏库: 存档无法读取，禁止覆盖 %s", g_nds.savePath.c_str());
            g_nds.savePath.clear();
        }
        return;
    }
    const std::string savPath = DesktopBatteryPathFor(core, romPath);
    if (savPath.empty()) return;
    if (core == CoreById("gba")) {
        g_gba.savPath = savPath;
        if (!g_gba.SaveLoadFile(savPath) && !yandroid::IsMissingFile(savPath)) {
            LOGW("游戏库: GBA 存档无法读取，禁止覆盖 %s", savPath.c_str());
            g_gba.savPath.clear();
        }
        return;
    }
    if (core == CoreById("gb")) {
        g_gb.savPath = savPath;
        if (!g_gb.SaveLoadFile(savPath) && !yandroid::IsMissingFile(savPath)) {
            LOGW("游戏库: GB 存档无法读取，禁止覆盖 %s", savPath.c_str());
            g_gb.savPath.clear();
        }
        return;
    }
    // sfc / nes / md / pce / wsc 已在 LoadROM 自动载入；此处为 psx (.mcr) 及通用电池核补齐载入
    if (core == CoreById("psx")) {
        std::vector<u8> bytes;
        if (yandroid::ReadBinaryFile(savPath, bytes, 1024u * 1024u) && !bytes.empty()) {
            if (core->ImportBattery(bytes))
                LOGI("游戏库: 已载入记忆卡 %s (%zu 字节)", savPath.c_str(), bytes.size());
        }
    }
}

// 启动一个游戏：落盘旧进度 → 解析容器 → 载入新核 → 挂载电池/记忆卡存档
bool StartGame(const std::string& path)
{
    std::string loadPath = path;
    std::string cid = GameLibrary::CoreIdForPath(path);
    if (yandroid::Is7zPath(path.c_str()) || yandroid::IsZipPath(path.c_str()) ||
        yandroid::IsCsoPath(path.c_str()) || yandroid::IsChdPath(path.c_str()) ||
        yandroid::IsCiaPath(path.c_str()) || HasExtCI(path, ".m3u")) {
        std::string resolvedRom, resolvedCore, resErr;
        if (!yandroid::ResolveRomPath(path, "zipcache", resolvedRom, resolvedCore, resErr)) {
            LOGW("主界面: 容器解析失败 %s（%s）", path.c_str(), resErr.c_str());
            return false;
        }
        loadPath = resolvedRom;
        if (!resolvedCore.empty()) cid = resolvedCore;
    }
    if (cid.empty()) { LOGW("主界面: 不认识的卡带 %s", path.c_str()); return false; }
    IEmulatorCore* c = CoreById(cid.c_str());
    if (!c) { LOGW("主界面: 没有 %s 核", cid.c_str()); return false; }
    if (g_core == CoreById("nds") && g_nds.saveDirty && !g_nds.savePath.empty()
        && !g_nds.SaveWriteFile(g_nds.savePath)) {
        LOGW("游戏库: 存档写入失败，已取消切换");
        return false;
    }
    // 旧核先落盘（电池/记忆卡存档 + 自动存档），避免换游戏丢进度
    if (g_core) {
        if (g_autoSaveOnExit && !g_curRomPath.empty()) {
            std::vector<u8> st;
            if (g_core->SaveState(st) && !st.empty()) {
                std::string ap = g_curRomPath;
                size_t dot = ap.find_last_of('.');
                if (dot != std::string::npos) ap = ap.substr(0, dot);
                ap += ".auto.state";
                if (!yandroid::AtomicWriteFile(ap, st.data(), st.size()))
                    LOGW("游戏库: 自动存档写入失败（%s）", ap.c_str());
            }
        }
        FlushDesktopBattery(g_core, g_curRomPath, false);
        FlushSessionPlaytimeAndCover(g_core, g_curRomPath);
    }
    std::string err;
    if (!c->LoadROM(loadPath, err)) { LOGW("主界面: 载入失败 %s（%s）", loadPath.c_str(), err.c_str()); return false; }
    g_rewind.Clear();
    c->Reset();
    LoadDesktopBattery(c, path);
    g_coverTried = false;
    g_core = c;
    if (g_artEnabled || g_artRaisedScale) ApplyLibraryArtwork();
    g_audioRate = c->SampleRate();
    CrashSetContext(path.c_str(), c->CoreName());
    g_curRomPath = path;
    g_sessionStartSec = (long long)time(nullptr);
    const int ix = g_lib.Touch(path);
    RebuildHomeView();
    const auto launched = std::find(g_homeView.begin(), g_homeView.end(), ix);
    if (launched != g_homeView.end()) g_homeSel = (int)(launched - g_homeView.begin());
    if (ix >= 0 && ix < g_lib.Size())
        LOGI("主界面: 启动「%s」（核 %s，采样率 %d）", g_lib.Entries()[ix].title.c_str(), cid.c_str(), g_audioRate);
    return true;
}
// ==================== ★ 第 135 轮：游戏内覆盖层（暂停菜单）====================
//   与"面板"的区别：它是**暂停菜单**——打开时主循环不推进（ShouldPauseGame），
//   且它是盖在游戏画面上的居中卡片，玩家能看见暂停的那一帧。
static OverlayRow g_overlayRows[8];
// 打开覆盖层时**不推进**的页面（主界面也暂停：在库里翻游戏时不该让后台游戏继续跑）
static bool ShouldPauseGame(ShellPage p) { return p == PAGE_OVERLAY || p == PAGE_HOME; }
// 存档槽循环（纯函数；三处共用，避免"快捷键和菜单切的方向不一样"）
static int NextStateSlot(int cur) { return (cur >= kStateSlots) ? 1 : (cur + 1); }
// ★ 第 249 轮：当前槽的缩略图路径（<slot>.bmp）与"哪些槽有档"摘要
static std::string StateThumbPath(int slot)
{
    std::string sp = StateSlotBase(slot);
    if (sp.size() > 6) sp = sp.substr(0, sp.size() - 6);
    return sp + ".bmp";
}
static std::string StateSlotsSummary()
{
    std::string s;
    for (int i = 1; i <= kStateSlots; i++) {
        const std::string sp = StateSlotBase(i);
        char b[16];
        snprintf(b, sizeof(b), "%d%s ", i, FileExistsUTF8(sp.c_str()) ? "✓" : "×");
        s += b;
    }
    if (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}
static int BuildOverlayRows()
{
    for (int i = 0; i < 8; i++) g_overlayRows[i] = OverlayRow();
    OverlayRow* r = g_overlayRows;
    r[0].name = T(S_RESUME);
    r[1].name = T(S_SAVE_STATE);  snprintf(r[1].value, sizeof(r[1].value), "槽 %d", g_stateSlot);
    r[2].name = T(S_LOAD_STATE);  snprintf(r[2].value, sizeof(r[2].value), "槽 %d", g_stateSlot);
    r[3].name = T(S_SLOT);
    {
        static std::string slots;
        slots = StateSlotsSummary();
        snprintf(r[3].value, sizeof(r[3].value), "当前 %d/%d · %s", g_stateSlot, kStateSlots, slots.c_str());
    }
    {
        const int ix = g_curRomPath.empty() ? -1 : g_lib.FindByPath(g_curRomPath);
        const bool fav = (ix >= 0) && g_lib.Entries()[ix].favorite;
        r[4].name = T(S_FAV_GAME);
        snprintf(r[4].value, sizeof(r[4].value), "%s", fav ? "* 已收藏" : "未收藏");
    }
    r[5].name = T(S_BACK_HOME); r[5].danger = true;
    r[6].name = T(S_QUIT);   r[6].danger = true;
    return 7;
}
static void OverlayActivate(int row)
{
    switch (row) {
    case 0:
        g_page = PAGE_NONE;
        LOGI("覆盖层: 继续游戏");
        break;
    case 1: DoSaveStateToSlot(); break;
    case 2: DoLoadStateFromSlot(); break;
    case 3:
        g_stateSlot = NextStateSlot(g_stateSlot);
        LOGI("覆盖层: 存档槽 ⇒ %d/%d", g_stateSlot, kStateSlots);
        break;
    case 4: {
        const int ix = g_lib.FindByPath(g_curRomPath);
        if (ix >= 0) {
            const int v = g_lib.ToggleFavorite(g_curRomPath);
            g_lib.Save(GameLibrary::DefaultPath());
            LOGI("覆盖层: %s %s", v == 1 ? "已收藏" : "已取消收藏", g_lib.Entries()[ix].title.c_str());
        }
        break; }
    case 5:
        g_page = PAGE_HOME;
        RebuildHomeView();
        g_homeStatus.clear();
        LOGI("覆盖层: 返回主界面");
        break;
    case 6:
        LOGI("覆盖层: 退出程序");
        g_running = false;
        PostQuitMessage(0);
        break;
    default: break;
    }
}
// ==================== ★ 第 135 轮：覆盖层考卷 ====================
//   覆盖层是"暂停菜单"：既要保证**真的暂停**（ShouldPauseGame），又要保证**动作与快捷键同源**
//   （DoSaveStateToSlot 一份实现、槽位循环 NextStateSlot 一份实现）。这两条最容易在改代码时悄悄分叉。
static int RunOverlayExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };
    // ---- 1. 暂停语义 ----
    chk("O1 覆盖层暂停", ShouldPauseGame(PAGE_OVERLAY) ? 1 : 0, 1);
    chk("O2 主界面暂停", ShouldPauseGame(PAGE_HOME) ? 1 : 0, 1);
    chk("O3 游戏中不暂停", ShouldPauseGame(PAGE_NONE) ? 1 : 0, 0);
    chk("O4 设置面板不暂停", ShouldPauseGame(PAGE_SETTINGS) ? 1 : 0, 0);
    // ---- 2. 行表 ----
    const int n = BuildOverlayRows();
    chk("O5 行数", n, 7);
    int noName = 0;
    for (int i = 0; i < n; i++) if (!g_overlayRows[i].name || !g_overlayRows[i].name[0]) noName++;
    chk("O6 每行都有名字", noName, 0);
    chk("O7 返回主界面是危险项", g_overlayRows[5].danger ? 1 : 0, 1);
    chk("O8 退出程序是危险项", g_overlayRows[6].danger ? 1 : 0, 1);
    chk("O9 存档行带槽号", strstr(g_overlayRows[1].value, "槽") ? 1 : 0, 1);
    // ---- 3. 槽位循环（快捷键/菜单同源）----
    chk("O10 槽 1→2", NextStateSlot(1), 2);
    chk("O11 槽 5→1（回绕）", NextStateSlot(5), 1);
    chk("O12 槽 0→1（异常输入）", NextStateSlot(0), 1);
    // ---- 4. 动作真的改状态（不测会退出的那两项）----
    g_page = PAGE_OVERLAY;
    OverlayActivate(0);
    chk("O13 继续游戏 ⇒ 关页", (long long)g_page, (long long)PAGE_NONE);
    g_stateSlot = 2;
    OverlayActivate(3);
    chk("O14 切换槽 ⇒ 3", g_stateSlot, 3);
    g_page = PAGE_OVERLAY;
    OverlayActivate(5);
    chk("O15 返回主界面 ⇒ PAGE_HOME", (long long)g_page, (long long)PAGE_HOME);
    g_page = PAGE_NONE;                       // 复原，别影响后面的用例
    g_stateSlot = 1;
    LOGI("覆盖层考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("覆盖层考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
// ==================== ★ 第 136 轮：快捷键表考卷 ====================
//   快捷键表最容易错的两处：① 默认键位与文档不一致（用户按了没反应）② 改键后撞车（两个动作抢一个键）。
//   前者的判据是"表里的默认 VK 就是文档写的那个"，后者靠 OccupiedBy/Bind 的拒绝语义。
// ==================== ★ 第 137 轮：倒带考卷 ====================
//   倒带的正确性全在环形缓冲：满了淘汰谁、连续倒带的顺序、字节预算、单份超预算怎么处理。
//   这些都拿小假数据直接断言 —— 真跑一个 5MB 的快照去测淘汰规律既慢又看不出边界。
// ==================== ★ 第 138 轮：音频考卷 ====================
//   音频这条链路最容易"听着像对的"就放过：音量算错 1%、重采样偏半拍、WAV 头长度字段写错，
//   耳朵都听不出来，但导出文件是错的。所以全部按数值断言，WAV 头也解析回来比字段。
// R1799: RunReplayExam 已拆至 src/exams/core_cli_exams.cpp
// ==================== ★ 第 140 轮：手柄考卷 ====================
//   本机没有物理手柄，所以能自证的是三件事：① 动态加载不崩（找不到 DLL 也必须正常）
//   ② 映射/死区/斜向的逻辑逐条正确 ③ 映射表可改可禁用可持久化。
//   "真接上能用"这一条只能等有手柄的机器验 —— 报告里如实写明。
// ==================== ★ 第 142 轮：主题编辑器行表 ====================
//   行 = 8 个颜色字段 + 「恢复默认 / 保存 theme.json / 返回」
static int BuildThemeRows()
{
    for (int i = 0; i < TF_COUNT + 3; i++) g_themeRows[i] = ThemeRow();
    for (int i = 0; i < (int)TF_COUNT; i++) {
        const ThemeField f = (ThemeField)i;
        g_themeRows[i].name = ThemeFieldName(f);
        g_themeRows[i].rgb = ThemeFieldGet(g_theme, f);
        snprintf(g_themeRows[i].value, sizeof(g_themeRows[i].value), "#%s", ThemeHex(g_themeRows[i].rgb).c_str());
    }
    const int n = (int)TF_COUNT;
    g_themeRows[n + 0].name = "全部恢复默认";
    g_themeRows[n + 0].rgb = 0xFFFFFFFFu;
    g_themeRows[n + 1].name = "保存到 theme.json";
    g_themeRows[n + 1].rgb = 0xFFFFFFFFu;
    g_themeRows[n + 2].name = "返回设置";
    g_themeRows[n + 2].rgb = 0xFFFFFFFFu;
    return n + 3;
}
// ==================== ★ 第 141 轮：多语言考卷 ====================
//   "翻译"最容易出的两类问题：① 漏翻（英文界面里冒出中文）② 英文太长把 512px 画布撑爆。
//   前者靠"每条都必须有两个非空译文"断言；后者靠**字节预算**（超过就被判会溢出）。
// ==================== ★ 第 142 轮：主题编辑器考卷 ====================
//   改色最怕两件事：① 转着转着把颜色"转死"（纯黑/纯白再也调不回来）② 改坏了没法救。
//   所以断言集中在：色相旋转的守恒性、明度缩放不压死、以及"每个字段都能回默认 + 能整体重置 + 能存盘"。
// ==================== ★ 第 143 轮：内存考卷 ====================
//   "内存占用尽可能小"这条要求要能验收，先得能说清"占了多少、占在哪"。
//   这轮断言三类东西：格式化（人读的字符串别算错）、记账（子系统加总要对）、取数（进程级的数不能编）。
// ==================== ★ 第 143 轮：内存记账（真实用量，不估）====================
//   每一项都问模块自己要数：核画面尺寸 × 屏数、倒带环 Bytes()、录像状态长度、金手指库条目数。
static MemBudget BuildMemBudget()
{
    MemBudget b;
    if (g_core) {
        const size_t fb = (size_t)g_core->ScreenWidth() * g_core->ScreenHeight() * 2 * g_core->ScreenCount();
        char note[96];
        snprintf(note, sizeof(note), "%dx%d x %d 屏 x2B", g_core->ScreenWidth(), g_core->ScreenHeight(), g_core->ScreenCount());
        b.Add("帧缓冲", fb, note);
    }
    {
        char note[96];
        snprintf(note, sizeof(note), "%s / %d 份 / 上限 %zuMB",
                 g_rewind.Enabled() ? "已启用" : "关闭", g_rewind.Count(), g_rewind.MaxBytes() / 1024 / 1024);
        b.Add("倒带环", g_rewind.Bytes(), note);
    }
    if (CheatGame* cg = CurCheatGame()) {
        size_t est = cg->items.size() * 96;      // 条目名 + 码行的粗略估计（注：估算，不是精确值）
        char note[96];
        snprintf(note, sizeof(note), "%d 条目（估算）", (int)cg->items.size());
        b.Add("金手指表", est, note);
    }
    return b;
}
static void PrintMemReport()
{
    const MemProcessInfo pi = MemGetProcessInfo();
    const MemBudget b = BuildMemBudget();
    const std::string rep = b.Report(pi);
    printf("%s", rep.c_str());
    // 日志里逐行打（grep 友好）
    const char* p = rep.c_str();
    while (*p) {
        const char* e = strchr(p, '\n');
        const size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n) LOGI("内存: %.*s", (int)n, p);
        if (!e) break;
        p = e + 1;
    }
}
// R1778: RunInput2PExam..RunZipExam 已拆至 src/exams/jvm_and_input_exams.cpp

// ==================== ★ 第 132 轮：内测自检（--selfcheck）====================
//   为什么需要它：内测时用户手里只有一个 exe，"出问题先发个自检结果"比"描述现象"有用得多。
//   这里只跑**不需要 ROM**的考卷（打包目录里不会有商业卡带），逐项给 PASS/FAIL 与耗时，
//   最后一行是 `自检结论: PASS n / FAIL m`，可以直接贴给我。
// ★ 第 165 轮：自检里把 class 与 zip 合成一行（两者都是 J2ME 装载链的一环）
static int RunClassAndZipExam()
{
    const int a = RunClassExam();
    const int b = RunZipExam();
    return (a == 0 && b == 0) ? 0 : 1;
}
static int RunSelfCheck()
{
    SetConsoleOutputCP(CP_UTF8);
    struct Item { const char* name; int (*fn)(); };
    // ★ 第 165 轮：把 R145–R162 新增的核与子系统也纳进自检 ——
    //   内测用户手里只有一个 exe，"自检全绿"是他们能自己确认的唯一信号，
    //   所以**新写的东西必须能被自检覆盖**，否则等于没交付。
    const Item items[] = {
        { "显示设置（缩放/滤波/扫描线 56 项）", RunDisplayExam },
        { "帧统计口径（21 项）",                 RunStatsExam },
        { "SFC 视频（PPU 特效 12 项）",           RunSfcVideoExam },
        { "SFC HDMA（9 项）",                    RunSfcHdmaExam },
        { "SFC 中断定时（9 项）",                 RunSfcIrqExam },
        { "SPC700 指令（12 项）",                 RunSpcExam },
        { "主题编辑器（18 项）",                 RunThemeExam },
        { "音频（音量/重采样/WAV 37 项）",         RunAudioExam },
        { "class 解析 / JAR（44 项）",             RunClassAndZipExam },
        { "JVM 解释器（65 项）",                  RunJvmExam },
        { "N64 MIPS III（19 项）",                RunN64Exam },
    { "J2ME RecordStore（11 项）",          RunRmsExam },
        { "DOS 8086（16 项）",                    RunDosExam },
        { "快捷键表（40 项）",                   RunKeymapExam },
    };
    int pass = 0, fail = 0;
    printf("=== HMDS 自检（不需要 ROM）===\n");
    printf("构建: %s %s\n核: nds/gba/gb/nes/md/pce/wsc/sfc/n64/dos/ss/cps1/sms + java(J2ME) + MIDP\n\n", __DATE__, __TIME__);
    for (const Item& it : items) {
        const int rc = it.fn();
        const bool ok = (rc == 0);
        if (ok) pass++; else fail++;
        printf("  [%s] %s\n", ok ? "通过" : "失败", it.name);
        fflush(stdout);
    }
    printf("\n自检结论: PASS %d / FAIL %d\n", pass, fail);
    printf("提示：详细日志在同目录 emu_log.txt；如需把材料发回，运行 `hmds.exe --export-log out.zip`。\n");
    LOGI("自检结论: PASS %d / FAIL %d", pass, fail);
    return fail == 0 ? 0 : 1;
}
static void DrawLibrary(HDC dc, int width, int height, const Theme& theme, int previousHover = -1)
{
    const HomeLayout layout(HomeLayout::Width(width,height));
    HomeState hs;
    hs.th = &theme;
    hs.tab = g_homeTab;
    hs.query = g_homeQuery.c_str();
    hs.searching = g_homeSearchMode;
    hs.sel = g_homeSel;
    hs.top = layout.PageStart(hs.sel);
    hs.artEnabled = g_artEnabled;
    hs.matches = (int)g_homeView.size();
    hs.rowCount = BuildHomeRows(hs.top,layout.Capacity());
    hs.rows = g_homeRows;
    hs.hover = g_homeHover;
    hs.previousHover = previousHover;
    hs.sort = g_homeSort;
    hs.platform = g_homeCore.c_str();
    hs.totalGames = g_lib.Size();
    hs.tabCounts[0] = g_homeCounts[0];
    hs.tabCounts[1] = g_homeCounts[1];
    hs.tabCounts[2] = g_homeCounts[2];
    hs.status = g_homeStatus.c_str();
    if (g_quickOpen) {
        BuildSettingsRows();
        hs.settings = true;
        hs.group = g_quickGroup;
        hs.option = g_quickSel;
        for (int i=0; i<HomeLayout::settingRows; ++i) hs.options[i]=&g_setRows[LibrarySetting(i)];
    }
    hs.tagOpen = g_tagOpen;
    if (g_tagOpen && hs.sel>=0 && hs.sel<hs.matches) {
        hs.tagSel = g_tagSel;
        hs.tagTitle = g_tagTitle.c_str();
        const auto& pt = GameLibrary::PresetTags();
        hs.tagCount = (std::min)(10,(int)pt.size());
        const auto& curTags = g_lib.Entries()[g_homeView[hs.sel]].tags;
        for (int ti=0; ti<hs.tagCount; ++ti) {
            hs.tagNames[ti] = pt[ti].c_str();
            hs.tagOn[ti] = GameLibrary::HasTag(curTags,pt[ti]);
        }
    }
    HomeDraw(dc,width,height,hs);
}
// 把"双屏画面 + 外壳"画进后缓冲（窗口路径与 --ui-sim 共用；不含上屏）
static void RenderBackBuffer()
{
    if (!g_backDC) UiInit();
    // ★ 第 142 轮：主题编辑器也是全屏页
    if (g_page == PAGE_THEME) {
        for (int i = 0; i < 512 * 768; i++) g_backBits[i] = 0;
        ThemeEditState ts;
        ts.th = &g_theme; ts.sel = g_themeSel;
        ts.rowCount = BuildThemeRows(); ts.rows = g_themeRows;
        ts.hint = g_themeHint.c_str();
        ThemeEditDraw(g_backDC, 512, 768, ts);
        return;
    }
    // ★ 第 134 轮：主界面是全屏页 —— 不画游戏画面，整块清黑后交给 HomeDraw
    if (g_page == PAGE_HOME) {
        for (int i = 0; i < 512 * 768; i++) g_backBits[i] = 0;
        DrawLibrary(g_backDC, 512, 768, g_theme);
        GdiFlush();
        return;
    }
    // ★ 第 227 轮：屏幕布局接线 —— 实时窗口、--ui-sim 与截图共用这一份画布组装。
    //   每帧只读一次 screenLayout（F3/设置改到一半也只影响下一帧，不会半帧新旧混用）。
    const int nScr = (g_core != nullptr) ? (g_core->ScreenCount() == 2 ? 2 : 1) : 0;
    int lrect[2][4];
    DisplayLayoutRects(nScr, g_disp.screenLayout, 512, 768, lrect);
    // ★ 第 323 轮：只有"存在不被任何屏覆盖的行"时才清画布（双屏铺满时覆盖全画布，清是浪费）
    {
        bool rowsCovered[768] = {false};
        bool needClear = false;
        for (int i = 0; i < nScr; i++) {
            if (lrect[i][2] <= 0 || lrect[i][3] <= 0) continue;
            int dst0[4] = {0, 0, 0, 0}; int k0 = 0;
            const int w0 = g_core ? g_core->ScreenWidth() : 0;
            const int h0 = g_core ? g_core->ScreenHeight() : 0;
            if (w0 <= 0 || h0 <= 0) { needClear = true; break; }
            DisplayPlaceScreen(w0, h0, lrect[i], dst0, &k0);
            for (int y = dst0[1]; y < dst0[1] + dst0[3] && y < 768; y++) if (y >= 0) rowsCovered[y] = true;
        }
        for (int y = 0; y < 768 && !needClear; y++) if (!rowsCovered[y]) needClear = true;
        if (needClear) memset(g_backBits, 0, sizeof(u32) * 512 * 768);
    }
    for (int i = 0; i < nScr; i++) {
        if (lrect[i][2] <= 0 || lrect[i][3] <= 0) continue;
        const int W = g_core ? g_core->ScreenWidth() : 0, H = g_core ? g_core->ScreenHeight() : 0;
        const u16* src = g_core ? g_core->GetScreen(i) : nullptr;
        if (!src || W <= 0 || H <= 0) continue;
        PlaceScreenRegion(g_backBits, 512, lrect[i], src, W, H);
    }
    // ---- 外壳叠加（与本工程 --ui-shot 是同一份 ShellDraw）----
    ShellState st;
    st.th = &g_theme; st.page = g_page; st.panelT = g_panelT; st.sel = g_sel;
    // ★ 第 238 轮：status 原来是占位符 "ABCJ"（会画在顶栏/主界面底部，且与 HUD 抢位）；改成活动核名。
    static std::string barStatus;
    barStatus = g_core ? (std::string("核 ") + g_core->CoreName()) : std::string();
    st.fps = g_fps; st.status = barStatus.c_str(); st.showHelp = (g_page == PAGE_NONE);
    // ★ 第 127 轮：数据驱动的设置行 + 帧统计（HUD 用）
    if (g_setRowCount == 0) BuildSettingsRows();
    st.setRows = g_setRows; st.setCount = g_setRowCount; st.setTop = g_setTop;   // ★ 第 241 轮
    st.setQuery = g_setQuery.c_str();                                            // ★ 第 251 轮
    st.emuMs = g_emuMs; st.dropFrames = g_dropFrames;
    if (CheatGame* cg = CurCheatGame()) {
        st.cheatCount = (int)g_cheatView.size();
                    // ★ 第 296 轮：录像状态（比输入可视化优先，录着的时候用户最关心它）
            if (!g_recordPath.empty()) {
                static std::string recLine;
                recLine = RecordStatusText(g_recordSeconds, g_recordBytes, g_recordSegment);
                std::string why;
                if (RecordShouldSplit(0, g_recordBytes, g_recordSeconds, g_recordPlan, &why)) {
                    recLine += " · " + why + "（自动分卷）";
                    LOGI("录像: %s ⇒ 收卷并开第 %d 卷", why.c_str(), g_recordSegment + 1);
                    const std::string next = RecordSegmentPath(g_recordPath, g_recordSegment + 1);
                    g_recordSegment++;
                    g_recordSeconds = 0.0;
                    g_recordBytes = 0;
                    g_recordPath = next;
                }
                st.status = recLine.c_str();
            }
            // ★ 第 290 轮：输入可视化信息（放在状态行，主界面/覆盖层都能看到）
            {
                static std::string viz;
                if (g_inputViz) {
                    char vb[192];
                    if (g_inputVizX < 0) snprintf(vb, sizeof(vb), "输入可视化: 移动鼠标试试");
                    else if (!g_inputVizInfo.inCanvas)
                        snprintf(vb, sizeof(vb), "输入可视化: 客户区(%d,%d) 在画布外", g_inputVizX, g_inputVizY);
                    else if (g_inputVizInfo.screen < 0)
                        snprintf(vb, sizeof(vb), "输入可视化: 画布(%d,%d) 不在任何屏幕上",
                                 g_inputVizInfo.cx, g_inputVizInfo.cy);
                    else
                        snprintf(vb, sizeof(vb), "输入可视化: 画布(%d,%d) → 屏%d (%d,%d)",
                                 g_inputVizInfo.cx, g_inputVizInfo.cy, g_inputVizInfo.screen,
                                 g_inputVizInfo.sx, g_inputVizInfo.sy);
                    viz = vb;
                    st.status = viz.c_str();
                }
            }
st.cheatConflicts = CheatEnabledConflicts(*cg);   // ★ 第 252 轮
            // ★ 第 291 轮：槽位面板数据
            {
                static std::vector<SlotInfo> slots;
                static std::vector<std::string> lines;
                static std::string si;
                slots = ScanAllSlots();
                lines.clear();
                int used = 0;
                for (const SlotInfo& it : slots) {
                    lines.push_back(SlotLine(it, it.index == g_slotPanelSel));
                    if (it.exists) used++;
                }
                st.slotCount = (int)lines.size();
                for (int i = 0; i < st.slotCount && i < 8; i++) st.slotLines[i] = lines[i].c_str();
                char ib[160];
                snprintf(ib, sizeof(ib), "即时存档槽  已用 %d/%d  ·  ROM: %s",
                         used, kStateSlots, g_curRomPath.empty() ? "(未载入)" : g_curRomPath.c_str());
                si = ib;
                st.slotInfo = si.c_str();
            }
            // ★ 第 283 轮：日志查看器数据
            {
                const int rn = LogRingSize();
                const int vis = 24;
                int base = rn - 1 - g_logViewSel;          // 选中行的绝对下标
                int top = base - vis + 1;                  // 让选中行落在窗口底部
                if (top < 0) top = 0;
                if (top > rn - vis) { top = rn - vis; if (top < 0) top = 0; }
                st.logTop = top;
                st.logLineCount = (rn - top < vis) ? (rn - top) : vis;
                for (int i = 0; i < st.logLineCount; i++) st.logLines[i] = LogRingLine(top + i);
                static std::string li;
                char buf[128];
                snprintf(buf, sizeof(buf), "共 %d 行 · 显示 %d-%d · 选中倒序第 %d 行",
                         rn, top + 1, top + st.logLineCount, g_logViewSel + 1);
                li = buf;
                st.logInfo = li.c_str();
            }
            // ★ 第 278 轮：编辑态 / 冲突提示 / 反馈
            st.cheatEditing = g_cheatEditMode != 0;
            st.cheatEditWhat = (g_cheatEditMode == 1) ? "改名" : "改码";
            {
                static std::string editLine;
                if (g_cheatEditMode != 0)
                    editLine = std::string(g_cheatEditMode == 1 ? "改名: " : "改码: ") + g_cheatEditBuf + "_";
                else
                    editLine.clear();
                st.cheatEditBuf = editLine.c_str();
                static std::string conf;
                conf = CheatConflictShort(*cg);
                st.cheatConflictShort = conf.c_str();
                st.cheatToast = g_cheatToast.c_str();
            }
            // ★ 第 277 轮：导入面板数据
            st.cheatImportOpen = g_cheatImportOpen;
            st.cheatImportCount = (int)g_cheatImportCands.size();
            st.cheatImportSel = g_cheatImportSel;
            st.cheatImportTop = g_cheatImportTop;
            for (int i = 0; i < 16 && i < (int)g_cheatImportCands.size(); i++) {
                st.cheatImportNames[i] = g_cheatImportLabel[i].c_str();
                st.cheatImportInfo[i] = g_cheatImportInfo[i].c_str();
                st.cheatImportDup[i] = g_cheatImportDup[i] != 0;
            }
        st.allTotal   = (int)cg->items.size();
        st.favTotal   = CheatFavorites(*cg);
        st.cheatSource = g_cheatSource;         // ★ 第 74 轮：表头如实标出条目来源
        st.cheatGameCode = g_cheatCode;
        st.cheatQuery = g_cheatQuery.c_str();       // ★ 第 131 轮：检索关键词
        st.cheatSearching = g_cheatSearchMode;
        st.viewMode   = g_cheatViewMode;
        st.sel = g_sel - g_cheatTop;
        for (int i = 0; i < 24; i++) {
            int k = g_cheatTop + i;
            int ix = (k < (int)g_cheatView.size()) ? g_cheatView[k] : -1;
            st.cheatNames[i] = (ix >= 0) ? cg->items[ix].name.c_str() : nullptr;
            st.cheatOn[i]    = (ix >= 0) ? cg->items[ix].enabled : false;
            st.cheatFav[i]   = (ix >= 0) ? cg->items[ix].favorite : false;
        }
    }
    ShellDraw(g_backDC, 512, 768, nullptr, st);
    // ★ 第 135 轮：覆盖层盖在最上层（不清黑 —— 玩家要看得见暂停的那一帧）
    if (g_page == PAGE_OVERLAY) {
        for (int i = 0; i < 512 * 768; i++) g_backBits[i] = (g_backBits[i] >> 1) & 0x7F7F7F;  // 折半 = 干净的压暗
        OverlayState os;
        os.th = &g_theme;
        os.dim = false;
        os.sel = g_overlaySel;
        os.rowCount = BuildOverlayRows();
        os.rows = g_overlayRows;
        os.title = T(S_PAUSED);
        {   // ★ 第 249 轮：覆盖层显示当前槽缩略图
            static std::string thumbPath;
            thumbPath = StateThumbPath(g_stateSlot);
            os.thumb = thumbPath.c_str();
        }
        {
            char b[160];
            const int ix = g_curRomPath.empty() ? -1 : g_lib.FindByPath(g_curRomPath);
            const char* title = (ix >= 0) ? g_lib.Entries()[ix].title.c_str()
                                          : (g_curRomPath.empty() ? "（未载入）" : g_curRomPath.c_str());
            snprintf(b, sizeof(b), "%s · %s · 槽 %d/%d", g_core ? g_core->CoreName() : "-", title,
                     g_stateSlot, kStateSlots);
            g_overlaySub = b;
            os.sub = g_overlaySub.c_str();
        }
        OverlayDraw(g_backDC, 512, 768, os);
    }
}
// ★ 第 227 轮：删掉了 g_top/g_bottom 暂存与 StageFrameToCanvas —— 布局接线后 RenderBackBuffer
//   直接从核的 GetScreen(i) 取像素（少一次每帧 196 KB 的拷贝，也少一份"暂存和实际不一致"的来源）。
// 把逻辑画布 512×768 缩放到窗口客户区（★ 第 126 轮：整数倍/铺满、最近邻/双线性、扫描线）
// ★ 第 236 轮：vsync —— GDI 没有真正的 swap interval，用 DwmFlush 等下一次桌面合成
// ★ 第 240 轮：应用内录屏开关（录的是输入 + 起始状态，文件很小）
static void ToggleRecording()
{
    if (!g_core) { LOGW("录像: 还没有活动核，无法录制"); return; }
    if (!g_replayRec.Recording()) {
        CreateDirectoryA("records", nullptr);
        std::string game = "game";
        if (!g_curRomPath.empty()) {
            const size_t sp = g_curRomPath.find_last_of("\\/");
            std::string base = (sp == std::string::npos) ? g_curRomPath : g_curRomPath.substr(sp + 1);
            const size_t dot = base.find_last_of('.');
            if (dot != std::string::npos) base = base.substr(0, dot);
            game = base;
            for (char& c : game)
                if (c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') c = '_';
        }
        SYSTEMTIME stt; GetLocalTime(&stt);
        char name[512];
        snprintf(name, sizeof(name), "records/%s_%04d%02d%02d_%02d%02d%02d.hmrec", game.c_str(),
                 stt.wYear, stt.wMonth, stt.wDay, stt.wHour, stt.wMinute, stt.wSecond);
        std::vector<u8> st;
        if (!g_core->SaveState(st) || st.empty()) { LOGW("录像: 起始状态保存失败，放弃录制"); return; }
        if (g_replayRec.Start(g_core->CoreName(), (uint32_t)g_core->SampleRate(),
                              g_core->ScreenWidth(), g_core->ScreenHeight(),
                              g_core->ScreenCount(), st)) {
            g_recordPath = name;
            LOGI("录像: 开始 → %s（Ctrl+F9 停止并保存）", name);
        } else {
            LOGW("录像: 启动失败");
        }
    } else {
        g_replayRec.Stop();
        if (g_replayRec.Save(g_recordPath.c_str()))
            LOGI("录像: 已保存 %u 帧 → %s", g_replayRec.Frames(), g_recordPath.c_str());
        else
            LOGW("录像: 保存失败 %s", g_recordPath.c_str());
        g_recordPath.clear();
    }
}
// ★ 第 424 轮：跳转目标位置的夹取（纯函数，考卷可断言；越界夹到 [0, total]）
long long ReplaySeekTarget(long long cur, long long delta, long long total)
{
    if (total < 0) total = 0;
    long long np = cur + delta;
    if (np < 0) np = 0;
    if (np > total) np = total;
    return np;
}
// ★ 第 242 轮：回放跳转 —— 从起始状态重跑 np 帧（不渲染），保证状态确定
static void ReplaySeek(long long delta)
{
    if (!g_playActive || !g_core) return;
    const long long total = (long long)g_play.Inputs().size();
    const long long np = ReplaySeekTarget((long long)g_playPos, delta, total);   // ★ 第 424 轮
    if (g_play.State().empty() || !g_core->LoadState(g_play.State())) { LOGW("回放: 跳转失败（读档失败）"); return; }
    g_rewind.Clear();
    InputState in;
    for (long long i = 0; i < np; i++) {
        const ReplayInput& ri = g_play.Inputs()[(size_t)i];
        in.keymask = ri.keymask; in.keymask2 = ri.keymask2;
        in.touching = (ri.touching != 0);
        in.touchX = ri.touchX; in.touchY = ri.touchY;
        g_core->SetInput(in);
        g_core->RunFrame();
    }
    g_playPos = (size_t)np;
    LOGI("回放: 跳转到 %lld/%lld", np, total);
}
static void VsyncWait()
{
    typedef HRESULT (WINAPI *PFN_DwmFlush)();
    static PFN_DwmFlush fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE h = LoadLibraryA("dwmapi.dll");
        if (h) fn = (PFN_DwmFlush)GetProcAddress(h, "DwmFlush");
    }
    if (fn) fn();
}
// ============================================================================
// NDS 全屏高清呈现（无面板时）
//   按所选 2× 至 6× 分配后缓冲，双屏最大 1536×2304，再按原比例缩放到窗口客户区。
//   面板/设置页仍走原 512×768 外壳路径；按 Tab 打开面板时自动回退，不影响旧 UI。
// ============================================================================
static HBITMAP g_hdBmp = nullptr;
static HDC     g_hdDC  = nullptr;
static u32*    g_hdBits = nullptr;
static int     g_hdW = 0, g_hdH = 0;

static bool EnsureHdSurface(int w, int h)
{
    if (g_hdBmp && g_hdW == w && g_hdH == h) return g_hdBits != nullptr;
    HDC sdc = GetDC(nullptr);
    BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP nb = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HDC ndc = CreateCompatibleDC(sdc);
    if (!nb || !ndc) {
        if (nb) DeleteObject(nb);
        if (ndc) DeleteDC(ndc);
        ReleaseDC(nullptr, sdc);
        return false;
    }
    SelectObject(ndc, nb);
    if (g_hdDC) DeleteDC(g_hdDC);
    if (g_hdBmp) DeleteObject(g_hdBmp);
    g_hdBmp = nb; g_hdDC = ndc; g_hdBits = (u32*)bits; g_hdW = w; g_hdH = h;
    ReleaseDC(nullptr, sdc);
    return true;
}

static void HdTextUtf8(HDC dc, int x, int y, int maxW, int boxH, const char* s,
                       uint32_t rgb, int px, int weight, int align)
{
    if (!s || !*s) return;
    int wn = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (wn <= 0) return;
    std::vector<wchar_t> w((size_t)wn + 1);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), wn + 1);
    HFONT f = CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                          OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                          L"Microsoft YaHei UI");
    HGDIOBJ of = SelectObject(dc, f);
    SetTextColor(dc, RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF));
    SetBkMode(dc, TRANSPARENT);
    UINT fmt = DT_SINGLELINE | DT_VCENTER;
    if (align == 1) fmt |= DT_CENTER; else if (align == 2) fmt |= DT_RIGHT;
    RECT rc = { x, y, maxW > 0 ? maxW : x + 600, y + boxH };
    DrawTextW(dc, w.data(), -1, &rc, fmt);
    SelectObject(dc, of);
    DeleteObject(f);
}

static bool RenderHdGameFrame()
{
    if (!HdNdsView()) return false;
    const int scale = g_disp.ndsHdScale;
    const int cw = 256 * scale;
    const int ch = 384 * scale;
    if (!EnsureHdSurface(cw, ch) || !g_hdBits) return false;
    // 上下双屏完整覆盖画布，6× 时每帧可省去约 13.5 MiB 的清零写入。
    if (g_disp.screenLayout != 0) memset(g_hdBits, 0, (size_t)cw * ch * sizeof(u32));

    int lrect[2][4];
    DisplayLayoutRects(2, g_disp.screenLayout, cw, ch, lrect);
    for (int i = 0; i < 2; ++i) {
        if (lrect[i][2] <= 0 || lrect[i][3] <= 0) continue;
        int sw = 0, sh = 0;
        const u16* src = NdsGetScreenHD(i, sw, sh);
        if (!src || sw != cw || sh != 192 * scale) return false;
        PlaceScreenRegion(g_hdBits, cw, lrect[i], src, sw, sh);
    }

    if (g_theme.showBar) {
        // R1910: 现代抗锯齿深空磨砂顶栏（与桌面游戏库视觉统一），并实时显示高清倍率与图块命中率。
        const int uiScale = scale > 3 ? scale : 3;
        const int barH = g_theme.barH * uiScale / 2;
        DrawHdTopBar(g_hdDC, cw, barH, uiScale, g_theme, g_theme.title.c_str(),
                     g_fps, g_dropFrames, scale, ndshd::PackSize(), ndshd::MatchedPixels());
    }
    return true;
}

static bool RenderRetroHdFrame()
{
    if (!HdRetroView()) return false;
    const bool psxHiRes = g_core && !strcmp(g_core->CoreName(), "psx") && yeng::GetPsxGpuScale() == 2;
    if (g_inTestMode && g_retroHdScale <= 1 && !psxHiRes) return false;
    int sw = 0, sh = 0;
    const uint16_t* src = GetRetroSourceFb(sw, sh);
    if (!src || sw <= 0 || sh <= 0) return false;
    static std::vector<uint16_t> s_shotUpBuf;
    const int effScale = (sw > 400 && g_retroHdScale > 2) ? 2 : g_retroHdScale;
    if (effScale > 1) {
        const int uw = sw * effScale;
        const int uh = sh * effScale;
        s_shotUpBuf.resize((size_t)uw * (size_t)uh);
        yhd::Upscale565(src, sw, sh, effScale, s_shotUpBuf.data());
        src = s_shotUpBuf.data();
        sw = uw;
        sh = uh;
    }
    if (!EnsureHdSurface(sw, sh) || !g_hdBits) return false;
    DisplayConfig exact = g_disp;
    exact.mode = 0;
    exact.filter = 0;
    DisplayBlitRgb565Direct(g_hdBits, sw, sh, src, sw, sh, exact, 0);
    return true;
}

static CanvasFrame RenderCanvasFrame()
{
    if (RenderHdGameFrame()) return {g_hdBits, g_hdW, g_hdH, true};
    if (RenderRetroHdFrame()) return {g_hdBits, g_hdW, g_hdH, true};
    RenderBackBuffer();
    return {g_backBits, 512, 768, false};
}

static void PresentScreens(HWND hwnd, float dtMs, const CanvasFrame& frame)
{
    RECT rc = {};
    GetClientRect(hwnd, &rc);
    const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) { (void)dtMs; return; }
    // 客户区尺寸变了就重建呈现用 DIB（窗口可自由缩放）
    static HBITMAP pBmp = nullptr;
    static HDC     pDC  = nullptr;
    static u32*    pBits = nullptr;
    static int     pW = 0, pH = 0;
    if (!pDC || cw != pW || ch != pH) {
        HDC sdc = GetDC(nullptr);
        BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = cw;
        bi.bmiHeader.biHeight = -ch;                 // 自上而下
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP nb = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HDC ndc = CreateCompatibleDC(sdc);
        if (nb && ndc) {
            g_homeDirty = true;
            g_presentDC = nullptr;
            if (pDC) DeleteDC(pDC);
            if (pBmp) DeleteObject(pBmp);
            SelectObject(ndc, nb);
            pBmp = nb; pDC = ndc; pBits = (u32*)bits; pW = cw; pH = ch;
        } else {
            if (nb) DeleteObject(nb);
            if (ndc) DeleteDC(ndc);
            ReleaseDC(nullptr, sdc);
            return;
        }
        ReleaseDC(nullptr, sdc);
    }
    if (pBits) {
        // 旋转/镜像仅走 512×768 外壳路径，高清帧直接按当前分辨率显示。
        const u32* canvas = frame.pixels;
        int canvasW = frame.width, canvasH = frame.height;
        if (g_page != PAGE_HOME && (g_disp.rotate || g_disp.mirror)) {
            static std::vector<u32> rotBuf;
            DisplayRotateSize(g_disp.rotate, 512, 768, &canvasW, &canvasH);
            rotBuf.resize((size_t)canvasW * canvasH);
            const int rot = ((g_disp.rotate % 4) + 4) % 4;
            for (int sy = 0; sy < 768; sy++) {
                for (int sx = 0; sx < 512; sx++) {
                    int X = sx, Y = sy;
                    switch (rot) {
                    case 1: X = 767 - sy; Y = sx;         break;   // 90°
                    case 2: X = 511 - sx; Y = 767 - sy;   break;   // 180°
                    case 3: X = sy;       Y = 511 - sx;   break;   // 270°
                    default: break;
                    }
                    if (g_disp.mirror) X = canvasW - 1 - X;
                    rotBuf[(size_t)Y * canvasW + X] = g_backBits[(size_t)sy * 512 + sx];
                }
            }
            canvas = rotBuf.data();
        }
        static const bool checkHome = getenv("HMDS_DESKTOP_CHECK") != nullptr;
        const bool steps = LibraryStepCheck();
        LONGLONG drawMicros = 0;
        if (g_page == PAGE_HOME) {
            // A static library needs neither redraws nor a full-window blit every frame.
            // WM_PAINT can copy the retained DIB when the window becomes visible again.
            static int hover = HomeNone;
            const bool retained = !g_homeDirty && g_presentDC == pDC;
            if (retained && hover == g_homeHover) return;
            if (!g_backDC) UiInit();
            LARGE_INTEGER begin{}, end{}, freq{};
            if (steps) QueryPerformanceCounter(&begin);
            DrawLibrary(pDC, cw, ch, g_theme, retained ? hover : -1);
            hover = g_homeHover;
            GdiFlush();
            g_homeDirty = false;
            if (steps) {
                QueryPerformanceCounter(&end);
                QueryPerformanceFrequency(&freq);
                drawMicros = (end.QuadPart - begin.QuadPart)*1000000/freq.QuadPart;
            }
        } else {
            g_homeDirty = true;
            g_homeHover = HomeNone;
            if (g_page == PAGE_NONE && HdRetroView()) {
                int sw = 0, sh = 0;
                const uint16_t* src = GetRetroSourceFb(sw, sh);
                if (src && sw > 0 && sh > 0) {
                    static std::vector<uint16_t> s_retroUpBuf;
                    const int effScale = (sw > 400 && g_retroHdScale > 2) ? 2 : g_retroHdScale;
                    if (effScale > 1) {
                        const int uw = sw * effScale;
                        const int uh = sh * effScale;
                        s_retroUpBuf.resize((size_t)uw * (size_t)uh);
                        yhd::Upscale565(src, sw, sh, effScale, s_retroUpBuf.data());
                        src = s_retroUpBuf.data();
                        sw = uw;
                        sh = uh;
                    }
                    const bool isHiRes = (effScale > 1) ||
                                         (g_core && !strcmp(g_core->CoreName(), "psx") && yeng::GetPsxGpuScale() == 2);
                    const DisplayConfig retroCfg = HdRetroDisplayCfg(sw, sh, cw, ch, isHiRes);
                    DisplayBlitRgb565Direct(pBits, cw, ch, src, sw, sh, retroCfg, 0);
                } else {
                    memset(pBits, 0, (size_t)cw * (size_t)ch * sizeof(u32));
                }
            } else if (canvas && canvasW > 0 && canvasH > 0) {
                DisplayBlit(canvas, canvasW, canvasH, pBits, cw, ch, frame.hd ? HdDisplayCfg(cw, ch) : g_disp);
            } else {
                memset(pBits, 0, (size_t)cw * (size_t)ch * sizeof(u32));
            }
            if (!g_osdMsg.empty() && GetTickCount64() < g_osdUntilTick) {
                const int pillW = (cw > 320) ? 276 : (cw - 24);
                if (pillW > 60) {
                    RECT prc = { 12, 12, 12 + pillW, 42 };
                    HBRUSH br = CreateSolidBrush(RGB(14, 20, 30));
                    FillRect(pDC, &prc, br);
                    DeleteObject(br);
                    HdTextUtf8(pDC, 22, 12, 12 + pillW - 10, 30, g_osdMsg.c_str(), 0x00F2F6FCu, 15, FW_SEMIBOLD, 0);
                    GdiFlush();
                }
            }
        }
        // The real client buffer after scaling, even if DWM suppresses PrintWindow.
        if (checkHome) {
            static bool homeCaptured = false, gameCaptured = false;
            const bool home = g_page == PAGE_HOME;
            bool& captured = home ? homeCaptured : gameCaptured;
            if ((!captured || (steps && home)) && (home || (g_core && g_page == PAGE_NONE))) {
                captured = SaveBmp32(home ? "client-home.bmp" : "client-play.bmp",
                                     (const u8*)pBits, cw, ch, true);
                if (steps && home && captured) {
                    LOGI("home-check tab=%d count=%d sel=%d top=%d hd=%d search=%d tags=%d settings=%d sort=%d group=%d scale=%d lang=%d hover=%d draw_us=%lld",
                         g_homeTab, (int)g_homeView.size(), g_homeSel, CurrentLibraryLayout().PageStart(g_homeSel),
                         (int)g_artEnabled, (int)g_homeSearchMode, (int)g_tagOpen, (int)g_quickOpen, g_homeSort,
                         g_quickGroup, g_disp.ndsHdScale, (int)I18nLang(), g_homeHover, drawMicros);
                }
            }
        }
        g_presentDC = pDC;
        HDC wdc = GetDC(hwnd);
        BitBlt(wdc, 0, 0, cw, ch, pDC, 0, 0, SRCCOPY);
        ReleaseDC(hwnd, wdc);
    }
    (void)dtMs;
}
// ============================ 主流程 ============================
// ==================== ★ 第 61 轮：Win32 waveOut 音频输出 ====================
// 由主循环每帧调用 AudioFeed()：把 `NDS::spuOut`（32768 Hz 立体声环形缓冲）喂给 4 个双缓冲块。
// 仅在**窗口（GUI）路径**启用；`--test` 路径不出声（可用 `--wav` 导出）。`--noaudio` 可关闭。
HWAVEOUT g_hwo = nullptr;
static WAVEHDR  g_wh[4];
static short    g_abuf[4][1024 * 2];
static int      g_audioFed = 0;
bool AudioInit()
{
    WAVEFORMATEX wf = {};
    wf.wFormatTag      = WAVE_FORMAT_PCM;
    wf.nChannels       = 2;
    wf.nSamplesPerSec  = (DWORD)g_audioCfg.outRate;   // ★ 第 138 轮：统一输出率（不是核的采样率）
    wf.wBitsPerSample  = 16;
    wf.nBlockAlign     = 4;
    wf.nAvgBytesPerSec = (DWORD)g_audioCfg.outRate * 4;
    if (waveOutOpen(&g_hwo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        LOGW("音频: waveOutOpen 失败 ⇒ 本次运行静音");
        g_hwo = nullptr;
        return false;
    }
    for (int i = 0; i < 4; i++) {
        memset(&g_wh[i], 0, sizeof(WAVEHDR));
        g_wh[i].lpData = (LPSTR)g_abuf[i];
        g_wh[i].dwBufferLength = sizeof(g_abuf[i]);
        g_wh[i].dwFlags = WHDR_DONE;                       // 初始视为空闲
        waveOutPrepareHeader(g_hwo, &g_wh[i], sizeof(WAVEHDR));
    }
    LOGI("音频: waveOut 已启动 %d Hz 16bit 立体声（4×1024 帧双缓冲；%s）",
         g_audioCfg.outRate, g_audioCfg.Describe().c_str());
    return true;
}
void AudioFeed()
{
    if (!g_hwo || !g_core) return;
    static short tmp[2048 * 2];
    for (int i = 0; i < 4; i++) {
        if (!(g_wh[i].dwFlags & WHDR_DONE)) continue;       // 该块仍在播放
        // ★ 第 138 轮：核原生率 → **统一输出率**（线性重采样），再施加软件音量/静音。
        //   这样 waveOut 的设备格式不再随换游戏改变，WAV 导出也能与播放走同一条链路。
        const int take = g_core->PopAudio(tmp, 2048);
        int n = 0;
        if (take > 0) {
            n = AudioResample(tmp, take, g_audioRate, g_audioCfg.outRate, g_abuf[i], 1024);
            AudioApplyVolume(g_abuf[i], n, g_audioCfg);
            // ★ 第 243 轮：音视频偏移。正 = 音频延后（环形延迟线），负 = 开头丢 N ms（相当于音频提前）
            {
                static std::vector<short> avLine;
                static size_t avPos = 0;
                static int avFrames = -1;
                static long long avSkip = 0;
                const int rate = g_audioCfg.outRate;
                const int want = (g_disp.avOffsetMs > 0) ? (rate * g_disp.avOffsetMs / 1000) : 0;
                if (want != avFrames) { avLine.assign((size_t)want * 2, 0); avPos = 0; avFrames = want; }
                if (want > 0 && n > 0) {
                    for (int k = 0; k < n; k++) {
                        const short l = g_abuf[i][k * 2], r = g_abuf[i][k * 2 + 1];
                        g_abuf[i][k * 2] = avLine[avPos * 2];
                        g_abuf[i][k * 2 + 1] = avLine[avPos * 2 + 1];
                        avLine[avPos * 2] = l; avLine[avPos * 2 + 1] = r;
                        avPos = (avPos + 1) % (size_t)avFrames;
                    }
                } else if (g_disp.avOffsetMs < 0 && n > 0) {
                    if (avSkip <= 0) avSkip = (long long)rate * (-g_disp.avOffsetMs) / 1000;
                    const int drop = (int)((avSkip < n) ? avSkip : n);
                    for (int k = 0; k + drop < n; k++) {
                        g_abuf[i][k * 2] = g_abuf[i][(k + drop) * 2];
                        g_abuf[i][k * 2 + 1] = g_abuf[i][(k + drop) * 2 + 1];
                    }
                    for (int k = n - drop; k < n; k++) { g_abuf[i][k * 2] = 0; g_abuf[i][k * 2 + 1] = 0; }
                    avSkip -= drop;
                }
            }
        }
        if (n < 0) n = 0;
        for (int k = n; k < 1024; k++) { g_abuf[i][k * 2] = 0; g_abuf[i][k * 2 + 1] = 0; }   // 补齐静音
        g_wh[i].dwFlags &= ~WHDR_DONE;
        g_wh[i].dwBufferLength = (DWORD)(sizeof(short) * 2 * 1024);
        waveOutWrite(g_hwo, &g_wh[i], sizeof(WAVEHDR));
        g_audioFed++;
    }
}
static void AudioShutdown()
{
    if (!g_hwo) return;
    waveOutReset(g_hwo);
    for (int i = 0; i < 4; i++) waveOutUnprepareHeader(g_hwo, &g_wh[i], sizeof(WAVEHDR));
    waveOutClose(g_hwo);
    g_hwo = nullptr;
    LOGI("音频: 已关闭（共喂入 %d 块）", g_audioFed);
}
// ============================================================================
// ★ 第 65 轮：--ui-shot 离屏渲染外壳 → BMP（**无需真实窗口**即可验收 UI）
//   动机：本工程是控制台+Win32 混用；UI 改动若只能靠"人眼看窗口"验收，就无法自动化回归。
//   做法：内存 DC + `CreateDIBSection`（32bpp，正高度 = 自下而上，与 BMP 文件行序一致）
//        → 直接调用**与窗口路径同一份** `ShellDraw()` → 原样落盘。
//   注意：32bpp DIB 的字节序就是 BMP 的 BGRA ⇒ 无需逐像素转换。
// ============================================================================
bool SaveBmp32(const char* path, const u8* bgra, int W, int H, bool topDown)
{
    const u32 dataSz = (u32)W * H * 4;
    std::vector<u8> bmp(54 + dataSz);
    u8* h = bmp.data();
    h[0] = 'B'; h[1] = 'M';
    u32 fsz = 54 + dataSz; memcpy(h + 2, &fsz, 4);
    u32 off = 54;          memcpy(h + 10, &off, 4);
    u32 dib = 40;          memcpy(h + 14, &dib, 4);
    int ww = W, hh = topDown ? -H : H;    // ★ 负高度 = 自上而下（后缓冲 DIB 就是该布局）
    memcpy(h + 18, &ww, 4); memcpy(h + 22, &hh, 4);
    u16 planes = 1, bpp = 32;
    memcpy(h + 26, &planes, 2); memcpy(h + 28, &bpp, 2);
    u32 csz = dataSz;      memcpy(h + 34, &csz, 4);
    memcpy(h + 54, bgra, dataSz);
    // ★ 第 130 轮修正：这里原来是裸 `fopen`（ANSI）——路径含中文时**必然写不出来**
    //   （仓库根就是中文目录，所以"截图/缩略图保存失败"一直是真问题，日志里只看到 [ERR]）。
    //   改用工程里已有的 FileOpenUTF8（内部转宽字符 + _wfopen）。
    FILE* f = FileOpenUTF8(path, "wb");
    if (!f) return false;
    fwrite(bmp.data(), 1, bmp.size(), f); fclose(f);
    return true;
}
// 渲染一页外壳到 BMP；frame = 256×384 RGB565 双屏缓冲（可为 nullptr ⇒ 只画外壳）
static bool UiShotPage(const char* path, const Theme& th, const u16* frame,
                       ShellPage page, float panelT, int sel,
                       int cheatCount, const char* const* names, const uint8_t* on, float fps)
{
    const int W = 512, H = 768;
    HDC sdc = GetDC(nullptr);
    BITMAPINFO bmi; memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = W;
    bmi.bmiHeader.biHeight = H;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP hbm = CreateDIBSection(sdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (hbm && bits) {
        HDC mdc = CreateCompatibleDC(sdc);
        HGDIOBJ ob = SelectObject(mdc, hbm);
        RECT rc = { 0, 0, W, H };   // 主题底色铺底（与窗口路径的 Clear 行为一致）
        HBRUSH br = CreateSolidBrush(RGB((th.bg >> 16) & 0xFF, (th.bg >> 8) & 0xFF, th.bg & 0xFF));
        FillRect(mdc, &rc, br); DeleteObject(br);
        ShellState st;
        st.th = &th; st.page = page; st.panelT = panelT; st.sel = sel;
        st.cheatCount = cheatCount;
        st.cheatSource = g_cheatSource;         // ★ 第 74 轮
        st.cheatGameCode = g_cheatCode;
        st.cheatQuery = g_cheatQuery.c_str();       // ★ 第 131 轮
        st.cheatSearching = g_cheatSearchMode;
        for (int i = 0; i < 24; i++) {
            st.cheatNames[i] = (names && i < cheatCount) ? names[i] : nullptr;
            st.cheatOn[i]    = (on && i < cheatCount) ? (on[i] != 0) : false;
        }
        static std::string shotStatus = "核 NDS";
    st.fps = fps; st.status = shotStatus.c_str(); st.showHelp = (page == PAGE_NONE);
        // ★ 第 127 轮：设置行是数据驱动的，离屏渲染也必须走同一张表，
        //   否则 --ui-shot 拍出来的设置页是**空面板**（改完结构第一版就是这样）。
        st.setRows = g_setRows;
        st.setCount = BuildSettingsRows();
        st.setTop = g_setTop;
        st.setQuery = g_setQuery.c_str();
        ShellDraw(mdc, W, H, frame, st);
        GdiFlush();
        ok = SaveBmp32(path, (const u8*)bits, W, H);
        SelectObject(mdc, ob);
        DeleteDC(mdc);
    }
    if (hbm) DeleteObject(hbm);
    ReleaseDC(nullptr, sdc);
    return ok;
}
// ============================================================================
// ★ 第 99 轮：FileOpenUTF8 上移至 common.h（跨平台统一入口，核心共用）；
//   此处仅保留外壳用的 FileExistsUTF8（_wfopen 探测，Windows 专属路径无妨）。
bool FileExistsUTF8(const std::string& path)
{
    int len = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (len <= 0) return false;
    std::wstring w((size_t)len, 0);
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &w[0], len);
    FILE* f = _wfopen(w.c_str(), L"rb");
    if (!f) return false;
    fclose(f);
    return true;
}
// ★ 第 74 轮：金手指长期记忆库 ⇒ 面板（辅助）
//   合成游戏壳的标记名：库里来的条目挂在一个"没有 usrcheat.dat 也存在"的游戏上。
static const char* kMemSynthName = "记忆库（无 usrcheat.dat）";
// 让面板指向 `code` 这款游戏：已有 ⇒ 复用；dat 里有 ⇒ 解析；都没有 ⇒ 用记忆库合成壳。
// ★ 只对"来自 dat 且尚未解析"的下标调 SelectGame —— 合成壳再解析会把刚导入的条目清空。
static CheatGame* MemEnsureGame(CheatEngine& ce, const std::string& code)
{
    auto mark = [&](CheatGame* g) {
        g_cheatSource = (g->name == kMemSynthName) ? "记忆库" : "cheats.db";
        memcpy(g_cheatCode, g->code, 4); g_cheatCode[4] = 0;
    };
    const CheatGame* cur = ce.Cur();
    if (cur && !strncmp(cur->code, code.c_str(), 4)) {
        CheatGame* g = const_cast<CheatGame*>(cur);
        mark(g);
        return g;
    }
    int gi = ce.FindGame(code.c_str());
    if (gi >= 0 && gi != ce.curGame) {
        if (gi < (int)ce.gameOff.size()) {
            if (!ce.SelectGame(gi)) { LOGW("记忆库: 解析游戏 %s 失败（%s）", code.c_str(), ce.lastError.c_str()); return nullptr; }
        } else ce.curGame = gi;
        const CheatGame* g2 = ce.Cur();
        if (g2 && !strncmp(g2->code, code.c_str(), 4)) { mark(const_cast<CheatGame*>(g2)); return const_cast<CheatGame*>(g2); }
    }
    CheatGame ng;
    memcpy(ng.code, code.c_str(), 4);
    ng.name = kMemSynthName;
    ce.games.push_back(ng);
    ce.curGame = (int)ce.games.size() - 1;
    LOGI("记忆库: 面板无 %s ⇒ 用记忆库合成游戏壳（不依赖 usrcheat.dat）", code.c_str());
    mark(&ce.games[ce.curGame]);
    return &ce.games[ce.curGame];
}
// 一键导入：默认只送 VERIFIED（--mem-import-all 连候选一起送，用于首轮确认）。// ★ 必须在测试循环**之前**调用 —— 与第 63 轮"金手指必须在循环前载入"同一条铁律。
static void MemDoImport(MemLib& lib, const std::string& libPath, const std::string& gameCode,
                        bool importAll, std::vector<int>& sel)
{
    std::string lerr;
    if (!lib.Load(libPath, lerr)) { LOGW("记忆库: 导入前载入失败（%s）", lerr.c_str()); return; }
    CheatGame* g = MemEnsureGame(g_nds.cheat, gameCode);
    if (!g) return;
    sel.clear();
    for (int i : lib.ForGame(gameCode))
        if (importAll || lib.entries[i].verdict == "VERIFIED") sel.push_back(i);
    if (sel.empty()) {
        LOGW("记忆库: %s 没有%s条目可导入（库共 %zu 条）⇒ 先用 --mem-import-all 试跑，再 --mem-check 定级",
             gameCode.c_str(), importAll ? "" : "已验证的", lib.entries.size());
        return;
    }
    MemImportToPanel(lib, sel, *g, true, true, nullptr);
    LOGI("记忆库: 导入后面板共 %zu 条（原 %s）", g->items.size(), g->name.c_str());
}
// ============================================================================
// ★ 第 75 轮：GBA 核心 —— 夹具自检
//   夹具 ROM 只把**实测值**写进 IWRAM 结果表；期望值来自 tools/gbademo.py 现算的 expect 文件
//   ⇒ 判定基准与模拟器实现无关（两边一起错也不会自洽地全绿）。
// ============================================================================
// （GBA/GB/NES/MD 实例同 NDS 一并移至 core_api.cpp —— 第 96 轮）
// ★ 第 83 轮：GB 夹具自检（协议与 GBA 同构：WRAM 表 + 标记 + 期望表逐条比对）
// --gba-keyat <帧> <掩码>（最多 8 条，从该帧起生效）：夹具既要"某时刻无按键"（TKEY 读 0x3FF）
// 又要"按过一次"（KEYC），整程按住同一个键没法同时满足这两条。
int  gbaKeyAtFrame[8] = {}; u16 gbaKeyAtMask[8] = {}; int gbaKeyAtN = 0;
void GbaApplyKeys(int fr)
{
    if (!gbaKeyAtN) return;
    u16 m = 0;
    for (int k = 0; k < gbaKeyAtN; k++) if (fr >= gbaKeyAtFrame[k]) m = gbaKeyAtMask[k];
    g_gba.SetKeys(m);
}
std::string GbaFindRom()
{
    const char* cands[4] = { "gba/hmds-demo.gba", "rom/hmds-demo.gba", "hmds-demo.gba", "demo.gba" };
    for (int i = 0; i < 4; i++) if (FileExistsUTF8(cands[i])) { LOGI("GBA ROM: 自动找到（候选 #%d）%s", i + 1, cands[i]); return cands[i]; }
    return "";
}
// 返回进程退出码：0 = 全绿；2 = 有 FAIL；3 = 没跑成（夹具没完成 / 表为空）
// R1778: RunSfcCase..RunSpcDiffTest 已拆至 src/exams/sfc_core_exams.cpp

// ============================================================================
// ★ 第 123 轮：日志导出（--export-log <out.zip>）
//
// 用户要求："发生问题时可以导出给你，然后你修 bug"。所以导出包必须**自解释**：
//   log.txt      本次运行日志（emu_log.txt）
//   info.txt     系统/构建/命令行信息（我排障第一眼要看的）
//   theme.json   当前主题（UI 类问题必需）
//   summary.txt  关键统计（内存、帧数、核心、发出的命令）
// 用最小 ZIP（STORE，不压缩）实现，不引第三方库；CRC32 自己算。
// ============================================================================
static u32 Crc32(const u8* pc, size_t n, u32 crc = 0xFFFFFFFFu)
{
    static u32 tab[256];
    static bool init = false;
    if (!init) {
        for (u32 i = 0; i < 256; i++) {
            u32 c = i;
            for (int k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            tab[i] = c;
        }
        init = true;
    }
    for (size_t i = 0; i < n; i++) crc = tab[(crc ^ pc[i]) & 0xFF] ^ (crc >> 8);
    return crc;
}
static void ZipU16(std::vector<u8>& v, u16 x) { v.push_back((u8)x); v.push_back((u8)(x >> 8)); }
static void ZipU32(std::vector<u8>& v, u32 x) { for (int i = 0; i < 4; i++) v.push_back((u8)(x >> (8 * i))); }
static bool WriteStoreZip(const std::string& path, const std::vector<std::pair<std::string, std::string>>& files)
{
    struct E { std::string name; u32 crc, size, off; };
    std::vector<u8> out; std::vector<E> dir;
    for (auto& f : files) {
        E e; e.name = f.first; e.size = (u32)f.second.size();
        e.crc = Crc32((const u8*)f.second.data(), f.second.size()) ^ 0xFFFFFFFFu;
        e.off = (u32)out.size();
        ZipU32(out, 0x04034B50);        // local file header
        ZipU16(out, 20); ZipU16(out, 0); ZipU16(out, 0);   // ver, flags, method=store
        ZipU16(out, 0); ZipU16(out, 0);                      // time, date
        ZipU32(out, e.crc); ZipU32(out, e.size); ZipU32(out, e.size);
        ZipU16(out, (u16)e.name.size()); ZipU16(out, 0);
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), f.second.begin(), f.second.end());
        dir.push_back(e);
    }
    u32 cdStart = (u32)out.size();
    for (auto& e : dir) {
        ZipU32(out, 0x02014B50);
        ZipU16(out, 20); ZipU16(out, 20); ZipU16(out, 0); ZipU16(out, 0);
        ZipU16(out, 0); ZipU16(out, 0);
        ZipU32(out, e.crc); ZipU32(out, e.size); ZipU32(out, e.size);
        ZipU16(out, (u16)e.name.size()); ZipU16(out, 0); ZipU16(out, 0);
        ZipU16(out, 0); ZipU16(out, 0); ZipU32(out, 0);
        ZipU32(out, e.off);
        out.insert(out.end(), e.name.begin(), e.name.end());
    }
    u32 cdSize = (u32)out.size() - cdStart;
    ZipU32(out, 0x06054B50); ZipU16(out, 0); ZipU16(out, 0);
    ZipU16(out, (u16)dir.size()); ZipU16(out, (u16)dir.size());
    ZipU32(out, cdSize); ZipU32(out, cdStart); ZipU16(out, 0);
    FILE* f = FileOpenUTF8(path.c_str(), "wb");
    if (!f) return false;
    size_t n = fwrite(out.data(), 1, out.size(), f);
    fclose(f);
    return n == out.size();
}
std::string ReadWholeFile(const std::string& path, size_t maxBytes)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[8192];
    size_t total = 0;
    while (total < maxBytes) {
        size_t got = fread(buf, 1, sizeof(buf), f);
        if (!got) break;
        out.append(buf, got);
        total += got;
    }
    fclose(f);
    return out;
}
// ==================== ★ 第 496 轮：出包自校验 ====================
// --verify-package <目录>：把 MANIFEST.txt 当**真凭据**来用（用户在自己机器上也能复算）
//
// 为什么要有：MANIFEST.txt 从 R493 起就在包里了，但校验它的只有 Python 端（出包那一刻）。
// 用户拿到 zip 之后，唯一能证明「文件没被截断 / 没被换过」的凭证就是这份清单，
// 却没有任何工具让他自己复算 —— 凭证不能验，等于没有。
//
// 校验四件事（任一不过 → exit=2；参数错 → exit=1）：
//   ① 清单头部的版本 / 轮次 == 本程序的（防「包里的 exe 与清单不是同一版」）
//   ② 清单里的 hmds.exe sha256 == 实际复算值
//   ③ 清单列出的文件 与 实际文件 **双向**一致（不缺、不多）
//   ④ 每个文件大小 == 清单值
// R1799: Sha256*/RunVerifyPackage 已拆至 src/cli/diagnostics.cpp
// 导出日志包：返回 0 成功
// ==================== ★ 第 128 轮：崩溃兜底 ====================
//   目标：**崩了也要留下一份能发给我的东西**。用户的要求原话是"在发生问题时可以导出给你"，
//   但崩溃时人根本来不及点导出——所以这里做成"进程异常退出自动落盘"。
//   设计约束（崩溃处理里最忌花活）：
//     · 只用 CRT 的文件与 sprintf，不碰 std::string / 容器 / 日志系统（它们可能正是崩的那一方）；
//     · 先 SetUnhandledExceptionFilter(nullptr) 再写盘，避免"处理崩溃时又崩"无限递归；
//     · 用一个 Interlocked 门闩，保证只写一次。
static volatile LONG g_crashBusy = 0;
static int g_crashSignalNo = 0;
static char g_crashRom[600] = {0};
static char g_crashCore[32] = {0};
static void CrashSetContext(const char* rom, const char* core)
{
    if (rom)  { snprintf(g_crashRom, sizeof(g_crashRom), "%s", rom); }
    if (core) { snprintf(g_crashCore, sizeof(g_crashCore), "%s", core); }
}
// 崩溃现场落盘（只依赖 CRT 文件 API）
static void CrashDumpTo(const char* why, EXCEPTION_POINTERS* ep)
{
    CreateDirectoryA("crash", nullptr);
    FILE* f = fopen("crash/crash.txt", "wb");
    if (f) {
        SYSTEMTIME st; GetLocalTime(&st);
        fprintf(f, "=== HMDS 崩溃报告 ===\n");
        fprintf(f, "时间: %04d-%02d-%02d %02d:%02d:%02d\n",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        fprintf(f, "原因: %s\n", why ? why : "未知");
        fprintf(f, "核: %s\nROM: %s\n", g_crashCore[0] ? g_crashCore : "(未加载)", g_crashRom[0] ? g_crashRom : "(无)");
        fprintf(f, "已画帧: %lld  仿真均值: %.2fms 峰值: %.2fms 掉帧: %d\n",
                g_framesDrawn, g_framesDrawn > 0 ? g_emuUsSum / (double)g_framesDrawn / 1000.0 : 0.0,
                (double)g_emuMsMax, g_dropFrames);
        fprintf(f, "NDS 帧: %d\n", (int)g_nds.frameCount);
        fprintf(f, "显示: 模式=%d 滤波=%d 扫描线=%d%%\n", g_disp.mode, g_disp.filter, g_disp.scanline);
        if (ep && ep->ExceptionRecord) {
            EXCEPTION_RECORD* r = ep->ExceptionRecord;
            const char* name = "未知异常";
            switch (r->ExceptionCode) {
            case EXCEPTION_ACCESS_VIOLATION:      name = "EXCEPTION_ACCESS_VIOLATION（访问违例）"; break;
            case EXCEPTION_INT_DIVIDE_BY_ZERO:    name = "EXCEPTION_INT_DIVIDE_BY_ZERO（除零）"; break;
            case EXCEPTION_STACK_OVERFLOW:        name = "EXCEPTION_STACK_OVERFLOW（栈溢出）"; break;
            case EXCEPTION_ILLEGAL_INSTRUCTION:   name = "EXCEPTION_ILLEGAL_INSTRUCTION（非法指令）"; break;
            case EXCEPTION_PRIV_INSTRUCTION:      name = "EXCEPTION_PRIV_INSTRUCTION（特权指令）"; break;
            case EXCEPTION_IN_PAGE_ERROR:         name = "EXCEPTION_IN_PAGE_ERROR（缺页）"; break;
            default: break;
            }
            char mod[MAX_PATH] = {0};
            GetModuleFileNameA(nullptr, mod, MAX_PATH);
            fprintf(f, "异常码: 0x%08X  %s\n", (unsigned)r->ExceptionCode, name);
            fprintf(f, "异常地址: 0x%p\n", (void*)r->ExceptionAddress);
            if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
                static const char* kind[3] = { "读取", "写入", "执行" };
                unsigned i = (unsigned)r->ExceptionInformation[0];
                fprintf(f, "访问类型: %s  目标地址: 0x%p\n", i < 3 ? kind[i] : "?", (void*)r->ExceptionInformation[1]);
            }
            if (ep->ContextRecord) {
                CONTEXT* c = ep->ContextRecord;
                fprintf(f, "RIP=0x%016llX RSP=0x%016llX RBP=0x%016llX\n",
                        (unsigned long long)c->Rip, (unsigned long long)c->Rsp, (unsigned long long)c->Rbp);
                fprintf(f, "RAX=0x%016llX RBX=0x%016llX RCX=0x%016llX RDX=0x%016llX\n",
                        (unsigned long long)c->Rax, (unsigned long long)c->Rbx,
                        (unsigned long long)c->Rcx, (unsigned long long)c->Rdx);
                fprintf(f, "RSI=0x%016llX RDI=0x%016llX R8 =0x%016llX R9 =0x%016llX\n",
                        (unsigned long long)c->Rsi, (unsigned long long)c->Rdi,
                        (unsigned long long)c->R8, (unsigned long long)c->R9);
                // 栈回溯（浅层 16 帧）：只取返回值地址，够判断"崩在哪个模块附近"。
                // 用 VirtualQuery 先确认可读，不用 __try —— 崩溃处理里再触发一次异常最致命。
                const unsigned long long* sp = (const unsigned long long*)c->Rsp;
                if (sp) {
                    fprintf(f, "栈回溯（候选返回地址）:\n");
                    for (int i = 0; i < 16; i++) {
                        const void* addr = (const void*)(sp + i);
                        MEMORY_BASIC_INFORMATION mbi;
                        if (!VirtualQuery(addr, &mbi, sizeof(mbi))) break;
                        const char* base = (const char*)mbi.BaseAddress;
                        if ((const char*)(addr) + sizeof(unsigned long long) > base + mbi.RegionSize) break;
                        if (!(mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                             PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) break;
                        unsigned long long v = sp[i];
                        if (!v) continue;
                        fprintf(f, "  [%02d] 0x%016llX\n", i, v);
                    }
                }
            }
        }
        fprintf(f, "模块: ");
        { char mod[MAX_PATH] = {0}; GetModuleFileNameA(nullptr, mod, MAX_PATH); fprintf(f, "%s\n", mod); }
        fprintf(f, "\n提示: 同目录 emu_log_snapshot.txt 是崩溃瞬间的日志快照；\n"
                   "      把 crash/ 整个目录发回即可定位（配合 --export-log 还能带上一轮日志）。\n");
        fflush(f);
        fclose(f);
    }
    // 日志快照（用 CopyFileA，尽量不依赖堆）
    CopyFileA("emu_log.txt", "crash/emu_log_snapshot.txt", FALSE);
}
static LONG WINAPI CrashFilter(EXCEPTION_POINTERS* ep)
{
    if (InterlockedExchange(&g_crashBusy, 1) != 0) return EXCEPTION_EXECUTE_HANDLER;   // 防递归
    SetUnhandledExceptionFilter(nullptr);
    CrashDumpTo("未捕获的结构化异常", ep);
    return EXCEPTION_EXECUTE_HANDLER;
}
// ★ 向量化异常处理器（VEH）：**最先**被调用，能拿到完整的 EXCEPTION_POINTERS。
//   为什么必须有它：MinGW 的 CRT 会把访问违例转成 SIGSEGV 再走 signal，
//   结果是"报告里只有信号号，没有异常地址/寄存器/访问类型"——第一版就是这样，
//   拿到手也定位不了。VEH 里写完报告后返回 CONTINUE_SEARCH，让进程照常终止。
static LONG WINAPI CrashVeh(EXCEPTION_POINTERS* ep)
{
    if (!ep || !ep->ExceptionRecord) return EXCEPTION_CONTINUE_SEARCH;
    switch (ep->ExceptionRecord->ExceptionCode) {
    case EXCEPTION_ACCESS_VIOLATION:
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
    case EXCEPTION_STACK_OVERFLOW:
    case EXCEPTION_ILLEGAL_INSTRUCTION:
    case EXCEPTION_PRIV_INSTRUCTION:
    case EXCEPTION_IN_PAGE_ERROR:
        break;
    default:
        return EXCEPTION_CONTINUE_SEARCH;      // C++ throw(0xE06D7363) 等正常异常不记
    }
    if (InterlockedExchange(&g_crashBusy, 1) != 0) return EXCEPTION_CONTINUE_SEARCH;
    CrashDumpTo("未捕获的结构化异常（VEH）", ep);
    return EXCEPTION_CONTINUE_SEARCH;          // 继续交回系统：进程该终止就终止
}
static void CrashOnTerminate()
{
    if (InterlockedExchange(&g_crashBusy, 1) != 0) { abort(); }
    SetUnhandledExceptionFilter(nullptr);
    CrashDumpTo("C++ 未捕获异常（std::terminate）", nullptr);
    abort();
}
static void CrashOnSignal(int sig)
{
    if (InterlockedExchange(&g_crashBusy, 1) != 0) _exit(3);
    g_crashSignalNo = sig;
    char why[64];
    snprintf(why, sizeof(why), "信号 %d（signal 回调）", sig);
    CrashDumpTo(why, nullptr);
    _exit(3);
}
static void CrashInstallHandlers()
{
    AddVectoredExceptionHandler(1, CrashVeh);      // 1 = 最先调用
    SetUnhandledExceptionFilter(CrashFilter);
    std::set_terminate(CrashOnTerminate);
    signal(SIGABRT, CrashOnSignal);
    signal(SIGSEGV, CrashOnSignal);
    signal(SIGFPE,  CrashOnSignal);
    signal(SIGILL,  CrashOnSignal);
    CreateDirectoryA("crash", nullptr);
}
// 启动时判断"上次是不是崩了"（崩溃报告存在且本次还留着）
static bool CrashHadPrevious()
{
    FILE* f = fopen("crash/crash.txt", "rb");
    if (!f) return false;
    fclose(f);
    return true;
}
static int ExportLogBundle(const std::string& outPath, const std::string& argvJoined)
{
    std::vector<std::pair<std::string, std::string>> files;
    // ★ 第 284 轮：导出时也脱敏（不管这两个文件是谁、何时写的）——发出去的包不该带本机绝对路径
    const bool redactOnExport = LogGetRedact();
    auto maybeRedact = [&](const std::string& in) { return redactOnExport ? LogRedactText(in) : in; };
    std::string log = ReadWholeFile("emu_log.txt");
    if (log.empty()) log = "（本次运行没有日志）\n";
    files.push_back({ "log.txt", maybeRedact(log) });
    std::string prev = ReadWholeFile("emu_log.prev.txt");
    if (!prev.empty()) files.push_back({ "log_prev.txt", maybeRedact(prev) });   // ← 出问题那次多半在这里
    // 系统与构建信息
    std::string info;
    {
        char exe[MAX_PATH] = {0};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        MEMORYSTATUSEX ms{}; ms.dwLength = sizeof(ms); GlobalMemoryStatusEx(&ms);
        SYSTEM_INFO si{}; GetNativeSystemInfo(&si);
        char line[512];
        info += "=== 构建 ===\n";
        snprintf(line, sizeof(line), "编译时间: %s %s\n", __DATE__, __TIME__);
        info += line;
        snprintf(line, sizeof(line), "可执行文件: %s\n", redactOnExport ? "<path>" : exe);
        info += line;
        info += "=== 命令行 ===\n" + argvJoined + "\n";
        info += "=== 系统 ===\n";
        snprintf(line, sizeof(line), "处理器数: %u  架构: %u\n", (unsigned)si.dwNumberOfProcessors, (unsigned)si.wProcessorArchitecture);
        info += line;
        snprintf(line, sizeof(line), "物理内存: %llu MB  可用: %llu MB  已用率: %u%%\n",
                 (unsigned long long)(ms.ullTotalPhys >> 20), (unsigned long long)(ms.ullAvailPhys >> 20),
                 (unsigned)ms.dwMemoryLoad);
        info += line;
        files.push_back({ "info.txt", info });
    }
    // 主题（UI 类问题必需）
    std::string theme = ReadWholeFile("theme.json");
    if (!theme.empty()) files.push_back({ "theme.json", theme });
    // ★ 第 128 轮：崩溃现场（如果有）—— 这是"崩了之后还能发给我"的关键材料
    {
        std::string crash = ReadWholeFile("crash/crash.txt");
        if (!crash.empty()) files.push_back({ "crash.txt", maybeRedact(crash) });
        std::string snap = ReadWholeFile("crash/emu_log_snapshot.txt");
        if (!snap.empty()) files.push_back({ "emu_log_snapshot.txt", maybeRedact(snap) });   // 崩那一瞬的日志
    }
    // 关键统计
    {
        std::string sum;
        char line[512];
        sum += "=== 运行统计 ===\n";
        snprintf(line, sizeof(line), "NDS 帧: %d  ARM9 指令: %llu  ARM7 指令: %llu\n",
                 (int)g_nds.frameCount, (unsigned long long)g_nds.cpu9.instrCount, (unsigned long long)g_nds.cpu7.instrCount);
        sum += line;
        snprintf(line, sizeof(line), "IRQ: ARM9=%d ARM7=%d\n", g_nds.irqCount[0], g_nds.irqCount[1]);
        sum += line;
        sum += "提示：日志里出现 [ERR] 的行通常是问题现场；请连同本包一起反馈。\n";
        files.push_back({ "summary.txt", sum });
    }
    if (!WriteStoreZip(outPath, files)) { LOGE("导出日志失败：写不了 %s", outPath.c_str()); return 1; }
    LOGI("导出日志：%s（%d 个文件）", outPath.c_str(), (int)files.size());
    printf("已导出日志包: %s（%d 个文件）\n", outPath.c_str(), (int)files.size());
    return 0;
}
// R1799: RunSsDumpCli/RunNdsGeReplayCli 已拆至 src/cli/diagnostics.cpp

int wmain(int argc, wchar_t** argv)
{
    // A plain launch is a library session. Preserve the working directory of
    // shortcuts, tests and portable builds. Explorer may start in build/ itself.
    if (argc == 1) {
        DWORD processes[2] = {};
        if (GetConsoleProcessList(processes, 2) == 1) FreeConsole();
        if (GetFileAttributesW(L"rom") == INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(L"../src/version.h") != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(L"../build/hmds.exe") != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(L"../rom") != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(L"hmds.exe") != INVALID_FILE_ATTRIBUTES)
            SetCurrentDirectoryW(L"..");
    }
    // Select the portable directory before rotating or opening any log files.
    bool portable = false;
    for (int k = 1; k < argc; ++k) {
        if (wcscmp(argv[k], L"--portable") == 0) portable = true;
        if (wcscmp(argv[k], L"--secondary") == 0) g_secondary = true;
    }
    ApplyPortableMode(portable);
    // ★ 第 123 轮：上一轮日志先留档 —— 用户"发现问题后再导出"时，真正有价值的是**上一轮**的日志
    //   （本次启动会把 emu_log.txt 清空）。
    if (!g_secondary) {
        FILE* prev = FileOpenUTF8("emu_log.txt", "rb");
        if (prev) { fclose(prev); }
        remove("emu_log.prev.txt");
        rename("emu_log.txt", "emu_log.prev.txt");
    }
    LogInit(g_secondary ? "emu_log2.txt" : "emu_log.txt");
    // ★ 第 128 轮：装上崩溃兜底（结构化异常 / C++ terminate / 信号），并判断上次是否崩过。
    CrashInstallHandlers();
    if (CrashHadPrevious()) {
        LOGW("检测到上次运行未正常退出：已保留 crash/crash.txt（崩溃报告）与 crash/emu_log_snapshot.txt；"
             "把它们（或 --export-log 的包）发回即可定位");
    }
    std::string romPath;
    bool testMode = false;
    int testFrames = 300;
    // 第 20 轮：输入注入（test 模式原本硬编码 SetKeyMask(0x0FFF)，无法验证按键）
    bool keyOverride = false;
    u16  keyMask = 0x0FFF;
    // 第 25 轮：按键时间表（判定"游戏是否在等输入"）。--keyat <帧号> <掩码> 可多次指定（最多 8 条），
    // 从该帧起生效；未指定则整程用 0x0FFF（全部松开）。
    int  keyAtFrame[8] = {}; u16 keyAtMask[8] = {}; int keyAtN = 0;
    // 第 49 轮诊断：--poke9 <帧> <地址> <值> [字节数] —— 在**指定帧的起始处**向 ARM7 地址空间写一次
    // （主 RAM：cpu1 写入路径与 cpu0 等价，且不经 DTCM 遮蔽）。
    // 起因：--poke7 是"每 chunk 常驻强制"，会在对象尚未构造时污染内存 ⇒ 无法验证"某个运行期标志
    // 置位后 VM 是否能继续"。本项为一次性、帧门控写入，默认不指定即完全无效。
    int poke9Frame[4] = {}; u32 poke9Addr[4] = {}, poke9Val[4] = {};
    int poke9Size[4] = {1,1,1,1}; bool poke9Done[4] = {false,false,false,false}; int poke9N = 0;
    int dumpCpu[8] = {-1,-1,-1,-1,-1,-1,-1,-1};
    u32 dumpAddr[8] = {}, dumpLen[8] = {}, dumpCount = 0;
    std::string dumpFile[8];
    std::string vramAllDump;                    // ★ 第 94 轮：--dumpvramall 的输出路径
    std::string shotPath;                        // 第 25 轮：--shot 导出渲染结果（BMP）
    std::string shotPngPath;                     // ★ 第 238 轮：--shot-png 导出整块画布 PNG（含外壳）
    std::string savPath;                         // ★ 第 66 轮：--sav <路径> 显式指定 .sav
    bool savNone = false, savSelftest = false, savSave = false;
    int  savKb = 0;                              // 无文件时的新建容量（0 = 默认 512 KB）
    std::string uiShot;                          // ★ 第 65 轮：--ui-shot <前缀> 离屏渲染外壳
    std::string uiTheme;                         // ★ 第 65 轮：--ui-theme <theme.json>
    std::string uiSim; int uiSimFrames = 220;    // ★ 第 67 轮：--ui-sim <前缀> [帧数]
    int exitAfterMs = 0;                         // ★ 第 67 轮：--exit-after <毫秒>（窗口模式自动退出）
    std::string stateSavePath, stateLoadPath;    // ★ 第 70 轮：即时存档/读档
    // ★ 第 72 轮：内存扫描器（金手指自动化流水线 1/3）
    std::string scanPath, scanBaseline; int scanMode = -1; u32 scanVal = 0; int scanSize = 4;
    std::string scanVerifyPath, scanArPath, scanArName;   // ★ 第 73 轮：验证 / 生成 AR
    // ★ 第 74 轮：金手指**长期记忆库**（流水线 3/3）——功能↔地址↔证据↔AR码，跨会话检索 + 一键导入面板
    std::string memLibPath = "cheat_memory.json";
    std::string memAddPath, memFeature, memFind, memExportPath;
    std::string memDumpPath, memControlPath;   // 对照组：--mem-dump 产出 / --mem-control 消费
    // ★ 第 75 轮：GBA 核心（多机种第二核）
    bool coreGba = false, gbaSelfTest = false;
    bool coreGb = false, gbSelfTest = false;     // ★ 第 83 轮：GB 核心分支
    std::string gbRom, gbExpect;
    int  gbFrames = 60;
    bool coreNes = false, nesNestest = false;    // ★ 第 89 轮：NES 核心分支
    std::string nesRom;
    int  nesSteps = 5000;
    bool nesPpuExam = false;                     // ★ 第 90 轮：PPU 考卷
    std::string nesPpuExpect;
    bool coreMd = false, mdExam = false;         // ★ 第 93 轮：MD 核心分支
    bool mdVdpExam = false;                      // ★ 第 95 轮：VDP 渲染考卷
    bool mdZ80Exam = false, mdPsgExam = false;   // ★ 第 95 轮：Z80 指令考卷 / PSG+FM 考卷
    bool mdPceExam = false;                      // ★ 第 101 轮：PCE（HuC6280A）指令考卷
    bool mdPceVdcExam = false;                   // ★ 第 102 轮：PCE VDC 渲染考卷
    bool mdPcePsgExam = false;                   // ★ 第 102c 轮：PCE PSG 音源考卷
    bool wscExam = false;                        // ★ 第 104 轮：WSC 考卷
    bool wscSndExam = false;                     // ★ 第 105 轮：WSC 声音考卷
    bool ssExam = false;                         // ★ R573：SS（SH-2 主核）考卷
    bool ssVdp2Exam = false;                     // ★ R574：SS VDP2 渲染考卷
    bool ssDmaExam = false;                      // ★ R576：SS SCU DMA 考卷
bool ssCdExam = false;                       // ★ R593：SS CD 镜像考卷
bool ssStateExam = false;                    // ★ R595：SS 存档状态/输入考卷
bool cps1StateExam = false;                  // ★ R598：CPS1 存档状态考卷
bool smsExam = false;                        // ★ R602：SMS 骨架考卷
bool psxCpuExam = false;                      // R991: PS1 R3000A 考卷
bool psxSample = false;                        // R994: PS1 样例（自写程序跑完导出寄存器）
bool psxGteExam = false;                       // R1001: PS1 GTE 考卷
bool psxGteMxExam = false;   // R1463
bool ndsRenderExam = false;   // R1467
bool psxGpuExam = false;                       // R1006: PS1 GPU 命令解析考卷
bool psxSpuExam = false;                       // R1027: PS1 SPU 考卷
bool psxCdExam = false;                        // R1031: PS1 CD-ROM 考卷
bool psxStatus = false;                        // R1033: PS1 状态命令
bool psxDemo = false;                            // R1043: PS1 五部件联合 demo
bool psxSaveTest = false;                        // R1077: 存档落地文件
bool psxSweep = false;   // R1108: 空实现扫描
bool psxWav = false;     // R1111: PS1 音频导出 WAV
bool msxExam = false;     // R1142: MSX1 考卷
bool msxSample = false;   // R1142: MSX1 样例
bool msxStatus = false;      // R1157: MSX1 状态摘要
bool zxExam = false;         // R1181: ZX Spectrum 考卷
bool zxStatus = false;       // R1197: ZX 状态摘要
bool zxAudio = false;        // R1207: ZX 音频自检
std::string  zxAudioRom;     // R1207（窄化后存，与 zxRomTest 一致）
std::string  coreStatusId;
std::string  resetProbeId;
std::string  saveProbeId;
std::string  msxAudioRom;   // R1243
int          msxAudioFrames = 30;
bool         zxSample = false;   // R1239: 存档往返探针的核 id   // R1238: 未载 ROM 的 Reset 探针   // R1209: 通用状态命令的核 id
int  coreGenKind = 0;        // R1210: 1=soak 2=roundtrip
std::string coreGenId;
std::string coreGenRom;
int  coreGenFrames = 0;
// R1210: 通用 soak / roundtrip —— 32 个字面量集中在这张表里
struct GenericCmd { const wchar_t* flag; const char* id; int kind; };
static const GenericCmd kGenericCmds[] = {
    { L"--nds-perf", "nds", 7 },   // R1262
    { L"--gba-perf", "gba", 7 },   // R1262
    { L"--gb-perf", "gb", 7 },   // R1262
    { L"--nes-perf", "nes", 7 },   // R1262
    { L"--md-perf", "md", 7 },   // R1262
    { L"--pce-perf", "pce", 7 },   // R1262
    { L"--wsc-perf", "wsc", 7 },   // R1262
    { L"--sfc-perf", "sfc", 7 },   // R1262
    { L"--n64-perf", "n64", 7 },   // R1262
    { L"--dos-perf", "dos", 7 },   // R1262
    { L"--ss-perf", "ss", 7 },   // R1262
    { L"--cps1-perf", "cps1", 7 },   // R1262
    { L"--sms-perf", "sms", 7 },   // R1262
    { L"--psx-perf", "psx", 7 },   // R1262
    { L"--msx-perf", "msx", 7 },   // R1262
    { L"--zx-perf", "zx", 7 },   // R1262
    { L"--neogeo-perf", "neogeo", 7 },   // R1297
    { L"--cps2-perf", "cps2", 7 },   // R1307
    { L"--ngp-perf", "ngp", 7 },
    { L"--vb-perf", "vb", 7 },
    { L"--psp-perf", "psp", 7 },
    { L"--nds-cheat", "nds", 6 },   // R1256
    { L"--gba-cheat", "gba", 6 },   // R1256
    { L"--gb-cheat", "gb", 6 },   // R1256
    { L"--nes-cheat", "nes", 6 },   // R1256
    { L"--md-cheat", "md", 6 },   // R1256
    { L"--pce-cheat", "pce", 6 },   // R1256
    { L"--wsc-cheat", "wsc", 6 },   // R1256
    { L"--sfc-cheat", "sfc", 6 },   // R1256
    { L"--n64-cheat", "n64", 6 },   // R1256
    { L"--dos-cheat", "dos", 6 },   // R1256
    { L"--ss-cheat", "ss", 6 },   // R1256
    { L"--cps1-cheat", "cps1", 6 },   // R1256
    { L"--sms-cheat", "sms", 6 },   // R1256
    { L"--psx-cheat", "psx", 6 },   // R1256
    { L"--msx-cheat", "msx", 6 },   // R1256
    { L"--zx-cheat", "zx", 6 },   // R1256
    { L"--neogeo-cheat", "neogeo", 6 },   // R1297
    { L"--cps2-cheat", "cps2", 6 },   // R1307
    { L"--ngp-cheat", "ngp", 6 },
    { L"--vb-cheat", "vb", 6 },
    { L"--psp-cheat", "psp", 6 },
    { L"--nds-rom-test", "nds", 5 },   // R1253
    { L"--psx-rom-test", "psx", 5 },   // R1253
    { L"--gba-rom-test", "gba", 5 },   // R1253
    { L"--gb-rom-test", "gb", 5 },   // R1253
    { L"--nes-rom-test", "nes", 5 },   // R1253
    { L"--md-rom-test", "md", 5 },   // R1253
    { L"--pce-rom-test", "pce", 5 },   // R1253
    { L"--wsc-rom-test", "wsc", 5 },   // R1253
    { L"--sfc-rom-test", "sfc", 5 },   // R1253
    { L"--n64-rom-test", "n64", 5 },   // R1253
    { L"--dos-rom-test", "dos", 5 },   // R1253
    { L"--ss-rom-test", "ss", 5 },   // R1253
    { L"--cps1-rom-test", "cps1", 5 },   // R1253
    { L"--sms-rom-test", "sms", 5 },   // R1253
    { L"--nds-sample", "nds", 4 },   // R1252
    { L"--gba-sample", "gba", 4 },   // R1252
    { L"--gb-sample", "gb", 4 },   // R1252
    { L"--nes-sample", "nes", 4 },   // R1252
    { L"--md-sample", "md", 4 },   // R1252
    { L"--pce-sample", "pce", 4 },   // R1252
    { L"--wsc-sample", "wsc", 4 },   // R1252
    { L"--sfc-sample", "sfc", 4 },   // R1252
    { L"--n64-sample", "n64", 4 },   // R1252
    { L"--dos-sample", "dos", 4 },   // R1252
    { L"--ss-sample", "ss", 4 },   // R1252
    { L"--cps1-sample", "cps1", 4 },   // R1252
    { L"--sms-sample", "sms", 4 },   // R1252
    { L"--psx-sample", "psx", 4 },   // R1252
    { L"--msx-sample", "msx", 4 },   // R1252
    { L"--zx-sample", "zx", 4 },   // R1252
    { L"--neogeo-sample", "neogeo", 4 },   // R1297
    { L"--cps2-sample", "cps2", 4 },   // R1307
    { L"--ngp-sample", "ngp", 4 },
    { L"--vb-sample", "vb", 4 },
    { L"--psp-sample", "psp", 4 },
    { L"--nds-audio", "nds", 3 },   // R1244
    { L"--gba-audio", "gba", 3 },   // R1244
    { L"--gb-audio", "gb", 3 },   // R1244
    { L"--nes-audio", "nes", 3 },   // R1244
    { L"--md-audio", "md", 3 },   // R1244
    { L"--pce-audio", "pce", 3 },   // R1244
    { L"--wsc-audio", "wsc", 3 },   // R1244
    { L"--sfc-audio", "sfc", 3 },   // R1244
    { L"--n64-audio", "n64", 3 },   // R1244
    { L"--dos-audio", "dos", 3 },   // R1244
    { L"--ss-audio", "ss", 3 },   // R1244
    { L"--cps1-audio", "cps1", 3 },   // R1244
    { L"--sms-audio", "sms", 3 },   // R1244
    { L"--psx-audio", "psx", 3 },   // R1244
    { L"--msx-audio", "msx", 3 },   // R1244
    { L"--zx-audio", "zx", 3 },   // R1244
    { L"--neogeo-audio", "neogeo", 3 },   // R1297
    { L"--cps2-audio", "cps2", 3 },   // R1307
    { L"--ngp-audio", "ngp", 3 },
    { L"--vb-audio", "vb", 3 },
    { L"--psp-audio", "psp", 3 },
    { L"--nds-soak", "nds", 1 },
    { L"--gba-soak", "gba", 1 },
    { L"--gb-soak", "gb", 1 },
    { L"--nes-soak", "nes", 1 },
    { L"--md-soak", "md", 1 },
    { L"--pce-soak", "pce", 1 },
    { L"--wsc-soak", "wsc", 1 },
    { L"--sfc-soak", "sfc", 1 },
    { L"--n64-soak", "n64", 1 },
    { L"--dos-soak", "dos", 1 },
    { L"--ss-soak", "ss", 1 },
    { L"--cps1-soak", "cps1", 1 },
    { L"--sms-soak", "sms", 1 },
    { L"--psx-soak", "psx", 1 },
    { L"--nds-roundtrip", "nds", 2 },
    { L"--gba-roundtrip", "gba", 2 },
    { L"--gb-roundtrip", "gb", 2 },
    { L"--nes-roundtrip", "nes", 2 },
    { L"--md-roundtrip", "md", 2 },
    { L"--pce-roundtrip", "pce", 2 },
    { L"--wsc-roundtrip", "wsc", 2 },
    { L"--sfc-roundtrip", "sfc", 2 },
    { L"--n64-roundtrip", "n64", 2 },
    { L"--dos-roundtrip", "dos", 2 },
    { L"--ss-roundtrip", "ss", 2 },
    { L"--cps1-roundtrip", "cps1", 2 },
    { L"--sms-roundtrip", "sms", 2 },
    { L"--psx-roundtrip", "psx", 2 },
    { L"--ngp-roundtrip", "ngp", 2 },
    { L"--vb-roundtrip", "vb", 2 },
    { L"--psp-roundtrip", "psp", 2 },
};
int  zxAudioFrames = 30;     // R1207
std::string zxRomTest;       // R1183: ZX 真实 ROM 测试
std::string zxRoundTrip;     // R1185: ZX 存档往返
std::string zxSoak;         // R1185: ZX 长跑
int zxRtFrames = 8;
std::string zxRtFile;
bool claimAudit = false;     // R1158: 口径审计
std::string msxRomTest;      // R1149: MSX1 真实 ROM 测试
std::string msxSoak;         // R1172: MSX1 长跑
std::string msxRoundTrip;    // R1174: MSX1 存档往返
std::string msxRtFile;
int msxSoakFrames = 60;
bool psxDemoWav = false;  // R1114: demo 音频导出 + 哈希自证
bool psxPadExam = false;                           // R1053: PS1 手柄考卷
bool smsStateExam = false;                   // ★ R605：SMS 存档状态考卷
    bool cps1Exam = false;                       // ★ R578：CPS1 渲染考卷
    bool cps1Z80Exam = false;                    // ★ R579：CPS1 Z80 音频总线考卷
    bool cps1OkiExam = false;                    // ★ R584：CPS1 OKI ADPCM 考卷
    bool sfcExam = false;                        // ★ 第 106 轮：SFC 考卷
    bool spcExam = false;                        // ★ 第 108 轮：SPC700（APU）考卷
    bool sfcSndExam = false;                     // ★ 第 109 轮：S-DSP 声音考卷
    bool sfcVideoExam = false;                   // ★ 第 110 轮：PPU 特效考卷
    bool sfcHdmaExam = false;                    // ★ 第 111 轮：HDMA 考卷
    bool sfcIrqExam = false;                     // ★ 第 113 轮：H/V 中断考卷
    bool sfcSavExam = false;                     // ★ 第 117 轮：电池存档考卷
    bool sfcStateExam = false;                   // ★ 第 118 轮：即时存档考卷
    std::string spcDiffPath;                     // ★ 第 119 轮：SPC700 差分对拍用例
    // ★ 第 107 轮：SFC 逐指令**外部**对拍（SingleStepTests/65816 的 JSON 用例）
    std::string sfcCpuTestPath;                  // --sfc-cputest <文件|目录>
    int sfcCpuTestLimit = 0;                     // --sfc-cputest-limit <n>（每个文件取前 n 条，0=全部）
bool sfcCpuTestSkipKnown = false;            // ★ 第 330 轮：--sfc-cputest-skip-known
    bool playHash = false;              // ★ 第 124 轮：--play-hash（各核渲染闸门）
    bool playDump3d = false; const wchar_t* playDump3dPath = nullptr;   // R1627
    bool playDebug = false;             // ★ 第 125 轮：--play-debug（打印核内部绘制状态）
    bool playStat = false;              // ★ 第 125 轮：--play-stat（帧缓冲非黑/颜色/背景占比）
    int  dispModeOv = -1, dispFilterOv = -1, dispScanOv = -1;   // ★ 第 126 轮：显示设置命令行覆盖
    std::string ndsHdScan;
    int  ndsHdScaleOv = -1;                                     // R1895: NDS 全屏高清倍率命令行覆盖
    bool dispSaveCfg = false, displayExam = false, statsExam = false, colorExam = false, pngExam = false;
    bool crashTest = false;             // ★ 第 128 轮：--crash-test（注入崩溃，验证兜底）
    std::string crashTestCore;          // ★ 第 268 轮：--crash-test-core <核>（先载入该核再崩，验证报告写明核）
    bool stateExam = false;             // ★ 第 129 轮：--state-exam（逐核即时存档往返）
    bool selfCheck = false;             // ★ 第 132 轮：--selfcheck（内测自检）
    bool libraryExam = false;           // ★ 第 133 轮：--library-exam（游戏库）
bool logExam = false;              // ★ 第 282 轮：--log-exam（日志分级/过滤/脱敏）
bool cheatUiExam = false;          // ★ 第 276 轮：--cheat-ui-exam（金手指导入/编辑）
    bool overlayExam = false;           // ★ 第 135 轮：--overlay-exam（覆盖层/暂停）
    bool keymapExam = false;            // ★ 第 136 轮：--keymap-exam（快捷键表）
    bool rewindOn = false, rewindExam = false;   // ★ 第 137 轮：倒带开关与考卷
    bool audioExam = false, muteOverride = false;      // ★ 第 138 轮
    bool replayExam = false;                           // ★ 第 139 轮：--replay-exam
    bool padExam = false;                              // ★ 第 140 轮：--pad-exam
    bool i18nExam = false;                             // ★ 第 141 轮：--i18n-exam
    bool themeExam = false;                            // ★ 第 142 轮：--theme-exam
    bool memExam = false, memReport = false;           // ★ 第 143 轮：内存考卷 / 退出时打印内存报告
    bool input2pExam = false;                          // ★ 第 144 轮：双人输入
    bool pcePadExam = false;                           // ★ 第 145 轮：PCE 手柄
    bool classExam = false;                            // ★ 第 146 轮：class 解析
    bool zipExam = false;                              // ★ 第 147 轮：JAR/zip + DEFLATE
    bool jvmExam = false;                              // ★ 第 148 轮：字节码解释器
    bool engineExam = false;                           // ★ 第 157 轮：平台无关门面
    bool n64Exam = false;                              // ★ 第 159 轮：N64 CPU
    bool dosExam = false;
    bool listCores = false;                            // ★ 第 168 轮：--list-cores
    bool mdPadExam = false;
    bool layoutExam = false;                           // ★ 第 223 轮：双屏布局                            // ★ 第 167 轮：MD 6 键手柄                              // ★ 第 161 轮：DOS (8086)
    bool touchMapExam = false;                         // ★ 第 228 轮：触摸坐标映射
    std::string jarInfoPath;                            // ★ 第 147 轮：--jar-info <文件>
    std::string classInfoPath;                          // ★ 第 146 轮：--class-info <文件>
    std::string javaRunPath;                            // ★ 第 148 轮：--java-run <class>
    std::string javaMethodName;                         // ★ 第 148 轮：--java-method <名字>（默认 main）
    std::string javaMainClass;                          // ★ 第 150 轮：--java-main <类名>（JAR 没写 Main-Class 时用）
    std::string javaMidpPath;                           // ★ 第 152 轮：--java-midp <jar>（跑 MIDlet）
    std::string javaShotPath;                           // ★ 第 152 轮：--java-shot <bmp>
    int javaFrames = 1;                                 // ★ 第 152 轮：--java-frames <n>
    int javaKeys = 0;                                   // ★ 第 153 轮：--java-keys <掩码>（MIDP 键位）
    std::string soakCore, soakRom; int soakFrames = 0;    // ★ 第 164 轮：--soak
    bool soakJson = false;                                // ★ 第 384 轮：--json（机读输出）
    int  volOverride = -1, rateOverride = -1;
    std::string playWavPath;                           // ★ 第 138 轮：--wav <路径>（任意核）
    std::string langOverride;                          // ★ 第 141 轮：--lang zh|en
    std::string playRom, playShot, playCoreId; int playFrames = 600;   // ★ 第 96 轮：--play 多核无头跑器
    int pulseKey = 0, pulseOn = 6, pulseOff = 24;   // ★ 第 102 轮：--play-pulse <掩码> [按下帧] [松开帧]——无头推进开场对话
    int touchX = -1, touchY = 0, touchFrom = 0, touchDur = 5;   // ★ 第 102 轮：--play-touch x,y[,起始帧[,持续帧]]
    std::string mdRom, mdExpect;
    std::string gbaRom, gbaExpect = "gba/hmds-demo.expect", gbaShot;
    std::string gbaBackupName;                     // ★ 第 80 轮：--gba-backup <sram|flash64|flash128|eeprom4k|eeprom64k>
    int  gbaSavMode = 0;                           // ★ 第 80 轮：--gba-savmode <0|1|2>（夹具邮箱：0=SRAM/1=FLASH/2=EEPROM 用例）
    std::string gbaSavPath, gbaWavPath;              // ★ 第 79 轮：--gba-sav <路径> / --gba-wav <路径>
    std::string gbWavPath;                           // ★ 第 85 轮：--gb-wav <路径>（GB APU 导出）
    bool gbaSavNone = false, gbaSavSave = false;     // --gba-sav-none 不读不写；--gba-sav-save 退出时无条件落盘
    int  gbaFrames = 30;
    u16  gbaKeys = 0;                      // --gba-keys：按下哪些键（位号见 gba.h，夹具的 KEY IRQ 用例用）
    bool gbaKeysGiven = false;             // 用户是否显式指定过 ⇒ 自检要不要代按 A
    int  memAddMax = 32;
    bool memList = false, memImport = false, memImportAll = false, memCheck = false, memSelfTestOn = false;
    std::vector<int> memSel;        // 本轮导入/待读回的条目下标（供 --mem-check 与重存库用）
    MemLib g_mem;
    int  stateSaveFrame = -1;
    int  uiCheatShow = 12;                       // 金手指面板显示条数（截图用）
    std::string wavPath;                         // ★ 第 60 轮：--wav 导出 SPU 混音结果（WAV）
        // ★ 第 60 轮：--wav 导出 SPU 混音结果（WAV）
    bool noAudio = false;                        // ★ 第 61 轮：--noaudio 关闭实时音频输出
bool startFullscreen = false;                // ★ 第 231 轮：--fullscreen 启动即全屏（自动化验收用）
    std::string cheatDat, cheatGame = "ABCJ", cheatOn;   // ★ 第 62 轮：金手指
    bool cheatCoreTest = false;                          // ★ 第 103 轮：金手指全核自测
    bool cheatList = false, cheatDry = false;
    int  cheatApplyFrame = -1;
    std::string cheatFind;                       // ★ 第 63 轮：--cheat-find <地址hex>
    std::string cheatCfg, cheatExport;           // ★ 第 64 轮：配置持久化 / 导出对拍
    std::string cheatImport;                     // ★ 第 255 轮：--cheat-import <文本>
    std::string stateCheckPath;                  // ★ 第 261 轮：--state-check <存档>
    int savesMode = 0;                          // ★ 第 272 轮：1=导出 2=导入
    std::string savesPath;
    // 第 26 轮：--vhash —— 每 32 帧记录一次 显示内存内容哈希（VRAM/调色板/OAM）。
    // 第 25 轮靠"两次不同帧数的独立 run + dumpmem 比对"测冻结，代价高；哈希可在单次运行内
    // 直接看出"第几帧起内容不再变化"，是判定"游戏是否还在推进画面"的唯一可靠指标。
    bool vhashOn = false;
    bool screenHashOn = false;      // ★ 第 123 轮：帧缓冲哈希（"画面有没有变"的直接判据）
    std::string exportLogPath;      // ★ 第 123 轮：--export-log <out.zip>
    int  vhashEvery = 32;
    // 第 28 轮：触摸脉冲（见 --touchpulse 说明）
    bool touchPulseOn = false;
    int  tpOn = 30, tpOff = 30, tpX = 128, tpY = 96;
    // 第 29 轮：--touchat <起始帧> <结束帧> [x] [y]（结束帧 0 = 不结束）
    bool touchAtOn = false;
    int  taStart = 0, taEnd = 0, taX = 128, taY = 96;
    // 第 38 轮：--touchseq <帧> <on|off> [x] [y]：可重复的**多段独立触摸窗口**（关键帧序列）。
    // 起因：--touchat 只有单窗口、--touchpulse 的窗口总从第 0 帧起 ⇒ 无法"先走到名字输入界面、
    // 再在第 N 帧单独注入一次点击、再在后续帧按 A 确认"。语义：每条形如"从第 <帧> 起把触摸状态置为
    // <on|off>"；on 时可紧跟坐标 x y（缺省沿用最近一次带坐标的 on 事件）。全部事件按帧号排序后逐帧应用
    // "帧号 <= 当前帧 的最近一条生效"。touchseq 优先级最高（在 touchpulse/touchat 之后应用）。
    int  tsFrame[64] = {}; bool tsOn[64] = {}; bool tsHasXY[64] = {}; int tsX[64] = {}, tsY[64] = {}; int tsN = 0;
    bool startInHome = true;
    for (int i = 1; i < argc; i++) {
        std::wstring w = argv[i];
        // Library-only options don't imply a request to load rom/game.nds.
        if (w == L"--portable") continue;  // handled before opening logs
        if (w != L"--rewind" && w != L"--secondary" && w != L"--exit-after") startInHome = false;
        if (w == L"--test") { testMode = true; if (i + 1 < argc) testFrames = _wtoi(argv[++i]); }
        else if (w == L"--trace") { g_traceOn = true; if (i + 1 < argc) g_traceLimit = _wtoi(argv[++i]); }
        else if (w == L"--tracecpu") { g_traceOn = true; if (i + 1 < argc) g_traceCPU = _wtoi(argv[++i]); }
        else if (w == L"--ring") { g_ringSize = _wtoi(argv[++i]); g_ring = new TraceRec[g_ringSize]; }
        else if (w == L"--guard") { g_guard = true; if (!g_ringSize) { g_ringSize = 400000; g_ring = new TraceRec[g_ringSize]; } }
        else if (w == L"--watch") { g_watchLo = wcstoul(argv[++i], nullptr, 16); g_watchHi = wcstoul(argv[++i], nullptr, 16); }
        else if (w == L"--rwatch") {   // 第 25 轮：读监视 <lo> <hi>
            g_rwatchLo = wcstoul(argv[++i], nullptr, 16);
            g_rwatchHi = wcstoul(argv[++i], nullptr, 16);
        }
        else if (w == L"--watchval") { g_watchVal = wcstoul(argv[++i], nullptr, 16); }
        else if (w == L"--poke7") {   // 调试实验：--poke7 <addr> <val> [size]，可多次指定（最多 4 条）
            if (g_poke7N < 4) {
                g_poke7On = true;
                g_poke7Addr[g_poke7N] = wcstoul(argv[++i], nullptr, 16);
                g_poke7Val[g_poke7N]  = wcstoul(argv[++i], nullptr, 16);
                if (i + 1 < argc && argv[i+1][0] != L'-') g_poke7Size[g_poke7N] = _wtoi(argv[++i]);
                g_poke7N++;
            }
        }
        else if (w == L"--poke9") {   // 第 49 轮：--poke9 <帧> <地址> <值> [字节数]（到该帧起始处写一次，可重复 ≤4）
            if (poke9N < 4) {
                poke9Frame[poke9N] = _wtoi(argv[++i]);
                poke9Addr[poke9N]  = wcstoul(argv[++i], nullptr, 16);
                poke9Val[poke9N]   = wcstoul(argv[++i], nullptr, 16);
                if (i + 1 < argc && argv[i+1][0] != L'-') poke9Size[poke9N] = _wtoi(argv[++i]);
                poke9N++;
            }
        }
        else if (w == L"--pclog") {   // 可多次指定，最多 8 个地址
            if (g_pcLogN < 8) g_pcLogAddrs[g_pcLogN++] = wcstoul(argv[++i], nullptr, 16);
        }
        else if (w == L"--irqlog") { g_irqLog = true; }
        else if (w == L"--no7irq") { g_noArm7Irq = true; }
        else if (w == L"--haltsvc") { g_haltInSvc = true; }        // 参考实验：SWI6 停机在 SVC/BIOS 上下文
        // 第 19 轮默认语义（停机唤醒即取中断 / 停机点前移跳过调用者 BX LR）的关闭开关，便于 A/B
        else if (w == L"--no-haltwakeirq") { g_haltWakeIrq = false; }
        else if (w == L"--no-haltskipbx") { g_haltSkipBx = false; }
        // ---- 第 20 轮：输入相关参数 ----
        else if (w == L"--extkey") {        // 直接覆写 EXTKEYIN 基准值（A/B 用；默认 0x007F）
            g_nds.extKeyInput = (u16)wcstoul(argv[++i], nullptr, 16);
        }
        else if (w == L"--key") {           // 覆写 KEYINPUT（1=松开），例如 START 位3 → 0x0FF7
            keyOverride = true;
            keyMask = (u16)wcstoul(argv[++i], nullptr, 16);
        }
        else if (w == L"--lid")  { g_nds.lidClosed = true; }        // 模拟合盖
        else if (w == L"--keyat") {   // 第 25 轮：--keyat <帧号> <掩码>
            if (keyAtN < 8) {
                keyAtFrame[keyAtN] = _wtoi(argv[++i]);
                keyAtMask[keyAtN] = (u16)wcstoul(argv[++i], nullptr, 16);
                keyAtN++;
            }
        }
        else if (w == L"--touch") {         // --touch <x> <y>：模拟按下触摸笔（整程按住）
            g_nds.touching = true;
            g_nds.touchX = (int)wcstoul(argv[++i], nullptr, 0);
            g_nds.touchY = (int)wcstoul(argv[++i], nullptr, 0);
        }
        // 第 28 轮：--touchpulse <on帧> <off帧> [x] [y]：周期性按下/抬起触摸笔。
        // 起因：EXTKEYIN(0x04000136) bit6 只在"笔按下"时为 0；ARM7 显示状态机用 bit6 决定
        // 发"真请求"(f4=1,f6=0) 还是"空转"(f4=0,f6=3)。而 ARM9 场景闸门 bit3 是请求的**上升沿**
        // （C8==0 && C0==1），所以持续按住反而无边沿 —— 必须用脉冲才能反复推进状态机。
        else if (w == L"--touchpulse") {
            touchPulseOn = true;
            tpOn = _wtoi(argv[++i]); tpOff = _wtoi(argv[++i]);
            if (i + 1 < argc && argv[i + 1][0] != L'-') tpX = (int)wcstoul(argv[++i], nullptr, 0);
            if (i + 1 < argc && argv[i + 1][0] != L'-') tpY = (int)wcstoul(argv[++i], nullptr, 0);
        }
        // 第 29 轮：--touchat <起始帧> <结束帧> [x] [y]：只在 [起始帧, 结束帧) 内按下触摸笔；
        // 结束帧填 0 表示"直到测试结束"。与 --touchpulse 的区别：touchpulse 的按下窗口**总是从第 0 帧
        // 开始**，因此无法把"触摸上升沿"安排到消费者上线之后。第 29 轮已测得 bit3 的上升沿只出现在
        // 前 ~100 帧（消费者 0x021381FC 要到 ~第 460 帧才上线），故必须能把触摸推迟到指定帧。
        else if (w == L"--touchat") {
            touchAtOn = true;
            taStart = _wtoi(argv[++i]);
            taEnd = _wtoi(argv[++i]);
            if (i + 1 < argc && argv[i + 1][0] != L'-') taX = (int)wcstoul(argv[++i], nullptr, 0);
            if (i + 1 < argc && argv[i + 1][0] != L'-') taY = (int)wcstoul(argv[++i], nullptr, 0);
        }
        else if (w == L"--pccount") {   // 第 29 轮：--pccount <地址hex>（可重复，最多 8 个）精确执行计数
            if (g_pcCountN < 8) g_pcCountAddr[g_pcCountN++] = wcstoul(argv[++i], nullptr, 16);
        }
        // 第 38 轮：--touchseq <帧> <on|off> [x] [y]（可重复）——多段独立触摸窗口，见上方说明。
        // 例：--touchpulse 30 30 128 96 走过 splash，再
        //     --touchseq 800 off --touchseq 820 on 40 60 --touchseq 900 off  在名字界面单击网格
        //     --touchseq 1000 on 0 0 --touchseq 1010 off                      再按 A（A 用 --keyat）确认
        else if (w == L"--touchseq") {
            if (tsN < 64) {
                tsFrame[tsN] = _wtoi(argv[++i]);
                std::wstring st = argv[++i];
                tsOn[tsN] = !(st == L"off" || st == L"0");
                tsHasXY[tsN] = false;
                if (i + 1 < argc && argv[i + 1][0] != L'-') {           // 紧跟坐标 x [y]
                    tsX[tsN] = (int)wcstoul(argv[++i], nullptr, 0);
                    if (i + 1 < argc && argv[i + 1][0] != L'-') tsY[tsN] = (int)wcstoul(argv[++i], nullptr, 0);
                    else tsY[tsN] = 96;
                    tsHasXY[tsN] = true;
                }
                tsN++;
            }
        }
        else if (w == L"--fifolog") { g_ipcFifoLog = true; }
        else if (w == L"--noaudio") { noAudio = true; }
else if (w == L"--secondary") { g_secondary = true; }   // ★ 第 257 轮：第二实例（不写 window.json）
        else if (w == L"--pos") {   // ★ 第 292 轮：第二实例的启动位置 "--pos x,y"
            if (i + 1 < argc) {
                int px = 0, py = 0;
                if (swscanf(argv[++i], L"%d,%d", &px, &py) == 2) { g_winPosX = px; g_winPosY = py; g_winPosForced = true; }
            }
        }
        else if (w == L"--crash-report") { return RunCrashReport(false); }   // ★ 第 259 轮
        else if (w == L"--error-exam") { return RunErrorExam(); }   // ★ 第 267 轮
        else if (w == L"--mem-detail") { return RunMemDetail(); }   // ★ 第 270 轮
        else if (w == L"--yuv-exam") { return RunYuvExam(); }   // R1232
        else if (w == L"--dos-spk-exam") { return RunDosSpkExam(); }   // R1339
        else if (w == L"--nds-spu-exam") { return RunNdsSpuExam(); }   // R1250
        else if (w == L"--nds-ge-replay") {   // R1625
            char b[512] = {0};
            const char* pp = "samples/nds-3d-cmd.bin";
            if (i + 1 < argc) { WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 512, nullptr, nullptr); pp = b; }
            bool each = false;
            if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"each")) { each = true; i++; }
            char db[512] = {0};
            const char* dp = nullptr;
            if (i + 1 < argc && argv[i + 1][0] != L'-') {
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, db, 512, nullptr, nullptr); dp = db;
            }
            return RunNdsGeReplayCli(pp, each, dp);
        }
    else if (w == L"--nds-3d-exam") { return RunNds3DExam(); }    // R1564
        else if (w == L"--nds-3d-bench") { return RunNds3DBench(); }    // R1603
        else if (w == L"--nds-exam") { return RunNdsExam(); }   // R1251
        else if (w == L"--gba-exam") { return RunGbaExam(); }   // R1254
        else if (w == L"--gba-backup-exam") { return RunGbaBackupExam(); }   // R1341
        else if (w == L"--sfc-hires-exam") { return RunSfcHiresExam(); }   // R1342
        else if (w == L"--n64-tri-exam") { return RunN64TriExam(); }   // R1343
        else if (w == L"--n64-audio-exam") { return RunN64AudioExam(); }   // R1347
        else if (w == L"--dos-disk-exam") { return RunDosDiskExam(); }   // R1348
        else if (w == L"--dos-dir-exam") { return RunDosDirExam(); }   // R1349
        else if (w == L"--dos-dup-exam") { return RunDosDupExam(); }   // R1350
        else if (w == L"--pce-adpcm-exam") { return RunPceAdpcmExam(); }   // R1352
        else if (w == L"--wsc-rotate-exam") { return RunWscRotateExam(); }   // R1353
        else if (w == L"--gba-audio-exam") { return RunGbaAudioExam(); }   // R1354
        else if (w == L"--nes-dmc-exam") { return RunNesDmcExam(); }   // R1355
        else if (w == L"--md-psg-full-exam") { return RunMdPsgFullExam(); }   // R1356
        else if (w == L"--cps1-oki-full-exam") { return RunCps1OkiFullExam(); }   // R1357
        else if (w == L"--pce-psg-full-exam") { return RunPcePsgFullExam(); }   // R1358
        else if (w == L"--wsc-snd-full-exam") { return RunWscSndFullExam(); }   // R1359
        else if (w == L"--md-ymctl-exam") { return RunMdYmCtlExam(); }   // R1363
        else if (w == L"--pce-irq-exam") { return RunPceIrqExam(); }   // R1364
        else if (w == L"--wsc-irq-exam") { return RunWscIrqExam(); }   // R1365
        else if (w == L"--nes-nmi-exam") { return RunNesNmiExam(); }   // R1366
        else if (w == L"--nes-mapper-exam") { return RunNesMapperExam(); }   // R1786
        else if (w == L"--cps1-irq-exam") { return RunCps1IrqExam(); }   // R1367
        else if (w == L"--msx-irq-exam") { return RunMsxIrqExam(); }   // R1368
        else if (w == L"--n64-irq-exam") { return RunN64IrqExam(); }   // R1369
        else if (w == L"--ss-scu-irq-exam") { return RunSsScuIrqExam(); }   // R1370
        else if (w == L"--cps1-save-irq-exam") { return RunCps1SaveIrqExam(); }   // R1371
        else if (w == L"--md-save-ym-exam") { return RunMdSaveYmExam(); }   // R1372
        else if (w == L"--md-save-batch2-exam") { return RunMdSaveBatch2Exam(); }   // R1374
        else if (w == L"--md-save-batch3-exam") { return RunMdSaveBatch3Exam(); }   // R1375
        else if (w == L"--pce-save-adpcm-exam") { return RunPceSaveAdpcmExam(); }   // R1376
        else if (w == L"--pce-save-irq-exam") { return RunPceSaveIrqExam(); }   // R1377
        else if (w == L"--ss-save-scu-exam") { return RunSsSaveScuExam(); }   // R1377
        else if (w == L"--nes-pad2-exam") { return RunNesPad2Exam(); }   // R1378
        else if (w == L"--gba-save-io-exam") { return RunGbaSaveIoExam(); }   // R1379
        else if (w == L"--wsc-save-timer-exam") { return RunWscSaveTimerExam(); }   // R1380
        else if (w == L"--sfc-save-pad2-exam") { return RunSfcSavePad2Exam(); }   // R1380
        else if (w == L"--cps1-save-audio-exam") { return RunCps1SaveAudioExam(); }   // R1381
        else if (w == L"--sms-save-line-exam") { return RunSmsSaveLineExam(); }   // R1381
        else if (w == L"--gba-dma-exam") { return RunGbaDmaExam(); }   // R1382
        else if (w == L"--md-dma-exam") { return RunMdDmaExam(); }   // R1383
        else if (w == L"--nds-dma-mode-exam") { return RunNdsDmaModeExam(); }   // R1384
        else if (w == L"--ss-dma3-exam") { return RunSsDma3Exam(); }   // R1385
        else if (w == L"--gb-oam-dma-exam") { return RunGbOamDmaExam(); }   // R1386
        else if (w == L"--pce-satb-dma-exam") { return RunPceSatbDmaExam(); }   // R1387
        else if (w == L"--sms-collision-exam") { return RunSmsCollisionExam(); }   // R1388
        else if (w == L"--nes-spr-flags-exam") { return RunNesSprFlagsExam(); }   // R1389
        else if (w == L"--gb-stat-exam") { return RunGbStatExam(); }   // R1390
        else if (w == L"--wsc-linecmp-exam") { return RunWscLineCmpExam(); }   // R1391
        else if (w == L"--nds-cascade-exam") { return RunNdsCascadeExam(); }   // R1392
        else if (w == L"--pce-timer-exam") { return RunPceTimerExam(); }   // R1393
        else if (w == L"--sms-psg-exam") { return RunSmsPsgExam(); }   // R1394
        else if (w == L"--gb-apu-mix-exam") { return RunGbApuMixExam(); }   // R1395
        else if (w == L"--gba-pan-exam") { return RunGbaPanExam(); }   // R1396
        else if (w == L"--nds-spu-pan-exam") { return RunNdsSpuPanExam(); }   // R1397
        else if (w == L"--psg-taper-exam") { return RunPsgTaperExam(); }   // R1398
        else if (w == L"--duty-table-exam") { return RunDutyTableExam(); }   // R1399
        else if (w == L"--noise-lfsr-exam") { return RunNoiseLfsrExam(); }   // R1401
        else if (w == L"--psx-spu-mix-exam") { return RunPsxSpuMixExam(); }   // R1402
        else if (w == L"--gb-loudness-exam") { return RunGbLoudnessExam(); }   // R1404
        else if (w == L"--gba-loudness-exam") { return RunGbaLoudnessExam(); }   // R1405
        else if (w == L"--nds-loudness-exam") { return RunNdsLoudnessExam(); }   // R1406
        else if (w == L"--psx-loudness-exam") { return RunPsxLoudnessExam(); }   // R1407
        else if (w == L"--nes-loudness-exam") { return RunNesLoudnessExam(); }   // R1409
        else if (w == L"--md-loudness-exam") { return RunMdLoudnessExam(); }   // R1410
        else if (w == L"--pce-loudness-exam") { return RunPceLoudnessExam(); }   // R1412
        else if (w == L"--wsc-loudness-exam") { return RunWscLoudnessExam(); }   // R1413
        else if (w == L"--cps1-loudness-exam") { return RunCps1LoudnessExam(); }   // R1415
        else if (w == L"--ss-loudness-exam") { return RunSsLoudnessExam(); }   // R1416
        else if (w == L"--n64-loudness-exam") { return RunN64LoudnessExam(); }   // R1417
        else if (w == L"--neogeo-loudness-exam") { return RunNeoGeoLoudnessExam(); }   // R1780
        else if (w == L"--cps2-loudness-exam") { return RunCps2LoudnessExam(); }   // R1781
        else if (w == L"--pan-contract-exam") { return RunPanContractExam(); }   // R1418
        else if (w == L"--gb-rw-loopback-exam") { return RunGbRwLoopbackExam(); }   // R1420
        else if (w == L"--gba-rw-loopback-exam") { return RunGbaRwLoopbackExam(); }   // R1421
        else if (w == L"--nds-rw-loopback-exam") { return RunNdsRwLoopbackExam(); }   // R1423
        else if (w == L"--nds-rwb-loopback-exam") { return RunNdsRwbLoopbackExam(); }   // R1424
        else if (w == L"--nds-vram-exam") { return RunNdsVramExam(); }   // R1457
        else if (w == L"--nds-dualscreen-exam") { return RunNdsDualScreenExam(); }   // R1467
    else if (w == L"--nds-render-exam") { ndsRenderExam = true; }   // R1476
        else if (w == L"--sfc-sdsp-exam") { return RunSfcSdspExam(); }   // R1434
        else if (w == L"--sfc-sdsp-brr-exam") { return RunSfcSdspBrrExam(); }   // R1436
        else if (w == L"--sfc-sdsp-env-exam") { return RunSfcSdspEnvExam(); }   // R1437
        else if (w == L"--sfc-sdsp-echo-exam") { return RunSfcSdspEchoExam(); }   // R1438
        else if (w == L"--sfc-sdsp-interp-exam") { return RunSfcSdspInterpExam(); }   // R1440
        else if (w == L"--sfc-sdsp-reg-exam") { return RunSfcSdspRegExam(); }   // R1441
        else if (w == L"--sfc-sdsp-mix-exam") { return RunSfcSdspMixExam(); }   // R1442
        else if (w == L"--sfc-sdsp-fine-exam") { return RunSfcSdspFineExam(); }   // R1443
        else if (w == L"--sfc-sdsp-last-exam") { return RunSfcSdspLastExam(); }   // R1444
        else if (w == L"--sfc-sdsp-clock-exam") { return RunSfcSdspClockExam(); }   // R1446
        else if (w == L"--core-tiers") { return RunCoreTiers(); }   // R1345/R1799: 机器可读的成熟度标签（供 core-tier 闸门）
        else if (w == L"--gb-exam") { return RunGbExam(); }     // R1254
        else if (w == L"--nes-exam") { return RunNesExam(); }   // R1254
        else if (w == L"--psx-exam") { return RunPsxExam(); }   // R1254
        else if (w == L"--c64-exam") { return RunC64Exam(); }   // R1801: C64 MOS 6510 / PLA / PRG / 存档考卷
        else if (w == L"--android-bridge-exam") { return RunAndroidBridgeExam(); }   // R1803: Android 原生桥接核心考卷
        else if (w == L"--android-audio-exam") { return RunAndroidAudioExam(); }     // R1809: Android 48kHz AudioDsp 无锁音频考卷
        else if (w == L"--core-contract") { return RunCoreContract(); }   // R1255
        else if (w == L"--save-contract") { return RunSaveContract(); }   // R1259
        else if (w == L"--yeng-selfcheck") { return RunYengSelfCheck(); }   // R1271
        else if (w == L"--md-fm-exam") { return RunMdFmExam(); }   // R1280
        else if (w == L"--md-fm-reg-exam") { return RunMdFmRegExam(); }   // R1281
        else if (w == L"--md-eg-exam") { return RunMdEgExam(); }   // R1282
        else if (w == L"--md-fb-pan-exam") { return RunMdFbPanExam(); }   // R1283
        else if (w == L"--md-ssg-exam") { return RunMdSsgExam(); }   // R1284
        else if (w == L"--neogeo-exam") { return RunNeoGeoExam(); }   // R1286
        else if (w == L"--neogeo-status") { return RunNeoGeoStatus(); }   // R1286
        else if (w == L"--neogeo-cpu-exam") { return RunNeoGeoCpuExam(); }   // R1287
        else if (w == L"--neogeo-video-exam") { return RunNeoGeoVideoExam(); }   // R1288
        else if (w == L"--neogeo-sprite-exam") { return RunNeoGeoSpriteExam(); }   // R1289
        else if (w == L"--neogeo-adpcm-exam") { return RunNeoGeoAdpcmExam(); }   // R1290
        else if (w == L"--neogeo-cart-exam") { return RunNeoGeoCartExam(); }   // R1291
        else if (w == L"--neogeo-boot-exam") { return RunNeoGeoBootExam(); }   // R1292
        else if (w == L"--neogeo-fm-exam") { return RunNeoGeoFmExam(); }   // R1293
        else if (w == L"--neogeo-irq-exam") { return RunNeoGeoIrqExam(); }   // R1294
        else if (w == L"--cps2-exam") { return RunCps2Exam(); }   // R1296
        else if (w == L"--cps2-status") { return RunCps2Status(); }   // R1296
        else if (w == L"--neogeo-eg-exam") { return RunNeoGeoEgExam(); }   // R1298
        else if (w == L"--cps2-cpu-exam") { return RunCps2CpuExam(); }   // R1299
        else if (w == L"--cps2-video-exam") { return RunCps2VideoExam(); }   // R1301
        else if (w == L"--cps2-sprite-exam") { return RunCps2SpriteExam(); }   // R1302
        else if (w == L"--cps2-qsound-exam") { return RunCps2QsoundExam(); }   // R1303
        else if (w == L"--cps2-irq-exam") { return RunCps2IrqExam(); }   // R1304
        else if (w == L"--cps2-rowpri-exam") { return RunCps2RowPriExam(); }   // R1316
        else if (w == L"--neogeo-pan-exam") { return RunNeoGeoPanExam(); }   // R1317
        else if (w == L"--neogeo-shot") { return RunNeoGeoShot(); }   // R1288
        else if (w == L"--save-probe") {                        // R1239
            if (i + 1 < argc) {
                char b[64] = { 0 };
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr);
                saveProbeId = b;
            } else {
                std::printf("用法：--save-probe <核 id>\n");
                return 2;
            }
        }
        else if (w == L"--reset-probe") {                       // R1238
            if (i + 1 < argc) {
                char b[64] = { 0 };
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr);
                resetProbeId = b;
            } else {
                std::printf("用法：--reset-probe <核 id>\n");
                return 2;
            }
        }
        else if (w == L"--config-migrate") { return RunConfigMigrate(); }   // ★ 第 273 轮
        else if (w == L"--cover-scan") { int fr = 180; if (i + 1 < argc && argv[i + 1][0] != L'-') fr = _wtoi(argv[++i]); return RunCoverScan(fr); }   // ★ 第 274 轮
        else if (w == L"--library-scan") { return RunLibraryScan(false); }   // ★ 第 279 轮
        else if (w == L"--library-prune") { return RunLibraryScan(true); }  // ★ 第 279 轮
        else if (w == L"--saves-export") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); savesMode = 1; savesPath = b; } }   // ★ 第 272 轮
        else if (w == L"--saves-import") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); savesMode = 2; savesPath = b; } }
        else if (w == L"--crash-copy")   { return RunCrashReport(true); }
        else if (w == L"--crash-view") {     // ★ 第 288 轮：--crash-view <模块>
            if (i + 1 < argc) { char b[64] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr); g_crashFilter = b; }
            return RunCrashReport(false);
        }
        else if (w == L"--crash-exam") { return RunCrashExam(); }   // ★ 第 288 轮
        else if (w == L"--window-exam") { return RunWindowExam(); }   // ★ 第 292 轮
        else if (w == L"--record-exam") { return RunRecordExam(); }   // ★ 第 296 轮
        else if (w == L"--doctor") {   // ★ 第 315 轮：环境自检
            // ★ 第 516/542 轮：可跟 --json 与 --summary-only（顺序随意）
            bool dJson = false, dSum = false, dHelp = false;
            for (;;) {
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--json")) { dJson = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--summary-only")) { dSum = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--help")) { dHelp = true; i++; continue; }
                break;
            }
            // ★ 第 559 轮：未知开关报错
            if (!dHelp && i + 1 < argc && argv[i + 1][0] == L'-' && argv[i + 1][1] == L'-') {
                SetConsoleOutputCP(CP_UTF8);
                char ub3[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, ub3, 255, nullptr, nullptr);
                printf("未知开关: %s（跑 hmds.exe --doctor --help 看全部开关与示例）\n", ub3);
                return 1;
            }
            if (dHelp) {
                SetConsoleOutputCP(CP_UTF8);
                printf("用法: --doctor [--json] [--summary-only]\n");
                printf("  （无参数）    14 项环境自检；在包目录里还会顺手校一遍 MANIFEST.txt\n");
                printf("  --json           机读结果（pass/warn/fail/items[]/packageCheck（含 manifest）/perf/consistent）\n");
                printf("  --summary-only   只输出一行摘要（与 JSON 的 summary 逐字相同）\n");
                printf("示例:\n");
                printf("  hmds.exe --doctor                     （14 项自检；在包目录里还会校一遍 MANIFEST.txt）\n");
                printf("  hmds.exe --doctor --summary-only      （只回一行结论，可贴日志）\n");
                printf("  hmds.exe --doctor --json              （机读：items[] + packageCheck + perf + consistent）\n");
                return 0;
            }
            return RunDoctor(dJson, dSum);
        }
        else if (w == L"--n64-status") { return RunN64Status(); }   // ★ 第 328 轮
        else if (w == L"--check-rom") {   // ★ 第 352 轮：ROM 预检
            if (i + 1 >= argc) { printf("用法: --check-rom <ROM 文件>\n"); return 1; }
            char b[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            bool js = false;
            if (i + 1 < argc && wcscmp(argv[i + 1], L"--json") == 0) { js = true; i++; }
            return RunCheckRom(b, js);
        }
        else if (w == L"--dos-status") { return RunDosStatus(); }   // ★ 第 344 轮
        else if (w == L"--ss-status") { return RunSsStatus(); }     // ★ R594
        else if (w == L"--cps1-status") { return RunCps1Status(); } // ★ R597
        else if (w == L"--sms-status") { return RunSmsStatus(); }   // ★ R604
        else if (w == L"--scd-check") { return RunScdSelfCheck(); } // ★ R632
        else if (w == L"--sfc-status") { return RunSfcStatus(); }   // ★ 第 346 轮
        else if (w == L"--gba-status") { return RunGbaStatus(); }   // ★ 第 348 轮
        else if (w == L"--gb-status")  { return RunGbStatus(); }    // ★ 第 348 轮
        else if (w == L"--perf-bench") {   // ★ 第 306 轮：渲染基准
            int it = 30;
            if (i + 1 < argc && argv[i + 1][0] != L'-') it = _wtoi(argv[++i]);
            // ★ 第 444 轮：--bench-only sweep,filters,percore（只跑其中几张表）
            if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--bench-only") && i + 2 < argc) {
                char b[96] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 2], -1, b, 95, nullptr, nullptr);
                g_benchOnly = b;
                i += 2;
            }
            g_disp = DisplayConfig();          // 用默认显示设置跑基准，保证可比
            return RunPerfBench(it);
        }
        else if (w == L"--av-offset") {   // ★ 第 303 轮：命令行设音视频偏移（ms，±200）
            if (i + 1 < argc) {
                int ms = _wtoi(argv[++i]);
                if (ms > 200) ms = 200;
                if (ms < -200) ms = -200;
                g_disp.avOffsetMs = ms;
                LOGI("显示: --av-offset ⇒ %d ms", ms);
                printf("音视频偏移: %d ms（本次运行生效；要持久化请在设置面板里调）\n", ms);
                return 0;
            }
            printf("用法: --av-offset <毫秒>（-200..200）\n");
            return 1;
        }
        else if (w == L"--audio-latency") {   // ★ 第 297 轮：音频延迟自测（读 audio.json 的缓冲值）
            SetConsoleOutputCP(CP_UTF8);
            int bufMs = 0, ahead = 0;
            {
                FILE* f = FileOpenUTF8("audio.json", "rb");
                if (f) {
                    char line[512];
                    while (fgets(line, sizeof(line), f)) {
                        const char* k1 = strstr(line, "\"bufferMs\"");
                        if (k1) bufMs = atoi(k1 + 10 + 1);
                        const char* k2 = strstr(line, "\"writeAheadMs\"");
                        if (k2) ahead = atoi(k2 + 13 + 1);
                    }
                    fclose(f);
                }
            }
            const int sug = AudioSuggestedOffsetMs(bufMs, ahead);
            printf("音频延迟自测：缓冲 %d ms + 写前 %d ms ⇒ 建议 av-offset %d ms\n", bufMs, ahead, sug);
            printf("%s\n", AudioLatencyAdvice(g_disp.avOffsetMs, sug).c_str());
            LOGI("音频: 延迟自测 缓冲 %d 写前 %d 建议 %d 当前 %d", bufMs, ahead, sug, g_disp.avOffsetMs);
            return 0;
        }
        else if (w == L"--audio-latency-exam") { return RunAudioLatencyExam(); }   // ★ 第 297 轮
        else if (w == L"--bundle-exam") { return RunBundleExam(); }   // ★ 第 298 轮
        else if (w == L"--i18n-cover-exam") { return RunI18nCoverExam(); }   // ★ 第 299 轮
        else if (w == L"--i18n-cover") {   // ★ 第 299 轮：多语言覆盖检查
            SetConsoleOutputCP(CP_UTF8);
            std::vector<int> miss, over;
            const int nm = I18nMissingCount(&miss);
            const int no = I18nOverBudgetCount(&over);
            printf("多语言覆盖：共 %d 条，缺译文 %d 条，超预算 %d 条\n", (int)S_COUNT, nm, no);
            for (int id : miss) printf("  缺: %s\n", I18nIdName((StrId)id));
            for (int id : over)
                printf("  超预算: %s（英文 %d 字节 > 预算 %d）\n",
                       I18nIdName((StrId)id), (int)strlen(T((StrId)id)), I18nBudget((StrId)id));
            LOGI("多语言: 缺 %d 超预算 %d（共 %d）", nm, no, (int)S_COUNT);
            return (nm == 0 && no == 0) ? 0 : 2;
        }
        else if (w == L"--keymap-conflicts") {   // ★ 第 295 轮：打印快捷键冲突
            SetConsoleOutputCP(CP_UTF8);
            std::vector<std::string> groups;
            const int n = g_keys.Conflicts(&groups);
            printf("快捷键冲突：%d 组\n", n);
            for (const std::string& g2 : groups) printf("  %s\n", g2.c_str());
            LOGI("快捷键: 冲突 %d 组", n);
            return 0;
        }
        else if (w == L"--keymap-set") {         // ★ 第 295 轮：--keymap-set <动作id>=<VK十进制>
            SetConsoleOutputCP(CP_UTF8);
            if (i + 1 >= argc) { printf("用法: --keymap-set action=VK\n"); return 1; }
            char b[128] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 127, nullptr, nullptr);
            std::string spec(b);
            const size_t eq = spec.find('=');
            if (eq == std::string::npos) { printf("用法: --keymap-set action=VK\n"); return 1; }
            const std::string id = spec.substr(0, eq);
            const int vk = atoi(spec.c_str() + eq + 1);
            KeyAction act = KA_NONE;
            for (const KeyBinding& kb : g_keys.Bindings()) if (id == kb.id) act = kb.action;
            if (act == KA_NONE) { printf("未知动作: %s\n", id.c_str()); return 1; }
            const KeyBinding* owner = g_keys.Bind(act, vk);
            if (owner) {
                printf("改键被拒：%s 已被「%s」占用\n", KeyShortName(vk).c_str(), owner->name ? owner->name : "?");
                LOGW("快捷键: %s=%s 被「%s」占用", id.c_str(), KeyShortName(vk), owner->name ? owner->name : "?");
                return 2;
            }
            g_keys.Save(KeyMap::DefaultPath());
            printf("已改键：%s=%s（已存 keymap.json）\n", id.c_str(), KeyShortName(vk).c_str());
            LOGI("快捷键: %s ⇒ %s", id.c_str(), KeyShortName(vk).c_str());
            return 0;
        }
        else if (w == L"--slots-exam") { return RunSlotsExam(); }   // ★ 第 291 轮
        else if (w == L"--slots") {   // ★ 第 291 轮：打印即时存档槽位表
            SetConsoleOutputCP(CP_UTF8);
            const std::vector<SlotInfo> all = ScanAllSlots();
            int have = 0;
            printf("即时存档槽（ROM: %s）\n", g_curRomPath.empty() ? "(未载入)" : g_curRomPath.c_str());
            for (const SlotInfo& si : all) {
                printf("%s\n", SlotLine(si, si.index == g_stateSlot).c_str());
                if (si.exists) have++;
            }
            printf("共 %d 个槽，已用 %d 个\n", kStateSlots, have);
            LOGI("槽位: 已用 %d/%d", have, kStateSlots);
            return 0;
        }
        else if (w == L"--log-filter") {   // ★ 第 258 轮：只保留指定模块（逗号分隔，如 "显示,音频"）
            if (i + 1 < argc) {
                char b[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 255, nullptr, nullptr);
                LogSetFilter(b);
            }
        }
        else if (w == L"--log-redact") { LogSetRedact(true); }   // ★ 第 269 轮：日志里绝对路径替换成 <path>
        else if (w == L"--log-level") {   // ★ 第 256 轮：debug/info/warn/error
            if (i + 1 < argc) {
                char b[32] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 31, nullptr, nullptr);
                LogLevel lv;
                if (LogLevelFromName(b, &lv)) LogSetLevel(lv);
                else LOGW("日志: 未知级别「%s」（可用 debug/info/warn/error）", b);
            }
        }
else if (w == L"--fullscreen") { startFullscreen = true; }   // ★ 第 231 轮
        // ★ 第 62 轮：内置金手指模块 CLI
        else if (w == L"--cheat-load") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); cheatDat = b; } }
        else if (w == L"--cheat-core-test") { cheatCoreTest = true; }   // ★ 第 103 轮：金手指全核自测
        else if (w == L"--cheat-game") { if (i + 1 < argc) { char b[16] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 15, nullptr, nullptr); cheatGame = b; } }
        else if (w == L"--cheat-list") { cheatList = true; }
        else if (w == L"--cheat-dry")  { cheatDry = true; }
        else if (w == L"--cheat-on")   { if (i + 1 < argc) { char b[64] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr); cheatOn = b; } }
        else if (w == L"--cheat-apply") { if (i + 1 < argc) cheatApplyFrame = _wtoi(argv[++i]); }
        else if (w == L"--cheat-cfg") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); cheatCfg = b; g_cheatCfgPath = b; } }
        else if (w == L"--cheat-export") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); cheatExport = b; } }
        else if (w == L"--cheat-import") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); cheatImport = b; } }   // ★ 第 255 轮
        else if (w == L"--state-check") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); stateCheckPath = b; } }   // ★ 第 261 轮
        else if (w == L"--cheat-find") { if (i + 1 < argc) { char b[32] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 31, nullptr, nullptr); cheatFind = b; } }
        else if (w == L"--wav") {   // ★ 第 60 轮：导出 SPU 混音结果为 16 位立体声 WAV（32768 Hz）
            char wbuf[512] = {0};
            if (i + 1 < argc) {
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, wbuf, 511, nullptr, nullptr);
                wavPath = wbuf;
                playWavPath = wbuf;    // ★ 第 138 轮：同一路径也交给通用导出（--play 任意核）
            }
        }
        else if (w == L"--shot") {   // 第 25 轮：测试结束后把 RenderScreens 结果写成 256x384 BMP
            char buf[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
            shotPath = buf;
        }
        else if (w == L"--shot-png") {   // 当前画布 PNG（含高清布局）
            char buf[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
            shotPngPath = buf;
        }
        // ★ 第 65 轮：UI 外壳离屏验收
        //   --ui-shot <前缀>  ⇒ 生成 4 张 512×768 BMP：<前缀>.bmp（主界面）、
        //                        <前缀>_settings.bmp、<前缀>_slide.bmp（面板动画中）、<前缀>_cheats.bmp
        //   --ui-theme <文件> ⇒ 载入 JSON 风格主题（缺省自动找 ./theme.json）
        else if (w == L"--ui-shot") {
            char buf[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
            uiShot = buf;
        }
        else if (w == L"--ui-theme") {
            char buf[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
            uiTheme = buf;
        }
        else if (w == L"--ui-cheat-n") { uiCheatShow = _wtoi(argv[++i]); }
        // ★ 第 67 轮：--ui-sim <前缀> [帧数] —— 用真实按键注入（keybd_event）离屏跑**窗口路径**，
        //   并导出后缓冲 BMP ⇒ 窗口代码路径（UiUpdate 交互 + 动画 + ShellDraw 叠加 + 上屏前缓冲）可自动验收。
        else if (w == L"--ui-sim") {
            char buf[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
            uiSim = buf;
            if (i + 1 < argc && argv[i+1][0] != L'-') uiSimFrames = _wtoi(argv[++i]);
        }
        // ★ 第 66 轮：存档（AUX SPI 备份芯片 + .sav 落盘）
        else if (w == L"--sav") {
            char buf[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
            savPath = buf;
        }
        else if (w == L"--sav-none")     { savNone = true; }        // 不读也不写（排除存档干扰 A/B）
        else if (w == L"--sav-selftest") { savSelftest = true; }    // 设备自检（写/读回/RDID）
        else if (w == L"--sav-save")     { savSave = true; }        // 结束时无条件落盘
        else if (w == L"--sav-kb")       { savKb = _wtoi(argv[++i]); }
        else if (w == L"--sav-addr")     { g_nds.saveAddrBytesCfg = _wtoi(argv[++i]); }   // 地址字节数（默认 3）
        // ★ 第 67 轮：--exit-after <毫秒> —— 窗口模式跑到指定时长后自动退出（供自动化验收真实窗口路径）
        else if (w == L"--exit-after" && i + 1 < argc) { exitAfterMs = _wtoi(argv[++i]); }
        // ★ 第 70 轮：--state-save <路径> <帧>（测试模式到该帧保存）/ --state-load <路径>（启动时装入）
        else if (w == L"--state-save") {
            char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); stateSavePath = b;
            stateSaveFrame = _wtoi(argv[++i]);
        }
        else if (w == L"--state-load") {
            char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); stateLoadPath = b;
        }
        // ★ 第 72 轮：--scan-init/-eq/-gt/-lt/-same <状态文件> [值] [size] [基线文件]
        else if (w == L"--scan-init") {
            char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            scanPath = b; scanMode = 4;
        }
        else if (w == L"--scan-eq") {
            char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            scanPath = b; scanMode = 0; scanVal = (u32)wcstoul(argv[++i], nullptr, 0);
            if (i + 1 < argc && argv[i+1][0] != L'-') scanSize = _wtoi(argv[++i]);
        }
        else if (w == L"--scan-gt") { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); scanPath = b; scanMode = 1; }
        else if (w == L"--scan-lt") { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); scanPath = b; scanMode = 2; }
        else if (w == L"--scan-same") { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); scanPath = b; scanMode = 3; }
        // ★ 第 73 轮：--scan-verify <状态文件>（装载候选进写监视，跑完出报告）/ --scan-to-ar <状态文件> <输出.txt> [名称]
        else if (w == L"--scan-verify") {
            char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); scanVerifyPath = b;
        }
        else if (w == L"--scan-to-ar") {
            char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); scanArPath = b;
            char b2[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b2, 511, nullptr, nullptr); scanArPath = b;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b3[256] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b3, 255, nullptr, nullptr); scanArName = b3; }
        }
        // ★ 第 74 轮：金手指长期记忆库
        //   离线（不需 ROM）：--mem-list / --mem-find <关键字> / --mem-export-ar <文件> / --mem-selftest
        //   在线（配合 --test）：--mem-add <状态文件> [功能名] / --mem-import[-all] / --mem-check
        else if (w == L"--mem-lib") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); memLibPath = b; }
        }
        else if (w == L"--mem-list") { memList = true; }
        else if (w == L"--mem-selftest") { memSelfTestOn = true; }
        else if (w == L"--mem-find") {
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[256] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 255, nullptr, nullptr); memFind = b; }
        }
        else if (w == L"--mem-export-ar") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); memExportPath = b; }
        }
        else if (w == L"--mem-add") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); memAddPath = b; }
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b2[256] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b2, 255, nullptr, nullptr); memFeature = b2; }
        }
        else if (w == L"--mem-add-max") { if (i + 1 < argc) memAddMax = _wtoi(argv[++i]); }
        else if (w == L"--mem-import") { memImport = true; }
        else if (w == L"--mem-import-all") { memImport = memImportAll = true; }
        else if (w == L"--mem-check") { memCheck = true; }
        else if (w == L"--mem-dump") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); memDumpPath = b; }
        }
        else if (w == L"--mem-control") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); memControlPath = b; }
        }
        // ★ 第 75 轮：GBA 核心开关
        else if (w == L"--gba") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbaRom = b; coreGba = true; }
        }
        else if (w == L"--core") {
            if (i + 1 < argc) { char b[16] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 15, nullptr, nullptr); coreGba = !strcmp(b, "gba"); }
        }
        else if (w == L"--gba-selftest") {
            gbaSelfTest = true; coreGba = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbaExpect = b; }
        }
        else if (w == L"--gba-shot") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbaShot = b; }
        }
        else if (w == L"--gba-frames") { if (i + 1 < argc) gbaFrames = _wtoi(argv[++i]); }
        else if (w == L"--gba-keys") { if (i + 1 < argc) { gbaKeys = (u16)_wtoi(argv[++i]); gbaKeysGiven = true; } }
        else if (w == L"--gba-sav") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbaSavPath = b; } }
        else if (w == L"--gba-wav") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbaWavPath = b; } }
        else if (w == L"--gba-sav-none") { gbaSavNone = true; }
        else if (w == L"--gba-backup") {
            if (i + 1 < argc) { char b[64] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr); gbaBackupName = b; }
        }
        else if (w == L"--gba-savmode") { if (i + 1 < argc) gbaSavMode = _wtoi(argv[++i]); }
        else if (w == L"--gb") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbRom = b; coreGb = true; }
        }
        else if (w == L"--gb-selftest") {
            gbSelfTest = true; coreGb = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbExpect = b; }
        }
        else if (w == L"--gb-frames") { if (i + 1 < argc) gbFrames = _wtoi(argv[++i]); }
        else if (w == L"--gb-wav") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); gbWavPath = b; } }
        else if (w == L"--nes") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); nesRom = b; coreNes = true; } }
        else if (w == L"--nes-nestest") { nesNestest = true; coreNes = true; }
        else if (w == L"--nes-steps") { if (i + 1 < argc) nesSteps = _wtoi(argv[++i]); }
        else if (w == L"--md") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); mdRom = b; coreMd = true; } }
        else if (w == L"--md-exam") { mdExam = true; coreMd = true; }
        else if (w == L"--md-vdp-exam") {   // ★ 第 95 轮：VDP 渲染考卷（内置场景注入 + fbMd 像素校验）
            mdVdpExam = true; coreMd = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); mdExpect = b; }
        }
        else if (w == L"--md-z80-exam") { mdZ80Exam = true; coreMd = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); mdExpect = b; } }
        else if (w == L"--md-psg-exam") { mdPsgExam = true; coreMd = true; }
        else if (w == L"--pce-exam") { mdPceExam = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); mdExpect = b; } }
        else if (w == L"--pce-vdc-exam") { mdPceVdcExam = true; }
        else if (w == L"--pce-psg-exam") { mdPcePsgExam = true; }
        else if (w == L"--wsc-exam") { wscExam = true; }
        else if (w == L"--wsc-snd-exam") { wscSndExam = true; }
        else if (w == L"--ss-dump") {   // R1620: 诊断
            char b[512] = {0};
            const char* rr = "samples/ss-demo.bin";
            if (i + 1 < argc) { WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 512, nullptr, nullptr); rr = b; }
            int fr = (i + 1 < argc) ? _wtoi(argv[++i]) : 60;
            return RunSsDumpCli(rr, fr);
        }
        else if (w == L"--ss-exam") { ssExam = true; }   // ★ R573
        else if (w == L"--ss-vdp2-exam") { ssVdp2Exam = true; }   // ★ R574
        else if (w == L"--ss-dma-exam") { ssDmaExam = true; }     // ★ R576
        else if (w == L"--ss-cd-exam") { ssCdExam = true; }       // ★ R593
        else if (w == L"--ss-state-exam") { ssStateExam = true; } // ★ R595
        else if (w == L"--cps1-state-exam") { cps1StateExam = true; } // ★ R598
        else if (w == L"--sms-exam") { smsExam = true; }            // ★ R602
    else if (w == L"--psx-cpu-exam") { psxCpuExam = true; }   // R991
    else if (w == L"--psx-sample") { psxSample = true; }   // R994
    else if (w == L"--psx-gte-exam") { psxGteExam = true; }   // R1001
    else if (w == L"--psx-gte-mx-exam") { psxGteMxExam = true; }   // R1463
    else if (w == L"--psx-gpu-exam") { psxGpuExam = true; }   // R1006
    else if (w == L"--psx-spu-exam") { psxSpuExam = true; }   // R1027
    else if (w == L"--psx-cd-exam") { psxCdExam = true; }   // R1031
    else if (w == L"--psx-status") { psxStatus = true; }   // R1033
    else if (w == L"--psx-demo") { psxDemo = true; }   // R1043
    else if (w == L"--psx-save-test") { psxSaveTest = true; }   // R1077
    else if (w == L"--psx-sweep") { psxSweep = true; }   // R1108
    else if (w == L"--psx-wav") { psxWav = true; }   // R1111
    else if (w == L"--msx-exam") { msxExam = true; }   // R1142
    else if (w == L"--msx-sample") { msxSample = true; }   // R1142
    else if (w == L"--msx-audio") {                        // R1243
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            msxAudioRom = b;
        } else {
            std::printf("用法：--msx-audio <rom> [frames]\n");
            return 2;
        }
    }
    else if (w == L"--zx-sample") { zxSample = true; }      // R1243
    else if (w == L"--msx-status") { msxStatus = true; }   // R1157
    else if (w == L"--claim-audit") { claimAudit = true; }   // R1158
    else if (w == L"--zx-exam") { zxExam = true; }   // R1181
    else if (w == L"--zx-status") { zxStatus = true; }   // R1197
    else if (coreGenKind == 0 && [&]() -> bool {           // R1210: 先查通用命令表
        for (size_t gi = 0; gi < sizeof(kGenericCmds) / sizeof(kGenericCmds[0]); gi++) {
            if (w == kGenericCmds[gi].flag) {
                coreGenId = kGenericCmds[gi].id;
                coreGenKind = kGenericCmds[gi].kind;
                if (i + 1 < argc) {
                    char b[512] = { 0 };
                    WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
                    coreGenRom = b;
                }
                if (i + 1 < argc) {
                    const wchar_t* nx = argv[i + 1];
                    bool digits = (nx[0] != L'-');
                    for (const wchar_t* q = nx; digits && *q; q++)
                        if (*q < L'0' || *q > L'9') digits = false;
                    if (digits) coreGenFrames = _wtoi(argv[++i]);
                }
                return true;
            }
        }
        return false;
    }()) { }
    else if (w == L"--md-status") { coreStatusId = "md"; }    // R1209
    else if (w == L"--pce-status") { coreStatusId = "pce"; }  // R1209
    else if (w == L"--wsc-status") { coreStatusId = "wsc"; }  // R1209
    else if (w == L"--nes-status") { coreStatusId = "nes"; }  // R1209
    else if (w == L"--nds-status") { coreStatusId = "nds"; }  // R1209
    else if (w == L"--zx-audio") {   // R1207: --zx-audio <rom> [frames]
        zxAudio = true;
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            zxAudioRom = b;
        }
        if (i + 1 < argc) {
            // 下一个是数字才当帧数（否则可能是别的参数）
            const wchar_t* nx = argv[i + 1];
            bool digits = (nx[0] != L'-');
            for (const wchar_t* q = nx; digits && *q; q++) if (*q < L'0' || *q > L'9') digits = false;
            if (digits) zxAudioFrames = _wtoi(argv[++i]);
        }
    }
    else if (w == L"--zx-soak") {   // R1185: --zx-soak <rom> [frames]
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            zxSoak = b;
            if (i + 1 < argc && argv[i + 1][0] != L'-') zxRtFrames = _wtoi(argv[++i]);
        }
    }
    else if (w == L"--zx-roundtrip") {   // R1185: --zx-roundtrip <rom> <file> [frames]
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            zxRoundTrip = b;
            if (i + 1 < argc) {
                char b2[512] = { 0 };
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b2, 511, nullptr, nullptr);
                zxRtFile = b2;
            }
            if (i + 1 < argc && argv[i + 1][0] != L'-') zxRtFrames = _wtoi(argv[++i]);
        }
    }
    else if (w == L"--zx-rom-test") {   // R1183
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            zxRomTest = b;
        }
    }
    else if (w == L"--msx-roundtrip") {   // R1174: --msx-roundtrip <rom> <file> [frames]
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            msxRoundTrip = b;
            if (i + 1 < argc) {
                char b2[512] = { 0 };
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b2, 511, nullptr, nullptr);
                msxRtFile = b2;
            }
            if (i + 1 < argc && argv[i + 1][0] != L'-') msxSoakFrames = _wtoi(argv[++i]);
        }
    }
    else if (w == L"--msx-soak") {   // R1172: --msx-soak <rom> [frames]
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            msxSoak = b;
            if (i + 1 < argc && argv[i + 1][0] != L'-') msxSoakFrames = _wtoi(argv[++i]);
        }
    }
    else if (w == L"--msx-rom-test") {   // R1149
        if (i + 1 < argc) {
            char b[512] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr);
            msxRomTest = b;
        }
    }
    else if (w == L"--psx-demo-wav") { psxDemoWav = true; }   // R1114
    else if (w == L"--psx-pad-exam") { psxPadExam = true; }   // R1053
        else if (w == L"--sms-state-exam") { smsStateExam = true; }     // ★ R605
        else if (w == L"--cps1-exam") { cps1Exam = true; }        // ★ R578
        else if (w == L"--cps1-z80-exam") { cps1Z80Exam = true; } // ★ R579
        else if (w == L"--cps1-oki-exam") { cps1OkiExam = true; } // ★ R584
        else if (w == L"--sfc-exam") { sfcExam = true; }
        else if (w == L"--spc-exam") { spcExam = true; }
        else if (w == L"--sfc-snd-exam") { sfcSndExam = true; }
        else if (w == L"--sfc-video-exam") { sfcVideoExam = true; }
        else if (w == L"--sfc-hdma-exam") { sfcHdmaExam = true; }
        else if (w == L"--sfc-irq-exam") { sfcIrqExam = true; }
        else if (w == L"--sfc-sav-exam") { sfcSavExam = true; }
        else if (w == L"--sfc-state-exam") { sfcStateExam = true; }
        else if (w == L"--spc-difftest") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); spcDiffPath = b; } }
        // ★ 第 107 轮：SFC 逐指令外部对拍（SingleStepTests/65816 v1 的 *.e.json / *.n.json）
        else if (w == L"--sfc-cputest") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); sfcCpuTestPath = b; }
        }
        else if (w == L"--sfc-cputest-limit") { if (i + 1 < argc) sfcCpuTestLimit = _wtoi(argv[++i]); }
        else if (w == L"--sfc-cputest-skip-known") { sfcCpuTestSkipKnown = true; }   // ★ 第 330 轮
        // ★ 第 474 轮：--sfc-case <目录> <用例名>
        else if (w == L"--sfc-case") {
            if (i + 2 >= argc) { printf("用法: --sfc-case <语料目录> <用例名>\n"); return 1; }
            char cb1[512] = {0}, cb2[256] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, cb1, 511, nullptr, nullptr);
            WideCharToMultiByte(CP_UTF8, 0, argv[i + 2], -1, cb2, 255, nullptr, nullptr);
            i += 2;
            return RunSfcCase(cb1, cb2);
        }
        else if (w == L"--play") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); playRom = b; } }
        else if (w == L"--play-frames") { if (i + 1 < argc) playFrames = _wtoi(argv[++i]); }
        else if (w == L"--play-shot") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); playShot = b; } }
        else if (w == L"--play-pulse") {   // ★ 第 102 轮：无头按键脉冲（推进对话/菜单）
            if (i + 1 < argc) pulseKey = (int)wcstoul(argv[++i], nullptr, 0);
            if (i + 1 < argc && argv[i+1][0] != L'-') pulseOn = _wtoi(argv[++i]);
            if (i + 1 < argc && argv[i+1][0] != L'-') pulseOff = _wtoi(argv[++i]);
        }
        else if (w == L"--play-touch") {   // ★ 第 102 轮：无头触摸注入（x,y[,起始帧[,持续帧]]）
            if (i + 1 < argc) { swscanf(argv[++i], L"%d,%d,%d,%d", &touchX, &touchY, &touchFrom, &touchDur); }
        }
        else if (w == L"--play-core") { if (i + 1 < argc) { char b[64] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr); playCoreId = b; } }
        else if (w == L"--nes-ppu-exam") {
            nesPpuExam = true; coreNes = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); nesPpuExpect = b; }
        }
        else if (w == L"--gba-sav-save") { gbaSavSave = true; }
        else if (w == L"--gba-keyat") {
            if (i + 2 < argc && gbaKeyAtN < 8) {
                gbaKeyAtFrame[gbaKeyAtN] = _wtoi(argv[++i]);
                gbaKeyAtMask[gbaKeyAtN] = (u16)_wtoi(argv[++i]);
                gbaKeyAtN++;
            }
        }
        // ★ 第 124 轮：--play-hash —— --play 结束后打印**帧缓冲**哈希（各核渲染闸门）
        else if (w == L"--play-hash") { playHash = true; }
        else if (w == L"--play-dump3d") { playDump3d = true; if (i + 1 < argc) playDump3dPath = argv[++i]; }   // R1627
        else if (w == L"--play-debug") { playDebug = true; }
        else if (w == L"--play-stat") { playStat = true; }
        // ★ 第 126 轮：显示设置覆盖（文件 display.json 为持久化，命令行只覆盖本次运行）
        else if (w == L"--display-mode") {
            if (i + 1 < argc) { const wchar_t* v = argv[++i]; dispModeOv = (v && !wcscmp(v, L"fit")) ? 0 : 1; }
        }
        else if (w == L"--display-filter") {
            if (i + 1 < argc) { const wchar_t* v = argv[++i]; dispFilterOv = (v && !wcscmp(v, L"linear")) ? 1 : 0; }
        }
        else if (w == L"--display-scanline") {
            if (i + 1 < argc) { dispScanOv = _wtoi(argv[++i]); }
        }
        else if (w == L"--nds-hd-scan" || w == L"--nds-hd-pack") {
            char path[2048] = {};
            if (i + 1 >= argc || !WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, path, sizeof(path), nullptr, nullptr) || !*path) return 2;
            if (w == L"--nds-hd-pack") ndshd::ConfigureRoot(path);
            else {
                ndsHdScan = path;
                ndshd::EnableScan();
            }
        }
        else if (w == L"--nds-hd") {
            if (i + 1 < argc) {
                ndsHdScaleOv = _wtoi(argv[++i]);
                if (ndsHdScaleOv < 1) ndsHdScaleOv = 1;
            }
        }
        else if (w == L"--display-save") { dispSaveCfg = true; }
        else if (w == L"--display-exam") { displayExam = true; }
else if (w == L"--color-exam") { colorExam = true; }
else if (w == L"--png-exam") { pngExam = true; }
        else if (w == L"--stats-exam") { statsExam = true; }
        else if (w == L"--state-exam") { stateExam = true; }
        else if (w == L"--library-exam") { libraryExam = true; }
    else if (w == L"--log-exam") { logExam = true; }
    else if (w == L"--cheat-ui-exam") { cheatUiExam = true; }
        else if (w == L"--overlay-exam") { overlayExam = true; }
        else if (w == L"--keymap-exam") { keymapExam = true; }
        else if (w == L"--rewind") { rewindOn = true; }            // ★ 第 137 轮：打开倒带
        else if (w == L"--rewind-exam") { rewindExam = true; }
        else if (w == L"--audio-exam") { audioExam = true; }
        else if (w == L"--replay-exam") { replayExam = true; }
        else if (w == L"--pad-exam") { padExam = true; }
        else if (w == L"--lang") { if (i + 1 < argc) { char b[64] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 63, nullptr, nullptr); langOverride = b; } }   // ★ 第 141 轮
        else if (w == L"--i18n-exam") { i18nExam = true; }
        else if (w == L"--theme-exam") { themeExam = true; }
        else if (w == L"--mem-exam") { memExam = true; }
        else if (w == L"--mem-report") { memReport = true; }
        else if (w == L"--input2p-exam") { input2pExam = true; }
        else if (w == L"--pce-pad-exam") { pcePadExam = true; }
        else if (w == L"--class-exam") { classExam = true; }
        else if (w == L"--zip-exam") { zipExam = true; }
        else if (w == L"--jvm-exam") { jvmExam = true; }
        else if (w == L"--engine-exam") { engineExam = true; }
        else if (w == L"--n64-exam") { n64Exam = true; }
        // ★ 第 467 轮：--rms-verify <目录> —— 只做完整性检查（不打印内容），CI 友好
        //   退出码：0 = 全部可读；2 = 有库读不出来（或目录不存在）；参数错 = 1
        else if (w == L"--rms-verify") {
            SetConsoleOutputCP(CP_UTF8);
            if (i + 1 >= argc) {
                printf("用法: --rms-verify <目录> [--json] [--summary-only]\n");
                printf("  --json           每个库一条 {name, ok, records, badRecord, bytes, err}\uff0c加 worst 与 summary\n");
                printf("  --summary-only   只输出一行摘要（与 JSON 的 summary 逐字相同）\n");
                printf("示例:\n");
                printf("  hmds.exe --rms-verify rms                  （人看：逐库结论 + 实例 + 摘要）\n");
                printf("  hmds.exe --rms-verify rms --summary-only   （只回一行：存档库正常 / 有坏库 / 无法校验）\n");
                printf("  hmds.exe --rms-verify rms --json           （每个库 {name,ok,records,badRecord,bytes,err} + worst）\n");
                return 1;
            }
            char vb[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, vb, 511, nullptr, nullptr);
            const std::string dir = vb;
            // ★ 第 518 轮：--rms-verify <目录> [--json] —— 每个库的 ok/records/badRecord 也机读
            bool vJson = false, vSumOnly = false;
            for (;;) {
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--json")) { vJson = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--summary-only")) { vSumOnly = true; i++; continue; }
                break;
            }
            // ★ 第 559 轮：未知开关报错（与 --verify-package 同样的硬错误）
            if (i + 1 < argc && argv[i + 1][0] == L'-' && argv[i + 1][1] == L'-') {
                SetConsoleOutputCP(CP_UTF8);
                char ub2[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, ub2, 255, nullptr, nullptr);
                printf("未知开关: %s（跑 hmds.exe --rms-verify 看全部开关与示例）\n", ub2);
                return 1;
            }
            std::error_code ec;
            if (!std::filesystem::is_directory(dir, ec)) {
                // ★ 第 567 轮：缺目录这条早退也要与主路径**同一套字段**（§3.7）。
                //   以前 --json 只吐 {dir, ok, err, summary, verdict}：CI 读 stores[] / readable 直接挂，
                //   summary 也与「存档库正常 / 有坏库」不同形。未测项一律 -1（不编 0）。
                const std::string nsum = "无法校验：目录不存在（" + dir + "）";
                if (vSumOnly) {
                    printf("%s\n", nsum.c_str());
                    return 2;
                }
                if (vJson) {
                    printf("{\"dir\": \"%s\", \"ok\": false, \"readable\": -1, \"failed\": -1,"
                           " \"records\": -1, \"worst\": {\"name\": \"\", \"badRecord\": -1,"
                           " \"headerOnly\": false}, \"stores\": [], \"err\": \"目录不存在\","
                           " \"summary\": \"%s\", \"verdict\": 2}\n",
                           JsonEscape(dir).c_str(), JsonEscape(nsum).c_str());
                    return 2;
                }
                printf("RMS 校验: 目录不存在: %s\n", dir.c_str());
                printf("摘要：%s\n", nsum.c_str());
                return 2;
            }
            int files = 0, bad = 0, recs = 0;
            // ★ 第 522 轮：字段与 --rms-info --json 对齐（多一个 bytes）
            struct RmsVRow { std::string name, err; bool ok; int records, badRec; long long bytes; };
            std::vector<RmsVRow> vrows;
            std::vector<std::string> names;
            for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
                if (!e.is_regular_file()) continue;
                const std::string fn = e.path().filename().string();
                if (fn.size() < 5 || fn.substr(fn.size() - 4) != ".rms") continue;
                names.push_back(fn.substr(0, fn.size() - 4));
            }
            std::sort(names.begin(), names.end());
            // ★ 第 514 轮：汇总要能直接回答「哪个库、坏在第几条」
            //   —— 一个 rms/ 里十几个存档时，光说「1 个失败」还得自己翻上面哪一行是 FAIL。
            std::string worstName, headBadName;
            int worstRec = 0, worstCount = 0;
            for (const std::string& nm : names) {
                RmsStore one;
                std::string err;
                if (!one.Open(nm, dir, err)) {
                    if (!vJson && !vSumOnly) printf("[FAIL] %-20s %s\n", nm.c_str(), err.c_str());
                    vrows.push_back(RmsVRow{ nm, err, false, 0, one.LastBadRecord(), 0 });
                    bad++;
                    // 优先报能定位到条的（那个信息量最大）；
                    // 全是头部坏的话才退回「头部就坏」。
                    if (one.LastBadRecord() > 0) {
                        if (worstName.empty()) { worstName = nm; worstRec = one.LastBadRecord(); }
                    } else if (headBadName.empty()) {
                        headBadName = nm;
                    }
                    worstCount++;
                    continue;
                }
                // 逐条读一遍：能读回才算"完好"（截断/长度错都在这暴露）
                int good = 0;
                for (int id = 1; id <= one.NumRecords(); id++) {
                    std::vector<uint8_t> rec;
                    if (one.GetRecord(id, &rec)) good++;
                }
                if (good != one.NumRecords()) {
                    if (!vJson && !vSumOnly) printf("[FAIL] %-20s 记录读回 %d/%d\n", nm.c_str(), good, one.NumRecords());
                    vrows.push_back(RmsVRow{ nm, "记录读回不全", false,
                                             one.NumRecords(), one.LastBadRecord(), 0 });
                    bad++;
                    if (one.LastBadRecord() > 0) {
                        if (worstName.empty()) { worstName = nm; worstRec = one.LastBadRecord(); }
                    } else if (headBadName.empty()) {
                        headBadName = nm;
                    }
                    worstCount++;
                } else {
                    recs += good;
                    files++;
                    long long bsum = 0;
                    for (int id = 1; id <= one.NumRecords(); id++) {
                        std::vector<uint8_t> rec;
                        if (one.GetRecord(id, &rec)) bsum += (long long)rec.size();
                    }
                    vrows.push_back(RmsVRow{ nm, "", true, good, 0, bsum });
                }
            }
            // ★ 第 531 轮：summary（与 --verify-package 同形：好/坏各以固定前缀开头）
            std::string rsum;
            if (bad == 0) {
                rsum = "存档库正常：" + std::to_string(files) + " 个库、共 " +
                       std::to_string(recs) + " 条记录";
            } else if (worstRec > 0) {
                rsum = "有坏库：" + std::to_string(bad) + " 个失败（首个 " +
                       worstName + " 第 " + std::to_string(worstRec) + " 条），可读 " +
                       std::to_string(files) + " 个库 / " + std::to_string(recs) + " 条记录";
            } else {
                rsum = "有坏库：" + std::to_string(bad) + " 个失败（首个 " +
                       headBadName + " 头部就坏），可读 " +
                       std::to_string(files) + " 个库 / " + std::to_string(recs) + " 条记录";
            }
            // ★ 第 543 轮：--summary-only 只吐一行
            if (vSumOnly) {
                printf("%s\n", rsum.c_str());
                return bad == 0 ? 0 : 2;
            }
            if (vJson) {
                printf("{\"dir\": \"%s\", \"readable\": %d, \"failed\": %d, \"records\": %d,"
                       " \"worst\": {\"name\": \"%s\", \"badRecord\": %d, \"headerOnly\": %s},"
                       " \"stores\": [",
                       JsonEscape(dir).c_str(), files, bad, recs,
                       JsonEscape(worstRec > 0 ? worstName : headBadName).c_str(),
                       worstRec, worstRec > 0 ? "false" : "true");
                for (size_t k = 0; k < vrows.size(); k++) {
                    printf("%s{\"name\": \"%s\", \"ok\": %s, \"records\": %d, \"badRecord\": %d,"
                           " \"bytes\": %lld, \"err\": \"%s\"}",
                           k ? ", " : "", JsonEscape(vrows[k].name).c_str(),
                           vrows[k].ok ? "true" : "false", vrows[k].records, vrows[k].badRec,
                           vrows[k].bytes, JsonEscape(vrows[k].err).c_str());
                }
                printf("], \"summary\": \"%s\", \"verdict\": %d}\n",
                       JsonEscape(rsum).c_str(), bad == 0 ? 0 : 2);
                return bad == 0 ? 0 : 2;
            }
            if (bad == 0) {
                printf("RMS 校验: %d 个库可读 / 0 个失败（共 %d 条记录）\n",
                       files, recs);
            } else if (worstRec > 0) {
                printf("RMS 校验: %d 个库可读 / %d 个失败（共 %d 条记录）"
                       "· 首个坏库 %s（第 %d 条）%s\n",
                       files, bad, recs, worstName.c_str(), worstRec,
                       worstCount > 1 ? "（另有坏库，详见上面的 FAIL 行）" : "");
            } else {
                printf("RMS 校验: %d 个库可读 / %d 个失败（共 %d 条记录）"
                       "· 首个坏库 %s（头部就坏，无法定位到条）\n",
                       files, bad, recs, headBadName.c_str());
            }
            // ★ 第 538 轮：与 --verify-package / --doctor 统一，终端也打一行摘要（同一份字符串）
            printf("摘要：%s\n", rsum.c_str());
            return bad == 0 ? 0 : 2;
        }
        // ★ 第 496 轮：--verify-package <目录> —— 出包自校验（清单双向一致 + exe sha256）
        //   退出码：0 = 全对；2 = 有缺失/多余/大小或哈希不符；1 = 参数错
        else if (w == L"--verify-package") {
            if (i + 1 >= argc) {
                SetConsoleOutputCP(CP_UTF8);
                printf("用法: --verify-package <目录> [--json] [--strict] [--manifest <文件>] [--summary-only]\n");
                printf("  --json           机读结果（ok/summary/problems/problemKinds/files/manifestPath/verdict）\n");
                printf("  --strict         把运行产物（emu_log.txt / crash/ …）也算问题\n");
                printf("  --manifest <文件> 用指定清单校验（默认 <目录>/MANIFEST.txt）\n");
                printf("                   缺值 / 后面跟开关都会直接报错（不猜）\n");
                printf("  --summary-only   只输出一行摘要（与 JSON 的 summary 逐字相同）\n");
                printf("示例:\n");
                printf("  hmds.exe --verify-package .                    （人看：清单逐条 + 结论）\n");
                printf("  hmds.exe --verify-package . --summary-only     （一行结论，可直接贴日志）\n");
                printf("  hmds.exe --verify-package . --strict           （连 emu_log.txt 这类运行产物也算问题）\n");
                printf("  hmds.exe --verify-package . --manifest 清单.txt （清单被改名/单独下载时）\n");
                return 1;
            }
            char vpb[1024] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, vpb, 1023, nullptr, nullptr);
            // ★ 第 501/504 轮：可再跟 --json（给 CI）与 --strict（运行产物也算问题），顺序随意
            bool vJson = false, vStrict = false, vSummaryOnly = false;
            std::string vMan;      // ★ 第 517 轮：--manifest <文件>
            for (;;) {
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--json")) { vJson = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--strict")) { vStrict = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--summary-only")) { vSummaryOnly = true; i++; continue; }
                // ★ 第 562 轮：--manifest 缺值 / 值看起来像另一个开关 ⇒ 明确报错
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--manifest")) {
                    if (i + 2 >= argc) {
                        SetConsoleOutputCP(CP_UTF8);
                        printf("--manifest 需要一个文件路径（例：--manifest 清单-1.3.0.txt）\n");
                        return 1;
                    }
                    const wchar_t* mv = argv[i + 2];
                    if (mv[0] == L'-' && mv[1] == L'-') {
                        SetConsoleOutputCP(CP_UTF8);
                        char uvb[256] = {0};
                        WideCharToMultiByte(CP_UTF8, 0, mv, -1, uvb, 255, nullptr, nullptr);
                        printf("--manifest 后面要跟文件路径，不是开关（拿到的是 %s）\n", uvb);
                        return 1;
                    }
                    char mb[1024] = {0};
                    WideCharToMultiByte(CP_UTF8, 0, argv[i + 2], -1, mb, 1023, nullptr, nullptr);
                    vMan = mb;
                    i += 2;
                    continue;
                }
                break;
            }
            // ★ 第 558 轮：未知开关必须报错 —— 以前会被静默忽略，
            //   用户以为 --stirct 生效了，实际跑的是宽松模式。
            if (i + 1 < argc && argv[i + 1][0] == L'-' && argv[i + 1][1] == L'-') {
                SetConsoleOutputCP(CP_UTF8);
                char ub[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, ub, 255, nullptr, nullptr);
                printf("未知开关: %s（跑 hmds.exe --verify-package 看全部开关与示例）\n", ub);
                return 1;
            }
            return RunVerifyPackage(std::string(vpb), vJson, vStrict, false, nullptr, vMan, vSummaryOnly);
        }
        // ★ 第 503 轮：--rms-repair <文件.rms> [--write] [--json]
        //   坏库能救多少救多少：截到**最后一个完好记录**；默认只 dry-run，加 --write 才落盘，
        //   落盘前把原文拷成 <文件>.rms.bak（已有备份就不覆盖——第一次的原始件更值钱）。
        //   退出码：0 = 可修（或已修好/本来就好）；2 = 救不回来（文件头不是 RSM1 / 读写失败）；1 = 参数错
        else if (w == L"--rms-repair") {
            SetConsoleOutputCP(CP_UTF8);
            if (i + 1 >= argc) {
                printf("用法: --rms-repair <文件.rms | 目录> [--write] [--json]\n");
                printf("  --write  真的落盘（默认只预览；落盘前先备份成 *.rms.bak）\n");
                printf("  --json   机读结果（ok/claimed/kept/badRecord/wrote/backup/err/verdict）\n");
                printf("示例:\n");
                printf("  hmds.exe --rms-repair rms/mygame.rms            （预览：能救回几条）\n");
                printf("  hmds.exe --rms-repair rms --write              （整目录一次修）\n");
                return 1;
            }
            char rb[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, rb, 511, nullptr, nullptr);
            const std::string rpath = rb;
            bool rWrite = false, rJson = false;
            for (;;) {
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--write")) { rWrite = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--json")) { rJson = true; i++; continue; }
                break;
            }
            // ★ 第 561 轮：未知开关报错
            if (i + 1 < argc && argv[i + 1][0] == L'-' && argv[i + 1][1] == L'-') {
                char ub5[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, ub5, 255, nullptr, nullptr);
                printf("未知开关: %s（跑 hmds.exe --rms-repair 看全部开关与示例）\n", ub5);
                return 1;
            }
            // ★ 第 507 轮：参数是**目录**时，一次扫/修整个 rms 目录（跳过 *.rms.bak）
            {
                std::error_code ecD;
                if (std::filesystem::is_directory(rpath, ecD)) {
                    std::vector<std::string> names;
                    for (const auto& ent : std::filesystem::directory_iterator(rpath, ecD)) {
                        if (!ent.is_regular_file()) continue;
                        const std::string fn = ent.path().filename().string();
                        if (fn.size() < 5 || fn.substr(fn.size() - 4) != ".rms") continue;
                        names.push_back(fn.substr(0, fn.size() - 4));      // 自动排除 *.rms.bak
                    }
                    std::sort(names.begin(), names.end());
                    struct RmsRepairRow { std::string name; RmsRepairInfo info; bool ok; };
                    std::vector<RmsRepairRow> rows2;
                    int clean = 0, fixable = 0, unfixable = 0, fixedN = 0;
                    for (const std::string& nm : names) {
                        RmsRepairRow r2;
                        r2.name = nm;
                        r2.ok = RmsStore::Repair(rpath, nm, rWrite, &r2.info);
                        if (!r2.ok) unfixable++;
                        else if (r2.info.badRec == 0 && r2.info.kept == r2.info.claimed) clean++;
                        else {
                            fixable++;
                            if (r2.info.wrote) fixedN++;
                        }
                        rows2.push_back(r2);
                    }
                    if (rJson) {
                        printf("{\"dir\": \"%s\", \"write\": %s, \"clean\": %d, \"fixable\": %d,"
                               " \"unfixable\": %d, \"fixed\": %d, \"stores\": [",
                               JsonEscape(rpath).c_str(), rWrite ? "true" : "false",
                               clean, fixable, unfixable, fixedN);
                        for (size_t k = 0; k < rows2.size(); k++) {
                            const RmsRepairInfo& q = rows2[k].info;
                            printf("%s{\"name\": \"%s\", \"ok\": %s, \"claimed\": %d, \"kept\": %d,"
                                   " \"badRecord\": %d, \"wrote\": %s}",
                                   k ? ", " : "", JsonEscape(rows2[k].name).c_str(),
                                   rows2[k].ok ? "true" : "false", q.claimed, q.kept, q.badRec,
                                   q.wrote ? "true" : "false");
                        }
                        printf("], \"verdict\": %d}\n", unfixable == 0 ? 0 : 2);
                    } else {
                        printf("RMS 修复%s: %s（%d 个库）\n",
                               rWrite ? "" : "（预览）", rpath.c_str(), (int)rows2.size());
                        for (const RmsRepairRow& r2 : rows2) {
                            const RmsRepairInfo& q = r2.info;
                            if (!r2.ok) {
                                printf("  [救不回来] %-20s %s\n", r2.name.c_str(), q.err.c_str());
                            } else if (q.badRec == 0 && q.kept == q.claimed) {
                                printf("  [完好]     %-20s %d 条\n", r2.name.c_str(), q.kept);
                            } else if (!rWrite) {
                                printf("  [可修]     %-20s 能救 %d/%d 条，坏在第 %d 条\n",
                                       r2.name.c_str(), q.kept, q.claimed, q.badRec);
                            } else {
                                printf("  [已修]     %-20s %d 条（原文件 .bak）\n",
                                       r2.name.c_str(), q.kept);
                            }
                        }
                        printf("汇总: 完好 %d / 可修 %d / 救不回来 %d（已修 %d）\n",
                               clean, fixable, unfixable, fixedN);
                        if (!rWrite && fixable > 0) printf("  加 --write 才真的落盘\n");
                    }
                    return unfixable == 0 ? 0 : 2;
                }
            }
            std::string rdir = ".", rname = rpath;
            { const size_t sl = rname.find_last_of("\\/");
              if (sl != std::string::npos) { rdir = rpath.substr(0, sl); rname = rpath.substr(sl + 1); } }
            if (rname.size() > 4 && rname.substr(rname.size() - 4) == ".rms") rname = rname.substr(0, rname.size() - 4);
            RmsRepairInfo ri;
            const bool okRepair = RmsStore::Repair(rdir, rname, rWrite, &ri);
            if (rJson) {
                printf("{\"file\": \"%s\", \"ok\": %s, \"magicOk\": %s, \"claimed\": %d, \"kept\": %d,"
                       " \"badRecord\": %d, \"wrote\": %s, \"backup\": \"%s\", \"err\": \"%s\","
                       " \"verdict\": %d}\n",
                       JsonEscape(rpath).c_str(), okRepair ? "true" : "false",
                       ri.magicOk ? "true" : "false", ri.claimed, ri.kept, ri.badRec,
                       ri.wrote ? "true" : "false", JsonEscape(ri.backup).c_str(),
                       JsonEscape(ri.err).c_str(), okRepair ? 0 : 2);
            } else if (!okRepair) {
                printf("RMS 修复失败: %s\n", ri.err.c_str());
            } else if (ri.badRec == 0 && ri.kept == ri.claimed) {
                printf("RMS 修复: %s 没有坏记录（%d 条全好），不需要修\n",
                       rpath.c_str(), ri.kept);
            } else if (!rWrite) {
                printf("RMS 修复（预览）: 文件说共 %d 条，能救回 %d 条，坏在第 %d 条\n",
                       ri.claimed, ri.kept, ri.badRec);
                printf("  加 --write 才真的落盘（落盘前会先备份为 *.rms.bak）\n");
            } else {
                printf("RMS 修复完成: %d 条保留（列了 %d 条，坏在第 %d 条），原文件已备份\n",
                       ri.kept, ri.claimed, ri.badRec);
                if (!ri.backup.empty()) printf("  备份: %s\n", ri.backup.c_str());
            }
            return okRepair ? 0 : 2;
        }
        // ★ 第 459 轮：--rms-info <文件> —— 看一个 .rms 库里有多少记录、各多大
        else if (w == L"--rms-info") {
            SetConsoleOutputCP(CP_UTF8);
            if (i + 1 >= argc) {
                printf("用法: --rms-info <文件.rms | 目录> [--json] [--sort name|size]\n");
                printf("  --json   机读结果（dir/sort/stores[{name,records,bytes,ok,badRecord,err}]/records/readable/failed/verdict）\n");
                printf("  --sort   size = 按总字节降序；同字节按库名（稳定序）\n");
                printf("示例:\n");
                printf("  hmds.exe --rms-info rms/mygame.rms\n");
                printf("  hmds.exe --rms-info rms --json --sort size\n");
                return 1;
            }
            char pb[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, pb, 511, nullptr, nullptr);
            const std::string path = pb;
            // ★ 第 466 轮：可再跟一个 --json（给脚本用）
            // ★ 第 466/473 轮：--json 与 --sort <name|size> 可任意顺序、可省略
            bool jsonOut = false, sortBySize = false;
            for (;;) {
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--json")) { jsonOut = true; i++; continue; }
                if (i + 1 < argc && !_wcsicmp(argv[i + 1], L"--sort") && i + 2 < argc) {
                    char sb[32] = {0};
                    WideCharToMultiByte(CP_UTF8, 0, argv[i + 2], -1, sb, 31, nullptr, nullptr);
                    sortBySize = (_stricmp(sb, "size") == 0);
                    i += 2;
                    continue;
                }
                break;
            }
            // ★ 第 561 轮：未知开关报错（与另三条命令同样）
            if (i + 1 < argc && argv[i + 1][0] == L'-' && argv[i + 1][1] == L'-') {
                char ub4[256] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[i + 1], -1, ub4, 255, nullptr, nullptr);
                printf("未知开关: %s（跑 hmds.exe --rms-info 看全部开关与示例）\n", ub4);
                return 1;
            }
            std::string dir = ".";
            std::string name = path;
            { const size_t sl = name.find_last_of("\\/");
              if (sl != std::string::npos) { dir = path.substr(0, sl); name = path.substr(sl + 1); } }
            if (name.size() > 4 && name.substr(name.size() - 4) == ".rms") name = name.substr(0, name.size() - 4);
            // ★ 第 464 轮：参数是**目录**时，列出目录下所有 .rms 库 + 记录数合计
            {
                std::error_code ec;
                if (std::filesystem::is_directory(path, ec)) {
                    // 先列出目录里的 *.rms（去掉后缀）
                    std::vector<std::string> names;
                    for (const auto& e : std::filesystem::directory_iterator(path, ec)) {
                        if (!e.is_regular_file()) continue;
                        const std::string fn = e.path().filename().string();
                        if (fn.size() < 5 || fn.substr(fn.size() - 4) != ".rms") continue;
                        names.push_back(fn.substr(0, fn.size() - 4));
                    }
                    std::sort(names.begin(), names.end());
                    // 再收集（名字/条数/字节/是否可读），按需排序 —— 这样 --sort size 才有意义
                    // ★ 第 499 轮：badRec = 坏在第几条（0 = 没坏）
                    struct RmsEntry { std::string name; int recs; size_t bytes; bool ok; std::string err;
                                      int badRec; };
                    std::vector<RmsEntry> ents;
                    int recTotal = 0, files = 0, bad = 0;
                    for (const std::string& nm : names) {
                        RmsStore one;
                        std::string oneErr;
                        const bool okOne = one.Open(nm, path, oneErr);
                        RmsEntry ent{ nm, 0, 0, okOne, oneErr };
                        if (okOne) {
                            for (int id2 = 1; id2 <= one.NumRecords(); id2++) {
                                std::vector<uint8_t> rec2;
                                if (one.GetRecord(id2, &rec2)) ent.bytes += rec2.size();
                            }
                            ent.recs = one.NumRecords();
                            files++;
                            recTotal += ent.recs;
                        } else {
                            bad++;
                        }
                        ent.badRec = one.LastBadRecord();
                        ents.push_back(ent);
                    }
                    if (sortBySize)
                        std::sort(ents.begin(), ents.end(), [](const RmsEntry& a, const RmsEntry& b) {
                            if (a.bytes != b.bytes) return a.bytes > b.bytes;   // 大的在前
                            return a.name < b.name;                            // 同大小按名字，稳定
                        });
                    if (jsonOut) {
                        printf("{\"dir\": \"%s\", \"sort\": \"%s\", \"stores\": [", JsonEscape(path).c_str(),
                               sortBySize ? "size" : "name");
                        bool firstJ = true;
                        for (const RmsEntry& ent : ents) {
                            printf("%s{\"name\": \"%s\", \"records\": %d, \"bytes\": %zu, \"ok\": %s, \"badRecord\": %d, \"err\": \"%s\"}",
                                   firstJ ? "" : ", ", JsonEscape(ent.name).c_str(), ent.recs, ent.bytes,
                                   ent.ok ? "true" : "false", ent.badRec,
                                   ent.err.empty() ? "" : JsonEscape(ent.err).c_str());
                            firstJ = false;
                        }
                        printf("], \"records\": %d, \"readable\": %d, \"failed\": %d, \"verdict\": %d}\n",
                               recTotal, files, bad, bad == 0 ? 0 : 2);
                    } else {
                        printf("=== RMS 目录 ===\n路径  : %s\n排序  : %s\n", path.c_str(),
                               sortBySize ? "按大小（大→小）" : "按库名");
                        for (const RmsEntry& ent : ents) {
                            if (!ent.ok) printf("  %-20s **读取失败**（%s）\n", ent.name.c_str(), ent.err.c_str());
                            else printf("  %-20s %3d 条 / %zu 字节\n", ent.name.c_str(), ent.recs, ent.bytes);
                        }
                        printf("记录数合计: %d（%d 个库可读，%d 个失败）\n", recTotal, files, bad);
                    }
                    return bad == 0 ? 0 : 2;
                }
            }
            RmsStore st;
            std::string err;
            if (!st.Open(name, dir, err)) {
                if (jsonOut)
                    printf("{\"file\": \"%s\", \"ok\": false, \"error\": \"%s\", \"verdict\": 2}\n",
                           JsonEscape(path).c_str(), JsonEscape(err).c_str());
                else
                    printf("RMS 读取失败: %s\n", err.c_str());
                return 2;
            }
            if (jsonOut) {
                size_t bytes = 0;
                for (int id3 = 1; id3 <= st.NumRecords(); id3++) {
                    std::vector<uint8_t> rec3;
                    if (st.GetRecord(id3, &rec3)) bytes += rec3.size();
                }
                printf("{\"file\": \"%s\", \"name\": \"%s\", \"records\": %d, \"bytes\": %zu, "
                       "\"ok\": true, \"verdict\": 0}\n",
                       JsonEscape(path).c_str(), JsonEscape(st.Name()).c_str(), st.NumRecords(), bytes);
                return 0;
            }
            printf("=== RMS 库 ===\n路径  : %s\n库名  : %s\n记录数: %d\n",
                   st.Path().c_str(), st.Name().c_str(), st.NumRecords());
            for (int id = 1; id <= st.NumRecords(); id++) {
                std::vector<uint8_t> rec;
                if (st.GetRecord(id, &rec))
                    printf("  #%d  %zu 字节\n", id, rec.size());
            }
            return 0;
        }
        else if (w == L"--rms-exam") { return RunRmsExam(); }   // ★ 第 456 轮
        else if (w == L"--dos-exam") { dosExam = true; }
        else if (w == L"--md-pad-exam") { mdPadExam = true; }
        else if (w == L"--layout-exam") { layoutExam = true; }
else if (w == L"--touch-map-exam") { touchMapExam = true; }   // ★ 第 228 轮
        else if (w == L"--list-cores") { listCores = true; }
        else if (w == L"--json") { soakJson = true; }   // ★ 第 384 轮：--soak 的机读输出
        else if (w == L"--soak") { if (i + 3 < argc) { int64_t f = _wtoi64(argv[++i]);
                     char b1[512] = {0}, b2[512] = {0};
                     WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b1, 511, nullptr, nullptr);
                     WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b2, 511, nullptr, nullptr);
                     soakFrames = (int)f; soakCore = b1; soakRom = b2; } }
        else if (w == L"--jar-info") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); jarInfoPath = b; } }
        else if (w == L"--java-run") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); javaRunPath = b; } }
        else if (w == L"--java-method") { if (i + 1 < argc) { char b[256] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 255, nullptr, nullptr); javaMethodName = b; } }
        else if (w == L"--java-main") { if (i + 1 < argc) { char b[256] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 255, nullptr, nullptr); javaMainClass = b; } }
        else if (w == L"--java-midp") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); javaMidpPath = b; } }
        else if (w == L"--java-shot") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); javaShotPath = b; } }
        else if (w == L"--java-frames") { if (i + 1 < argc) javaFrames = _wtoi(argv[++i]); }
        else if (w == L"--java-keys") { if (i + 1 < argc) javaKeys = _wtoi(argv[++i]); }
        else if (w == L"--class-info") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); classInfoPath = b; } }
        else if (w == L"--record") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); g_recordPath = b; } }   // ★ 第 139 轮：录像
        else if (w == L"--replay") { if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); g_recordPath = b; g_playActive = true; } }   // ★ 第 242 轮：回放（--play 已被"按扩展名播 ROM"占用）
        else if (w == L"--volume") { if (i + 1 < argc) volOverride = _wtoi(argv[++i]); }
        else if (w == L"--mute") { muteOverride = true; }
        else if (w == L"--audio-rate") { if (i + 1 < argc) rateOverride = _wtoi(argv[++i]); }
        // ★ 第 132 轮：内测自检 + 版本身份（打包发行版给用户的第一入口）
        else if (w == L"--selfcheck") { selfCheck = true; }
        else if (w == L"--version") {
            SetConsoleOutputCP(CP_UTF8);
            printf("HMDS（自研多核模拟器） 版本 %s（R%d · %s） 构建 %s %s\n",
                   HMDS_VERSION, HMDS_ROUND, HMDS_CHANNEL, __DATE__, __TIME__);
            int nCores = CoreRegistryCount();
            printf("核:");
            for (int ci = 0; ci < nCores; ci++) printf(" %s", CoreIdAt(ci));
            printf(" + Java(J2ME)（%d 核 + J2ME，--list-cores 看详情）\n", nCores);
            printf("用法:\n");
            printf("  hmds.exe                          直接启动（自动找 rom/*.nds）\n");
            printf("  hmds.exe --rom <rom路径>           指定卡带启动\n");
            printf("  hmds.exe --nds-hd-pack dir         加载当前 ROM 的外置高清图块（2× 至 6×，默认关闭）\n");
            printf("  hmds.exe --nds-hd-scan file.csv     导出末帧可见 NDS 文本背景图块（配合 --play 或 --test）\n");
            printf("  hmds.exe --nds-hd 1|2|3|4|5|6      NDS 双屏输出倍率（3D 光栅最高 3×）\n");
            printf("  hmds.exe --selfcheck               内测自检（不需要 ROM）\n");
            printf("  hmds.exe --list-cores             列出 %d 个核与画面尺寸/采样率\n", nCores);
            printf("  python tools/regress.py --list-gates   列出全部回归闸门（程序侧用 --list-cores 看核）\n");
            printf("  hmds.exe --soak <帧> <核> <卡带>  长跑稳定性（内存增长 <16MB 判过）\n");
            printf("  hmds.exe --export-log out.zip      导出日志包（出问题时发给开发者）\n");
            return 0;
        }
        // ★ 第 128 轮：--crash-test —— 故意触发访问违例，验证崩溃兜底真的会落盘
        else if (w == L"--crash-test") { crashTest = true; }
        else if (w == L"--crash-test-core") { if (i + 1 < argc) { char b[32] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 31, nullptr, nullptr); crashTestCore = b; crashTest = true; } }   // ★ 第 268 轮        // ★ 第 123 轮：--export-log <out.zip> —— 一次导出排障所需的全部材料
        else if (w == L"--export-log") {
            if (i + 1 < argc) { char b[512] = {0}; WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, b, 511, nullptr, nullptr); exportLogPath = b; }
        }
        // ★ 第 123 轮：--screenhash —— 测试结束时打印**帧缓冲**哈希（渲染闸门用）
        else if (w == L"--screenhash") { screenHashOn = true; }
        else if (w == L"--vhash") {   // 第 26 轮：每 N 帧打印显示内存内容哈希（默认 32）
            vhashOn = true;
            if (i + 1 < argc && argv[i+1][0] != L'-') vhashEvery = _wtoi(argv[++i]);
        }
        else if (w == L"--pchist") {   // PC 直方图（找自旋热点）
            g_histOn = true;
            for (int k = 0; k < 2; k++) {
                g_hist[k] = (HistEntry*)calloc(0x10000, sizeof(HistEntry));
            }
        }
        else if (w == L"--dumpmem") {   // --dumpmem <cpu> <addr> <len> <文件>
            if (dumpCount < 8) {
                dumpCpu[dumpCount] = _wtoi(argv[++i]);
                dumpAddr[dumpCount] = wcstoul(argv[++i], nullptr, 16);
                dumpLen[dumpCount]  = wcstoul(argv[++i], nullptr, 16);
                char buf[512] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
                dumpFile[dumpCount] = buf;
                dumpCount++;
            }
        }
        else if (w == L"--dumpvramall") {   // ★ 第 94 轮：--dumpvramall <文件> —— 原样导出 656KB vram[]（含未映射的扩展调色板 bank F/G/H/I）
            if (i + 1 < argc) {
                char buf[512] = {0};
                WideCharToMultiByte(CP_UTF8, 0, argv[++i], -1, buf, 511, nullptr, nullptr);
                vramAllDump = buf;
            }
        }
        else if ((w == L"--rom" && i + 1 < argc) ||
                 (i == 1 && !w.empty() && w[0] != L'-')) {
            const bool explicitRom = (w == L"--rom");
            if (explicitRom) w = argv[++i];
            const int size = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(),
                                                 nullptr, 0, nullptr, nullptr);
            std::string path(size, '\0');
            if (size > 0)
                WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), path.data(),
                                    size, nullptr, nullptr);
            if (explicitRom || CreateCoreForPath(path)) romPath = path;
        }
        else if (w.size() > 2 && w[0] == L'-' && w[1] == L'-') {
            // R1243e: 未知开关**必须报错**。原来这里没有兜底分支，
            // 不认识的参数被静默忽略 → 继续开窗 → 看起来像卡死。
            SetConsoleOutputCP(CP_UTF8);
            char ub[128] = { 0 };
            WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, ub, 127, nullptr, nullptr);
            std::printf("未知参数：%s\n", ub);
            std::printf("提示：hmds.exe --help 查看全部参数；不带参数则打开图形界面。\n");
            return 2;
        }
    }
    // ★ 第 126 轮：显示设置 —— 先读 display.json，再用命令行覆盖（命令行优先级更高）。
    //   做成"文件持久化 + 命令行覆盖"而不是只放文件里，是为了让考卷/脚本能确定性复现某一组参数，
    //   也为了让后续的设置面板（R133+）直接读写同一个结构。
    {
        const bool loaded = g_disp.Load(DisplayConfig::DefaultPath());
        if (dispModeOv   >= 0) g_disp.mode     = dispModeOv;
        if (dispFilterOv >= 0) g_disp.filter   = dispFilterOv;
        if (dispScanOv   >= 0) g_disp.scanline = dispScanOv;
        NdsSetHdScale(ndsHdScaleOv >= 0 ? ndsHdScaleOv : g_disp.ndsHdScale);
        g_disp.ndsHdScale = NdsGet2DScale();
        if (dispSaveCfg) g_disp.Save(DisplayConfig::DefaultPath());
        LOGI("显示: %s（%s） · NDS高清=%dx 3D=%dx", g_disp.Describe().c_str(), loaded ? "来自 display.json" : "内置默认",
             g_disp.ndsHdScale, NdsGet3DScale());
        // ★ 第 136 轮：快捷键表（文件不存在 = 用默认；存在则覆盖并提示）
        const bool kmLoaded = g_keys.Load(KeyMap::DefaultPath());
        // ★ 第 141 轮：界面语言（i18n.json；文件不存在 ⇒ 跟随系统）
        { const bool il = I18nLoad(I18nDefaultPath());
          if (!langOverride.empty()) I18nSetLang((langOverride == "en") ? LANG_EN : LANG_ZH);
          LOGI("界面语言: %s（%s）", I18nName(I18nLang()), langOverride.empty() ? (il ? "来自 i18n.json" : "跟随系统") : "命令行"); }
        // ★ 第 140 轮：手柄映射（文件不存在 = 默认；手柄本身在第一次 Poll 时动态加载 XInput）
        { const bool pl = g_padMap.Load(PadMap::DefaultPath());
          LOGI("手柄: 映射 %s（%s）", g_padMap.Describe().c_str(), pl ? "来自 pad.json" : "内置默认"); }
        // ★ 第 138 轮：音频配置（文件 → 命令行覆盖）
        { const bool al = g_audioCfg.Load(AudioConfig::DefaultPath());
          if (volOverride >= 0)  g_audioCfg.volume  = (volOverride > 100) ? 100 : volOverride;
          if (muteOverride)      g_audioCfg.muted   = true;
          if (rateOverride > 0)  g_audioCfg.outRate = rateOverride;
          LOGI("音频: %s（%s）", g_audioCfg.Describe().c_str(), al ? "来自 audio.json" : "内置默认"); }
        // ★ 第 137 轮：倒带（默认关闭；--rewind 打开，上限 16 份 / 64MB，每 30 帧一份）
        g_rewind.Configure(rewindOn, 16, 64u * 1024 * 1024, 30);
        LOGI("倒带: %s（上限 %d 份 / %zu MB，每 %d 帧一份）",
             g_rewind.Enabled() ? "已启用" : "关闭（默认；用 --rewind 打开）",
             g_rewind.Capacity(), g_rewind.MaxBytes() / 1024 / 1024, g_rewind.Stride());
        if (kmLoaded) LOGI("快捷键: 已载入 keymap.json ⇒ %s", g_keys.Describe().c_str());
        else          LOGI("快捷键: 使用内置默认（Tab/F1/F2/Esc/F6/F7/F9/F10/F11/F12/=/-/[/]/F8）");
    }
    // ★ 第 123 轮：日志导出（不需要 ROM；放在最前面，保证"出问题后只跑这一条"就能用）
    if (!exportLogPath.empty()) {
        std::string joined;
        for (int k = 1; k < argc; k++) {
            char b[512] = {0};
            WideCharToMultiByte(CP_UTF8, 0, argv[k], -1, b, 511, nullptr, nullptr);
            joined += b; joined += " ";
        }
        return ExportLogBundle(exportLogPath, joined);
    }
    // ★ 第 107 轮：SFC 逐指令外部对拍（不加载任何 ROM，也不需要卡带映射）
    if (!sfcCpuTestPath.empty()) return RunSfcCpuTest(sfcCpuTestPath, sfcCpuTestLimit, sfcCpuTestSkipKnown);
    if (displayExam) return RunDisplayExam();
    if (colorExam) return RunColorExam();
    if (pngExam) return RunPngExam();
    if (statsExam) return RunStatsExam();
    if (stateExam) return RunStateExam();
    if (libraryExam) return RunLibraryExam();
    if (logExam) return RunLogExam();
    if (cheatUiExam) return RunCheatUiExam();
    if (overlayExam) return RunOverlayExam();
    if (keymapExam) return RunKeymapExam();
    if (rewindExam) return RunRewindExam();
    if (audioExam) return RunAudioExam();
    if (replayExam) return RunReplayExam();
    if (padExam) return RunPadExam();
    if (i18nExam) return RunI18nExam();
    if (themeExam) return RunThemeExam();
    if (memExam) return RunMemExam();
    if (input2pExam) return RunInput2PExam();
    if (pcePadExam) return RunPcePadExam();
    if (classExam) return RunClassExam();
    if (zipExam) return RunZipExam();
    if (jvmExam) return RunJvmExam();
    if (engineExam) return RunEngineExam();
    if (n64Exam) return RunN64Exam();
    if (dosExam) return RunDosExam();
    if (mdPadExam) return RunMdPadExam();
    if (layoutExam) return RunLayoutExam();
    if (touchMapExam) return RunTouchMapExam();   // ★ 第 228 轮
    if (listCores) return RunListCores();
    if (!jarInfoPath.empty()) {   // ★ 第 147 轮：--jar-info <文件>（列条目 + 解压 class 摘要）
        std::vector<u8> buf;
        if (!ReadWholeFileBytes(jarInfoPath.c_str(), buf) || buf.empty()) {
            LOGE("--jar-info: 打不开 %s", jarInfoPath.c_str());
            return 1;
        }
        ZipArchive za;
        if (!ZipOpen(buf.data(), buf.size(), za)) { printf("不是 zip/JAR：%s\n", za.err.c_str()); return 2; }
        printf("JAR: %s（%zu 字节，%zu 个条目）\n", jarInfoPath.c_str(), buf.size(), za.entries.size());
        int classes = 0;
        for (const auto& e : za.entries) {
            printf("  %-40s %s %8u → %8u\n", e.name.c_str(), e.method == 8 ? "DEFLATE" : "STORE ",
                   e.compSize, e.uncompSize);
            if (e.name.size() > 6 && e.name.substr(e.name.size() - 6) == ".class") classes++;
        }
        printf("class 条目 %d 个\n", classes);
        // 顺手解压第一个 class 并打印结构（把"能打开"推进到"能读懂"）
        for (const auto& e : za.entries) {
            if (e.name.size() < 6 || e.name.substr(e.name.size() - 6) != ".class") continue;
            std::vector<u8> body; std::string err;
            if (!ZipExtract(buf.data(), buf.size(), e, body, &err)) { printf("解压失败(%s): %s\n", e.name.c_str(), err.c_str()); break; }
            ClassFile cf;
            if (ClassParse(body.data(), body.size(), cf)) printf("%s", cf.Describe().c_str());
            else printf("%s 解析失败: %s\n", e.name.c_str(), cf.err.c_str());
            break;
        }
        return 0;
    }
    // ★ 第 384 轮：--json 只用于 --soak（其它命令各有自己的 json 开关）
    if (soakFrames > 0 && !soakRom.empty()) {   // ★ 第 164 轮：--soak <帧数> <核> <卡带>
        return RunSoak(soakCore, soakRom, soakFrames, soakFrames / 10 > 0 ? soakFrames / 10 : 1, soakJson);
    }
    if (!javaMidpPath.empty()) {   // ★ 第 152 轮：--java-midp <jar>（真跑一个 MIDlet）
        return MidpRun(javaMidpPath, javaMainClass, javaFrames, javaShotPath, javaKeys);
    }
    if (!javaRunPath.empty()) {   // ★ 第 150 轮：--java-run <class|jar>（可跨类执行）
        std::vector<u8> buf;
        {
            FILE* f = FileOpenUTF8(javaRunPath.c_str(), "rb");
            if (!f) { LOGE("--java-run: 打不开 %s", javaRunPath.c_str()); return 1; }
            u8 tmp[65536]; size_t got;
            while ((got = fread(tmp, 1, sizeof(tmp), f)) > 0) buf.insert(buf.end(), tmp, tmp + got);
            fclose(f);
        }
        if (buf.empty()) { LOGE("--java-run: 文件是空的 %s", javaRunPath.c_str()); return 1; }
        const std::string method = javaMethodName.empty() ? std::string("main") : javaMethodName;
        JvmLoader ld;
        std::string mainClass = javaMainClass;
        const bool isJar = buf.size() > 4 && buf[0] == 'P' && buf[1] == 'K' &&
                           (buf[2] == 3 || buf[2] == 5) && (buf[3] == 4 || buf[3] == 6);
        if (isJar) {
            ld.jar = buf;
            ZipArchive za;
            if (!ZipOpen(buf.data(), buf.size(), za)) { printf("不是 zip/JAR: %s\n", za.err.c_str()); return 2; }
            // 从 MANIFEST.MF 里取 Main-Class
            if (mainClass.empty()) {
                for (const auto& e : za.entries) {
                    if (e.name != "META-INF/MANIFEST.MF") continue;
                    std::vector<u8> mf;
                    if (!ZipExtract(buf.data(), buf.size(), e, mf, nullptr)) break;
                    const std::string txt(mf.begin(), mf.end());
                    const std::string key = "Main-Class:";
                    size_t p = txt.find(key);
                    if (p == std::string::npos) break;
                    p += key.size();
                    while (p < txt.size() && (txt[p] == ' ' || txt[p] == '\t')) p++;
                    size_t q = p;
                    while (q < txt.size() && txt[q] != '\r' && txt[q] != '\n') q++;
                    mainClass = txt.substr(p, q - p);
                    break;
                }
            }
            if (mainClass.empty()) {
                printf("这个 JAR 没有 Main-Class（用 --java-main <类名> 指定）\n");
                return 2;
            }
            printf("JAR: %s（%zu 字节，%zu 个条目，主类 %s）\n",
                   javaRunPath.c_str(), buf.size(), za.entries.size(), mainClass.c_str());
        } else {
            ClassFile cf;
            if (!ClassParse(buf.data(), buf.size(), cf)) { printf("解析失败: %s\n", cf.err.c_str()); return 2; }
            printf("class: %s（父类 %s，方法 %zu 个，字节码 %u 字节）\n",
                   cf.thisName.c_str(), cf.superName.c_str(), cf.methods.size(), cf.bytecodeBytes);
            if (mainClass.empty()) mainClass = cf.thisName;
            ld.preloaded.push_back(&cf);
            const size_t slash = javaRunPath.find_last_of("\\/");
            if (slash != std::string::npos) ld.dir = javaRunPath.substr(0, slash);
            // preloaded 指向栈上的 cf，必须在这里就把程序跑完（下面紧接着执行，不回栈）
            JvmResult jr = JvmRunProgram(ld, mainClass, method);
            if (!jr.ok) {
                printf("执行 %s.%s 失败: %s（已执行 %lld 条指令）\n",
                       mainClass.c_str(), method.c_str(), jr.err.c_str(), (long long)jr.steps);
                return 3;
            }
            printf("执行 %s.%s 成功: 返回 int = %d（%lld 条指令）\n",
                   mainClass.c_str(), method.c_str(), (int)jr.value, (long long)jr.steps);
            if (!jr.printed.empty()) printf("---- 程序输出 ----\n%s------------------\n", jr.printed.c_str());
            return 0;
        }
        JvmResult jr = JvmRunProgram(ld, mainClass, method);
        if (!jr.ok) {
            printf("执行 %s.%s 失败: %s（已执行 %lld 条指令）\n",
                   mainClass.c_str(), method.c_str(), jr.err.c_str(), (long long)jr.steps);
            return 3;
        }
        printf("执行 %s.%s 成功: 返回 int = %d（%lld 条指令）\n",
               mainClass.c_str(), method.c_str(), (int)jr.value, (long long)jr.steps);
        if (!jr.printed.empty()) printf("---- 程序输出 ----\n%s------------------\n", jr.printed.c_str());
        return 0;
    }
    if (!classInfoPath.empty()) {   // ★ 第 146 轮：--class-info <文件>（打印真实 class 结构）
        FILE* f = FileOpenUTF8(classInfoPath.c_str(), "rb");
        if (!f) { LOGE("--class-info: 打不开 %s", classInfoPath.c_str()); return 1; }
        std::vector<u8> buf;
        u8 tmp[65536]; size_t got;
        while ((got = fread(tmp, 1, sizeof(tmp), f)) > 0) buf.insert(buf.end(), tmp, tmp + got);
        fclose(f);
        ClassFile cf;
        const bool ok = ClassParse(buf.data(), buf.size(), cf);
        printf("文件: %s（%zu 字节）\n", classInfoPath.c_str(), buf.size());
        if (!ok) { printf("解析失败: %s\n", cf.err.c_str()); return 2; }
        printf("%s", cf.Describe().c_str());
        return 0;
    }
    if (selfCheck) return RunSelfCheck();
    if (crashTest) {
        // ★ 第 128 轮：注入式验证 —— 故意写空指针，走**真实的**未捕获异常路径。
        //   不做成"直接调用导出函数"是刻意的：要验的是"进程异常退出时会不会自动落盘"，
        //   而不是"那个函数能不能被调用"。
        // ★ 第 268 轮：--crash-test-core —— 先真的载入该核并跑几帧，再崩，验证"报告里核/ROM 写对了"
    if (!crashTestCore.empty()) {
        struct { const char* id; const char* rom; } kMap[] = {
            { "nds", "rom/牧场物语精灵驿站.nds" },
            { "gba", "gba/hmds-demo.gba" },
            { "gb",  "gba/hmds-gbtest.gb" },
            { "nes", "gba/hmds-nesdemo.nes" },
            { "md",  "gba/hmds-mddemo.bin" },
            { "pce", "gba/hmds-pcedemo.bin" },
            { "wsc", "gba/hmds-wscdemo.wsc" },
            { "sfc", "gba/hmds-sfcdemo.bin" },
            { "n64", "gba/hmds-n64demo.n64" },
            { "dos", "gba/hmds-dosdemo.com" },
        };
        const char* rom = nullptr;
        for (auto& kv : kMap) if (crashTestCore == kv.id) rom = kv.rom;
        if (!rom) {
            if (crashTestCore == "j2me")
                LOGE("崩溃测试: j2me 是 Java 运行环境而不是核；请用 --java-run 验证");
            else
                LOGE("崩溃测试: 未知核「%s」（可用 nds/gba/gb/nes/md/pce/wsc/sfc/n64/dos）", crashTestCore.c_str());
            return 2;
        }
        IEmulatorCore* c = CreateCoreForPath(rom);
        std::string err;
        if (c && c->LoadROM(rom, err)) {
            c->Reset();
            for (int k = 0; k < 5; k++) c->RunFrame();
            CrashSetContext(rom, c->CoreName());
            LOGI("崩溃测试: 核=%s ROM=%s（跑 5 帧后注入）", c->CoreName(), rom);
        } else {
            LOGE("崩溃测试: 载入失败 %s（%s）", rom, err.c_str());
            return 2;
        }
    }
    if (crashTestCore.empty()) CrashSetContext("(crash-test 注入)", "none");
        LOGI("崩溃测试: 即将故意触发访问违例（期望：进程异常退出，并在 crash/ 下留下报告与日志快照）");
        fflush(nullptr);
        volatile int* boom = (volatile int*)(uintptr_t)0x10;   // 空指针 + 偏移：必然访问违例
        *boom = 1;
        LOGE("崩溃测试: 竟然没有触发异常（说明注入点被优化掉了，兜底未被验证）");
        return 9;
    }
    // ★ 第 108 轮：SPC700（APU）考卷
    if (spcExam) return RunSpcExam();
    if (sfcSndExam) return RunSfcSndExam();
    if (sfcVideoExam) return RunSfcVideoExam();
    if (sfcHdmaExam) return RunSfcHdmaExam();
    if (sfcIrqExam) return RunSfcIrqExam();
    if (sfcSavExam) return RunSfcSavExam();
    if (sfcStateExam) return RunSfcStateExam();
    if (!spcDiffPath.empty()) return RunSpcDiffTest(spcDiffPath);
    // ★ 第 69 轮：ROM 查找顺序（"完整可运行方案"）：
    //   `--rom <路径>` → `./rom/<游戏>.nds` → `./<游戏>.nds` → `<exe 目录>/../rom/<游戏>.nds` → 旧默认路径
    //   （默认游戏名 = 牧场物语精灵驿站；换游戏只需 --rom 或把 .nds 放进 rom/ 目录）
    if (!startInHome && romPath.empty()) {
        char exe[MAX_PATH] = {0};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        char* sl = strrchr(exe, 92);            // 92 = 反斜杠（避免转义书写错误）
        if (sl) sl[1] = 0;
        const char* game = "game.nds";
        static std::string cands[3] = {
            std::string("rom/") + game,
            std::string(game),
            std::string(exe) + "../rom/" + game,
        };
        for (int i = 0; i < 3; i++) {
            if (FileExistsUTF8(cands[i])) { romPath = cands[i]; LOGI("ROM: 自动找到（候选 #%d）", i + 1); break; }
        }
        if (romPath.empty()) romPath = cands[0];
    }
    if (!uiShot.empty() && !testMode) {   // --ui-shot 隐含测试模式（外壳也需要一帧真实画面作底）
        testMode = true;
        LOGI("--ui-shot 隐含测试模式：运行 %d 帧", testFrames);
    }
    g_inTestMode = testMode;
    // ★ 第 74 轮：记忆库的**离线**操作（不载 ROM、不起模拟、不开窗口）⇒ 这就是"跨会话检索"
    //   用户要求"长期记忆机制"：上次扫描+验证得到的结论，这次开机直接查，不必重跑一局。
    //   只要没同时要求跑模拟（--test/--ui-shot/--mem-add/--mem-check）就走这条快路。
    if ((memSelfTestOn || memList || !memFind.empty() || !memExportPath.empty()) &&
        !testMode && memAddPath.empty() && !memCheck) {
        SetConsoleOutputCP(CP_UTF8);        // 中文检索结果要在控制台可读
        if (memSelfTestOn) {
            std::string rep;
            bool ok = MemSelfTest(rep);
            fputs(rep.c_str(), stdout);
            LOGI("记忆库自检: 结论 ⇒ %s", ok ? "全部 PASS" : "存在 FAIL");
            if (!ok) return 2;
        }
        std::string merr;
        if (g_mem.Load(memLibPath, merr))
            printf("记忆库: 已载入 %s（%zu 条）\n", memLibPath.c_str(), g_mem.entries.size());
        else {
            printf("记忆库: %s ⇒ 按空库处理\n", merr.c_str());
            LOGI("记忆库: %s", merr.c_str());
        }
        if (memList) { std::string t = MemFormat(g_mem, g_mem.All()); fputs(t.c_str(), stdout); MemLog(t); }
        if (!memFind.empty()) {
            std::string t = MemFormat(g_mem, g_mem.Find(memFind));
            printf("关键字「%s」\n%s", memFind.c_str(), t.c_str());
            MemLog(t);
        }
        if (!memExportPath.empty()) {
            std::vector<int> idx = memFind.empty() ? g_mem.All() : g_mem.Find(memFind);
            if (MemExportAr(g_mem, idx, memExportPath)) printf("已导出 %s（%zu 条）\n", memExportPath.c_str(), idx.size());
            else LOGE("记忆库: 导出失败 %s", memExportPath.c_str());
        }
        return 0;
    }
    // ★ 第 95 轮：MD VDP 渲染考卷分支（先于 68K 考卷；不加载 ROM——直接注入场景到 VDP 状态）
    if (mdVdpExam) { return RunMdVdpExam(mdExpect); }   // R1791
    // ★ 第 95 轮：MD Z80 指令考卷（程序 = tools/mdz80.py 产物，邮箱 $1E00 LE）
    if (mdZ80Exam) { return RunMdZ80Exam(mdExpect); }   // R1791
    // ★ 第 95 轮：MD PSG/FM 考卷（频率边沿计数 + 静音 + FM 寄存器回读）
    if (mdPsgExam) { return RunMdPsgExam(); }   // R1791
    // ★ 第 96 轮：--play <rom> [--play-frames N] [--play-shot 前缀] —— 统一接口多核无头跑器
    //   （外壳/多端共用 IEmulatorCore 的第一条端到端验证路径：路由→加载→跑帧→出图/出声）
    if (!playRom.empty()) {
        IEmulatorCore* core = playCoreId.empty() ? CreateCoreForPath(playRom) : CoreById(playCoreId.c_str());
        if (!core) { LOGE("--play: 扩展名不识别：%s（可用 --play-core nds/gba/gb/nes/md/pce/wsc/sfc 显式指定）", playRom.c_str()); return 3; }
        std::string perr;
        if (!core->LoadROM(playRom, perr)) { LOGE("--play[%s]: %s", core->CoreName(), perr.c_str()); return 1; }
        CrashSetContext(playRom.c_str(), core->CoreName());   // ★ 第 128 轮：崩溃报告要能说出"在跑什么"
        g_curRomPath = playRom;                               // ★ 第 129 轮：即时存档槽按 ROM 命名
        core->Reset();                       // ★ 与 testMode 同口径：载入后复位
        LOGI("--play: 核=%s 帧=%d 原生=%dx%d 屏数=%d", core->CoreName(), playFrames,
             core->ScreenWidth(), core->ScreenHeight(), core->ScreenCount());
        short abuf[2048 * 2];
        long audSamples = 0;
        // ★ 第 138 轮：统一的 WAV 导出（内测要做"听得到 + 能发给我"的证据）
        WavWriter wavOut;
        if (!playWavPath.empty()) {
            if (wavOut.Open(playWavPath.c_str(), g_audioCfg.outRate))
                LOGI("音频: WAV 导出 → %s（%d Hz 立体声 16bit）", playWavPath.c_str(), g_audioCfg.outRate);
            else LOGE("音频: WAV 打不开 %s（%s）", playWavPath.c_str(), WavWriter::LastError());
        }
        for (int f = 0; f < playFrames; f++) {
            if (pulseKey || touchX >= 0) {     // ★ 第 102 轮：按键脉冲 / 触摸注入（推进开场）
                InputState in{};
                if (pulseKey) in.keymask = (u16)((f % (pulseOn + pulseOff)) < pulseOn ? pulseKey : 0);
                if (touchX >= 0 && f >= touchFrom && f < touchFrom + touchDur) {
                    in.touching = true; in.touchX = touchX; in.touchY = touchY;
                }
                core->SetInput(in);
            }
            core->RunFrame();
            // R1593: NDS 3D 层合成到 2D 屏幕（帧末）
            if (!strcmp(core->CoreName(), "nds") && g_nds.screenTop) {
                g_nds.GeComposite2D(g_nds.screenTop, 256, 192);
            }
            const int got = core->PopAudio(abuf, 2048);
            audSamples += got;
            // ★ 第 138 轮：--wav 统一导出（任何核都能用）：原生率 → 输出率 → 软件音量 → 写文件
            if (wavOut.IsOpen() && got > 0) {
                static short rs[4096 * 2];
                const int n = AudioResample(abuf, got, core->SampleRate(), g_audioCfg.outRate, rs, 4096);
                if (n > 0) { AudioApplyVolume(rs, n, g_audioCfg); wavOut.Write(rs, n); }
            }
        }
        if (wavOut.IsOpen()) { wavOut.Close(); LOGI("音频: WAV 已收尾（%lld 帧）", wavOut.FramesWritten()); }
        LOGI("--play: 完成，音频样本对=%ld", audSamples);
        // ★ 第 124 轮：渲染闸门 —— 把每一屏的帧缓冲做 FNV-1a，固定 ROM + 固定帧号即得稳定基线
        if (playHash) {
            const int W = core->ScreenWidth(), H = core->ScreenHeight();
            for (int sc = 0; sc < core->ScreenCount(); sc++) {
                u64 h = 1469598103934665603ULL;
                const u16* src = core->GetScreen(sc);
                for (int i = 0; i < W * H; i++) h = (h ^ (u64)src[i]) * 1099511628211ULL;
                LOGI("播放屏幕哈希 核=%s 帧=%d 屏%d/%d %dx%d %016llX",
                     core->CoreName(), playFrames, sc + 1, core->ScreenCount(), W, H, (unsigned long long)h);
                printf("播放屏幕哈希 %s 屏%d %016llX\n", core->CoreName(), sc, (unsigned long long)h);
            // R1585: 若 ROM 驱动了 3D，打印 3D 帧哈希
            {
                u32 h3 = 2166136261u;
                int nz3 = 0, g3 = 0, r3 = 0;
                for (int i3 = 0; i3 < 256 * 192; i3++) {
                    const unsigned short v3 = g_nds.geFrame[i3];
                    h3 = (h3 ^ (u32)v3) * 16777619u;
                    if (v3) nz3++;
                    if (v3 == 0x03E0) g3++;
                    if (v3 == 0x001F) r3++;
                }
                printf("3D 帧哈希 nz=%d green=%d red=%d hash=%08X tris=%d vtx=%d\n",
                       nz3, g3, r3, h3, g_nds.geTriDrawn, g_nds.geRender.vtxPushed);
                printf("3D trace words=%u hash=%08X\n",
                       g_nds.geTraceCount, g_nds.geTraceHash);
                if (playDump3d && playDump3dPath) {
                    char pb[512] = {0};
                    WideCharToMultiByte(CP_UTF8, 0, playDump3dPath, -1, pb, 512, nullptr, nullptr);
                    FILE* pf = std::fopen(pb, "wb");
                    if (pf) { std::fwrite(g_nds.geFrame, 2, 256 * 192, pf); std::fclose(pf);
                              printf("3D dump -> %s\n", pb); }
                }
            }
            }
        }
        // ★ 第 125 轮：--play-debug —— 把"画面上看不到但要判定的状态"打出来。
        //   起因：NES 演示 ROM 出来一张对不上设计的图，光看截图无法区分
        //   "调色板没写进去" 还是 "名字表没写进去"。这类问题必须靠内部状态定案。
        if (playDebug) {
            auto hexline = [&](const char* tag, const u8* p, int n) {
                char buf[256]; int o = 0;
                for (int i = 0; i < n && o < 240; i++) o += snprintf(buf + o, sizeof(buf) - o, "%02X", p[i]);
                LOGI("  DBG %s = %s", tag, buf);
            };
            if (!strcmp(core->CoreName(), "nes")) {
                hexline("nes.palRam", g_nes.palRam, 0x20);
                hexline("nes.vram[2000]", g_nes.vram, 0x40);
                hexline("nes.vram[23C0]", g_nes.vram + 0x3C0, 0x40);
                if (!g_nes.chr.empty()) hexline("nes.chr[0]", g_nes.chr.data(), 0x30);
                LOGI("  DBG nes.chr.size=%zu ppuCtrl=%02X ppuMask=%02X", g_nes.chr.size(),
                     (unsigned)g_nes.ppuCtrl, (unsigned)g_nes.ppuMask);
            }
        }
        // ★ 第 125 轮：--play-stat —— 直接从帧缓冲算"这一屏画没画出东西"。
        //   哈希闸门只能抓"变了"，抓不到"一直是黑的"（SFC 与 PCE 的黑屏哈希完全相同就吃过这个亏）。
        //   这里给三条客观口径，供 tools/regress.py 断言：
        //     非黑% = 非 0 像素占比；颜色数 = 不同 RGB565 值个数；背景% = 出现最多的那种颜色的占比。
        if (playStat) {
            const int W = core->ScreenWidth(), H = core->ScreenHeight();
            for (int sc = 0; sc < core->ScreenCount(); sc++) {
                const u16* src = core->GetScreen(sc);
                std::vector<int> cnt(65536, 0);
                int total = W * H, nonblack = 0, colors = 0, bgMax = 0;
                for (int i = 0; i < total; i++) {
                    u16 c = src[i];
                    if (c) nonblack++;
                    if (cnt[c]++ == 0) colors++;
                    if (cnt[c] > bgMax) bgMax = cnt[c];
                }
                double pn = 100.0 * nonblack / total;
                double pb = 100.0 * bgMax / total;
                LOGI("播放屏幕统计 核=%s 屏%d/%d 非黑=%.2f%% 颜色=%d 背景=%.2f%%",
                     core->CoreName(), sc + 1, core->ScreenCount(), pn, colors, pb);
                printf("播放屏幕统计 %s 屏%d 非黑=%.2f 颜色=%d 背景=%.2f\n",
                       core->CoreName(), sc, pn, colors, pb);
            }
        }
        // ★ 第 117 轮：SFC 跑完就把电池 SRAM 落盘（与 ROM 同名的 .sav）
        if (!strcmp(core->CoreName(), "sfc")) {
            const std::string sav = SFC::DefaultSavPath(playRom);
            if (g_sfc.SaveSRAM(sav)) LOGI("--play: 已保存 SRAM → %s（%d 字节）", sav.c_str(), g_sfc.sramSize);
            else LOGE("--play: SRAM 保存失败 %s", sav.c_str());
        }
        if (!playShot.empty()) {
            int W = core->ScreenWidth(), H = core->ScreenHeight();
            int nS = core->ScreenCount();
            std::vector<u32> bmp((size_t)W * H * nS);
            bool ndsHdShot = !strcmp(core->CoreName(), "nds") && NdsGet2DScale() > 1;
            bool hdFilled = false;
            if (ndsHdShot) {
                int sw0 = 0, sh0 = 0, sw1 = 0, sh1 = 0;
                const u16* s0 = NdsGetScreenHD(0, sw0, sh0);
                const u16* s1 = NdsGetScreenHD(1, sw1, sh1);
                if (s0 && s1 && sw0 == sw1 && sh0 == sh1) {
                    W = sw0; H = sh0; nS = 2;
                    bmp.assign((size_t)W * H * nS, 0xFF000000u);
                    for (int s = 0; s < 2; ++s) {
                        const u16* src = (s == 0) ? s0 : s1;
                        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                            const u16 c = src[(size_t)y * W + x];
                            const u32 r = (c >> 11) & 31, g2 = (c >> 5) & 63, b = c & 31;
                            bmp[(size_t)(s * H + y) * W + x] = 0xFF000000u | ((r * 255 / 31) << 16) | ((g2 * 255 / 63) << 8) | (b * 255 / 31);
                        }
                    }
                    hdFilled = true;
                }
            }
            if (!hdFilled && !strcmp(core->CoreName(), "psx") && yeng::GetPsxGpuScale() == 2) {
                int hw = 0, hh = 0;
                const u16* hfb = PsxGetHiResFb(hw, hh);
                if (hfb && hw > 0 && hh > 0) {
                    W = hw; H = hh; nS = 1;
                    bmp.assign((size_t)W * (size_t)H, 0xFF000000u);
                    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
                        const u16 c = hfb[(size_t)y * (size_t)W + (size_t)x];
                        const u32 r = (c >> 11) & 31, g2 = (c >> 5) & 63, b = c & 31;
                        bmp[(size_t)y * (size_t)W + (size_t)x] = 0xFF000000u | ((r * 255 / 31) << 16) | ((g2 * 255 / 63) << 8) | (b * 255 / 31);
                    }
                    hdFilled = true;
                }
            }
            if (!hdFilled) {
                for (int s = 0; s < nS; s++) {
                    const u16* src = core->GetScreen(s);
                    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
                        u16 c = src[y * W + x];
                        u32 r = (c >> 11) & 31, g2 = (c >> 5) & 63, b = c & 31;
                        bmp[(size_t)(s * H + y) * W + x] = 0xFF000000u | ((r * 255 / 31) << 16) | ((g2 * 255 / 63) << 8) | (b * 255 / 31);
                    }
                }
            }
            // R1344: 路径已带 .bmp 时不再追加（原来 --play-shot x.bmp 会生成 x.bmp.bmp）
            char bp[600];
            {
                const size_t n = playShot.size();
                const bool hasBmp = (n >= 4)
                    && (playShot[n - 4] == '.')
                    && ((playShot[n - 3] | 0x20) == 'b')
                    && ((playShot[n - 2] | 0x20) == 'm')
                    && ((playShot[n - 1] | 0x20) == 'p');
                if (hasBmp) snprintf(bp, sizeof(bp), "%s", playShot.c_str());
                else        snprintf(bp, sizeof(bp), "%s.bmp", playShot.c_str());
            }
            if (SaveBmp32(bp, (const u8*)bmp.data(), W, H * nS, true))
                LOGI("--play: 截图 %s（%dx%d × %d 屏）", bp, W, H, nS);
            else LOGE("--play: 截图失败 %s", bp);
        }
        if (!ndsHdScan.empty() && !ndshd::WriteScan(ndsHdScan)) {
            std::fprintf(stderr, "NDS HD scan failed. Check ROM and use a new output path.\n");
            return 2;
        }
        return 0;
    }
    // ★ 第 101 轮：PCE（HuC6280A）指令考卷（程序 = tools/pceexam.py 产物，邮箱逻辑 $1E00 LE）
    if (mdPceExam) { return RunPceExam(mdExpect); }   // R1791
    // ★ 第 102 轮：PCE VDC 渲染考卷（harness 注入 VRAM/SATB/VCE 场景 → RunFrame → 查 fbPce）
    if (mdPceVdcExam) { return RunPceVdcExam(); }   // R1791
    // ★ 第 102c 轮：PCE PSG 音源考卷（寄存器注入 → 跑帧 → 验证输出环的样本周期/幅值/声道平衡）
    if (mdPcePsgExam) { return RunPcePsgExam(); }   // R1791
    // ★ 第 103 轮：金手指流水线全核自测（合成码注入 → 跑帧 → 验证各核 RAM 落地）
    if (cheatCoreTest) { return RunCheatCoreTest(); } // R1799
    // ★ 第 104 轮：WSC 考卷（ROM = tools/wscexam.py 产物；邮箱 = RAM $0600 + PPU 像素）
    if (wscExam) { return RunWscExam(); }   // R1791
    // ★ 第 105 轮：WSC 声音考卷（端口注入 → 跑帧 → 验证输出环：波表方波/声道分离/噪声/语音）
    if (wscSndExam) { return RunWscSndExam(); }   // R1791
    // ★ R573：SS（SH-2 主核）考卷（ROM = tools/ssexam.py；邮箱 = WorkRAM-H $06020000）
    if (ssExam) { return RunSsExam(); }   // R1791
    // ★ R574：SS VDP2 NBG0 渲染考卷（注入 VRAM/CRAM/寄存器 → 渲染 → 像素校验）
    if (ssVdp2Exam) { return RunSsVdp2Exam(); }   // R1791
    // ★ R576：SS SCU DMA 考卷（SH-2 写寄存器启动 → 验证 VDP2 VRAM 落点）
    // ★ R605：SMS 存档状态考卷
    if (smsStateExam) { return RunSmsStateExam(); }   // R1791
    // ★ R602：SMS/GG 骨架考卷（内存映射 + mapper + VDP 端口协议）
    // R991: PS1 R3000A CPU 考卷（分支延迟槽 + 基础整数指令）
    // R994: PS1 样例 —— 一段自写程序（累加 1..10）跑完把寄存器快照写到 build/psx_state.txt
    // R1001: PS1 GTE 考卷 —— RTPS 矩阵/平移段与 IR 饱和
    // R1006: PS1 GPU 考卷 —— GP0 命令解析与回读
    // R1027: PS1 SPU 考卷 —— ADPCM 解码与寄存器
    // R1031: PS1 CD-ROM 考卷
    // R1033: PS1 状态 —— 各部件实现度对齐其它核的口径
    // R1043: PS1 五部件联合 demo —— CPU 循环 + GTE 投影 + GPU 多边形 + SPU 发声 + CD 读扇区
    // R1052: 改成 5 帧动画 —— 每帧用 GTE 重新投影一个移动的顶点并重绘，
    //        画面哈希必须逐帧不同（之前 5 帧画面完全一样，等于静止画面）
    // R1053: PS1 手柄（SIO0）考卷
    if (psxPadExam) { return RunPsxPadExam(); }   // R1791
    // R1113: 音频导出移到 src/core/psx_wav.cpp（客机程序驱动 SPU）
    // R1142: MSX1 考卷 / 样例
    if (msxExam) { return RunMsxExam(); }
    if (msxSample) { return RunMsxSample(); }
    if (msxStatus) { return RunMsxStatus(); }   // R1157
    if (zxExam) { return RunZxExam(); }   // R1181
    if (zxStatus) { return RunZxStatus(); }   // R1197
    if (!coreStatusId.empty()) { return RunCoreStatus(coreStatusId.c_str()); }   // R1209
    if (!resetProbeId.empty()) { return RunResetProbe(resetProbeId.c_str()); }   // R1238
    if (!saveProbeId.empty()) { return RunSaveProbe(saveProbeId.c_str()); }   // R1239
    if (!msxAudioRom.empty()) { return RunMsxAudio(msxAudioRom.c_str(), msxAudioFrames); }   // R1243
    if (zxSample) { return RunZxSample(); }   // R1243
    if (coreGenKind == 1) {   // R1210
        return RunCoreSoak(coreGenId.c_str(), coreGenRom.c_str(), coreGenFrames);
    }
    if (coreGenKind == 7) {   // R1262: 通用 --<核>-perf（跑帧耗时）
        return RunCorePerf(coreGenId.c_str(), coreGenRom.c_str(), coreGenFrames);
    }
    if (coreGenKind == 6) {   // R1256: 通用 --<核>-cheat（自由文本码）
        return RunCheatText(coreGenId.c_str(), coreGenRom.c_str());
    }
    if (coreGenKind == 5) {   // R1253: 通用 --<核>-rom-test
        return RunCoreRomTest(coreGenId.c_str(), coreGenRom.c_str(), coreGenFrames);
    }
    if (coreGenKind == 4) {   // R1252: 通用 --<核>-sample
        return RunCoreSample(coreGenId.c_str(), coreGenRom.c_str(), coreGenFrames);
    }
    if (coreGenKind == 3) {   // R1244: 通用 --<核>-audio
        return RunCoreAudio(coreGenId.c_str(), coreGenRom.c_str(), coreGenFrames);
    }
    if (coreGenKind == 2) {   // R1210
        return RunCoreRoundtrip(coreGenId.c_str(), coreGenRom.c_str(), coreGenFrames);
    }
    if (zxAudio) {   // R1207
        const std::string& p = zxAudioRom.empty() ? std::string("gba/hmds-zx-ay.rom") : zxAudioRom;
        return RunZxAudio(p.c_str(), zxAudioFrames);
    }
    if (!zxRomTest.empty()) { return RunZxRomTest(zxRomTest.c_str()); }   // R1183
    if (!zxRoundTrip.empty()) { return RunZxRoundTrip(zxRoundTrip.c_str(), zxRtFile.c_str(), zxRtFrames); }   // R1185
    if (!zxSoak.empty()) { return RunZxSoak(zxSoak.c_str(), zxRtFrames); }   // R1185
    if (claimAudit) { return RunClaimAudit(); } // R1799
    if (!msxRomTest.empty()) { return RunMsxRomTest(msxRomTest.c_str()); }   // R1149
    if (!msxSoak.empty()) { return RunMsxSoak(msxSoak.c_str(), msxSoakFrames); }   // R1172
    if (!msxRoundTrip.empty()) { return RunMsxRoundTrip(msxRoundTrip.c_str(), msxRtFile.c_str(), msxSoakFrames); }   // R1174
    if (psxWav) { return RunPsxWavExport(); }
    if (psxDemoWav) { return RunPsxDemoWav(); }   // R1114
    if (psxSweep) { return RunPsxSweep(); }   // R1108
    // R1077: 存档经过文件系统（不是只在内存里搬）
    // R1078: 同一场景存两次必须逐字节相同（防未初始化内存混入）
    if (psxSaveTest) { return RunPsxSaveTest(); }   // R1791
    if (psxDemo) { return RunPsxDemo(); }   // R1791
    if (psxStatus) { return RunPsxStatus(); }   // R1791
    if (psxCdExam) { return RunPsxCdExam(); }   // R1791
    if (psxSpuExam) { return RunPsxSpuExam(); }   // R1791
    if (psxGpuExam) { return RunPsxGpuExam(); }   // R1791
        if (ndsRenderExam) { return RunNdsRenderExam(); }   // R1476
        if (psxGteMxExam) { return RunPsxGteMxExam(); }   // R1463
    if (psxGteExam) { return RunPsxGteExam(); }   // R1791
    if (psxSample) { return RunPsxSample(); }   // R1791
    if (psxCpuExam) { return RunPsxCpuExam(); }   // R1791
    if (smsExam) { return RunSmsExam(); }   // R1791
    // ★ R595：SS 存档状态 + 输入位考卷
    // ★ R598：CPS1 存档状态考卷（68K 上下文 + RAM/GFX/寄存器 + Z80）
    if (cps1StateExam) { return RunCps1StateExam(); }   // R1791
    if (ssStateExam) { return RunSsStateExam(); }   // R1791
    // ★ R593：SS CD 镜像读取考卷（.iso 2048 / .cue+.bin 2352 / 错误路径）
    if (ssCdExam) { return RunSsCdExam(); }   // R1791
    if (ssDmaExam) { return RunSsDmaExam(); } // R1799
    // ★ R578：CPS1 渲染考卷（harness 注入 gfxRom/gfxRam/CPS-A → 渲染 → 像素校验）
    if (cps1Exam) { return RunCps1Exam(); }   // R1791
    // ★ R579：CPS1 Z80 音频总线考卷（ROM = tools/cps1z80exam.py；锁存读/存储/YM2151 写）
    if (cps1Z80Exam) { return RunCps1Z80Exam(); } // R1799
    // ★ R584：CPS1 OKI ADPCM 考卷（harness 注入采样 ROM → Z80 写 0xF002 启动 → 验证解码环）
    if (cps1OkiExam) { return RunCps1OkiExam(); } // R1799
    // ★ 第 106 轮：SFC 考卷（ROM = tools/sfcexam.py；邮箱 = WRAM $7E:1000）
    //   CPU/总线 ⇒ 期望表；PPU/DMA/手柄/NMI ⇒ harness 注入场景后查 fbSfc/寄存器/内存。
    if (sfcExam) { return RunSfcExam(); }   // R1791
    // ★ 第 89 轮：NES 核心分支（nestest 黄金对拍模式）
    // ★ 第 93 轮：MD 核心分支（68K 考卷）
    if (coreMd) { return RunCoreMdCli(mdRom, mdExpect, mdExam, cheatDat, cheatGame, cheatApplyFrame); } // R1799
    if (coreNes) { return RunCoreNesCli(nesRom, nesPpuExpect, nesPpuExam, nesSteps, cheatDat, cheatGame, cheatApplyFrame); } // R1799
    // ★ 第 83 轮：GB 核心分支（自检夹具先行；PPU/窗口路径 R84+ 接入）
    if (coreGb) { return RunCoreGbCli(gbRom, gbExpect, gbWavPath, gbSelfTest, gbFrames, testFrames, cheatDat, cheatGame, cheatApplyFrame); } // R1799
    // ★ 第 75 轮：GBA 核心分支（与 NDS 主干并列；不载 NDS ROM、不开窗口）
    if (coreGba) { return RunCoreGbaCli(gbaRom, gbaExpect, gbaShot, gbaBackupName, gbaSavPath, gbaWavPath, gbaSelfTest, gbaSavNone, gbaSavSave, gbaKeysGiven, gbaKeys, gbaFrames, testFrames, gbaSavMode, cheatDat, cheatGame, cheatApplyFrame); } // R1799
    std::string err;
    if (!startInHome) {
        // R1861 / R1864: 桌面端直读 .7z / .zip / .cso / .chd (v5) / .m3u / GBA-VC .cia 容器
        std::string resolvedCoreCli;
        const std::string origRomPath = romPath;
        if (yandroid::Is7zPath(romPath.c_str()) || yandroid::IsZipPath(romPath.c_str()) ||
            yandroid::IsCsoPath(romPath.c_str()) || yandroid::IsChdPath(romPath.c_str()) ||
            yandroid::IsCiaPath(romPath.c_str()) || HasExtCI(romPath, ".m3u")) {
            std::string resolvedRom;
            if (!yandroid::ResolveRomPath(romPath, ".", resolvedRom, resolvedCoreCli, err)) {
                ReportError("解压/解析容器失败", err.c_str(),
                            "确认压缩包未加密且内含受支持的卡带 ROM", !testMode);
                return 1;
            }
            LOGI("容器直读: %s -> %s (核心=%s)", romPath.c_str(), resolvedRom.c_str(), resolvedCoreCli.c_str());
            romPath = resolvedRom;
        }
        g_core = !resolvedCoreCli.empty() ? CoreById(resolvedCoreCli.c_str()) : nullptr;
        if (!g_core) g_core = CreateCoreForPath(romPath);
        if (!g_core) { g_core = CoreById("nds"); }
        g_audioRate = g_core->SampleRate();
        if (!g_core->LoadROM(romPath, err)) {
            ReportError("载入 ROM 失败", err.c_str(),
                        "确认文件没被占用/没损坏；扩展名要跟核匹配（可用 --core 显式指定）", !testMode);
            return 1;
        }
        g_core->Reset();
        if (g_core != CoreById("nds") && !savNone) LoadDesktopBattery(g_core, origRomPath);
        // ★ 第 261 轮：--state-check —— 用当前核校验一个存档文件能不能读回（跨端/跨版本兼容检查）
        if (!stateCheckPath.empty()) {
            FILE* f = FileOpenUTF8(stateCheckPath.c_str(), "rb");
            if (!f) {
                LOGI("存档检查: 读不到文件 %s", stateCheckPath.c_str());
                printf("存档检查: 读不到文件 %s\n", stateCheckPath.c_str());
            } else {
                std::vector<u8> st;
                u8 buf[65536];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), f)) > 0) st.insert(st.end(), buf, buf + n);
                fclose(f);
                const bool ok = g_core->LoadState(st);
                LOGI("存档检查: %s（核 %s，%zu 字节）⇒ %s", stateCheckPath.c_str(), g_core->CoreName(),
                     st.size(), ok ? "兼容" : "不兼容");
                printf("存档检查: %s ⇒ %s（核 %s，%zu 字节）\n", stateCheckPath.c_str(),
                       ok ? "兼容" : "不兼容", g_core->CoreName(), st.size());
                return ok ? 0 : 2;
            }
            return 0;
        }
        CrashSetContext(romPath.c_str(), g_core->CoreName());   // ★ 第 128 轮
        g_curRomPath = romPath;                                 // ★ 第 129 轮
        // ★ 第 272 轮：存档批量导出/导入（必须在 g_curRomPath 赋值之后，才能算出 base 路径）
        if (savesMode != 0) return RunSavesTool(savesMode == 1, savesPath);
        // ★ 第 103 轮：金手指流水线（窗口路径全核：按 CoreName 路由到各核的 CheatEngine）
        if (!cheatDat.empty()) {
            CheatEngine* ce = nullptr;
            const char* cn = g_core->CoreName();
            if      (!strcmp(cn, "nds")) ce = &g_nds.cheat;
            else if (!strcmp(cn, "gba")) ce = &g_gba.cheat;
            else if (!strcmp(cn, "gb"))  ce = &g_gb.cheat;
            else if (!strcmp(cn, "nes")) ce = &g_nes.cheat;
            else if (!strcmp(cn, "md"))  ce = &g_md.cheat;
            else if (!strcmp(cn, "pce")) ce = &g_pce.cheat;
            else if (!strcmp(cn, "wsc")) ce = &g_wsc.cheat;   // ★ 第 131 轮
            else if (!strcmp(cn, "sfc")) ce = &g_sfc.cheat;   // ★ 第 131 轮
            if (ce && ce->LoadUsrCheat(cheatDat.c_str())) {
                int gi = ce->FindGame(cheatGame.c_str());
                if (gi >= 0) ce->SelectGame(gi);
                // 应用起始帧路由到对应核
                if      (!strcmp(cn, "nds")) g_nds.cheatApplyFrom = cheatApplyFrame;
                else if (!strcmp(cn, "gba")) g_gba.cheatApplyFrom = cheatApplyFrame;
                else if (!strcmp(cn, "gb"))  g_gb.cheatApplyFrom  = cheatApplyFrame;
                else if (!strcmp(cn, "nes")) g_nes.cheatApplyFrom = cheatApplyFrame;
                else if (!strcmp(cn, "md"))  g_md.cheatApplyFrom  = cheatApplyFrame;
                else if (!strcmp(cn, "pce")) g_pce.cheatApplyFrom = cheatApplyFrame;
                else if (!strcmp(cn, "wsc")) g_wsc.cheatApplyFrom = cheatApplyFrame;   // ★ 第 131 轮
                else if (!strcmp(cn, "sfc")) g_sfc.cheatApplyFrom = cheatApplyFrame;   // ★ 第 131 轮
                LOGI("金手指: dat=%s game=%s（%s）applyFrom=%d", cheatDat.c_str(), cheatGame.c_str(), cn, cheatApplyFrame);
            }
        }
        LOGI("窗口: 活动核=%s 采样率=%d 屏数=%d", g_core->CoreName(), g_audioRate, g_core->ScreenCount());
        // ★ 第 66 轮：存档设备初始化 —— 默认与 ROM 同目录同名 `.sav`；文件尺寸即容量（检测优先于默认值）
        // ★ 第 97 轮：仅 NDS 核有备份芯片存档模型；其他核跳过
        if (g_core == CoreById("nds")) {
        if (!savNone) {
            std::string sp = savPath;
            if (sp.empty()) {
                size_t dot = romPath.rfind('.');
                sp = (dot == std::string::npos) ? (romPath + ".sav") : (romPath.substr(0, dot) + ".sav");
            }
            g_nds.savePath = sp;
            if (!g_nds.SaveLoadFile(sp)) {
                if (!yandroid::IsMissingFile(sp)) {
                    LOGE("存档: 无法载入已有存档，已取消启动以免覆盖 %s", sp.c_str());
                    return 1;
                }
                if (savKb > 8192) { LOGE("存档: 容量不能超过 8192 KB"); return 1; }
                if (savKb > 0) g_nds.save.assign((size_t)savKb * 1024, 0xFF);
                LOGI("存档: 未找到 %s ⇒ 新建空白 %zu KB（地址字节数=%d）", sp.c_str(), g_nds.save.size() / 1024, g_nds.SaveAddrBytes());
            }
        } else {
            LOGI("存档: --sav-none ⇒ 不读不写（当前缓冲 %zu KB，仅内存）", g_nds.save.size() / 1024);
        }
        }   // ★ 第 97 轮：NDS 存档守卫结束
    }
    {   // 环境变量兜底（与 CLI 等价；CLI 优先）
        const char* ea = getenv("HMDS_SAV_ADDR");
        if (ea) { int k = atoi(ea); if (k >= 1 && k <= 4) g_nds.saveAddrBytesCfg = k; }
    }
    if (savSelftest) {
        bool ok = g_nds.SaveSelfTest();
        LOGI("存档自检: 结果=%s", ok ? "PASS" : "FAIL");
    }
    // ★ 第 70 轮：读档（在 Reset + 存档初始化之后、主循环之前）
    if (!stateLoadPath.empty()) {
        std::string err2;
        if (!g_nds.LoadState(stateLoadPath, err2)) LOGW("状态: 载入失败 %s（%s）", stateLoadPath.c_str(), err2.c_str());
    }
    // ★ 第 73 轮：扫描验证 —— 主循环前装载候选（非空 scanHits 即开启 WriteMem 记录）
    if (!scanVerifyPath.empty()) {
        ScanState vst; std::string verr;
        if (ScanLoad(vst, scanVerifyPath, verr)) {
            ScanWatchSet(vst);
            g_nds.scanWatchOn = true;                     // 开启 WriteMem 记录（钩子在 nds.cpp）
        } else LOGW("扫描验证: %s", verr.c_str());
    }
    if (testMode) {
        LOGI("测试模式：运行 %d 帧", testFrames);
        // 第 38 轮：--touchseq 事件按帧号排序（简单插入排序，n<=64）
        for (int a = 1; a < tsN; a++) {
            int f = tsFrame[a]; bool o = tsOn[a], h = tsHasXY[a]; int x = tsX[a], y = tsY[a];
            int b = a - 1;
            while (b >= 0 && tsFrame[b] > f) {
                tsFrame[b+1] = tsFrame[b]; tsOn[b+1] = tsOn[b];
                tsHasXY[b+1] = tsHasXY[b]; tsX[b+1] = tsX[b]; tsY[b+1] = tsY[b];
                b--;
            }
            tsFrame[b+1] = f; tsOn[b+1] = o; tsHasXY[b+1] = h; tsX[b+1] = x; tsY[b+1] = y;
        }
        g_nds.ioHistOn = true;
        g_nds.cheatApplyFrom = cheatApplyFrame;   // ★ 第 62 轮
        // ★ 第 63 轮：**金手指必须在测试循环之前载入并启用**（旧版放在循环之后 ⇒ 循环内无从应用）
        if (!cheatDat.empty()) {
            LOGI("金手指: 选项 dat=%s game=%s on=[%s] cfg=[%s] export=[%s] applyFrom=%d", cheatDat.c_str(), cheatGame.c_str(), cheatOn.c_str(), cheatCfg.c_str(), cheatExport.c_str(), cheatApplyFrame);
            if (!g_nds.cheat.LoadUsrCheat(cheatDat.c_str())) {
                ReportError("金手指库载入失败", g_nds.cheat.lastError.c_str(),
                            "确认 --cheat-dat 指向 usrcheat.dat；没有库也能手动 --cheat-import 文本", !testMode);
            } else {
                int gi = g_nds.cheat.FindGame(cheatGame.c_str());
                if (gi < 0) LOGW("金手指: 未找到游戏 %s", cheatGame.c_str());
                else if (!g_nds.cheat.SelectGame(gi)) LOGW("金手指: 解析条目失败：%s", g_nds.cheat.lastError.c_str());
                else {
                    const CheatGame* g = g_nds.cheat.Cur();
                    // ★ 第 255 轮：文本导入（`!名称` + 8+8 十六进制码行）
                    if (!cheatImport.empty()) {
                        int ai = 0, al = 0;
                        if (CheatImportText(cheatImport.c_str(), const_cast<CheatGame&>(*g), &ai, &al)) {
                            LOGI("金手指: 导入 %d 条 / %d 行 ← %s", ai, al, cheatImport.c_str());
                            if (!cheatCfg.empty() && CheatConfigSave(*g, cheatCfg.c_str()))
                                LOGI("金手指: 导入后已写入配置 %s", cheatCfg.c_str());
                        } else {
                            LOGW("金手指: 导入失败（没有识别到码行）%s", cheatImport.c_str());
                        }
                    }
                    LOGI("金手指(预载): 目标 %s「%s」条目=%d master=%d", g->code, g->name.c_str(),
                         (int)g->items.size(), (int)g->master.size());
                    g_cheatSource = "cheats.db";
                    memcpy(g_cheatCode, g->code, 4); g_cheatCode[4] = 0;   // ★ 第 74 轮：表头跟着真实游戏码
                    // ★ 第 68 轮：首次运行（无任何收藏）按预置关键词自动标记"常用"
                    { int autoFav = CheatAutoFavorites(const_cast<CheatGame&>(*g));
                      if (autoFav) LOGI("金手指: 已按预置关键词自动标记 %d 条常用项", autoFav); }
                    // ★ 第 64 轮：先载入每游戏配置（--cheat-on 再叠加）
                    if (!cheatCfg.empty()) {
                        if (CheatConfigLoad(const_cast<CheatGame&>(*g), cheatCfg.c_str())) {
                            int on0 = 0; for (auto& it : g->items) if (it.enabled) on0++;
                            LOGI("金手指: 已载入配置 %s（启用 %d 条）", cheatCfg.c_str(), on0);
                        }
                        else LOGW("金手指: 配置 %s 不存在（将新建）", cheatCfg.c_str());
                    }
                    // ★ 第 64 轮：名称编码兜底统计
                    { int bad = 0; for (auto& it : g->items) if (!Utf8Valid(it.name)) bad++;
                      if (bad) LOGW("金手指: %d 个条目名为非 UTF-8（疑似 GBK；功能不受影响，UI 将标注）", bad); }
                    if (!cheatOn.empty()) {
                        int turned = 0;
                        if (cheatOn == "all") { for (auto& it : const_cast<CheatGame*>(g)->items) { it.enabled = true; turned++; } }
                        else if (cheatOn[0] >= '0' && cheatOn[0] <= '9' && cheatOn.find_first_not_of("0123456789") == std::string::npos) {
                            int k = atoi(cheatOn.c_str());
                            if (k >= 0 && k < (int)g->items.size()) { const_cast<CheatGame*>(g)->items[k].enabled = true; turned = 1; }
                        } else {
                            for (auto& it : const_cast<CheatGame*>(g)->items)
                                if (it.name.find(cheatOn) != std::string::npos) { it.enabled = true; turned++; }
                        }
                        LOGI("金手指: 已启用 %d 条（--cheat-on %s）；应用起始帧=%d", turned, cheatOn.c_str(), cheatApplyFrame);
                    }
                }
            }
        }
        // ★ 第 74 轮：记忆库一键导入面板（循环前 ⇒ 循环内才应用得到；无 dat 时合成游戏壳）
        if (memImport) MemDoImport(g_mem, memLibPath, cheatGame, memImportAll, memSel);
        for (int i = 0; i < testFrames; i++) {
            u16 km = keyOverride ? keyMask : 0x0FFF;
            for (int k = 0; k < keyAtN; k++) if (i >= keyAtFrame[k]) km = keyAtMask[k];   // 时间表取最后一条生效
            g_nds.SetKeyMask(km);
            if (touchPulseOn) {
                int per = tpOn + tpOff; if (per < 1) per = 1;
                bool on = (i % per) < tpOn;
                g_nds.SetTouch(on, on ? tpX : 0, on ? tpY : 0);
            }
            if (touchAtOn) {   // 第 29 轮：把触摸上升沿安排到指定帧（消费者已上线之后）
                bool on = (i >= taStart) && (taEnd <= 0 || i < taEnd);
                g_nds.SetTouch(on, on ? taX : 0, on ? taY : 0);
            }
            if (tsN > 0) {   // 第 38 轮：--touchseq 关键帧序列
                // 注意：在首条事件帧之前**不触碰**触摸状态（让 --touchpulse/--touchat 有机会先过 splash），
                // 只从首条事件起接管。这样可以与 --touchpulse 组合。
                int chosen = -1;
                for (int k = 0; k < tsN; k++) { if (tsFrame[k] <= i) chosen = k; else break; }
                if (chosen >= 0) {
                    bool on = tsOn[chosen];
                    int cx = 128, cy = 96;   // 最近一次带坐标的 on 事件坐标（缺省沿用）
                    for (int k = 0; k <= chosen; k++) if (tsOn[k] && tsHasXY[k]) { cx = tsX[k]; cy = tsY[k]; }
                    g_nds.SetTouch(on, on ? cx : 0, on ? cy : 0);
                }
            }
            // 第 49 轮诊断：--poke9 在指定帧的起始处写一次（默认不指定 ⇒ 整段无效）
            for (int p9 = 0; p9 < poke9N; p9++)
                if (!poke9Done[p9] && i >= poke9Frame[p9]) {
                    g_nds.WriteMem(1, poke9Addr[p9], poke9Val[p9], poke9Size[p9]);
                    poke9Done[p9] = true;
                    LOGI("poke9: 帧%d 写 0x%08X = 0x%X (size%d)", i, poke9Addr[p9], poke9Val[p9], poke9Size[p9]);
                }
            if (g_core) g_core->RunFrame(); else g_nds.RunFrame();
        { static unsigned _pceTick = 0;
          if (!g_pce.romPath.empty()) {
              if ((++_pceTick % 600) == 0) {   // R918: 与 MD 的 600 帧口径统一
                  const bool _ok = g_pce.PceSaveSramFor(g_pce.romPath);
                  LOGI("PCE SRAM: %s %s", _ok ? "saved" : "save-failed", PCE::PceSramPathFor(g_pce.romPath).c_str()); } } }   // R849
        if (!g_wsc.romPath.empty() && (g_wsc.frame % 600) == 0 && g_wsc.frame > 0) {   // R918: 统一 600 帧
            const bool _ok = g_wsc.WscSaveSramFor(g_wsc.romPath);
            LOGI("WSC SRAM: %s %s", _ok ? "saved" : "save-failed", WSC::WscSramPathFor(g_wsc.romPath).c_str()); }   // R838
        { static bool _pceDone = false; if (!_pceDone && getenv("PCE_SRAM_TEST")) { _pceDone = true;   // R846
            for (int i = 0; i < 0x2000; i++) g_pce.sram[i] = (u8)(i * 3 + 1);
            const bool sv = g_pce.PceSaveSram("build/pce_test.sav");
            for (int i = 0; i < 0x2000; i++) g_pce.sram[i] = 0;
            const bool ld = g_pce.PceLoadSram("build/pce_test.sav");
            bool same = true;
            for (int i = 0; i < 0x2000; i++) if (g_pce.sram[i] != (u8)(i * 3 + 1)) { same = false; break; }
            const bool miss = !g_pce.PceLoadSram("build/no_such_pce.sav");
            LOGI("PCE SRAM: save=%d load=%d same=%d miss_false=%d", (int)sv, (int)ld, (int)same, (int)miss); } }
        { static bool _wscDone = false; if (!_wscDone && getenv("WSC_SRAM_TEST")) { _wscDone = true;   // R828
            for (int i = 0; i < 0x40000; i++) g_wsc.sram[i] = (u8)(i * 5 + 7);
            const bool sv = g_wsc.WscSaveSram("build/wsc_test.sav");
            for (int i = 0; i < 0x40000; i++) g_wsc.sram[i] = 0;
            const bool ld = g_wsc.WscLoadSram("build/wsc_test.sav");
            bool same = true;
            for (int i = 0; i < 0x40000; i++) if (g_wsc.sram[i] != (u8)(i * 5 + 7)) { same = false; break; }
            const bool miss = !g_wsc.WscLoadSram("build/no_such_wsc.sav");
            const std::string wp = WSC::WscSramPathFor("gba/x.wsc");
            LOGI("WSC path: %s", wp.c_str());
            LOGI("WSC SRAM: save=%d load=%d same=%d miss_false=%d", (int)sv, (int)ld, (int)same, (int)miss); } }
        // R687：MD 音频推进（方案 B：主循环层，不侵入 RunFrame）
        if ((coreMd || !g_md.rom.empty()) && getenv("MD_AUDIO_ON") && !g_md.fmEnable) {
            g_md.fmEnable = true; g_md.fmTl = 0; g_md.fmPhase = 0x40000000; g_md.fmAr = 0; g_md.fmDr = 0;
            { const char* dr = getenv("MD_AUDIO_DR"); if (dr && dr[0]) { int v = atoi(dr); if (v > 0) g_md.fmDr = (u8)(v > 255 ? 255 : v); } }
            LOGI("MD audio: enabled by MD_AUDIO_ON");
        }
        if (coreMd || !g_md.rom.empty()) { g_md.MdAudioFrame(735); g_md.MdAudioConsume(4096); }
        if ((coreMd || !g_md.rom.empty()) && !g_md.irq6Mask && getenv("MD_IRQ6"))
            g_md.Irq6SetMask(true);   // R752: 用于实测 IRQ6 送达
        if ((coreMd || !g_md.rom.empty()) && g_md.mdFrames > 0 && (g_md.mdFrames % 60) == 0) LOGI("MD frames: %u", g_md.mdFrames);
        if ((coreMd || !g_md.rom.empty()) && g_md.mdFrames == 60) { const bool okB = g_md.MdSaveBmp("build/md_frame.bmp"); LOGI("MD BMP: %d writes=%u", (int)okB, g_md.fbWrites); }   // R774
            g_md.MdSaveBmp("build/md_plane.bmp");   // R802b: 先存测试图，避免被 VDP 覆盖
        if ((coreMd || !g_md.rom.empty()) && g_md.mdFrames == 60) { g_md.MdInjectDemoPlane(); g_md.RenderPlaneA(); g_md.RenderSprites(0); g_md.MdInjectVdpDemo(); g_md.RenderVdpFrame(); const bool okV = g_md.MdSaveBmp("build/md_vdp.bmp"); LOGI("MD VDP BMP: %d", (int)okV); const bool okP = g_md.MdSaveBmp("build/md_plane.bmp"); LOGI("MD PLANE BMP: %d writes=%u", (int)okP, g_md.fbWrites); }   // R783
        if ((coreMd || !g_md.rom.empty()) && g_md.mdFrames > 0 && (g_md.mdFrames % 60) == 0) LOGI("MD IRQ6 requests=%u", g_md.irq6Requests);
        if ((coreMd || !g_md.rom.empty()) && g_md.mdFrames > 0 && (g_md.mdFrames % 60) == 0) LOGI("MD IRQ6 acks=%u", g_mdIrqAcks);
        if ((coreMd || !g_md.rom.empty()) && !g_md.romPath.empty() && g_md.mdAudioTicks > 0 && (g_md.mdAudioTicks % 600) == 0) {
            const bool _sv = g_md.MdSaveSramFor(g_md.romPath);   // SRAM autosave every 600 ticks
            LOGI("MD SRAM: %s %s", _sv ? "saved" : "save-failed", MD::MdSramPathFor(g_md.romPath).c_str());
        }
        if ((coreMd || !g_md.rom.empty()) && g_md.mdAudioTicks > 0 && (g_md.mdAudioTicks % 60) == 0)
            LOGI("MD audio stats: %s", g_md.MdAudioStats().c_str());   // ★ R595：测试模式不再写死 NDS
            // ★ 第 70 轮：测试模式按帧保存状态
            if (i == stateSaveFrame) {
                std::string err3;
                if (g_nds.SaveState(stateSavePath, err3)) LOGI("状态: 帧 %d 已保存 → %s", i, stateSavePath.c_str());
                else LOGW("状态: 保存失败（%s）", err3.c_str());
            }
            // ★ 第 66 轮：存档周期性落盘（每 1200 帧 = 约 20 秒游戏时间；避免进程异常退出丢档）
            if (!savNone && g_nds.saveDirty && (i % 1200) == 1199) g_nds.SaveWriteFile(g_nds.savePath);
            // ★ 第 62 轮：金手指补丁层（帧边界应用已启用条目；--cheat-apply <帧> 起生效）
            if (cheatApplyFrame >= 0 && i >= cheatApplyFrame)
                g_nds.cheat.RunEnabled(g_nds.cheatState, g_nds.cheatMem);
            // 第 26 轮：显示内存内容哈希 —— 直接回答"第几帧起画面内容不再变化"
            if (vhashOn && ((i + 1) % vhashEvery == 0)) {
                u64 h1 = 1469598103934665603ULL, h2 = 1469598103934665603ULL, h3 = 1469598103934665603ULL;
                for (size_t k = 0; k < sizeof(g_nds.vram); k++) h1 = (h1 ^ g_nds.vram[k]) * 1099511628211ULL;
                for (size_t k = 0; k < sizeof(g_nds.pal);  k++) h2 = (h2 ^ g_nds.pal[k])  * 1099511628211ULL;
                for (size_t k = 0; k < sizeof(g_nds.oam);  k++) h3 = (h3 ^ g_nds.oam[k])  * 1099511628211ULL;
                LOGI("内容哈希 帧%4d VRAM=%016llX PAL=%016llX OAM=%016llX", i + 1,
                     (unsigned long long)h1, (unsigned long long)h2, (unsigned long long)h3);
            }
        }
        // ★ 第 123 轮：渲染闸门 —— 帧缓冲哈希。与 vhash（显存内容）互补：
        //   vhash 反映"游戏往显存写了什么"，screenhash 反映"我们最终画出来是什么"，
        //   PPU 回归只有后者能抓到（例如调色板映射/合成/缩放错了时 vhash 不变、画面却变了）。
        if (screenHashOn) {
            u64 h1 = 1469598103934665603ULL, h2 = 1469598103934665603ULL;
            for (size_t k = 0; k < (size_t)256 * 192; k++) h1 = (h1 ^ g_nds.screenTop[k]) * 1099511628211ULL;
            for (size_t k = 0; k < (size_t)256 * 192; k++) h2 = (h2 ^ g_nds.screenBot[k]) * 1099511628211ULL;
            LOGI("屏幕哈希 帧%d TOP=%016llX BOT=%016llX", testFrames + 1,
                 (unsigned long long)h1, (unsigned long long)h2);
        }
        LOGI("测试结束：ARM9 指令 %llu，ARM7 指令 %llu",
             (unsigned long long)g_nds.cpu9.instrCount, (unsigned long long)g_nds.cpu7.instrCount);
        LOGI("IRQ 计数：ARM9=%d ARM7=%d", g_nds.irqCount[0], g_nds.irqCount[1]);
        // 第 25 轮：卡带活动统计（判断游戏是否在无限扫描 ROM）
        LOGI("卡带统计：命令总=%llu 读块=%llu 累计=%lluKB 首址=0x%08X 末址=0x%08X 最大址=0x%08X",
             (unsigned long long)g_nds.cardCmdCount, (unsigned long long)g_nds.cardReadBlocks,
             (unsigned long long)(g_nds.cardBytes / 1024), g_nds.cardFirstAddr, g_nds.cardLastAddr, g_nds.cardMaxAddr);
        // 第 25 轮：显示内存写活动统计（判断"画面何时停更"）
        {
            char bk[512] = {0}; int q = 0;
            for (int b = 0; b < 64; b++)
                if (g_nds.vramBucket[b])
                    q += snprintf(bk + q, sizeof(bk) - q, " %d-%d:%u", b*64, b*64+63, g_nds.vramBucket[b]);
            LOGI("显示写统计：VRAM=%llu(末帧%u) 调色板=%llu(末帧%u) OAM=%llu(末帧%u)",
                 (unsigned long long)g_nds.vramWrites, g_nds.vramLastFrame,
                 (unsigned long long)g_nds.palWrites, g_nds.palLastFrame,
                 (unsigned long long)g_nds.oamWrites, g_nds.oamLastFrame);
            LOGI("VRAM写分桶(64帧/桶):%s", bk);
        }
        // 第 26 轮：SPU 统计（看 ARM7 声音驱动是否真的启动过通道、start 位是否已自清）
        {
            u32 busy = 0;
            for (int c = 0; c < 16; c++) if (g_nds.spuChBusy[c]) busy++;
            LOGI("SPU 统计：start 次数=%u 当前忙通道数=%u/16", g_nds.spuStartCnt, busy);
        }
        // 第 29 轮：--pccount 的精确执行计数（每次取指 +1，不受 --pclog 去重影响）
        for (int k = 0; k < g_pcCountN; k++)
            LOGI("PC计数 0x%08X: cpu0=%llu cpu1=%llu", g_pcCountAddr[k],
                 (unsigned long long)g_pcCountHit[0][k], (unsigned long long)g_pcCountHit[1][k]);
        // 第 20 轮：定时器末态（区分"游戏关掉了定时器" vs "我们的周期推进断了"）
        for (int c = 0; c < 2; c++)
            for (int t = 0; t < 4; t++) {
                const NDS::Timer& tm = g_nds.timers[c][t];
                if (tm.enable || tm.counter)
                    LOGI("定时器 cpu%d TM%d: 启用=%d IRQ=%d 分频=%u 重载=%u 计数=%u sub=%u",
                         c, t, (int)tm.enable, (int)tm.irq, tm.prescaler, tm.reload, tm.counter, tm.sub);
            }
        // 第 20 轮：按中断源统计（找"已使能但从不触发"的中断源）
        static const char* IRQN[32] = {
            "VBlank","HBlank","VCount","TMR0","TMR1","TMR2","TMR3","SIO/RCNT",
            "DMA0","DMA1","DMA2","DMA3","Keypad","GamePak","-","-",
            "IPC同步","IPC发空","IPC收非空","卡带传输","卡带IREQ","几何FIFO","开合盖","SPI",
            "WiFi","-","-","-","-","-","-","-" };
        for (int c = 0; c < 2; c++) {
            std::string s;
            for (int b = 0; b < 32; b++)
                if (g_nds.irqBySrc[c][b]) s += (s.empty() ? "" : " ") + std::string(IRQN[b]) + "=" + std::to_string(g_nds.irqBySrc[c][b]);
            LOGI("中断源 cpu%d: %s", c, s.c_str());
        }
        // 第 19 轮探针：停机/中断事件对账（进入 vs 返回、被 I 位屏蔽的唤醒）
        for (int c = 0; c < 2; c++) {
            CPU<BusView>& cpu = (c == 0) ? g_nds.cpu9 : g_nds.cpu7;
            LOGI("事件探针 cpu%d：取IRQ=%u 由IRQ返回=%u | 停机进入=%u 停机唤醒=%u 唤醒被I屏蔽=%u",
                 c, cpu.irqTakeCnt, cpu.irqRetCnt, cpu.haltEnterCnt, cpu.haltWakeCnt, cpu.haltBlockedI);
        }
        // 第 19 轮 IPC 探针：判断 ARM9 发送重试循环的成因
        for (int c = 0; c < 2; c++) {
            int o = 1 - c;
            LOGI("IPC 探针 cpu%d：空读=%u 发送=%u(未使能=%u/队满=%u) | 状态cnt=0x%04X 本方队列=%d 对方队列=%d 同步=0x%04X",
                 c, g_nds.ipcRxEmptyCnt[c], g_nds.ipcSendCnt[c], g_nds.ipcSendOffCnt[c], g_nds.ipcSendErrCnt[c],
                 g_nds.ipcFifoCtrl[c], g_nds.fifoCount[c], g_nds.fifoCount[o], g_nds.ipcSync[c]);
        }
        for (int c = 0; c < 2; c++) {
            char buf[1024] = {0}; int q = 0;
            for (int n = 0; n < 256; n++)
                if (g_nds.swiHist[c][n])
                    q += snprintf(buf + q, sizeof(buf) - q, " %02X:%d", n, g_nds.swiHist[c][n]);
            LOGI("SWI 直方图 cpu%d:%s", c, buf);
        }
        DumpRing("ring.txt");
        if (g_histOn) {
            for (int k = 0; k < 2; k++) {
                HistEntry* tb = g_hist[k];
                if (!tb) continue;
                LOGI("=== cpu%d PC 直方图（采样 1/16）Top 40 ===", k);
                for (int n = 0; n < 40; n++) {
                    int best = -1; u32 bestc = 0;
                    for (int i = 0; i < 0x10000; i++)
                        if (tb[i].cnt > bestc) { bestc = tb[i].cnt; best = i; }
                    if (best < 0 || bestc == 0) break;
                    LOGI("  PC=0x%08X 采样=%u", tb[best].pc, bestc);
                    tb[best].cnt = 0;
                }
            }
        }
        // 第 25 轮：I/O 访问直方图（看清游戏实际用到哪些硬件寄存器）
        for (int c = 0; c < 2; c++) {
            char buf[4096]; int q = 0;
            LOGI("=== cpu%d I/O 写直方图（按次数倒序，reg 为 a&0xFFF）===", c);
            for (int n = 0; n < 30; n++) {
                int best = -1; u32 bc = 0;
                for (int r = 0; r < 0x1000; r++) if (g_nds.ioWriteHist[c][r] > bc) { bc = g_nds.ioWriteHist[c][r]; best = r; }
                if (best < 0 || bc == 0) break;
                LOGI("  写 0x0400%03X 次数=%u", best, bc);
                g_nds.ioWriteHist[c][best] = 0;
            }
            q = 0;
            LOGI("=== cpu%d I/O 读直方图（按次数倒序）===", c);
            for (int n = 0; n < 30; n++) {
                int best = -1; u32 bc = 0;
                for (int r = 0; r < 0x1000; r++) if (g_nds.ioReadHist[c][r] > bc) { bc = g_nds.ioReadHist[c][r]; best = r; }
                if (best < 0 || bc == 0) break;
                LOGI("  读 0x0400%03X 次数=%u", best, bc);
                g_nds.ioReadHist[c][best] = 0;
            }
        }
        if (!cheatDat.empty()) {
            // ★ 第 64 轮：此处**不再重新载入**（重复 LoadUsrCheat 会清空 games ⇒ 丢掉"已启用"状态）；
            //   只用前置块已解析好的状态做"清单 / 干跑 / 导出 / 保存配置"。
            if (g_nds.cheat.curGame < 0) {
                LOGW("金手指: 未就绪（前置载入失败）");
            } else {
                const CheatGame* g = g_nds.cheat.Cur();
                LOGI("金手指: 目标 %s「%s」条目=%d master码行=%d crc32=%08X",
                     g->code, g->name.c_str(), (int)g->items.size(), (int)g->master.size(), g->crc32);
                if (!cheatExport.empty()) {
                    if (CheatExportText(*g, cheatExport.c_str()))
                        LOGI("金手指: 已导出对拍文本 %s（条目=%d）", cheatExport.c_str(), (int)g->items.size());
                }
                if (!cheatCfg.empty()) {
                    int on = 0; for (auto& it : g->items) if (it.enabled) on++;
                    if (CheatConfigSave(*g, cheatCfg.c_str()))
                        LOGI("金手指: 已保存配置 %s（启用 %d 条）", cheatCfg.c_str(), on);
                }
                if (cheatList) LOGI("金手指清单:\n%s", CheatGameToText(*g).c_str());
                if (!cheatFind.empty()) {          // ★ 第 63 轮：按目标地址反查条目
                    uint32_t fa = (uint32_t)strtoul(cheatFind.c_str(), nullptr, 16);
                    for (size_t k = 0; k < g->items.size(); k++)
                        for (auto& cd : g->items[k].lines)
                            if ((cd.addr & 0x0FFFFFFFu) == fa) {
                                LOGI("金手指查找: 0x%08X 命中条目 [%d] %s (%d 码行)", fa, (int)k, g->items[k].name.c_str(), (int)g->items[k].lines.size());
                                break;
                            }
                }
                if (cheatDry) {
                    int itemsWithWrites = 0, totalW = 0, unknown = 0;
                    uint32_t minA = 0xFFFFFFFFu, maxA = 0;
                    for (size_t k = 0; k < g->items.size(); k++) {
                        CheatEngine::State st2;
                        g_nds.cheat.dryRun = true; g_nds.cheat.trace.clear();
                        g_nds.cheat.RunCodes(g->items[k].lines, st2, g_nds.cheatMem);
                        g_nds.cheat.dryRun = false;
                        if (st2.skipped) unknown += st2.skipped;
                        if (!g_nds.cheat.trace.empty()) {
                            itemsWithWrites++;
                            totalW += (int)g_nds.cheat.trace.size();
                            for (auto& w : g_nds.cheat.trace) {
                                if (w.addr < minA) minA = w.addr;
                                if (w.addr > maxA) maxA = w.addr;
                            }
                        }
                        if (k < 6 || (k < 40 && !g_nds.cheat.trace.empty())) {
                            LOGI("  干跑[%d] %-28s 码行=%-3d 会写=%d 处 状态(写=%d 跳过=%d)",
                                 (int)k, g->items[k].name.c_str(), (int)g->items[k].lines.size(),
                                 (int)g_nds.cheat.trace.size(), st2.writes, st2.skipped);
                            if (!g_nds.cheat.trace.empty())
                                LOGI("       目标示例: 0x%08X (size%d) = 0x%X", g_nds.cheat.trace[0].addr,
                                     g_nds.cheat.trace[0].size, g_nds.cheat.trace[0].val);
                        }
                    }
                    LOGI("金手指干跑汇总: 条目=%d 会产生写入的条目=%d 总写入点=%d 未知码型跳过=%d 目标地址范围=[0x%08X..0x%08X]",
                         (int)g->items.size(), itemsWithWrites, totalW, unknown, minA, maxA);
                }
            }
        }
        // ★ 第 60 轮：--wav 导出 SPU 混音结果（16 位立体声 / 32768 Hz，导出环形缓冲内的有效样本）
        if (!wavPath.empty()) {
            const int cap = NDS::kSpuOutCap;
            int n = g_nds.spuOutWr - g_nds.spuOutRd;
            if (n < 0) n += cap;
            long nonzero = 0; int peak = 0; long long sumAbs = 0;
            for (int k = 0; k < n; k++) {
                int idx = (g_nds.spuOutRd + k) % cap;
                int l = g_nds.spuOut[idx * 2], r = g_nds.spuOut[idx * 2 + 1];
                if (l || r) nonzero++;
                int a = l < 0 ? -l : l; if (r > 0 && r > a) a = r; if (r < 0 && -r > a) a = -r;
                if (a > peak) peak = a;
                sumAbs += (l < 0 ? -l : l);
            }
            const u32 dataSz = (u32)n * 4, riffSz = 36 + dataSz;
            std::vector<u8> w(riffSz + 8, 0);
            u8* h = w.data();
            memcpy(h, "RIFF", 4); memcpy(h + 4, &riffSz, 4); memcpy(h + 8, "WAVE", 4);
            memcpy(h + 12, "fmt ", 4);
            u32 fmtsz = 16; memcpy(h + 16, &fmtsz, 4);
            u16 pcm = 1, nch = 2, bits = 16; u32 rate = (u32)NDS::kSpuOutRate;
            u32 byterate = rate * 4; u16 align = 4;
            memcpy(h + 20, &pcm, 2); memcpy(h + 22, &nch, 2); memcpy(h + 24, &rate, 4);
            memcpy(h + 28, &byterate, 4); memcpy(h + 32, &align, 2); memcpy(h + 34, &bits, 2);
            memcpy(h + 36, "data", 4); memcpy(h + 40, &dataSz, 4);
            for (int k = 0; k < n; k++) {
                int idx = (g_nds.spuOutRd + k) % cap;
                memcpy(h + 44 + k * 4, &g_nds.spuOut[idx * 2], 2);
                memcpy(h + 46 + k * 4, &g_nds.spuOut[idx * 2 + 1], 2);
            }
            FILE* wf = fopen(wavPath.c_str(), "wb");
            if (wf) { fwrite(w.data(), 1, w.size(), wf); fclose(wf); }
            LOGI("WAV 导出: %s 有效样本=%d 非零样本=%ld 峰值=%d 平均|x|=%lld 同时活跃通道峰值=%d 总产出样本=%u",
                 wavPath.c_str(), n, nonzero, peak, n ? sumAbs / n : 0, g_nds.spuChanActiveMax, g_nds.spuSamples);
        }
        // ★ 第 66 轮：存档落盘（有写入或显式要求时）+ 统计
        if (!savNone) {
            if (g_nds.saveDirty || savSave) g_nds.SaveWriteFile(g_nds.savePath);
            LOGI("存档统计: 容量=%zuB 读=%d 写=%d 擦除=%d WEL=%d 未使能丢弃=%d 脏=%d 路径=%s",
                 g_nds.save.size(), g_nds.saveReadBytes, g_nds.saveWrBytes, g_nds.saveEraseOps,
                 g_nds.saveWriteEnable ? 1 : 0, g_nds.saveXferDisabled, g_nds.saveDirty ? 1 : 0,
                 g_nds.savePath.c_str());
        }
        // 第 25 轮：--shot 导出 RenderScreens 结果（上屏在上、下屏在下，256x384 24 位 BMP）
        if (!shotPath.empty()) {
            static u16 fb[256 * 192 * 2];
            g_nds.RenderScreens(fb, fb + 256 * 192);
            const int W = 256, H = 384, rowPad = (4 - (W * 3) % 4) % 4, rowSz = W * 3 + rowPad;
            u32 dataSz = (u32)rowSz * H;
            std::vector<u8> bmp(54 + dataSz, 0);
            u8* h = bmp.data();
            h[0] = 'B'; h[1] = 'M';
            u32 fsz = 54 + dataSz; memcpy(h + 2, &fsz, 4);
            u32 off = 54;          memcpy(h + 10, &off, 4);
            u32 dib = 40;          memcpy(h + 14, &dib, 4);
            int ww = W, hh = H;    memcpy(h + 18, &ww, 4); memcpy(h + 22, &hh, 4);
            u16 planes = 1, bpp = 24;
            memcpy(h + 26, &planes, 2); memcpy(h + 28, &bpp, 2);
            memcpy(h + 34, &dataSz, 4);
            for (int y = 0; y < H; y++) {
                int srcY = H - 1 - y;                       // BMP 行序自下而上
                u8* row = h + 54 + (u32)y * rowSz;
                for (int x = 0; x < W; x++) {
                    u16 px = fb[srcY * 256 + x];
                    row[x*3+0] = (u8)((px & 31) * 255 / 31);
                    row[x*3+1] = (u8)(((px >> 5) & 63) * 255 / 63);
                    row[x*3+2] = (u8)(((px >> 11) & 31) * 255 / 31);
                }
            }
            FILE* f = fopen(shotPath.c_str(), "wb");
            if (f) { fwrite(bmp.data(), 1, bmp.size(), f); fclose(f); LOGI("已导出渲染图 → %s", shotPath.c_str()); }
        }
        // --shot-png 导出当前画布，NDS 高清时保留每屏的实际分辨率。
        if (!shotPngPath.empty()) {
            UiInit();
            const CanvasFrame frame = RenderCanvasFrame();
            const bool okPng = frame.SavePng(shotPngPath.c_str());
            LOGI("已导出 PNG（画布）→ %s（%s）核=%s 屏数=%d 布局=%d 尺寸=%dx%d", shotPngPath.c_str(), okPng ? "OK" : "失败",
                 g_core ? g_core->CoreName() : "-", g_core ? g_core->ScreenCount() : 0,
                 g_disp.screenLayout, frame.width, frame.height);
        }
        // ★ 第 67 轮：--ui-sim —— 走**窗口路径**（UiUpdate + ShellDraw + 后缓冲），按键用 keybd_event 真注入
        if (!uiSim.empty()) {
            struct SimKey { int down, up, vk; const char* what; };
            SimKey sk[] = {
                {  10,  22, VK_F1,      "F1 打开设置" },
                {  50,  62, VK_DOWN,    "↓ 选中下一行" },
                {  90, 102, VK_F2,      "F2 切到金手指（默认常用视图）" },
                { 140, 152, VK_SPACE,   "空格开关当前条目" },
                { 180, 192, 'V',        "V 切到「全部」视图" },
                { 220, 232, 'F',        "F 收藏/取消收藏当前条目" },
                { 260, 272, VK_ESCAPE,  "Esc 关面板" },
                { 300, 310, VK_OEM_PLUS, "= 加速到 2x" },
                { 320, 330, VK_OEM_MINUS, "- 减速回 1x" },
                { 340, 350, VK_F8,       "F8 截图" },
            };
            const int nSK = (int)(sizeof(sk) / sizeof(sk[0]));
            int shotAt[] = { 5, 40, 80, 130, 210, 250, 300, 380 };
            const int nShot = (int)(sizeof(shotAt) / sizeof(shotAt[0]));
            int shotIdx = 0;
            if (g_nds.savePath.empty()) {}
            LOGI("UI 仿真: 走窗口路径 %d 帧（按键注入 %d 条，截图 %d 张）", uiSimFrames, nSK, nShot);
            for (int i = 0; i < uiSimFrames; i++) {
                {   // 与真实窗口循环一致：抽空消息队列（否则注入按键的异步键态更新不及时 ⇒ 边沿检测会重复触发）
                    MSG m;
                    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
                }
                for (int k = 0; k < nSK; k++) {
                    if (i == sk[k].down) { g_simKey = sk[k].vk;  LOGI("UI 仿真: 帧%d 按下 %s", i, sk[k].what); }
                    if (i == sk[k].up)   { g_simKey = 0; }
                }
                if (!getenv("HMDS_UISIM_NOEMU")) g_core->RunFrame();   // 诊断：跳过模拟以定位"prev 被清零"
                UiUpdate(16.0f);
                RenderBackBuffer();
                if (shotIdx < nShot && i + 1 == shotAt[shotIdx]) {
                    char p[600];
                    snprintf(p, sizeof(p), "%s_f%03d.bmp", uiSim.c_str(), i + 1);
                    bool ok = SaveBmp32(p, (const u8*)g_backBits, 512, 768, true);
                    LOGI("UI 仿真: 帧%d 导出 %s（页面=%d panelT=%.2f sel=%d）⇒ %s", i + 1, p,
                         (int)g_page, g_panelT, g_sel, ok ? "OK" : "失败");
                    shotIdx++;
                }
            }
            g_simKey = 0;
            LOGI("UI 仿真: 结束（页面=%d panelT=%.2f sel=%d）", (int)g_page, g_panelT, g_sel);
            // ★ 第 68 轮：仿真结束后**按最新状态**重存配置（收藏/启用是在仿真中改的；否则只会留在内存）
            if (!cheatCfg.empty()) {
                CheatGame* cg2 = CurCheatGame();
                if (cg2) {
                    int on = 0; for (auto& it : cg2->items) if (it.enabled) on++;
                    if (CheatConfigSave(*cg2, cheatCfg.c_str()))
                        LOGI("金手指: 配置已按仿真后状态重存（启用 %d 条，常用 %d 条）", on, CheatFavorites(*cg2));
                }
            }
        }
        // ★ 第 73 轮：扫描验证报告（循环后）+ AR 码生成
        if (!scanVerifyPath.empty()) {
            g_scanHits = g_nds.scanHits;                  // 钩子直接写 NDS::scanHits（见 nds.cpp）
            ScanVerifyReport();
        }
        if (!scanArPath.empty()) {
            ScanState ast; std::string aerr;
            if (ScanLoad(ast, scanArPath, aerr)) {
                if (scanArName.empty()) scanArName = "扫描结果";
                ScanToAr(ast, g_nds.mainRAM, scanArPath + ".ar.txt", scanArName);
            } else LOGW("扫描→AR: %s", aerr.c_str());
        }
        // ★ 第 72 轮：内存扫描（在测试循环结束后、对物理主存操作）
        if (scanMode >= 0) {
            ScanState st;
            const uint8_t* ram = g_nds.mainRAM;
            const uint32_t ramSize = 0x400000;
            std::string serr;
            bool haveBase = ScanLoad(st, scanPath, serr);
            if (scanMode == 4) {           // init：全量基线
                ScanInit(st, ram, ramSize, scanSize);
                LOGI("扫描: 已建全量基线（size=%d，%zu 条）", scanSize, st.addrs.size());
                ScanSave(st, scanPath);
                ScanDump(st, 0);
            } else {
                if (!haveBase) {           // eq 无基线 ⇒ 先全量 init 再过滤（一次性）
                    if (scanMode == 0) { ScanInit(st, ram, ramSize, scanSize); haveBase = true; }
                    else { LOGW("扫描: %s", serr.c_str()); }
                }
                if (haveBase) {
                    st.size = scanSize;
                    int kept = ScanFilter(st, scanMode, scanVal, ram, ramSize);
                    LOGI("扫描: 模式=%d 条件值=0x%X ⇒ 保留 %d 条", scanMode, scanVal, kept);
                    ScanSave(st, scanPath);
                    ScanDump(st, 64);
                }
            }
        }
        // ★ 第 74 轮：记忆库在线操作 —— 入库（--mem-add）/ 读回定级（--mem-check）/ 导出 / 打印
        //   ★ 铁律：**只有读回相等才升 VERIFIED**；载入失败且文件存在 ⇒ 绝不落盘（不把用户的库覆盖成空库）
        if (!memAddPath.empty() || memCheck || !memExportPath.empty() || memList ||
            !memFind.empty() || !memDumpPath.empty() || !memControlPath.empty()) {
            std::string merr;
            bool usable = g_mem.Load(memLibPath, merr);
            if (!usable && !FileExistsUTF8(memLibPath)) { usable = true; LOGI("记忆库: 库文件尚不存在 ⇒ 本轮新建 %s", memLibPath.c_str()); }
            else if (!usable) LOGW("记忆库: %s ⇒ 本轮**不写库**（避免把已有库覆盖成空）", merr.c_str());
            if (usable) {
                g_mem.path = memLibPath;
                const CheatGame* cg = g_nds.cheat.Cur();
                std::string gc = cg ? std::string(cg->code) : std::string("????");
                bool touched = false;
                if (!memAddPath.empty()) {
                    ScanState mst; std::string serr2;
                    if (ScanLoad(mst, memAddPath, serr2)) {
                        int n = MemAddFromScan(g_mem, mst, g_nds.scanHits, g_nds.mainRAM, 0x400000,
                                               gc, memFeature, cg, memAddMax);
                        if (n) { touched = true; LOGI("记忆库: 已入库 %d 条（游戏 %s，库现共 %zu 条）", n, gc.c_str(), g_mem.entries.size()); }
                    } else LOGW("记忆库: --mem-add 读候选失败：%s", serr2.c_str());
                }
                MemControl ctl; bool hasCtl = false;
                if (!memControlPath.empty()) {
                    std::string cerr;
                    if (MemControlLoad(ctl, memControlPath, cerr)) hasCtl = true;
                    else LOGW("记忆库: %s ⇒ 本轮按**无对照**判定（结论强度自动降级，不当作功能确认）", cerr.c_str());
                }
                if (memCheck) {
                    std::vector<int> idx = memSel;                       // 本轮导入的那几条优先
                    if (idx.empty()) idx = (gc == "????") ? g_mem.All() : g_mem.ForGame(gc);
                    int fl = 0;
                    int ps = MemCheckApplied(g_mem, idx, g_nds.mainRAM, 0x400000, fl, hasCtl ? &ctl : nullptr);
                    if (ps || fl) touched = true;
                }
                if (!memDumpPath.empty()) {
                    std::vector<int> idx = (gc == "????") ? g_mem.All() : g_mem.ForGame(gc);
                    size_t on = 0;
                    if (cg) for (const CheatItem& it : cg->items) if (it.enabled) on++;
                    if (on) LOGW("记忆库: 这次运行有 %zu 条金手指启用 ⇒ 导出的**不是真对照**（请去掉 --cheat-on / --mem-import 重跑）", on);
                    std::string derr;
                    if (!MemControlDump(g_mem, idx, g_nds.mainRAM, 0x400000, memDumpPath, derr))
                        LOGW("记忆库: 对照导出失败（%s）", derr.c_str());
                }
                if (!memExportPath.empty()) {
                    std::vector<int> idx = memFind.empty() ? g_mem.All() : g_mem.Find(memFind);
                    if (MemExportAr(g_mem, idx, memExportPath)) LOGI("记忆库: 在线导出 %s（%zu 条）", memExportPath.c_str(), idx.size());
                    else LOGW("记忆库: 导出失败 %s", memExportPath.c_str());
                }
                if (touched) {
                    if (g_mem.Save(merr)) LOGI("记忆库: 已落盘 %s（%zu 条）", memLibPath.c_str(), g_mem.entries.size());
                    else LOGW("记忆库: 落盘失败 %s", merr.c_str());
                }
                g_mem.Print(memFind.empty() ? g_mem.All() : g_mem.Find(memFind));
            }
        }
        // ★ 第 65 轮：--ui-shot 离屏渲染外壳（4 页：主界面 / 设置 / 设置-动画中 / 金手指）
        if (!uiShot.empty()) {
            static Theme th;
            const char* tp = !uiTheme.empty() ? uiTheme.c_str() : "theme.json";
            if (th.LoadFromFile(tp)) LOGI("主题: 已载入 %s（标题「%s」圆角%d 留白%d 动画%dms 缓动%d）",
                                          tp, th.title.c_str(), th.radius, th.pad, th.animMs, th.easing);
            else                     LOGI("主题: 未找到 %s ⇒ 使用内置默认主题", tp);
            static u16 fb[256 * 192 * 2];
            g_nds.RenderScreens(fb, fb + 256 * 192);
            // 金手指面板数据：优先用已载入游戏的条目名（缺失则用占位名，形状一致）
            std::vector<const char*> names; std::vector<u8> ons;   // ★ 注意：vector<bool> 是位集特化、无 data()
            const CheatGame* cg = g_nds.cheat.Cur();
            if (cg) {
                for (size_t k = 0; k < cg->items.size(); k++) { names.push_back(cg->items[k].name.c_str()); ons.push_back(cg->items[k].enabled ? 1 : 0); }
            } else {
                for (int k = 0; k < 16; k++) { names.push_back(k == 0 ? "金钱 MAX（未载入 dat）" : "（示例条目）"); ons.push_back(k % 3 == 0 ? 1 : 0); }
            }
            int shown = uiCheatShow;
            if (shown > (int)names.size()) shown = (int)names.size();
            if (!cg && shown > 12) shown = 12;
            char p[600];
            auto shot1 = [&](const char* suffix, ShellPage pg, float t, int sel) {
                snprintf(p, sizeof(p), "%s%s.bmp", uiShot.c_str(), suffix);
                bool ok = UiShotPage(p, th, fb, pg, t, sel, shown, names.data(), ons.data(), 59.7f);
                LOGI("UI 截图: %-28s page=%d panelT=%.2f ⇒ %s", suffix, (int)pg, t, ok ? "OK" : "失败");
                return ok;
            };
            int okN = 0;
            okN += shot1("",           PAGE_NONE,     0.00f, 0);
            okN += shot1("_settings",  PAGE_SETTINGS, 1.00f, 2);
            okN += shot1("_slide",     PAGE_SETTINGS, 0.45f, 2);   // 半途 ⇒ 可见缓动位移
            okN += shot1("_cheats",    PAGE_CHEATS,   1.00f, 1);
            // ★ 第 142 轮：主题编辑器截图
            {
                const int W = 512, H = 768;
                HDC sdc4 = GetDC(nullptr);
                BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
                bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
                bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
                void* bits4 = nullptr;
                HBITMAP hbm4 = CreateDIBSection(sdc4, &bi, DIB_RGB_COLORS, &bits4, nullptr, 0);
                if (hbm4) {
                    HDC mdc4 = CreateCompatibleDC(sdc4);
                    HGDIOBJ ob = SelectObject(mdc4, hbm4);
                    ThemeEditState ts;
                    ts.th = &th; ts.sel = 3;
                    ts.rowCount = BuildThemeRows(); ts.rows = g_themeRows;
                    g_themeHint = "←→ 转色相，Enter 提亮，Backspace 还原这一项";
                    ts.hint = g_themeHint.c_str();
                    ThemeEditDraw(mdc4, W, H, ts);
                    GdiFlush();
                    snprintf(p, sizeof(p), "%s_theme.bmp", uiShot.c_str());
                    const bool ok4 = SaveBmp32(p, (const u8*)bits4, W, H, true);
                    LOGI("UI 截图: %-28s 主题编辑 ⇒ %s", "_theme", ok4 ? "OK" : "失败");
                    okN += ok4 ? 1 : 0;
                    SelectObject(mdc4, ob);
                    DeleteDC(mdc4);
                    DeleteObject(hbm4);
                }
                ReleaseDC(nullptr, sdc4);
            }            // ★ 第 135 轮：覆盖层截图（先画游戏+外壳，再把暂停菜单叠上去）
            {
                const int W = 512, H = 768;
                g_overlaySel = 1;
                g_stateSlot = 1;
                HDC sdc3 = GetDC(nullptr);
                BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
                bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
                bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
                void* bits3 = nullptr;
                HBITMAP hbm3 = CreateDIBSection(sdc3, &bi, DIB_RGB_COLORS, &bits3, nullptr, 0);
                if (hbm3) {
                    HDC mdc3 = CreateCompatibleDC(sdc3);
                    HGDIOBJ ob = SelectObject(mdc3, hbm3);
                    ShellState st0;
                    st0.th = &th; st0.page = PAGE_NONE; st0.panelT = 0.f; st0.sel = 0;
                    st0.fps = 59.7f; st0.status = "核 NDS"; st0.showHelp = true;
                    ShellDraw(mdc3, W, H, fb, st0);
                    for (int i2 = 0; i2 < W * H; i2++) ((u32*)bits3)[i2] = (((u32*)bits3)[i2] >> 1) & 0x7F7F7F;
                    OverlayState os;
                    os.th = &th; os.dim = false; os.sel = g_overlaySel;
                    os.rowCount = BuildOverlayRows(); os.rows = g_overlayRows;
                    static std::string shotThumb; shotThumb = StateThumbPath(g_stateSlot);
                    os.thumb = shotThumb.c_str();   // ★ 第 249 轮
                    os.title = T(S_PAUSED);
                    os.sub = "nds · 牧场物语精灵驿站 · 槽 1/5";
                    OverlayDraw(mdc3, W, H, os);
                    GdiFlush();
                    snprintf(p, sizeof(p), "%s_overlay.bmp", uiShot.c_str());
                    const bool ok3 = SaveBmp32(p, (const u8*)bits3, W, H, true);
                    LOGI("UI 截图: %-28s 覆盖层 ⇒ %s", "_overlay", ok3 ? "OK" : "失败");
                    okN += ok3 ? 1 : 0;
                    SelectObject(mdc3, ob);
                    DeleteDC(mdc3);
                    DeleteObject(hbm3);
                }
                ReleaseDC(nullptr, sdc3);
            }            // ★ 第 134 轮：主界面（先把库扫一遍 + 造两条"最近"，让截图里有内容可看）
            {
                g_lib.ScanDir("rom");
                g_lib.Touch("rom/牧场物语精灵驿站.nds");
                g_homeTab = 0; g_homeSel = 0;
                RebuildHomeView();
                g_homeStatus.clear();
                snprintf(p, sizeof(p), "%s_home.bmp", uiShot.c_str());
                const int W = 512, H = 768;
                HDC sdc2 = GetDC(nullptr);
                BITMAPINFO bi; memset(&bi, 0, sizeof(bi));
                bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
                bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
                void* bits2 = nullptr;
                HBITMAP hbm2 = CreateDIBSection(sdc2, &bi, DIB_RGB_COLORS, &bits2, nullptr, 0);
                if (hbm2) {
                    HDC mdc2 = CreateCompatibleDC(sdc2);
                    HGDIOBJ ob = SelectObject(mdc2, hbm2);
                    DrawLibrary(mdc2, W, H, th);
                    GdiFlush();
                    const bool ok2 = SaveBmp32(p, (const u8*)bits2, W, H, true);   // topDown：DIB 是自上而下，别写反
                    LOGI("UI 截图: %-28s 主界面 ⇒ %s", "_home", ok2 ? "OK" : "失败");
                    okN += ok2 ? 1 : 0;
                    SelectObject(mdc2, ob);
                    DeleteDC(mdc2);
                    DeleteObject(hbm2);
                }
                ReleaseDC(nullptr, sdc2);
            }
            LOGI("UI 截图汇总: %d/4 成功，前缀=%s（金手指条目=%d）", okN, uiShot.c_str(), shown);
        }
        for (u32 d = 0; d < dumpCount; d++) {
            if (dumpCpu[d] < 0 || !dumpLen[d]) continue;
            FILE* f = fopen(dumpFile[d].c_str(), "wb");
            if (f) {
                for (u32 a = 0; a < dumpLen[d]; a++)
                    fputc((int)g_nds.ReadMem(dumpCpu[d], dumpAddr[d] + a, 1), f);
                fclose(f);
                LOGI("已转储 cpu%d 0x%08X 长度 0x%X → %s", dumpCpu[d], dumpAddr[d], dumpLen[d], dumpFile[d].c_str());
            }
        }
        if (!vramAllDump.empty()) {             // ★ 第 94 轮：vram[] 原样导出（扩展调色板取证用）
            FILE* f = fopen(vramAllDump.c_str(), "wb");
            if (f) {
                fwrite(g_nds.vram, 1, sizeof(g_nds.vram), f);
                fclose(f);
                LOGI("已转储 vram[] 全量 0x%X 字节 → %s", (unsigned)sizeof(g_nds.vram), vramAllDump.c_str());
            }
        }
        if (g_log) fclose(g_log);
        if (!ndsHdScan.empty() && !ndshd::WriteScan(ndsHdScan)) {
            std::fprintf(stderr, "NDS HD scan failed. Check ROM and use a new output path.\n");
            return 2;
        }
        return 0;
    }
    RebuildCheatView();      // ★ 第 68 轮：窗口模式进入前建立"常用/全部"视图
    // ★ 第 253 轮：启动时载入库并扫描 rom/ —— 之前只有 --ui-shot 和按 R 才扫，
    //   正常运行进主界面是空的（"游戏库 0 个游戏"），这是真 bug。
    const bool hadLibrary = g_lib.Load(GameLibrary::DefaultPath());
    const int beforeScan = g_lib.Size();
    g_lib.ScanDir("rom");
    if (!hadLibrary || g_lib.Size() != beforeScan) g_lib.Save(GameLibrary::DefaultPath());
    LOGI("游戏库: 启动扫描完成（%d 条）", g_lib.Size());
    if (startInHome) {
        g_page = PAGE_HOME;
        g_homeTab = 2;
        g_keyNow[VK_RETURN] = 1;  // Enter that launched the shortcut is not a game selection.
        RebuildHomeView();
        g_homeStatus.clear();
    }
    // 窗口模式
    WNDCLASSEXW wc = { sizeof(wc) };
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    // R1318m: 应用图标（资源 ID 1，见 src/ui/app.rc）—— 标题栏/任务栏/Alt-Tab 三处一致
    {
        HINSTANCE hi = GetModuleHandleW(nullptr);
        wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
        wc.hIconSm = wc.hIcon;
    }
    wc.lpszClassName = L"HmdsEmuWnd";
    RegisterClassExW(&wc);
    // ★ 第 237 轮：DPI 感知（Per-Monitor V2 优先，失败退回系统 DPI 感知）——
    //   没有这一步，Windows 会把整个窗口位图拉伸到 125%/150%，像素必然糊。
    {
        typedef BOOL (WINAPI *PFN_SetCtx)(void*);
        static PFN_SetCtx setCtx = (PFN_SetCtx)GetProcAddress(GetModuleHandleA("user32.dll"), "SetProcessDpiAwarenessContext");
        bool okDpi = false;
        if (setCtx) okDpi = setCtx((void*)-4) != 0;      // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
        if (!okDpi) okDpi = SetProcessDPIAware() != 0;
        LOGI("DPI: 进程感知 ⇒ %s", okDpi ? "已开启" : "未开启（系统会拉伸位图）");
    }
    // ★ 第 230 轮：窗口几何记忆（window.json）。首次打开游戏库采用宽窗口。
    WindowConfig winCfg;
    if (!g_secondary && winCfg.Load(WindowConfig::DefaultPath()))   // ★ 第 257 轮：第二实例不还原几何
        LOGI("窗口: 还原几何 %dx%d @(%d,%d)%s", winCfg.w, winCfg.h, winCfg.x, winCfg.y,
             winCfg.maximized ? "（最大化）" : "");
    // 存的是**窗口外框**尺寸，所以还原时不能再过一次 AdjustWindowRect（否则每次启动都长一圈）。
    if (winCfg.valid) {
        g_homeSort = winCfg.librarySort;
        if (startInHome) {
            g_artEnabled = winCfg.libraryArt != 0;
            RebuildHomeView();
        }
    }
    // ★ 第 237 轮：首次启动的客户区按系统 DPI 放大（512×768 @96dpi ⇒ 150% 时 768×1152），
    //   这样不同缩放下的"物理大小"接近；已有 window.json 时以保存的外框为准。
    int dpi = 96;
    {
        typedef UINT (WINAPI *PFN_GetDpi)(void);
        static PFN_GetDpi getDpi = (PFN_GetDpi)GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForSystem");
        if (getDpi) dpi = (int)getDpi();
    }
    RECT rc = { 0, 0, 512 * dpi / 96, 768 * dpi / 96 };   // ★ 第 67 轮：默认画布比例 512×768
    LOGI("DPI: 系统 %d dpi（%d%%）", dpi, DisplayDpiPercent(dpi));
    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    // Library starts as a desktop window. Respect a user's saved size on later launches.
    RECT work = {};
    const bool wideHome = startInHome && !winCfg.valid &&
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int workW = work.right - work.left, workH = work.bottom - work.top;
    const int defW = wideHome ? (std::min)(MulDiv(1232, dpi, 96), workW * 94 / 100) : rc.right - rc.left;
    const int defH = wideHome ? (std::min)(MulDiv(896, dpi, 96), workH * 90 / 100) : rc.bottom - rc.top;
    const int winW = winCfg.valid ? winCfg.w : defW;
    const int winH = winCfg.valid ? winCfg.h : defH;
    // ★ 第 292 轮：--pos 指定的位置优先（第二实例靠它避免和主窗口完全重叠）
    const int winX = g_winPosForced ? g_winPosX : (winCfg.posUsable ? winCfg.x : wideHome ? work.left + (workW - winW) / 2 : CW_USEDEFAULT);
    const int winY = g_winPosForced ? g_winPosY : (winCfg.posUsable ? winCfg.y : wideHome ? work.top + (workH - winH) / 2 : CW_USEDEFAULT);
    if (g_winPosForced) LOGI("窗口: --pos 指定位置 (%d,%d)", winX, winY);
    g_hwnd = CreateWindowExW(0, L"HmdsEmuWnd", startInHome ? L"Y · 游戏库" : L"Y",
                             WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, winX, winY,
                             winW, winH, nullptr, nullptr,
                             wc.hInstance, nullptr);
    DragAcceptFiles(g_hwnd, TRUE);
    // ★ 第 231 轮：无边框状态随 window.json 还原（样式必须在第一次显示前设好，否则会闪一下边框）
    g_borderless = (!g_secondary && winCfg.valid && winCfg.borderless != 0);   // ★ 第 257 轮
    if (g_borderless) { ApplyWindowStyle(false, true); LOGI("窗口: 无边框模式（window.json）"); }
    ShowWindow(g_hwnd, (winCfg.valid && winCfg.maximized) ? SW_SHOWMAXIMIZED : SW_SHOW);
    if (startFullscreen) { ToggleFullscreen(); LOGI("窗口: --fullscreen 启动即全屏"); }
    // ★ 第 242 轮：--play 载入（路径暂存在 g_recordPath；读完即清空，避免误触发录制）
    if (g_playActive) {
        if (!g_play.Load(g_recordPath.c_str()) || !g_play.Valid()) {
            ReportError("回放文件载入失败", g_recordPath.c_str(),
                        "确认文件是 .hmrec 且没被截断；换过核/ROM 的录像不能跨核回放", false);
            g_playActive = false;
        } else if (!g_core) {
            LOGW("回放: 没有活动核（需要用 --play 同时给 ROM）");
            g_playActive = false;
        } else if (!g_core->LoadState(g_play.State())) {
            ReportError("回放起始状态读回失败", g_play.Header().core,
                        "录像与当前核/ROM 不匹配；用录制时同一个 ROM 再回放", false);
            g_playActive = false;
        } else {
            g_playPos = 0; g_playPaused = false; g_playSpeed = 1;
            LOGI("回放: 载入 %s（%u 帧，核 %s）", g_recordPath.c_str(), g_play.Header().frameCount, g_play.Header().core);
        }
        g_recordPath.clear();
    }
    if (!noAudio) { AudioInit(); if (g_hwo) waveOutSetVolume(g_hwo, ((DWORD)g_volume * 0xFFFF / 100) * 0x10001); }
    const bool hiResTimer = (timeBeginPeriod(1) == TIMERR_NOERROR);
    LARGE_INTEGER qpcFreqLI{};
    QueryPerformanceFrequency(&qpcFreqLI);
    const double qpcFreq = (qpcFreqLI.QuadPart > 0) ? (double)qpcFreqLI.QuadPart : 1000.0;
    LARGE_INTEGER qpcStartLI{};
    QueryPerformanceCounter(&qpcStartLI);
    int64_t qpcLastFrame = qpcStartLI.QuadPart;
    int64_t qpcNextDeadline = qpcStartLI.QuadPart;
    const ULONGLONG t0 = GetTickCount64();
    MSG msg;
    while (g_running) {
        if (exitAfterMs > 0 && GetTickCount64() - t0 >= (ULONGLONG)exitAfterMs) {
            LOGI("窗口: --exit-after %d ms 到点退出（帧数统计：外壳页=%d panelT=%.2f fps=%.1f）",
                 exitAfterMs, (int)g_page, g_panelT, g_fps);
            break;
        }
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (LibraryEditKey(msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        // ★ 第 71 轮：速度倍率 ⇒ 精准 QPC 60Hz 节拍（消除 15.6ms GetTickCount64 / Sleep(16) 漂移）
        int interval = FrameIntervalMs(g_turbo, g_speed);   // ★ 第 136 轮：快进 = 不限速
        // ★ 第 236 轮：帧率限制（快进时不受限）；0 = 保持精准 60Hz / speed 口径
        if (!g_turbo && g_disp.fpsLimit > 0) interval = DisplayFrameIntervalMs(g_disp.fpsLimit);
        if (g_playActive) interval = (g_playSpeed > 0) ? (16 / g_playSpeed) : 16;   // ★ 第 242 轮：回放倍速
        double targetMs = 0.0;
        if (!g_turbo) {
            if (g_playActive) {
                targetMs = (1000.0 / 60.0) / (double)(g_playSpeed > 0 ? g_playSpeed : 1);
            } else if (g_disp.fpsLimit > 0) {
                targetMs = 1000.0 / (double)g_disp.fpsLimit;
            } else {
                const double spd = (g_speed > 0.f) ? (double)g_speed : 1.0;
                targetMs = (1000.0 / 60.0) / spd;
            }
        }
        LARGE_INTEGER qpcNowLI{};
        QueryPerformanceCounter(&qpcNowLI);
        const int64_t qpcNow = qpcNowLI.QuadPart;
        const int64_t targetTicks = (targetMs > 0.0) ? (int64_t)(targetMs * qpcFreq / 1000.0) : 0;
        if (targetTicks == 0 || qpcNow >= qpcNextDeadline) {
            const float dtMs = (float)((double)(qpcNow - qpcLastFrame) * 1000.0 / qpcFreq);
            qpcLastFrame = qpcNow;
            if (targetTicks > 0) {
                qpcNextDeadline += targetTicks;
                if (qpcNow - qpcNextDeadline > targetTicks * 2) {
                    qpcNextDeadline = qpcNow + targetTicks;
                }
            } else {
                qpcNextDeadline = qpcNow;
            }
            const ULONGLONG now = GetTickCount64();
            // ★ 第 127 轮：掉帧统计。帧间隔是 interval，若这次等了 3 个间隔才跑到，
            //   说明有 2 帧根本没画出来（不是"慢一点"，是丢帧）。HUD 与退出日志都用这个数。
            {
                const int missed = FramesDropped((int)dtMs, interval);
                if (missed > 0) g_dropFrames += missed;
                g_framesDrawn++;
            }
            if (dtMs > 0.1f) g_fps = FpsFromMs((double)dtMs, g_speed);   // 折算成"游戏帧率"
            {   // 标题栏 fps（每秒刷新，或热键切换时立刻刷新）
                static ULONGLONG titleT = 0;
                if (g_titleForceRefresh || now - titleT >= 1000) {
                    titleT = now;
                    g_titleForceRefresh = false;
                    wchar_t t[384];
                    wchar_t ps[160]; ps[0] = 0;
                    if (g_playActive) {
                        // ★ 第 434 轮：进度后面带"这一帧按了什么"
                        std::string ins = "无输入";
                        if (g_playPos > 0 && g_playPos <= g_play.Inputs().size()) {
                            const ReplayInput& ri = g_play.Inputs()[g_playPos - 1];
                            ins = ReplayInputSummary(ri.keymask, ri.touching, ri.touchX, ri.touchY);
                        }
                        wchar_t insW[96] = L"";
                        MultiByteToWideChar(CP_UTF8, 0, ins.c_str(), -1, insW, 96);
                        swprintf(ps, 160, L"  回放 %zu/%zu%s [%s]", g_playPos, g_play.Inputs().size(),
                                 g_playPaused ? L" 暂停" : L"", insW);
                    }
                    if (g_disp.frameStats && g_backBits) {   // ★ 第 244 轮：非黑%/颜色数/哈希（1 秒更新一次）
                        FrameStatsInfo fsi;
                        DisplayFrameStats(g_backBits, 512, 768, &fsi);
                        const size_t pl = wcslen(ps);
                        if (pl + 1 < 160)
                            swprintf(ps + pl, 160 - pl, L"  非黑%d%% 色%d #%08X", fsi.nonBlackPct, fsi.colors, fsi.hash);
                    }
                    if (!g_osdMsg.empty() && now < g_osdUntilTick) {
                        wchar_t osdW[64] = L"";
                        MultiByteToWideChar(CP_UTF8, 0, g_osdMsg.c_str(), -1, osdW, 64);
                        const size_t pl = wcslen(ps);
                        if (pl + 1 < 160) swprintf(ps + pl, 160 - pl, L" · %ls", osdW);
                    } else if (g_core && g_core->ScreenCount() == 1 && g_retroHdScale > 1) {
                        const size_t pl = wcslen(ps);
                        if (pl + 1 < 160) swprintf(ps + pl, 160 - pl, L" · HD %dx", g_retroHdScale);
                    }
                    // ★ 第 247 轮：标题栏带 ROM 名与核名（一眼确认现在跑的是哪个）
                     wchar_t gameW[96] = L"(未载入)";
                     if (!g_curRomPath.empty()) {
                         std::string base = g_curRomPath;
                         const size_t sp2 = base.find_last_of("\\/");
                         if (sp2 != std::string::npos) base = base.substr(sp2 + 1);
                         const size_t dot2 = base.find_last_of('.');
                         if (dot2 != std::string::npos) base = base.substr(0, dot2);
                         MultiByteToWideChar(CP_UTF8, 0, base.c_str(), -1, gameW, 96);
                     }
                     wchar_t coreW[32] = L"-";
                     if (g_core) MultiByteToWideChar(CP_UTF8, 0, g_core->CoreName(), -1, coreW, 32);
                     swprintf(t, 384, L"%ls · %ls  [%.0f fps ×%.2g%ls%ls%ls]", gameW, coreW, (double)g_fps, g_speed,
                             g_fullscreen ? L"  全屏" : L"", g_replayRec.Recording() ? L"  ● REC" : L"", ps);
                    SetWindowTextW(g_hwnd, g_page == PAGE_HOME ? L"Y · 游戏库" : t);
                }
            }
            if (g_core) { InputState in; in.keymask = (u16)(~ReadKeyboard() & 0xFFF);   // ReadKeyboard 返回"松开位"⇒ 取反得按下位
              // ★ 第 140 轮：手柄与键盘**按位或**（同一套 KEY_* 位，所以核不用关心来源）
              g_pad.Poll();
              in.keymask = (u16)(in.keymask | PadToKeymask(g_pad.State(), g_padMap));
              // ★ 第 144 轮：手柄 2 → 玩家 2（键盘仍只给 P1，避免抢键）
              g_pad2.SetIndex(1);
              g_pad2.Poll();
              in.keymask2 = PadToKeymask(g_pad2.State(), g_padMap);
              // ★ 第 242 轮：回放时用录像里的输入覆盖键盘/手柄（确定性回放的前提）
              if (g_playActive && g_playPos < g_play.Inputs().size()) {
                  const ReplayInput& ri = g_play.Inputs()[g_playPos];
                  in.keymask = ri.keymask; in.keymask2 = ri.keymask2;
                  in.touching = (ri.touching != 0);
                  in.touchX = ri.touchX; in.touchY = ri.touchY;
              }
              g_core->SetInput(in);
              // ★ 第 139 轮：录像 —— 录的必须是**核真正拿到的输入**（所以紧贴 SetInput 之后）
              if (!g_recordPath.empty()) {
                  CreateDirectoryA("records", nullptr);
        if (!g_replayRec.Recording()) {
                      std::vector<u8> st;
                      if (g_core->SaveState(st) && !st.empty()) {
                          if (g_replayRec.Start(g_core->CoreName(), (uint32_t)g_core->SampleRate(),
                                                g_core->ScreenWidth(), g_core->ScreenHeight(),
                                                g_core->ScreenCount(), st))
                              LOGI("录像: 开始录制（核 %s，起始状态 %.1f KB）→ %s",
                                   g_core->CoreName(), st.size() / 1024.0, g_recordPath.c_str());
                          else LOGW("录像: 起始状态为空，无法录制");
                      }
                  }
                  if (g_replayRec.Recording()) {
                      ReplayInput ri;
                      ri.keymask = in.keymask;
                      ri.keymask2 = in.keymask2;
                      ri.touching = in.touching ? 1 : 0;
                      ri.touchX = in.touchX; ri.touchY = in.touchY;
                      g_replayRec.Push(ri);
                  }
              }
            }
            // ★ 第 242 轮：回放控制（Space 暂停 / ←→ 跳 ±60 帧 / ↑↓ 倍速）
            if (g_playActive && g_page == PAGE_NONE) {
                if (KeyEdge(VK_SPACE)) { g_playPaused = !g_playPaused; LOGI("回放: %s", g_playPaused ? "暂停" : "继续"); }
                if (KeyEdge(VK_LEFT))  ReplaySeek(-60);
                if (KeyEdge(VK_RIGHT)) ReplaySeek(+60);
                if (KeyEdge(VK_UP))    { g_playSpeed = (g_playSpeed >= 4) ? 4 : (g_playSpeed * 2); LOGI("回放: 倍速 %dx", g_playSpeed); }
                if (KeyEdge(VK_DOWN))  { g_playSpeed = (g_playSpeed <= 1) ? 1 : (g_playSpeed / 2); LOGI("回放: 倍速 %dx", g_playSpeed); }
                // ★ 第 424 轮：按帧步进（只在暂停时；避免播放中手一抖跳帧）
                if (g_playPaused && KeyEdge(VK_OEM_PERIOD)) { ReplaySeek(+1); LOGI("回放: 步进 +1 → 第 %zu/%zu 帧", g_playPos, g_play.Inputs().size()); }
                if (g_playPaused && KeyEdge(VK_OEM_COMMA))  { ReplaySeek(-1); LOGI("回放: 步退 -1 → 第 %zu/%zu 帧", g_playPos, g_play.Inputs().size()); }
                // ★ 第 441 轮：F10 导出「前后各 5 帧」——一帧看不出来时用这个
                if (KeyEdge(VK_F10)) {
                    const int kN = 5;
                    long long fr[32];
                    const int nf = ReplayShotFrames((long long)g_playPos, (long long)g_play.Inputs().size(),
                                                    kN, fr, 32);
                    CreateDirectoryA("screenshots", nullptr);
                    int saved = 0;
                    for (int i = 0; i < nf; i++) {
                        ReplaySeek(fr[i] - (long long)g_playPos);      // 每次定位（n≤11，代价可接受）
                        SYSTEMTIME stw; GetLocalTime(&stw);
                        std::string romBase = g_curRomPath;
                        { const size_t sl = romBase.find_last_of("\\/");
                          if (sl != std::string::npos) romBase = romBase.substr(sl + 1);
                          const size_t dt = romBase.find_last_of('.');
                          if (dt != std::string::npos) romBase = romBase.substr(0, dt); }
                        const std::string out = MakeShotFileName(g_core ? g_core->CoreName() : "", romBase.c_str(),
                                                                 fr[i], (int)fr[i], stw.wYear, stw.wMonth, stw.wDay,
                                                                 stw.wHour, stw.wMinute, stw.wSecond, "_rp");
                        if (RenderCanvasFrame().SavePng(out.c_str())) saved++;
                    }
                    LOGI("回放: 导出前后各 %d 帧 ⇒ 成功 %d/%d", kN, saved, nf);
                }
                // ★ 第 438 轮：F9 导出「当前回放帧」——排查时一键留证（文件名带 _rp 标记）
                if (KeyEdge(VK_F9)) {
                    CreateDirectoryA("screenshots", nullptr);
                    SYSTEMTIME stq; GetLocalTime(&stq);
                    std::string romBase = g_curRomPath;
                    { const size_t sl = romBase.find_last_of("\\/");
                      if (sl != std::string::npos) romBase = romBase.substr(sl + 1);
                      const size_t dt = romBase.find_last_of('.');
                      if (dt != std::string::npos) romBase = romBase.substr(0, dt); }
                    const std::string out = MakeShotFileName(g_core ? g_core->CoreName() : "", romBase.c_str(),
                                                             (long long)g_playPos, (int)g_playPos,
                                                             stq.wYear, stq.wMonth, stq.wDay,
                                                             stq.wHour, stq.wMinute, stq.wSecond, "_rp");
                    const bool okq = RenderCanvasFrame().SavePng(out.c_str());
                    if (okq) LOGI("回放: 导出第 %zu 帧 ⇒ %s", g_playPos, out.c_str());
                    else ReportError("回放帧导出失败", out.c_str(), "确认 screenshots/ 可写", false);
                }
            }
            UiUpdate(dtMs);                                   // ★ 第 67 轮：外壳交互 + 动画
            if (!g_core && g_page == PAGE_NONE) g_page = PAGE_HOME;
            // ★ 第 127 轮：把仿真耗时单独量出来 —— 卡顿时要能分清是"模拟慢"还是"渲染/上屏慢"
            {
                LARGE_INTEGER f0, f1, fq;
                QueryPerformanceFrequency(&fq);
                QueryPerformanceCounter(&f0);
                // ★ 第 136 轮：暂停时不推进，但"单帧步进"欠的帧要补上（这就是逐帧调试的基础）
                if (g_core && ShouldRunFrame(ShouldPauseGame(g_page), g_stepReq)) {
                    g_core->RunFrame();
                    // ★ 第 242 轮：回放推进（暂停时不推进）
                    if (g_playActive && !g_playPaused) {
                        g_playPos++;
                        if (g_playPos >= g_play.Inputs().size()) {
                            g_playActive = false;
                            LOGI("回放: 结束（%zu 帧）", g_play.Inputs().size());
                        }
                    }
                    // ★ 第 137 轮：倒带采样（每 Stride 帧一份；默认关闭，开启时才付内存代价）
                    if (g_rewind.AdvanceFrame()) {
                        std::vector<u8> snap;
                        if (g_core->SaveState(snap)) g_rewind.Push(std::move(snap));
                    }
                }
                QueryPerformanceCounter(&f1);
                const double us = (double)(f1.QuadPart - f0.QuadPart) * 1e6 / (double)fq.QuadPart;
                g_emuMs = (float)(us / 1000.0);
                if (g_emuMsMax < g_emuMs) g_emuMsMax = g_emuMs;
                g_emuUsSum += us;
            }
            const CanvasFrame frame = ((g_page == PAGE_HOME || HdRetroView()) && !g_disp.burstEvery)
                ? CanvasFrame{nullptr, 0, 0, false} : RenderCanvasFrame();
            PresentScreens(g_hwnd, dtMs, frame);
            if (g_disp.vsync) VsyncWait();      // ★ 第 236 轮：与桌面合成器同步
            // ★ 第 248 轮：首帧封面（每局只试一次；covers/<名>.bmp 已存在则跳过）
            if (g_core && !g_coverTried && g_framesDrawn >= 120 && !g_curRomPath.empty()) {
                g_coverTried = true;
                const std::string cp = CoverPathFor(g_curRomPath);
                if (!FileExistsUTF8(cp.c_str())) {
                    CreateDirectoryA("covers", nullptr);
                    const int W = g_core->ScreenWidth(), H = g_core->ScreenHeight();
                    const u16* src = g_core->GetScreen(0);
                    if (src && W > 0 && H > 0) {
                        const int TW = 128, TH = 96;
                        static std::vector<uint8_t> buf;
                        buf.assign((size_t)TW * TH * 4, 0);
                        for (int y = 0; y < TH; y++) {
                            for (int x = 0; x < TW; x++) {
                                const u16 c = src[(size_t)(y * H / TH) * W + (x * W / TW)];
                                const uint32_t r5 = (c >> 11) & 31, g6 = (c >> 5) & 63, b5 = c & 31;
                                uint8_t* px = &buf[((size_t)y * TW + x) * 4];
                                px[0] = (uint8_t)(b5 * 255 / 31);
                                px[1] = (uint8_t)(g6 * 255 / 63);
                                px[2] = (uint8_t)(r5 * 255 / 31);
                                px[3] = 255;
                            }
                        }
                        const bool okc = SaveBmp32(cp.c_str(), buf.data(), TW, TH, true);
                        LOGI("封面: %s（%s）", cp.c_str(), okc ? "OK" : "失败");
                    }
                }
            }
            // ★ 第 239 轮：连拍（每 N 帧一张 PNG，直接写盘，不占用截图序号）
            if (g_disp.burstEvery > 0 && g_core && g_framesDrawn > 0 &&
                (g_framesDrawn % (long long)g_disp.burstEvery) == 0) {
                CreateDirectoryA("screenshots", nullptr);
                char bp[700];
                SYSTEMTIME stb; GetLocalTime(&stb);
                std::string romBase = g_curRomPath;
                { const size_t sl = romBase.find_last_of("\\/");
                  if (sl != std::string::npos) romBase = romBase.substr(sl + 1);
                  const size_t dt = romBase.find_last_of('.');
                  if (dt != std::string::npos) romBase = romBase.substr(0, dt); }
                snprintf(bp, sizeof(bp), "%s",
                         MakeShotFileName(g_core ? g_core->CoreName() : "", romBase.c_str(),
                                          (long long)g_framesDrawn, -1,
                                          stb.wYear, stb.wMonth, stb.wDay,
                                          stb.wHour, stb.wMinute, stb.wSecond).c_str());
                const bool okb = frame.SavePng(bp);
                LOGI("连拍: 帧 %lld → %s（%s）", (long long)g_framesDrawn, bp, okb ? "OK" : "失败");
            }
            AudioFeed();                       // ★ 第 61 轮：把本帧产生的音频喂给 waveOut
            // 全核电池/记忆卡周期性落盘（窗口模式每 ~10 秒检查一次脏状态）
            { static int savTick = 0;
              if (g_core && !savNone && (++savTick % 600) == 0) {
                  FlushDesktopBattery(g_core, g_curRomPath, false);
              } }
        } else {
            const double remMs = (double)(qpcNextDeadline - qpcNow) * 1000.0 / qpcFreq;
            if (remMs > 2.0) {
                Sleep((DWORD)(remMs - 1.5));
            } else if (remMs > 0.5) {
                Sleep(1);
            } else {
                YieldProcessor();
            }
        }
    }
    if (hiResTimer) timeEndPeriod(1);
    // ★ 第 139 轮：退出时把录像落盘（录的是输入，文件很小）
    if (g_replayRec.Recording()) {
        g_replayRec.Stop();
        if (g_replayRec.Save(g_recordPath.c_str()))
            LOGI("录像: 已保存 %u 帧 → %s", g_replayRec.Frames(), g_recordPath.c_str());
        else LOGW("录像: 保存失败 %s", g_recordPath.c_str());
    }
    // ★ 第 230 轮：退出时记住窗口几何（最大化 → 存"还原后的矩形"+ 标志，下次原样还原）
    {
        WINDOWPLACEMENT wp2 = {};
        wp2.length = sizeof(wp2);
        if (!g_secondary && GetWindowPlacement(g_hwnd, &wp2)) {   // ★ 第 257 轮：第二实例不写几何
            WindowConfig ws;
            // ★ 第 231 轮修正：全屏时是 WS_POPUP，GetWindowPlacement 的 rcNormalPosition 会给出**全屏矩形**，
            //   直接把 1707×1067 记成"常态尺寸"，下次启动就是个巨大的窗口。全屏时必须用进全屏前的备份矩形。
            const RECT rr = g_fullscreen ? g_winRectBackup : wp2.rcNormalPosition;
            ws.x = rr.left;
            ws.y = rr.top;
            ws.w = rr.right - rr.left;
            ws.h = rr.bottom - rr.top;
            ws.maximized = (!g_fullscreen && wp2.showCmd == SW_SHOWMAXIMIZED) ? 1 : 0;
            ws.borderless = g_borderless ? 1 : 0;    // ★ 第 231 轮
            ws.dpi = dpi;
            ws.librarySort = g_homeSort;
            ws.libraryArt = (startInHome || g_artToggled) ? (int)g_artEnabled : winCfg.libraryArt;
            ws.valid = true;
            ws.ClampToUsable();
            if (ws.Save(WindowConfig::DefaultPath()))
                LOGI("窗口: 已记住几何 %dx%d @(%d,%d)%s", ws.w, ws.h, ws.x, ws.y,
                     ws.maximized ? "（最大化）" : "");
            else
                LOGW("窗口: 几何写盘失败（%s）", WindowConfig::DefaultPath());
        }
    }
    AudioShutdown();                       // ★ 第 61 轮
    // ★ 第 130 轮：退出时自动存一个"自动存档"槽（与手动槽分开，绝不覆盖用户的 1-5 槽）
    if (g_autoSaveOnExit && g_core && !g_curRomPath.empty()) {
        std::string ap = StateSlotBase(g_stateSlot);
        size_t p = ap.rfind(".slot");
        if (p == std::string::npos) { ap = g_curRomPath + ".auto.state"; }
        else {
            std::string base = ap.substr(0, p);
            ap = base + ".auto.state";
        }
        std::vector<u8> st;
        if (g_core->SaveState(st) && !st.empty()) {
            const bool ok = yandroid::AtomicWriteFile(ap, st.data(), st.size());
            if (ok) LOGI("外壳: 退出自动存档 → %s（%zu 字节）", ap.c_str(), st.size());
            else    LOGW("外壳: 退出自动存档写盘失败（%s）", ap.c_str());
        }
    }
    // 窗口模式退出时统一落盘当前活动核的电池/记忆卡存档
    if (!savNone && g_core) {
        FlushDesktopBattery(g_core, g_curRomPath, savSave);
    }
    if (g_core && !g_curRomPath.empty()) {
        FlushSessionPlaytimeAndCover(g_core, g_curRomPath);
    }
    if (memReport) PrintMemReport();   // ★ 第 143 轮：退出时打印内存报告
    LOGI("统计: 帧=%lld fps=%.1f 掉帧=%d 仿真均值=%.2fms 峰值=%.2fms",
         g_framesDrawn, (double)g_fps, g_dropFrames,
         g_framesDrawn > 0 ? g_emuUsSum / (double)g_framesDrawn / 1000.0 : 0.0, (double)g_emuMsMax);
    if (g_log) fclose(g_log);
    return 0;
}
// R1778: RunN64Exam..RunScdSelfCheck 已拆至 src/exams/n64_dos_exams.cpp

static int RunListCores()
{
    SetConsoleOutputCP(CP_UTF8);
    // R1306: 改用唯一数据源 core_registry.cpp（加核只需改那里 + CoreById）
    static const char* const* ids = kAllCoreIds;
    static const int idsCount = kAllCoreCount;
    // ★ 第 187 轮：加"商业卡带"一列 —— 与 docs/BETA_NOTES.md 的状态表同源。
    //   目标里明确要求"不把演示 ROM 能画一屏说成能跑商业卡带"，
    //   那就在用户最容易看到的清单里把这件事写清楚。
    // ★ 第 351 轮：不再就地硬编码 —— 统一走 kCoreClaims（与 --*-status 同一来源）
    auto cart = [](const char* id) -> const char* { return ClaimFor(id); };
    printf("%-5s %-6s %-10s %-6s %-8s %s\n", "id", "名称", "画面", "屏数", "采样率", "商业卡带");
    printf("-----------------------------------------------------------\n");
    int n = 0;
    for (int ii = 0; ii < idsCount; ii++) {
        const char* id = ids[ii];
        IEmulatorCore* c = CoreById(id);
        if (!c) { printf("%-5s （未注册）\n", id); continue; }
        char scr[32];
        snprintf(scr, sizeof(scr), "%dx%d", c->ScreenWidth(), c->ScreenHeight());
        printf("%-5s %-6s %-10s %-6d %-8d %s\n", id, c->CoreName(), scr, c->ScreenCount(),
               c->SampleRate(), cart(id));
        n++;
    }
    printf("-----------------------------------------------\n");
    printf("共 %d 个核。扩展名路由：.nds .gba .gb/.gbc .nes .md/.gen/.smd/.bin .pce/.tg16 .ws/.wsc .sfc/.smc .n64 .com .ss/.sat .cps/.cps1 .sms/.gg .ps-exe/.psx .msx/.rom（neogeo 用 --core neogeo 显式指定）\n", n);
    return n > 0 ? 0 : 1;
}
// R1799: RunLayoutExam/RunTouchMapExam 已拆至 src/exams/core_cli_exams.cpp
// ==================== ★ 第 235 轮：色彩调整考卷 ====================
// ==================== ★ 第 238 轮：PNG 截图（无第三方库） ====================
//   为什么要自己写：截图要进内测包/发群里，BMP 体积大（512×768×4 ≈ 1.5 MB）。
//   PNG 只需 zlib 的"stored"（不压缩）块 + CRC32 + Adler32，代码可控、输出确定，
//   而且考卷可以逐字段验证（签名/IHDR/CRC/像素往返）。
uint32_t PngCrc32(const uint8_t* data, size_t n, uint32_t crc)
{
    crc = crc ^ 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= data[i];
        for (int k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1)));
    }
    return crc ^ 0xFFFFFFFFu;
}
static void PngPushU32(std::vector<uint8_t>& v, uint32_t x)
{
    v.push_back((uint8_t)(x >> 24)); v.push_back((uint8_t)(x >> 16));
    v.push_back((uint8_t)(x >> 8));  v.push_back((uint8_t)x);
}
static void PngChunk(std::vector<uint8_t>& out, const char* type, const std::vector<uint8_t>& data)
{
    PngPushU32(out, (uint32_t)data.size());
    const size_t at = out.size();
    out.push_back((uint8_t)type[0]); out.push_back((uint8_t)type[1]);
    out.push_back((uint8_t)type[2]); out.push_back((uint8_t)type[3]);
    out.insert(out.end(), data.begin(), data.end());
    PngPushU32(out, PngCrc32(out.data() + at, 4 + data.size(), 0));
}
bool SavePng32(const char* path, const uint8_t* bgra, int W, int H, bool topDown)
{
    if (!path || !bgra || W <= 0 || H <= 0) return false;
    // 原始扫描线：每行 1 字节滤波类型（0 = None）+ RGBA
    std::vector<uint8_t> raw;
    raw.reserve((size_t)H * (1 + (size_t)W * 4));
    for (int y = 0; y < H; y++) {
        const int sy = topDown ? y : (H - 1 - y);
        raw.push_back(0);
        const uint8_t* row = bgra + (size_t)sy * W * 4;
        for (int x = 0; x < W; x++) {
            raw.push_back(row[x * 4 + 2]);   // R
            raw.push_back(row[x * 4 + 1]);   // G
            raw.push_back(row[x * 4 + 0]);   // B
            raw.push_back(row[x * 4 + 3] ? row[x * 4 + 3] : 255);
        }
    }
    // deflate: stored 块（BFINAL + BTYPE=00）+ LEN/NLEN
    std::vector<uint8_t> z;
    z.push_back(0x78); z.push_back(0x01);           // zlib header（无预设字典）
    size_t off = 0;
    while (off < raw.size()) {
        const size_t n = (raw.size() - off > 65535) ? 65535 : (raw.size() - off);
        const bool last = (off + n >= raw.size());
        z.push_back(last ? 0x01 : 0x00);
        z.push_back((uint8_t)(n & 0xFF)); z.push_back((uint8_t)(n >> 8));
        const uint16_t nl = (uint16_t)(~n & 0xFFFF);
        z.push_back((uint8_t)(nl & 0xFF)); z.push_back((uint8_t)(nl >> 8));
        z.insert(z.end(), raw.begin() + off, raw.begin() + off + n);
        off += n;
    }
    uint32_t a = 1, b = 0;
    for (uint8_t c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    PngPushU32(z, (b << 16) | a);
    std::vector<uint8_t> png = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    std::vector<uint8_t> ihdr;
    PngPushU32(ihdr, (uint32_t)W); PngPushU32(ihdr, (uint32_t)H);
    ihdr.push_back(8); ihdr.push_back(6); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    PngChunk(png, "IHDR", ihdr);
    PngChunk(png, "IDAT", z);
    PngChunk(png, "IEND", std::vector<uint8_t>());
    FILE* f = FileOpenUTF8(path, "wb");
    if (!f) return false;
    const bool ok = fwrite(png.data(), 1, png.size(), f) == png.size();
    fclose(f);
    return ok;
}
// R1799: RunPngExam/RunMemDetail 已拆至 src/exams/core_cli_exams.cpp
// R1799: ZipWriteStore/RunSavesTool/RunConfigMigrate/RunLibraryScan/RunCoverScan 已拆至 src/cli/diagnostics.cpp
// R1775: 原 L22949-L29685（66 组硬件/IRQ/存档/DMA/音频考卷）已拆至 src/exams/core_hw_exams.cpp 与 src/exams/audio_exams.cpp

// ============================================================================
// R1420: GB 写-读回系统扫描
//   对每个可写 IO 偏移写两个不同值，断言读回不同 —— 抓「写入被丢弃」与「伪读出口」。
//   只读寄存器进跳过表并写明理由（不是"跳过就算过"）。
// ============================================================================
// R1791: RunGbRwLoopbackExam() 已拆至 src/exams/retro_inline_exams.cpp
// ============================================================================
// R1421: GBA 写-读回扫描
//   对 0x000-0x3FE 每 2 字节：写 0x5A5A / 0xA5A5（16 位），读回必须不同。
//   第一版先**只测量**，把"读不回"的偏移打出来再分档（避免又出 79 个假阳性）。
// ============================================================================
// ============================================================================
// R1423: NDS 写-读回扫描（第一版：测量）
//   走公共 Wr/Rd（真实路径，含监视），对 ARM7 窗口 0x04000000-0x040000FF 每 4 字节。
//   只测量打印，下一轮分档。
// ============================================================================
// ============================================================================
// R1424: NDS 引擎 B 窗口写-读回扫描（0x04001000-0x040010FF，3D/引擎 B 寄存器）
//   走 ARM9 公开口 WriteIO/ReadIO（引擎 B 仅 ARM9 可见）。
// ============================================================================
// R1775: 原 L29972-L31336（13 组 SFC SDSP + NDS/PSX 专项考卷）已拆至 src/exams/sfc_sdsp_exams.cpp

// ============================================================================
// R1476: RenderScreens 语义考卷（4 条）
//   逐扫描线模式下：把内部 screenTop/screenBot 拷贝到外部缓冲。
// ============================================================================
