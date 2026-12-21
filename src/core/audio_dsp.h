// ============================================================================
// audio_dsp.h —— R1809: 跨平台统一音频重采样与低延迟无锁 DSP 管线
//
//   设计目标（桌面 / Android AAudio / AudioTrack 共用，零平台依赖）：
//     1. AudioRing：单生产者单消费者（SPSC）无锁立体声环形缓冲，供模拟线程写入、
//        AAudio 实时回调零锁零分配读取（彻底消灭音频回调优先级反转爆音）。
//     2. AudioDsp：
//        - 有状态线性重采样（任意核心采样率如 NDS 32768Hz / SFC 44100Hz / N64 48000Hz
//          无缝重采样至硬件原生 48000Hz，跨块保留前样本与小数相位零咔哒）。
//        - 一阶高通 DC 阻断滤波器（消除 GBA/NES/MD 直流偏置切屏爆音）。
//        - 平滑软限幅器（Soft Cubic Saturator，防多通道混音硬削波与 int16 溢出反转）。
//        - DRC 自适应动态速率微调（±0.5%，吸收 59.826Hz/59.727Hz 与 48000Hz 时钟漂移）。
//        - 音量/静音斜坡平滑 + 欠载指数淡出防爆音（Underrun Anti-Pop Fade）。
// ============================================================================
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace yaudio {

// 单生产者单消费者（SPSC）无锁立体声 int16 环形缓冲（容量强制为 2 的幂）
class AudioRing {
public:
    explicit AudioRing(uint32_t capacityPairsPow2 = 8192);

    void Reset();

    uint32_t Capacity() const { return cap_; }
    uint32_t AvailableRead() const;
    uint32_t AvailableWrite() const;
    float FillRatio() const;

    // 生产者（模拟线程）调用：写入立体声样本对，返回实际写入对数
    uint32_t Write(const int16_t* interleavedStereo, uint32_t pairs);

    // 消费者（AAudio 实时回调线程）调用：无锁读取，返回实际读取对数
    uint32_t Read(int16_t* interleavedStereo, uint32_t maxPairs);

    uint64_t Overruns() const { return overruns_.load(std::memory_order_relaxed); }
    uint64_t Underruns() const { return underruns_.load(std::memory_order_relaxed); }
    void RecordUnderrun() { underruns_.fetch_add(1, std::memory_order_relaxed); }

private:
    uint32_t cap_ = 8192;
    uint32_t mask_ = 8191;
    std::vector<int16_t> data_;  // 大小 = cap_ * 2（L/R 交错）
    std::atomic<uint32_t> writeIdx_{0};
    std::atomic<uint32_t> readIdx_{0};
    std::atomic<uint64_t> overruns_{0};
    std::atomic<uint64_t> underruns_{0};
};

// 平滑软限幅（输入 [-inf, +inf]，[-0.85, +0.85] 线性透传，超出平滑饱和至 ±1.0）
float SoftLimitSample(float x);

// 将浮点 [-1, 1] 安全量化到 int16_t（含软限幅，永不整数溢出反转）
int16_t FloatToPcm16(float x);

// 根据缓冲填充率计算 DRC 动态速率倍率（严格夹紧在 [1 - maxSkew, 1 + maxSkew]）
//   fillRatio > targetFill（缓冲偏满）-> 返回 >1.0（略快消费输入，输出更少样本压低水位）
//   fillRatio < targetFill（缓冲偏空）-> 返回 <1.0（略慢消费输入，输出更多样本抬高水位）
double ComputeDrcRateScale(float fillRatio, float targetFill = 0.45f, double maxSkew = 0.005);

// 完整复古游戏音频 DSP（生产者端重采样 + DC 阻断 + 软限幅；消费者端增益斜坡 + 欠载防爆音淡出）
class AudioDsp {
public:
    AudioDsp();

    void Configure(int inRate, int outRate);
    void Reset();

    int InputRate() const { return inRate_; }
    int OutputRate() const { return outRate_; }

    // 设定目标音量 [0.0, 1.0] 与静音标志（线程安全原子更新，消费端按采样斜坡平滑）
    void SetGain(float volume, bool muted);
    float TargetGain() const;

    // 生产者端：将输入立体声 PCM 重采样 + DC 阻断 + 软限幅，写入目标缓冲，返回输出对数
    //   rateScale: DRC 动态速率微调因子（默认 1.0，范围建议 [0.99, 1.01]）
    int ProcessBlock(const int16_t* inStereo, int inPairs,
                     int16_t* outStereo, int maxOutPairs,
                     double rateScale = 1.0);

    // 生产者端便捷方法：自动根据 ring 水位应用 DRC 并推入 ring，返回实际写入对数
    uint32_t ProcessAndPush(const int16_t* inStereo, int inPairs,
                            AudioRing& ring, bool enableDrc = true);

    // 消费者端（AAudio 实时回调）：从 ring 拉取 reqPairs，自动应用增益斜坡与欠载指数淡出
    //   返回从 ring 实际读到的有效对数（不足部分已用平滑淡出填满，保证输出无咔哒爆音）
    uint32_t PullForOutput(AudioRing& ring, int16_t* outStereo, uint32_t reqPairs);

private:
    int inRate_ = 48000;
    int outRate_ = 48000;

    // 跨块重采样连续状态
    bool hasPrev_ = false;
    float prevL_ = 0.0f;
    float prevR_ = 0.0f;
    double phase_ = 0.0;

    // 一阶高通 DC 阻断状态（y[n] = x[n] - x[n-1] + R * y[n-1]）
    float dcPrevInL_ = 0.0f;
    float dcPrevInR_ = 0.0f;
    float dcPrevOutL_ = 0.0f;
    float dcPrevOutR_ = 0.0f;

    // 消费者端增益斜坡与欠载防爆音记忆（仅由消费线程读写）
    std::atomic<float> targetGain_{0.8f};
    float curGain_ = 0.8f;
    float lastOutL_ = 0.0f;
    float lastOutR_ = 0.0f;

    // 生产者端复用临时缓冲，避免热路径频繁堆分配
    std::vector<int16_t> scratch_;
};

}  // namespace yaudio
