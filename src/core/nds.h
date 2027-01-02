// nds.h - NDS 系统（自研精简实现，面向《牧场物语 精灵驿站》）
#pragma once
#include "cheat.h"   // ★ 第 62 轮：内置金手指模块
#include "scanner.h" // ★ 第 73 轮：扫描器（ScanHit 结构）
#include "../common.h"
#include "cpu.h"
#include "nds_3d.h"   // R1582: GE 命令 FIFO

class NDS;

// ARM9/ARM7 共用的内存视图（同一实现按 cpu 区分）
struct BusView {
    NDS* s = nullptr;
    int cpu = 0;

    u8  Read8(u32 a);
    u16 Read16(u32 a);
    u32 Read32(u32 a);
    void Write8(u32 a, u8 v);
    void Write16(u32 a, u16 v);
    void Write32(u32 a, u32 v);

    u32  IRQLine();                        // bit0=IRQ bit1=FIQ
    bool CanFastIdleSpin() const;          // 无活动定时器时，字面 B . 自旋可零误差整块跳过
    bool SWI(u32 num);                     // HLE BIOS
    void OnUndefined(u32 op, bool thumb);
    void PostException(u32 vecOfs, CPU<BusView>& c);   // 模拟 BIOS 异常桩
    void Tick(u32 cycles);                 // 每条指令推进该 CPU 的定时器（定义在 nds.cpp，此处 NDS 尚未完整定义）
};

class NDS {
public:
    // ---- 内存 ----
    alignas(4) static u8 itcm9[0x8000];     // ARM9 ITCM（与总线、快照共享同一缓冲）
    u8* mainRAM = nullptr;                 // 4MB
    u8  dtcm9[0x4000] = {};                // ARM9 DTCM（独立 16KB，基址由 CP15 c9,c1 迁移；见 cpu9.dtcmBase）
    u8  wramShared[0x8000];                // 32KB 共享
    u8  wram7[0x10000];                    // 64KB ARM7 专用
    // VRAM：真机 9 个 bank 共 656KB（A/B/C/D=128KB，E=64KB，F/G=16KB，H=32KB，I=16KB）。
    // 第 22 轮前这里是 512KB 且用 `a & 0x7FFFF` 线性映射 —— 完全没实现 VRAMCNT 的 bank 重映射，
    // 导致写 LCDC 窗口(0x068xxxxx)的数据被折回 0x06000000，主屏 BG VRAM 被 overlay 代码污染。
    u8  vram[0xA4000];                     // 656KB
    u8  pal[0x800];                        // 调色板 2KB
    u8  oam[0x800];                        // OAM 2KB
    u8  bios9[0x2000];                     // HLE 向量区（ARM9, 8KB 镜像）
    u8  bios7[0x4000];                     // HLE 向量区（ARM7, 16KB）
    u8  io[0x1000];                        // 0x04000000-0x04000FFF
    // R1582: 3D 引擎命令 FIFO（寄存器 0x04000400 区）
    NdsGeFifo geFifo;
    NdsGeRender geRender;   // R1583: GE 顶点缓存与画面
    // R1585: GE 渲染输出（SWAP_BUFFERS 时刷）
    unsigned short geFrame[256 * 192] = {};
    // R1626: GE \u547d\u4ee4\u5b57\u6d41\u7684\u6307\u7eb9\uff08\u7528\u6765\u6bd4\u8f83 ROM \u8def\u5f84\u4e0e\u56de\u653e\u8def\u5f84\uff09
    u32 geTraceHash = 2166136261u;
    u32 geTraceCount = 0;
    s32 geZbuf[256 * 192];
    int geTriDrawn = 0;
    void GeFlushAll();
    // R1593: 把 geFrame 合成到 2D 屏幕
    void GeComposite2D(unsigned short* dst, int dstW, int dstH);
    bool geCompositeOn = true;
    void GeWrite(u32 off, u32 v, int size);
    u32  GeRead(u32 off, int size);
    u32  geGxStat = 0;
    int  geVtxStage = 0;    // R1583: 0=空 1=等x 2=等y
    int  geColorStage = 0;  // R1585: 等待 COLOR 参数
    bool geVtxWantZ = false;   // R1586: VTX_16 是否带 Z
    // R1587: 3D 变换矩阵（16.16，列主序 4x4）
    s32  geMtx[16];
    int  geMtxParams = 0;      // MTX_LOAD_4x4 已收到几个参数
    bool geMtxLoading = false;
    void GeMtxIdentity();
    // R1592: 矩阵栈（8 层，top=0 是基准层）
    s32  geMtxStack[8][16];
    int  geMtxTop = 0;
    void GeMtxPush();
    bool GeMtxPop();
    int  GeVertexLight();   // R1602: 两盏灯叠加的顶点光强
    // R1603: 3D 帧时间统计
    long long geBenchNs = 0;
    int  geBenchFrames = 0;
    long long geBenchPixels = 0;
    void GeBenchReset();
    // R1594: 光照
    s32  geLightDir[3] = { 0, 0, 65536 };   // 默认指向 +Z
    s32  geLightDir2[3] = { 0, 0, 0 };   // R1602: 第二盏灯（全 0 = 关）
    int  geLightCount = 0;                 // R1602: 已收到几盏灯
    s32  geNormal[3]   = { 0, 0, 65536 };
    bool geLightOn = false;
    int  geNormalStage = 0;
    int  geLightVecStage = 0;
    // R1588: 纹理（8x8 索引 + 256 项调色板）
    unsigned char  geTex[64];
    unsigned short geTexPal[256];
    bool geTexOn = false;
    int  geTexCoordStage = 0;   // 0=空 1=等 u 2=等 v
    s32  geTexU = 0, geTexV = 0;
    s32  geVtxU = 0, geVtxV = 0;
    int  geTexParams = 0;       // R1588: TEXIMAGE 已收到几个纹素字
    bool geTexLoading = false;
    // R1590: 雾
    unsigned short geFogColor = 0;
    int geFogDensity = 0;
    int geFogStage = 0;   // R1590: 1=等 FOG_COLOR 2=等 FOG_OFFSET
    int gePolyAlpha = 31;    // R1591: 0..31
    int gePolyStage = 0;     // 1=等 POLYGON_ATTR 参数
    unsigned short geColorKey = 0;   // R1598: 0 = 关
    int geColorKeyStage = 0;
    int geOutlineN = 0;              // R1600: 0 = 关
    unsigned short geOutlineColor = 0;
    int geOutlineStage = 0;
    int geTexFilter = 0;   // R1601: 0=最近邻 1=双线性
    int geTexFilterStage = 0;
    s32  geVtxX = 0, geVtxY = 0, geVtxZ = 0;
    // ★ 第 25 轮新增：引擎 B（下屏）I/O。此前 ARM9 对 0x04001000-0x04001FFF 的读写被整段丢弃，
    // 导致下屏 DISPCNT/BGxCNT/滚动寄存器的配置全部丢失（游戏确有写引擎 B 调色板）。
    u8  ioB[0x1000];                       // 0x04001000-0x04001FFF（引擎 B，仅 ARM9）
    // ================= ★ 第 55 轮：扫描线级 PPU 寄存器锁存 =================
    // 背景（第 54 轮结论）：本作在**帧 38..63** 用效果例程 `0x020EBB4C` **按扫描线**改写
    //   `WIN0H/WININ/WINOUT` + `DISPCNT` 位13 + `BG2CNT`/`BG2` 滚动 ⇒ 是**扫描线级**的擦除式过渡；
    //   而本渲染器是"帧末整体渲染"（每帧只渲染一次），帧末快照无法表达它。
    // 做法：把 PPU 寄存器窗口 **0x000..0x06F**（`DISPCNT`/`BGxCNT`/`BGxOFS`/`WIN*`/`MOSAIC`/`BLDCNT`/`BLDY`/`MASTER_BRIGHT`）
    //   **按扫描线**各留一份字节快照（每引擎 192 行 × 0x70 字节 = 21 KB，双引擎 43 KB，跨帧复用）。
    //   · 每帧开头 `FillLineRegsAll()`：用当前（含 VBlank 期间写入的）寄存器值铺满 192 行；
    //   · 帧内任何对 0x000..0x06F 的写入 ⇒ `LatchPPU(eng,reg,v,size)`：把该寄存器字节从**当前扫描线**起传播到 191 行。
    //   · 渲染时按行取快照（`HMDS_NOLATCH=1` 可关闭锁存，退回帧末整体渲染做 A/B）。
    // ⚠️ 回归边界（本轮实测）：本作对 0x000..0x06F 的写入**只出现在帧 1..112**（`BGxCNT/BGxOFS/WIN/BLDCNT` 止于帧 65、
    //   `DISPCNT` 止于帧 112，且帧 66..112 每帧写的是**同一个值**）⇒ 锁存只可能改变**帧 1..112**，帧 113 之后逐像素不变。
    static const int kLineRegLen = 0x70;
    u8  lineReg[2][192][kLineRegLen];
    void FillLineRegsAll();                                  // 每帧开头：把当前寄存器值铺满 192 行
    void LatchPPU(int eng, u32 reg, u32 v, int size);        // 帧内写入：从当前扫描线起传播
    inline const u8* LineRegs(bool engB, int y) const { return lineReg[engB ? 1 : 0][y]; }
    u32 ReadIOB(u32 a, int size);
    void WriteIOB(u32 a, u32 v, int size);
    u8  io7[0x1000];                       // ARM7 侧 IO（部分寄存器独立）
    u8  wifi[0x10000];                     // 0x04800000-0x0480FFFF WiFi 窗口（RAM 化：游戏在此初始化 WiFi RAM）
    std::vector<u8> rom;
    std::vector<u8> save;                  // 卡带存档（512KB Flash）
    u8  firmware[0x20000] = {};            // 伪固件
    u32 firmwareSize = 0x20000;

