// ============================================================================
// aaudio_out.cpp —— R1809: Android 原生 AAudio 低延迟音频输出实现（动态 dlopen）
// ============================================================================
#include "aaudio_out.h"

#include <android/log.h>
#include <algorithm>
#include <dlfcn.h>
#include <vector>

#define AALOGI(...) __android_log_print(ANDROID_LOG_INFO, "YAAudio", __VA_ARGS__)
#define AALOGW(...) __android_log_print(ANDROID_LOG_WARN, "YAAudio", __VA_ARGS__)

namespace yaaudio {

namespace {

// Android NDK <aaudio/AAudio.h> 稳定 ABI 常量（API 26/27+）
constexpr int32_t kAAudioOk = 0;
constexpr int32_t kAAudioDirectionOutput = 0;
constexpr int32_t kAAudioFormatPcmI16 = 1;
constexpr int32_t kAAudioSharingModeShared = 1;
constexpr int32_t kAAudioPerformanceModeLowLatency = 12;
constexpr int32_t kAAudioUsageGame = 14;
constexpr int32_t kAAudioContentTypeSonification = 4;
constexpr int32_t kAAudioCallbackResultContinue = 0;

using AAudioDataCb = int32_t (*)(void* stream, void* userData, void* audioData, int32_t numFrames);
using AAudioErrorCb = void (*)(void* stream, void* userData, int32_t error);

int32_t DataCallbackThunk(void* stream, void* userData, void* audioData, int32_t numFrames)
{
    (void)stream;
    auto* self = static_cast<AAudioOut*>(userData);
    return self ? self->HandleDataCallback(audioData, numFrames) : kAAudioCallbackResultContinue;
}

void ErrorCallbackThunk(void* stream, void* userData, int32_t error)
{
    (void)stream;
    auto* self = static_cast<AAudioOut*>(userData);
    if (self) self->HandleErrorCallback(error);
}

}  // namespace

struct AAudioOut::Api {
    int32_t (*createBuilder)(void**) = nullptr;
    int32_t (*deleteBuilder)(void*) = nullptr;
    void (*setDirection)(void*, int32_t) = nullptr;
    void (*setSampleRate)(void*, int32_t) = nullptr;
    void (*setChannelCount)(void*, int32_t) = nullptr;
    void (*setFormat)(void*, int32_t) = nullptr;
    void (*setSharingMode)(void*, int32_t) = nullptr;
    void (*setPerformanceMode)(void*, int32_t) = nullptr;
    void (*setUsage)(void*, int32_t) = nullptr;          // API 28+ 可选
    void (*setContentType)(void*, int32_t) = nullptr;    // API 28+ 可选
    void (*setDataCallback)(void*, AAudioDataCb, void*) = nullptr;
    void (*setErrorCallback)(void*, AAudioErrorCb, void*) = nullptr;
    int32_t (*openStream)(void*, void**) = nullptr;
    int32_t (*requestStart)(void*) = nullptr;
    int32_t (*requestStop)(void*) = nullptr;
    int32_t (*closeStream)(void*) = nullptr;
    int32_t (*getSampleRate)(void*) = nullptr;
    int32_t (*getFramesPerBurst)(void*) = nullptr;
    int32_t (*setBufferSize)(void*, int32_t) = nullptr;
    int32_t (*getPerformanceMode)(void*) = nullptr;
    int32_t (*getXRunCount)(void*) = nullptr;
};

AAudioOut::AAudioOut()
{
    api_ = new Api();
}

AAudioOut::~AAudioOut()
{
    Stop();
    std::lock_guard<std::mutex> lk(mtx_);
    if (lib_) {
        dlclose(lib_);
        lib_ = nullptr;
    }
    delete api_;
    api_ = nullptr;
}

bool AAudioOut::LoadSymbolsLocked()
{
    if (symbolsChecked_) return symbolsOk_;
    symbolsChecked_ = true;

    lib_ = dlopen("libaaudio.so", RTLD_NOW);
    if (!lib_) {
        AALOGI("libaaudio.so 不可用，自动回退 AudioTrack");
        symbolsOk_ = false;
        return false;
    }

    auto sym = [&](const char* name) -> void* { return dlsym(lib_, name); };
    api_->createBuilder      = reinterpret_cast<decltype(api_->createBuilder)>(sym("AAudio_createStreamBuilder"));
    api_->deleteBuilder      = reinterpret_cast<decltype(api_->deleteBuilder)>(sym("AAudioStreamBuilder_delete"));
    api_->setDirection       = reinterpret_cast<decltype(api_->setDirection)>(sym("AAudioStreamBuilder_setDirection"));
    api_->setSampleRate      = reinterpret_cast<decltype(api_->setSampleRate)>(sym("AAudioStreamBuilder_setSampleRate"));
    api_->setChannelCount    = reinterpret_cast<decltype(api_->setChannelCount)>(sym("AAudioStreamBuilder_setChannelCount"));
    api_->setFormat          = reinterpret_cast<decltype(api_->setFormat)>(sym("AAudioStreamBuilder_setFormat"));
    api_->setSharingMode     = reinterpret_cast<decltype(api_->setSharingMode)>(sym("AAudioStreamBuilder_setSharingMode"));
    api_->setPerformanceMode = reinterpret_cast<decltype(api_->setPerformanceMode)>(sym("AAudioStreamBuilder_setPerformanceMode"));
    api_->setUsage           = reinterpret_cast<decltype(api_->setUsage)>(sym("AAudioStreamBuilder_setUsage"));
    api_->setContentType     = reinterpret_cast<decltype(api_->setContentType)>(sym("AAudioStreamBuilder_setContentType"));
    api_->setDataCallback    = reinterpret_cast<decltype(api_->setDataCallback)>(sym("AAudioStreamBuilder_setDataCallback"));
    api_->setErrorCallback   = reinterpret_cast<decltype(api_->setErrorCallback)>(sym("AAudioStreamBuilder_setErrorCallback"));
    api_->openStream         = reinterpret_cast<decltype(api_->openStream)>(sym("AAudioStreamBuilder_openStream"));
    api_->requestStart       = reinterpret_cast<decltype(api_->requestStart)>(sym("AAudioStream_requestStart"));
    api_->requestStop        = reinterpret_cast<decltype(api_->requestStop)>(sym("AAudioStream_requestStop"));
    api_->closeStream        = reinterpret_cast<decltype(api_->closeStream)>(sym("AAudioStream_close"));
    api_->getSampleRate      = reinterpret_cast<decltype(api_->getSampleRate)>(sym("AAudioStream_getSampleRate"));
    api_->getFramesPerBurst  = reinterpret_cast<decltype(api_->getFramesPerBurst)>(sym("AAudioStream_getFramesPerBurst"));
    api_->setBufferSize      = reinterpret_cast<decltype(api_->setBufferSize)>(sym("AAudioStream_setBufferSizeInFrames"));
    api_->getPerformanceMode = reinterpret_cast<decltype(api_->getPerformanceMode)>(sym("AAudioStream_getPerformanceMode"));
    api_->getXRunCount       = reinterpret_cast<decltype(api_->getXRunCount)>(sym("AAudioStream_getXRunCount"));

    symbolsOk_ = api_->createBuilder && api_->deleteBuilder && api_->setDirection &&
                 api_->setSampleRate && api_->setChannelCount && api_->setFormat &&
                 api_->setSharingMode && api_->setPerformanceMode &&
                 api_->setDataCallback && api_->setErrorCallback &&
                 api_->openStream && api_->requestStart && api_->requestStop &&
                 api_->closeStream && api_->getSampleRate && api_->getFramesPerBurst;
    if (!symbolsOk_) {
        AALOGW("libaaudio.so 符号不完整，回退 AudioTrack");
    }
    return symbolsOk_;
}

bool AAudioOut::Available()
{
    std::lock_guard<std::mutex> lk(mtx_);
    return LoadSymbolsLocked();
}

bool AAudioOut::Start(int coreSampleRate, float volume, bool muted)
{
    Stop();
    std::lock_guard<std::mutex> lk(mtx_);
    if (!LoadSymbolsLocked()) return false;

    void* builder = nullptr;
    if (api_->createBuilder(&builder) != kAAudioOk || !builder) return false;

    api_->setDirection(builder, kAAudioDirectionOutput);
    api_->setSampleRate(builder, 48000);
    api_->setChannelCount(builder, 2);
    api_->setFormat(builder, kAAudioFormatPcmI16);
    api_->setSharingMode(builder, kAAudioSharingModeShared);
    api_->setPerformanceMode(builder, kAAudioPerformanceModeLowLatency);
    if (api_->setUsage) api_->setUsage(builder, kAAudioUsageGame);
    if (api_->setContentType) api_->setContentType(builder, kAAudioContentTypeSonification);
    api_->setDataCallback(builder, DataCallbackThunk, this);
    api_->setErrorCallback(builder, ErrorCallbackThunk, this);

    void* st = nullptr;
    const int32_t openRc = api_->openStream(builder, &st);
    api_->deleteBuilder(builder);
    if (openRc != kAAudioOk || !st) {
        AALOGW("AAudio openStream 失败 rc=%d，回退 AudioTrack", (int)openRc);
        return false;
    }

    const int32_t hwRate = api_->getSampleRate(st);
    const int32_t burst = api_->getFramesPerBurst(st);
    const int outRate = (hwRate >= 8000 && hwRate <= 192000) ? (int)hwRate : 48000;
    const int safeBurst = (burst > 0 && burst <= 4096) ? (int)burst : 192;

    // 目标硬件缓冲 = 2 * framesPerBurst（典型 ~8–12ms 极低延迟且抗抖动）
    if (api_->setBufferSize) {
        api_->setBufferSize(st, safeBurst * 2);
    }

    const bool isLowLat = api_->getPerformanceMode
                              ? (api_->getPerformanceMode(st) == kAAudioPerformanceModeLowLatency)
                              : false;

    ring_.Reset();
    // R1811: 预热 2 个硬件突发帧静音（典型 ~40ms），根治 V2199A 实测 960 帧突发导致的初期欠载
    {
        const uint32_t prefillPairs = (uint32_t)std::min(safeBurst * 2, 2400);
        std::vector<int16_t> silence((size_t)prefillPairs * 2u, 0);
        ring_.Write(silence.data(), prefillPairs);
    }
    dsp_.SetGain(volume, muted);
    dsp_.Configure(coreSampleRate > 0 ? coreSampleRate : outRate, outRate);

    stream_ = st;
    actualRate_.store(outRate, std::memory_order_relaxed);
    framesPerBurst_.store(safeBurst, std::memory_order_relaxed);
    lowLatency_.store(isLowLat, std::memory_order_relaxed);
    needsRestart_.store(false, std::memory_order_release);
    running_.store(true, std::memory_order_release);

    const int32_t startRc = api_->requestStart(st);
    if (startRc != kAAudioOk) {
        running_.store(false, std::memory_order_release);
        api_->closeStream(st);
        stream_ = nullptr;
        AALOGW("AAudio requestStart 失败 rc=%d，回退 AudioTrack", (int)startRc);
        return false;
    }

    AALOGI("AAudio 启动成功: in=%dHz -> hw=%dHz burst=%d lowLatency=%d",
           coreSampleRate, outRate, safeBurst, (int)isLowLat);
    return true;
}

void AAudioOut::Stop()
{
    void* st = nullptr;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        running_.store(false, std::memory_order_release);
        needsRestart_.store(false, std::memory_order_release);
        st = stream_;
        stream_ = nullptr;
    }
    if (st && api_) {
        if (api_->requestStop) api_->requestStop(st);
        if (api_->closeStream) api_->closeStream(st);
    }
    ring_.Reset();
}

