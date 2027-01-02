// ycore_jni.cpp —— Android 端 JNI 桥（R1803 重构：双锁线程安全 / 全 18+ 核路由 / 安全裁剪 / 横竖屏浮点触屏 / 单次存档缓存）
//   渲染：yeng::RunFrames(n) → 锁内极速快照 RGB565 → 锁外合成到 ANativeWindow（下阶段 R1805 切 OpenGL ES GPU 着色器）
//   布局：0=上下/横屏并排 1=仅上屏 2=仅下屏（统一委托 src/core/android_bridge.cpp）
//   触屏：通过 yandroid::MapTouchToScreen 精确浮点反算，全面支持竖屏、横屏并排与仅下屏。
#include <jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
#include <atomic>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/android_bridge.h"
#include "core/engine.h"
#include "core/nds_hd.h"
#include "core/library.h"
#include "core/video_yuv.h"   // R1232: RGB565 -> NV12
#include "common.h"           // LogLevel / FileOpenUTF8
#include "gl_renderer.h"      // R1805: OpenGL ES 2.0/3.0 原生 GPU 着色器渲染管线
#include "aaudio_out.h"       // R1809: Android 原生 AAudio 低延迟音频 + 48kHz AudioDsp

// 核心会调 LogWrite（桌面端实现在 main.cpp 里）；安卓侧给一份写 logcat 的实现。
void LogInit(const char* path) { (void)path; }
void LogWrite(LogLevel lv, const char* fmt, ...)
{
    const int pri = (lv == LogLevel::Error) ? ANDROID_LOG_ERROR
                  : (lv == LogLevel::Warn)  ? ANDROID_LOG_WARN
                  : (lv == LogLevel::Debug) ? ANDROID_LOG_DEBUG : ANDROID_LOG_INFO;
    va_list ap;
    va_start(ap, fmt);
    __android_log_vprint(pri, "YCore", fmt, ap);
    va_end(ap);
}

#undef LOGI
#undef LOGE
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "YCore", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "YCore", __VA_ARGS__)

