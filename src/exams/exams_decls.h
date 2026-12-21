// ============================================================================
// src/exams/exams_decls.h —— R1778/R1784: 拆至 src/exams/ 的考卷与测试入口声明
// ============================================================================
#pragma once

#include <cstdint>
#include <string>

// ---- 与 src/main.cpp 共享的只读查表与纯函数（R1784 供 src/exams/ 复用）----
struct Rgb565Lut {
    uint8_t r5[32], g6[64], b5[32];
    Rgb565Lut() {
        for (int i = 0; i < 32; i++) { r5[i] = (uint8_t)(i * 255 / 31); b5[i] = (uint8_t)(i * 255 / 31); }
        for (int i = 0; i < 64; i++) g6[i] = (uint8_t)(i * 255 / 63);
    }
};
struct Rgb565Lut32 {
    uint32_t v[65536];
    Rgb565Lut32(const Rgb565Lut& lut) {
        for (int i = 0; i < 65536; i++)
            v[i] = ((uint32_t)lut.r5[(i >> 11) & 31] << 16) |
                   ((uint32_t)lut.g6[(i >> 5) & 63] << 8) |
                   (uint32_t)lut.b5[i & 31];
    }
};
extern const Rgb565Lut   g_lut565;
extern const Rgb565Lut32 g_lut565_32;

int  FrameIntervalMs(bool turbo, float speed);
bool ShouldRunFrame(bool paused, int& stepReq);
void GbaApplyKeys(int fr);
bool SaveBmp32(const char* path, const uint8_t* bgra, int W, int H, bool topDown = false);
void PlaceScreenRegion(uint32_t* dst, int dstStride, const int rect[4],
                       const uint16_t* src, int sw, int sh);
std::string PadCells(const char* s, int cells);

// src/exams/audio_exams.cpp
int RunNeoGeoLoudnessExam();
int RunCps2LoudnessExam();

// src/exams/core_hw_exams.cpp (R1786)
int RunNesMapperExam();

// src/exams/nds_render_exam.cpp (R1784)
int RunGbaRwLoopbackExam();
int RunNdsRwLoopbackExam();
int RunNdsRwbLoopbackExam();
int RunNdsRenderExam();

// src/exams/gb_gba_exams.cpp (R1784)
int RunGbSelfTest(const std::string& expectPath, int maxFrames);
int RunGbaSelfTest(const std::string& expectPath, int maxFrames,
                   const std::string& shotPrefix, int savMode);
int RunColorExam();

// src/exams/ui_exams.cpp (R1784)
int RunDisplayExam();
int RunStateExam();
int RunCheatUiExam();
int RunKeymapExam();
int RunRewindExam();
int RunAudioExam();
int RunPadExam();
int RunI18nExam();
int RunThemeExam();
int RunMemExam();
int RunI18nCoverExam();

// src/exams/jvm_and_input_exams.cpp
int RunInput2PExam();
int RunPcePadExam();
int RunClassExam();
int RunEngineExam();
int RunJvmExam();
int RunZipExam();

// src/exams/sfc_core_exams.cpp
int RunSfcCase(const std::string& dir, const std::string& name);
int RunSfcCpuTest(const std::string& path, int limit, bool skipKnown = false);
int RunSpcExam();
int RunSfcSndExam();
int RunSfcVideoExam();
int RunSfcHdmaExam();
int RunSfcIrqExam();
int RunSfcSavExam();
int RunSfcStateExam();
int RunSpcDiffTest(const std::string& path);

// src/exams/n64_dos_exams.cpp
int RunN64Exam();
int RunRmsExam();
int RunDosExam();
int RunSoak(const std::string& core, const std::string& rom, int frames,
                    int sampleEvery, bool jsonOut);
int RunMdPadExam();
int RunScdSelfCheck();

// src/exams/psx_inline_exams.cpp (R1791)
int RunPsxPadExam();
int RunPsxSaveTest();
int RunPsxDemo();
int RunPsxStatus();
int RunPsxCdExam();
int RunPsxSpuExam();
int RunPsxGpuExam();
int RunPsxGteExam();
int RunPsxSample();
int RunPsxCpuExam();

// src/exams/retro_inline_exams.cpp (R1791)
int RunMdVdpExam(const std::string& mdExpect);
int RunMdZ80Exam(const std::string& mdExpect);
int RunMdPsgExam();
int RunPceExam(const std::string& mdExpect);
int RunPceVdcExam();
int RunPcePsgExam();
int RunWscExam();
int RunWscSndExam();
int RunSsExam();
int RunSsVdp2Exam();
int RunSmsStateExam();
int RunSmsExam();
int RunCps1StateExam();
int RunSsStateExam();
int RunSsCdExam();
int RunCps1Exam();
int RunSfcExam();
int RunGbRwLoopbackExam();

// src/exams/c64_exam.cpp (R1801)
int RunC64Exam();

// src/exams/android_bridge_exam.cpp (R1803)
int RunAndroidBridgeExam();

// src/exams/android_audio_exam.cpp (R1809)
int RunAndroidAudioExam();