void AAudioOut::PushCoreAudio(const int16_t* interleavedStereo, int pairs, int coreSampleRate)
{
    if (!running_.load(std::memory_order_acquire) || !interleavedStereo || pairs <= 0) return;
    const int hwRate = actualRate_.load(std::memory_order_relaxed);
    if (coreSampleRate > 0 && coreSampleRate != dsp_.InputRate()) {
        dsp_.Configure(coreSampleRate, hwRate);
    }
    dsp_.ProcessAndPush(interleavedStereo, pairs, ring_, true);
}

void AAudioOut::SetGain(float volume, bool muted)
{
    dsp_.SetGain(volume, muted);
}

void AAudioOut::Flush()
{
    ring_.Reset();
}

int AAudioOut::XRunCount() const
{
    std::lock_guard<std::mutex> lk(mtx_);
    if (!stream_ || !api_ || !api_->getXRunCount) return 0;
    const int32_t x = api_->getXRunCount(stream_);
    return x > 0 ? (int)x : 0;
}

int32_t AAudioOut::HandleDataCallback(void* audioData, int32_t numFrames)
{
    if (!audioData || numFrames <= 0) return kAAudioCallbackResultContinue;
    auto* out = static_cast<int16_t*>(audioData);
    if (!running_.load(std::memory_order_acquire)) {
        const size_t n = (size_t)numFrames * 2u;
        for (size_t i = 0; i < n; i++) out[i] = 0;
        return kAAudioCallbackResultContinue;
    }
    dsp_.PullForOutput(ring_, out, (uint32_t)numFrames);
    return kAAudioCallbackResultContinue;
}

void AAudioOut::HandleErrorCallback(int32_t error)
{
    AALOGW("AAudio 音频设备断开/变更 error=%d，标记自动重连", (int)error);
    needsRestart_.store(true, std::memory_order_release);
}

}  // namespace yaaudio