namespace {

// R1803: 分层互斥锁（严格无嵌套：g_coreMtx 与 g_winMtx 永不同时持有，彻底消灭 UAF 与死锁）
std::mutex g_winMtx;
std::mutex g_coreMtx;
std::mutex g_geomMtx;
std::mutex g_saveMtx;
std::mutex g_nv12Mtx;
std::mutex g_errMtx;
std::mutex g_inputMtx;

int g_keyLatchMask = 0;
int g_keyLatchLeft = 0;
int g_touchLatchX = 0;
int g_touchLatchY = 0;
int g_touchLatchLeft = 0;

ANativeWindow* g_window = nullptr;
std::atomic<uint64_t> g_surfaceGen{0};
std::atomic<int> g_shaderMode{yandroid::SHADER_NEAREST};
std::atomic<bool> g_gpuActive{false};
std::thread g_thread;
std::atomic<bool> g_running{false};
// R1268: 后台暂停 —— 与 g_running 分开：暂停只停"推进帧"，不卸载核心
std::atomic<bool> g_paused{false};

// R1274: 用户缩放（1.0 = 适配）。只影响呈现，不影响模拟器内部渲染。
std::atomic<float> g_zoom{1.0f};
std::atomic<float> g_padScale{1.0f};   // R1326: 按键大小档位（0.6–1.6）

// R1328d: 存档临时目录 —— 由 Java 的 getFilesDir() 传入（一定可写）。
static char g_stateDir[512] = {0};

// R1335b: BlitFrame 分段计时（微秒，每秒汇总一次）
static std::atomic<long long> g_bpLockUs{0}, g_bpClearUs{0}, g_bpDrawUs{0}, g_bpPostUs{0};

// R1328e: 供 core_api.cpp 的 NdsCore::SaveState/LoadState 使用
extern "C" const char* NdsStateDir() { return g_stateDir; }

// R1272: 性能统计（原子，热路径只做加法）
std::atomic<long long> g_perfFrames{0};
std::atomic<long long> g_perfSimUs{0};
std::atomic<long long> g_perfBlitUs{0};
std::atomic<long long> g_perfTotalUs{0};
std::atomic<long long> g_perfLate{0};
std::atomic<long long> g_perfMaxUs{0};
// R1854 / R1857: 性能面板窗口起点微秒 + HUD 非破坏式单调帧计数（区分逻辑帧与真实呈递帧）
std::atomic<long long> g_perfWindowStartUs{0};
std::atomic<long long> g_hudTotalFrames{0};
std::atomic<long long> g_hudPresentFrames{0};
std::atomic<long long> g_hudSessionGen{1};
// R1904: only successful normal-speed 60 Hz presentations. Independent of
// the reset-on-read performance panel. A generation excludes in-flight frames.
uint32_t g_hdRomSession = 1;  // g_coreMtx
struct HdSample { int frameUs, simUs, blitUs, uploadUs, bytes; };
thread_local int hdUploadUs, hdBytes;
struct HdHistory {
    std::mutex mtx;
    std::atomic<unsigned> epoch{1};
    std::array<HdSample, 120> samples{};
    int count = 0, next = 0;
    void reset() {
        std::lock_guard<std::mutex> lock(mtx);
        epoch.fetch_add(1);
        count = next = 0;
    }
    void push(unsigned stamp, long long sim, long long blit) {
        std::lock_guard<std::mutex> lock(mtx);
        if (epoch.load() != stamp) return;
        samples[next] = {int(sim + blit), int(sim), int(blit), hdUploadUs, hdBytes};
        next = (next + 1) % 120;
        if (count < 120) ++count;
    }
    void snapshot(jint* v) {
        std::lock_guard<std::mutex> lock(mtx);
        v[4] = count;
        if (!count) return;
        auto p95 = [&](int HdSample::*field) {
            std::array<int, 120> list{};
            for (int i = 0; i < count; ++i) list[i] = samples[i].*field;
            const int at = (count * 95 + 99) / 100 - 1;
            std::nth_element(list.begin(), list.begin() + at, list.begin() + count);
            return list[at];
        };
        v[5] = p95(&HdSample::frameUs);
        v[6] = p95(&HdSample::simUs);
        v[7] = p95(&HdSample::blitUs);
        v[8] = p95(&HdSample::uploadUs);
        v[9] = samples[(next + 119) % 120].bytes;
    }
} hdHistory;
std::atomic<int> g_keys{0};
std::atomic<int> g_turboMask{0};       // R1819: 帧同步连发掩码（与 KEY_* 位序一致）
std::atomic<int> g_turboToggleMask{0}; // R1844: 开关锁连发掩码（免按住持续连发）
std::atomic<int> g_turboHalfPeriod{3}; // R1819/R1844: 连发半周期帧数（5..30 Hz）
uint64_t g_turboFrame = 0;             // 仅在 RenderLoop 单线程递增
std::atomic<int> g_layout{0};          // 0=上下/并排 1=仅上 2=仅下
std::atomic<int> g_gbPalette{0};       // R1840: GB 经典四色调色板 0=关 1=绿屏 2=口袋灰 3=琥珀 4=冰蓝
std::atomic<bool> g_lcdColor{false};   // GBA/GBC 硬件 LCD 液晶校色开关（核内 32K LUT 单源生效）
std::atomic<int> g_psxScale{1};        // PS1 3D 内部分辨率倍率（1=原生 320x240, 2=高清 640x480）
std::atomic<int> g_vbPalette{0};       // Virtual Boy 立体配色模式（0=经典红黑, 1=红青 3D, 2=护眼灰度）
std::atomic<int> g_frameSkipMode{0};   // R1840: 跳帧档位 0=关 1=智能自动 2=跳1帧 3=跳2帧
std::atomic<int> g_touchX{-1}, g_touchY{-1};
std::atomic<int> g_touching{0};
// R1218 / R1857: 倍速（千分比：0=无上限极速 或 250..8000）、快进按住与 120Hz 原速平滑补帧
std::atomic<int>  g_speedMilli{1000};
std::atomic<bool> g_fastHold{false};
std::atomic<bool> g_smooth120{false};
// ★ 第 212 轮：触摸校准（相对屏幕矩形内的偏移与缩放）
std::atomic<float> g_touchScaleX{1.f}, g_touchScaleY{1.f};
std::atomic<int> g_touchOfsX{0}, g_touchOfsY{0};

// R1803 / R1810: 跨线程共享状态（均受对应 mutex 保护）
yandroid::LayoutResult g_layoutRes;
yandroid::CustomScreenConfig g_screenCfg;
yandroid::SaveCache g_saveCache;
std::vector<uint16_t> g_fbCopy[2];
std::vector<uint16_t> g_fbPrev[2];
std::vector<uint16_t> g_fbBlend[2];
int g_fbW[2] = {0, 0};
int g_fbH[2] = {0, 0};
int g_fbScreenCnt = 0;
bool g_fbHasS1 = false;
std::vector<uint16_t> g_nv12Scratch;
std::string g_lastError;
std::string g_batteryPath;   // R1812: 当前运行游戏的私有电池 .sav 路径
int g_batteryTick = 0;       // R1812: 约每 300 帧（5 秒）检测一次脏电池原子落盘

// R1809: AAudio 原生低延迟音频输出（API 27+ 动态加载，实时回调零锁消费）
yaaudio::AAudioOut g_aaudio;
std::atomic<float> g_aaudioVol{0.8f};
std::atomic<bool> g_aaudioMuted{false};

int64_t NowMonoMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

int64_t NowMonoUs()
{
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void SleepPreciseUs(int64_t us)
{
    if (us <= 0) return;
    struct timespec req;
    req.tv_sec = (time_t)(us / 1000000LL);
    req.tv_nsec = (long)((us % 1000000LL) * 1000LL);
    struct timespec rem;
    for (;;) {
        const int rc = clock_nanosleep(CLOCK_MONOTONIC, 0, &req, &rem);
        if (rc == 0) break;
        if (rc == EINTR || (rc < 0 && errno == EINTR)) {
            req = rem;
            continue;
        }
        break;
    }
}

// 必须在持有 g_coreMtx 时调用：统一区分落盘成功/未变更/写入失败/损坏拒覆，避免静默吞错
yeng::SaveResult FlushBatteryLocked(const char* scene, bool force)
{
    if (g_batteryPath.empty()) return yeng::SAVE_UNAVAILABLE;
    const yeng::SaveResult res = yeng::FlushBatteryFileEx(g_batteryPath, force);
    if (res == yeng::SAVE_OK) {
        LOGI("[%s] 电池存档已原子落盘: %s", scene, g_batteryPath.c_str());
    } else if (res == yeng::SAVE_WRITE_FAILED) {
        LOGE("[%s] 电池存档写入失败(保留脏标志等待重试): %s", scene, g_batteryPath.c_str());
    } else if (res == yeng::SAVE_CORRUPT_SOURCE) {
        LOGE("[%s] 电池存档源文件异常(已拒绝覆盖以保护旧档): %s", scene, g_batteryPath.c_str());
    }
    return res;
}

void StopThreadLocked()
{
    g_running.store(false);
    if (g_thread.joinable()) {
        g_thread.join();
    }
}

static inline void BlendRgb565Sub1Px(const std::vector<uint16_t>& a,
                                     const std::vector<uint16_t>& b,
                                     std::vector<uint16_t>& out)
{
    const size_t n = b.size();
    out.resize(n);
    if (a.size() != n || n == 0) {
        if (n > 0) std::memcpy(out.data(), b.data(), n * sizeof(uint16_t));
        return;
    }
    const uint16_t* pa = a.data();
    const uint16_t* pb = b.data();
    uint16_t* po = out.data();
    // 场景切换保护：超过 55% 像素突变视为切屏，直接原样输出防重影
    size_t diffCnt = 0;
    for (size_t i = 0; i < n; i += 4) {
        if (pa[i] != pb[i]) diffCnt++;
    }
    if (diffCnt * 100 > (n / 4) * 55) {
        std::memcpy(po, pb, n * sizeof(uint16_t));
        return;
    }
    size_t i = 0;
    for (; i + 1 < n; i += 2) {
        uint32_t va = *reinterpret_cast<const uint32_t*>(pa + i);
        uint32_t vb = *reinterpret_cast<const uint32_t*>(pb + i);
        if (va == vb) {
            *reinterpret_cast<uint32_t*>(po + i) = vb;
        } else {
            uint32_t vm = ((va & 0xF7DEF7DEu) >> 1) + ((vb & 0xF7DEF7DEu) >> 1) + (va & vb & 0x08210821u);
            *reinterpret_cast<uint32_t*>(po + i) = vm;
        }
    }
    if (i < n) {
        uint16_t va = pa[i], vb = pb[i];
        po[i] = (va == vb) ? vb : (uint16_t)(((va & 0xF7DEu) >> 1) + ((vb & 0xF7DEu) >> 1) + (va & vb & 0x0821u));
    }
}

void BlitFrame(ygl::GlRenderer& gl,
               const uint16_t* p0, int w0, int h0,
               const uint16_t* p1, int w1, int h1,
               int screenCnt, bool hasS1,
               bool* outPresented = nullptr)
{
    if (outPresented) *outPresented = false;
    if (!p0 || w0 <= 0 || h0 <= 0) return;
    const int shaderMode = yandroid::ClampShaderMode(g_shaderMode.load());
    const int layoutMode = g_layout.load();

    // ② R1805 优先路径：OpenGL ES 2.0/3.0 原生 GPU 纹理四边形 + 5 模式 GLSL 着色器
    if (shaderMode != yandroid::SHADER_SOFTWARE) {
        ANativeWindow* acq = nullptr;
        uint64_t gen = 0;
        {
            std::lock_guard<std::mutex> wlk(g_winMtx);
            gen = g_surfaceGen.load();
            if (g_window) {
                ANativeWindow_acquire(g_window);
                acq = g_window;
            }
        }
        int gw = 0, gh = 0;
        if (gl.SyncSurface(acq, gen, gw, gh)) {
            yandroid::CustomScreenConfig scfg;
            {
                std::lock_guard<std::mutex> glk(g_geomMtx);
                scfg = g_screenCfg;
            }
            const yandroid::LayoutResult lay = yandroid::ComputeLayoutEx(
                gw, gh, w0, h0, hasS1, w1, h1,
                layoutMode, g_padScale.load(), g_zoom.load(), scfg);
            {
                std::lock_guard<std::mutex> glk(g_geomMtx);
                g_layoutRes = lay;
            }
            int64_t upUs = 0, drUs = 0, swUs = 0;
            // GBA/GBC LCD 校色由核心 32K LUT 单源零开销处理（GPU/软件/截图/录屏全一致），此处传 0 防二次叠加
            if (gl.Present(p0, w0, h0, p1, w1, h1, lay, shaderMode, g_gbPalette.load(), upUs, drUs, swUs, 0)) {
                g_gpuActive.store(true);
                hdUploadUs = int(upUs);
                hdBytes = 2 * ((lay.geom[0].visible && p0 ? w0 * h0 : 0) +
                               (lay.geom[1].visible && p1 ? w1 * h1 : 0));
                g_bpLockUs.fetch_add(upUs);
                g_bpDrawUs.fetch_add(drUs);
                g_bpPostUs.fetch_add(swUs);
                static int glDbg = 0;
                if ((glDbg++ % 360) == 0) {
                    LOGI("gl-blit: mode=%s cnt=%d layout=%d sbs=%d surf=%dx%d sc=%.2f",
                         yandroid::ShaderModeName(shaderMode), screenCnt, layoutMode,
                         (int)lay.sideBySide, gw, gh, (double)lay.scale);
                }
                g_hudPresentFrames.fetch_add(1);
                if (outPresented) *outPresented = true;
                return;
            }
        }
    }

    // ③ 自动回退路径：若用户强制软件回退或设备不支持 EGL，先释放 EGLSurface 再安全走 ANativeWindow CPU 路径
    gl.DetachSurface();
    g_gpuActive.store(false);

    std::lock_guard<std::mutex> wlk(g_winMtx);
    if (!g_window) return;

    ANativeWindow_Buffer buf{};
    const auto _bl0 = std::chrono::steady_clock::now();
    if (ANativeWindow_lock(g_window, &buf, nullptr) != 0) return;
    const auto _bl1 = std::chrono::steady_clock::now();
    g_bpLockUs.fetch_add(std::chrono::duration_cast<std::chrono::microseconds>(_bl1 - _bl0).count());

    const bool is565 = (buf.format == WINDOW_FORMAT_RGB_565);
    const size_t bytesPerPx = is565 ? 2u : 4u;
    const size_t strideBytes = (size_t)buf.stride * bytesPerPx;
    const size_t clearRowBytes = (size_t)buf.width * bytesPerPx;
    uint8_t* dstBase = static_cast<uint8_t*>(buf.bits);

    for (int y = 0; y < buf.height; y++) {
        std::memset(dstBase + (size_t)y * strideBytes, 0, clearRowBytes);
    }
    const auto _bc0 = std::chrono::steady_clock::now();
    g_bpClearUs.fetch_add(std::chrono::duration_cast<std::chrono::microseconds>(_bc0 - _bl1).count());

    yandroid::CustomScreenConfig scfgSw;
    {
        std::lock_guard<std::mutex> glk(g_geomMtx);
        scfgSw = g_screenCfg;
    }
    const yandroid::LayoutResult lay = yandroid::ComputeLayoutEx(
        buf.width, buf.height, w0, h0, hasS1, w1, h1,
        layoutMode, g_padScale.load(), g_zoom.load(), scfgSw);

    {
        std::lock_guard<std::mutex> glk(g_geomMtx);
        g_layoutRes = lay;
    }

    {   // R1324b: 诊断（每 120 帧一次）
        static int dbgN = 0;
        if ((dbgN++ % 120) == 0) {
            LOGI("sw-blit: cnt=%d layout=%d showBot=%d sbs=%d buf=%dx%d sc=%.2f",
                 screenCnt, layoutMode, (int)lay.geom[1].visible,
                 (int)lay.sideBySide, buf.width, buf.height, (double)lay.scale);
        }
    }

    const auto _bd0 = std::chrono::steady_clock::now();
    auto blitRect = [&](const uint16_t* src, const yandroid::ScreenRect& r) {
        if (!r.visible || !src || r.srcW <= 0 || r.srcH <= 0 || r.w <= 0 || r.h <= 0) return;
        const float scX = (float)r.w / (float)r.srcW;
        const float scY = (float)r.h / (float)r.srcH;
        for (int sy = 0; sy < r.srcH; sy++) {
            const int py0 = r.y + (int)((float)sy * scY);
            const int py1 = r.y + (int)((float)(sy + 1) * scY);
            const yandroid::BlitClip clip = yandroid::ClipBlitRowSpan(
                r.x, r.w, py0, py1, buf.width, buf.height);
            if (clip.empty()) continue;

            const uint16_t* srcRow = src + (size_t)sy * (size_t)r.srcW;
            const int firstY = clip.dstY0;
            if (is565) {
                uint16_t* dstRow = reinterpret_cast<uint16_t*>(dstBase + (size_t)firstY * strideBytes);
                for (int px = clip.dstX0; px < clip.dstX1; px++) {
                    int sx = (int)((float)(px - r.x) / scX);
                    if (sx < 0) sx = 0;
                    else if (sx >= r.srcW) sx = r.srcW - 1;
                    dstRow[px] = srcRow[sx];
                }
            } else {
                uint32_t* dstRow = reinterpret_cast<uint32_t*>(dstBase + (size_t)firstY * strideBytes);
                for (int px = clip.dstX0; px < clip.dstX1; px++) {
                    int sx = (int)((float)(px - r.x) / scX);
                    if (sx < 0) sx = 0;
                    else if (sx >= r.srcW) sx = r.srcW - 1;
                    dstRow[px] = yandroid::Rgb565ToRgba8888(srcRow[sx]);
                }
            }

            if (clip.dstY1 - clip.dstY0 > 1) {
                const size_t xOffBytes = (size_t)clip.dstX0 * bytesPerPx;
                const size_t spanBytes = (size_t)(clip.dstX1 - clip.dstX0) * bytesPerPx;
                const uint8_t* refRow = dstBase + (size_t)firstY * strideBytes + xOffBytes;
                for (int py = firstY + 1; py < clip.dstY1; py++) {
                    std::memcpy(dstBase + (size_t)py * strideBytes + xOffBytes, refRow, spanBytes);
                }
            }
        }
    };

    if (lay.geom[0].visible && p0) blitRect(p0, lay.geom[0]);
    if (lay.geom[1].visible && p1) blitRect(p1, lay.geom[1]);

    const auto _bd1 = std::chrono::steady_clock::now();
    g_bpDrawUs.fetch_add(std::chrono::duration_cast<std::chrono::microseconds>(_bd1 - _bd0).count());
    ANativeWindow_unlockAndPost(g_window);
    const auto _bp1 = std::chrono::steady_clock::now();
    g_bpPostUs.fetch_add(std::chrono::duration_cast<std::chrono::microseconds>(_bp1 - _bd1).count());
    g_hudPresentFrames.fetch_add(1);
    if (outPresented) *outPresented = true;
}

bool BlitCurrentFrame(ygl::GlRenderer& gl)
{
    int w0 = 0, h0 = 0, w1 = 0, h1 = 0;
    bool hasS0 = false, hasS1 = false;
    int screenCnt = 0;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        screenCnt = yeng::ScreenCount();
        const uint16_t* s0 = yeng::Screen(0, w0, h0);
        if (s0 && w0 > 0 && h0 > 0) {
            const size_t n0 = (size_t)w0 * (size_t)h0;
            g_fbCopy[0].resize(n0);
            std::memcpy(g_fbCopy[0].data(), s0, n0 * sizeof(uint16_t));
            hasS0 = true;
        }
        if (screenCnt > 1) {
            const uint16_t* s1 = yeng::Screen(1, w1, h1);
            if (s1 && w1 > 0 && h1 > 0) {
                const size_t n1 = (size_t)w1 * (size_t)h1;
                g_fbCopy[1].resize(n1);
                std::memcpy(g_fbCopy[1].data(), s1, n1 * sizeof(uint16_t));
                hasS1 = true;
            }
        }
    }
    if (!hasS0) return false;
    g_fbW[0] = w0; g_fbH[0] = h0;
    g_fbW[1] = w1; g_fbH[1] = h1;
    g_fbScreenCnt = screenCnt;
    g_fbHasS1 = hasS1;
    bool ok = false;
    BlitFrame(gl, g_fbCopy[0].data(), w0, h0,
              (hasS1 && !g_fbCopy[1].empty()) ? g_fbCopy[1].data() : nullptr,
              w1, h1, screenCnt, hasS1, &ok);
    return ok;
}

static double g_speedAcc = 0.0;   // R1218: 倍速累加器

// R1857: Android 13+ (API 33+) ADPF 性能提示会话（动态 dlopen，低版本零开销零依赖，防止 120Hz 被调度器降频到小核）
struct AdpfSession {
    struct Mgr;
    struct Ses;
    using FnGetMgr = Mgr* (*)();
    using FnCreate = Ses* (*)(Mgr*, const int32_t*, size_t, int64_t);
    using FnUpdate = int (*)(Ses*, int64_t);
    using FnReport = int (*)(Ses*, int64_t);
    using FnClose  = void (*)(Ses*);

