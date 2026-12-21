// R1113: PS1 音频导出 —— 客机程序驱动
//
// 为什么不用"模拟器内部直接配声部"（R1111 的做法）：
//   那样只能证明"模拟器能产生波形"，不能证明"客机程序能驱动音频"。
//   本版让 MIPS 指令序列自己经 IO 窗口写传输寄存器与声部寄存器，
//   于是这条链路（CPU → 总线 → SPU）也被验证到。
#include "psx_wav.h"
#include "../common.h"   // R1211d: CP_UTF8 / SetConsoleOutputCP 垫片
#include "psx.h"
#include "psx_spu.h"
#include <cstdio>
#include <cstring>
#include <vector>

extern Spu g_spu;

namespace {

// 客机程序：r8 = 0x1F801D00
const u32 kProg[] = {
    0x3C081F80u,   // lui  r8, 0x1F80
    0x35081C00u,   // ori  r8, r8, 0x1C00        → r8 = 0x1F801C00（声部寄存器）
    0x340B0000u,   // ori  r11, r0, 0
    0x3C0B1F80u,   // lui  r11, 0x1F80
    0x356B1D00u,   // ori  r11, r11, 0x1D00      → r11 = 0x1F801D00（KON/传输）
    0x3C097777u,   // lui  r9, 0x7777（nibble=7，解码幅值大）
    0x35297777u,   // ori  r9, r9, 0x7777
    // 展开 64 次传输（不用循环：分支偏移算错过两次）
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 传输数据
    0x34090000u,   // ori  r9, r0, 0
    0xAD6900A6u,   // sw   r9, 0xA6(r11)         → 传输地址归零
    0x34093FFFu,   // ori  r9, r0, 0x3FFF
    0xAD090000u,   // sw   r9, 0x00(r8)          → volL
    0xAD090002u,   // sw   r9, 0x02(r8)          → volR
    0x34091000u,   // ori  r9, r0, 0x1000
    0xAD090004u,   // sw   r9, 0x04(r8)          → pitch
    0x34090000u,   // ori  r9, r0, 0
    0xAD090006u,   // sw   r9, 0x06(r8)          → startAddr
    0x34090B47u,   // ori  r9, r0, 0x0B47  → ash=11 dsh=4 sus=7（慢起）
    0xAD090008u,   // sw   r9, 0x08(r8)          → ADSR1
    0x34090008u,   // ori  r9, r0, 8
    0xAD09000Au,   // sw   r9, 0x0A(r8)          → ADSR2
    0x34090000u,   // ori  r9, r0, 0
    0xAD09000Eu,   // sw   r9, 0x0E(r8)          → repeatAddr
    // 块头：shift=0xC（放大），filter=0
    0x34090000u,   // ori  r9, r0, 0             → 传输地址 0
    0xAD6900A6u,   // sw   r9, 0xA6(r11)
    0x34090000u,   // ori  r9, r0, 0             → shift=0（nib<<12 不被缩小）
    0xAD6900A8u,   // sw   r9, 0xA8(r11)         → 写入块头
    0x34090001u,   // ori  r9, r0, 1
    0xAD690088u,   // sw   r9, 0x88(r11)         → KON
    0x00000000u,   // nop
};
}  // namespace

