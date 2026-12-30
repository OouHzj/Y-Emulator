// ============================================================================
// src/core/android_bridge.h —— R1803: Android 原生桥接纯 C++ 核心逻辑
//
//   设计原则：零 Win32 依赖、零 NDK 头文件依赖，使桌面考卷（--android-bridge-exam）
//   与 Android 三架构 libycore.so 共享 100% 同一份核心路由、布局裁剪、触屏反算、
//   帧节拍防死亡螺旋与存档单次序列化缓存代码，彻底消灭“仅靠正则静态检查”的盲区。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace yandroid {

// 1) 全 18 核 + J2ME + C64 大小写无关的 ROM 扩展名路由与 .zip / GBA-VC .cia 直读解析
const char* CoreForPath(const char* path);
bool IsKnownRomExt(const char* path);
bool IsZipPath(const char* path);
bool Is7zPath(const char* path);
bool IsCsoPath(const char* path);
bool IsChdPath(const char* path);
bool IsCiaPath(const char* path);
bool ExtractGbaFromCiaBuffer(const uint8_t* data, size_t size, std::vector<uint8_t>& outGba);
std::string SanitizeCacheBasename(const std::string& entryName);

// 解析 ROM 路径：普通 ROM 原样返回；.zip 压缩包自动嗅探首个有效 ROM（含内嵌 GBA-VC .cia，跳过 __MACOSX/说明文本，
// 拒绝路径穿越与超大条目）并解压到 <cacheDir>/zipcache/<hash>_<basename>；直接 .cia 自动检测并剥壳 GBA-VC ROM。
bool ResolveRomPath(const std::string& inputPath,
                    const std::string& cacheDir,
                    std::string& outRomPath,
                    std::string& outCoreId,
                    std::string& outErr);

// 2) 画面双屏/单屏布局几何（支持竖屏上下、横屏并排、仅上、仅下、按键带自适应与缩放）
struct ScreenRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    int srcW = 0;
    int srcH = 0;
    bool visible = false;
};

struct LayoutResult {
    ScreenRect geom[2];
    float scale = 1.0f;
    bool sideBySide = false;
    int usableH = 0;
    int totalW = 0;
    int totalH = 0;
    bool ndsHd = false;  // 高清纹理保留实际尺寸，布局和触控仍按 NDS 原生坐标
};

// R1810: 单屏自由布局参数（相对推荐尺寸的倍率 1.0=推荐值 + 归一化中心位置）
struct CustomScreenSlot {
    bool enabled = false;
    float cx = 0.5f;     // [0.05, 0.95] 归一化中心 X
    float cy = 0.5f;     // [0.05, 0.95] 归一化中心 Y
    float scale = 1.0f;  // [0.35, 2.20] 相对推荐大小的缩放倍率（1.0 = 推荐值）
};

struct CustomScreenConfig {
    CustomScreenSlot slot[2];
    bool swapScreens = false;  // 一键交换上下屏（触屏自动跟随新下屏矩形）
    int  aspectMode = 0;       // R1840: 0=原比例 1=4:3 2=16:9 3=铺满视口（100% 平角直角矩形）
    bool integerScale = false; // R1840: 整数像素倍增开关（1x/2x/3x... 零像素闪烁）
};

LayoutResult ComputeLayout(int viewW, int viewH,
                           int w0, int h0,
                           bool hasS1, int w1, int h1,
                           int layoutMode,
                           float padScale,
                           float zoom);

// R1810: 带自由屏幕位置/大小自定义与上下屏交换的扩展布局计算（100% 保持原比例平角直角矩形）
LayoutResult ComputeLayoutEx(int viewW, int viewH,
                             int w0, int h0,
                             bool hasS1, int w1, int h1,
                             int layoutMode,
                             float padScale,
                             float zoom,
                             const CustomScreenConfig& custom);

// 3) 软件回退绘制安全裁剪（彻底消除放大 zoom>1 时负偏移 ox 与超宽 rowBytes 越界）
struct BlitClip {
    int dstX0 = 0;
    int dstX1 = 0;
    int dstY0 = 0;
    int dstY1 = 0;
    bool empty() const { return dstX0 >= dstX1 || dstY0 >= dstY1; }
};

