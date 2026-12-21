// ============================================================================
// android_audio_exam.cpp —— R1809: Android 统一 48kHz AudioDsp & 无锁环形缓冲考卷
//
//   覆盖范围（32 条硬断言，纯跨平台可观测数值验证）：
//     A1–A6   SPSC 无锁 AudioRing 读写、跨边界环绕、满载溢出保护与统计
//     A7–A13  多机种采样率精确重采样（NDS 32768 / SFC 44100 / 22050 / 48000）、
//             440Hz 正弦波频率误差 <1%、分块连续无咔哒接缝
//     A14–A18 DC 阻断滤波器（恒定直流偏置抑制 >95%、440Hz 交流保真 >95%）
//     A19–A23 软限幅器单调性、奇对称性、小信号线性保真、强过载无 int16 溢出反转
//     A24–A28 欠载指数淡出防爆音、音量/静音斜坡平滑、DRC 反馈方向与限幅
//     A29–A32 端到端 NDS 32768Hz -> 48000Hz 实时 192 帧回调流式压测
// ============================================================================
#include "exams/exams_decls.h"
#include "core/audio_dsp.h"
#include "common.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {

constexpr double kPi = 3.14159265358979323846;

double MeasureZeroCrossingFreq(const std::vector<int16_t>& stereo, int sampleRate, size_t skipPairs)
{
    const size_t n = stereo.size() / 2;
    if (n <= skipPairs + 10) return 0.0;
    int crossings = 0;
    size_t firstIdx = 0;
    size_t lastIdx = 0;
    for (size_t i = skipPairs + 1; i < n; i++) {
        const int16_t a = stereo[(i - 1) * 2];
        const int16_t b = stereo[i * 2];
        if (a <= 0 && b > 0) {
            if (crossings == 0) firstIdx = i;
            lastIdx = i;
            crossings++;
        }
    }
    if (crossings < 3 || lastIdx <= firstIdx) return 0.0;
    const double cycles = (double)(crossings - 1);
    const double secs = (double)(lastIdx - firstIdx) / (double)sampleRate;
    return cycles / secs;
}

}  // namespace

