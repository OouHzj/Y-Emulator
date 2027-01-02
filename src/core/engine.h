// ============================================================================
// engine.h —— ★ 第 157 轮：平台无关的核心门面（桌面 / Android / 未来其它端共用）
//
//   为什么要有这一层：Android 的 JNI 侧不该知道 `CoreById` 返回的是哪个类、
//   `InputState` 有哪些位；它只需要 "装载 → 跑 N 帧 → 拿一块 RGB565 画面 + 按键"。
//   这一层**不允许出现任何 Windows 类型**（HWND/HDC/…），否则 Android 编不过。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yeng {

// 返回码：0 成功
int Load(const std::string& coreId, const std::string& romPath, std::string& err);
void Unload();
bool Loaded();

void Reset();
void RunFrames(int n);
void RunFramesPresent(int n);   // R1857: 高倍速批量跑帧（仅对将被覆盖的中间帧跳过死渲染，末帧 100% 完整扫描线渲染）
// R1857: 1x 原速 120Hz 硬件 2D PPU 子帧运动插值（0=静态/不支持, 1=硬件PPU中点光栅化, 2=±1px慢移）
void SetSmoothInterpEnabled(bool on);
int  RenderSmoothHalfFrame(std::vector<uint16_t>& out0, int& w0, int& h0,
                           std::vector<uint16_t>& out1, int& w1, int& h1);

// 按键位与桌面端一致（KEY_A=1<<0 … 见 core_api.h）；第二组用于 2P
void SetKeys(uint32_t mask1, uint32_t mask2);
// ★ 第 204 轮：触摸屏（NDS 下屏）。down=false 表示抬手。
void SetTouch(bool down, int x, int y);
// R1820: 微机核折叠键盘直通输入（DOS/MSX/ZX）
bool SendAsciiKey(uint8_t ascii, bool down);
uint32_t Keys();

// 画面：返回 RGB565 缓冲；which=0 上屏（NDS 下屏用 1）
const uint16_t* Screen(int which, int& w, int& h);
int ScreenCount();

// 音频：交错立体声，返回**样本对**个数
int PopAudio(int16_t* dst, int maxPairs);
int SampleRate();

// R1217: 金手指（转发核已有的列表；0 条表示该核不提供）
int  CheatCount();
const char* CheatName(int idx);
const char* CheatDesc(int idx);
bool CheatEnabled(int idx);
void SetCheatEnabled(int idx, bool on);

// R1258: 自由文本码（与桌面 `--<核>-cheat` 同一套解析与解释器）
//   返回：>0 = 成功写入的条数；0 = 解析失败；-1 = 该核不支持内存访问。
int  MemAccessible();
int  ApplyCheatText(const std::string& codes, std::string& report);

// R1261: 倒带（环形快照）—— 与桌面同一套 `RewindBuffer`（src/ui/rewind.h）
//   默认关闭；打开后按 stride 帧采样，受份数与字节双闸门限制。
void RewindConfigure(bool enabled, int maxSnapshots, int maxBytes, int stride);
bool RewindEnabled();
int  RewindCount();
bool RewindAvailable();
//   回退一份：成功返回 true（内部已 LoadState）
bool RewindPop();

// R1271: 安装包自检（不依赖 ROM）—— 装完就知道能不能跑
//   返回 0 = 全部通过；>0 = 失败条数；-1 = 无法执行。
//   report 里是逐条结果（多行），可直接写文件或显示。
int SelfCheck(std::string& report);

// R1275: 游戏库 —— 与桌面**同一份 `library.json`**（同一个 GameLibrary 实现）
//   手机端不需要自己解析 JSON，调这几个函数即可。
bool LibraryLoad(const std::string& path);
bool LibrarySave(const std::string& path);
int  LibraryCount();
//   返回该下标的字段；越界返回空串 / -1
void LibraryEntryAt(int idx, std::string& path, std::string& title,
                    std::string& coreId, long long& lastPlayedSec,
                    int& playCount, bool& favorite);
//   补/更新一条（按 path 匹配）；返回条数
int  LibraryUpsert(const std::string& path, const std::string& title,
                   const std::string& coreId, long long lastPlayedSec);
// R1847: 游戏库 2.0 收藏切换与真实移除
int  LibraryToggleFavorite(const std::string& path);
bool LibraryRemove(const std::string& path);


// 存档
bool SaveState(std::string& out);
bool LoadState(const std::string& in);

// R1812: 电池 SRAM / Flash / EEPROM 自动加载与防强杀原子落盘（NDS/GBA/GB/NES/SFC/MD/PCE/WSC/PS1）
enum SaveResult {
    SAVE_OK = 0,
    SAVE_UNCHANGED = 1,
    SAVE_UNAVAILABLE = 2,
    SAVE_SKIPPED_BLANK = 3,
    SAVE_WRITE_FAILED = 4,
    SAVE_CORRUPT_SOURCE = 5,
};
bool HasBattery();
bool LoadBatteryFile(const std::string& savPath);
SaveResult FlushBatteryFileEx(const std::string& savPath, bool force = false);
bool FlushBatteryFile(const std::string& savPath, bool force = false);

