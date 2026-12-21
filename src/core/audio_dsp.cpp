// ============================================================================
// audio_dsp.cpp —— R1809: 跨平台统一音频重采样与低延迟无锁 DSP 管线实现
// ============================================================================
#include "core/audio_dsp.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace yaudio {

namespace {

uint32_t NextPow2(uint32_t v)
{
    if (v < 256u) return 256u;
    if (v > (1u << 20)) return (1u << 20);
    v--;
    v |= v >> 1;
    v |= v >> 2;
    v |= v >> 4;
    v |= v >> 8;
    v |= v >> 16;
    return v + 1u;
}

}  // namespace

// ============================================================================
// AudioRing (SPSC lock-free stereo ring buffer)
// ============================================================================

AudioRing::AudioRing(uint32_t capacityPairsPow2)
{
    cap_ = NextPow2(capacityPairsPow2);
    mask_ = cap_ - 1u;
    data_.assign((size_t)cap_ * 2u, 0);
}

void AudioRing::Reset()
{
    writeIdx_.store(0u, std::memory_order_release);
    readIdx_.store(0u, std::memory_order_release);
    overruns_.store(0u, std::memory_order_relaxed);
    underruns_.store(0u, std::memory_order_relaxed);
}

uint32_t AudioRing::AvailableRead() const
{
    const uint32_t w = writeIdx_.load(std::memory_order_acquire);
    const uint32_t r = readIdx_.load(std::memory_order_relaxed);
    return w - r;
}

uint32_t AudioRing::AvailableWrite() const
{
    const uint32_t used = AvailableRead();
    return (used >= cap_) ? 0u : (cap_ - used);
}

float AudioRing::FillRatio() const
{
    return cap_ ? (float)AvailableRead() / (float)cap_ : 0.0f;
}

uint32_t AudioRing::Write(const int16_t* interleavedStereo, uint32_t pairs)
{
    if (!interleavedStereo || pairs == 0u) return 0u;
    const uint32_t w = writeIdx_.load(std::memory_order_relaxed);
    const uint32_t r = readIdx_.load(std::memory_order_acquire);
    const uint32_t used = w - r;
    const uint32_t freePairs = (used >= cap_) ? 0u : (cap_ - used);
    uint32_t toWrite = pairs;
    if (toWrite > freePairs) {
        overruns_.fetch_add(1u, std::memory_order_relaxed);
        toWrite = freePairs;
    }
    if (toWrite == 0u) return 0u;

    const uint32_t idx = w & mask_;
    const uint32_t first = std::min(toWrite, cap_ - idx);
    std::memcpy(data_.data() + (size_t)idx * 2u,
                interleavedStereo,
                (size_t)first * 2u * sizeof(int16_t));
    const uint32_t second = toWrite - first;
    if (second > 0u) {
        std::memcpy(data_.data(),
                    interleavedStereo + (size_t)first * 2u,
                    (size_t)second * 2u * sizeof(int16_t));
    }
    writeIdx_.store(w + toWrite, std::memory_order_release);
    return toWrite;
}

uint32_t AudioRing::Read(int16_t* interleavedStereo, uint32_t maxPairs)
{
    if (!interleavedStereo || maxPairs == 0u) return 0u;
    const uint32_t r = readIdx_.load(std::memory_order_relaxed);
    const uint32_t w = writeIdx_.load(std::memory_order_acquire);
    const uint32_t avail = w - r;
    const uint32_t toRead = std::min(maxPairs, avail);
    if (toRead == 0u) return 0u;

    const uint32_t idx = r & mask_;
    const uint32_t first = std::min(toRead, cap_ - idx);
    std::memcpy(interleavedStereo,
                data_.data() + (size_t)idx * 2u,
                (size_t)first * 2u * sizeof(int16_t));
    const uint32_t second = toRead - first;
    if (second > 0u) {
        std::memcpy(interleavedStereo + (size_t)first * 2u,
                    data_.data(),
                    (size_t)second * 2u * sizeof(int16_t));
    }
    readIdx_.store(r + toRead, std::memory_order_release);
    return toRead;
}

// ============================================================================
// Pure DSP primitives
// ============================================================================

float SoftLimitSample(float x)
{
    // [-0.85, +0.85] 保持严格线性透明；超出后使用双曲软饱和平滑过渡至 ±1.0
    const float kKnee = 0.85f;
    const float kHeadroom = 1.0f - kKnee;  // 0.15f
    const float ax = std::fabs(x);
    if (ax <= kKnee) return x;
    const float excess = (ax - kKnee) / kHeadroom;
    const float y = kKnee + kHeadroom * (excess / (1.0f + excess));
    return (x >= 0.0f) ? y : -y;
}