int RunPsxWavExport()
{
    SetConsoleOutputCP(CP_UTF8);
    g_psx.Reset();
    memset(g_psx.ram, 0, sizeof(g_psx.ram));
    g_spu.Reset();

    const int progN = (int)(sizeof(kProg) / sizeof(kProg[0]));
    g_psx.LoadProgram(kProg, progN, 0);
    g_psx.Run((u32)(progN * 4 + 64));

    int ramWritten = 0;
    for (int i = 0; i < 128; i++) if (g_spu.ram[i] != 0) ramWritten++;
    const bool voiceOn = g_spu.voices[0].on;

    const int frames = 4410;
    std::vector<short> buf((size_t)frames * 2, 0);
    g_spu.Render(buf.data(), frames);

    int peak = 0, nonzero = 0;
    for (size_t i = 0; i < buf.size(); i++) {
        const int a = buf[i] < 0 ? -buf[i] : buf[i];
        if (a > peak) peak = a;
        if (buf[i] != 0) nonzero++;
    }
    const size_t quarter = buf.size() / 4;
    long long sumHead = 0, sumTail = 0;
    for (size_t i = 0; i < quarter; i++) { const int a = buf[i] < 0 ? -buf[i] : buf[i]; sumHead += a; }
    for (size_t i = buf.size() - quarter; i < buf.size(); i++) { const int a = buf[i] < 0 ? -buf[i] : buf[i]; sumTail += a; }
    const int ampHead = (int)(sumHead / (long long)(quarter ? quarter : 1));
    const int ampTail = (int)(sumTail / (long long)(quarter ? quarter : 1));
    const int ratioX100 = (ampHead > 0) ? (int)((long long)ampTail * 100 / ampHead) : 0;

    // R1113u: 自己写 WAV（core 层不依赖 ui 层的 WavWriter）
    const char* kPath = "build/psx_audio.wav";
    const u32 dataBytes = (u32)frames * 4u;          // 16 位 × 2 声道
    bool okOpen = false, okWrite = false, okClose = false;
    FILE* wf = fopen(kPath, "wb");
    if (wf) {
        okOpen = true;
        unsigned char h[44];
        auto put32 = [&](int off, u32 v) {
            h[off] = (unsigned char)(v & 0xFF);
            h[off + 1] = (unsigned char)((v >> 8) & 0xFF);
            h[off + 2] = (unsigned char)((v >> 16) & 0xFF);
            h[off + 3] = (unsigned char)((v >> 24) & 0xFF);
        };
        auto put16 = [&](int off, u16 v) {
            h[off] = (unsigned char)(v & 0xFF);
            h[off + 1] = (unsigned char)((v >> 8) & 0xFF);
        };
        memcpy(h + 0, "RIFF", 4);
        put32(4, dataBytes + 36u);
        memcpy(h + 8, "WAVE", 4);
        memcpy(h + 12, "fmt ", 4);
        put32(16, 16u);            // fmt 块大小
        put16(20, 1u);             // PCM
        put16(22, 2u);             // 2 声道
        put32(24, 44100u);         // 采样率
        put32(28, 44100u * 4u);    // 字节率
        put16(32, 4u);             // 块对齐
        put16(34, 16u);            // 位深
        memcpy(h + 36, "data", 4);
        put32(40, dataBytes);
        okWrite = (fwrite(h, 1, 44, wf) == 44) &&
                  (fwrite(buf.data(), 2, (size_t)frames * 2u, wf) == (size_t)frames * 2u);
        okClose = (fclose(wf) == 0);
    }

    long long fsz = 0;
    unsigned dataSz = 0, rate = 0; int chn = 0, bits = 0;
    FILE* f = fopen("build/psx_audio.wav", "rb");
    if (f) {
        unsigned char h[44] = {0};
        fread(h, 1, 44, f);
        fseek(f, 0, SEEK_END); fsz = ftell(f); fclose(f);
        chn = (int)(h[22] | (h[23] << 8));
        rate = (unsigned)(h[24] | (h[25] << 8) | (h[26] << 16) | ((unsigned)h[27] << 24));
        bits = (int)(h[34] | (h[35] << 8));
        dataSz = (unsigned)(h[40] | (h[41] << 8) | (h[42] << 16) | ((unsigned)h[43] << 24));
    }
    printf("PS1 wav: frames=%d file=%lld rate=%u ch=%d bits=%d data=%u peak=%d nonzero=%d "
           "open=%d write=%d close=%d ampHead=%d ampTail=%d ratio=%d ramWritten=%d voiceOn=%d\n",
           frames, fsz, rate, chn, bits, dataSz, peak, nonzero,
           (int)okOpen, (int)okWrite, (int)okClose, ampHead, ampTail, ratioX100,
           ramWritten, (int)voiceOn);
    return (okOpen && okWrite && okClose && peak > 0 && nonzero > 0 && ratioX100 >= 150 &&
            ramWritten >= 100 && voiceOn) ? 0 : 2;
}

// ============================================================================
// R1114: 导出 demo 的音频并用哈希自证
//   思路：把渲染出的 PCM 写进 WAV，再从文件读回来重算哈希，
//         与内存里的哈希比对。写错一个字节就会不一致。
// ============================================================================
namespace {

unsigned long long FnvPcm(const short* pcm, size_t pairs)
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < pairs * 2u; i++) {
        h ^= (unsigned long long)(u16)pcm[i];
        h *= 1099511628211ULL;
    }
    return h;
}

}  // namespace