BlitClip ClipBlitRowSpan(int ox, int cw, int py0, int py1, int bufW, int bufH);

// 精确位复制 RGB565 -> RGBA8888（无整数除法，符合 Android WINDOW_FORMAT_RGBA_8888 字节序）
inline uint32_t Rgb565ToRgba8888(uint16_t c)
{
    const uint32_t r5 = (uint32_t)((c >> 11) & 0x1Fu);
    const uint32_t g6 = (uint32_t)((c >> 5)  & 0x3Fu);
    const uint32_t b5 = (uint32_t)(c & 0x1Fu);
    const uint32_t r8 = (r5 << 3) | (r5 >> 2);
    const uint32_t g8 = (g6 << 2) | (g6 >> 4);
    const uint32_t b8 = (b5 << 3) | (b5 >> 2);
    return 0xFF000000u | (b8 << 16) | (g8 << 8) | r8;
}

// 4) 精确浮点触屏坐标反算（修复横屏左右并排错减 g0.x 与整数缩放截断误差）
bool MapTouchToScreen(const LayoutResult& layout,
                      int vx, int vy,
                      float calScaleX, float calScaleY,
                      int calOfsX, int calOfsY,
                      int& outX, int& outY);

// 5) 防死亡螺旋帧节拍器（后台恢复/尖峰滞后超阈值时自动重锚，避免爆发快进）
struct PacerStep {
    int64_t sleepUs = 0;
    bool late = false;
    bool resynced = false;
};

struct FramePacer {
    int64_t nextUs = 0;
    bool initialized = false;

    void Reset() { nextUs = 0; initialized = false; }
    PacerStep Advance(int64_t nowUs, int64_t periodUs = 16683, int64_t maxLagUs = 50000);
};

// 6) 单次序列化存档缓存（nativeSaveSize -> nativeSaveState 避免 5MB 状态重复序列化两遍）
struct SaveCache {
    std::string bytes;
    int64_t stampMs = 0;
    bool valid = false;

    void Store(std::string data, int64_t nowMs);
    bool Take(std::string& out, int64_t nowMs, int64_t ttlMs = 3000);
    void Invalidate();
    bool HasValid(int64_t nowMs, int64_t ttlMs = 3000) const;
};

// 7) R1805 / R1840: OpenGL ES GPU 纯平着色器模式、GB 四色调色板与智能跳帧（跨平台可单测）
enum ShaderMode : int {
    SHADER_NEAREST        = 0,  // 锐利像素
    SHADER_SHARP_BILINEAR = 1,  // 锐化双线性
    SHADER_CRT            = 2,  // 平铺扫描线（100% 纯平直角）
    SHADER_LCD            = 3,  // 掌机 LCD 点阵栅格
    SHADER_VIBRANT        = 4,  // 鲜艳色彩增强
    SHADER_SOFTWARE       = 5,  // 强制 CPU 软件回退（排障/对比）
    SHADER_XBRZ           = 6,  // R1840: xBRZ-lite 像素边缘平滑（纯平直角）
    SHADER_GBA_COLOR      = 7,  // R1840: GBA 硬件色彩还原校正（纯平直角）
    SHADER_COUNT          = 8
};

enum GbPaletteMode : int {
    GB_PAL_OFF         = 0,  // 关闭（原始彩色）
    GB_PAL_DMG_GREEN   = 1,  // 原版 GB 经典绿屏
    GB_PAL_POCKET_GRAY = 2,  // GB Pocket 经典灰阶
    GB_PAL_AMBER       = 3,  // 复古琥珀单色
    GB_PAL_ICE_BLUE    = 4,  // 清透冰蓝单色
    GB_PAL_COUNT       = 5
};

enum FrameSkipMode : int {
    FSKIP_OFF     = 0,  // 关闭（每帧呈现）
    FSKIP_AUTO    = 1,  // 智能动态跳帧（迟到时最多连跳 2 帧保 60Hz 流畅）
    FSKIP_FIXED_1 = 2,  // 省电隔帧（跳 1 帧，30Hz 呈现）
    FSKIP_FIXED_2 = 3,  // 极致省电（跳 2 帧，20Hz 呈现）
    FSKIP_COUNT   = 4
};