int16_t FloatToPcm16(float x)
{
    const float limited = SoftLimitSample(x);
    float scaled = limited * 32767.0f;
    if (scaled > 32767.0f) scaled = 32767.0f;
    if (scaled < -32767.0f) scaled = -32767.0f;
    return static_cast<int16_t>(std::lrint(scaled));
}

double ComputeDrcRateScale(float fillRatio, float targetFill, double maxSkew)
{
    if (maxSkew < 0.0) maxSkew = 0.0;
    if (maxSkew > 0.05) maxSkew = 0.05;
    if (fillRatio < 0.0f) fillRatio = 0.0f;
    if (fillRatio > 1.0f) fillRatio = 1.0f;
    if (targetFill < 0.1f) targetFill = 0.1f;
    if (targetFill > 0.9f) targetFill = 0.9f;

    // 归一化误差 e ∈ [-1, +1]
    double err = 0.0;
    if (fillRatio >= targetFill) {
        err = (double)(fillRatio - targetFill) / (double)(1.0f - targetFill);
    } else {
        err = (double)(fillRatio - targetFill) / (double)targetFill;
    }
    if (err > 1.0) err = 1.0;
    if (err < -1.0) err = -1.0;
    return 1.0 + err * maxSkew;
}

// ============================================================================
// AudioDsp
// ============================================================================

AudioDsp::AudioDsp()
{
    scratch_.reserve(4096 * 2);
}

void AudioDsp::Configure(int inRate, int outRate)
{
    if (inRate < 8000) inRate = 8000;
    if (inRate > 192000) inRate = 192000;
    if (outRate < 8000) outRate = 8000;
    if (outRate > 192000) outRate = 192000;
    if (inRate_ != inRate || outRate_ != outRate) {
        inRate_ = inRate;
        outRate_ = outRate;
        Reset();
    }
}

void AudioDsp::Reset()
{
    hasPrev_ = false;
    prevL_ = 0.0f;
    prevR_ = 0.0f;
    phase_ = 0.0;
    dcPrevInL_ = 0.0f;
    dcPrevInR_ = 0.0f;
    dcPrevOutL_ = 0.0f;
    dcPrevOutR_ = 0.0f;
    curGain_ = targetGain_.load(std::memory_order_relaxed);
    lastOutL_ = 0.0f;
    lastOutR_ = 0.0f;
}

void AudioDsp::SetGain(float volume, bool muted)
{
    if (volume < 0.0f) volume = 0.0f;
    if (volume > 1.0f) volume = 1.0f;
    targetGain_.store(muted ? 0.0f : volume, std::memory_order_relaxed);
}

float AudioDsp::TargetGain() const
{
    return targetGain_.load(std::memory_order_relaxed);
}

int AudioDsp::ProcessBlock(const int16_t* inStereo, int inPairs,
                           int16_t* outStereo, int maxOutPairs,
                           double rateScale)
{
    if (!inStereo || !outStereo || inPairs <= 0 || maxOutPairs <= 0) return 0;

    if (rateScale < 0.90) rateScale = 0.90;
    if (rateScale > 1.10) rateScale = 1.10;
    const double step = ((double)inRate_ / (double)outRate_) * rateScale;

    constexpr float kInv32768 = 1.0f / 32768.0f;
    // DC 阻断系数 R = 0.995（在 48kHz 下 -3dB 截止频率 ≈ 38Hz 以下极温和衰减，绝不伤低音且高效消除直流偏置）
    constexpr float kDcR = 0.995f;

    if (!hasPrev_) {
        prevL_ = (float)inStereo[0] * kInv32768;
        prevR_ = (float)inStereo[1] * kInv32768;
        hasPrev_ = true;
    }

    int outCount = 0;
    // phase_ ∈ [0, inPairs) 表示在 [prev, in[0], in[1], ..., in[inPairs-1]] 上的连续坐标：
    //   当 phase_ < 0 时落于 [prev, in[0]]；通常我们把 phase_ 维持在 [0, inPairs) 内，
    //   i0 = floor(phase_) - 1（若 i0 < 0 则取 prev），i1 = floor(phase_)（落于 [0, inPairs-1]）。
    while (phase_ < (double)inPairs && outCount < maxOutPairs) {
        const int i1 = static_cast<int>(phase_);
        const float frac = static_cast<float>(phase_ - (double)i1);

        const float x0L = (i1 == 0) ? prevL_ : ((float)inStereo[(size_t)(i1 - 1) * 2u] * kInv32768);
        const float x0R = (i1 == 0) ? prevR_ : ((float)inStereo[(size_t)(i1 - 1) * 2u + 1u] * kInv32768);
        const float x1L = (float)inStereo[(size_t)i1 * 2u] * kInv32768;
        const float x1R = (float)inStereo[(size_t)i1 * 2u + 1u] * kInv32768;

        const float linL = x0L + (x1L - x0L) * frac;
        const float linR = x0R + (x1R - x0R) * frac;

        // 一阶高通 DC 阻断
        const float dcL = linL - dcPrevInL_ + kDcR * dcPrevOutL_;
        const float dcR = linR - dcPrevInR_ + kDcR * dcPrevOutR_;
        dcPrevInL_ = linL;
        dcPrevInR_ = linR;
        dcPrevOutL_ = dcL;
        dcPrevOutR_ = dcR;

        outStereo[(size_t)outCount * 2u] = FloatToPcm16(dcL);
        outStereo[(size_t)outCount * 2u + 1u] = FloatToPcm16(dcR);
        outCount++;
        phase_ += step;
    }

    // 保留本块最后一个样本供下一块平滑插值，并把 phase_ 归回下一块坐标系
    prevL_ = (float)inStereo[(size_t)(inPairs - 1) * 2u] * kInv32768;
    prevR_ = (float)inStereo[(size_t)(inPairs - 1) * 2u + 1u] * kInv32768;
    phase_ -= (double)inPairs;
    if (phase_ < 0.0) phase_ = 0.0;

    return outCount;
}

