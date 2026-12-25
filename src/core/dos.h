// ============================================================================
// dos.h —— ★ 第 161 轮：DOS 核心起步（8086 解释器 + 文本模式画面）
//
//   范围（本轮）：
//     · 8086 常用指令子集（mov/add/sub/cmp/jcc/jmp/call/ret/int/push/pop/inc/dec/xor/…）
//     · `.COM` 程序装载到 0x100（CS=DS=ES=SS=PSP 段）
//     · INT 21h（AH=09 打印串 / 02 打字符 / 4C 退出）、INT 10h（AH=0E 电传、00 设模式、02 定位）、
//       INT 16h（无键盘 → 返回 0）
//     · CGA 文本模式 80×25 → 640×400 RGB565（5×7 字库放在 8×8 单元里）
//
//   ★ 第 327 轮起支持 .EXE（MZ）：解析头、按 e_cparhdr 装载镜像、应用段重定位、设置 CS:IP/SS:SP。
//   仍然不做：覆盖层(OVL)、DOS4GW/保护模式、EMS/XMS、磁盘（只做"能打印 + 能出画面"的最小闭环）。
// ============================================================================
#pragma once
#include <string>
#include <vector>

#include "core_api.h"
#include "android_bridge.h"

class DosCore : public IEmulatorCore {
public:
    DosCore();

    const char* CoreName() const override { return "dos"; }
    bool LoadROM(const std::string& path, std::string& err) override;
    void Reset() override;
    // ★ 第 496 轮：把 files_[] 里开着的宿主文件全关掉（Reset 与考卷收尾都要用）
    void CloseAllFiles();
    void RunFrame() override;

    // ★ 第 404 轮：文本模式 640×400；Mode 13h 是 320×200×256（线性帧缓冲在 A000:0000）
    int ScreenWidth() const override { return (videoMode == 0x13) ? 320 : 640; }
    // R1247: PC 扬声器（PIT 通道 2 方波）
    int PopAudio(short* dst, int maxPairs) override { return PopOut(maxPairs, dst); }
    int SampleRate() const override { return kSpkRate; }
    int ScreenHeight() const override { return (videoMode == 0x13) ? 200 : 400; }
    const u16* GetScreen(int which) const override { return which == 0 ? fb_.data() : nullptr; }

    // ★ 第 454 轮：宿主按键 → DOS 键盘缓冲（**边沿触发**，按住不重复刷）
    //   映射（扫��码|ASCII）：↑0x48 / ↓0x50 / ←0x4B / →0x4D（ASCII=0）、Enter 0x1C0D、
    //   Esc 0x011B、Space 0x3920、A 0x1E61、B 0x3062。`kbdFeed_` 可关（设置/考卷都能关）。
    void SetInput(const InputState& in) override {
        const uint16_t now = in.keymask;
        if (kbdFeed_) {
            const uint16_t pressed = (uint16_t)(now & ~keys_);      // 0→1 的位
            if (pressed & KEY_UP)    PushKey(0x4800);
            if (pressed & KEY_DOWN)  PushKey(0x5000);
            if (pressed & KEY_LEFT)  PushKey(0x4B00);
            if (pressed & KEY_RIGHT) PushKey(0x4D00);
            if (pressed & KEY_START) PushKey(0x1C0D);
            if (pressed & KEY_SELECT) PushKey(0x011B);
            if (pressed & KEY_A)     PushKey(0x1E61);
            if (pressed & KEY_B)     PushKey(0x3062);
        }
        keys_ = now;
    }
    bool SendAsciiKey(uint8_t ascii, bool down) override {
        if (!down) return true;
        const uint16_t code = yandroid::DosBiosKeyFromAscii(ascii);
        if (code == 0u) return false;
        PushKey(code);
        return true;
    }
    void SetKbdFeed(bool on) { kbdFeed_ = on; }
    bool KbdFeed() const { return kbdFeed_; }

    int CheatCount() const override { return 0; }
    const char* CheatName(int) const override { return ""; }
    const char* CheatDesc(int) const override { return ""; }
    bool CheatEnabled(int) const override { return false; }
    void SetCheatEnabled(int, bool) override {}

    bool SaveState(std::vector<u8>& out) override;
    // ===== R1247: PC 扬声器（PIT 通道 2 + 端口 0x61）=====
    //   纯方波，硬件上就这么多东西。可逐值验证，不需要听。
    int  pitDiv2 = 0;            // PIT 通道 2 分频值（0 视作 65536）
    int  pitLatch = 0;           // 0=等低字节 1=等高字节
    u8   pitCtl = 0;             // 最后写入的控制字
    u8   port61 = 0;             // bit0=门控 bit1=数据使能
    double spkPhase = 0.0;       // 0..1 相位
    static const int kSpkRate = 32768;
    short spkOut[8192 * 2] = {};
    int  spkR = 0, spkW = 0;
    void PortOut(u16 port, u8 v);            // R1247: 端口写
    u8   PortIn(u16 port);                   // R1247: 端口读
    void SpkAdvance(int cycles);              // 按 CPU 周期推进并写样本
    int  PopOut(int maxPairs, short* dst);    // 取出样本（与其它核同名同义）