    void*    lib = nullptr;
    Ses*     ses = nullptr;
    FnUpdate fnUpdate = nullptr;
    FnReport fnReport = nullptr;
    FnClose  fnClose  = nullptr;
    int64_t  curTargetNs = 0;

    void Start(int64_t targetNs)
    {
        setpriority(PRIO_PROCESS, 0, -8);
        lib = dlopen("libandroid.so", RTLD_NOW);
        if (!lib) return;
        auto fnGetMgr = reinterpret_cast<FnGetMgr>(dlsym(lib, "APerformanceHint_getManager"));
        auto fnCreate = reinterpret_cast<FnCreate>(dlsym(lib, "APerformanceHint_createSession"));
        fnUpdate = reinterpret_cast<FnUpdate>(dlsym(lib, "APerformanceHint_updateTargetWorkDuration"));
        fnReport = reinterpret_cast<FnReport>(dlsym(lib, "APerformanceHint_reportActualWorkDuration"));
        fnClose  = reinterpret_cast<FnClose>(dlsym(lib, "APerformanceHint_closeSession"));
        if (!fnGetMgr || !fnCreate || !fnUpdate || !fnReport || !fnClose) return;
        Mgr* mgr = fnGetMgr();
        if (!mgr) return;
        const int32_t tid = (int32_t)gettid();
        ses = fnCreate(mgr, &tid, 1, targetNs);
        if (ses) {
            curTargetNs = targetNs;
            LOGI("ADPF 性能提示会话已启用: tid=%d target=%.2fms", tid, targetNs / 1e6);
        }
    }

    void SetTarget(int64_t targetNs)
    {
        if (ses && fnUpdate && targetNs != curTargetNs) {
            if (fnUpdate(ses, targetNs) == 0) curTargetNs = targetNs;
        }
    }

    void Report(int64_t actualNs)
    {
        if (ses && fnReport && actualNs > 0) {
            fnReport(ses, actualNs);
        }
    }