    // 共享 WRAM 窗口映射（WRAMCNT 控制）
    u8* swram9 = nullptr;  u32 swramMask9 = 0;
    u8* swram7 = nullptr;  u32 swramMask7 = 0;
    u32 wramCnt = 0;
    void SetWRAMCnt(u32 val);

    // ---- VRAM bank 重映射（第 22 轮新增）----
    // VRAMCNT_x 位定义（与 melonDS 一致）：bit0-2 = MST，bit3-4 = OFS，bit7 = 使能。
    // vramMap 覆盖 0x06000000-0x067FFFFF（引擎 A/B 的 BG/OBJ 窗口），按 16KB 粒度建表，
    // 每项存该 16KB 页对应的物理 VRAM 偏移，0xFFFFFFFF = 该地址未映射（读 0 / 写丢弃）。
    u8   vramCnt[9] = {};
    u32  vramMap[0x200];                   // (0x06800000-0x06000000)/0x4000 = 0x200 项
    bool vramAnyMapped = false;            // 是否已有 bank 使能（无则回退线性，避免早期全黑）
    void RemapVRAM();                      // 依据 vramCnt[] 重建 vramMap[]
    int  VramMapAddr(u32 a);               // 地址 → 物理 VRAM 偏移；-1 = 未映射

    // ---- CPU ----
    CPU<BusView> cpu9, cpu7;
    BusView bus9, bus7;

    // ---- 中断 ----
    u32 ime[2] = {0, 0};                   // 0=ARM9 1=ARM7
    u32 ie[2] = {0, 0};
    u32 if_[2] = {0, 0};

    // ---- 计时 / 帧 ----
    u64 frameCount = 0;
    u64 scanlineTime = 0;
    int scanline = 0;
    // ★ 第 32 轮新增：上一处理的行号（**跨帧保留**）。
    // 旧实现用 `scanline` 自己当"上一行"（每帧开头被重置为 0），导致
    // 每帧第 0 行永远满足 "line == prevLine" 而被跳过 ⇒ DISPSTAT VCount 目标=0
    // 的匹配中断（ARM7 实体调度器把目标编成 0 时的情形）永远不触发，调度器停摆。
    int lastLine = 0;
    // DISPSTAT（0x04000004）：位0=VBlank 标志、位1=HBlank、位2=VCount 匹配，位8-15=VCount。
    // 旧实现完全没有该寄存器（读回 0）→ 游戏以"轮询 DISPSTAT 位0"等待换帧时会永久自旋
    // （第 19 轮实测：ARM9 卡在 0x020C0408 的 {LDRH r0,[0x04000004]; ANDS #1; BEQ} 环里，占 87% 时间）。
    bool  vblankFlag = false;      // VBlank 标志（扫描线 >= 192 时置位，见 RunFrame 的扫描线推进）
    bool  hblankFlag = false;      // HBlank 标志（第 21 轮新增：行内点号 >= 256 时置位）
    // ★ 第 34 轮修正：DISPSTAT 必须**按 CPU 独立**（索引 [cpu][engine]）。
    //   本作 ARM7 与 ARM9 在**同一帧**各写不同比较值（帧 151：ARM7 写 0xC52D、ARM9 写 0x8E2D）
    //   ⇒ 真机不可能是单一共享寄存器。旧实现两核共用 [engine]，于是 ARM9 的"场景拆卸"
    //   （0x020EB58C 清 bit5）会连带关掉 ARM7 的 VCount 中断 ⇒ ARM7 的 VCount 调度脚本停摆
    //   ⇒ 帧 151 后请求流断流、ARM9 的 outer=2 场景处理器（0x021381FC 等 bit3）永久空等、画面冻结。
    u16   dispstatEn[2][2] = {{0, 0}, {0, 0}};  // [cpu][engine]：engine 0=A(0x04000004)/1=B(0x04001004)
                                   //   位3-5 = VBlank/HBlank/VCount 匹配中断使能，位8-15 = VCount 比较值
    u32   frameCycles9 = 0;        // 本帧已推进的 ARM9 周期（驱动扫描线）
    // ---- PPU 时序常量（第 21 轮按真机值修正）----
    // 点时钟 5.586MHz；每线 355 点、每帧 263 线；ARM9 = 12 周期/点，ARM7 = 6 周期/点
    static const u32 kDotsPerLine  = 355;
    static const u32 kLinesPerFrame= 263;
    static const u32 kCyPerDot9    = 12;                              // ARM9 周期/点
    static const u32 kCyPerLine9   = kCyPerDot9 * kDotsPerLine;       // 4260
    static const u32 kCyPerFrame9  = kCyPerLine9 * kLinesPerFrame;    // 1,120,380
    u32 cyclesPerFrame = kCyPerFrame9;