int ClampShaderMode(int mode);
bool ShaderUsesLinearFilter(int mode);
const char* ShaderModeName(int mode);
int ClampGbPaletteMode(int mode);
int ClampFrameSkipMode(int mode);

struct FrameSkipper {
    int counter = 0;
    int autoSkipStreak = 0;
    void Reset() { counter = 0; autoSkipStreak = 0; }
    bool ShouldPresent(int mode, bool lastFrameLate);
};

struct QuadNdc {
    float x0 = 0.0f;  // 左 [-1, 1]
    float y0 = 0.0f;  // 下 [-1, 1]
    float x1 = 0.0f;  // 右 [-1, 1]
    float y1 = 0.0f;  // 上 [-1, 1]
    bool valid = false;
};

// Android 顶左像素矩形 -> OpenGL ES 底左 NDC 矩形（允许放大越界由 GPU 硬件裁剪）
QuadNdc ComputeQuadNdc(const ScreenRect& r, int viewW, int viewH);

// 8) R1812: 电池 SRAM / Flash / EEPROM 私有目录防碰撞路径与防强杀原子写盘（跨平台共用）
std::string BatterySavePath(const std::string& stateDir,
                            const std::string& coreId,
                            const std::string& romPath);
uint64_t BatteryHash64(const uint8_t* data, size_t size);
bool IsAllSameByte(const uint8_t* data, size_t size);
// True only for a missing file. An inaccessible path must not be treated as a new save.
bool IsMissingFile(const std::string& path);
bool AtomicWriteFile(const std::string& path, const uint8_t* data, size_t size);
bool ReadBinaryFile(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes = 8u * 1024u * 1024u);
// Fixed-size cartridge RAM. Never truncate a larger existing backup to the mapped size.
bool WriteFixedBatteryFile(const std::string& path, const uint8_t* data, size_t size);

// 9) R1813/R1851: SAF/文档选择器导入文件名安全规范化 + 装载失败友好诊断（含 3DS/Switch/7z 精准识别）
struct LoadDiagnosis {
    std::string code;    // NOT_FOUND / UNSUPPORTED_3DS / UNSUPPORTED_SWITCH / ARCHIVE_7Z / UNSUPPORTED_EXT / ZIP_INVALID / ROM_CORRUPT / LOAD_FAILED
    std::string title;   // 简短中文标题
    std::string detail;  // 友好原因解释
    std::string hint;    // 可执行排查建议
};

std::string SanitizeImportRomName(const std::string& rawName, const std::string& fallbackExt = ".bin");
LoadDiagnosis DiagnoseLoadError(const std::string& rawErr, const std::string& romPath);

// 10) R1814: Android 外部「用其他应用打开」Intent URI 解析（支持 content:// / file:// / 裸本地路径，拒网络/危险协议）
enum IntentUriKind : int {
    INTENT_URI_INVALID = 0,
    INTENT_URI_CONTENT = 1,
    INTENT_URI_FILE    = 2
};

struct ParsedIntentUri {
    IntentUriKind kind = INTENT_URI_INVALID;
    std::string decodedPath;  // 当 kind==INTENT_URI_FILE 时为解码后的本地文件路径
};

ParsedIntentUri ParseOpenIntentUri(const std::string& uriStr);

// 11) R1819: 分机种虚拟手柄 2.0（按核定制可见键位与标签、8 向滑动十字键/虚拟摇杆与帧同步连发引擎）
enum PadKeyBits : uint32_t {
    PAD_KEY_A      = 1u << 0,
    PAD_KEY_B      = 1u << 1,
    PAD_KEY_SELECT = 1u << 2,
    PAD_KEY_START  = 1u << 3,
    PAD_KEY_RIGHT  = 1u << 4,
    PAD_KEY_LEFT   = 1u << 5,
    PAD_KEY_UP     = 1u << 6,
    PAD_KEY_DOWN   = 1u << 7,
    PAD_KEY_R      = 1u << 8,
    PAD_KEY_L      = 1u << 9,
    PAD_KEY_X      = 1u << 10,
    PAD_KEY_Y      = 1u << 11
};