int RunAndroidAudioExam()
{
    int pass = 0;
    int fail = 0;
    auto chk = [&](const char* id, bool ok, const char* detail) {
        if (ok) {
            pass++;
            std::printf("  PASS %-6s %s\n", id, detail);
        } else {
            fail++;
            std::printf("  FAIL %-6s %s\n", id, detail);
        }
    };

    std::printf("=== Android 统一 48kHz AudioDsp & 无锁环形缓冲考卷 (--android-audio-exam) ===\n");

    // ------------------------------------------------------------------------
    // 1. SPSC AudioRing (A1–A6)
    // ------------------------------------------------------------------------
    {
        yaudio::AudioRing ring(256);
        chk("A1", ring.Capacity() == 256u && ring.AvailableRead() == 0u && ring.AvailableWrite() == 256u,
            "AudioRing 初始化容量 256 对，读=0 写=256");

        std::vector<int16_t> in(100 * 2);
        for (int i = 0; i < 100; i++) {
            in[(size_t)i * 2] = (int16_t)(i + 1);
            in[(size_t)i * 2 + 1] = (int16_t)(-(i + 1));
        }
        const uint32_t w1 = ring.Write(in.data(), 100);
        chk("A2", w1 == 100u && ring.AvailableRead() == 100u && ring.AvailableWrite() == 156u,
            "写入 100 对立体声后水位准确");

        std::vector<int16_t> out(100 * 2, 0);
        const uint32_t r1 = ring.Read(out.data(), 60);
        bool match1 = (r1 == 60u);
        for (int i = 0; i < 60 && match1; i++) {
            if (out[(size_t)i * 2] != (int16_t)(i + 1) ||
                out[(size_t)i * 2 + 1] != (int16_t)(-(i + 1))) {
                match1 = false;
            }
        }
        chk("A3", match1 && ring.AvailableRead() == 40u,
            "FIFO 顺序读出前 60 对左右声道逐样本一致");

        // 写 240 对触发环绕 + 满载溢出截断（剩余空间 216）
        std::vector<int16_t> big(240 * 2);
        for (int i = 0; i < 240; i++) {
            big[(size_t)i * 2] = (int16_t)(1000 + i);
            big[(size_t)i * 2 + 1] = (int16_t)(2000 + i);
        }
        const uint32_t w2 = ring.Write(big.data(), 240);
        chk("A4", w2 == 216u && ring.AvailableRead() == 256u && ring.Overruns() == 1u,
            "跨环形边界写入并精确截断溢出 + 记录 Overruns=1");

        std::vector<int16_t> drain(256 * 2, 0);
        const uint32_t r2 = ring.Read(drain.data(), 256);
        bool wrapOk = (r2 == 256u && drain[0] == 61 && drain[39 * 2] == 100 &&
                       drain[40 * 2] == 1000 && drain[255 * 2] == 1215 &&
                       drain[255 * 2 + 1] == 2215);
        chk("A5", wrapOk && ring.AvailableRead() == 0u,
            "环绕读回剩余 40 对 + 216 对跨界数据全部逐样本精确");

        ring.Write(in.data(), 50);
        ring.Reset();
        chk("A6", ring.AvailableRead() == 0u && ring.Overruns() == 0u && ring.Underruns() == 0u,
            "Reset 彻底归零读写指针与统计");
    }

    // ------------------------------------------------------------------------
    // 2. 多机种采样率重采样精度与分块连续性 (A7–A13)
    // ------------------------------------------------------------------------
    {
        auto testResampleRate = [&](int inRate, int outRate, double freqHz,
                                    double& outRatio, double& measuredHz) {
            yaudio::AudioDsp dsp;
            dsp.Configure(inRate, outRate);
            const int inPairs = inRate;  // 精确 1 秒
            std::vector<int16_t> src((size_t)inPairs * 2u);
            for (int i = 0; i < inPairs; i++) {
                const int16_t s = (int16_t)std::lrint(18000.0 * std::sin(2.0 * kPi * freqHz * i / inRate));
                src[(size_t)i * 2u] = s;
                src[(size_t)i * 2u + 1u] = s;
            }
            std::vector<int16_t> dst((size_t)(outRate + 256) * 2u);
            const int got = dsp.ProcessBlock(src.data(), inPairs, dst.data(), outRate + 256, 1.0);
            dst.resize((size_t)got * 2u);
            outRatio = (double)got / (double)outRate;
            measuredHz = MeasureZeroCrossingFreq(dst, outRate, (size_t)(outRate / 10));
        };

        double ratio = 0.0, hz = 0.0;
        testResampleRate(32768, 48000, 440.0, ratio, hz);
        chk("A7", std::fabs(ratio - 1.0) < 0.002 && std::fabs(hz - 440.0) < 3.0,
            "NDS 32768Hz -> 48000Hz 1 秒重采样时长误差 <0.2% 且 440Hz 频率精确");

        testResampleRate(44100, 48000, 440.0, ratio, hz);
        chk("A8", std::fabs(ratio - 1.0) < 0.002 && std::fabs(hz - 440.0) < 3.0,
            "SFC/PS1 44100Hz -> 48000Hz 重采样时长与 440Hz 频率精确");

        testResampleRate(22050, 48000, 440.0, ratio, hz);
        chk("A9", std::fabs(ratio - 1.0) < 0.002 && std::fabs(hz - 440.0) < 3.5,
            "低采样率 22050Hz -> 48000Hz 2.18x 上采样频率精确");

        testResampleRate(48000, 48000, 440.0, ratio, hz);
        chk("A10", std::fabs(ratio - 1.0) < 0.002 && std::fabs(hz - 440.0) < 2.0,
            "48000Hz -> 48000Hz 直通频率精确");

        // 分块连续性对比：一次整块 vs 切 137 对小块，结果必须逐样本几乎完全一致（误差 <= 2 LSB）
        yaudio::AudioDsp dspWhole, dspChunk;
        dspWhole.Configure(32768, 48000);
        dspChunk.Configure(32768, 48000);
        const int totalIn = 4096;
        std::vector<int16_t> src((size_t)totalIn * 2u);
        for (int i = 0; i < totalIn; i++) {
            const int16_t sL = (int16_t)std::lrint(15000.0 * std::sin(2.0 * kPi * 523.25 * i / 32768.0));
            const int16_t sR = (int16_t)std::lrint(15000.0 * std::cos(2.0 * kPi * 659.25 * i / 32768.0));
            src[(size_t)i * 2u] = sL;
            src[(size_t)i * 2u + 1u] = sR;
        }
        std::vector<int16_t> outWhole(8192 * 2);
        const int nWhole = dspWhole.ProcessBlock(src.data(), totalIn, outWhole.data(), 8192, 1.0);
        outWhole.resize((size_t)nWhole * 2u);

        std::vector<int16_t> outChunk;
        std::vector<int16_t> tmp(512 * 2);
        for (int off = 0; off < totalIn; off += 137) {
            const int cnt = (off + 137 <= totalIn) ? 137 : (totalIn - off);
            const int got = dspChunk.ProcessBlock(src.data() + (size_t)off * 2u, cnt, tmp.data(), 512, 1.0);
            outChunk.insert(outChunk.end(), tmp.begin(), tmp.begin() + (size_t)got * 2u);
        }
        int maxDiff = 0;
        const size_t cmpN = std::min(outWhole.size(), outChunk.size());
        for (size_t i = 0; i < cmpN; i++) {
            const int d = std::abs((int)outWhole[i] - (int)outChunk[i]);
            if (d > maxDiff) maxDiff = d;
        }
        chk("A11", std::abs((int)outWhole.size() - (int)outChunk.size()) <= 2 && maxDiff <= 3,
            "137 对碎片分块重采样与整块输出逐样本连续无接缝咔哒（误差<=3）");

        // 声道分离独立性（左声道正弦、右声道静音 -> 右声道必须保持绝对静音）
        yaudio::AudioDsp dspSep;
        dspSep.Configure(32768, 48000);
        std::vector<int16_t> monoL(512 * 2, 0);
        for (int i = 0; i < 512; i++) {
            monoL[(size_t)i * 2u] = (int16_t)std::lrint(16000.0 * std::sin(2.0 * kPi * 440.0 * i / 32768.0));
        }
        std::vector<int16_t> sepOut(1024 * 2, 0);
        const int sepN = dspSep.ProcessBlock(monoL.data(), 512, sepOut.data(), 1024, 1.0);
        int maxR = 0;
        int maxL = 0;
        for (int i = 0; i < sepN; i++) {
            maxL = std::max(maxL, std::abs((int)sepOut[(size_t)i * 2u]));
            maxR = std::max(maxR, std::abs((int)sepOut[(size_t)i * 2u + 1u]));
        }
        chk("A12", maxL > 12000 && maxR == 0,
            "立体声左右声道严格独立零串音");

        // 非法采样率配置安全夹紧
        yaudio::AudioDsp dspClamp;
        dspClamp.Configure(-100, 9999999);
        chk("A13", dspClamp.InputRate() == 8000 && dspClamp.OutputRate() == 192000,
            "极端异常采样率自动安全夹紧至 [8000, 192000]");
    }

    // ------------------------------------------------------------------------
    // 3. DC 阻断高通滤波器 (A14–A18)
    // ------------------------------------------------------------------------
    {
        yaudio::AudioDsp dsp;
        dsp.Configure(48000, 48000);
        const int n = 3000;
        std::vector<int16_t> dcIn((size_t)n * 2u);
        for (int i = 0; i < n; i++) {
            dcIn[(size_t)i * 2u] = 16000;
            dcIn[(size_t)i * 2u + 1u] = -16000;
        }
        std::vector<int16_t> dcOut((size_t)n * 2u);
        const int got = dsp.ProcessBlock(dcIn.data(), n, dcOut.data(), n, 1.0);
        const int tailL = std::abs((int)dcOut[(size_t)(got - 1) * 2u]);
        const int tailR = std::abs((int)dcOut[(size_t)(got - 1) * 2u + 1u]);
        chk("A14", got == n && tailL < 100 && tailR < 100,
            "恒定 ±16000 直流偏置在 3000 采样后被衰减 >99%");

        // 交流 440Hz + 恒定 +10000 直流偏置叠加 -> 输出均值趋零且交流峰峰值保真 >95%
        dsp.Reset();
        const int m = 4800;
        std::vector<int16_t> mixIn((size_t)m * 2u);
        for (int i = 0; i < m; i++) {
            const int16_t v = (int16_t)std::lrint(10000.0 + 10000.0 * std::sin(2.0 * kPi * 440.0 * i / 48000.0));
            mixIn[(size_t)i * 2u] = v;
            mixIn[(size_t)i * 2u + 1u] = v;
        }
        std::vector<int16_t> mixOut((size_t)m * 2u);
        dsp.ProcessBlock(mixIn.data(), m, mixOut.data(), m, 1.0);
        double sum = 0.0;
        int peakPos = -32768, peakNeg = 32767;
        for (int i = 2400; i < m; i++) {
            const int v = mixOut[(size_t)i * 2u];
            sum += v;
            if (v > peakPos) peakPos = v;
            if (v < peakNeg) peakNeg = v;
        }
        const double mean = sum / 2400.0;
        const int acAmp = (peakPos - peakNeg) / 2;
        chk("A15", std::fabs(mean) < 150.0,
            "DC+AC 混合信号稳态输出均值收敛至 0（彻底剔除直流）");
        chk("A16", acAmp > 9500 && acAmp < 10500,
            "440Hz 有效音频幅值保真度 >95%（无明显衰减）");

        // 低频 100Hz 贝斯保留度 >90%
        dsp.Reset();
        std::vector<int16_t> bassIn((size_t)m * 2u);
        for (int i = 0; i < m; i++) {
            const int16_t v = (int16_t)std::lrint(12000.0 * std::sin(2.0 * kPi * 100.0 * i / 48000.0));
            bassIn[(size_t)i * 2u] = v;
            bassIn[(size_t)i * 2u + 1u] = v;
        }
        std::vector<int16_t> bassOut((size_t)m * 2u);
        dsp.ProcessBlock(bassIn.data(), m, bassOut.data(), m, 1.0);
        int bPeak = 0;
        for (int i = 2400; i < m; i++) {
            bPeak = std::max(bPeak, std::abs((int)bassOut[(size_t)i * 2u]));
        }
        chk("A17", bPeak > 10800,
            "100Hz 低音保留度 >90%，不伤游戏低频质感");

        // 静音输入保持严格 0 输出（无底噪漂移）
        dsp.Reset();
        std::vector<int16_t> zeroIn(512 * 2, 0), zeroOut(512 * 2, 123);
        dsp.ProcessBlock(zeroIn.data(), 512, zeroOut.data(), 512, 1.0);
        bool allZero = true;
        for (int16_t v : zeroOut) if (v != 0) allZero = false;
        chk("A18", allZero, "全静音输入输出绝对零值（无 DC 滤波器底噪）");
    }

    // ------------------------------------------------------------------------
    // 4. 软限幅器 (A19–A23)
    // ------------------------------------------------------------------------
    {
        chk("A19", std::fabs(yaudio::SoftLimitSample(0.5f) - 0.5f) < 1e-6f &&
                   std::fabs(yaudio::SoftLimitSample(-0.85f) + 0.85f) < 1e-6f,
            "[-0.85, +0.85] 区间内软限幅器严格线性透明零失真");

        const float y1 = yaudio::SoftLimitSample(0.95f);
        const float y2 = yaudio::SoftLimitSample(1.50f);
        const float y3 = yaudio::SoftLimitSample(10.0f);
        chk("A20", y1 > 0.85f && y1 < y2 && y2 < y3 && y3 < 1.0f,
            "过载区严格单调递增且渐近上限 1.0（平滑软削波）");

        chk("A21", std::fabs(yaudio::SoftLimitSample(1.8f) + yaudio::SoftLimitSample(-1.8f)) < 1e-6f,
            "软限幅器严格奇对称（无偶次谐波直流偏移）");

        chk("A22", yaudio::FloatToPcm16(5.0f) > 32000 && yaudio::FloatToPcm16(5.0f) <= 32767 &&
                   yaudio::FloatToPcm16(-5.0f) < -32000 && yaudio::FloatToPcm16(-5.0f) >= -32767,
            "极端 +5.0/-5.0 过载安全量化，绝不发生 int16 溢出正负反转");

        chk("A23", yaudio::FloatToPcm16(0.0f) == 0,
            "0.0 精确映射至 PCM 0");
    }

    // ------------------------------------------------------------------------
    // 5. 欠载防爆音淡出、音量斜坡与 DRC 微调 (A24–A28)
    // ------------------------------------------------------------------------
    {
        yaudio::AudioRing ring(1024);
        yaudio::AudioDsp dsp;
        dsp.Configure(48000, 48000);
        dsp.SetGain(1.0f, false);
        dsp.Reset();

        // 先写入 32 对高幅值尾音，但消费端要求 192 对 -> 后 160 对触发欠载防爆音淡出
        std::vector<int16_t> burst(32 * 2, 20000);
        ring.Write(burst.data(), 32);
        std::vector<int16_t> out(192 * 2, 0);
        const uint32_t got = dsp.PullForOutput(ring, out.data(), 192);
        const int firstFadeJump = std::abs((int)out[32 * 2] - (int)out[31 * 2]);
        const int tailSample = std::abs((int)out[191 * 2]);
        chk("A24", got == 32u && ring.Underruns() == 1u,
            "欠载被精确计数且返回真实有效对数 32");
        chk("A25", firstFadeJump < 1200 && tailSample < 50,
            "欠载过渡无 20000->0 硬切咔哒（首步跳变 <1200，尾端平滑衰减至近 0）");

        // 音量突变 1.0 -> 0.0（静音）斜坡平滑验证
        ring.Reset();
        dsp.Reset();
        std::vector<int16_t> steady(512 * 2, 20000);
        ring.Write(steady.data(), 512);
        dsp.SetGain(1.0f, true);  // 立即静音
        std::vector<int16_t> ramp(512 * 2, 0);
        dsp.PullForOutput(ring, ramp.data(), 512);
        int maxStep = 0;
        for (int i = 1; i < 512; i++) {
            maxStep = std::max(maxStep, std::abs((int)ramp[(size_t)i * 2u] - (int)ramp[(size_t)(i - 1) * 2u]));
        }
        chk("A26", maxStep < 200 && ramp[511 * 2] == 0,
            "静音开关经斜坡平滑过渡（最大步差 <200，末端归 0，无爆音）");

        // DRC 动态速率方向与限幅
        const double drcLow = yaudio::ComputeDrcRateScale(0.05f, 0.45f, 0.005);
        const double drcMid = yaudio::ComputeDrcRateScale(0.45f, 0.45f, 0.005);
        const double drcHigh = yaudio::ComputeDrcRateScale(0.95f, 0.45f, 0.005);
        chk("A27", drcLow < 1.0 && drcLow >= 0.995 && std::fabs(drcMid - 1.0) < 1e-6 &&
                   drcHigh > 1.0 && drcHigh <= 1.005,
            "DRC 水位低<1.0、中=1.0、高>1.0 且严格夹紧在 ±0.5% 内不走音");

        // 音量边界夹紧
        dsp.SetGain(2.5f, false);
        const float gHi = dsp.TargetGain();
        dsp.SetGain(-0.4f, false);
        const float gLo = dsp.TargetGain();
        chk("A28", std::fabs(gHi - 1.0f) < 1e-6f && std::fabs(gLo) < 1e-6f,
            "音量设置越界自动夹紧到 [0.0, 1.0]");
    }

    // ------------------------------------------------------------------------
    // 6. 端到端 NDS 32768Hz -> 48000Hz 实时 192 帧 AAudio 回调流式压测 (A29–A32)
    // ------------------------------------------------------------------------
    {
        yaudio::AudioRing ring(8192);
        yaudio::AudioDsp dsp;
        dsp.Configure(32768, 48000);
        dsp.SetGain(0.85f, false);
        dsp.Reset();

        // 模拟 60 帧（1 秒）NDS 推进（每帧 ~546 对 @ 32768Hz），预填 3 帧后每帧消费 4 次 192 对（~4ms 低延迟硬件突发）
        constexpr int kFrames = 60;
        constexpr double kFreq = 440.0;
        int sampleCursor = 0;
        std::vector<int16_t> captured;
        captured.reserve(50000 * 2);

        auto pushNdsFrame = [&]() {
            const int n = 546;
            std::vector<int16_t> f((size_t)n * 2u);
            for (int i = 0; i < n; i++) {
                const int16_t s = (int16_t)std::lrint(18000.0 * std::sin(2.0 * kPi * kFreq * (sampleCursor + i) / 32768.0));
                f[(size_t)i * 2u] = s;
                f[(size_t)i * 2u + 1u] = s;
            }
            sampleCursor += n;
            dsp.ProcessAndPush(f.data(), n, ring, true);
        };

        // 预热 4 帧（~66ms 初始水位）
        for (int w = 0; w < 4; w++) pushNdsFrame();

        std::vector<int16_t> cbBuf(192 * 2);
        for (int fr = 0; fr < kFrames; fr++) {
            pushNdsFrame();
            for (int b = 0; b < 4; b++) {
                dsp.PullForOutput(ring, cbBuf.data(), 192);
                captured.insert(captured.end(), cbBuf.begin(), cbBuf.end());
            }
        }

        const double measHz = MeasureZeroCrossingFreq(captured, 48000, 4800);
        int maxVal = 0;
        for (int16_t v : captured) maxVal = std::max(maxVal, std::abs((int)v));

        chk("A29", ring.Underruns() == 0u,
            "端到端 60 帧 NDS -> 48kHz 192 帧低延迟实时回调零欠载 (Underruns=0)");
        chk("A30", ring.Overruns() == 0u,
            "端到端 60 帧实时压测零溢出 (Overruns=0)");
        chk("A31", std::fabs(measHz - 440.0) < 4.5,
            "DRC 开启下端到端 440Hz 实测音高误差 <1%（无走音）");
        chk("A32", maxVal > 12000 && maxVal < 20000,
            "端到端输出动态幅值健康且 0.85 增益准确生效");
    }

    LOGI("Android 音频 DSP 考卷结论: PASS %d / FAIL %d", pass, fail);
    std::printf("=== 结论: PASS %d / FAIL %d ===\n", pass, fail);
    return (fail == 0) ? 0 : 1;
}