    bool LoadState(const std::vector<u8>& in) override;

    double LastFrameMs() const override { return 0.0; }

    // ---- ★ 第 327 轮：.EXE（MZ）装载 ----
    //   MZ 头 28 字节（后面还有 e_cparhdr 个 16 字节段的重定位表）。
    //   这里只做"能跑"的最小闭环：装载镜像 + 应用段重定位 + 设置 CS:IP/SS:SP（都加装载段）。
    //   仍然不做：覆盖层(OVL)、DOS4GW/保护模式、EMS/XMS。
    struct MzInfo {
        bool     ok = false;
        uint16_t lastPageBytes = 0;   // e_cblp
        uint16_t pages = 0;           // e_cp
        uint16_t relocCount = 0;      // e_crlc
        uint16_t headerParas = 0;     // e_cparhdr
        uint16_t minAlloc = 0;        // e_minalloc
        uint16_t maxAlloc = 0;        // e_maxalloc
        uint16_t ss = 0, sp = 0;      // e_ss / e_sp
        uint16_t cs = 0, ip = 0;      // e_cs / e_ip
        uint16_t relocOff = 0;        // e_lfarlc
        uint32_t imageOff = 0;        // headerParas * 16
        uint32_t imageSize = 0;       // 按 e_cblp/e_cp 算出的镜像字节数
    };
    static bool ParseMz(const uint8_t* data, size_t n, MzInfo* out, std::string* err);
    static uint32_t MzImageSize(const MzInfo& mi, size_t fileSize);

    // ---- 给考卷用 ----
    void SetReg(const char* name, uint16_t v);
    uint16_t Reg(const char* name) const;
    uint16_t Ip() const { return ip_; }
    uint16_t FlagF() const {
        return (uint16_t)((flags_ & ~0x08C1u) | (cf_ ? 0x0001u : 0u) |
                          (zf_ ? 0x0040u : 0u) | (sf_ ? 0x0080u : 0u) |
                          (of_ ? 0x0800u : 0u));
    }
    bool FlagC() const { return cf_; }          // ★ 第 481 轮：进位（CF=1 表示出错/没有更多）
    void SetIp(uint16_t v) { ip_ = v; }
    uint8_t* Mem() { return mem_; }
    void RunSteps(int n);
    bool Halted() const { return halted_; }
    const std::string& Output() const { return output_; }       // INT 21h AH=09/02 的输出
    const char* ScreenText() const { return text_; }            // 80×25 字符（不含属性）
    // ★ 第 479 轮：滚窗（INT 10h AH=06/07）—— 给考卷用的辅助
    void ScrollWindow(int top, int left, int bottom, int right, int lines, bool down);
    // ★ 第 481 轮：目录遍历（4Eh/4Fh）
    //   DTA 布局按 DOS 3+：+0x15 属性、+0x1E 文件名（ASCIIZ，最长 13 字节）
    void SetDta(uint16_t seg, uint16_t off) { dtaSeg_ = seg; dtaOff_ = off; }
    void SetReadRootForTest(const std::string& r) { rootIn_ = r; }   // 考卷用（默认 "dos/"）
    // R1348: INT 21h 标志位（2Eh/54h 校验、33h Ctrl-Break）
    void SetVerifyFlag(uint8_t v) { verifyFlag_ = v ? 1 : 0; }
    uint8_t VerifyFlag() const { return verifyFlag_; }
    void SetBreakFlag(uint8_t v) { breakFlag_ = v ? 1 : 0; }
    uint8_t BreakFlag() const { return breakFlag_; }
    static bool WildMatch(const char* pat, const char* name);        // 纯函数：* 与 ?
    int BadOps() const { return badOps_; }
    // ★ 第 453 轮：INT 16h 键盘缓冲（16 槽，scan<<8|ascii；考卷/宿主都能塞）
    void PushKey(uint16_t code) {
        if (kbdN_ >= 16) return;                       // 满则丢（真机 BIOS 也是丢）
        kbdBuf_[(kbdHead_ + kbdN_) & 15] = code;
        kbdN_++;
    }
    int  KbdCount() const { return kbdN_; }
    // ★ 第 412 轮：退出码（AH=4Ch/00h 记录，AH=4Dh 读回）与 TSR 拒绝计数
    int LastExitCode() const { return exitCode_; }
    // ★ 第 419 轮：基准/考卷需要切换显示模式（只影响输出尺寸，不碰程序状态）
    void SetVideoModeForBench(uint8_t m) { if (m == 0x03 || m == 0x13) videoMode = m; }
    int TsrRefused() const { return tsrRefused_; }
    const char* LastBad() const { return lastBad_.c_str(); }
    // Maps a DOS relative path into the sandbox root ("dos/" read-only or "dos_out/" writable).
    // Returns empty string and sets *ok = false if path contains drive letters, leading slash, "..", or invalid chars.
    static std::string DosPathToHost(const std::string& dosPath, bool* ok,
                                     const char* root = "dos/");

private:
    uint8_t verifyFlag_ = 0;      // R1348: 2Eh/54h
    uint8_t breakFlag_ = 0;       // R1348: 33h
    // 16 位通用寄存器：0=AX 1=CX 2=DX 3=BX 4=SP 5=BP 6=SI 7=DI
    uint16_t r_[8] = {0};
    uint16_t cs_ = 0, ds_ = 0, es_ = 0, ss_ = 0;
    // ★ 第 379 轮：INT 21h AH=25/35 的中断向量表（程序挂钩子用；只存不真的分发）
    uint16_t vec_[256] = {0};
    uint16_t vecSeg_[256] = {0};
    // ★ 第 383 轮：最小文件 I/O（只读）。句柄 5..20，0..4 留给标准设备。
    //   路径规则写在 OpenDosFile() 里：只允许**相对路径**、不许 ".."、不许盘符，
    //   拼在 dos/ 目录下打开（没有该目录就当"文件不存在"）。这样模拟器永远不会
    //   因为一个 DOS 程序而写到用户目录以外的地方。
    struct DosFile { FILE* fp; std::string name; int refs = 1; };   // R1350: refs 供 45h/46h 复制句柄
    DosFile files_[16] = {};
    int fileCount_ = 0;
    uint16_t ip_ = 0x100;
    uint16_t flags_ = 0x0202;
    uint16_t kbdBuf_[16] = {};
    int kbdHead_ = 0, kbdN_ = 0;
    std::vector<std::string> findNames_;   // 4Eh 找到的列表（4Fh 依次取）
    size_t findIdx_ = 0;
    uint16_t dtaSeg_ = 0x1000, dtaOff_ = 0x80;
    std::string rootIn_ = "dos/";
    bool halted_ = false;
    bool sf_ = false, zf_ = false, cf_ = false, of_ = false;
    uint8_t mem_[1 << 20] = {0};
    std::string output_;
    char text_[80 * 25] = {0};
    uint8_t attr_ = 0x07;
    int curX_ = 0, curY_ = 0;
    int badOps_ = 0;
    int exitCode_ = 0;      // ★ 第 412 轮
    int tsrRefused_ = 0;
    std::string lastBad_;
    uint16_t keys_ = 0;
    bool kbdFeed_ = true;      // ★ 第 454 轮：宿主按键是否喂进 DOS 键盘缓冲
    int64_t steps_ = 0;
    std::vector<u16> fb_;
    // ★ 第 404 轮：VGA 模式 13h 状态
    u8  videoMode = 0x03;               // 3 = 80×25 文本；0x13 = 320×200×256
    u8  vgaPal[256][3] = {};            // 6 位分量（0..63），与 VGA DAC 一致
    bool vgaPalInit = false;
    void InitVgaPalette();

