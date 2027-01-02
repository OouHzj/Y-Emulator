// ============================================================================
// psp.h —— 自研 Sony PlayStation Portable（PSP · .elf / .prx / .pbp / .iso / .cso）核心
//
// 架构要点（100% 原创 C++20，零外部模拟核依赖）：
//   · CPU ：MIPS32r2 Allegrex（32 GPR + 延迟槽 + HI/LO + Allegrex 位域/字节序/极值扩展
//           + COP1 单精度 FPU + VFPU 128 向量浮点寄存器（LV/SV/VADD/VSUB/VMUL/VDOT/VMMUL/VTFM/VSIN/VCOS/VIIM））
//   · 加载：原生 ELF32（ET_EXEC & ET_PSP_PRX 重定位 + .lib.stub NID 动态链接）、PBP（PARAM.SFO + DATA.PSP）、
//           ISO9660（PSP_GAME/SYSDIR/BOOT.BIN）与 CSO 透明解压
//   · 图形：2 MiB EDRAM + GE 显示列表硬件光栅器（480×272 · RGB565/5551/4444/8888 · ClearMode ·
//           2D 透传与 3D MVP 变换 · CLUT4/8 与 16×8 Swizzle 纹理贴图 · Alpha 混合 · Gouraud 三角形与精灵）
//   · HLE ：多任务协作线程调度（ThreadManForUser 线程/信号量/事件标志/回调）、sceDisplay、sceGe_user、
//           sceCtrl、sceAudio、SysMemUserForUser、IoFileMgrForUser、sceRtc、scePower
//   · 存档：虚拟 Memory Stick 电池数据 + 稀疏 4 KB 页压缩确定性即时存档
// ============================================================================
#pragma once

#include "../common.h"
#include <string>
#include <vector>

struct PSP {
    static constexpr int kScreenW = 480;
    static constexpr int kScreenH = 272;
    static constexpr int kSndRate = 44100;

    static constexpr u32 kRamBase  = 0x08000000u;
    static constexpr u32 kRamSize  = 0x02000000u; // 32 MiB User Main RAM
    static constexpr u32 kVramBase = 0x04000000u;
    static constexpr u32 kVramSize = 0x00200000u; // 2 MiB EDRAM

    static constexpr int kMaxThreads = 16;
    static constexpr int kMaxSemas   = 16;
    static constexpr int kMaxEvFlags = 16;

    // ---- MIPS32r2 Allegrex CPU + COP1 FPU + VFPU 128 状态 ----
    struct Cpu {
        u32   r[32]      = {};       // GPR (r[0] 恒 0)
        float f[32]      = {};       // COP1 单精度浮点寄存器
        float vfpu[128]  = {};       // VFPU 8 组 4×4 单精度向量寄存器
        u32   vfpuCc     = 0;        // VFPU 条件码（bits 0..5）
        u32   vfpuPfxS   = 0;        // VPFXS 源前缀
        u32   vfpuPfxT   = 0;        // VPFXT 目标前缀
        u32   vfpuPfxD   = 0;        // VPFXD 写掩码/饱和前缀
        bool  vfpuPfxSOn = false;
        bool  vfpuPfxTOn = false;
        bool  vfpuPfxDOn = false;
        u32   fcr31      = 0;        // FPU 控制/状态（bit23 = CC）
        u32   hi         = 0;
        u32   lo         = 0;
        u32   pc         = 0x08804000u;
        u32   nextPc     = 0x08804004u;
        bool  halted     = false;
        bool  vblankWait = false;
        u64   cycles     = 0;
    } cpu;

    // ---- Display / GE / Kernel HLE 状态 ----
    u32  displayFbAddr  = 0x04000000u;
    u32  displayStride  = 512u;
    u32  displayPixFmt  = 0u;       // 0=RGB565, 1=RGBA5551, 2=RGBA4444, 3=RGBA8888
    u32  vcount         = 0u;
    u32  frameCount     = 0u;
    u32  padButtons     = 0u;       // PSP SceCtrlButtons 位掩码
    u8   analogX        = 128u;
    u8   analogY        = 128u;
    u32  heapPtr        = 0x09000000u; // SysMemUserForUser 分配指针
    u32  geListsRun     = 0u;