struct CorePadSpec {
    bool showX = true;
    bool showY = true;
    bool showL = true;
    bool showR = true;
    bool showSelect = true;
    bool showStart = true;
    bool suggestStick = false;      // N64 / PS1 默认建议左侧虚拟摇杆
    bool isMicroComputer = false;   // DOS / MSX / ZX / C64 支持折叠键盘
    const char* labelA = "A";
    const char* labelB = "B";
    const char* labelX = "X";
    const char* labelY = "Y";
    const char* labelL = "L";
    const char* labelR = "R";
    const char* labelSelect = "SELECT";
    const char* labelStart = "START";
};

CorePadSpec PadSpecForCore(const char* coreId);

// 帧同步连发器：对同时处于按住与连发掩码中的按键以 halfPeriodFrames 为半周期交替置 1/0（非连发键原样透传）
uint32_t ApplyTurboKeys(uint32_t heldMask, uint32_t turboMask,
                        uint64_t frameIdx, int halfPeriodFrames = 3);

// 8 向虚拟摇杆 / 拇指滑动十字键映射（返回 PAD_KEY_UP/DOWN/LEFT/RIGHT 组合，支持斜向且互斥方向不同时置位）
uint32_t StickToDpadMask(float dx, float dy, float radius, float deadzone = 0.22f);

// 12) R1820: 蓝牙/USB 外接手柄品牌自动识别、死区归一与微机 ASCII->DOS INT16h 键码转换
enum GamepadBrand : int {
    GP_GENERIC     = 0,
    GP_XBOX        = 1,
    GP_SWITCH      = 2,
    GP_PLAYSTATION = 3,
    GP_8BITDO      = 4
};

GamepadBrand DetectGamepadBrand(const char* deviceName);
const char* GamepadBrandName(GamepadBrand brand);
int RecommendedPresetForBrand(GamepadBrand brand);  // 0=标准 1=互换 AB/XY（Switch/任天堂风格）
float ApplyAnalogDeadzone(float value, float deadzone);

// 微机折叠键盘统一键码（0x20..0x7E 标准 ASCII；0x0D=Enter 0x1B=Esc 0x08=Bksp；
// 0x81..0x84=↑↓←→；0x91..0x94=F1..F4）-> IBM PC BIOS INT 16h (scan<<8 | ascii)
uint16_t DosBiosKeyFromAscii(uint8_t keyCode);

// 13) R1837: 逐游戏独立配置（Per-Game Overrides）—— 确定性游戏指纹键、INI 序列化/解析与原子落盘
struct PerGameProfile {
    bool enabled = false;
    int shader = -1;           // -1=跟随全局，否则 0..7
    int speedMilli = -1;       // -1=跟随全局，0=不限速，250..4000=固定倍速
    int layoutMode = -1;       // -1=跟随全局，0=上下 1=仅上 2=仅下
    int swapScreens = -1;      // -1=跟随全局，0=关 1=开
    int stickMode = -1;        // -1=跟随全局，0=自动 1=十字键 2=虚拟摇杆
    int turboMode = -1;        // -1=跟随全局，0..4
    int turboHz = -1;          // -1=跟随全局，5..30（预留 R1844 自定义连发频率）
    int audioVolPct = -1;      // -1=跟随全局，0..100
    int aspectMode = -1;       // -1=跟随全局，0=原比例 1=4:3 2=16:9 3=铺满（预留 R1840）
    int integerScale = -1;     // -1=跟随全局，0=关 1=开（预留 R1840）
    int frameSkip = -1;        // -1=跟随全局，0=关 1=自动 2=1帧 3=2帧（预留 R1840）
    int nds3dScale = -1;       // -1=跟随全局，1..6（沿用旧键，3D 上限 3x）
    int gbPalette = -1;        // -1=跟随全局，0..4（预留 R1840 GB 调色板）
    int autoSaveOnPause = -1;  // -1=跟随全局，0=关 1=开（预留 R1838 自动存档）
};

