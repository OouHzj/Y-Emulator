// ============================================================================
// psp.h —— 自研 Sony PlayStation Portable（PSP · .elf / .pbp / .iso / .cso）核心
//
// 架构要点（100% 原创 C++20，零外部模拟核依赖）：
//   · CPU ：MIPS32r2 Allegrex（32 GPR + 延迟槽 + HI/LO + Allegrex EXT/INS/SEB/SEH/WSBH/WSBW/BITREV/MIN/MAX/CLZ/CLO
//           + COP1 单精度 FPU ADD.S/SUB.S/MUL.S/DIV.S/SQRT.S/CVT/BC1T/F + SYSCALL HLE 分发）
//   · 加载：原生 ELF32（ET_EXEC & ET_PSP_PRX 重定位 + .lib.stub NID 动态链接）、PBP（PARAM.SFO + DATA.PSP）、
//           ISO9660（PSP_GAME/SYSDIR/BOOT.BIN）与 CSO 透明解压
//   · 图形：2 MiB EDRAM + GE 显示列表硬件光栅器（480×272 · RGB565/5551/4444/8888 · ClearMode ·
//           2D 透传与 3D MVP 矩阵变换 · Gouraud 着色三角形/精灵/线段 · 深度缓冲与裁剪）
//   · HLE ：sceDisplay / sceGe_user / sceCtrl / sceAudio / ThreadManForUser / SysMemUserForUser / IoFileMgrForUser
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

    // ---- MIPS32r2 Allegrex CPU + COP1 FPU 状态 ----
    struct Cpu {
        u32   r[32]     = {};       // GPR (r[0] 恒 0)
        float f[32]     = {};       // COP1 单精度浮点寄存器
        u32   fcr31     = 0;        // FPU 控制/状态（bit23 = CC）
        u32   hi        = 0;
        u32   lo        = 0;
        u32   pc        = 0x08804000u;
        u32   nextPc    = 0x08804004u;
        bool  halted    = false;
        bool  vblankWait= false;
        u64   cycles    = 0;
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
    u32  heapPtr        = 0x09000000u; // SysMemUserForUser 简易分配指针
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
        float matWorld[12] = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
        float matView[12]  = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
        float matProj[16]  = { 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
        int   matWorldIdx  = 0, matViewIdx = 0, matProjIdx = 0;
        bool  depthTestEn  = false;
        u32   ambientColor = 0xFFFFFFFFu;
    } ge;

    struct AudioCh {
        bool reserved = false;
        int  sampleCnt = 735;
        int  format    = 0; // 0=Stereo, 0x10=Mono
    };
    struct KernelState {
        AudioCh audioCh[8] = {};
        u32     nextUid    = 0x100u;
        u32     memBlkBase[64] = {};
        u32     memBlkSize[64] = {};
        u32     memBlkCount    = 0;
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
    struct RomMeta {
        std::vector<u8> elfData;    // 提取出的原始 ELF/PRX 字节（供 Reset 重载）
        std::vector<u8> isoData;    // 挂载的 ISO9660 光盘镜像（可选）
        u32  entryPc   = 0x08804000u;
        u32  initGp    = 0u;
        bool loaded    = false;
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
    void ExecuteGeList(u32 listAddr, u32 stallAddr);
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

    // GE 光栅辅助
    void GeDrawPrim(int primType, int count);
    void GePutPixel(int x, int y, u16 z16, u8 r, u8 g, u8 b, u8 a);
    void GeDrawTriangle(float x0, float y0, float z0, u32 c0,
                        float x1, float y1, float z1, u32 c1,
                        float x2, float y2, float z2, u32 c2);
    void GeDrawSprite(int x0, int y0, int x1, int y1, u16 z16, u32 color);
};