    ~AdpfSession()
    {
        if (ses && fnClose) fnClose(ses);
        if (lib) dlclose(lib);
    }
};

void RenderLoop()
{
    using clock = std::chrono::steady_clock;
    AdpfSession adpf;
    adpf.Start(7500000LL);
    yandroid::FramePacer pacer;
    yandroid::FrameSkipper skipper;
    bool lastFrameLate = false;
    ygl::GlRenderer gl;
    std::vector<int16_t> audioTmp(2048 * 2);
    std::vector<uint16_t> smoothReady[2];
    std::vector<uint16_t> smoothMid[2];
    int readyW[2] = {0, 0}, readyH[2] = {0, 0};
    int readyScrCnt = 0;
    bool readyHasS1 = false;
    bool smoothHasReady = false;
    bool smoothHalf = false;
    bool prevSmoothMode = false;
    auto lastReport = clock::now();
    long long accFrames = 0, accPresent = 0, accPpuMid = 0, accSub1Px = 0;
    long long accSim = 0, accBlit = 0;
    long long accMax = 0;
    bool wasPaused = false;
    while (g_running) {
        // R1268: 后台时**不推进帧**，但线程与核心状态全部保留
        if (g_paused.load()) {
            pacer.Reset();
            skipper.Reset();
            lastFrameLate = false;
            wasPaused = true;
            smoothHalf = false;
            smoothHasReady = false;
            prevSmoothMode = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(16));
            continue;
        }
        if (wasPaused) {
            wasPaused = false;
            lastReport = clock::now();
            accFrames = accPresent = accPpuMid = accSub1Px = 0;
            accSim = accBlit = 0;
            accMax = 0;
            smoothHalf = false;
            smoothHasReady = false;
            prevSmoothMode = false;
        }

        // R1809: 若耳机插拔/蓝牙切换触发 AAudio 断线，在模拟线程安全无感重连
        if (g_aaudio.NeedsRestart()) {
            int srRe = 48000;
            {
                std::lock_guard<std::mutex> lk(g_coreMtx);
                srRe = yeng::SampleRate();
            }
            if (srRe > 0) {
                g_aaudio.Start(srRe, g_aaudioVol.load(), g_aaudioMuted.load());
            }
        }

        // R1218 / R1857: 1x 真 120Hz 硬件 PPU 插帧 + 快进倍速稳锁 60Hz 呈递
        //   · 1x + smooth120：120Hz（8333us）平衡双拍，单调输出 Frame(N-1) -> Mid(N-1,N) -> Frame(N)，
        //     保持 1.0x 原速逻辑与原调音频，同时达成真 120.0 FPS 清晰呈递。
        //   · 0.25x..4x / 按住快进：稳定 60Hz（16683us）呈递，每拍用 RunFramesPresent(n) 仅渲染末帧。
        const unsigned hdStamp = hdHistory.epoch.load();
        const auto previousPresent = accPresent;
        hdUploadUs = hdBytes = 0;
        const int rawSpdMilli = g_speedMilli.load();
        const bool fastHoldNow = g_fastHold.load();
        bool smooth120Active = (!fastHoldNow && rawSpdMilli == 1000 && g_smooth120.load());
        // R1911: 2x 及以上高清 NDS 均已禁用半帧插值，统一回归 60Hz 呈递，消除 2x/3x 无效双拍重复上传；
        // 保留用户的开关，切回 1x 或切到其他核心时自动恢复。
        if (smooth120Active && yeng::GetNdsHdScale() >= 2) {
            std::lock_guard<std::mutex> lk(g_coreMtx);
            if (yeng::ScreenCount() == 2) smooth120Active = false;
        }
        if (smooth120Active != prevSmoothMode) {
            prevSmoothMode = smooth120Active;
            pacer.Reset();
            smoothHalf = false;
            smoothHasReady = false;
            std::lock_guard<std::mutex> lk(g_coreMtx);
            yeng::SetSmoothInterpEnabled(smooth120Active);
        }
        const int64_t beatUs = smooth120Active ? 8333 : 16683;
        adpf.SetTarget(smooth120Active ? 7500000LL : 15500000LL);

        int n = 0;
        long long _simUs = 0;
        long long _blitUs = 0;

        if (smooth120Active) {
            if (!smoothHalf) {
                // 偶拍：先立即呈递已就绪的上一帧 Frame(N-1)（落入 VSync #0），再跑 1 逻辑帧产出 Frame(N)
                const bool wasReady = smoothHasReady;
                if (wasReady && !smoothReady[0].empty()) {
                    const auto _b0 = clock::now();
                    bool okBlit = false;
                    BlitFrame(gl,
                              smoothReady[0].data(), readyW[0], readyH[0],
                              (readyHasS1 && !smoothReady[1].empty()) ? smoothReady[1].data() : nullptr,
                              readyW[1], readyH[1], readyScrCnt, readyHasS1, &okBlit);
                    if (okBlit) accPresent++;
                    _blitUs += std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - _b0).count();
                }

                n = 1;
                const auto _s0 = clock::now();
                int audioGot = 0;
                int audioSr = 0;
                const bool useAAudio = g_aaudio.IsRunning();
                uint32_t rawKeys = (uint32_t)g_keys.load();
                bool effTouchDown = (g_touching.load() != 0);
                int effTouchX = g_touchX.load();
                int effTouchY = g_touchY.load();
                {
                    std::lock_guard<std::mutex> ilk(g_inputMtx);
                    if (g_keyLatchLeft > 0) {
                        rawKeys |= (uint32_t)g_keyLatchMask;
                        g_keyLatchLeft -= 1;
                        if (g_keyLatchLeft <= 0) { g_keyLatchLeft = 0; g_keyLatchMask = 0; }
                    }
                    if (effTouchDown) {
                        if (g_touchLatchLeft > 0) g_touchLatchLeft -= 1;
                    } else if (g_touchLatchLeft > 0) {
                        effTouchDown = true;
                        effTouchX = g_touchLatchX;
                        effTouchY = g_touchLatchY;
                        g_touchLatchLeft -= 1;
                    }
                }
                {
                    std::lock_guard<std::mutex> lk(g_coreMtx);
                    g_fbPrev[0].swap(smoothReady[0]);
                    g_fbPrev[1].swap(smoothReady[1]);
                    const uint32_t effKeys = yandroid::ApplyTurboKeysEx(
                        rawKeys,
                        (uint32_t)g_turboMask.load(),
                        (uint32_t)g_turboToggleMask.load(),
                        g_turboFrame,
                        g_turboHalfPeriod.load());
                    yeng::SetKeys(effKeys, 0);
                    if (effTouchDown) yeng::SetTouch(true, effTouchX, effTouchY);
                    else yeng::SetTouch(false, 0, 0);
                    yeng::RunFrames(n);
                    g_turboFrame += 1;
                    g_batteryTick += 1;
                    if (g_batteryTick >= 300 && !g_batteryPath.empty()) {
                        g_batteryTick = 0;
                        FlushBatteryLocked("periodic", false);
                    }
                    if (useAAudio) {
                        audioSr = yeng::SampleRate();
                        audioGot = yeng::PopAudio(audioTmp.data(), 2048);
                    }
                    readyScrCnt = yeng::ScreenCount();
                    int w0 = 0, h0 = 0, w1 = 0, h1 = 0;
                    const uint16_t* s0 = yeng::Screen(0, w0, h0);
                    if (s0 && w0 > 0 && h0 > 0) {
                        const size_t n0 = (size_t)w0 * (size_t)h0;
                        smoothReady[0].resize(n0);
                        std::memcpy(smoothReady[0].data(), s0, n0 * sizeof(uint16_t));
                        readyW[0] = w0; readyH[0] = h0;
                        smoothHasReady = true;
                    } else {
                        smoothHasReady = false;
                    }
                    readyHasS1 = false;
                    if (readyScrCnt > 1) {
                        const uint16_t* s1 = yeng::Screen(1, w1, h1);
                        if (s1 && w1 > 0 && h1 > 0) {
                            const size_t n1 = (size_t)w1 * (size_t)h1;
                            smoothReady[1].resize(n1);
                            std::memcpy(smoothReady[1].data(), s1, n1 * sizeof(uint16_t));
                            readyW[1] = w1; readyH[1] = h1;
                            readyHasS1 = true;
                        }
                    }
                }
                if (useAAudio && audioGot > 0 && audioSr > 0) {
                    g_aaudio.PushCoreAudio(audioTmp.data(), audioGot, audioSr);
                }
                _simUs = std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - _s0).count();
                if (!wasReady && smoothHasReady && !smoothReady[0].empty()) {
                    const auto _b0 = clock::now();
                    bool okBlit = false;
                    BlitFrame(gl,
                              smoothReady[0].data(), readyW[0], readyH[0],
                              (readyHasS1 && !smoothReady[1].empty()) ? smoothReady[1].data() : nullptr,
                              readyW[1], readyH[1], readyScrCnt, readyHasS1, &okBlit);
                    if (okBlit) accPresent++;
                    _blitUs += std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - _b0).count();
                }
                smoothHalf = true;
            } else {
                // 奇拍（+8.33ms）：硬件 2D PPU 光栅化精确中点帧 Mid(N-1, N)（落入 VSync #1，零逻辑推进）
                n = 0;
                if (smoothHasReady && !smoothReady[0].empty()) {
                    const auto _s0 = clock::now();
                    int mode = 0;
                    int mw0 = 0, mh0 = 0, mw1 = 0, mh1 = 0;
                    {
                        std::lock_guard<std::mutex> lk(g_coreMtx);
                        mode = yeng::RenderSmoothHalfFrame(smoothMid[0], mw0, mh0, smoothMid[1], mw1, mh1);
                    }
                    bool shouldBlit = false;
                    const uint16_t* p0 = smoothReady[0].data();
                    const uint16_t* p1 = (readyHasS1 && !smoothReady[1].empty()) ? smoothReady[1].data() : nullptr;
                    if (mode == 1 && mw0 == readyW[0] && mh0 == readyH[0] && !smoothMid[0].empty()) {
                        p0 = smoothMid[0].data();
                        if (readyHasS1 && mw1 == readyW[1] && mh1 == readyH[1] && !smoothMid[1].empty()) {
                            p1 = smoothMid[1].data();
                        }
                        accPpuMid++;
                        shouldBlit = true;
                    } else if (mode == 2 && g_fbPrev[0].size() == smoothReady[0].size()) {
                        BlendRgb565Sub1Px(g_fbPrev[0], smoothReady[0], g_fbBlend[0]);
                        p0 = g_fbBlend[0].data();
                        if (readyHasS1 && g_fbPrev[1].size() == smoothReady[1].size()) {
                            BlendRgb565Sub1Px(g_fbPrev[1], smoothReady[1], g_fbBlend[1]);
                            p1 = g_fbBlend[1].data();
                        }
                        accSub1Px++;
                        shouldBlit = true;
                    }
                    _simUs = std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - _s0).count();
                    // mode == 0（静态画面或不支持 120Hz PPU 插值的核心）直接跳过奇拍重复上传与绘制
                    if (shouldBlit) {
                        const auto _b0 = clock::now();
                        bool okBlit = false;
                        BlitFrame(gl, p0, readyW[0], readyH[0], p1, readyW[1], readyH[1], readyScrCnt, readyHasS1, &okBlit);
                        if (okBlit) accPresent++;
                        _blitUs = std::chrono::duration_cast<std::chrono::microseconds>(clock::now() - _b0).count();
                    }
                }
                smoothHalf = false;
            }
        } else {
            double spd = (double)rawSpdMilli / 1000.0;
            if (fastHoldNow) spd *= 4.0;
            if (spd < 0.05) spd = 0.05;
            if (spd > 16.0) spd = 16.0;
            g_speedAcc += spd;
            n = (int)g_speedAcc;
            g_speedAcc -= n;
            if (n > 8) n = 8;

            // R1272: 三段计时（模拟 / 呈现 / 总拍）
            const auto _t0 = clock::now();
            int audioGot = 0;
            int audioSr = 0;
            const bool useAAudio = g_aaudio.IsRunning();
            uint32_t rawKeys = (uint32_t)g_keys.load();
            bool effTouchDown = (g_touching.load() != 0);
            int effTouchX = g_touchX.load();
            int effTouchY = g_touchY.load();
            {
                std::lock_guard<std::mutex> ilk(g_inputMtx);
                if (g_keyLatchLeft > 0) {
                    rawKeys |= (uint32_t)g_keyLatchMask;
                    if (n > 0) {
                        g_keyLatchLeft -= n;
                        if (g_keyLatchLeft <= 0) {
                            g_keyLatchLeft = 0;
                            g_keyLatchMask = 0;
                        }
                    }
                }
                if (effTouchDown) {
                    if (n > 0 && g_touchLatchLeft > 0) {
                        g_touchLatchLeft -= n;
                        if (g_touchLatchLeft < 0) g_touchLatchLeft = 0;
                    }
                } else if (g_touchLatchLeft > 0) {
                    effTouchDown = true;
                    effTouchX = g_touchLatchX;
                    effTouchY = g_touchLatchY;
                    if (n > 0) {
                        g_touchLatchLeft -= n;
                        if (g_touchLatchLeft < 0) g_touchLatchLeft = 0;
                    }
                }
            }
            {
                std::lock_guard<std::mutex> lk(g_coreMtx);
                const uint32_t effKeys = yandroid::ApplyTurboKeysEx(
                    rawKeys,
                    (uint32_t)g_turboMask.load(),
                    (uint32_t)g_turboToggleMask.load(),
                    g_turboFrame,
                    g_turboHalfPeriod.load());
                yeng::SetKeys(effKeys, 0);
                if (effTouchDown) {
                    yeng::SetTouch(true, effTouchX, effTouchY);
                } else {
                    yeng::SetTouch(false, 0, 0);
                }
                if (n > 0) {
                    yeng::RunFramesPresent(n);
                    g_turboFrame += (uint64_t)n;
                    g_batteryTick += n;
                    if (g_batteryTick >= 300 && !g_batteryPath.empty()) {
                        g_batteryTick = 0;
                        FlushBatteryLocked("periodic", false);
                    }
                }
                if (useAAudio) {
                    audioSr = yeng::SampleRate();
                    audioGot = yeng::PopAudio(audioTmp.data(), 2048);
                }
            }
            if (useAAudio && audioGot > 0 && audioSr > 0) {
                g_aaudio.PushCoreAudio(audioTmp.data(), audioGot, audioSr);
            }
            const auto _t1 = clock::now();
            if (skipper.ShouldPresent(g_frameSkipMode.load(), lastFrameLate)) {
                if (BlitCurrentFrame(gl)) accPresent++;
            }
            const auto _t2 = clock::now();
            _simUs = std::chrono::duration_cast<std::chrono::microseconds>(_t1 - _t0).count();
            _blitUs = std::chrono::duration_cast<std::chrono::microseconds>(_t2 - _t1).count();
        }

        if (n == 1 && !smooth120Active && !fastHoldNow && rawSpdMilli == 1000 && accPresent > previousPresent)
            hdHistory.push(hdStamp, _simUs, _blitUs);
        const long long _totUs = _simUs + _blitUs;
        adpf.Report(_totUs * 1000LL);
        g_perfFrames.fetch_add(n > 0 ? n : 0);
        g_hudTotalFrames.fetch_add(n > 0 ? n : 0);
        g_perfSimUs.fetch_add(_simUs);
        g_perfBlitUs.fetch_add(_blitUs);
        g_perfTotalUs.fetch_add(_totUs);
        long long _cur = g_perfMaxUs.load();
        while (_totUs > _cur && !g_perfMaxUs.compare_exchange_weak(_cur, _totUs)) { }

        // R1803 / R1857: 防死亡螺旋帧节拍（1x 硬件插帧 120Hz=8333us，常规/倍速稳锁 60Hz=16683us）
        const yandroid::PacerStep ps = pacer.Advance(NowMonoUs(), beatUs, 50000);
        lastFrameLate = ps.late;
        if (ps.late) g_perfLate.fetch_add(1);

        // R1335 / R1805 / R1854 / R1857: 每秒汇总（同时汇报真实呈递 FPS、核心逻辑 FPS 与硬件 PPU 插帧命中数）
        {
            accFrames += (n > 0 ? n : 0);
            accSim += _simUs;
            accBlit += _blitUs;
            if (_totUs > accMax) accMax = _totUs;
            const auto now2 = clock::now();
            const double elapsed = std::chrono::duration<double>(now2 - lastReport).count();
            if (elapsed >= 1.0) {
                const double logicFps = accFrames / elapsed;
                const double presentFps = accPresent / elapsed;
                const long long bpN = accPresent > 0 ? accPresent : (accFrames > 0 ? accFrames : 1);
                LOGI("性能[%s]: FPS=%.1f 呈递=%.1f 逻辑=%.1f PPU插帧=%lld 子像素=%lld 模拟=%.1fms 呈现=%.1fms 最大=%.1fms 拍数=%lld"
                     " | 呈现细分 up/lock=%.2fms 清=%.2fms 绘=%.2fms swap/post=%.2fms",
                     g_gpuActive.load() ? "GLES-GPU" : "CPU-SW",
                     smooth120Active ? presentFps : logicFps,
                     presentFps, logicFps, accPpuMid, accSub1Px,
                     accFrames > 0 ? accSim / 1000.0 / accFrames : 0.0,
                     accPresent > 0 ? accBlit / 1000.0 / accPresent : 0.0,
                     accMax / 1000.0, accPresent,
                     g_bpLockUs.exchange(0) / 1000.0 / bpN,
                     g_bpClearUs.exchange(0) / 1000.0 / bpN,
                     g_bpDrawUs.exchange(0) / 1000.0 / bpN,
                     g_bpPostUs.exchange(0) / 1000.0 / bpN);
                lastReport = now2;
                accFrames = accPresent = accPpuMid = accSub1Px = 0;
                accSim = accBlit = 0;
                accMax = 0;
            }
        }

        if (ps.sleepUs > 0) {
            SleepPreciseUs(ps.sleepUs);
        }
    }
    gl.Shutdown();
    g_gpuActive.store(false);
}

}  // namespace

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetSurface(JNIEnv* env, jclass, jobject surface, jint w, jint h)
{
    ANativeWindow* nw = surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
    ANativeWindow* old = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_winMtx);
        old = g_window;
        g_window = nw;
        g_surfaceGen.fetch_add(1);
    }
    if (old) ANativeWindow_release(old);
    if (nw) LOGI("surface %dx%d (gen=%llu)", (int)w, (int)h, (unsigned long long)g_surfaceGen.load());
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeReleaseSurface(JNIEnv*, jclass)
{
    ANativeWindow* old = nullptr;
    {
        std::lock_guard<std::mutex> lk(g_winMtx);
        old = g_window;
        g_window = nullptr;
        g_surfaceGen.fetch_add(1);
    }
    if (old) ANativeWindow_release(old);
}