std::string ComputeGameConfigKey(const std::string& coreId, const std::string& romPath);
std::string PerGameConfigPath(const std::string& stateDir,
                              const std::string& coreId,
                              const std::string& romPath);
int ResolveOverrideInt(int globalVal, bool profileEnabled, int overrideVal, int minVal, int maxVal);
std::string SerializePerGameProfile(const PerGameProfile& p);
bool ParsePerGameProfile(const std::string& text, PerGameProfile& out);
bool SavePerGameProfileFile(const std::string& path, const PerGameProfile& p);
bool LoadPerGameProfileFile(const std::string& path, PerGameProfile& out);

// 14) R1838: 整机备份/恢复 ZIP 条目安全白名单校验 + 读档前防误触撤销快照状态机
enum BackupEntryKind : int {
    BACKUP_REJECT  = 0,
    BACKUP_SAVES   = 1,
    BACKUP_BATTERY = 2,
    BACKUP_CONFIGS = 3,
    BACKUP_META    = 4
};

struct BackupEntryTarget {
    BackupEntryKind kind = BACKUP_REJECT;
    std::string safeRelPath;  // 规范化后相对于 <filesDir> 的安全写入路径（如 saves/slot0.sav、sram/x.sav、configs/x.cfg）
};

BackupEntryTarget ValidateBackupZipEntry(const std::string& entryName);

struct UndoStateSlot {
    std::vector<uint8_t> bytes;
    std::string tag;
    int64_t stampMs = 0;

    bool Capture(const uint8_t* data, size_t size, const std::string& label,
                 int64_t nowMs, size_t maxBytes = 32u * 1024u * 1024u);
    bool HasSnapshot() const { return !bytes.empty(); }
    void Clear() { bytes.clear(); tag.clear(); stampMs = 0; }
};

// 15) R1842: 跨 16 核游戏内实时内存搜索器与每帧锁定冻结引擎（纯跨平台、零核心结构体改动）
struct RamRegion {
    uint32_t base = 0;
    uint32_t size = 0;
};

enum MemCmpOp : int {
    MEM_CMP_EXACT   = 0,  // cur == target
    MEM_CMP_GT      = 1,  // 有基线时 cur > prev；首轮无基线时 cur > target
    MEM_CMP_LT      = 2,  // 有基线时 cur < prev；首轮无基线时 cur < target
    MEM_CMP_EQ_PREV = 3,  // cur == prev（未变化）
    MEM_CMP_NE_PREV = 4   // cur != prev（已变化）
};

struct MemSearchHit {
    uint32_t addr = 0;
    uint32_t val = 0;
    uint32_t prev = 0;
};

struct MemFreezeEntry {
    uint32_t addr = 0;
    int width = 2;          // 1 / 2 / 4 字节
    uint32_t val = 0;
    bool enabled = true;
    std::string label;
};

std::vector<RamRegion> RamRegionsForCore(const char* coreId);
int SanitizeMemWidth(int width);
uint32_t MaskMemValue(uint32_t val, int width);

class MemSearchEngine {
public:
    using ReadFn = uint32_t(*)(void* ctx, uint32_t addr, int width);
    using WriteFn = void(*)(void* ctx, uint32_t addr, int width, uint32_t val);

    void ResetSearch();
    void ClearAll();
    bool HasBaseline() const { return initialized_; }
    int Width() const { return width_; }
    size_t CandidateCount() const { return addrs_.size(); }

    // 采集未知初值基线（支持 8/16/32 位，防止移动端 OOM 上限 2,097,152 候选）
    size_t SnapshotBaseline(const std::vector<RamRegion>& regions, int width, ReadFn rd, void* ctx);
    // 首轮按目标值全扫，后续轮次就地多轮缩小筛选
    size_t Filter(const std::vector<RamRegion>& regions, int width, int op, uint32_t target, ReadFn rd, void* ctx);
    std::vector<MemSearchHit> TopResults(size_t maxCount, ReadFn rd, void* ctx) const;

