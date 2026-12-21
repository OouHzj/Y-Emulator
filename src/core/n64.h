// ============================================================================
// n64.h —— ★ 第 159 轮：N64 核心起步（CPU 骨架）
//
//   范围（本轮）：ROM 头识别、4MB RDRAM、MIPS III 解释器（常用 ~60 条指令）、
//   VI 输出一块 320×240 的 RGB565 画面（先用"把 RDRAM 前 320*240*2 字节当像素"这种
//   **明确标注的临时口径**，真正的 RDP 光栅化在下一轮）。
//
//   刻意不做：RDP/三角形、音频 AI、控制器、PI/游戏卡 DMA、TLB。
//   口径：跑不了的指令**计数并报错一次**（不静默跳过），方便定位"卡在哪条指令"。
// ============================================================================
#pragma once
#include <string>
#include <vector>

#include "core_api.h"

class N64Core : public IEmulatorCore {
public:
    N64Core();

    const char* CoreName() const override { return "n64"; }   // 与其他核一致用小写（日志/闸门按它匹配）
    bool LoadROM(const std::string& path, std::string& err) override;
    void Reset() override;
    void RunFrame() override;

    int ScreenWidth() const override { return 320; }
    int ScreenHeight() const override { return 240; }
    const u16* GetScreen(int which) const override { return which == 0 ? fb_.data() : nullptr; }
    // R1248: AI 输出（此前 n64 是唯一没有 PopAudio 的核）
    int PopAudio(short* dst, int maxPairs) override { return PopOut(maxPairs, dst); }
    int SampleRate() const override { return 32000; }   // AI 常用档

    void SetInput(const InputState& in) override { pad_ = in.keymask; }

    int CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override {}

    bool SaveState(std::vector<u8>& out) override;
    bool LoadState(const std::vector<u8>& in) override;

    double LastFrameMs() const override { return 0.0; }

    // ---- 给考卷用 ----
    void SetPc(uint32_t p) { pc_ = p; }

    // ================= ★ R1369：CP0 中断（此前 irq/cp0/cause 计数全 0）=================
    //   Status bit0 = IE 全局使能、bit10-15 = IM 硬件中断掩码
    //   Cause  bit10-15 = IP 挂起（由 MI 驱动）、bit8-9 = 软件中断
    //   EPC    异常返回地址
    u32 cp0Status = 0;
    u32 cp0Cause  = 0;
    u32 cp0Epc    = 0;
    u32 miIntr    = 0;               // 0xA430000C：硬件中断挂起（bit0=SP 1=SI 2=AI 3=VI 4=PI 5=DP）
    u32 miIntrMask = 0;              // 对应掩码
    u64 irqTaken = 0;                // 已进入中断的次数（考卷/诊断用）
    static constexpr u32 kExcVec = 0x80000180u;
    // 中断是否应当取
    bool IrqPending() const { return (cp0Status & 1) != 0 && (cp0Cause & cp0Status & 0x0000FF00u) != 0; }
    void MiRaise(u32 bits) { miIntr |= bits; SyncCauseFromMi(); }
    void MiAck(u32 bits) { miIntr &= ~bits; SyncCauseFromMi(); }
    void SyncCauseFromMi();          // MI 挂起/掩码 → Cause.IP
    bool CheckInterrupt();           // 条件满足则取异常（压 EPC、跳 kExcVec）
    uint32_t Pc() const { return pc_; }
    uint64_t Gpr(int i) const { return (i >= 0 && i < 32) ? gpr_[i] : 0; }
    void SetGpr(int i, uint64_t v) { if (i > 0 && i < 32) gpr_[i] = v; }
    // R1260: 通用内存访问（金手指自由文本码）
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return rdram_[a & 0x7FFFFF]; }
    void wr8(u32 a, u8 v) override { Wr8(a, v); }
    u16  rd16(u32 a) override {
        return (u16)(rdram_[a & 0x7FFFFF] | ((u16)rdram_[(a + 1) & 0x7FFFFF] << 8));
    }
    void wr16(u32 a, u16 v) override { Wr16(a, v); }

    uint8_t* Rdram() { return rdram_; }
    int64_t Steps() const { return steps_; }
    int BadOps() const { return badOps_; }
    const char* LastBadOp() const { return lastBad_.c_str(); }
    // 从 pc 起跑 n 条指令（考卷直接驱动，不推进帧）
    void RunSteps(int n);

    // ★ 第 451 轮：RDP 的**考卷/调试**接口（正常模拟路径不经过这里）
    void RdpTestRun(uint32_t start, uint32_t end) { rdpStart_ = start; rdpEnd_ = end; RdpProcess(); }
    int  RdpBadCount() const { return rdpBad_; }
    int  TexRectCount() const { return texRectCount_; }
    static uint16_t Modulate5551(uint16_t a, uint16_t b);   // ★ 第 457 轮：组合器调制（纯函数，考卷用）
    static uint16_t CombineAlpha(uint16_t texel, uint16_t prim, bool mul);   // ★ 第 461 轮
    int  CombMode() const { return combMode_; }
    int  CombUnsupported() const { return combUnsupported_; }
    int  AlphaMode() const { return alphaMode_; }            // ★ 第 461 轮
    uint16_t FbPixel(int x, int y) const;
    // R1347: 考卷钩子 —— AI 寄存器是 32 位写，而 Wr32 是私有的
    void AiTestWrite(uint32_t reg, uint32_t v) { Wr32(reg, v); }