// R1805: OpenGL ES GPU 着色器模式控制与后端查询
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetShader(JNIEnv*, jclass, jint mode)
{
    const int m = yandroid::ClampShaderMode((int)mode);
    g_shaderMode.store(m);
    LOGI("shader -> %d (%s)", m, yandroid::ShaderModeName(m));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeGpuActive(JNIEnv*, jclass)
{
    return g_gpuActive.load() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeStart(JNIEnv* env, jclass, jstring romPath)
{
    const char* p = romPath ? env->GetStringUTFChars(romPath, nullptr) : nullptr;
    const std::string path = p ? p : "";
    if (p) env->ReleaseStringUTFChars(romPath, p);
    if (path.empty()) {
        std::lock_guard<std::mutex> elk(g_errMtx);
        g_lastError = "ROM 路径为空";
        LOGE("空路径");
        return;
    }

    // R1803 / R1812: 切游戏前先停线程并原子刷盘旧游戏的电池 .sav，彻底消灭重复启动崩溃与丢档
    StopThreadLocked();
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        ++g_hdRomSession;
        hdHistory.reset();
        ndshd::LoadPack("");
        if (!g_batteryPath.empty()) {
            FlushBatteryLocked("switch", false);
        }
        g_batteryPath.clear();
        g_batteryTick = 0;
    }
    {
        std::lock_guard<std::mutex> slk(g_saveMtx);
        g_saveCache.Invalidate();
    }

    std::string err;
    std::string resolvedPath;
    std::string resolvedCore;
    std::vector<std::string> m3uDiscs;
    {
        std::string lowP = path;
        for (char& ch : lowP) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (lowP.size() >= 4u && lowP.compare(lowP.size() - 4u, 4u, ".m3u") == 0) {
            std::string m3uErr;
            yandroid::ParseM3uPlaylist(path.c_str(), m3uDiscs, m3uErr);
        }
    }
    if (!yandroid::ResolveRomPath(path, g_stateDir, resolvedPath, resolvedCore, err)) {
        {
            std::lock_guard<std::mutex> elk(g_errMtx);
            g_lastError = err.empty() ? "ZIP/ROM 路径解析失败" : err;
        }
        LOGE("路径解析失败: %s", err.c_str());
        return;
    }

    int rc = 0;
    std::string loadedCore;
    int screenCnt = 0;
    bool battLoaded = false;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        rc = yeng::Load(resolvedCore, resolvedPath, err);
        if (rc == 0) {
            const bool lcdOn = g_lcdColor.load();
            yeng::SetGbaColorCorrection(lcdOn);
            yeng::SetGbColorCorrection(lcdOn);
            yeng::SetPsxGpuScale(g_psxScale.load());
            yeng::SetVbPaletteMode(g_vbPalette.load());
            if (!m3uDiscs.empty()) yeng::SetDiscPlaylist(m3uDiscs, 0);
            loadedCore = yeng::CoreName();
            screenCnt = yeng::ScreenCount();
            if (g_stateDir[0] != 0 && yeng::HasBattery()) {
                g_batteryPath = yandroid::BatterySavePath(g_stateDir, loadedCore, path);
                g_batteryTick = 0;
                battLoaded = yeng::LoadBatteryFile(g_batteryPath);
            }
        }
    }
    if (rc != 0) {
        {
            std::lock_guard<std::mutex> elk(g_errMtx);
            g_lastError = err.empty() ? "装载失败" : err;
        }
        LOGE("装载失败(%d, 核=%s): %s", rc, resolvedCore.c_str(), err.c_str());
        return;
    }
    {
        std::lock_guard<std::mutex> elk(g_errMtx);
        g_lastError.clear();
    }
    g_speedAcc = 0.0;
    g_fastHold.store(false);
    g_paused.store(false);
    g_keys.store(0);
    g_touching.store(0);
    g_perfFrames.store(0);
    g_perfSimUs.store(0);
    g_perfBlitUs.store(0);
    g_perfTotalUs.store(0);
    g_perfLate.store(0);
    g_perfMaxUs.store(0);
    g_perfWindowStartUs.store(NowMonoUs());
    g_hudTotalFrames.store(0);
    g_hudPresentFrames.store(0);
    g_hudSessionGen.fetch_add(1);
    {
        std::lock_guard<std::mutex> ilk(g_inputMtx);
        g_keyLatchMask = 0;
        g_keyLatchLeft = 0;
        g_touchLatchLeft = 0;
    }
    LOGI("已装载 %s（实际=%s，核 %s，屏数 %d，电池=%s）",
         path.c_str(), resolvedPath.c_str(), loadedCore.c_str(), screenCnt,
         battLoaded ? "已载入" : (g_batteryPath.empty() ? "无" : "新建"));

    g_running.store(true);
    g_thread = std::thread(RenderLoop);
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeLastError(JNIEnv* env, jclass)
{
    std::lock_guard<std::mutex> elk(g_errMtx);
    return env->NewStringUTF(g_lastError.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeSanitizeImportName(JNIEnv* env, jclass, jstring rawName)
{
    std::string in;
    if (rawName) {
        const char* s = env->GetStringUTFChars(rawName, nullptr);
        if (s) {
            in.assign(s);
            env->ReleaseStringUTFChars(rawName, s);
        }
    }
    const std::string out = yandroid::SanitizeImportRomName(in);
    return env->NewStringUTF(out.c_str());
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeDiagnoseError(JNIEnv* env, jclass, jstring rawErr, jstring romPath)
{
    std::string err, path;
    if (rawErr) {
        const char* s = env->GetStringUTFChars(rawErr, nullptr);
        if (s) { err.assign(s); env->ReleaseStringUTFChars(rawErr, s); }
    }
    if (romPath) {
        const char* s = env->GetStringUTFChars(romPath, nullptr);
        if (s) { path.assign(s); env->ReleaseStringUTFChars(romPath, s); }
    }
    const yandroid::LoadDiagnosis diag = yandroid::DiagnoseLoadError(err, path);
    jclass strCls = env->FindClass("java/lang/String");
    if (!strCls) return nullptr;
    jobjectArray arr = env->NewObjectArray(4, strCls, nullptr);
    if (!arr) return nullptr;
    env->SetObjectArrayElement(arr, 0, env->NewStringUTF(diag.code.c_str()));
    env->SetObjectArrayElement(arr, 1, env->NewStringUTF(diag.title.c_str()));
    env->SetObjectArrayElement(arr, 2, env->NewStringUTF(diag.detail.c_str()));
    env->SetObjectArrayElement(arr, 3, env->NewStringUTF(diag.hint.c_str()));
    return arr;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeStop(JNIEnv*, jclass)
{
    g_aaudio.Stop();
    StopThreadLocked();
    {
        std::lock_guard<std::mutex> slk(g_saveMtx);
        g_saveCache.Invalidate();
    }
    std::lock_guard<std::mutex> lk(g_coreMtx);
    if (!g_batteryPath.empty()) {
        FlushBatteryLocked("stop", false);
        g_batteryPath.clear();
    }
    ++g_hdRomSession;
    hdHistory.reset();
    ndshd::LoadPack("");
    yeng::Unload();
}

// R1268 / R1812: 后台暂停/恢复 —— 切后台立即原子刷盘电池 .sav，防系统强杀丢档
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetPaused(JNIEnv*, jclass, jboolean on)
{
    const bool p = (on == JNI_TRUE);
    const bool prevPaused = g_paused.exchange(p);
    if (prevPaused != p) {
        g_hudSessionGen.fetch_add(1);
        if (!p) g_perfWindowStartUs.store(NowMonoUs());
    }
    if (p) {
        g_aaudio.Flush();
        std::lock_guard<std::mutex> lk(g_coreMtx);
        if (!g_batteryPath.empty()) {
            FlushBatteryLocked("pause", false);
        }
    }
    LOGI("paused -> %d", (int)p);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeFlushBattery(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return FlushBatteryLocked("manual", true) == yeng::SAVE_OK ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeFlushBatteryStatus(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)FlushBatteryLocked("manual-status", true);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetKeys(JNIEnv*, jclass, jint mask)
{
    std::lock_guard<std::mutex> ilk(g_inputMtx);
    const int prev = g_keys.exchange((int)mask);
    const int rising = ((int)mask) & ~prev;
    if (rising != 0) {
        g_keyLatchMask |= rising;
        g_keyLatchLeft = 2;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetTurbo(JNIEnv*, jclass, jint mask, jint halfPeriod)
{
    g_turboMask.store(mask);
    int hp = (int)halfPeriod;
    if (hp < 1) hp = 1;
    if (hp > 15) hp = 15;
    g_turboHalfPeriod.store(hp);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeSendKeyChar(JNIEnv*, jclass, jint ascii, jboolean down)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::SendAsciiKey((uint8_t)(ascii & 0xFF), down == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetLayout(JNIEnv*, jclass, jint mode)
{
    g_layout.store(mode);
    LOGI("layout -> %d", (int)mode);
}

// R1810: 可视化自由屏幕布局编辑接口（位置/相对推荐倍率/上下屏交换 + 真实屏幕像素矩形回读）
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetScreenCustom(JNIEnv*, jclass, jint idx,
                                               jboolean enabled, jfloat cx, jfloat cy, jfloat scale)
{
    if (idx < 0 || idx > 1) return;
    std::lock_guard<std::mutex> glk(g_geomMtx);
    g_screenCfg.slot[idx].enabled = (enabled == JNI_TRUE);
    g_screenCfg.slot[idx].cx = (float)cx;
    g_screenCfg.slot[idx].cy = (float)cy;
    g_screenCfg.slot[idx].scale = (float)scale;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetSwapScreens(JNIEnv*, jclass, jboolean swap)
{
    std::lock_guard<std::mutex> glk(g_geomMtx);
    g_screenCfg.swapScreens = (swap == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeGetScreenRects(JNIEnv* env, jclass, jintArray out)
{
    if (!out || env->GetArrayLength(out) < 10) return;
    yandroid::LayoutResult lay;
    {
        std::lock_guard<std::mutex> glk(g_geomMtx);
        lay = g_layoutRes;
    }
    jint v[10] = {
        lay.geom[0].visible ? 1 : 0, lay.geom[0].x, lay.geom[0].y, lay.geom[0].w, lay.geom[0].h,
        lay.geom[1].visible ? 1 : 0, lay.geom[1].x, lay.geom[1].y, lay.geom[1].w, lay.geom[1].h
    };
    env->SetIntArrayRegion(out, 0, 10, v);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetStateDir(JNIEnv* env, jclass, jstring dir)
{
    if (!dir) { g_stateDir[0] = 0; return; }
    const char* s = env->GetStringUTFChars(dir, nullptr);
    if (s) {
        size_t n = std::strlen(s);
        if (n >= sizeof(g_stateDir)) n = sizeof(g_stateDir) - 1;
        std::memcpy(g_stateDir, s, n);
        g_stateDir[n] = 0;
        env->ReleaseStringUTFChars(dir, s);
        {
            std::lock_guard<std::mutex> lk(g_coreMtx);
            yeng::SetBiosDir(std::string(g_stateDir) + "/bios");
        }
        LOGI("存档目录 = %s (BIOS=%s/bios)", g_stateDir, g_stateDir);
    }
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetPadScale(JNIEnv*, jclass, jfloat k)
{
    if (k < 0.6f) k = 0.6f;
    if (k > 1.6f) k = 1.6f;
    g_padScale.store(k);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetTouchCalib(JNIEnv*, jclass, jint ofsX, jint ofsY, jfloat scX, jfloat scY)
{
    g_touchOfsX.store(ofsX);
    g_touchOfsY.store(ofsY);
    g_touchScaleX.store(scX > 0.1f ? scX : 1.f);
    g_touchScaleY.store(scY > 0.1f ? scY : 1.f);
    LOGI("touch calib ofs=%d,%d scale=%.2f,%.2f", (int)ofsX, (int)ofsY, (double)scX, (double)scY);
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeScreenCount(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::ScreenCount();
}

// ===== R1216 / R1803: 存档槽（先问大小 + 单次序列化缓存，避免 5MB 状态存两遍）=====
extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeSaveSize(JNIEnv*, jclass)
{
    std::string out;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        if (!yeng::SaveState(out)) return -1;
    }
    const jint sz = (jint)out.size();
    {
        std::lock_guard<std::mutex> slk(g_saveMtx);
        g_saveCache.Store(std::move(out), NowMonoMs());
    }
    return sz;
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeSaveState(JNIEnv* env, jclass, jbyteArray buf)
{
    if (!buf) return -1;
    std::string out;
    bool hit = false;
    {
        std::lock_guard<std::mutex> slk(g_saveMtx);
        hit = g_saveCache.Take(out, NowMonoMs(), 3000);
    }
    if (!hit) {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        if (!yeng::SaveState(out)) return -1;
    }
    const jsize cap = env->GetArrayLength(buf);
    if ((jsize)out.size() > cap) return -1;          // Java 侧分配不足，拒绝写越界
    env->SetByteArrayRegion(buf, 0, (jsize)out.size(),
                            reinterpret_cast<const jbyte*>(out.data()));
    return (jint)out.size();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeLoadState(JNIEnv* env, jclass, jbyteArray buf)
{
    if (!buf) return JNI_FALSE;
    const jsize n = env->GetArrayLength(buf);
    if (n <= 0) return JNI_FALSE;
    std::string in;
    in.resize((size_t)n);
    env->GetByteArrayRegion(buf, 0, n, reinterpret_cast<jbyte*>(&in[0]));
    {
        std::lock_guard<std::mutex> slk(g_saveMtx);
        g_saveCache.Invalidate();
    }
    std::lock_guard<std::mutex> lk(g_coreMtx);
    const bool ok = yeng::LoadState(in);
    if (ok) {
        g_hudSessionGen.fetch_add(1);
    }
    return ok ? JNI_TRUE : JNI_FALSE;
}

// 缩略图：把上屏按最近邻采样到 tw x th 的 RGB565
extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeGrabThumb(JNIEnv* env, jclass, jshortArray dst, jint tw, jint th)
{
    if (!dst || tw <= 0 || th <= 0) return JNI_FALSE;
    if (env->GetArrayLength(dst) < tw * th) return JNI_FALSE;
    int w = 0, h = 0;
    std::vector<uint16_t> snap;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        const uint16_t* src = yeng::Screen(0, w, h);
        if (!src || w <= 0 || h <= 0) return JNI_FALSE;
        snap.assign(src, src + (size_t)w * (size_t)h);
    }
    jshort* out = env->GetShortArrayElements(dst, nullptr);
    if (!out) return JNI_FALSE;
    for (int y = 0; y < th; y++) {
        const int sy = (int)((long long)y * h / th);
        const uint16_t* row = snap.data() + (size_t)sy * (size_t)w;
        for (int x = 0; x < tw; x++) {
            const int sx = (int)((long long)x * w / tw);
            out[(size_t)y * (size_t)tw + (size_t)x] = (jshort)row[sx];
        }
    }
    env->ReleaseShortArrayElements(dst, out, 0);
    return JNI_TRUE;
}

// ===== R1221: 游戏库 =====
extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeCoreName(JNIEnv* env, jclass)
{
    std::string nm;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        const char* c = yeng::CoreName();
        nm = c ? c : "";
    }
    return env->NewStringUTF(nm.c_str());
}

// ===== R1219: 截图 / 录屏 =====
extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeScreenSize(JNIEnv*, jclass, jint which)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    int w = 0, h = 0;
    if (!yeng::Screen((int)which, w, h) || w <= 0 || h <= 0) return 0;
    if (w > 0xFFFF || h > 0xFFFF) return 0;
    return ((jint)w << 16) | (jint)h;
}

// R1232 / R1803: 抓一屏并转成 NV12（复用 g_nv12Scratch 消除每帧堆分配）
extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeGrabNv12(JNIEnv* env, jclass, jint which,
                                        jbyteArray dst, jint tw, jint th)
{
    if (!dst || tw <= 0 || th <= 0) return 0;
    const int we = tw & ~1, he = th & ~1;
    if (we <= 0 || he <= 0) return 0;
    const jsize need = (jsize)((size_t)we * (size_t)he * 3 / 2);
    if (env->GetArrayLength(dst) < need) return 0;

    std::lock_guard<std::mutex> nlk(g_nv12Mtx);
    g_nv12Scratch.resize((size_t)we * (size_t)he);
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        int w = 0, h = 0;
        const uint16_t* src = yeng::Screen((int)which, w, h);
        if (!src || w <= 0 || h <= 0) return 0;
        for (int y = 0; y < he; y++) {
            const int sy = (int)((long long)y * h / he);
            const uint16_t* row = src + (size_t)sy * (size_t)w;
            uint16_t* dstRow = g_nv12Scratch.data() + (size_t)y * (size_t)we;
            for (int x = 0; x < we; x++) {
                dstRow[x] = row[(size_t)x * (size_t)w / (size_t)we];
            }
        }
    }
    jbyte* out = env->GetByteArrayElements(dst, nullptr);
    if (!out) return 0;
    yuv::Rgb565ToNv12(g_nv12Scratch.data(), we, he, reinterpret_cast<uint8_t*>(out), we);
    env->ReleaseByteArrayElements(dst, out, 0);
    return (jint)need;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeGrabPixels(JNIEnv* env, jclass, jint which,
                                          jshortArray dst, jint tw, jint th)
{
    if (!dst || tw <= 0 || th <= 0) return JNI_FALSE;
    if (env->GetArrayLength(dst) < tw * th) return JNI_FALSE;
    int w = 0, h = 0;
    std::vector<uint16_t> snap;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        const uint16_t* src = yeng::Screen((int)which, w, h);
        if (!src || w <= 0 || h <= 0) return JNI_FALSE;
        snap.assign(src, src + (size_t)w * (size_t)h);
    }
    jshort* out = env->GetShortArrayElements(dst, nullptr);
    if (!out) return JNI_FALSE;
    for (int y = 0; y < th; y++) {
        const int sy = (int)((long long)y * h / th);
        const uint16_t* row = snap.data() + (size_t)sy * (size_t)w;
        for (int x = 0; x < tw; x++) {
            out[(size_t)y * (size_t)tw + (size_t)x] = (jshort)row[(size_t)x * (size_t)w / (size_t)tw];
        }
    }
    env->ReleaseShortArrayElements(dst, out, 0);
    return JNI_TRUE;
}

// ===== R1218 / R1857: 倍速与 120Hz 原速平滑补帧 =====
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetSpeed(JNIEnv*, jclass, jint milli)
{
    if (milli < 250) milli = 250;
    if (milli > 4000) milli = 4000;
    g_speedMilli.store((int)milli);
    LOGI("速度 -> %d/1000", (int)milli);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetSmooth120(JNIEnv*, jclass, jboolean on)
{
    g_smooth120.store(on == JNI_TRUE);
    LOGI("120Hz原速平滑补帧 -> %d", on == JNI_TRUE ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetFastHold(JNIEnv*, jclass, jboolean on)
{
    g_fastHold.store(on == JNI_TRUE);
}

// ===== R1217: 金手指（转发核已有列表）=====
extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatCount(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::CheatCount();
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatName(JNIEnv* env, jclass, jint idx)
{
    std::string nm;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        const char* c = yeng::CheatName((int)idx);
        nm = c ? c : "";
    }
    return env->NewStringUTF(nm.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDesc(JNIEnv* env, jclass, jint idx)
{
    std::string ds;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        const char* c = yeng::CheatDesc((int)idx);
        ds = c ? c : "";
    }
    return env->NewStringUTF(ds.c_str());
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatText(JNIEnv* env, jclass, jstring codes)
{
    if (!codes) return 0;
    const char* cs = env->GetStringUTFChars(codes, nullptr);
    std::string in = cs ? cs : "";
    if (cs) env->ReleaseStringUTFChars(codes, cs);

    std::string rep;
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::ApplyCheatText(in, rep);
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeMemAccessible(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::MemAccessible();
}

// R1275: 游戏库 —— 与桌面同一份 library.json
extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeLibLoad(JNIEnv* env, jclass, jstring path)
{
    if (!path) return JNI_FALSE;
    const char* p = env->GetStringUTFChars(path, nullptr);
    std::string sp = p ? p : "";
    if (p) env->ReleaseStringUTFChars(path, p);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::LibraryLoad(sp) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeLibSave(JNIEnv* env, jclass, jstring path)
{
    if (!path) return JNI_FALSE;
    const char* p = env->GetStringUTFChars(path, nullptr);
    std::string sp = p ? p : "";
    if (p) env->ReleaseStringUTFChars(path, p);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::LibrarySave(sp) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeLibCount(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::LibraryCount();
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeLibEntry(JNIEnv* env, jclass, jint idx)
{
    std::string path, title, coreId;
    long long lastPlayed = 0;
    int playCount = 0;
    bool fav = false;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::LibraryEntryAt((int)idx, path, title, coreId, lastPlayed, playCount, fav);
    }
    jclass sc = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray(6, sc, nullptr);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%lld", lastPlayed);
    std::string vals[6] = { path, title, coreId, std::string(buf), std::to_string(playCount), fav ? "1" : "0" };
    for (int i = 0; i < 6; i++) {
        jstring js = env->NewStringUTF(vals[i].c_str());
        env->SetObjectArrayElement(arr, i, js);
        env->DeleteLocalRef(js);
    }
    return arr;
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeLibTouch(JNIEnv* env, jclass, jstring path)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    if (!path) return yeng::LibraryCount();
    const char* p = env->GetStringUTFChars(path, nullptr);
    std::string sp = p ? p : "";
    if (p) env->ReleaseStringUTFChars(path, p);
    const char* pathCore = GameLibrary::CoreIdForPath(sp);
    const char* curCore = (pathCore && pathCore[0]) ? pathCore : yeng::CoreName();
    return (jint)yeng::LibraryUpsert(sp, "", curCore ? curCore : "", 0);
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeLibToggleFav(JNIEnv* env, jclass, jstring path)
{
    if (!path) return -1;
    const char* p = env->GetStringUTFChars(path, nullptr);
    std::string sp = p ? p : "";
    if (p) env->ReleaseStringUTFChars(path, p);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::LibraryToggleFavorite(sp);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeLibRemove(JNIEnv* env, jclass, jstring path)
{
    if (!path) return JNI_FALSE;
    const char* p = env->GetStringUTFChars(path, nullptr);
    std::string sp = p ? p : "";
    if (p) env->ReleaseStringUTFChars(path, p);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::LibraryRemove(sp) ? JNI_TRUE : JNI_FALSE;
}

// R1274: 设置画面缩放（0.5–3.0）
extern "C" JNIEXPORT jfloat JNICALL
Java_ou_zz_hsh_YActivity_nativeSetZoom(JNIEnv*, jclass, jfloat z)
{
    float v = z;
    if (v < 0.5f) v = 0.5f;
    if (v > 3.0f) v = 3.0f;
    g_zoom.store(v);
    return (jfloat)v;
}

// R1272 / R1854: 取性能统计（读后清零；长度 >= 7 时附带实际单调窗口微秒，供性能面板按真实耗时归一化）
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativePerfStats(JNIEnv* env, jclass, jlongArray out)
{
    if (!out) return;
    const jsize len = env->GetArrayLength(out);
    if (len < 6) return;
    const long long nowUs = NowMonoUs();
    const long long prevUs = g_perfWindowStartUs.exchange(nowUs);
    const long long elapsedUs = (prevUs > 0 && nowUs > prevUs) ? (nowUs - prevUs) : 0;
    jlong v[7];
    v[0] = (jlong)g_perfFrames.exchange(0);
    v[1] = (jlong)g_perfSimUs.exchange(0);
    v[2] = (jlong)g_perfBlitUs.exchange(0);
    v[3] = (jlong)g_perfTotalUs.exchange(0);
    v[4] = (jlong)g_perfLate.exchange(0);
    v[5] = (jlong)g_perfMaxUs.exchange(0);
    v[6] = (jlong)elapsedUs;
    env->SetLongArrayRegion(out, 0, len >= 7 ? 7 : 6, v);
}

// R1854 / R1857: HUD 浮字专用非破坏式帧计数快照（out[0]=逻辑帧, out[4]=真实呈递帧，支持长度 4 或 5）
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeHudFpsSnapshot(JNIEnv* env, jclass, jlongArray out)
{
    if (!out) return;
    const jsize len = env->GetArrayLength(out);
    if (len < 4) return;
    jlong v[5];
    v[0] = (jlong)g_hudTotalFrames.load();
    v[1] = (jlong)NowMonoUs();
    v[2] = (jlong)g_hudSessionGen.load();
    v[3] = (g_running.load() && !g_paused.load()) ? 1 : 0;
    v[4] = (jlong)g_hudPresentFrames.load();
    env->SetLongArrayRegion(out, 0, len >= 5 ? 5 : 4, v);
}

// R1271: 安装包自检（不依赖 ROM）
extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeSelfCheck(JNIEnv* env, jclass, jobjectArray reportOut)
{
    std::string rep;
    int bad = 0;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        bad = yeng::SelfCheck(rep);
    }
    if (reportOut && env->GetArrayLength(reportOut) > 0) {
        jstring js = env->NewStringUTF(rep.c_str());
        env->SetObjectArrayElement(reportOut, 0, js);
        env->DeleteLocalRef(js);
    }
    return (jint)bad;
}

// R1261: 倒带（环形快照）
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeRewindConfig(JNIEnv*, jclass, jboolean on, jint snaps, jint maxBytes, jint stride)
{
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::RewindConfigure(on == JNI_TRUE, (int)snaps, (int)maxBytes, (int)stride);
    }
    LOGI("倒带配置: on=%d snaps=%d maxBytes=%d stride=%d",
         (int)(on == JNI_TRUE), (int)snaps, (int)maxBytes, (int)stride);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeRewindPop(JNIEnv*, jclass)
{
    {
        std::lock_guard<std::mutex> slk(g_saveMtx);
        g_saveCache.Invalidate();
    }
    bool ok = false;
    int rem = 0;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        ok = yeng::RewindPop();
        rem = (int)yeng::RewindCount();
    }
    LOGI("倒带回退: %s（剩余 %d 份）", ok ? "成功" : "失败", rem);
    return ok ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeRewindCount(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::RewindCount();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatEnabled(JNIEnv*, jclass, jint idx)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::CheatEnabled((int)idx) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetCheat(JNIEnv*, jclass, jint idx, jboolean on)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    yeng::SetCheatEnabled((int)idx, on == JNI_TRUE);
}

// R1215 / R1809: 音频 —— 保留 AudioTrack 拉取路径 + 新增 AAudio 原生低延迟后端（API 27+）
extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeAudioStart(JNIEnv*, jclass, jfloat vol, jboolean muted)
{
    g_aaudioVol.store((float)vol);
    g_aaudioMuted.store(muted == JNI_TRUE);
    int sr = 0;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        sr = yeng::SampleRate();
    }
    if (sr <= 0) return JNI_FALSE;
    return g_aaudio.Start(sr, (float)vol, muted == JNI_TRUE) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeAudioStop(JNIEnv*, jclass)
{
    g_aaudio.Stop();
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeAudioSetGain(JNIEnv*, jclass, jfloat vol, jboolean muted)
{
    g_aaudioVol.store((float)vol);
    g_aaudioMuted.store(muted == JNI_TRUE);
    g_aaudio.SetGain((float)vol, muted == JNI_TRUE);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeAudioActive(JNIEnv*, jclass)
{
    return g_aaudio.IsRunning() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeAudioInfo(JNIEnv* env, jclass, jintArray out)
{
    if (!out || env->GetArrayLength(out) < 6) return;
    jint v[6];
    v[0] = g_aaudio.IsRunning() ? 1 : 0;
    v[1] = (jint)g_aaudio.ActualSampleRate();
    v[2] = (jint)g_aaudio.FramesPerBurst();
    v[3] = g_aaudio.IsLowLatency() ? 1 : 0;
    v[4] = (jint)g_aaudio.UnderrunCount();
    v[5] = (jint)g_aaudio.XRunCount();
    env->SetIntArrayRegion(out, 0, 6, v);
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeSampleRate(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::SampleRate();
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativePopAudio(JNIEnv* env, jclass, jshortArray buf)
{
    if (!buf) return 0;
    const jsize cap = env->GetArrayLength(buf);
    const int maxPairs = (int)(cap / 2);
    if (maxPairs <= 0) return 0;
    jshort* ptr = env->GetShortArrayElements(buf, nullptr);
    if (!ptr) return 0;
    int got = 0;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        got = yeng::PopAudio(reinterpret_cast<int16_t*>(ptr), maxPairs);
    }
    env->ReleaseShortArrayElements(buf, ptr, 0);
    return got;
}

// R1803: 视图像素 -> 模拟器坐标（精确浮点反算，支持竖屏、横屏并排与仅下屏）
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetTouch(JNIEnv*, jclass, jint vx, jint vy, jboolean down)
{
    if (!down) { g_touching.store(0); return; }
    yandroid::LayoutResult lay;
    {
        std::lock_guard<std::mutex> glk(g_geomMtx);
        lay = g_layoutRes;
    }
    // MapTouchToScreen 统一处理纹理倍率，保持所有高清档的触屏坐标一致。
    // R1851: Java 侧 PadView.onTouchEvent 已对触点应用 tx(x)/ty(y) 两点校准，
    //        此处不再二次叠加 g_touchScale/Ofs，彻底消除校准后触屏与按钮双重漂移。
    int ex = 0, ey = 0;
    if (!yandroid::MapTouchToScreen(
            lay, (int)vx, (int)vy,
            1.0f, 1.0f,
            0, 0,
            ex, ey)) {
        g_touching.store(0);
        return;
    }
    g_touchX.store(ex);
    g_touchY.store(ey);
    const int wasDown = g_touching.exchange(1);
    {
        std::lock_guard<std::mutex> ilk(g_inputMtx);
        if (!wasDown || std::abs(ex - g_touchLatchX) > 4 || std::abs(ey - g_touchLatchY) > 4) {
            g_touchLatchX = ex;
            g_touchLatchY = ey;
            g_touchLatchLeft = 2;
        }
    }
}

// R1837: 逐游戏独立配置规范化指纹键（C++ 与 Java 共用单一键源，零路径穿越）
extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeGameConfigKey(JNIEnv* env, jclass, jstring jRomPath)
{
    std::string romPath;
    if (jRomPath) {
        const char* p = env->GetStringUTFChars(jRomPath, nullptr);
        if (p) {
            romPath = p;
            env->ReleaseStringUTFChars(jRomPath, p);
        }
    }
    std::string coreId;
    const char* pathCore = GameLibrary::CoreIdForPath(romPath);
    if (pathCore && pathCore[0]) {
        coreId = pathCore;
    } else {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        coreId = yeng::CoreName();
    }
    const std::string key = yandroid::ComputeGameConfigKey(coreId, romPath);
    return env->NewStringUTF(key.c_str());
}

// R1839: NDS 旗舰硬件外设控制（合盖休眠、零权限软件模拟吹麦、RTC 自定义偏移）
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetNdsLid(JNIEnv*, jclass, jboolean closed)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    yeng::SetNdsLidClosed(closed == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetNdsMicBlow(JNIEnv*, jclass, jboolean active)
{
    yeng::SetNdsMicBlow(active == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetNdsRtc(JNIEnv*, jclass, jboolean useReal, jlong offsetSec)
{
    yeng::SetNdsRtcConfig(useReal == JNI_TRUE, (int64_t)offsetSec);
}

// R1903: root 为空指针时只读状态，空字符串关闭。写操作须与工具页打开时的 ROM 一致。
// stats[0..2] = 本次返回值、活动图块数、最近一帧命中像素数。核心与显示缓冲共用同一把锁。
extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeNdsHdPack(JNIEnv* env, jclass, jstring root, jstring expectedId, jintArray stats)
{
    if (!stats || env->GetArrayLength(stats) < 11) return nullptr;
    jint v[11] = {};
    env->GetIntArrayRegion(stats, 3, 1, v + 3);
    if (env->ExceptionCheck()) return nullptr;
    std::string dir, expected;
    if (root) {
        if (!expectedId) return nullptr;
        const char* id = env->GetStringUTFChars(expectedId, nullptr);
        if (!id) return nullptr;
        expected = id;
        env->ReleaseStringUTFChars(expectedId, id);
        const char* path = env->GetStringUTFChars(root, nullptr);
        if (!path) return nullptr;
        dir = path;
        env->ReleaseStringUTFChars(root, path);
    }
    std::string rom;
    {
        std::unique_lock<std::mutex> lk(g_coreMtx);
        const uint32_t session = g_hdRomSession;
        const auto current = [&]() {
            if (session != g_hdRomSession || !g_running.load()) return false;
            const char* name = yeng::CoreName();
            return name && !std::strcmp(name, "nds");
        };
        if (!current() || (root && uint32_t(v[3]) != session)) return nullptr;
        while (!ndshd::AdvanceRomId()) {
            lk.unlock();
            std::this_thread::yield();
            lk.lock();
            if (!current()) return nullptr;
        }
        rom = ndshd::RomId();
        if (rom.empty() || (root && expected != rom)) return nullptr;
        if (root) {
            if (dir.empty()) v[0] = ndshd::LoadPack("");
            else {
                lk.unlock();
                auto next = ndshd::PreparePack(dir, rom);
                lk.lock();
                if (!current() || ndshd::RomId() != rom) return nullptr;
                v[0] = ndshd::InstallPack(std::move(next));
            }
            hdHistory.reset();
        }
        v[1] = ndshd::PackSize();
        v[2] = yeng::GetNdsHdScale() > 1 ? ndshd::MatchedPixels() : 0;
        v[3] = (jint)session;
        hdHistory.snapshot(v);
    }
    struct rusage usage{};
    if (!getrusage(RUSAGE_SELF, &usage)) v[10] = (jint)usage.ru_maxrss;
    env->SetIntArrayRegion(stats, 0, 11, v);
    return env->NewStringUTF(rom.c_str());
}

// R1901: 沿用 JNI 名称，双屏 2D 最高 6x，3D 光栅最高 3x。
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetNds3DScale(JNIEnv*, jclass, jint scale)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    if (yeng::GetNdsHdScale() != scale) hdHistory.reset();
    yeng::SetNdsHdScale((int)scale);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetLcdColor(JNIEnv*, jclass, jboolean on)
{
    const bool enable = (on == JNI_TRUE);
    g_lcdColor.store(enable);
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::SetGbaColorCorrection(enable);
        yeng::SetGbColorCorrection(enable);
    }
    LOGI("lcdColor -> %d", enable ? 1 : 0);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetPsxScale(JNIEnv*, jclass, jint scale)
{
    int sc = (int)scale;
    if (sc < 1) sc = 1;
    if (sc > 2) sc = 2;
    g_psxScale.store(sc);
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::SetPsxGpuScale(sc);
    }
    LOGI("psxScale -> %d", sc);
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetVbPalette(JNIEnv*, jclass, jint mode)
{
    int m = (int)mode;
    if (m < 0 || m > 2) m = 0;
    g_vbPalette.store(m);
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::SetVbPaletteMode(m);
    }
    LOGI("vbPalette -> %d", m);
}

// R1840: 进阶纯平显示选项（宽高比 / 整数缩放 / GB 四色调色板）与动态智能跳帧
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetDisplayOptions(JNIEnv*, jclass,
                                                 jint aspectMode,
                                                 jboolean integerScale,
                                                 jint gbPalette)
{
    int am = (int)aspectMode;
    if (am < 0 || am > 3) am = 0;
    {
        std::lock_guard<std::mutex> glk(g_geomMtx);
        g_screenCfg.aspectMode = am;
        g_screenCfg.integerScale = (integerScale == JNI_TRUE);
    }
    g_gbPalette.store(yandroid::ClampGbPaletteMode((int)gbPalette));
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetFrameSkip(JNIEnv*, jclass, jint mode)
{
    g_frameSkipMode.store(yandroid::ClampFrameSkipMode((int)mode));
}

// R1842: 跨 16 核游戏内实时内存搜索器与每帧锁定冻结 JNI 桥接
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeMemSearchReset(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    yeng::MemSearchReset();
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeMemSearchRun(JNIEnv*, jclass, jint width, jint op, jlong targetVal)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::MemSearchRun((int)width, (int)op, (uint32_t)(targetVal & 0xFFFFFFFFLL));
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeMemSearchResults(JNIEnv* env, jclass, jint maxCount)
{
    std::vector<std::string> rows;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::MemSearchResults((int)maxCount, rows);
    }
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray((jsize)rows.size(), strCls, nullptr);
    for (size_t i = 0u; i < rows.size(); ++i) {
        jstring s = env->NewStringUTF(rows[i].c_str());
        env->SetObjectArrayElement(arr, (jsize)i, s);
        env->DeleteLocalRef(s);
    }
    return arr;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeMemPoke(JNIEnv*, jclass, jint addr, jint width, jlong val)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::MemPoke((uint32_t)addr, (int)width, (uint32_t)(val & 0xFFFFFFFFLL)) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeMemFreezeSet(JNIEnv* env, jclass, jint addr, jint width,
                                            jlong val, jboolean enabled, jstring jLabel)
{
    std::string label;
    if (jLabel) {
        const char* p = env->GetStringUTFChars(jLabel, nullptr);
        if (p) { label = p; env->ReleaseStringUTFChars(jLabel, p); }
    }
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::MemFreezeSet((uint32_t)addr, (int)width, (uint32_t)(val & 0xFFFFFFFFLL),
                              enabled == JNI_TRUE, label) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeMemFreezeRemove(JNIEnv*, jclass, jint addr)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::MemFreezeRemove((uint32_t)addr) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeMemFreezeList(JNIEnv* env, jclass)
{
    std::vector<std::string> rows;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::MemFreezeList(rows);
    }
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray((jsize)rows.size(), strCls, nullptr);
    for (size_t i = 0u; i < rows.size(); ++i) {
        jstring s = env->NewStringUTF(rows[i].c_str());
        env->SetObjectArrayElement(arr, (jsize)i, s);
        env->DeleteLocalRef(s);
    }
    return arr;
}

// R1843: 离线金手指库（usrcheat.dat / RetroArch .cht / AR）与 ROM 游戏码自动匹配 JNI 桥接
static std::string JniToStdString(JNIEnv* env, jstring js)
{
    if (!js) return std::string();
    const char* p = env->GetStringUTFChars(js, nullptr);
    if (!p) return std::string();
    std::string out(p);
    env->ReleaseStringUTFChars(js, p);
    return out;
}

static jobjectArray JniStringArray(JNIEnv* env, const std::vector<std::string>& rows)
{
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray arr = env->NewObjectArray((jsize)rows.size(), strCls, nullptr);
    for (size_t i = 0u; i < rows.size(); ++i) {
        jstring s = env->NewStringUTF(rows[i].c_str());
        env->SetObjectArrayElement(arr, (jsize)i, s);
        env->DeleteLocalRef(s);
    }
    return arr;
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeRomGameCode(JNIEnv* env, jclass)
{
    std::string code;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        code = yeng::CurrentRomGameCode();
    }
    return env->NewStringUTF(code.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbLoad(JNIEnv* env, jclass, jstring jPath, jstring jCfgPath)
{
    const std::string path = JniToStdString(env, jPath);
    const std::string cfgPath = JniToStdString(env, jCfgPath);
    std::string summary;
    int rc = -1;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        rc = yeng::CheatDbLoadFile(path, cfgPath, summary);
    }
    const std::string res = (rc >= 0 ? std::string("OK|") : std::string("ERR|")) + summary;
    return env->NewStringUTF(res.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbStatus(JNIEnv* env, jclass)
{
    std::string st;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        st = yeng::CheatDbStatus();
    }
    return env->NewStringUTF(st.c_str());
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbSearchGames(JNIEnv* env, jclass, jstring jQuery, jint maxCount)
{
    const std::string q = JniToStdString(env, jQuery);
    std::vector<std::string> rows;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::CheatDbSearchGames(q, (int)maxCount, rows);
    }
    return JniStringArray(env, rows);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbSelectGame(JNIEnv* env, jclass, jint idx, jstring jCfgPath)
{
    const std::string cfgPath = JniToStdString(env, jCfgPath);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::CheatDbSelectGame((int)idx, cfgPath) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbItems(JNIEnv* env, jclass, jstring jFilter, jint maxCount)
{
    const std::string flt = JniToStdString(env, jFilter);
    std::vector<std::string> rows;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        yeng::CheatDbListItems(flt, (int)maxCount, rows);
    }
    return JniStringArray(env, rows);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbSetEnabled(JNIEnv* env, jclass, jint idx, jboolean on, jstring jCfgPath)
{
    const std::string cfgPath = JniToStdString(env, jCfgPath);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return yeng::CheatDbSetItemEnabled((int)idx, on == JNI_TRUE, cfgPath) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeCheatDbClearEnabled(JNIEnv* env, jclass, jstring jCfgPath)
{
    const std::string cfgPath = JniToStdString(env, jCfgPath);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    yeng::CheatDbClearEnabled(cfgPath);
}

// R1844: 5–30 Hz 自定义频率 + 按住/开关锁双模式连发配置
extern "C" JNIEXPORT void JNICALL
Java_ou_zz_hsh_YActivity_nativeSetTurboEx(JNIEnv*, jclass, jint mask, jint toggleMask, jint hz)
{
    g_turboMask.store((int)mask);
    g_turboToggleMask.store((int)toggleMask);
    g_turboHalfPeriod.store(yandroid::TurboHalfPeriodFromHz((int)hz));
}

// R1864: 多机种 BIOS / 固件管理（PS1 / Saturn / GBA / NDS 识别、CRC32 校验与热挂载）
extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeBiosStatusRows(JNIEnv* env, jclass)
{
    std::vector<std::string> rows;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        if (yeng::GetBiosDir().empty() && g_stateDir[0]) {
            yeng::SetBiosDir(std::string(g_stateDir) + "/bios");
        }
        yeng::BiosStatusRows(rows);
    }
    return JniStringArray(env, rows);
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeBiosImport(JNIEnv* env, jclass, jstring jSrcPath)
{
    const std::string src = JniToStdString(env, jSrcPath);
    std::string summary, err;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        if (yeng::GetBiosDir().empty() && g_stateDir[0]) {
            yeng::SetBiosDir(std::string(g_stateDir) + "/bios");
        }
        ok = yeng::ImportBiosFile(src, summary, err);
    }
    const std::string res = ok ? (std::string("OK|") + summary) : (std::string("ERR|") + err);
    return env->NewStringUTF(res.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_ou_zz_hsh_YActivity_nativeBiosRemove(JNIEnv* env, jclass, jstring jSlotId)
{
    const std::string slot = JniToStdString(env, jSlotId);
    std::lock_guard<std::mutex> lk(g_coreMtx);
    if (yeng::GetBiosDir().empty() && g_stateDir[0]) {
        yeng::SetBiosDir(std::string(g_stateDir) + "/bios");
    }
    return yeng::RemoveBiosSlot(slot) ? JNI_TRUE : JNI_FALSE;
}

// R1869: 多碟光盘（.m3u）列表查询与运行中无缝热换碟（PS1 / Saturn）
extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeGetDiscCount(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::GetDiscCount();
}

extern "C" JNIEXPORT jint JNICALL
Java_ou_zz_hsh_YActivity_nativeGetDiscIndex(JNIEnv*, jclass)
{
    std::lock_guard<std::mutex> lk(g_coreMtx);
    return (jint)yeng::GetDiscIndex();
}

extern "C" JNIEXPORT jobjectArray JNICALL
Java_ou_zz_hsh_YActivity_nativeGetDiscLabels(JNIEnv* env, jclass)
{
    std::vector<std::string> labels;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        const int n = yeng::GetDiscCount();
        labels.reserve((size_t)(n > 0 ? n : 0));
        for (int i = 0; i < n; ++i) labels.push_back(yeng::GetDiscLabel(i));
    }
    return JniStringArray(env, labels);
}

extern "C" JNIEXPORT jstring JNICALL
Java_ou_zz_hsh_YActivity_nativeSwapDisc(JNIEnv* env, jclass, jint idx)
{
    std::string err;
    bool ok = false;
    std::string label;
    {
        std::lock_guard<std::mutex> lk(g_coreMtx);
        ok = yeng::SwapDisc((int)idx, g_stateDir, err);
        if (ok) label = yeng::GetDiscLabel((int)idx);
    }
    const std::string res = ok ? (std::string("OK|") + label) : (std::string("ERR|") + err);
    return env->NewStringUTF(res.c_str());
}