    // ---- ★ 第 54 轮：窗口/马赛克有关寄存器的「帧内写入」跟踪 ----
    // 背景（本轮新结论）：本作在**帧 38..64** 把 DISPCNT 写成 `0xC0212C50`（**位13=1 ⇒ WIN0 使能**），
    // 且效果例程 `0x020EBB4C` 会**等待 VCount 到指定扫描线**后逐段改写 WIN0H/WININ/WINOUT 与 DISPCNT 位13
    // ⇒ 这是**扫描线级**的窗口效果（不是"窗口从未启用"，**订正 §38**）。
    // 但本渲染器是**帧末整体渲染**（每帧只渲染一次，见 RenderEngine 注释），**无法还原帧内窗口变化**：
    // 帧末快照里 WIN0H=0 ⇒ 窗口退化为空 ⇒ 会把 BG3 整帧遮掉，比现状更差。
    // ⇒ 记录"本帧窗口相关寄存器是否在**可见区**（scanline<192）被写过"，据此对窗口应用做兜底
    //   （见 RenderEngine 的 winMidFrame 判定；HMDS_WIN=1 可强制应用、HMDS_WIN=0 可彻底禁用）。
    // ⚠️ 第 55 轮起：逐扫描线锁存（`lineReg`）生效后，窗口已能正确表达帧内变化 ⇒ 本兜底**默认不再启用**
    //   （仅 `HMDS_WIN_MIDGUARD=1` 或 `HMDS_NOLATCH=1` 时启用；见 RenderEngine 的 guard 判定）。
    int  winWrLine   = -1;         // 本帧首次「窗口相关写入」所在扫描线（-1 = 无）
    bool winMidFrame = false;      // 本帧窗口相关寄存器在可见区被写过 ⇒ 帧末快照不可信
    int  winWrCnt    = 0;          // 本帧窗口相关写入次数（诊断用）
    void NoteWinWrite(const char* what, int line);   // 记录一次窗口相关写入

    // ---- 定时器 ----
    struct Timer { u16 reload = 0, counter = 0; u32 prescaler = 0; u32 sub = 0; bool enable = false, irq = false, running = false, cascade = false; } timers[2][4];   // ★ R1392: +cascade（CNT bit2）
    u8 timerActiveMask[2] = {0, 0};   // R1817: 活跃非级联定时器位掩码（加速 BusView::Tick 快速路径）
    inline void SyncTimerMask(int cpu) {
        u8 m = 0;
        for (int t = 0; t < 4; t++) {
            if (timers[cpu][t].enable && !timers[cpu][t].cascade) m |= (u8)(1u << t);
        }
        timerActiveMask[cpu] = m;
    }

    // ---- DMA ----
    struct DmaChan {
        u32 src = 0, dst = 0, cnt = 0;
        bool enable = false;
    } dma[2][4];

    // ---- IPC FIFO ----
    u32 fifo[2][16] = {};                  // fifo[cpu] = 该 CPU 发出的数据（对方接收）
    int fifoCount[2] = {0, 0};
    u32 fifoLast[2] = {0, 0};              // 空读时返回的上次数据
    u16 ipcSync[2] = {0, 0};               // IPCSYNC 寄存器（每 CPU）
    u16 ipcFifoCtrl[2] = {0, 0};           // IPCFIFOCNT 寄存器（每 CPU）

    // ================= ★ 第 62 轮：内置金手指/作弊模块 =================
    //   形态 = 模拟器**内置模块**（docs/CHEAT_MODULE.md）：`usrcheat.dat` 读取器 + AR/R4 码解释器；
    //   本轮先做"数据 + 解释器 + 干跑验证"，下一轮接"帧边界补丁层 + 一键开关 + 持久化"。
    CheatEngine cheat;
    int  cheatApplyFrom = -1;                 // >=0 表示从该帧起每帧应用已启用条目
    struct CheatMemImpl : CheatMem {          // ARM9 视角的内存适配器
        NDS* n;
        explicit CheatMemImpl(NDS* p) : n(p) {}
        uint8_t  rd8 (uint32_t a) override { return (uint8_t)(n->ReadMem(0, a, 1) & 0xFF); }
        uint16_t rd16(uint32_t a) override { return (uint16_t)(n->ReadMem(0, a, 2) & 0xFFFF); }
        uint32_t rd32(uint32_t a) override { return n->ReadMem(0, a, 4); }
        void wr8 (uint32_t a, uint8_t v)  override { n->WriteMem(0, a, v, 1); }
        void wr16(uint32_t a, uint16_t v) override { n->WriteMem(0, a, v, 2); }
        void wr32(uint32_t a, uint32_t v) override { n->WriteMem(0, a, v, 4); }
        uint32_t keyInput() override { return n->keyInput; }
    } cheatMem { this };
    CheatEngine::State cheatState;             // 解释器运行状态（偏移/条件/循环栈）