    uint8_t Rb(int idx) const;      // 8 位寄存器：0=AL 1=CL 2=DL 3=BL 4=AH 5=CH 6=DH 7=BH
    void Wb(int idx, uint8_t v);
    uint16_t R16(int idx) const { return r_[idx & 7]; }
    void W16(int idx, uint16_t v) { r_[idx & 7] = v; }
    uint8_t Fetch8();
    uint16_t Fetch16();
    uint32_t SegBase(uint16_t seg) const { return (uint32_t)seg << 4; }
    // R1260: 通用内存访问（金手指自由文本码）—— 按 seg:off 拆线地址
    bool MemAccessible() const override { return true; }
    u8   rd8(u32 a) override { return RdMem((uint16_t)(a >> 4), (uint16_t)(a & 0x0F)); }
    void wr8(u32 a, u8 v) override { WrMem((uint16_t)(a >> 4), (uint16_t)(a & 0x0F), v); }
    u16  rd16(u32 a) override {
        return (u16)(rd8(a) | ((u16)rd8(a + 1) << 8));
    }
    void wr16(u32 a, u16 v) override { wr8(a, (u8)(v & 0xFF)); wr8(a + 1, (u8)(v >> 8)); }

    uint8_t RdMem(uint16_t seg, uint16_t off) const { return mem_[(SegBase(seg) + off) & 0xFFFFF]; }
    void WrMem(uint16_t seg, uint16_t off, uint8_t v) { mem_[(SegBase(seg) + off) & 0xFFFFF] = v; }
    // ModRM：返回是否寄存器操作数；addr 为有效地址
    void DecodeModRM(uint8_t modrm, int& regField, bool& isReg, uint16_t& addr);
    void DoInt(uint8_t n);
    void Teletype(uint8_t ch);
    void Newline();
    void Bad(const char* what, uint8_t op);
    void Render();
};