    struct GeState {
        u32   vaddr    = 0;
        u32   iaddr    = 0;
        u32   base     = 0;
        u32   offset   = 0;
        u32   origin   = 0;
        u32   vtype    = 0;
        u32   fbp      = 0;
        u32   fbw      = 512;
        u32   zbp      = 0x00110000u;
        u32   zbw      = 512;
        u32   psm      = 0;
        u32   clearMode= 0;
        int   scisX1   = 0, scisY1 = 0, scisX2 = 479, scisY2 = 271;
        float vpScaleX = 240.0f, vpScaleY = -136.0f, vpScaleZ = 32767.0f;
        float vpOffX   = 240.0f, vpOffY   = 136.0f,  vpOffZ   = 32768.0f;
        float screenOffX = 0.0f, screenOffY = 0.0f;
        float matWorld[12] = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
        float matView[12]  = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
        float matProj[16]  = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        int   matWorldIdx  = 0, matViewIdx = 0, matProjIdx = 0;
        bool  depthTestEn  = false;
        u32   ambientColor = 0xFFFFFFFFu;
        // GE 纹理、CLUT 与 Alpha 混合状态
        bool  texEnable    = false;
        bool  alphaBlendEn = false;
        u32   blendAlpha   = 0;         // 0xDF: op[10:8], dst[7:4], src[3:0]
        u32   blendSfix    = 0;         // 0xE0
        u32   blendDfix    = 0;         // 0xE1
        u32   texAddr      = 0;         // 0xA0/0xA8 TBP0
        u32   texBufW      = 0;         // 0xA8 TBW0
        int   texW         = 1;         // 0xB8 TSIZE0
        int   texH         = 1;
        u32   texFmt       = 0;         // 0xC3 TPSM (0=565,1=5551,2=4444,3=8888,4=T4,5=T8)
        bool  texSwizzle   = false;     // 0xC2 TMODE bit0
        u32   texFunc      = 0;         // 0xC9 TFUNC
        u32   texWrap      = 0;         // 0xC7 TWRAP
        float uScale       = 1.0f, vScale = 1.0f;
        float uOff         = 0.0f, vOff   = 0.0f;
        u32   clutAddr     = 0;         // 0xB0/0xB1 CBP/CBPH
        u32   clutMode     = 0;         // 0xC5 CMODE
        u32   clut[256]    = {};        // 预解包 RGBA8888 CLUT 调色板
        // GE 硬件块传输（TRXSBP/TRXDBP/TRXKICK — sceGuCopyImage）
        u32   trxSbp = 0, trxSbw = 0, trxDbp = 0, trxDbw = 0;
        u32   trxSx = 0, trxSy = 0, trxDx = 0, trxDy = 0, trxW = 0, trxH = 0;
    } ge;

    struct AudioCh {
        bool reserved = false;
        int  sampleCnt = 735;
        int  format    = 0; // 0=Stereo, 0x10=Mono
    };

    enum ThreadState : u8 {
        TH_UNUSED   = 0,
        TH_READY    = 1,
        TH_SLEEPING = 2,
        TH_WAIT_SEMA= 3,
        TH_WAIT_EV  = 4,
        TH_DORMANT  = 5,
    };

    struct GuestThread {
        u8    state       = TH_UNUSED;
        u32   uid         = 0;
        u32   entry       = 0;
        u32   stackTop    = 0;
        int   prio        = 32;
        u32   wakeFrame   = 0;
        u32   waitUid     = 0;
        u32   waitMask    = 0;
        u32   waitMode    = 0;
        u32   waitOutAddr = 0;
        u32   r[32]       = {};
        float f[32]       = {};
        u32   hi = 0, lo = 0, pc = 0, nextPc = 0, fcr31 = 0;
    };

    struct GuestSema {
        bool used   = false;
        u32  uid    = 0;
        s32  count  = 0;
        s32  maxCnt = 1;
    };

    struct GuestEventFlag {
        bool used = false;
        u32  uid  = 0;
        u32  bits = 0;
    };

    struct KernelState {
        AudioCh        audioCh[8]         = {};
        GuestThread    threads[kMaxThreads] = {};
        GuestSema      semas[kMaxSemas]     = {};
        GuestEventFlag evFlags[kMaxEvFlags] = {};
        int            curThread          = 0;
        u32            nextUid            = 0x100u;
        u32            memBlkBase[64]     = {};
        u32            memBlkSize[64]     = {};
        u32            memBlkCount        = 0;
        u32            cbFunc[16]         = {};
        u32            cbArg[16]          = {};
        u32            cbCount            = 0;
        u32            geListCur          = 0;
        u32            geListStall        = 0;
        bool           geListActive       = false;
    } kern;