    // ---- 卡带访问 ----
    u32 romCnt = 0;
    u8  cardCmd[8] = {};                   // 卡带命令缓冲（0x040001A8-AF，内存镜像：游戏逐字节 STRB 写入）
    // （第 24 轮删除 cardB8FirstRead：0xB8 引导校验读不再特例返回 0，见 nds.cpp 说明）
    bool romReadZero = false;              // 传输中但数据无效（返回 0）：warm-up 读使用，仍按长度正常收尾
    u32 romReadPos = 0;
    bool romReadActive = false;
    u32 romDataLatch = 0;
    int romBlockRemaining = 0;             // 剩余可读字节数
    // 第 25 轮：卡带读统计（判断"游戏是否在无限扫描 ROM"）。
    // 曾因日志上限 4000 条无法看清总量，故加永不清零的计数器。
    u64 cardCmdCount = 0;                  // 卡带命令总数（含 0xB8）
    u64 cardReadBlocks = 0;                // 读类命令（0xB7/0x00/0xB8）计数
    u32 cardFirstAddr = 0;                 // 首个读地址
    u32 cardLastAddr = 0;                  // 最近读地址
    u32 cardMaxAddr = 0;                   // 最大读地址
    u64 cardBytes = 0;                     // 累计读字节

    // ---- 显示内存写活动统计（第 25 轮）----
    // 用于判断"画面何时停更"：若末次 VRAM 写远早于测试结束帧，即画面冻结。
    u64 vramWrites = 0, palWrites = 0, oamWrites = 0;
    u32 vramLastFrame = 0, palLastFrame = 0, oamLastFrame = 0;
    u32 vramBucket[64] = {};               // 每 64 帧一桶（最多 4096 帧）
    void OnDispWrite(u32 a);

    // ---- ARM9 数学单元（除法 / 开方 0x04000280-0x040002BF）★ 第 25 轮新增 ----
    // 游戏（SDK 除法助手，PC 0x02147530-0x02147BE0）高频读写该区；此前完全未实现
    // ⇒ DIV_RESULT/DIVREM_RESULT/SQRT_RESULT 恒为 0，游戏算术全错
    //（实测：0xFFF66000/0x60 应得 -6570，原来返回 0）。本模拟器同步完成（写入即算完）。
    u16 divCnt = 0, sqrtCnt = 0;
    u32 divNumer[2] = {}, divDenom[2] = {}, divQuot[2] = {}, divRem[2] = {};
    u32 sqrtRes = 0, sqrtVal[2] = {};
    void DivDone();
    void SqrtDone();

    // ---- I/O 访问直方图（第 25 轮调试）----
    u32 ioReadHist[2][0x1000] = {};
    u32 ioWriteHist[2][0x1000] = {};
    bool ioHistOn = false;

    // ---- RTC（0x04000138，ARM7 专用串行位操作总线）★ 第 25 轮新增 ----
    // 依据：本游戏 ARM7 在 0x023D5EC0/0x023D5F00/0x023D5F34 处位操作该寄存器
    //（0x72=置 bit1/4/5/6，0x74=clk0，0x76=clk1，0x75/0x77=data1），每帧约 4 次。
    // 此前完全未实现 ⇒ 读回 0 ⇒ 游戏拿不到有效日期（牧场物语强依赖时钟）。
    // 位定义（GBATEK/melonDS 4000138h）：bit0=数据 bit1=时钟 bit2=片选 bit4=方向(1=写)。
    // 时序严格照搬 melonDS RTC::Write：CS 上升沿开始传输；**采样发生在时钟拉低的写入上**；
    // 命令字节 bit7=1 表示读（按 CurCmd&0x70 选寄存器），否则为写。
    u16  rtcIO = 0;                       // 返回给 CPU 的影子值（bit0 = 当前数据位）
    u8   rtcInput = 0;   u32 rtcInputBit = 0, rtcInputPos = 0;
    u8   rtcOutput[8] = {}; u32 rtcOutputBit = 0, rtcOutputPos = 0;
    u8   rtcCurCmd = 0;
    u8   rtcStatus1 = 0, rtcStatus2 = 0;
    void RtcReset();
    void RtcWrite(u16 v);
    u16  RtcRead() const { return rtcIO; }
    void RtcByteIn(u8 b);

    // ---- SPU（0x04000400-0x040004FF，ARM7 专用）★ 第 26 轮新增 ----
    // 依据（本轮反汇编坐实，勿删）：
    //   * ARM7 忙位查询函数 `0x037FE7B0` 的机器码为
    //     `MOV r0,r0,LSL#4; ADD r0,r0,#0x04000000; LDRB r0,[r0,#0x403]; ANDS r0,r0,#0x80`
    //     ⇒ 它读 **0x04000400 + ch*0x10 + 3 字节** 并测 **bit7（= CNT 的 bit31）**，
    //       即"该通道是否仍在发声"（start/busy 位）。调用者 `0x03801C00` 对 ch=0..15 全查。
    //   * 启动通道：驱动在 `0x037FFE24` 用 **STRB 0xC8** 写 0x04000400+ch*0x10+3（bit7=启动）。
    //   * 通道块 16 字节布局（实测写入）：+0=CNT(32b) +4=源地址(32b，指向主存) +8/+A=16b 定时/循环
    //     +C=32b；SOUNDCNT 区（0x400-0x40F）在 SDK 里就是"通道 0"的块（忙位查询同样覆盖 ch=0）。
    // 真机 start 位在播放结束时自动清零；本模拟器原先默认分支"原样存回" ⇒ bit31 恒为 1
    // ⇒ 驱动认为**全部 16 个通道永久忙**（实测：查询 5000 次/通道/960 帧恒为 1），
    // 音乐/音效的状态机因此永远等不到"通道空出"。这里实现最小 SPU：start 位自清 + 通道忙计时。
    u8  spuChBlk[16][16] = {};             // 16 个通道块（每块 16 字节；bit31 不在存储里保留）
    u32 spuChBusy[16] = {};                // 剩余发声周期（ARM7 周期；>0 = 忙 = start 位读回 1）
    u32 spuStartCnt = 0;                   // 统计：被启动的通道次数
    // ================= ★★★ 第 60 轮：SPU 采样合成 + 16 通道混音 + 输出 =================
    // 寄存器布局（melonDS/GBATEK「DS Sound」；每通道 0x10 字节）：
    //   +0x0 CNT(4)  +0x4 SAD(4，采样数据地址)  +0x8 TMR(2，定时)  +0xA PNT(2，播放位置)  +0xC LEN(4，长度/4 字节字)
    // CNT 位域（本实现采用；GBATEK 口径）：位0-6 = 音量乘数(0..127)、位8-9 = 音量分频(0=/1,1=/2,2=/4,3=/8)、
    //   位10-11 = 保持/循环(1=无限循环)、位24-26 = 格式(0=PCM8,1=PCM16,2=IMA-ADPCM)、位27 = 启动。
    //   ⚠️ 现状：**启动判定沿用第 26 轮的"位31"**（本作写的 CNT 高字节为 0xC8/0xD0，位31 恒 1）⇒ 时序行为与旧版完全一致；
    //   采样率 = 33513982/(2*(0x10000-TMR))（TMR 为负值 ⇒ 倒计数语义），本作实测 TMR ∈ {0xFD04..0xFF41}。
    // 输出：以 32768 Hz 立体声混合进 `spuOut`（环形缓冲），`--wav` 可导出；**忙位时序保持旧行为不变**（避免 ARM7 时序回归）。
    struct SpuChan {
        bool  active = false;
        u32   pos = 0;          // 已播放字节数（相对 SAD）
        int   last = 0;         // 最后一次采样值（8 位精度）
        bool  isAdpcm = false, adpcmHigh = false; int adpcmIndex = 0, adpcmHeader = 0, adpcmPred = 0;
        u32   acc = 0;          // 采样推进累加器（ARM7 周期）
    } spuChan[16];
    static const int kSpuOutRate = 32768;
    static const int kSpuOutCap  = 32768 * 8;     // 环形缓冲 8 秒
    s16  spuOut[kSpuOutCap * 2] = {};            // 交错立体声
    int  spuOutWr = 0, spuOutRd = 0;             // 环形缓冲写/读指针（样本帧）
    u32  spuMixAcc = 0;                          // 混音推进累加器（ARM7 周期）
    u32  spuSamples = 0;                         // 已产出的样本帧总数
    int  spuChanActiveMax = 0;                   // 统计：同时活跃通道峰值
    void SpuMix(u32 cycles);                     // 生成采样并混音
    void SpuChanInit(int ch);                    // 按当前寄存器启动一个通道的播放
    u8   SpuMemRead(u32 a);                      // 采样数据读（主存/共享 WRAM）
    // R1266: 分项计时（诊断用，默认关闭）
    bool perfDetail = false;
    unsigned long long perfArm9Ns = 0, perfArm7Ns = 0;
    unsigned long long perfSpuNs = 0, perfRenderNs = 0;
    void PerfReset() { perfArm9Ns = perfArm7Ns = perfSpuNs = perfRenderNs = 0; }

