// audio.cpp —— 音频统一实现（★ 第 138 轮）
//   全部整数运算：同样的输入必然得到同样的输出（WAV 导出才能与对拍基线一致）。
#include "audio.h"

#include <cstring>

// ---------------------------------------------------------------- 配置
const char* AudioConfig::DefaultPath() { return "audio.json"; }

std::string AudioConfig::Describe() const
{
    char b[96];
    snprintf(b, sizeof(b), "音量=%d%% 静音=%s 输出=%dHz", volume, muted ? "开" : "关", outRate);
    return std::string(b);
}

static bool GetIntField(const std::string& s, const char* key, int* out)
{
    const std::string pat = std::string("\"") + key + "\":";
    size_t p = s.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) p++;
    bool neg = false;
    if (p < s.size() && s[p] == '-') { neg = true; p++; }
    if (p >= s.size() || s[p] < '0' || s[p] > '9') return false;
    int v = 0;
    while (p < s.size() && s[p] >= '0' && s[p] <= '9') v = v * 10 + (s[p++] - '0');
    *out = neg ? -v : v;
    return true;
}

bool AudioConfig::Load(const char* path)
{
    FILE* f = fopen(path ? path : DefaultPath(), "rb");
    if (!f) return false;                      // 没有配置文件 = 用默认（不是错误）
    char buf[512];
    while (fgets(buf, sizeof(buf), f)) {
        std::string line(buf);
        int v = 0;
        if (GetIntField(line, "volume", &v)) volume = (v < 0) ? 0 : (v > 100 ? 100 : v);
        if (GetIntField(line, "muted", &v))  muted = (v != 0);
        if (GetIntField(line, "outRate", &v) && v >= 8000 && v <= 192000) outRate = v;
    }
    fclose(f);
    return true;
}

bool AudioConfig::Save(const char* path) const
{
    FILE* f = fopen(path ? path : DefaultPath(), "wb");
    if (!f) return false;
    fprintf(f, "{\n  \"_comment\": \"音频（第 138 轮）。volume 0-100，muted 0/1，outRate 统一输出采样率\",\n"
               "  \"volume\": %d,\n  \"muted\": %d,\n  \"outRate\": %d\n}\n",
            volume, muted ? 1 : 0, outRate);
    fclose(f);
    return true;
}

// ---------------------------------------------------------------- 音量
int AudioApplyVolume(short* buf, int pairs, const AudioConfig& cfg)
{
    if (!buf || pairs <= 0) return 0;
    if (cfg.muted) { memset(buf, 0, (size_t)pairs * 2 * sizeof(short)); return pairs; }
    const int vol = (cfg.volume < 0) ? 0 : (cfg.volume > 100 ? 100 : cfg.volume);
    if (vol == 100) return pairs;
    for (int i = 0; i < pairs * 2; i++) {
        // 用 64 位中间量避免 -32768 * 100 溢出；四舍五入到最近整数，避免整体偏小
        const long long v = (long long)buf[i] * vol;
        buf[i] = (short)((v >= 0) ? (v + 50) / 100 : -(((-v) + 50) / 100));
    }
    return pairs;
}

// ---------------------------------------------------------------- 重采样
int AudioResample(const short* src, int srcPairs, int srcRate, int dstRate,
                  short* dst, int dstCap)
{
    if (!src || !dst || srcPairs <= 0 || dstCap <= 0) return 0;
    if (srcRate <= 0) srcRate = dstRate;
    if (srcRate == dstRate) {
        const int n = (srcPairs < dstCap) ? srcPairs : dstCap;
        memcpy(dst, src, (size_t)n * 2 * sizeof(short));
        return n;
    }
    // 输出长度 = srcPairs * dstRate / srcRate（四舍五入），并夹到 dstCap
    long long outLen = ((long long)srcPairs * dstRate + srcRate / 2) / srcRate;
    if (outLen > dstCap) outLen = dstCap;
    if (outLen <= 0) return 0;

    const long long step = ((long long)srcRate << 16) / dstRate;   // 16.16 定点步进
    long long pos = 0;
    for (long long i = 0; i < outLen; i++, pos += step) {
        const int i0 = (int)(pos >> 16);
        int frac = (int)(pos & 0xFFFF);
        const int i1 = (i0 + 1 < srcPairs) ? i0 + 1 : i0;          // 末尾夹到最后一个样本
        for (int c = 0; c < 2; c++) {
            const int a = src[(size_t)i0 * 2 + c];
            const int b = src[(size_t)i1 * 2 + c];
            // 系数 0..65535：等价 (a*(1-t) + b*t)，全整数
            dst[i * 2 + c] = (short)((a * (65536 - frac) + b * frac) >> 16);
        }
    }
    return (int)outLen;
}

// ---------------------------------------------------------------- WAV
static char g_wavErr[256] = {0};
const char* WavWriter::LastError() { return g_wavErr; }

static void PutU32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void PutU16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

bool WavWriter::Open(const char* path, int rate, int channels, int bits)
{
    Close();
    mPath = path ? path : "";
    mF = fopen(mPath.c_str(), "wb");
    if (!mF) { snprintf(g_wavErr, sizeof(g_wavErr), "打不开 %s", mPath.c_str()); return false; }
    mRate = rate; mCh = channels; mBits = bits; mFrames = 0;

    uint8_t h[44] = {0};
    memcpy(h, "RIFF", 4);
    PutU32(h + 4, 36);                          // 先占位，Close 时回填
    memcpy(h + 8, "WAVEfmt ", 8);
    PutU32(h + 16, 16);                         // fmt chunk 大小
    PutU16(h + 20, 1);                          // PCM
    PutU16(h + 22, (uint16_t)channels);
    PutU32(h + 24, (uint32_t)rate);
    PutU32(h + 28, (uint32_t)(rate * channels * bits / 8));   // byte rate
    PutU16(h + 32, (uint16_t)(channels * bits / 8));          // block align
    PutU16(h + 34, (uint16_t)bits);
    memcpy(h + 36, "data", 4);
    PutU32(h + 40, 0);
    if (fwrite(h, 1, 44, mF) != 44) { snprintf(g_wavErr, sizeof(g_wavErr), "写头失败"); fclose(mF); mF = nullptr; return false; }
    return true;
}

bool WavWriter::Write(const short* interleaved, int frames)
{
    if (!mF || !interleaved || frames <= 0) return false;
    const size_t n = (size_t)frames * mCh;
    if (fwrite(interleaved, sizeof(short), n, mF) != n) { snprintf(g_wavErr, sizeof(g_wavErr), "写数据失败"); return false; }
    mFrames += frames;
    return true;
}

bool WavWriter::Close()
{
    if (!mF) return true;
    const uint32_t dataBytes = (uint32_t)(mFrames * mCh * mBits / 8);
    uint8_t patch[8];
    PutU32(patch, dataBytes);
    fseek(mF, 40, SEEK_SET); fwrite(patch, 1, 4, mF);          // data 大小
    PutU32(patch, dataBytes + 36);
    fseek(mF, 4, SEEK_SET);  fwrite(patch, 1, 4, mF);          // RIFF 大小
    fclose(mF);
    mF = nullptr;
    return true;
}