    // ---- 内存池（置于嵌套结构中，避免栈溢出并按非零 4 KB 页紧凑序列化）----
    struct MemPool {
        u8 scratch[0x4000] = {};    // 16 KB Scratchpad ($00010000)
        std::vector<u8> vram;       // 2 MiB EDRAM ($04000000)
        std::vector<u8> ram;        // 32 MiB Main RAM ($08000000)
        std::vector<u8> msSave;     // 64 KB 虚拟 Memory Stick 电池区
        bool msDirty = false;
    } mem;

    // ---- 只读载入镜像与元信息（不入即时存档）----
    struct HostFile {
        bool            open = false;
        std::vector<u8> data;
        size_t          pos  = 0;
    };
    struct RomMeta {
        std::vector<u8> elfData;    // 提取出的原始 ELF/PRX 字节（供 Reset 重载）
        std::vector<u8> isoData;    // 挂载的 ISO9660 光盘镜像（可选）
        HostFile        hostFd[8];  // 沙箱只读配套资源句柄（仅同目录素材）
        u32  entryPc    = 0x08804000u;
        u32  initGp     = 0u;
        u32  elfEndAddr = 0x09000000u;
        bool loaded     = false;
    } romMeta;
    std::string romPath;
    std::string gameTitle;

    // ---- 输出缓冲（瞬态音频环不入即时存档）----
    u16 fb[kScreenW * kScreenH] = {};
    struct AudioBuf {
        short out[16384 * 2] = {};
        int   rd = 0, wr     = 0;
        u64   total          = 0;
    } audio;

    // ---- 生命周期 ----
    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();

    // ---- 32-bit 总线读写 ----
    u8   Rd8(u32 a);
    u16  Rd16(u32 a);
    u32  Rd32(u32 a);
    void Wr8(u32 a, u8 v);
    void Wr16(u32 a, u16 v);
    void Wr32(u32 a, u32 v);

    // ---- GE / 展示 / 存档 ----
    u32  ExecuteGeList(u32 listAddr, u32 stallAddr, bool* outFinished = nullptr);
    void PresentDisplay();
    bool SerializeState(std::vector<u8>& buf, bool saving);
    bool ExportBattery(std::vector<u8>& out) const;
    bool ImportBattery(const std::vector<u8>& in);
    void ClearBatteryDirty() { mem.msDirty = false; }

    // 内容探测辅助：区分 PSP PBP/ISO 与 PS1 PBP/ISO
    static bool LooksLikePspFile(const std::string& path);

private:
    void EnsureMemAllocated();
    bool ParseContainer(const std::vector<u8>& raw, std::string& err);
    bool LoadElfIntoRam(const std::vector<u8>& elf, std::string& err);
    void ParseParamSfoTitle(const u8* data, size_t size);
    int  ResolveNidToSyscall(u32 nid) const;
    void HandleSyscall(u32 code);
    void StepCpu();
    void PushStereoSamples(const short* pcm, int pairs, int volL, int volR);

    // VFPU 辅助
    float VfpuRd(int reg, int lane, int sz) const;
    void  VfpuWr(int reg, int lane, int sz, float v);
    void  VfpuClearPrefixes();
    void  ExecVfpu(u32 ins);

    // HLE 协作多线程调度辅助
    void SaveCurThreadCtx();
    void LoadCurThreadCtx();
    bool ScheduleNextThread(bool allowCurrent);
    void WakeWaiters();

    // GE 光栅与纹理辅助
    void GeLoadClut(int blocks);
    u32  GeSampleTexel(float u, float v, bool through);
    void GeDrawPrim(int primType, int count);
    void GePutPixel(int x, int y, u16 z16, u8 r, u8 g, u8 b, u8 a);
    void GeDrawTriangle(float x0, float y0, float z0, u32 c0, float u0, float v0,
                        float x1, float y1, float z1, u32 c1, float u1, float v1,
                        float x2, float y2, float z2, u32 c2, float u2, float v2, bool through);
    void GeDrawSprite(int x0, int y0, int x1, int y1, u16 z16, u32 color,
                      float u0, float v0, float u1, float v1, bool through);
};