    void SpuWrite(u32 reg, u32 v, int size);
    u32  SpuRead(u32 reg, int size);
    void SpuTick(u32 cycles);              // 每 chunk：递减忙计时 + 采样/混音

    // ---- 卡带 SPI / 存档 ----
    u16 spiCnt = 0;

    u32 spiCmd = 0;
    int spiCmdBits = 0;
    u8  spiOutBuf[8] = {};
    u32 spiOut = 0;
    // ================= ★ 第 66 轮：AUX SPI 备份存储（卡带存档）=================
    //   ★ 与固件 SPI（`0x1C0 SPICNT` / `0x1C2 SPIDATA`）是**两条独立总线**：
    //     `AUXSPICNT`(0x040001A0) bit15=使能、bit13=**保持片选**（hold，命令序列期间保持选中）；
    //     每次写 `AUXSPIDATA`(0x040001A2) = **一次 8 位传输**，芯片按命令字节推进内部状态机。
    //   片选释放（写 AUXSPICNT 时 bit13 落 0 或 bit15 落 0）⇒ 命令状态机复位（`saveWriteEnable` 保留，
    //   与真实 SPI Flash 一致：WEL 由 WREN 置位、由"写/擦完成"或断电清除，不因片选抬升而清）。
    //   ★ 本轮之前：`SaveSPI()` 是**死代码**（从未被调用），`save` 也从未落盘 ⇒ 游戏无法存档。
    u8  saveCmd = 0;
    bool saveWriteEnable = false;
    u32 saveAddr = 0;
    int saveState = 0;          // 0=命令 1=地址 2=写数据 3=RDSR 4=WRSR数据 5=单字节应答 6=RDID
    int saveAddrLen = 3;        // 本命令的地址字节数
    // ★ 地址字节数**独立于容量**：实测本作启动探测固定发 **3 字节地址**（Flash 协议）；
    //   若按容量推导（32 KB → 2 字节）会与游戏失步。默认 3，`--sav-addr <n>` / `HMDS_SAV_ADDR` 可调。
    int saveAddrBytesCfg = 3;
    int saveCnt = 0;            // 通用计数（地址字节数 / RDID 序号）
    bool saveDummy  = false;    // 0x0B 快读：地址后 1 个 dummy 字节
    bool saveHoldPrev = false;  // 上一次 AUXSPICNT 是否处于"保持片选"态（用于识别片选释放）
    bool saveDirty  = false;    // 有写入/擦除 ⇒ 退出时需落盘
    std::string savePath;       // .sav 路径（空 = 不落盘）
    std::string saveTypeName = "FLASH";   // FLASH / EEPROM（诊断用）
    int  saveWrBytes = 0;       // 统计：累计写入字节
    int  saveEraseOps = 0;      // 统计：累计擦除次数
    int  saveReadBytes = 0;     // 统计：累计读出字节
    int  saveXferDisabled = 0;  // 统计：总线未使能时被丢弃的 AUXSPIDATA 写
    // ★ 第 73 轮：扫描验证钩子（候选地址写监视；ScanHit/判定函数在 scanner.{h,cpp}，由 WriteMem 调用）
    bool scanWatchOn = false;               // --scan-verify 时装 true
    std::vector<ScanHit> scanHits;          // 命中记录（上限 4096）
    int  saveReadIdx = 0;       // 诊断：本次读命令已回传的字节数（前 16 字节入日志）
    int  saveResync = 0;        // 统计：应答态直接收到新命令字节 ⇒ 重新同步次数（>0 = 游戏不抬升片选）
    bool SaveAuxTransfer(u8 out, u8* in);   // 一次 8 位传输；返回 true 表示芯片被选中响应
    void SaveAuxSelect(int auxspicnt);      // AUXSPICNT 写入后调用：处理片选释放 ⇒ 状态机复位
    int  SaveAddrBytes() const;             // 地址字节数（= saveAddrBytesCfg，默认 3）
    bool SaveLoadFile(const std::string& path);
    // ★ 第 70 轮：即时存档/读档（整机快照；ROM/.sav/金手指配置不入档，见 nds_state.cpp 头注）
    bool SaveState(const std::string& path, std::string& err);
    bool LoadState(const std::string& path, std::string& err);
    // R1857: 纯内存即时存档/读档（零磁盘临时文件 I/O，彻底消除倒带每秒 5MB 写盘卡顿）
    bool SaveStateMem(std::vector<u8>& out);
    bool LoadStateMem(const std::vector<u8>& in);
    bool SaveWriteFile(const std::string& path);
    bool SaveSelfTest();                    // 设备自检（WREN/写/读回/擦除），不依赖游戏进程