    // 锁定冻结表（最多 64 条，帧边界逐帧回写）
    bool SetFreeze(uint32_t addr, int width, uint32_t val, bool enabled, const std::string& label);
    bool RemoveFreeze(uint32_t addr);
    void ClearFreezes() { freezes_.clear(); }
    const std::vector<MemFreezeEntry>& Freezes() const { return freezes_; }
    int ApplyFreezes(WriteFn wr, void* ctx) const;

private:
    static constexpr size_t kMaxCandidates = 2097152u;
    static constexpr size_t kMaxFreezes = 64u;
    bool initialized_ = false;
    int width_ = 2;
    std::vector<uint32_t> addrs_;
    std::vector<uint32_t> prevVals_;
    std::vector<MemFreezeEntry> freezes_;
};

// ===== 16) R1843: ROM 游戏 4 字码（GameCode）提取（支持 NDS 0x0C / GBA 0xAC）=====
std::string ExtractRomGameCodeFromHeader(const char* coreId, const uint8_t* data, size_t len);
std::string ExtractRomGameCodeFromFile(const char* coreId, const std::string& romPath);

// ===== 17) R1844: 高级操控自由度（5-30Hz 按住/开关连发、组合宏与悬浮快捷钮、命名布局方案）=====
int TurboHalfPeriodFromHz(int hz);
uint32_t ApplyTurboKeysEx(uint32_t heldMask, uint32_t turboMask, uint32_t toggleActiveMask,
                          uint64_t frameIdx, int halfPeriodFrames);

enum ExtraHotkeyAction {
    HOTKEY_COMBO_KEYS   = 0,  // 组合宏按键（按下即同时触发 keyMask 全部键位）
    HOTKEY_QUICK_SAVE   = 1,
    HOTKEY_QUICK_LOAD   = 2,
    HOTKEY_FAST_FORWARD = 3,
    HOTKEY_REWIND       = 4,
    HOTKEY_NDS_LID      = 5,
    HOTKEY_NDS_MIC      = 6,
    HOTKEY_SWAP_SCREENS = 7,
    HOTKEY_TURBO_TOGGLE = 8,
    HOTKEY_ACTION_COUNT = 9
};

struct ExtraButtonSpec {
    bool enabled = false;
    int action = HOTKEY_COMBO_KEYS;
    uint32_t keyMask = 0u;
    std::string label;
    float nx = 0.50f;
    float ny = 0.25f;
    float scale = 1.0f;
};

struct AdvancedControlsConfig {
    static constexpr int kMaxExtraButtons = 4;
    int turboHz = 10;               // 5..30 Hz（默认 10 Hz）
    bool turboToggleMode = false;   // false=按住连发，true=开关锁连发
    bool btnSkinEnabled = false;    // 本地按键皮肤贴图开关
    bool bezelEnabled = false;      // 本地纯平背景边框开关（仅绘制在屏幕矩形外）
    float bezelAlpha = 0.85f;       // 0.15..1.00
    ExtraButtonSpec extra[kMaxExtraButtons];
};

std::string SanitizePresetName(const std::string& raw);
std::string SerializeAdvancedControls(const AdvancedControlsConfig& cfg);
bool ParseAdvancedControls(const std::string& text, AdvancedControlsConfig& out);

// ===== 18) R1847: Switch / Eden 风格独立选游戏大厅与游戏库 2.0 辅助引擎 =====
struct CoreVisualTheme {
    const char* badge;
    uint32_t bgTop;
    uint32_t bgBot;
    uint32_t accent;
};

CoreVisualTheme CoreVisualForId(const char* coreId);
std::string CoverArtPath(const std::string& filesDir, const std::string& gameKey);
int ComputeHomeGridColumns(int viewW, int viewH, float density);
std::string FormatPlayDuration(long long seconds);

// ===== 19) R1849: 大厅手柄导航 + 平板/折叠屏大屏自适应 + 定时自动存档 + 大厅测试项整理 =====
enum HubNavDir {
    HUB_DIR_LEFT  = 0,
    HUB_DIR_RIGHT = 1,
    HUB_DIR_UP    = 2,
    HUB_DIR_DOWN  = 3
};