private:
    void ExecOne();
    void ExecRaw(uint32_t instr, uint32_t curPc);
    uint32_t Fetch(uint32_t addr) const;
    uint8_t Rd8(uint32_t a) const;
    uint16_t Rd16(uint32_t a) const;
    uint32_t Rd32(uint32_t a) const;
    uint64_t Rd64(uint32_t a) const;
    void Wr8(uint32_t a, uint8_t v);
    void Wr16(uint32_t a, uint16_t v);
    void Wr32(uint32_t a, uint32_t v);
    void Wr64(uint32_t a, uint64_t v);
    uint32_t* Ptr32(uint32_t a);
    void Bad(const char* what, uint32_t instr);
    // ===== R1248: AI（Audio Interface）=====
    //   N64 的音频是**程序把 PCM 放进 RDRAM，再让 AI 用 DMA 取走**。
    //   所以这里不需要合成器：只需实现寄存器 + DMA + 输出环。
    u32 aiDramAddr = 0, aiLen = 0, aiControl = 0, aiStatus = 0;
    u32 aiDacRate = 0x01F4, aiBitRate = 0;
    short aiOut[8192 * 2] = {};
    int aiR = 0, aiW = 0;
    void AiDma();                              // 按当前寄存器搬一次
    int PopOut(int maxPairs, short* dst);

    void RdpProcess();
    void RdpFill(int x0, int y0, int x1, int y1, uint32_t c5551);
    void RdpTri(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t c5551);
    // ★ 第 451 轮：TEXRECT（0xE4）—— 16bpp 直取纹理矩形
    void RdpTexRect(int x0, int y0, int x1, int y1, int s0, int t0, int s1, int t1);

    void PutPixel(int x, int y, uint32_t c5551);
    uint16_t* FbPtr();

    uint8_t rdram_[8 * 1024 * 1024];      // 4MB 机器 + 余量（考卷也用这块）
    size_t rdramSize_ = 4 * 1024 * 1024;
    uint64_t gpr_[32] = {0};
    uint32_t hi_ = 0, lo_ = 0;
    uint32_t pc_ = 0x80000400;
    uint32_t nextPc_ = 0x80000404;
    bool brTaken_ = false;
    bool brNullify_ = false;
    bool brDirect_ = false;
    uint32_t brTarget_ = 0;
    uint16_t pad_ = 0;
    int64_t steps_ = 0;
    int badOps_ = 0;
    // ★ 第 160 轮：RDP（最小光栅化）
    uint32_t rdpStart_ = 0, rdpEnd_ = 0;
    uint32_t fbAddr_ = 0x00200000;      // 颜色缓冲在 RDRAM 的地址（SET_COLOR_IMAGE 可改）
    uint32_t fillColor_ = 0;            // RGBA5551
    // ★ 第 451 轮：简化纹理源（真机靠 SETTILE/SETTIMG；本项目用 0xD3 直接给 addr+width）
    uint32_t texAddr_ = 0;              // 纹理在 RDRAM 的地址（字节）
    int      texW_ = 0;                 // 纹理行宽（像素数，16bpp 每像素 2 字节）
    // ★ 第 452 轮：纹理格式（0=16bpp RGBA5551、1=CI4、2=CI8）与 TLUT 地址
    int      texFmt_ = 0;
    uint32_t tlutAddr_ = 0;
    int      texRectCount_ = 0;         // 画过多少个 TEXRECT（考卷可断言）
    // ★ 第 457 轮：组合器最小实现 —— 只支持「TEXEL0 × PRIMITIVE」一种调制
    uint32_t primColor_ = 0xFFFFFFFFu;  // SETPRIMCOLOR（5551）
    int      combMode_ = 0;             // 0 = 只用纹理色；1 = TEXEL0 × PRIMITIVE
    int      combUnsupported_ = 0;      // 不认识的组合器配置（计数，不猜）
    // ★ 第 461 轮：alpha 通道（本项目帧缓冲是 5551，alpha 只有 1 位 ⇒ 调制 = 与运算）
    int      alphaMode_ = 0;            // 0 = 透传纹理 alpha；1 = TEXEL0.alpha & PRIM.alpha
    int      cycle1Count_ = 0;          // 解析到的第二周期数（只计数，不参与混色）
    int rdpCmds_ = 0;
    int rdpBad_ = 0;
    std::string lastRdpBad_;
    std::string lastBad_;
    std::vector<u16> fb_;
    std::string romTitle_;
    std::vector<uint8_t> romCopy_;      // LoadROM 存一份；Reset() 要靠它把 ROM 重新铺回 RDRAM

    // ================= ★ R1417：AI 音频考卷钩子 =================
    //   AI DMA 成员是 private；考卷需要读**真实实现**，所以开一个窄接口，
    //   而不是把字段改成 public。（与 PsgNoiseStepForTest / DutyPat 同做法）
public:
    void  AiDmaForTest() { AiDma(); }
    int   AiWForTest() const { return aiW; }
    int   AiRForTest() const { return aiR; }
    short AiSampleForTest(int i) const { return aiOut[i & 16383]; }
    u32   AiStatusForTest() const { return aiStatus; }
    int   AiPopForTest(int maxPairs, short* dst) { return PopOut(maxPairs, dst); }
    void  AiSetAddrForTest(u32 a) { aiDramAddr = a; }
    void  AiSetLenForTest(u32 l) { aiLen = l; }
    void  AiResetRingForTest() {
        aiW = 0; aiR = 0; aiStatus = 0;
        for (int i = 0; i < 8192 * 2; i++) aiOut[i] = 0;
    }
    void  AiPutPcmForTest(u32 addr, int pairs, short l, short r) {
        for (int i = 0; i < pairs; i++) {
            const u32 a = addr + (u32)(i * 4);
            rdram_[a + 0] = (u8)(l & 0xFF);
            rdram_[a + 1] = (u8)((l >> 8) & 0xFF);
            rdram_[a + 2] = (u8)(r & 0xFF);
            rdram_[a + 3] = (u8)((r >> 8) & 0xFF);
        }
    }
};