    // ---- 输入 ----
    u16 keyInput = 0x0FFF;                 // 1=松开（NDS 原生语义），我们保存"未按下"位
    // EXTKEYIN(0x04000136) 位定义 —— 依据 GBATEK《DS Keypad》4000136h（1=松开/未触发）：
    //   bit0 X     bit1 Y     bit2 未知(置1)   bit3 DEBUG键
    //   bit4/5 未知(置1)      bit6 笔按下(0=按下)   bit7 合盖(0=开盖,1=合盖)
    //   bit8-15 = 0
    // ⇒ 正常开盖且全部松开 = 0x007F，与 melonDS 复位初值 KeyInput=0x007F03FF 的高半字一致。
    // 更正记录：第 19 轮曾用 0x00C0 —— 低 6 位=0 等于"X/Y/DEBUG 键恒按下"，且 bit7=1 等于
    // "盖子合上"，两者都与真机不符。现按 GBATEK + melonDS 双源更正为 0x007F。
    u16 extKeyInput = 0x007F;
    bool touching = false;
    bool lidClosed = false;                // 合盖（EXTKEYIN bit7，1=合盖）
    int touchX = 0, touchY = 0;

    // ---- 调试统计 ----
    u64 instrCount9 = 0, instrCount7 = 0;
    u32 lastSWI = 0;
    u32 intrWaitMask[2] = {0, 0};

    // ---- ROM 信息 ----
    bool loaded = false;
    std::string romTitle, gameCode;
    u32 arm9RomOff = 0, arm9Entry = 0, arm9Ram = 0, arm9Size = 0;
    u32 arm7RomOff = 0, arm7Entry = 0, arm7Ram = 0, arm7Size = 0;

    // ---- 接口 ----
    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();
    void RenderScreens(u16* top, u16* bottom);   // 帧缓冲输出（RGB565）
    // ★ 第 25 轮：单屏 2D 合成（文本 BG + OBJ）。
    // ★ 第 56 轮：新增**行范围**参数 [yA,yB) ⇒ 可只渲染若干行（默认整帧）。
    void RenderEngine(u16* out, bool engB, int yA = 0, int yB = 192);

    // ================= ★ 第 56 轮：逐扫描线渲染（真·扫描线架构）=================
    // 背景：第 55 轮用"逐行寄存器快照"让**寄存器**按行取值，但**显存内容（VRAM/OAM/PAL）仍是帧末值**。
    //   第 56 轮实测：本作 VRAM bank A 在帧 40→66 之间**每帧都在变**（含 BG2 地图区 0x3000）⇒ 帧末内容 ≠ 该行当时的内容。
    // ⇒ 正解 = **在扫描线推进时渲染"刚结束的那一行"**（melonDS 的软件渲染模型）：此时寄存器与显存内容都恰好是
    //   "该行当时"的状态，两者的帧内变化问题一并解决。
    //   · 默认：`perLine` 模式（RunFrame 内逐行渲染到 `screenTop/screenBot`）；
    //   · `HMDS_NOLATCH=1`：退回"帧末整体渲染 + 帧级寄存器"（= 第 52..54 轮行为，供 A/B）；
    //   · `HMDS_LINELATCH=1`：退回"帧末整体渲染 + 逐行寄存器快照"（= 第 55 轮行为，供 A/B）。
    u16  screenTop[256 * 192];       // 上屏（引擎 A）已合成输出
    u16  screenBot[256 * 192];       // 下屏（引擎 B）已合成输出
    int  lineRendered = -1;          // 本帧已渲染到的可见行（诊断/兜底）
    void RenderLineAll(int y);       // 渲染一条可见行（两引擎）

    // ★ 第 57 轮：**调色板 → RGB565 缓存**（键 = `palWrites` 计数，任何写路径都会自增）
    //   逐扫描线渲染每帧调用 RenderEngine 384 次 ⇒ 每像素"2 次调色板字节读 + Pal2RGB565"的开销被放大 384 倍；
    //   改为每引擎一份 512 项（前 256 = BG 调色板、后 256 = OBJ 调色板）RGB565 表，仅在调色板被写后重建。
    u16  pal565[2][512];
    u64  pal565Gen[2] = { ~0ULL, ~0ULL };

    // R1817: OAM 优先级分桶缓存（键 = oamWrites，逐扫描线渲染不再每行重扫 128 条 OAM）
    u8   oamBuckCache[2][4][128] = {};
    int  oamBuckNCache[2][4] = {};
    u64  oamBuckGen[2] = { ~0ULL, ~0ULL };

    u8   VramByte(u32 a);                        // 经 VRAM bank 映射读一字节
    // R1857: BG/OBJ 窗口（0x06000000..0x067FFFFF）内联快路径，消除逐行渲染每帧 50,000+ 次跨编译单元调用
    inline int VramMapAddrFast(u32 a) const {
        if (__builtin_expect(a >= 0x06000000u && a < 0x06800000u, 1)) {
            if (__builtin_expect(!vramAnyMapped, 0)) return (int)(a & 0x7FFFFu);
            const u32 m = vramMap[(a - 0x06000000u) >> 14];
            return (m == 0xFFFFFFFFu) ? -1 : (int)(m + (a & 0x3FFFu));
        }
        return -1;
    }