struct BigScreenMetrics {
    bool isLargeScreen = false;     // 短边 >= 600dp（平板或展开态折叠屏）
    bool isSquareFoldable = false;  // 近似方屏折叠展开态（宽高比 0.80..1.35 且 >= 600dp）
    float sideRatio = 0.155f;       // 横屏单侧按键栏占比
    float padBandRatio = 0.38f;     // 竖屏底部操作带占比
    float dpadMaxPx = 0.0f;         // >0 时对平板 D-Pad 半径做物理上限封顶（防大屏巨无霸键）
    float actionMaxPx = 0.0f;       // >0 时对平板 ABXY 半径做物理上限封顶
};

int MoveHubFocusIndex(int curIdx, int count, int cols, int dir, bool horizontalCarousel);
BigScreenMetrics ComputeBigScreenMetrics(int viewW, int viewH, float density, float padScale);
int ClampAutoSaveIntervalMin(int minutes);
bool IsAutoTestRomName(const std::string& nameOrPath);
std::string PerGameAutoSlotBasename(const std::string& gameKey);

// ===== 20) R1854: 非破坏式 FPS 采样窗口与并发读取换算 =====
struct FpsWindowSample {
    bool valid = false;
    double fps = 0.0;
};

struct HudFpsWindow {
    bool anchored = false;
    long long prevFrames = 0;
    long long prevUs = 0;
    long long prevGen = 0;

    void Reset() { anchored = false; prevFrames = 0; prevUs = 0; prevGen = 0; }
    // 非破坏式推进：任一并发读者各自维护锚点，绝不互相清零原生累计计数；
    // 会话切换/读档/恢复/暂停或短于 minWindowUs 的残缺窗口返回 valid=false 并重锚，消除 FPS: 3.0 假数。
    FpsWindowSample Update(long long totalFrames, long long nowUs, long long sessionGen,
                           bool active, long long minWindowUs = 250000);
};

FpsWindowSample ComputeNormalizedFps(long long frames, long long elapsedUs, long long minWindowUs = 50000);

// ===== 21) R1864: 多机种 BIOS / 固件自动识别、CRC32 指纹校验与管理中心引擎 =====
struct BiosSlotSpec {
    const char* slotId;       // "gba_bios" / "nds_bios7" / "nds_bios9" / "nds_fw" / "psx_bios" / "ss_bios"
    const char* coreId;       // "gba" / "nds" / "psx" / "ss"
    const char* fileName;     // 标准文件名，如 "scph1001.bin"
    const char* labelCn;      // 中文展示名
    size_t      minBytes;     // 允许最小字节数
    size_t      maxBytes;     // 允许最大字节数
    bool        required;     // false=可选真机增强 / true=商业镜像建议
};

struct BiosMatch {
    int         slotIndex = -1;
    std::string slotId;
    std::string coreId;
    std::string fileName;
    std::string labelCn;
    std::string region;
    size_t      sizeBytes = 0;
    uint32_t    crc32 = 0;
    bool        verified = false;
    std::string reason;
};

int          BiosSlotCount();
BiosSlotSpec BiosSlotAt(int idx);
BiosMatch    IdentifyBiosBuffer(const uint8_t* data, size_t size, const std::string& hintName = "");
// 扫描 biosDir 返回多行 "slotId|coreId|fileName|present(0/1)|size|crcHex|region|labelCn"
void         ScanBiosDirRows(const std::string& biosDir, std::vector<std::string>& outRows);
bool         ImportBiosFile(const std::string& srcPath, const std::string& biosDir,
                            BiosMatch& outMatch, std::string& outErr);
bool         RemoveBiosSlot(const std::string& slotId, const std::string& biosDir);
std::string  FindBiosPathForSlot(const std::string& slotId, const std::string& biosDir);

// ===== 22) R1869: 多碟光盘 .m3u 列表解析（兼容 .chd / .cue / .iso 相对路径与注释）=====
bool ResolvePlaylistDisc(const std::string& path, const std::string& cacheDir,
                         std::string& resolved, std::string& core, std::string& err);
bool ParseM3uPlaylist(const char* m3uPath, std::vector<std::string>& outDiscPaths, std::string& outErr);

}  // namespace yandroid
