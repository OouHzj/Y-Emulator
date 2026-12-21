// ============================================================================
// audio.h —— ★ 第 138 轮：音频统一（音量/静音/重采样/WAV 导出）
//
//   现状（本轮之前）：8 个核的采样率各不相同（NDS 32768、GBA/GB 各自、MD/PCE/WSC 35795、
//   SFC 32000），音量靠 `waveOutSetVolume`（只有真实窗口路径生效），WAV 导出是
//   **每核一个私有开关**（--gba-wav / --gb-wav …），其余核没有。
//
//   本轮把它们收成一层：
//     · AudioConfig：音量 / 静音 / 输出采样率（audio.json 持久化）
//     · AudioResample：把核的原生采样率线性重采样到统一输出率（整数运算，可断言）
//     · AudioApplyVolume：就地乘音量 / 静音（**软件音量**，不依赖 OS 混音器）
//     · WavWriter：统一的 WAV 写出（两个核的导出从此同一份实现）
//
//   ★ 为什么重采样要自己做而不是让 waveOut 转：waveOut 只接受它打开时的那个格式，
//     而我们要能导出 WAV（离线也要正确），所以统一在软件层完成重采样。
// ============================================================================
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct AudioConfig {
    int  volume  = 80;        // 0..100（软件音量）
    bool muted   = false;
    int  outRate = 32768;     // 统一输出采样率（WAV 与 waveOut 都用它）

    bool Load(const char* path);
    bool Save(const char* path) const;
    static const char* DefaultPath();          // "audio.json"
    std::string Describe() const;
};

// 就地施加音量与静音；返回实际处理的采样对数。
int AudioApplyVolume(short* interleavedStereo, int pairs, const AudioConfig& cfg);

// 线性重采样（交错立体声 16bit）。srcRate == dstRate 时直接拷贝（不引入任何误差）。
// 返回写入 dst 的采样对数（可能为 0；绝不越界写 dstCap）。
int AudioResample(const short* src, int srcPairs, int srcRate, int dstRate,
                  short* dst, int dstCap);

// 统一的 WAV 写出：样本按交错立体声 16bit 写；Close 时回填 RIFF/data 长度。
class WavWriter {
public:
    bool Open(const char* path, int rate, int channels = 2, int bits = 16);
    bool Write(const short* interleaved, int frames);      // frames = 采样对数
    bool Close();
    bool IsOpen() const { return mF != nullptr; }
    long long FramesWritten() const { return mFrames; }
    static const char* LastError();

private:
    FILE* mF = nullptr;
    int mRate = 0, mCh = 0, mBits = 0;
    long long mFrames = 0;
    std::string mPath;
};