    // 供 BusView 调用
    u32 ReadMem(int cpu, u32 a, int size);
    void WriteMem(int cpu, u32 a, u32 v, int size);
    u32  ReadIO(int cpu, u32 a, int size);
    u32  ReadIORaw(int cpu, u32 a, int size);   // 第 25 轮：不含"读监视"的原始实现
    void WriteIO(int cpu, u32 a, u32 v, int size);
    u32  ReadCart(int cpu, u32 a, int size);
    void HandleRomCnt(int cpu, u32 val);
    u32  ReadRomData(int cpu = 0);
    void UpdateIRQ(int cpu);
    u32  GetIRQHandler(int cpu);
    void RaiseIRQ(int cpu, u32 flags);
    void DMAStart(int cpu, int ch);
    void DMATriggerMode(int cpu, int mode);   // ★ R1384：按 bit27-29 触发 VBlank/HBlank DMA
    void DMATriggerCart(int cpu);             // 卡带 Slot-1 DMA（ARM9 mode 5 / ARM7 mode 2）
    void DMAFinish(int cpu, int ch);
    void RunTimers(int cpu, u32 cycles);
    void RunTimerSlow(int cpu, int t);        // R1857: 仅在多周期或定时溢出时调用（热路径由 BusView::Tick 内联）
    bool HleSWI(int cpu, u32 num);
    void SPITransfer(int cpu, u8 out, u8* in);
    void SPIReset(int cpu);
    void SetupHleBios();
    // R1869: 真机 NDS ARM7(16KB) / ARM9(4KB) BIOS 与 128KB/256KB 固件静态热挂载（零新增 struct NDS 字段）
    static bool LoadBios7Buffer(const u8* data, size_t size);
    static bool LoadBios7File(const char* path);
    static bool LoadBios9Buffer(const u8* data, size_t size);
    static bool LoadBios9File(const char* path);
    static bool LoadFirmwareBuffer(const u8* data, size_t size);
    static bool LoadFirmwareFile(const char* path);
    static void ClearBios7();
    static void ClearBios9();
    static void ClearFirmware();
    static void ClearBiosFiles();
    static bool HasBios7();
    static bool HasBios9();
    static bool HasFirmware();
    void SetKeyMask(u16 mask) { keyInput = mask; }
    void SetTouch(bool on, int x, int y) { touching = on; touchX = x; touchY = y; }
    // 调试统计（第 16 轮：定位双核卡死形态）
    int swiHist[2][256] = {};
    int irqCount[2] = {};
    int irqBySrc[2][32] = {};    // 第 20 轮：按中断源统计 RaiseIRQ 次数（定位"该来没来"的中断）
    // 第 19 轮 IPC 探针：判定"发送重试循环"的真实成因（空读置错误位 / 队列满 / 未使能）
    u32 ipcRxEmptyCnt[2] = {};      // 读空接收队列次数（每次会置错误位 bit14）
    u32 ipcSendCnt[2] = {};         // 写 IPCFIFOSEND 次数
    u32 ipcSendErrCnt[2] = {};      // 其中"因错误位/队列满而未真正入队"的次数
    u32 ipcSendOffCnt[2] = {};      // 其中"位15 未使能"而丢弃的次数
    int haltCount[2] = {};
};

// ============================================================================
// R1817: BusView 热路径内联实现（消除每条 ARM9/ARM7 指令 3–5 次跨编译单元调用，
//   100% 保持 ReadMem/WriteMem/IRQLine/RunTimers 逐位语义一致，NDS 双哈希零漂移）
// ============================================================================
inline bool BusView::CanFastIdleSpin() const
{
    return s->timerActiveMask[cpu] == 0u;
}

inline void BusView::Tick(u32 cycles)
{
    u32 m = s->timerActiveMask[cpu];
    if (__builtin_expect(m == 0, 1)) return;
    NDS::Timer* tms = s->timers[cpu];
    do {
        const int t = __builtin_ctz(m);
        m &= m - 1u;
        NDS::Timer& tm = tms[t];
        if (__builtin_expect(tm.cascade, 0)) continue;
        const u32 sub = tm.sub + cycles;
        const u32 ps = tm.prescaler ? tm.prescaler : 1u;
        if (__builtin_expect(sub < ps, 1)) {
            tm.sub = sub;
            continue;
        }
        if (__builtin_expect(cycles == 1u && tm.counter < 0xFFFFu, 1)) {
            tm.sub = sub - ps;
            tm.counter = (u16)(tm.counter + 1u);
            continue;
        }
        tm.sub = sub;
        s->RunTimerSlow(cpu, t);
    } while (m);
}

inline u32 BusView::IRQLine()
{
    const u32 ifv = s->if_[cpu] & 0xFFFFFFu;
    if (__builtin_expect(ifv == 0, 1)) return 0;
    const u32 ieif = s->ie[cpu] & ifv;
    const u32 wait = (u32)(ifv & s->intrWaitMask[cpu]);
    u32 r = 0;
    if (__builtin_expect((ieif | wait) != 0, 0)) {
        r |= 2u;
        if (s->ime[cpu] && ieif) r |= 1u;
        if (cpu == 1 && g_noArm7Irq) r &= ~1u;
    }
    return r;
}

inline u8 BusView::Read8(u32 a)
{
    if (cpu == 0) {
        const u32 tb = s->cpu9.dtcmBase;
        if (__builtin_expect(tb && (a - tb) < 0x4000u, 0)) return s->dtcm9[a - tb];
        if (__builtin_expect((a & 0xFF000000u) == 0x02000000u, 1)) return s->mainRAM[a & 0x3FFFFFu];
        if (a < 0x02000000u) return NDS::itcm9[a & 0x7FFFu];
    } else {
        if (__builtin_expect((a & 0xFF800000u) == 0x03800000u, 1)) return s->wram7[a & 0xFFFFu];
        if (__builtin_expect((a & 0xFF000000u) == 0x02000000u, 1)) return s->mainRAM[a & 0x3FFFFFu];
    }
    return (u8)s->ReadMem(cpu, a, 1);
}

inline u16 BusView::Read16(u32 a)
{
    if (cpu == 0) {
        const u32 tb = s->cpu9.dtcmBase;
        if (__builtin_expect(tb && (a - tb) < 0x4000u, 0)) return *(const u16*)(s->dtcm9 + ((a - tb) & ~1u));
        if (__builtin_expect((a & 0xFF000000u) == 0x02000000u, 1)) return *(const u16*)(s->mainRAM + (a & 0x3FFFFEu));
        if (a < 0x02000000u) return *(const u16*)(NDS::itcm9 + (a & 0x7FFEu));
    } else {
        if (__builtin_expect((a & 0xFF800000u) == 0x03800000u, 1)) return *(const u16*)(s->wram7 + (a & 0xFFFEu));
        if (__builtin_expect((a & 0xFF000000u) == 0x02000000u, 1)) return *(const u16*)(s->mainRAM + (a & 0x3FFFFEu));
    }
    return (u16)s->ReadMem(cpu, a, 2);
}

inline u32 BusView::Read32(u32 a)
{
    if (cpu == 0) {
        const u32 tb = s->cpu9.dtcmBase;
        if (__builtin_expect(tb && (a - tb) < 0x4000u, 0)) return *(const u32*)(s->dtcm9 + ((a - tb) & ~3u));
        if (__builtin_expect((a & 0xFF000000u) == 0x02000000u, 1)) return *(const u32*)(s->mainRAM + (a & 0x3FFFFCu));
        if (a < 0x02000000u) return *(const u32*)(NDS::itcm9 + (a & 0x7FFCu));
    } else {
        if (__builtin_expect((a & 0xFF800000u) == 0x03800000u, 1)) return *(const u32*)(s->wram7 + (a & 0xFFFCu));
        if (__builtin_expect((a & 0xFF000000u) == 0x02000000u, 1)) return *(const u32*)(s->mainRAM + (a & 0x3FFFFCu));
    }
    return s->ReadMem(cpu, a, 4);
}