// R1839: NDS 旗舰硬件外设（合盖休眠、零权限软件模拟吹麦、RTC 自定义偏移）
void SetNdsLidClosed(bool closed);
bool GetNdsLidClosed();
void SetNdsMicBlow(bool active);
bool GetNdsMicBlow();
void SetNdsRtcConfig(bool useRealClock, int64_t offsetSec);
int64_t GetNdsRtcOffsetSec();
// R1848: NDS 2x/3x 高清 3D 内部分辨率（1=原生 256x192, 2=512x384, 3=768x576）
void SetNds3DScale(int scale);
int  GetNds3DScale();
// R1895: NDS 全屏高清（2D 上下双屏 1..6x，3D 光栅上限 3x）
void SetNdsHdScale(int scale);
int  GetNdsHdScale();
// GBA / GBC 硬件 LCD 色彩校正（零开销 32K 查表，默认关闭）
void SetGbaColorCorrection(bool on);
bool GetGbaColorCorrection();
void SetGbColorCorrection(bool on);
bool GetGbColorCorrection();
// PS1 真 2x (640x480) 内部分辨率 3D 光栅化（1=原生 320x240, 2=高清 640x480）
void SetPsxGpuScale(int scale);
int  GetPsxGpuScale();
// Virtual Boy 双目 3D 配色模式（0=经典红黑, 1=红青 3D 立体, 2=护眼灰度）
void SetVbPaletteMode(int mode);
int  GetVbPaletteMode();
// 跨平台非侵入式外置高清贴图包（GBA / SFC / PS1 等 .yhdp，零修改原 ROM 与存档）
int  LoadRetroHdPack(const std::string& coreId, const std::string& yhdpPath);
void ClearRetroHdPacks();
int  RetroHdPackTileCount(const char* coreId);
bool ApplyRetroHdFrame(const char* coreId, const uint16_t* baseFb, int w, int h,
                       int scale, uint16_t* dstHd, int* outMatched = nullptr);

// R1842: 跨 16 核游戏内实时内存搜索器与每帧锁定冻结门面
void MemSearchReset();
int  MemSearchRun(int width, int op, uint32_t target);   // op=-1 采集未知初值基线；0..4 筛选；<0 不支持
int  MemSearchCount();
int  MemSearchWidth();
// 每项格式 "02001234|curVal|prevVal|width"
void MemSearchResults(int maxCount, std::vector<std::string>& outRows);
bool MemPoke(uint32_t addr, int width, uint32_t val);
bool MemFreezeSet(uint32_t addr, int width, uint32_t val, bool enabled, const std::string& label);
bool MemFreezeRemove(uint32_t addr);
void MemFreezeClear();
// 每项格式 "02001234|width|val|enabled|label"
void MemFreezeList(std::vector<std::string>& outRows);

// R1843: 离线金手指库（usrcheat.dat / RetroArch .cht / Action Replay）+ 游戏 ID 自动匹配 + 帧边界注入
std::string CurrentRomGameCode();
// 加载数据库或文本金手指文件（自动识别 usrcheat.dat / .cht / AR 文本；usrcheat.dat 自动匹配当前 ROM GameCode）
// 返回：>=0 表示索引到的游戏数（文本类返回 1）；<0 表示失败
int  CheatDbLoadFile(const std::string& path, const std::string& cfgPath, std::string& outSummary);
// 返回 "kind|romCode|gameCode|gameName|gameCount|itemCount|enabledCount"
std::string CheatDbStatus();
// 按 4 字码或标题子串检索游戏，每行 "idx|CODE|title"
void CheatDbSearchGames(const std::string& query, int maxCount, std::vector<std::string>& outRows);
bool CheatDbSelectGame(int idx, const std::string& cfgPath);
// 按名称子串过滤当前已选游戏的金手指条目，每行 "idx|en|name|desc"
void CheatDbListItems(const std::string& filter, int maxCount, std::vector<std::string>& outRows);
bool CheatDbSetItemEnabled(int idx, bool enabled, const std::string& cfgPath);
void CheatDbClearEnabled(const std::string& cfgPath);

// R1864: 多机种 BIOS / 固件管理门面（自动挂载 PS1 BIOS 与跨端状态查询）
void SetBiosDir(const std::string& dir);
std::string GetBiosDir();
void BiosStatusRows(std::vector<std::string>& outRows);
bool ImportBiosFile(const std::string& srcPath, std::string& outSummary, std::string& outErr);
bool RemoveBiosSlot(const std::string& slotId);

// R1869: 多碟光盘（.m3u）播放列表与运行中无缝热换碟门面（PS1 / Saturn）
void SetDiscPlaylist(const std::vector<std::string>& discs, int activeIdx = 0);
int  GetDiscCount();
int  GetDiscIndex();
std::string GetDiscLabel(int idx);
bool SwapDisc(int idx, const std::string& cacheDir, std::string& outErr);

const char* CoreName();

}  // namespace yeng
