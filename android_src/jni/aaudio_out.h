// ============================================================================
// aaudio_out.h —— R1809: Android 原生 AAudio 低延迟音频输出（动态 dlopen）
//
//   特性：
//     - 运行时动态 dlopen("libaaudio.so")：完美兼容 minSdk=21（API 21–26 自动返回 false
//       回退 AudioTrack；API 27+ 手机如 Android 14 自动走硬件低延迟快轨）。
//     - 零新增权限，实时回调线程绝对无锁无堆分配，直接通过 yaudio::AudioDsp + AudioRing 消费。
//     - 内置耳机插拔/蓝牙切换 errorCallback 断线检测，主循环自动无缝重建流。
// ============================================================================
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

#include "core/audio_dsp.h"

namespace yaaudio {

class AAudioOut {
public:
    AAudioOut();
    ~AAudioOut();

    // 探测设备是否支持 libaaudio.so（API 27+）
    bool Available();

    // 启动低延迟立体声 PCM_I16 流（请求 48000 Hz，实际采样率由硬件返回并回写 AudioDsp）
    bool Start(int coreSampleRate, float volume, bool muted);
    void Stop();

    bool IsRunning() const { return running_.load(std::memory_order_acquire); }
    bool NeedsRestart() const { return needsRestart_.load(std::memory_order_acquire); }

    // 模拟线程调用：喂入核心原始立体声 PCM（自动重采样至硬件率 + DC阻断 + 软限幅 + DRC）
    void PushCoreAudio(const int16_t* interleavedStereo, int pairs, int coreSampleRate);

    // 任意线程调用：原子更新音量/静音（消费端斜坡平滑防爆音）
    void SetGain(float volume, bool muted);

    // 暂停/恢复时清空残余缓冲避免老声音回放
    void Flush();

    // 供性能面板展示的实时遥测指标
    int ActualSampleRate() const { return actualRate_.load(std::memory_order_relaxed); }
    int FramesPerBurst() const { return framesPerBurst_.load(std::memory_order_relaxed); }
    bool IsLowLatency() const { return lowLatency_.load(std::memory_order_relaxed); }
    uint64_t UnderrunCount() const { return ring_.Underruns(); }
    int XRunCount() const;

    // 供 C 回调函数桥接调用（内部使用）
    int32_t HandleDataCallback(void* audioData, int32_t numFrames);
    void HandleErrorCallback(int32_t error);

private:
    bool LoadSymbolsLocked();

    mutable std::mutex mtx_;
    void* lib_ = nullptr;
    bool symbolsChecked_ = false;
    bool symbolsOk_ = false;
    void* stream_ = nullptr;  // AAudioStream*

    std::atomic<bool> running_{false};
    std::atomic<bool> needsRestart_{false};
    std::atomic<int> actualRate_{48000};
    std::atomic<int> framesPerBurst_{192};
    std::atomic<bool> lowLatency_{false};

    yaudio::AudioRing ring_{8192};
    yaudio::AudioDsp dsp_;

    // 动态解析的 libaaudio.so C 函数指针
    struct Api;
    Api* api_ = nullptr;
};

}  // namespace yaaudio
