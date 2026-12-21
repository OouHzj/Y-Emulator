// ============================================================================
// src/cli/cli_decls.h —— R1799: 从 src/main.cpp 拆出的 CLI 诊断/工具与核考卷接口
// ============================================================================
#pragma once

#include "common.h"
#include "core/library.h"
#include "core/rewind.h"
#include "ui/display.h"
#include "ui/keymap.h"
#include "ui/replay.h"
#include <windows.h>
#include <mmsystem.h>
#include <cstdint>
#include <string>
#include <vector>

class IEmulatorCore;
struct CheatGame;

// ---- 与 src/main.cpp 共享的数据结构与常量 ----
constexpr int    kStateSlots       = 5;
constexpr size_t kCrashSnapshotCap = 64u * 1024;

struct SlotInfo {
    int  index = 0;          // 1..kStateSlots
    bool exists = false;
    long long bytes = 0;
    long long mtimeSec = 0;  // 0 = 未知/不存在
};

struct RectI {
    int x = 0, y = 0, w = 0, h = 0;
};

struct RecordPlan {
    int  maxSeconds = 600;
    int  maxFrames  = 0;
    long long maxBytes = 256LL * 1024 * 1024;
    bool split = true;
};

// ---- 由 src/main.cpp 提供的共享全局与基础辅助 ----
extern DisplayConfig  g_disp;
extern KeyMap         g_keys;
extern GameLibrary    g_lib;
extern IEmulatorCore* g_core;
extern std::string    g_curRomPath;
extern ReplayRecorder g_replayRec;
extern RewindBuffer   g_rewind;
extern long long      g_placeRowsConv;
extern long long      g_placeRowsCopy;
extern long long      g_placePixels;
extern int            gbaKeyAtFrame[8];
extern u16            gbaKeyAtMask[8];
extern int            gbaKeyAtN;
extern HWAVEOUT       g_hwo;

bool        FileExistsUTF8(const std::string& path);
std::string ReadWholeFile(const std::string& path, size_t maxBytes = (size_t)8 << 20);
bool        StartGame(const std::string& path);
std::string CoverPathFor(const std::string& romPath);
std::string CoverProgressText(int done, int total);
int         CountMissingCovers(const GameLibrary& lib);
std::string StateSlotBase(int slot);
std::string StatePathDefault();
std::string SlotTimeText(long long mtimeSec);
SlotInfo    ScanSlot(int slot);
std::vector<SlotInfo> ScanAllSlots();
std::string SlotLine(const SlotInfo& si, bool selected);
std::string FormatErrorText(const char* what, const char* detail, const char* hint);
std::string ReportError(const char* what, const char* detail, const char* hint, bool gui);
std::string MakeShotFileName(const char* core, const char* game, long long frame,
                             int seq, int y, int mo, int d, int h, int mi, int s,
                             const char* tag = nullptr);
long long   ReplaySeekTarget(long long cur, long long delta, long long total);
std::string ReplayInputSummary(unsigned keymask, int touching, int tx, int ty);
int         ReplayShotFrames(long long cur, long long total, int n, long long* out, int cap);
uint32_t    PngCrc32(const uint8_t* data, size_t n, uint32_t crc);
bool        SavePng32(const char* path, const uint8_t* bgra, int W, int H, bool topDown);
bool        LogModuleAllowedIn(const std::string& filter, const char* msg);
const char* LogLevelName(LogLevel lv);
std::string LogRedactText(const std::string& in);
int         LogRingSize();
const char* LogRingLine(int i);
void        LogRingClear();
RectI       PlaceSecondWindow(const RectI& primary, int wantW, int wantH, int screenW, int screenH);
std::string CrashFilterLines(const std::string& text, const std::string& module);
std::string CrashTail(const std::string& text, int maxLines);
std::string CrashCapText(const std::string& text, size_t cap);
std::string CrashBundlePath(int seq);
bool        ShouldAutoBundleCrash(bool crashExists, bool bundleExists);
std::string CrashBundleHint(const std::string& path, bool made);
int         AudioSuggestedOffsetMs(int bufferMs, int writeAheadMs);
std::string AudioLatencyAdvice(int currentOffsetMs, int suggestedMs);
bool        RecordShouldSplit(int frames, long long bytes, double seconds, const RecordPlan& p, std::string* reason);
std::string RecordSegmentPath(const std::string& first, int index);
std::string RecordStatusText(double seconds, long long bytes, int segment);
std::string GbaFindRom();
bool        AudioInit();
void        AudioFeed();
std::vector<int> CheatMatchItems(const CheatGame& cg, const std::string& q);

// ---- src/cli/diagnostics.cpp ----
extern std::string g_benchOnly;
const char* ClaimFor(const char* id);
double      MedianOf(const double* v, int n);
int         RunClaimAudit();
int         RunCoreTiers();
int         RunDosStatus();
int         RunSmsStatus();
int         RunCps1Status();
int         RunSsStatus();
int         RunGbaStatus();
int         RunGbStatus();
int         RunSfcStatus();
int         RunN64Status();
int         RunCheckRom(const std::string& path, bool json);
int         RunDoctor(bool jsonOut = false, bool summaryOnly = false);
int         RunPerfBench(int iters);
int         RunVerifyPackage(const std::string& dir, bool jsonOut = false, bool strict = false,
                             bool quiet = false, std::string* firstProblem = nullptr,
                             const std::string& manifestPath = std::string(),
                             bool summaryOnly = false);
int         RunSavesTool(bool exportMode, const std::string& path);
int         RunConfigMigrate();
int         RunLibraryScan(bool prune);
int         RunCoverScan(int frames);
int         RunSsDumpCli(const char* rom, int frames);
int         RunNdsGeReplayCli(const char* path, bool flushEach, const char* dump);

// ---- src/exams/core_cli_exams.cpp ----
int RunErrorExam();
int RunCrashExam();
int RunWindowExam();
int RunSlotsExam();
int RunRecordExam();
int RunAudioLatencyExam();
int RunBundleExam();
int RunLogExam();
int RunLibraryExam();
int RunReplayExam();
int RunLayoutExam();
int RunTouchMapExam();
int RunPngExam();
int RunMemDetail();
int RunCheatCoreTest();
int RunSsDmaExam();
int RunCps1Z80Exam();
int RunCps1OkiExam();
int RunCoreMdCli(const std::string& mdRom, const std::string& mdExpect, bool mdExam,
                 const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame);
int RunCoreNesCli(const std::string& nesRom, const std::string& nesPpuExpect, bool nesPpuExam, int nesSteps,
                  const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame);
int RunCoreGbCli(const std::string& gbRom, const std::string& gbExpect, const std::string& gbWavPath,
                 bool gbSelfTest, int gbFrames, int testFrames,
                 const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame);
int RunCoreGbaCli(const std::string& gbaRom, const std::string& gbaExpect, const std::string& gbaShot,
                  const std::string& gbaBackupName, const std::string& gbaSavPath, const std::string& gbaWavPath,
                  bool gbaSelfTest, bool gbaSavNone, bool gbaSavSave, bool gbaKeysGiven, u16 gbaKeys,
                  int gbaFrames, int testFrames, int gbaSavMode,
                  const std::string& cheatDat, const std::string& cheatGame, int cheatApplyFrame);