int RunPsxDemoWav()
{
    SetConsoleOutputCP(CP_UTF8);
    g_psx.Reset();
    memset(g_psx.ram, 0, sizeof(g_psx.ram));
    g_spu.Reset();

    // 两段 ADPCM：块头 shift=0，数据 nibble 交替 7/9，最后一块标"结束+循环"
    for (int v = 0; v < 2; v++) {
        const u32 base = (u32)(v * 0x100);
        for (int i = 0; i < 0x100; i++) g_spu.ram[base + (u32)i] = (u8)((i & 1) ? 0x77 : 0x99);
        for (int b = 0; b < 16; b++) {
            g_spu.ram[base + (u32)b * 16u] = 0x00;
            g_spu.ram[base + (u32)b * 16u + 15u] = (b == 15) ? 0x02 : 0x00;
        }
        g_spu.NoteOn(v, base);
        g_spu.voices[v].repeatAddr = base;
        g_spu.voices[v].pitch = (v == 0) ? 0x1000 : 0x0800;
        g_spu.voices[v].volL = g_spu.voices[v].volR = 0x3FFF;
        g_spu.voices[v].env = 0x0100;
        g_spu.voices[v].envPhase = 0;
        g_spu.voices[v].rateA = 8;
        g_spu.voices[v].rateD = 1024;
        g_spu.voices[v].rateR = 64;
        g_spu.voices[v].susLevel = 0x2000;
    }

    const int frames = 4410;
    std::vector<short> buf((size_t)frames * 2, 0);
    g_spu.Render(buf.data(), frames);
    const unsigned long long memHash = FnvPcm(buf.data(), (size_t)frames);

    // 写 WAV（core 自带，不依赖 ui）
    const char* kPath = "build/psx_demo_audio.wav";
    const u32 dataBytes = (u32)frames * 4u;
    bool okWrite = false;
    FILE* wf = fopen(kPath, "wb");
    if (wf) {
        unsigned char h[44];
        auto put32 = [&](int off, u32 v) {
            h[off] = (unsigned char)(v & 0xFF);
            h[off + 1] = (unsigned char)((v >> 8) & 0xFF);
            h[off + 2] = (unsigned char)((v >> 16) & 0xFF);
            h[off + 3] = (unsigned char)((v >> 24) & 0xFF);
        };
        auto put16 = [&](int off, u16 v) {
            h[off] = (unsigned char)(v & 0xFF);
            h[off + 1] = (unsigned char)((v >> 8) & 0xFF);
        };
        memcpy(h + 0, "RIFF", 4); put32(4, dataBytes + 36u);
        memcpy(h + 8, "WAVE", 4);
        memcpy(h + 12, "fmt ", 4); put32(16, 16u);
        put16(20, 1u); put16(22, 2u);
        put32(24, 44100u); put32(28, 44100u * 4u);
        put16(32, 4u); put16(34, 16u);
        memcpy(h + 36, "data", 4); put32(40, dataBytes);
        okWrite = (fwrite(h, 1, 44, wf) == 44) &&
                  (fwrite(buf.data(), 2, (size_t)frames * 2u, wf) == (size_t)frames * 2u);
        fclose(wf);
    }

    // 从文件读回 PCM，重算哈希 —— 这是"文件内容正确"的独立证明
    unsigned long long fileHash = 0;
    long long fsz = 0;
    int gotFrames = 0;
    std::vector<short> back;
    FILE* rf = fopen(kPath, "rb");
    if (rf) {
        unsigned char hh[44];
        if (fread(hh, 1, 44, rf) == 44) {
            const u32 dsz = (u32)(hh[40] | (hh[41] << 8) | (hh[42] << 16) | ((unsigned)hh[43] << 24));
            back.resize(dsz / 2);
            if (fread(back.data(), 2, back.size(), rf) == back.size()) {
                gotFrames = (int)(back.size() / 2);
                fileHash = FnvPcm(back.data(), (size_t)gotFrames);
            }
        }
        fseek(rf, 0, SEEK_END); fsz = ftell(rf); fclose(rf);
    }

    const bool same = (memHash == fileHash) && (gotFrames == frames);
    printf("PS1 demo wav: frames=%d file=%lld memHash=%016llX fileHash=%016llX same=%d write=%d\n",
           frames, fsz, memHash, fileHash, (int)same, (int)okWrite);
    return (okWrite && same) ? 0 : 2;
}