uint32_t AudioDsp::ProcessAndPush(const int16_t* inStereo, int inPairs,
                                  AudioRing& ring, bool enableDrc)
{
    if (!inStereo || inPairs <= 0) return 0u;
    const double drc = enableDrc ? ComputeDrcRateScale(ring.FillRatio()) : 1.0;
    const int estOut = static_cast<int>(std::ceil((double)inPairs * ((double)outRate_ / (double)inRate_) * 1.15)) + 16;
    if (estOut <= 0) return 0u;
    scratch_.resize((size_t)estOut * 2u);
    const int produced = ProcessBlock(inStereo, inPairs, scratch_.data(), estOut, drc);
    if (produced <= 0) return 0u;
    return ring.Write(scratch_.data(), (uint32_t)produced);
}

uint32_t AudioDsp::PullForOutput(AudioRing& ring, int16_t* outStereo, uint32_t reqPairs)
{
    if (!outStereo || reqPairs == 0u) return 0u;

    const uint32_t got = ring.Read(outStereo, reqPairs);
    const float target = targetGain_.load(std::memory_order_relaxed);
    // 每采样平滑步长（约 ~5ms 完成 0→1 渐变，彻底无静音开关咔哒声）
    constexpr float kGainStep = 1.0f / 256.0f;

    for (uint32_t i = 0u; i < got; i++) {
        const float diff = target - curGain_;
        if (diff > kGainStep) curGain_ += kGainStep;
        else if (diff < -kGainStep) curGain_ -= kGainStep;
        else curGain_ = target;

        const float l = (float)outStereo[(size_t)i * 2u] * curGain_;
        const float r = (float)outStereo[(size_t)i * 2u + 1u] * curGain_;
        lastOutL_ = l;
        lastOutR_ = r;
        outStereo[(size_t)i * 2u] = static_cast<int16_t>(std::lrint(std::max(-32767.0f, std::min(32767.0f, l))));
        outStereo[(size_t)i * 2u + 1u] = static_cast<int16_t>(std::lrint(std::max(-32767.0f, std::min(32767.0f, r))));
    }

    if (got < reqPairs) {
        ring.RecordUnderrun();
        // 欠载指数淡出防爆音：每采样衰减 4%，约 ~60 采样（1.25ms）无感归零
        constexpr float kDecay = 0.96f;
        for (uint32_t i = got; i < reqPairs; i++) {
            lastOutL_ *= kDecay;
            lastOutR_ *= kDecay;
            if (std::fabs(lastOutL_) < 0.5f) lastOutL_ = 0.0f;
            if (std::fabs(lastOutR_) < 0.5f) lastOutR_ = 0.0f;
            outStereo[(size_t)i * 2u] = static_cast<int16_t>(std::lrint(lastOutL_));
            outStereo[(size_t)i * 2u + 1u] = static_cast<int16_t>(std::lrint(lastOutR_));
        }
    }
    return got;
}

}  // namespace yaudio