inline void BusView::Write8(u32 a, u8 v)
{
    if (__builtin_expect(!s->scanWatchOn && !g_watchVal && g_watchHi <= g_watchLo, 1)) {
        if (cpu == 0) {
            const u32 tb = s->cpu9.dtcmBase;
            if (tb && (a - tb) < 0x4000u) { s->dtcm9[a - tb] = v; return; }
            if ((a & 0xFF000000u) == 0x02000000u) { s->mainRAM[a & 0x3FFFFFu] = v; return; }
            if (a < 0x02000000u) { NDS::itcm9[a & 0x7FFFu] = v; return; }
        } else {
            if ((a & 0xFF800000u) == 0x03800000u) { s->wram7[a & 0xFFFFu] = v; return; }
            if ((a & 0xFF000000u) == 0x02000000u) { s->mainRAM[a & 0x3FFFFFu] = v; return; }
        }
    }
    s->WriteMem(cpu, a, v, 1);
}

inline void BusView::Write16(u32 a, u16 v)
{
    if (__builtin_expect(!s->scanWatchOn && !g_watchVal && g_watchHi <= g_watchLo, 1)) {
        if (cpu == 0) {
            const u32 tb = s->cpu9.dtcmBase;
            if (tb && (a - tb) < 0x4000u) { *(u16*)(s->dtcm9 + ((a - tb) & ~1u)) = v; return; }
            if ((a & 0xFF000000u) == 0x02000000u) { *(u16*)(s->mainRAM + (a & 0x3FFFFEu)) = v; return; }
            if (a < 0x02000000u) { *(u16*)(NDS::itcm9 + (a & 0x7FFEu)) = v; return; }
        } else {
            if ((a & 0xFF800000u) == 0x03800000u) { *(u16*)(s->wram7 + (a & 0xFFFEu)) = v; return; }
            if ((a & 0xFF000000u) == 0x02000000u) { *(u16*)(s->mainRAM + (a & 0x3FFFFEu)) = v; return; }
        }
    }
    s->WriteMem(cpu, a, v, 2);
}

inline void BusView::Write32(u32 a, u32 v)
{
    if (__builtin_expect(!s->scanWatchOn && !g_watchVal && g_watchHi <= g_watchLo, 1)) {
        if (cpu == 0) {
            const u32 tb = s->cpu9.dtcmBase;
            if (tb && (a - tb) < 0x4000u) { *(u32*)(s->dtcm9 + ((a - tb) & ~3u)) = v; return; }
            if ((a & 0xFF000000u) == 0x02000000u) { *(u32*)(s->mainRAM + (a & 0x3FFFFCu)) = v; return; }
            if (a < 0x02000000u) { *(u32*)(NDS::itcm9 + (a & 0x7FFCu)) = v; return; }
        } else {
            if ((a & 0xFF800000u) == 0x03800000u) { *(u32*)(s->wram7 + (a & 0xFFFCu)) = v; return; }
            if ((a & 0xFF000000u) == 0x02000000u) { *(u32*)(s->mainRAM + (a & 0x3FFFFCu)) = v; return; }
        }
    }
    s->WriteMem(cpu, a, v, 4);
}

// R1857: 高倍速中间未呈现帧跳过死渲染开关（独立静态标志，默认 false，零新增 struct NDS 字段，100% 不影响 1x/2x 与回归）
void NdsSetSkipRender(bool skip);
bool NdsGetSkipRender();

// R1857: 1x 原速 120Hz 硬件 2D PPU 子帧运动插值（文件静态态，零新增 struct NDS 字段，绝不修改核心逻辑与存档）
// 返回值: 0=静态/切屏（直接呈现当前帧）, 1=硬件 PPU 清晰中点光栅化完成, 2=仅 ±1px 慢速平移（调用方可做局部 0.5px 子像素抗锯齿）
void NdsSetInterpEnabled(bool on);
void NdsResetInterpState();
int  NdsRenderInterpHalfFrame(NDS& s, uint16_t* outTop, uint16_t* outBot);

// R1839: NDS 旗舰硬件外设控制（独立于 struct NDS，零新增存档结构体成员，保持 nds-guard 双哈希默认逐位一致）
void NdsResetItcm();
void NdsSetLidClosed(bool closed);
bool NdsGetLidClosed();
void NdsSetMicBlow(bool active);
bool NdsGetMicBlow();
uint16_t NdsNextMicSample();
void NdsSetRtcConfig(bool useRealClock, int64_t offsetSec);
bool NdsGetRtcUseReal();
int64_t NdsGetRtcOffsetSec();

// R1848: NDS 2x/3x 高清 3D 内部分辨率渲染选项（独立于 struct NDS，零新增存档结构体成员，默认 1x 逐位零漂移）
void NdsSet3DScale(int scale);
int  NdsGet3DScale();
// R1895: NDS 2x/3x 全屏高清（2D 双屏 + 3D）。2D 与 3D 倍率分开保存，默认均为 1x。
// R1901: 2D 增加 4x/5x/6x，每屏最高 1536x1152，3D 光栅仍封顶 3x，
//        4x 以上时 3D 先在 3x 渲染再降采样合成进 1x 帧，随整帧一起做 2D 放大。
constexpr int kNdsMaxHdScale = 6;
void NdsSet2DScale(int scale);
int  NdsGet2DScale();
void NdsSetHdScale(int scale);   // 同时设置 2D 与 3D，UI/命令行一键入口
// 2D 帧缓冲的边缘自适应整数倍放大（RGB565 输入/输出；scale=1 时直接 memcpy）
void NdsUpscale2DHiRes(const uint16_t* src, int w, int h, int scale, uint16_t* dst);
// 桌面和移动端共用。上下屏（0/1）各自持有独立的高清合成缓冲。
const uint16_t* NdsGetScreenHD(int which, int& w, int& h);
void NdsResetHiRes3D();
bool NdsHasHiRes3DFrame();
const uint16_t* NdsGetHiRes3DBuf(int& outW, int& outH);
bool NdsIsEngineAOnTop();
void NdsDownsampleHiRes3D(const uint16_t* hiBuf, int scale, uint16_t* out256x192);
void NdsBuildHiResComposite(const uint16_t* base2d, int baseW, int baseH,
                            int scale, const uint16_t* hi3dBgr555,
                            uint16_t* outRgb565);
