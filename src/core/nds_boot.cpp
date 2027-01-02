// nds_boot.cpp - 启动、HLE BIOS(SWI)、SPI、帧调度
#include "nds.h"
#include "nds_hw3d.h"
#include "nds_hd.h"
#include "android_bridge.h"
#include <chrono>   // R1266: 分项计时
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <cmath>

// ★ 第 99 轮：改用 common.h 的跨平台 FileOpenUTF8（本文件原内联 _wfopen 版删除）
static FILE* OpenFileUTF8(const std::string& path, const wchar_t* mode)
{
    if (path.empty()) return nullptr;
    char m[8] = {0};
    for (int k = 0; k < 7 && mode[k]; k++) m[k] = (char)mode[k];
    return FileOpenUTF8(path.c_str(), m);
}

// ============================ 中断处理 ============================
// 中断处理函数指针约定：
//   ARM7: [0x03FFFFFC]（映射到其私有 WRAM 0x0380FFFC，与 FreeBIOS/真机一致）
//   ARM9: [DTCM+0x3FFC] = [0x00003FFC]（真机 BIOS 硬编码地址）
u32 NDS::GetIRQHandler(int cpu)
{
    // ARM9 处理函数指针在 DTCM基址+0x3FFC（真机 BIOS 约定）；曾误用 0x027FFC3C（帧计数器）
    u32 h = (cpu == 0) ? ReadMem(0, cpu9.dtcmBase + 0x3FFC, 4) : ReadMem(1, 0x03FFFFFC, 4);
    if (h == 0xFFFFFFFFu) h = 0;
    return h;
}

// 异常分发：不直接跳处理器，而是让 CPU 真正执行 HLE BIOS 的向量代码
// （这样压栈帧与 LR 与真机完全一致，游戏的中断退出路径才能正确解析）
void BusView::PostException(u32 vecOfs, CPU<BusView>& c)
{
    if (vecOfs == 0x18) {   // IRQ：r[15] 已由 EnterException 指向向量，交给 CPU 执行向量桩
        s->irqCount[cpu]++;
        // ARM9：桩内字面量必须指向"当前 DTCM 基址 + 0x3FFC"（NitroSDK 迁移 DTCM 后基址变化）
        if (cpu == 0) *(u32*)&s->bios9[0x1DC] = s->cpu9.dtcmBase + 0x3FFC;
        static int lg = 0;
        if (lg++ < 12)
            LOGI("IRQ 分发 cpu%d 向量执行 (IME=%u IE=0x%04X IF=0x%04X 挂起=0x%04X 处理器=0x%08X 返回=0x%08X sp=0x%08X)",
                 cpu, s->ime[cpu] & 1, s->ie[cpu] & 0xFFFF, s->if_[cpu] & 0xFFFF,
                 s->ie[cpu] & s->if_[cpu] & 0xFFFF, s->GetIRQHandler(cpu), c.r[14], c.r[13]);
        return;
    }
    if (vecOfs == 0x1C) {   // FIQ：暂直接跳处理器
        u32 handler = s->GetIRQHandler(cpu);
        if (handler) { c.r[15] = handler; return; }
        c.ExceptionReturn(c.r[14] - 4);
        return;
    }
}

// R1869: 真机 NDS ARM7(16KB)/ARM9(4KB) BIOS 与 128KB/256KB 固件静态热挂载（零新增 struct NDS 字段）
static std::vector<u8> s_ndsBios7;
static std::vector<u8> s_ndsBios9;
static std::vector<u8> s_ndsFw;

static bool NdsReadExactBiosFile(const char* path, size_t minSz, size_t maxSz, std::vector<u8>& out)
{
    if (!path || !*path) return false;
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    const long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < (long)minSz || sz > (long)maxSz) { fclose(f); return false; }
    std::vector<u8> buf((size_t)sz);
    const size_t n = fread(buf.data(), 1, (size_t)sz, f);
    fclose(f);
    if (n != (size_t)sz) return false;
    out.swap(buf);
    return true;
}

bool NDS::LoadBios7Buffer(const u8* data, size_t size)
{
    if (!data || size != 0x4000u) return false;
    s_ndsBios7.assign(data, data + size);
    return true;
}
bool NDS::LoadBios7File(const char* path)
{
    if (!NdsReadExactBiosFile(path, 0x4000u, 0x4000u, s_ndsBios7)) return false;
    LOGI("NDS BIOS7 已热挂载: %s (16KB)", path);
    return true;
}
bool NDS::LoadBios9Buffer(const u8* data, size_t size)
{
    if (!data || size != 0x1000u) return false;
    s_ndsBios9.assign(data, data + size);
    return true;
}
bool NDS::LoadBios9File(const char* path)
{
    if (!NdsReadExactBiosFile(path, 0x1000u, 0x1000u, s_ndsBios9)) return false;
    LOGI("NDS BIOS9 已热挂载: %s (4KB)", path);
    return true;
}
bool NDS::LoadFirmwareBuffer(const u8* data, size_t size)
{
    if (!data || (size != 0x20000u && size != 0x40000u)) return false;
    s_ndsFw.assign(data, data + size);
    return true;
}
bool NDS::LoadFirmwareFile(const char* path)
{
    std::vector<u8> tmp;
    if (!NdsReadExactBiosFile(path, 0x20000u, 0x40000u, tmp)) return false;
    if (tmp.size() != 0x20000u && tmp.size() != 0x40000u) return false;
    s_ndsFw.swap(tmp);
    LOGI("NDS 固件已热挂载: %s (%zu KB)", path, s_ndsFw.size() / 1024u);
    return true;
}
void NDS::ClearBios7()    { s_ndsBios7.clear(); }
void NDS::ClearBios9()    { s_ndsBios9.clear(); }
void NDS::ClearFirmware() { s_ndsFw.clear(); }
void NDS::ClearBiosFiles() { s_ndsBios7.clear(); s_ndsBios9.clear(); s_ndsFw.clear(); }
bool NDS::HasBios7()      { return s_ndsBios7.size() == 0x4000u; }
bool NDS::HasBios9()      { return s_ndsBios9.size() == 0x1000u; }
bool NDS::HasFirmware()   { return s_ndsFw.size() == 0x20000u || s_ndsFw.size() == 0x40000u; }

// ============================ HLE BIOS 初始化 ============================
void NDS::SetupHleBios()
{
    memset(bios9, 0, sizeof(bios9));
    memset(bios7, 0, sizeof(bios7));
    if (s_ndsBios9.size() == 0x1000u) memcpy(bios9, s_ndsBios9.data(), 0x1000u);
    if (s_ndsBios7.size() == 0x4000u) memcpy(bios7, s_ndsBios7.data(), 0x4000u);

    // 自研 HLE 向量表：与真机结构一致（非零向量 + IRQ 桩从约定地址取处理函数）。
    // 游戏可能直接读取向量区内容，故不能留 0。
    for (int cpu = 0; cpu < 2; cpu++) {
        u8* bio = (cpu == 0) ? bios9 : bios7;
        for (int i = 0; i < 8; i++) {
            u32 vec = (u32)(i * 4);
            u32 stub = 0x100 + (u32)i * 0x20;
            // 向量：B stub
            *(u32*)&bio[vec] = 0xEA000000u | (u32)(((stub - (vec + 8)) / 4) & 0xFFFFFF);
            if (i == 6) {                       // IRQ（0x18）
                u32* p = (u32*)&bio[stub];
                if (cpu == 0) {
                    // ARM9：[DTCM+0x3FFC] 取处理函数（真机 BIOS 约定；BlocksDS/GBATEK：
                    // "DTCM+3FFCh - NDS9 IRQ Handler (hardcoded RAM address)"，Bit0=Thumb）。
                    // 曾误用 [0x027FFC3C]——那是 ARM7 每帧 +1 的共享帧计数器，导致 IRQ
                    // 跳转到计数值（如 2）后乱跑（ARM9 引导因此跑飞）。
                    p[0] = 0xE92D500F;              // PUSH {R0-R3,R12,LR}
                    p[1] = 0xE59F0010;              // LDR  R0, [PC, #0x10]  → 字面量
                    p[2] = 0xE1A0E00F;              // MOV  LR, PC
                    p[3] = 0xE590F000;              // LDR  PC, [R0]
                    p[4] = 0xE8BD500F;              // POP  {R0-R3,R12,LR}
                    p[5] = 0xE25EF004;              // SUBS PC, LR, #4
                    p[6] = 0xE1A00000;              // NOP
                    p[7] = 0x00003FFCu;             // 处理函数指针地址（DTCM+0x3FFC）
                } else {
                    // ARM7：[0x03FFFFFC] 取处理函数；帧 {R0-R3,R12,LR}（与真机/FreeBIOS 一致）
                    p[0] = 0xE92D500F;              // PUSH {R0-R3,R12,LR}
                    p[1] = 0xE3A00301;              // MOV  R0, #0x04000000
                    p[2] = 0xE1A0E00F;              // MOV  LR, PC
                    p[3] = 0xE510F004;              // LDR  PC, [R0, #-4]  → [0x03FFFFFC]
                    p[4] = 0xE8BD500F;              // POP  {R0-R3,R12,LR}
                    p[5] = 0xE25EF004;              // SUBS PC, LR, #4
                }
            } else if (i == 2) {                // SWI（0x08）
                // HLE SWI 处理函数已在 C++ 里执行（cpu.h DoSwi）；只有"停机"路径会真正走到这里：
                // 停机唤醒后 CPU 从向量落到本桩，执行 MOVS PC, LR (= CPSR←SPSR_svc, PC←LR_svc) 返回调用者。
                *(u32*)&bio[stub] = 0xE1B0F00E; // MOVS PC, LR
            } else {
                *(u32*)&bio[stub] = 0xEAFFFFFE; // B .（未实现的异常：自陷）
            }
        }
    }
    // SWI 停机续点桩（0x1E0）：LDR LR,[SP],#4; MOVS PC,LR
    // 用途：g_haltInSvc 时，SWI(Halt) 的"停机点"设在这里 —— 相当于真机 BIOS 停机例程
    // 内部的续点。它**从栈上取返回地址**（不依赖寄存器 LR），因此：
    //   ① 唤醒（含被 IRQ 打断后返回）执行它 → 正确回到 SWI 调用者；
    //   ② RTOS 把该上下文存入线程块再恢复时，恢复例程用"被打断 PC+4"当 LR、
    //      `SUBS PC,LR,#4` 回到本桩，本桩仍能从栈取回真实返回地址 → 不会被毒化。
    for (int cpu = 0; cpu < 2; cpu++) {
        u8* bio = (cpu == 0) ? bios9 : bios7;
        *(u32*)&bio[0x1E0] = 0xE49DE004;   // LDR LR, [SP], #4
        *(u32*)&bio[0x1E4] = 0xE1B0F00E;   // MOVS PC, LR（CPSR ← SPSR，回到调用者模式）
    }
    // 返回桩：POP {R0-R3,R12,LR}; SUBS PC, LR, #4（PostException 使用）
    *(u32*)&bios9[0x0F00] = 0xE8BD500F;
    *(u32*)&bios9[0x0F04] = 0xE25EF004;
    *(u32*)&bios9[0x0F08] = 0xE1A00000;
    *(u32*)&bios7[0x0F00] = 0xE8BD500F;
    *(u32*)&bios7[0x0F04] = 0xE25EF004;
    *(u32*)&bios7[0x0F08] = 0xE1A00000;
    // ARM7 专用 IRQ 返回桩（配合 4 字帧 {R12,SP,R14,PC}）：
    //   POP {R12}; ADD SP,#8; POP {LR}; BX LR
    *(u32*)&bios7[0x0F40] = 0xE8BD1000;
    *(u32*)&bios7[0x0F44] = 0xE28DD008;
    *(u32*)&bios7[0x0F48] = 0xE8BD4000;
    *(u32*)&bios7[0x0F4C] = 0xE12FFF1E;
}

// ============================ 固件合成 ============================
static void MakeFirmware(u8* fw)
{
    memset(fw, 0, 0x20000);
    // 头部
    fw[0x00] = 6;                     // 固件版本?
    fw[0x08] = 0x00;
    fw[0x0C] = 0x00;
    // 用户设置区 0x200
    u8* u = fw + 0x200;
    u[0x00] = 1;                      // 版本
    u[0x02] = 0x00;
    // 昵称（UTF-16LE）
    const char16_t name[] = u"玩家";
    memcpy(u + 0x06, name, 6);
    const char16_t msg[] = u"你好";
    memcpy(u + 0x1A, msg, 6);
    u[0x38] = 0;                      // 语言：0=日语
    u[0x3A] = 4;                      // 收藏色
    u[0x3C] = 9;                      // 生日月
    u[0x3D] = 20;                     // 生日日
    // 触摸校准（12 位 ADC）：raw = 像素 << 4
    *(u16*)(u + 0x40) = 0x0000;       // X1
    *(u16*)(u + 0x42) = 0x0000;       // Y1
    *(u16*)(u + 0x44) = 0x0FF0;       // X2
    *(u16*)(u + 0x46) = 0x0BF0;       // Y2
    // ---- ARM9 引导等待的"用户设置条目"字段（0x58..0x63）：★★触摸屏 2 点校准★★ ----
    // 依据：ARM7 内核 0x037F838C -> 0x037F816C 会按固件头 [0x20]<<3 读取 0x74 字节
    // 条目（含 CRC16@+0x72），校验通过后由 memcpy 投递到共享区 0x027FFC80；
    // ARM9 主流程 0x020C2FD4 -> 0x02147BF4 逐字段读取后调 0x0214775C 构建换算参数。
    // 字段布局（GBATEK 用户设置 + 游戏 0x02147BF4 反汇编逐条坐实）：
    //   0x58: ADC X1(u16) / 0x5A: ADC Y1(u16) / 0x5C: 屏幕 X1(u8) / 0x5D: 屏幕 Y1(u8)
    //   0x5E: ADC X2(u16) / 0x60: ADC Y2(u16) / 0x62: 屏幕 X2(u8) / 0x63: 屏幕 Y2(u8)
    // ★★ 第 44 轮修正 ★★：旧值 (0x5C=0xB0,0x5D=0x0D,0x62=0x50,0x63=0x40) 只为"通过
    //   0x0214775C 的范围/互异校验"而随手填，**屏幕坐标语义完全错误**，导致游戏把触摸
    //   换算成屏幕坐标时被**压缩且左右翻转**（实测 adc→screen: x'=176-(adc_x-704)*96/2464,
    //   y'=13+(adc_y-864)*51/2640）⇒ 触摸命中区只剩一小块 ⇒ 名字界面等 UI 无法正常点选。
    //   本模拟器 SPI 触摸 ADC = 像素坐标 << 4（与 melonDS `TSC::SetTouchCoords` 同款），
    //   故校准点必须取「ADC = 屏幕像素*16」：
    //     (屏幕 32,32) ↔ ADC (0x0200,0x0200)；(屏幕 224,160) ↔ ADC (0x0E00,0x0A00)
    //   ⇒ 换算为恒等映射 screen = touch_pixel（0x0214775C 校验：16 位 <0x1000、
    //   X<0x100、Y<0xC0、四对值互不相等、ADC 非零 —— 全部满足）。
    *(u16*)(u + 0x58) = 0x0200;       // ADC X1 = 32<<4   （屏幕 X1 = 0x20）
    *(u16*)(u + 0x5A) = 0x0200;       // ADC Y1 = 32<<4   （屏幕 Y1 = 0x20）
    u[0x5C] = 0x20; u[0x5D] = 0x20;   // 屏幕校准点1 = (32,32)
    *(u16*)(u + 0x5E) = 0x0E00;       // ADC X2 = 224<<4  （屏幕 X2 = 0xE0）
    *(u16*)(u + 0x60) = 0x0A00;       // ADC Y2 = 160<<4  （屏幕 Y2 = 0xA0）
    u[0x62] = 0xE0; u[0x63] = 0xA0;   // 屏幕校准点2 = (224,160)
    *(u16*)(u + 0x70) = 0x0000;       // 校验通过判据要求 < 0x80
    auto fwCrc16 = [](const u8* data, int len, u16 init) -> u16 {
        static const u16 tab[16] = {0x0000,0xCC01,0xD801,0x1400,0xF001,0x3C00,0x2800,0xE401,
                                    0xA001,0x6C00,0x7800,0xB401,0x5000,0x9C01,0x8801,0x4400};
        u16 s = init;
        for (int i = 0; i < len; i++) {
            u8 c = data[i];
            u16 x = (u16)(tab[s & 0xF] ^ ((s >> 4) & 0xFFF));
            x = (u16)(x ^ tab[c & 0xF]);
            u16 y = (u16)(tab[x & 0xF] ^ ((x >> 4) & 0xFFF));
            s = (u16)(y ^ tab[(c >> 4) & 0xF]);
        }
        return s;
    };
    *(u16*)(u + 0x72) = fwCrc16(u, 0x70, 0xFFFF);        // 条目校验和（0x037F80AC 与 0x037F802C 结果比对）
    // 固件头 0x20：用户设置偏移（单位 8 字节）。采用标准 128KB 固件末尾 0x1FE00 (0x3FC0*8)，
    // 使 WFC/DWC 游戏按 (UserSettings - 0x400..-0x100) 访问 WiFi/NVRAM 槽位时不再下溢到 0xFFFD00！
    // 同时在 0x100/0x200 保留镜像副本以兼容按旧偏移直接读取的代码。
    *(u16*)(fw + 0x20) = 0x3FC0;
    memcpy(fw + 0x100,   fw + 0x200, 0x100);
    memcpy(fw + 0x1FE00, fw + 0x200, 0x100);
    memcpy(fw + 0x1FF00, fw + 0x200, 0x100);
    // WFC 3 组空 WiFi 配置槽位（0x1FA00/0x1FB00/0x1FC00，GBATEK: +0xE7=0xFF 未使用，+0xFE=CRC16(0..0xFD)）
    for (int slot = 0; slot < 3; slot++) {
        u8* ws = fw + 0x1FA00 + slot * 0x100;
        memset(ws, 0, 0x100);
        ws[0xE7] = 0xFF;
        *(u16*)(ws + 0xFE) = fwCrc16(ws, 0xFE, 0x0000);
    }
    // DWC/WFC UserID 槽（0x1FD00 = UserSettings - 0x100）：写入有效 CRC16 防止无线/NVRAM 驱动反复重试
    {
        u8* idb = fw + 0x1FD00;
        memset(idb, 0, 0x100);
        *(u16*)(idb + 0xFE) = fwCrc16(idb, 0xFE, 0x0000);
    }

    // WFC（WiFi 用户数据）块：ARM7 驱动初始化前会按 SPI 地址 0x2A 读整块。
    // 校验规则（0x027D3E48）：块首 u16 必须等于其后 len 字节（含长度字段自身）的
    // 滚动校验（表 tab 见 0x027D625C）。校验和必须是"数据算出来的值"，
    // 否则 0x027C77A8 走跳过分支，10 个驱动初始化函数全部不执行。
    *(u16*)(fw + 0x2C) = 0x00D6;      // 长度 = 214（合法区间 [0xA4,0x1D6]）
    {
        u16 s = fwCrc16(fw + 0x2C, 0x00D6, 0x0000);
        *(u16*)(fw + 0x2A) = s;       // 块首 = 校验和
        LOGI("固件合成: 0x2A..0x2F = %02X %02X %02X %02X %02X %02X (WFC 校验和=0x%04X)",
             fw[0x2A], fw[0x2B], fw[0x2C], fw[0x2D], fw[0x2E], fw[0x2F], s);
    }
}

// ============================ SPI ============================
// SPICNT：位15=总线使能；位10-8=设备选择（0=电源管理 1=固件 2=触摸屏）；位11=传输长度位
// SPIDATA 每次写 = 时钟一个字节，返回值放在 *in；读 SPIDATA 返回上一次收到的字节。
struct SpiState {
    int fwPhase = 0;    // 固件：0=命令 1=地址 2=单字节响应 3=数据输出 4=页写数据
    int fwAddrLen = 3;
    u32 fwAddr = 0;
    u8  fwCmd = 0;
    bool fwWriteEn = false;
    int tsIdx = 0;      // 固件 RDID(0x9F) 单字节响应计数（沿用旧字段，勿动）
    // ---- 触摸屏 TSC2046（第 37 轮：语义对照 melonDS TSC::Write/Read 重写）----
    // DataPos：本设备当前"该输出第几字节"（0=命令态/空闲 1=高字节 2=低字节 ≥3=0）。
    // ConvResult：最近一次转换结果（12 位）。
    int tsDataPos = 0;
    u16 tsConv = 0;
    u8  pmicReg[5] = { 0x0D, 0x00, 0x00, 0x00, 0x00 };
    u8  pmicCmd = 0;
    bool pmicHasCmd = false;
};
static SpiState g_spi[2];

void NDS::SPIReset(int cpu)
{
    bool wel = g_spi[cpu].fwWriteEn;
    u8 savedPmic[5];
    memcpy(savedPmic, g_spi[cpu].pmicReg, sizeof(savedPmic));
    g_spi[cpu] = SpiState();
    g_spi[cpu].fwWriteEn = wel;
    memcpy(g_spi[cpu].pmicReg, savedPmic, sizeof(savedPmic));
}

// 从设备实际传输（不含片选释放逻辑；由 NDS::SPITransfer 包装）
static void SpiDoTransfer(NDS* n, int cpu, u8 out, u8* in)
{
    *in = 0xFF;
    u8* base = (cpu == 0) ? n->io : n->io7;
    u16 cnt = *(u16*)&base[0x1C0];
    int dev = (cnt >> 8) & 7;
    SpiState& st = g_spi[cpu];

    if (dev == 1) {   // 固件（SPI Flash 命令集）
        static int spiLog = 0;
        if (spiLog < 64) { spiLog++; LOGI("SPI细: 阶段=%d 收=0x%02X 命令=0x%02X 地址=0x%X 余=%d 片选=%d",
             st.fwPhase, out, st.fwCmd, st.fwAddr, st.fwAddrLen, (cnt & 0x0800) ? 1 : 0); }
        if (st.fwPhase == 0) {
            st.fwCmd = out;
            st.fwAddr = 0;
            if (out == 0x03 || out == 0x0B) { st.fwAddrLen = (out == 0x0B) ? 4 : 3; st.fwPhase = 1; }
            else if (out == 0x02 || out == 0x0A) { st.fwAddrLen = 3; st.fwPhase = 1; }
            else if (out == 0x06) { st.fwWriteEn = true; st.fwPhase = 2; }
            else if (out == 0x04) { st.fwWriteEn = false; st.fwPhase = 2; }
            else st.fwPhase = 2;
            *in = 0x00;
            return;
        }
        if (st.fwPhase == 1) {
            st.fwAddr = (st.fwAddr << 8) | out;
            if (--st.fwAddrLen <= 0) {
                st.fwPhase = (st.fwCmd == 0x02 || st.fwCmd == 0x0A) ? 4 : 3;
                static int adLog = 0;
                if (adLog < 30) { adLog++; LOGI("SPI事务: 命令=0x%02X 读地址=0x%X", st.fwCmd, st.fwAddr); }
            }
            *in = 0x00;
            return;
        }
        if (st.fwPhase == 4) {   // 页写 / 页编程（DWC 写 WFC UserID 等）
            if (st.fwWriteEn) {
                u32 a = st.fwAddr & (n->firmwareSize - 1);
                n->firmware[a] = (st.fwCmd == 0x02) ? (u8)(n->firmware[a] & out) : out;
                st.fwAddr = (st.fwAddr & ~0xFFu) | ((st.fwAddr + 1) & 0xFFu);
            }
            *in = 0x00;
            return;
        }
        if (st.fwPhase == 3) {   // 读数据
            static int rdLog = 0;
            if (rdLog < 40) { rdLog++; LOGI("SPI读: 地址=0x%X 值=0x%02X", st.fwAddr, n->firmware[st.fwAddr & (n->firmwareSize - 1)]); }
            u32 a = st.fwAddr & (n->firmwareSize - 1);
            *in = n->firmware[a];
            st.fwAddr = (st.fwAddr + 1) & (n->firmwareSize - 1);
            return;
        }
        // 单字节响应：RDSR(0x05) 返回状态（bit0=WIP=0, bit1=WEL），RDID(0x9F) 返回厂商/设备 ID
        if (st.fwCmd == 0x05) { *in = st.fwWriteEn ? 0x02 : 0x00; return; }
        if (st.fwCmd == 0x9F) { *in = (st.tsIdx++ == 0) ? 0x20 : (st.tsIdx == 2 ? 0x40 : 0x11); return; }
        *in = 0x00;
        return;
    }
    if (dev == 2) {   // 触摸屏 ADC（TSC2046 语义，对照 melonDS TSC::Write/Read）
        // 第 37 轮修正：旧实现是"按 tsIdx 索引式"返回 (idx1=X&0xFF, idx2=Y&0xFF, idx3=Xhi, idx4=Yhi)，
        // 与真机/MelonDS 的 TSC2046 协议不符 —— 游戏 ARM7（0x0380483C）每个样本读**两个连续字节**
        // 并合成 value = ((b1<<8)|b2) & 0x7FF8 >> 3，旧实现把 X/Y 交错喂进去 ⇒ 5 个样本互不相等
        // ⇒ 落到"取平均"回退分支 ⇒ 共享字低 24 位只在个别坐标非零（旧行为）。
        // melonDS TSC 协议：写命令字节（bit7=1 起转换，位 6-4 选通道）后，
        //   第 1 个数据字节 = (CR>>5)&0x7F，第 2 个数据字节 = (CR<<3)&0xFF，
        //   且设备在"当次传输"输出的是更新前 DataPos 对应的字节。
        // 通道：ControlByte&0x70 == 0x10 → TouchY，== 0x50 → TouchX；ADC = 像素坐标 << 4。
        if (st.tsDataPos == 1)      *in = (u8)((st.tsConv >> 5) & 0x7F);
        else if (st.tsDataPos == 2) *in = (u8)((st.tsConv << 3) & 0xFF);
        else                        *in = 0;

        if (out & 0x80) {                 // 起始位：重新开始一次转换
            st.tsDataPos = 1;
            int ch = out & 0x70;
            // R1839: 通道 0x60 = NDS TSC2046 AUX 麦克风 ADC（零权限软件吹麦，不依赖按笔；关闭态与旧行为逐位一致）
            if (ch == 0x60 && NdsGetMicBlow()) st.tsConv = NdsNextMicSample();
            else if (!n->touching)             st.tsConv = 0x0FFF;               // 未按笔
            else if (ch == 0x10)               st.tsConv = (u16)((n->touchY << 4) & 0x0FFF);
            else if (ch == 0x50)               st.tsConv = (u16)((n->touchX << 4) & 0x0FFF);
            else                               st.tsConv = 0x0FFF;
            if (out & 0x08) st.tsConv &= 0x0FF0;   // 8 位模式（melonDS checkme）
        }
        else st.tsDataPos++;
        return;
    }
    if (dev == 0) {   // 电源管理 PMIC（5 字节内部寄存器：支持麦克风放大器开关与增益读写）
        if (!st.pmicHasCmd) {
            st.pmicCmd = out;
            st.pmicHasCmd = true;
            *in = 0;
        } else {
            const int reg = st.pmicCmd & 7;
            if (st.pmicCmd & 0x80) {
                *in = (reg < 5) ? st.pmicReg[reg] : 0;
            } else {
                if (reg < 5) st.pmicReg[reg] = out;
                *in = 0;
            }
        }
        return;
    }
    *in = 0;
}

void NDS::SPITransfer(int cpu, u8 out, u8* in)
{
    u8* base = (cpu == 0) ? io : io7;
    u16 cnt = *(u16*)&base[0x1C0];
    if (!(cnt & 0x8000)) { *in = 0; return; }          // 总线未使能
    // melonDS 语义（SPIHost::WriteData）：SPIDATA 写**总会**把字节发给从设备；
    // 若位11=0，则在"本次传输完成后"才释放片选（复位从设备状态机）。
    // 游戏的 flash 读事务正是借助这一点读取最后一字节（CRC 高字节！）：
    //   0x8900 → 命令+地址 → 循环读 len-1 字节 → 写 0x8100 → 再补一次传输读最后 1 字节
    // 若在这里提前复位（或在 WriteData 中忽略该次传输），最后一字节会变成 0x00。
    SpiDoTransfer(this, cpu, out, in);
    if (!(cnt & 0x0800)) {
        if (g_spi[cpu].fwPhase == 4) g_spi[cpu].fwWriteEn = false;
        SPIReset(cpu);
    }
}

// ============================================================================
// ★ 第 66 轮：卡带 AUX SPI 备份存储（存档芯片）
//   背景：本轮之前 `SaveSPI()` 是**死代码**（从未被调用）、`save` 从未落盘 ⇒ **游戏无法保存进度**。
//   硬件语义（对照 melonDS `NDSCart::Write(0x1A0/0x1A2)`）：
//     · `AUXSPICNT`(0x040001A0) bit15 = 使能；bit13 = **保持片选**（1 = 该字节后继续选中本芯片）。
//     · 每写 `AUXSPIDATA`(0x040001A2) = 一次 8 位传输；`bit13 == 0` ⇒ **本次为最后一字节**，传输后释放片选、
//       命令状态机复位（**写使能 WEL 保留**：真实 SPI Flash 的 WEL 由 WREN 置位、由"写/擦完成"清除）。
//     · 收到字节从 `AUXSPIDATA` 读回。
//   命令集（两套协议都支持，游戏实际用哪套由日志判定）：
//     FLASH ：0x03 读(3 地址) / 0x0B 快读(3 地址 + 1 dummy) / 0x02 页写(3 地址) / 0x20 4KB 擦 / 0xD8 64KB 擦
//             / 0xDB·0x60·0xC7 整片擦 / 0x06 WREN / 0x04 WRDI / 0x05 RDSR / 0x01 WRSR / 0x9F RDID / 0xAB·0xB9 唤醒
//     EEPROM：0x03 读(1~2 地址) / 0x0A 写(1~2 地址)
//   诊断：`HMDS_SAV_DBG=1` 打印命令流（上限 3000 行）+ 每条命令的地址/数据摘要。
// ============================================================================
static const bool g_savDbg = (getenv("HMDS_SAV_DBG") != nullptr);
static int g_savLog = 0;

// 已知命令字节集合（用于"片选不释放"约定的重新同步；见 SaveAuxTransfer 应答态分支）
static bool SaveIsCmd(u8 c)
{
    switch (c) {
        case 0x03: case 0x0B: case 0x02: case 0x0A: case 0xD8: case 0x20:
        case 0xDB: case 0x60: case 0xC7: case 0x06: case 0x04: case 0x05:
        case 0x01: case 0x9F: case 0xAB: case 0xB9:
            return true;
    }
    return false;
}

int NDS::SaveAddrBytes() const
{
    // ★ 不再由容量推导：实测本作启动探测固定发 3 字节地址。容量与地址字节数是**两个独立维度**
    //   （容量 = `.sav` 文件大小；地址字节数 = 协议形态），解耦后换任意大小的 `.sav` 都不会与游戏失步。
    return saveAddrBytesCfg;
}

static int g_savFrameDataReads = 0;

void NDS::SaveAuxSelect(int cnt)
{
    bool hold = (cnt & 0x8000) && (cnt & 0x2000);
    if (saveHoldPrev && !hold) {   // 片选释放 ⇒ 命令状态机复位（WEL 保留）
        // 自动识别 2 字节地址 EEPROM（64KB/8KB）：若首次 0x03 读命令在刚好收完 3 字节后
        // 即释放片选（0 字节数据读出，即 4 字节完整帧 = cmd+2B地址+1B读出），必为 2 字节地址芯片！
        if (saveCmd == 0x03 && saveState == 10 && g_savFrameDataReads == 0 &&
            saveAddrBytesCfg == 3 && saveReadBytes == 0) {
            saveAddrBytesCfg = 2;
            LOGI("存档: 自动识别 2 字节地址 EEPROM（检测到 4 字节 0x03 探测帧）");
        }
        if (g_savDbg && saveState != 0 && g_savLog < 3000)
            LOGI("存档: 片选释放（状态 %d 复位，命令=0x%02X）", saveState, saveCmd);
        saveState = 0; saveCmd = 0; saveDummy = false; saveCnt = 0; g_savFrameDataReads = 0;
    }
    if (!(cnt & 0x8000)) { saveState = 0; saveDummy = false; saveCnt = 0; g_savFrameDataReads = 0; }
    saveHoldPrev = hold;
}

bool NDS::SaveAuxTransfer(u8 out, u8* in)
{
    *in = 0xFF;
    const u32 sz = (u32)save.size();
    if (!sz) return false;
    const u32 mask = sz - 1;

    switch (saveState) {
    case 0: {   // 命令字节
        saveCmd = out; saveCnt = 0; saveDummy = false; saveAddr = 0;
        switch (out) {
            case 0x03: case 0x0B:                          // 读 / 快读
                saveAddrLen = SaveAddrBytes();
                saveDummy = (out == 0x0B);
                saveState = 1; break;
            case 0x0A:                                     // EEPROM 写
                saveAddrLen = SaveAddrBytes();
                saveState = 1; break;
            case 0x02: case 0xD8: case 0x20: case 0xDB:    // Flash 页写 / 擦除
                // ★ 必须与读路径用同一套地址字节数（旧版硬编码 3 ⇒ `--sav-addr 2` 时写地址会多吃一个数据字节）
                saveAddrLen = SaveAddrBytes(); saveState = 1; break;
            case 0x06: saveWriteEnable = true;  saveState = 5; break;   // WREN
            case 0x04: saveWriteEnable = false; saveState = 5; break;   // WRDI
            case 0x60: case 0xC7:                                       // 整片擦除（需 WREN）
                if (saveWriteEnable) {
                    std::fill(save.begin(), save.end(), (u8)0xFF);
                    saveDirty = true; saveEraseOps++; saveWriteEnable = false;
                }
                saveState = 5; break;
            case 0x05: saveState = 3; break;                            // RDSR
            case 0x01: saveState = 4; break;                            // WRSR
            case 0x9F: saveState = 6; saveCnt = 0; break;                // RDID（3 字节循环输出）
            case 0xAB: case 0xB9: case 0xFF: saveState = 5; break;       // 唤醒 / 深睡 / 复位
            default:   saveState = 5; break;
        }
        if (g_savDbg && g_savLog < 3000) {
            g_savLog++;
            LOGI("存档: 命令=0x%02X 状态=%d（PC9=0x%08X PC7=0x%08X busy=%d）", out, saveState,
                 cpu9.r[15] - 4, cpu7.r[15] - 4, 0);
        }
        *in = 0x00;
        return true;
    }
    case 1: {   // 地址（大端） / 擦除
        saveAddr = ((saveAddr << 8) | out) & 0xFFFFFF;
        if (++saveCnt >= saveAddrLen) {
            if (saveCmd == 0x02 || saveCmd == 0x0A) {
                saveState = 2;
                if (g_savDbg && g_savLog < 3000) { g_savLog++; LOGI("存档: %s 地址=0x%X", (saveCmd == 0x02) ? "页写" : "EEPROM写", saveAddr); }
            } else if (saveCmd == 0xD8 || saveCmd == 0x20 || saveCmd == 0xDB) {
                // 0xDB = 256B 页擦除，0x20 = 4KB 扇区擦除，0xD8 = 64KB 块擦除
                u32 len = (saveCmd == 0x20) ? 0x1000u : ((saveCmd == 0xD8) ? 0x10000u : 0x100u);
                u32 base = saveAddr & ~(len - 1u);
                if (saveWriteEnable) {
                    for (u32 i = 0; i < len && base + i < sz; i++) save[base + i] = 0xFF;
                    saveDirty = true; saveEraseOps++; saveWriteEnable = false;
                }
                if (g_savDbg && g_savLog < 3000) { g_savLog++; LOGI("存档: 擦除 cmd=0x%02X 基址=0x%X 长度=0x%X", saveCmd, base, len); }
                saveState = 5;
            } else if (saveDummy) {
                saveState = 7;
            } else {
                saveState = 10; saveCnt = 0; saveReadIdx = 0;
                if (g_savDbg && g_savLog < 3000) { g_savLog++; LOGI("存档: 读 起始地址=0x%X", saveAddr); }
            }
        }
        *in = 0x00;
        return true;
    }
    case 7:   // 快读的 dummy 字节
        saveState = 10; *in = 0x00; return true;
    case 10:  // 读数据
        *in = save[saveAddr & mask];
        g_savFrameDataReads++;
        if (g_savDbg && saveReadIdx < 16) {   // 前 16 字节入日志 ⇒ 可验证"文件内容确实喂给了游戏"
            if (saveReadIdx == 0) LOGI("存档: 读数据 0x%X →", saveAddr);
            LOGI("    [%2d] 0x%X = 0x%02X", saveReadIdx, saveAddr, *in);
            saveReadIdx++;
        }
        saveAddr = (saveAddr + 1) & 0xFFFFFF;
        saveReadBytes++;
        return true;
    case 2:   // 写数据
        // ★ EEPROM 协议（0x0A）**不依赖 WREN**（写命令自带使能，与 SPI Flash 的 0x02 不同）。
        if (saveWriteEnable || saveCmd == 0x0A) {
            save[saveAddr & mask] = out;
            saveAddr = (saveAddr + 1) & 0xFFFFFF;
            saveDirty = true; saveWrBytes++;
        }
        *in = 0x00;
        return true;
    // ★ 约定兼容：若在同一片选窗口内直接收到**已知命令字节**，按新命令重新解析
    //   （`saveResync` 计数进统计 ⇒ 可从日志判断游戏用的是"抬升片选"还是"连续命令"约定）。
    case 3:   // RDSR：保持输出状态字节直到片选释放（bit0=WIP(0=就绪)、bit1=WEL）
        if (SaveIsCmd(out)) { saveResync++; saveState = 0; return SaveAuxTransfer(out, in); }
        *in = saveWriteEnable ? 0x02 : 0x00;
        return true;
    case 4:   // WRSR：1 字节数据（合法状态值 0x02/0x04/0x06 不得当命令重同步）
        saveState = 5; *in = 0x00; return true;
    case 6: { // RDID：3 字节循环输出（ST M25PE 系列 512 KB 档）
        if (SaveIsCmd(out)) { saveResync++; saveState = 0; return SaveAuxTransfer(out, in); }
        static const u8 id[3] = { 0x20, 0x40, 0x13 };
        *in = id[saveCnt % 3];
        if (g_savDbg && g_savLog < 3000 && saveCnt < 3) { g_savLog++; LOGI("存档: RDID[%d]=0x%02X", saveCnt, *in); }
        saveCnt++;
        return true;
    }
    case 5:   // 单字节应答（保持到片选释放）
        if (SaveIsCmd(out)) { saveResync++; saveState = 0; return SaveAuxTransfer(out, in); }
        *in = 0x00;
        return true;
    }
    return false;
}

// ---- .sav 落盘 / 载入 ----
bool NDS::SaveLoadFile(const std::string& path)
{
    std::vector<u8> bytes;
    if (!yandroid::ReadBinaryFile(path, bytes, 0x800000)) return false;
    save.swap(bytes);   // 读取完整后再按文件尺寸切换保存容量
    if (!save.empty() && save.size() <= 0x10000u) saveAddrBytesCfg = 2;
    else if (save.size() > 0x10000u) saveAddrBytesCfg = 3;
    saveDirty = false;
    LOGI("存档: 载入 %s（%zu 字节，地址字节数=%d）", path.c_str(), save.size(), SaveAddrBytes());
    return true;
}

bool NDS::SaveWriteFile(const std::string& path)
{
    if (save.empty()) return false;
    if (!yandroid::AtomicWriteFile(path, save.data(), save.size())) {
        LOGW("存档: 写入 %s 失败", path.c_str());
        return false;
    }
    saveDirty = false;
    LOGI("存档: 已写入 %s（%zu 字节）", path.c_str(), save.size());
    return true;
}

// ---- 设备自检（不依赖游戏进程；验证命令集/地址/读写/擦除是否自洽）----
//   ★ 必须按真实 SPI 时序"每命令一帧片选"（CS 拉低 → 字节序列 → CS 抬升）：
//     单字节命令（WREN/RDSR…）在片选保持期间会**持续吞掉后续字节**（真机语义），
//     首版自检忘了释放片选，导致 0x02 页写整串被吞 ⇒ 读回 0xFF 的假失败。
bool NDS::SaveSelfTest()
{
    if (save.empty()) { LOGW("存档自检: save 缓冲为空"); return false; }
    // ★ 安全前提：自检**会真的修改缓冲**（写字节、擦 4KB 扇区）⇒ 必须先整体快照、结束时还原，
    //   否则对真实存档运行 `--sav-selftest` 会破坏玩家的存档数据（并且周期性落盘会把它写回磁盘）。
    std::vector<u8> snap = save;
    bool dirty0 = saveDirty; int wr0 = saveWrBytes, er0 = saveEraseOps, rd0 = saveReadBytes;
    bool wel0 = saveWriteEnable;
    int fails = 0;
    auto x    = [&](u8 o) { u8 d = 0xFF; SaveAuxTransfer(o, &d); return d; };
    auto begin = [&] { SaveAuxSelect(0xA000); };   // 使能 + 保持片选（bit15|bit13）
    auto end   = [&] { SaveAuxSelect(0x8000); };   // 片选释放（命令状态机复位）
    u32 NB = (u32)SaveAddrBytes();
    auto adr3  = [&](u32 a) { for (u32 k = NB; k-- > 0;) x((u8)(a >> (8 * k))); };   // 按配置的地址字节数

    // ① Flash 协议：WREN → 页写 → 读回
    const u32 a = 0x12340 & (u32)(save.size() - 1);
    begin(); x(0x06); end();                                    // WREN（单独一帧片选）
    if (!saveWriteEnable) { LOGW("存档自检: WREN 未置位"); fails++; }
    begin(); x(0x02); adr3(a); x(0xA5); x(0x5A); end();         // 页写 + 2 字节数据
    begin(); x(0x03); adr3(a); u8 b0 = x(0x00), b1 = x(0x00); end();
    if (b0 != 0xA5 || b1 != 0x5A) { LOGW("存档自检① Flash 写读回不符（期望 A5 5A 实得 %02X %02X）", b0, b1); fails++; }
    else LOGI("存档自检① Flash 页写/读回 通过（0x%X = %02X %02X，地址字节=%u）", a, b0, b1, NB);

    // ② 状态/识别：RDSR 与 RDID
    begin(); x(0x05); u8 sr = x(0x00); end();
    begin(); x(0x9F); u8 i0 = x(0x00), i1 = x(0x00), i2 = x(0x00); end();
    LOGI("存档自检② RDSR=0x%02X RDID=%02X %02X %02X", sr, i0, i1, i2);

    // ③ 扇区擦除：写脏 → 4KB 擦 → 全 0xFF
    begin(); x(0x06); end();
    begin(); x(0x20); adr3(a & ~0xFFFu); end();
    begin(); x(0x03); adr3(a); u8 c0 = x(0x00), c1 = x(0x00); end();
    if (c0 != 0xFF || c1 != 0xFF) { LOGW("存档自检③ 4KB 擦除后未还原为 0xFF（实得 %02X %02X）", c0, c1); fails++; }
    else LOGI("存档自检③ 4KB 扇区擦除 通过（0x%X = FF FF）", a);

    // ④ EEPROM 协议（0x0A 写 + 单/双地址字节）：按当前容量推导的地址字节数写入并读回
    u32 e = 0x40, n = NB;
    begin(); x(0x0A); for (u32 k = n; k-- > 0;) x((u8)(e >> (8 * k))); x(0x3C); end();
    begin(); x(0x03); for (u32 k = n; k-- > 0;) x((u8)(e >> (8 * k))); u8 d0 = x(0x00); end();
    if (d0 != 0x3C) { LOGW("存档自检④ EEPROM 写读回不符（期望 3C 实得 %02X）", d0); fails++; }
    else LOGI("存档自检④ EEPROM 写/读回 通过（0x%X = 3C）", e);

    // ⑤ 越界环绕：容量边界上的地址按掩码环绕（不得崩/不得越界写）
    u32 w = (u32)save.size();
    begin(); x(0x06); end();
    begin(); x(0x03); adr3(w - 1); u8 last = x(0x00), wrap = x(0x00); end();
    LOGI("存档自检⑤ 末字节=0x%02X 环绕后首字节=0x%02X（容量 0x%X，掩码环绕正常）", last, wrap, w);

    SaveAuxSelect(0x8000);
    // 还原缓冲与统计（自检不得留下任何痕迹）
    save.swap(snap);
    saveDirty = dirty0; saveWrBytes = wr0; saveEraseOps = er0; saveReadBytes = rd0;
    saveWriteEnable = wel0; saveState = 0;
    LOGI("存档自检: %s（失败项 %d，缓冲已还原）", fails ? "FAIL" : "PASS", fails);
    return fails == 0;
}

// ============================ SWI HLE ============================
static void DecompressLZ77(u8* dst, const u8* src, u32 dstLimit)
{
    u32 pos = 0;                 // 目标位置
    const u8* p = src;
    u8 header = *p++;
    if ((header & 0xF0) != 0x10) return;
    u8 bHi = *p++;
    u8 bLo = *p++;
    u32 len = ((u32)(header & 0x0F) << 16) | ((u32)bHi << 8) | (u32)bLo;
    u32 out = 0;
    while (out < len) {
        u8 flags = *p++;
        for (int i = 0; i < 8 && out < len; i++) {
            if (flags & 0x80) {
                u8 b1 = *p++, b2 = *p++;
                u32 count = (b1 >> 4) + 3;
                u32 disp = ((u32)(b1 & 0x0F) << 8) | b2;
                u32 srcIdx = out - disp - 1;
                for (u32 k = 0; k < count && out < len && pos < dstLimit; k++) {
                    dst[out] = dst[srcIdx + k];
                    out++;
                }
            } else {
                if (pos < dstLimit) dst[out] = *p++;
                else p++;
                out++;
            }
            flags <<= 1;
        }
        pos = out;
    }
}

static void DecompressRL(u8* dst, const u8* src, u32 dstLimit)
{
    const u8* p = src;
    u8 header = *p++;
    if ((header & 0xF0) != 0x30) return;
    u8 bHi = *p++;
    u8 bLo = *p++;
    u32 len = ((u32)(header & 0x0F) << 16) | ((u32)bHi << 8) | (u32)bLo;
    u32 out = 0;
    while (out < len) {
        u8 b = *p++;
        if (b & 0x80) {
            u32 count = (b & 0x7F) + 3;
            u8 val = *p++;
            for (u32 k = 0; k < count && out < dstLimit; k++) dst[out++] = val;
        } else {
            u32 count = (b & 0x7F) + 1;
            for (u32 k = 0; k < count && out < dstLimit; k++) dst[out++] = *p++;
        }
    }
}

static void DecompressDiff8(u8* data, u32 len, bool is16)
{
    if (!is16) {
        u8 cur = 0;
        for (u32 i = 0; i < len; i++) { cur += data[i]; data[i] = cur; }
    } else {
        u16 cur = 0;
        u32 words = len / 2;
        u16* d = (u16*)data;
        for (u32 i = 0; i < words; i++) { cur += d[i]; d[i] = cur; }
    }
}

static void DecompressHuffman(u8* dst, const u8* src, u32 dstLimit)
{
    const u8* p = src;
    u8 header = *p++;
    u32 treelen = (header & 0x0F) * 2 + 1;   // 树的字节长度
    // 构建表（简化：逐位遍历二叉树）
    struct Node { int child0, child1; u8 val; bool leaf; };
    static Node nodes[512];
    int nodeCount = 1;
    // 读取树：8 位版本
    const u8* tree = p;
    u32 bitpos = 0;
    (void)bitpos;
    // 使用递归式解析
    struct Ctx { const u8* data; u32 pos; } ctx = { tree, 0 };
    std::function<int()> build = [&](void) -> int {
        u8 b = 0;
        if (ctx.pos < treelen) b = ctx.data[ctx.pos++];
        int idx = nodeCount++;
        if (b & 0x80) { nodes[idx].leaf = true; nodes[idx].val = b; }
        else {
            nodes[idx].leaf = false;
            nodes[idx].child0 = build();
            nodes[idx].child1 = build();
        }
        return idx;
    };
    int root = build();

    // 数据流
    const u8* data = tree + treelen;
    u32 len = dstLimit;
    u32 outBits = 0;
    u32 bytePos = 0;
    while (outBits / 8 < len) {
        int cur = root;
        while (!nodes[cur].leaf) {
            u8 b = data[bytePos / 8];
            int bit = (b >> (7 - (bytePos % 8))) & 1;
            bytePos++;
            cur = bit ? nodes[cur].child1 : nodes[cur].child0;
            if (cur <= 0 || cur >= 512) return;
        }
        dst[outBits / 8] = nodes[cur].val;
        outBits += 8;
    }
}

bool NDS::HleSWI(int cpu, u32 num)
{
    CPU<BusView>& c = (cpu == 0) ? cpu9 : cpu7;
    swiHist[cpu][num & 0xFF]++;
    static int logC = 0;
    if (logC < 60) { LOGI("SWI cpu%d num=0x%02X PC=0x%08X (r0=0x%X r1=0x%X r2=0x%X)", cpu, num, c.r[15], c.r[0], c.r[1], c.r[2]); logC++; }

    // 解压/过滤类 SWI 交给安全实现
    if (num >= 0x10 && num <= 0x18) {
        extern bool SafeSWI(NDS*, int, u32);
        return SafeSWI(this, cpu, num);
    }

    switch (num) {
        case 0x00:   // SoftReset
            LOGW("SWI SoftReset");
            return false;
        case 0x01:   // WaitByLoop(r0=循环次数)：真实消耗时间（约 3 周期/次）
            c.idleCycles += c.r[0] * 3;
            return false;
        case 0x02:   // Halt
            return true;
        case 0x03: {   // Sleep（ARM7）：HLE 按 r0 单位消耗时间（约 4 周期/单位）
            // 真实 BIOS 会在 POWCNT1 允许时进入低功耗并等待中断；
            // 自研 HLE 用等效空转替代，保证另一 CPU 能推进（IPC 握手依赖此时序）。
            if (cpu == 1) c.idleCycles += (c.r[0] ? c.r[0] : 1) * 4;
            return false;
        }
        case 0x04: {   // IntrWait(r0=discard, r1=mask)
            u32 mask = c.r[1] & 0xFFFF;
            if (mask == 0) return false;
            if (c.r[0] && (if_[cpu] & mask)) { if_[cpu] &= ~mask; UpdateIRQ(cpu); return false; }
            if (if_[cpu] & mask) return false;
            intrWaitMask[cpu] = mask;
            return true;
        }
        case 0x05: {   // VBlankIntrWait
            if (if_[cpu] & 1) { if_[cpu] &= ~1u; UpdateIRQ(cpu); return false; }
            intrWaitMask[cpu] = 1;
            return true;
        }
        case 0x06: {   // ★ NDS ARM7 的 SWI6 = Halt（不是 GBA 表的 Div）
            // 依据：tools/ref/FreeBIOS_Data.h 的 bios_ntr_arm7 反汇编——SWI 跳表 index6 → 0x114C：
            //   MOV r0,#0x04000000; MOV r2,#0x80; STRB r2,[r0,#0x301]  (HALTCNT=0x80) → 进停机
            // 游戏 RTOS 的等待原语就是 {关中断; SWI6;} 死循环（0x037FDC10/0x037FDC18），
            // 停机唤醒后由 cpu.h Run() 立即取中断（不受 CPSR I 位约束）才能退出等待。
            static int lg6 = 0;   // 调试：记录调用点
            if (lg6 < 40) { LOGI("SWI6 cpu%d PC=0x%08X LR=0x%08X r0=0x%X r1=0x%X r2=0x%X r3=0x%X sp=0x%08X", cpu,
                                 c.r[15] - 2, c.r[14] - 2, c.r[0], c.r[1], c.r[2], c.r[3], c.r[13]); lg6++; }
            // 真机该 SWI 只写 HALTCNT 进停机并返回，不碰 r0-r3（FreeBIOS 0x114C 无除法代码）。
            return true;   // 停机：等中断事件到来后由 Run() 唤醒并立即取中断
        }
        case 0x07: {   // Div64（简化）
            s32 n = (s32)c.r[0], d = (s32)c.r[2];
            if (d == 0) { c.r[0] = 0; c.r[1] = (u32)n; }
            else { c.r[0] = (u32)(n / d); c.r[1] = (u32)(n % d); }
            return false;
        }
        case 0x08: {   // Sqrt
            c.r[0] = (u32)(u32)sqrt((double)(u32)c.r[0]);
            return false;
        }
        case 0x09: {   // GetCRC16
            const u8* src = (const u8*)&mainRAM[0] + 0;   // 占位
            u32 addr = c.r[0], len = c.r[1];
            u32 crc = (c.r[2] == 0) ? 0xFFFF : c.r[2];
            for (u32 i = 0; i < len; i++) {
                u8 b = (u8)ReadMem(cpu, addr + i, 1);
                crc ^= b;
                for (int k = 0; k < 8; k++) crc = (crc & 1) ? ((crc >> 1) ^ 0xA001) : (crc >> 1);
            }
            c.r[0] = crc & 0xFFFF;
            (void)src;
            return false;
        }
        case 0x0A: c.r[0] = 0; return false;   // IsDebugger
        case 0x0B: {   // CpuSet
            u32 src = c.r[0], dst = c.r[1], cnt = c.r[2] & 0x1FFFFF, ctrl = c.r[2];
            bool is32 = (ctrl & (1u << 26)) != 0;
            bool fill = (ctrl & (1u << 24)) != 0;
            u32 unit = is32 ? 4 : 2;
            src &= ~(unit - 1);
            dst &= ~(unit - 1);
            if (fill) {
                u32 val = ReadMem(cpu, src, is32 ? 4 : 2);
                for (u32 i = 0; i < cnt; i++) WriteMem(cpu, dst + i * unit, val, is32 ? 4 : 2);
            } else {
                for (u32 i = 0; i < cnt; i++) {
                    u32 val = ReadMem(cpu, src + i * unit, is32 ? 4 : 2);
                    WriteMem(cpu, dst + i * unit, val, is32 ? 4 : 2);
                }
            }
            return false;
        }
        case 0x0C: {   // CpuFastSet
            u32 src = c.r[0] & ~3u, dst = c.r[1] & ~3u, cnt = c.r[2] & 0x1FFFFF;
            bool fill = (c.r[2] & (1u << 24)) != 0;
            if (fill) {
                u32 val = ReadMem(cpu, src, 4);
                for (u32 i = 0; i < cnt; i++) WriteMem(cpu, dst + i * 4, val, 4);
            } else {
                for (u32 i = 0; i < cnt; i++) WriteMem(cpu, dst + i * 4, ReadMem(cpu, src + i * 4, 4), 4);
            }
            return false;
        }
        case 0x0D: {   // （NDS：Sqrt 的另一种编号）
            c.r[0] = (u32)sqrt((double)(u32)c.r[0]);
            return false;
        }
        case 0x0E: {   // ★ R1854: NDS7/NDS9 SWI 0x0E = GetCRC16(r0=initial, r1=addr, r2=len)（GBATEK 多项式 0xA001，返回 16 位零扩展）
            u32 crc = c.r[0] & 0xFFFFu;
            const u32 addr = c.r[1];
            const u32 len = c.r[2];
            for (u32 i = 0; i < len; i++) {
                crc ^= (u32)(u8)ReadMem(cpu, addr + i, 1);
                for (int k = 0; k < 8; k++)
                    crc = (crc & 1u) ? ((crc >> 1) ^ 0xA001u) : (crc >> 1);
            }
            c.r[0] = crc & 0xFFFFu;
            return false;
        }
        case 0x0F:   // IsDebugger（保留无操作）
            return false;
        case 0x10: {   // BitUnPack
            u32 src = c.r[0], dst = c.r[1];
            u32 infoSrcLen = ReadMem(cpu, c.r[2] + 0, 2);
            u32 srcBitLen = ReadMem(cpu, c.r[2] + 2, 1);
            u32 dstBitLen = ReadMem(cpu, c.r[2] + 3, 1);
            u32 dataOffset = ReadMem(cpu, c.r[2] + 4, 2);
            if (srcBitLen == 0 || dstBitLen == 0) return false;
            u32 srcMask = (1u << srcBitLen) - 1;
            u32 outPos = 0, bitpos = 0;
            for (u32 i = 0; i < infoSrcLen * 8 && (i / srcBitLen) < (infoSrcLen * 8) / srcBitLen; i += srcBitLen) {
                u32 bitIndex = i;
                u32 byteIdx = bitIndex / 8;
                u32 shift = bitIndex % 8;
                u32 v = ReadMem(cpu, src + byteIdx, 1);
                if (shift + srcBitLen > 8) v |= ReadMem(cpu, src + byteIdx + 1, 1) << 8;
                v = (v >> shift) & srcMask;
                u32 val = v + dataOffset;
                // 写入 dstBitLen 位
                u32 outByte = outPos / 8;
                u32 outShift = outPos % 8;
                u32 cur = ReadMem(cpu, dst + outByte, 1);
                cur = (cur & ~(((1u << dstBitLen) - 1) << outShift)) | (val << outShift);
                WriteMem(cpu, dst + outByte, cur & 0xFF, 1);
                if (outShift + dstBitLen > 8) WriteMem(cpu, dst + outByte + 1, (val >> (8 - outShift)) & 0xFF, 1);
                outPos += dstBitLen;
                (void)bitpos;
            }
            return false;
        }
        case 0x11:   // LZ77UnCompWram
        case 0x12:   // LZ77UnCompVram
        {
            u32 src = c.r[0], dst = c.r[1];
            u8* tmp = (u8*)malloc(0x400000);
            if (!tmp) return false;
            // 从内存取源数据
            const u8* sp = &rom[0] + 0;
            (void)sp;
            // 逐字节读取源（通过总线）
            std::vector<u8> srcBuf;
            {
                u32 limit = 0x40000;
                for (u32 i = 0; i < limit; i++) {
                    u8 b = (u8)ReadMem(cpu, src + i, 1);
                    srcBuf.push_back(b);
                    if (i > 8) {
                        // 估算结束（不重要，解压函数按长度处理）
                    }
                }
            }
            memset(tmp, 0, 0x400000);
            DecompressLZ77(tmp, srcBuf.data(), 0x400000);
            // 写回
            u32 outLen = 0x400000;
            for (u32 i = 0; i < outLen; i += 2) {
                if (num == 0x12) {
                    u32 v = tmp[i] | (tmp[i + 1] << 8);
                    WriteMem(cpu, dst + i, v, 2);
                } else {
                    u32 v = tmp[i];
                    WriteMem(cpu, dst + i, v, 1);
                }
            }
            free(tmp);
            return false;
        }
        case 0x13: {   // HuffmanUnComp
            u32 src = c.r[0], dst = c.r[1];
            std::vector<u8> srcBuf;
            for (u32 i = 0; i < 0x40000; i++) srcBuf.push_back((u8)ReadMem(cpu, src + i, 1));
            u8* tmp = (u8*)malloc(0x100000);
            if (!tmp) return false;
            memset(tmp, 0, 0x100000);
            DecompressHuffman(tmp, srcBuf.data(), 0x100000);
            for (u32 i = 0; i < 0x100000; i += 2) {
                u32 v = tmp[i] | (tmp[i + 1] << 8);
                WriteMem(cpu, dst + i, v, 2);
            }
            free(tmp);
            return false;
        }
        case 0x14:   // RLUnCompWram
        case 0x15: { // RLUnCompVram
            u32 src = c.r[0], dst = c.r[1];
            std::vector<u8> srcBuf;
            for (u32 i = 0; i < 0x40000; i++) srcBuf.push_back((u8)ReadMem(cpu, src + i, 1));
            u8* tmp = (u8*)malloc(0x400000);
            if (!tmp) return false;
            memset(tmp, 0, 0x400000);
            DecompressRL(tmp, srcBuf.data(), 0x400000);
            for (u32 i = 0; i < 0x400000; i += 2) {
                if (num == 0x15) WriteMem(cpu, dst + i, tmp[i] | (tmp[i+1] << 8), 2);
                else WriteMem(cpu, dst + i, tmp[i], 1);
            }
            free(tmp);
            return false;
        }
        case 0x16:   // Diff8bitUnFilterWram
        case 0x17: { // Diff8bitUnFilterVram
            u32 src = c.r[0], dst = c.r[1];
            u32 len = 0x40000;
            u8* tmp = (u8*)malloc(len);
            if (!tmp) return false;
            for (u32 i = 0; i < len; i++) tmp[i] = (u8)ReadMem(cpu, src + i, 1);
            DecompressDiff8(tmp, len, false);
            for (u32 i = 0; i < len; i++) WriteMem(cpu, dst + i, tmp[i], 1);
            free(tmp);
            return false;
        }
        case 0x18: {   // Diff16bitUnFilter
            u32 src = c.r[0], dst = c.r[1];
            u32 len = 0x40000;
            u8* tmp = (u8*)malloc(len);
            if (!tmp) return false;
            for (u32 i = 0; i < len; i += 2) {
                u16 v = (u16)ReadMem(cpu, src + i, 2);
                *(u16*)(tmp + i) = v;
            }
            DecompressDiff8(tmp, len, true);
            for (u32 i = 0; i < len; i += 2) WriteMem(cpu, dst + i, *(u16*)(tmp + i), 2);
            free(tmp);
            return false;
        }
        default:
            return false;
    }
}

// ============================ ROM 载入与复位 ============================
bool NDS::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = OpenFileUTF8(path, L"rb");
    if (!f) { err = "无法打开 ROM 文件"; return false; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len < 0x1000) { fclose(f); err = "文件过小，不是有效的 NDS ROM"; return false; }
    rom.resize((size_t)len);
    size_t rd = fread(rom.data(), 1, (size_t)len, f);
    fclose(f);
    if (rd != (size_t)len) { err = "读取 ROM 失败"; return false; }

    // 解析头部
    const u8* h = rom.data();
    arm9RomOff = *(u32*)(h + 0x20);
    arm9Entry  = *(u32*)(h + 0x24);
    arm9Ram    = *(u32*)(h + 0x28);
    arm9Size   = *(u32*)(h + 0x2C);
    arm7RomOff = *(u32*)(h + 0x30);
    arm7Entry  = *(u32*)(h + 0x34);
    arm7Ram    = *(u32*)(h + 0x38);
    arm7Size   = *(u32*)(h + 0x3C);

    char code[5] = {0};
    memcpy(code, h + 0x0C, 4);
    gameCode = code;
    char title[13] = {0};
    memcpy(title, h, 12);
    romTitle = title;

    if (arm9RomOff >= rom.size() || arm7RomOff >= rom.size() || arm9Size == 0 || arm7Size == 0) {
        err = "ROM 头部无效（不是 NDS 游戏？）";
        return false;
    }
    LOGI("ROM 载入: %s [%s] ARM9 0x%X+0x%X(入口 0x%X) ARM7 0x%X+0x%X(入口 0x%X)",
         romTitle.c_str(), gameCode.c_str(), arm9RomOff, arm9Size, arm9Entry, arm7RomOff, arm7Size, arm7Entry);
    // 核实例会跨游戏复用。新卡带从空白芯片开始，软复位则保留已有存档。
    save.assign(0x80000, 0xFF);
    saveAddrBytesCfg = 3;
    saveDirty = false;
    savePath.clear();
    loaded = true;
    ndshd::Attach(*this);
    return true;
}

void NDS::Reset()
{
    ndshd::Invalidate(*this);
    geFifo.Reset();   // R1582: 3D 命令 FIFO
    geRender.Reset();   // R1583
    nds3d::Reset();     // R1859: 真机硬件 3D 管线复位
    for (int i = 0; i < 256 * 192; i++) { geFrame[i] = 0; geZbuf[i] = 1 << 30; }
    NdsResetHiRes3D();
    geTriDrawn = 0;
    geVtxStage = 0;
    geColorStage = 0;
    geMtxTop = 0;
    geLightOn = false; geNormalStage = 0; geLightVecStage = 0;
    geTraceHash = 2166136261u; geTraceCount = 0;   // R1626
    // R1639: \u4fdd\u7559\u6a21\u5f0f\u5f00\u5173\uff08\u73af\u5883\u53d8\u91cf\uff0c\u9ed8\u8ba4\u5173\uff09
    {
        const char* rv = std::getenv("Y_NDS3D_RETAINED");
        geRender.retained = (rv && rv[0] == '1');
    }

    geLightCount = 0;
    geLightDir2[0] = geLightDir2[1] = geLightDir2[2] = 0;
    geLightDir[0] = 0; geLightDir[1] = 0; geLightDir[2] = 65536;
    geNormal[0] = 0; geNormal[1] = 0; geNormal[2] = 65536;
    GeMtxIdentity();
    geMtxLoading = false; geMtxParams = 0;
    geTexOn = false; geTexCoordStage = 0;
    geFogColor = 0; geFogDensity = 0;
    gePolyAlpha = 31; gePolyStage = 0;
    geColorKey = 0; geColorKeyStage = 0;
    geOutlineN = 0; geOutlineColor = 0; geOutlineStage = 0;
    geTexFilter = 0; geTexFilterStage = 0;
    geRender.texFilter = 0;
    geRender.outlineN = 0;
    geRender.colorKey = 0;
    geRender.polyAlpha = 31;
    geFogStage = 0;
    geRender.fogDensity = 0;
    geRender.useTex = false;
    for (int i = 0; i < 64; i++) geTex[i] = 0;
    for (int i = 0; i < 256; i++) geTexPal[i] = (unsigned short)(i * 7);
    geGxStat = 0;
    // R1325c: screenTop/screenBot 必须清零 —— 否则每次运行的初始画面是堆残留
    //   （桌面端连跑 3 次哈希全不同：F7AE… / 84BF… / F99D…，而 nonUniform 恒定）
    memset(screenTop, 0, sizeof(screenTop));
    memset(screenBot, 0, sizeof(screenBot));
    // R1325f: 逐行寄存器快照 —— 之前没初始化，未写过的行被读时拿到堆残留
    //   ⇒ 逐帧哈希在第 135 帧起每次都不同（134 帧前完全一致）。
    memset(lineReg, 0, sizeof(lineReg));

    if (!mainRAM) mainRAM = (u8*)calloc(1, 4 * 1024 * 1024);
    memset(mainRAM, 0, 4 * 1024 * 1024);
    NdsResetItcm();
    g_spi[0] = SpiState();
    g_spi[1] = SpiState();
    g_savFrameDataReads = 0;
    memset(wramShared, 0, sizeof(wramShared));
    memset(wram7, 0, sizeof(wram7));
    memset(vram, 0, sizeof(vram));
    memset(pal, 0, sizeof(pal));
    memset(oam, 0, sizeof(oam));
    memset(io, 0, sizeof(io));
    memset(io7, 0, sizeof(io7));
    memset(ioB, 0, sizeof(ioB));
    // ★ R1852 修正：POWCNT1 位于 0x04000304（0x04000204 为 EXMEMCNT，此前误读导致游戏写 0x04000304 bit15=1
    //   切屏时上/下屏倒置，触屏界面被画到上屏并在横屏并排模式无法点击）。RenderLineAll 按 io[0x304..0x305] bit15 路由。
    memset(wifi, 0, sizeof(wifi));
    memset(timers, 0, sizeof(timers));
    timerActiveMask[0] = timerActiveMask[1] = 0;
    pal565Gen[0] = pal565Gen[1] = ~0ULL;
    oamBuckGen[0] = oamBuckGen[1] = ~0ULL;
    memset(dma, 0, sizeof(dma));
    memset(fifo, 0, sizeof(fifo));
    memset(vramCnt, 0, sizeof(vramCnt));   // 第 22 轮：VRAM bank 全部禁用 → RemapVRAM 后置回退线性
    RemapVRAM();
    fifoCount[0] = fifoCount[1] = 0;
    ipcSync[0] = ipcSync[1] = 0;
    ipcFifoCtrl[0] = ipcFifoCtrl[1] = 0;
    ime[0] = ime[1] = 0; ie[0] = ie[1] = 0; if_[0] = if_[1] = 0;
    intrWaitMask[0] = intrWaitMask[1] = 0;
    romReadZero = false;
    frameCount = 0;
    scanline = 0;
    lastLine = 0;   // 第 32 轮：跨帧行号跟踪需一并复位
    cardCmdCount = cardReadBlocks = cardBytes = 0;
    cardFirstAddr = cardLastAddr = cardMaxAddr = 0;
    vramWrites = palWrites = oamWrites = 0;
    vramLastFrame = palLastFrame = oamLastFrame = 0;
    memset(vramBucket, 0, sizeof(vramBucket));

    // 第 25 轮：初始化 RTC（0x04000138）。此前完全未实现，游戏 ARM7 每帧约 4 次读写该寄存器
    // 拿日期/时间；返回 0 会让《牧场物语》卡在初始画面。RtcReset 用宿主机本地时间填充 BCD。
    RtcReset();
    // 第 25 轮：数学单元复位（DIVCNT/SQRTCNT）
    divCnt = sqrtCnt = 0;
    divNumer[0] = divNumer[1] = divDenom[0] = divDenom[1] = 0;
    divQuot[0] = divQuot[1] = divRem[0] = divRem[1] = 0;
    sqrtRes = sqrtVal[0] = sqrtVal[1] = 0;
    // 第 26 轮：SPU 复位（通道块 + start 忙计时）
    memset(spuChBlk, 0, sizeof(spuChBlk));
    memset(spuChBusy, 0, sizeof(spuChBusy));
    spuStartCnt = 0;

    // 载入 ARM9/ARM7 到主存
    if (!rom.empty()) {
        memcpy(mainRAM + (arm9Ram & 0x3FFFFF), rom.data() + arm9RomOff, arm9Size);
        memcpy(mainRAM + (arm7Ram & 0x3FFFFF), rom.data() + arm7RomOff, arm7Size);

        // 真机 BIOS 的引导写入（游戏 ARM7 引导管理器依赖，实测缺一不可）：
        //  - 0x027FFE00：卡带头部 0x200 字节副本（游戏从 0x027FFE60 取“常规卡带控制字”，否则 ROMCTRL 为 0）
        //  - 0x027FFC1F bit0=1：选“读卡比对”推进路径；为 0 则改等 IF bit20（卡带 IRQ，本模拟器无生产者）
        // ★ 第 24 轮新增：0x027FF800 / 0x027FFC00 = “卡带身份字”（ROM 首个 dword）快照。
        //   根因链（本轮反汇编坐实）：
        //     ARM7 主循环 0x037F8430 → 0x03803718（10 帧超时看门狗）→ 0x03803884
        //       → 0x0380381C：ptr = ([0x027FFC10]==0 ? 0x027FF800 : 0x027FFC00)；saved = *ptr
        //                     cur = 0x038031E4()（= 0x038032C4：发 0xB8 命令读 ROM addr 0 的 4 字节）
        //                     if (cur != saved) → *(0x03809BE8)=1
        //       → 0x03803884 返回非 0 ⇒ 发 ch14 cmd17（[0x03807918]==0 时不抑制）
        //   而 cmd17 在 ARM9 侧是 panic：0x0214A648 收 cmd17 → 回调 *(0x022C2F44) 恒为 NULL
        //   （全镜像无注册者）→ 0x0214A5F8 发 ch14 cmd1 → 0x0214A624 永久停机；ARM7 收 cmd1 亦停机。
        //   ⇒ 这两个槽若为 0，第一次读卡（返回 ROM[0..3] = "BOKU"）必然“不等”而误 panic。
        //   真机不会误判 ⇒ BIOS/引导必然已把卡带身份字写入该槽。本模拟器补上这一步。
        for (u32 i = 0; i < 0x200 && i < rom.size(); i++) WriteMem(0, 0x027FFE00 + i, rom[i], 1);
        WriteMem(0, 0x027FFC1F, 1, 1);
        if (rom.size() >= 4) {
            u32 cartId = (u32)rom[0] | ((u32)rom[1] << 8) | ((u32)rom[2] << 16) | ((u32)rom[3] << 24);
            WriteMem(0, 0x027FF800, cartId, 4);
            WriteMem(0, 0x027FFC00, cartId, 4);
            WriteMem(0, 0x027FFC10, 0, 2);   // 选 0x027FF800 槽（真机默认值即 0）
            LOGI("引导：卡带身份字快照 [0x027FF800]=[0x027FFC00]=0x%08X", cartId);
        }
    }
    MakeFirmware(firmware);
    // R1869: 若挂载真机 128KB/256KB 固件则叠加到 SPI 固件缓冲（256KB 自动把末尾 1KB User Settings 映射到 0x1FC00..0x1FFFF 并对齐头偏移 0x3FC0）
    if (s_ndsFw.size() == 0x20000u) {
        memcpy(firmware, s_ndsFw.data(), 0x20000u);
    } else if (s_ndsFw.size() == 0x40000u) {
        memcpy(firmware, s_ndsFw.data(), 0x20000u);
        memcpy(firmware + 0x1FC00u, s_ndsFw.data() + 0x3FC00u, 0x400u);
        firmware[0x20] = 0xC0u;
        firmware[0x21] = 0x3Fu;
    }
    SetupHleBios();
    SetWRAMCnt(3);      // 直启：与真实 BIOS 留给 ARM7 的状态一致（32KB 共享 WRAM 先给 ARM7）

    bus9.s = this; bus9.cpu = 0;
    bus7.s = this; bus7.cpu = 1;
    cpu9.bus = &bus9;
    cpu7.bus = &bus7;
    cpu9.cpuIdx = 0;
    cpu7.cpuIdx = 1;

    cpu9.Reset(arm9Entry, 0x03002F7C, MODE_SVC);
    cpu9.r[12] = arm9Entry; cpu9.r[14] = arm9Entry;
    cpu9.bank_r13[2] = 0x03003F80;      // IRQ 栈
    cpu9.vectorBase = 0xFFFF0000;

    cpu7.Reset(arm7Entry, 0x0380FD80, MODE_SVC);
    cpu7.r[12] = arm7Entry; cpu7.r[14] = arm7Entry;
    cpu7.bank_r13[2] = 0x0380FF80;      // IRQ 栈
    cpu7.vectorBase = 0x00000000;

    // 默认 IO 状态
    *(u16*)&io[0x130] = keyInput;
    *(u16*)&io[0x1A0] = 0;
    *(u32*)&io[0x208] = 0;

    LOGI("系统复位完成：等待游戏执行");
    // 启动校验：确认 ARM9 代码与常量表拷贝正确
    LOGI("校验 mainRAM[0x858]=0x%08X [0x8DC]=0x%08X（应为 EB000028 / 027C0000）",
         *(u32*)(mainRAM + 0x858), *(u32*)(mainRAM + 0x8DC));
    LOGI("校验总线读 0x020008DC=0x%08X 0x02000858=0x%08X", ReadMem(0, 0x020008DC, 4), ReadMem(0, 0x02000858, 4));
}

// ★ 第 56 轮：渲染模式（进程内缓存一次）
//   perLine = true  （默认）  ⇒ RunFrame 内**逐扫描线渲染**：寄存器与显存内容都是"该行当时"的状态
//   perLine = false          ⇒ **帧末整体渲染**（`HMDS_NOLATCH=1`）：
//                              useLR = true（`HMDS_LINELATCH=1`）时用逐行寄存器快照（= 第 55 轮行为），
//                              useLR = false 时用帧级寄存器（= 第 52..54 轮行为）
static bool RenderPerLine()
{
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("HMDS_NOLATCH");
        v = (e && *e) ? 0 : 1;
    }
    return v != 0;
}
static bool RenderUseLineLatch()          // 仅"帧末整体渲染"模式下有意义
{
    static int v = -1;
    if (v < 0) {
        const char* e = getenv("HMDS_LINELATCH");
        v = (e && *e) ? 1 : 0;
    }
    return v != 0;
}

// ============================ 帧循环 ============================
// R1266: 分项计时全局量（供 --nds-perf 读取）
bool g_ndsPerfDetailOn = false;
unsigned long long g_ndsPerfArm9Ns = 0, g_ndsPerfArm7Ns = 0;
unsigned long long g_ndsPerfSpuNs = 0, g_ndsPerfRenderNs = 0;
static bool g_ndsSkipRender = false;
void NdsSetSkipRender(bool skip) { g_ndsSkipRender = skip; }
bool NdsGetSkipRender() { return g_ndsSkipRender; }

// R1857: 1x 原速 120Hz 硬件 2D PPU 子帧插值：行 192 VBlank IRQ 之前捕获真实显示态（严格对齐 Frame N，杜绝 VBlank 写 N+1 相位错位）
struct NdsPpuDispSnap {
    bool valid = false;
    u64  frameCount = 0;
    u16  powcnt1 = 0;
    bool rasterSplit[2] = { false, false };
    u8   io[2][0x70] = {};
    u8   oam[0x800] = {};
    u8   pal[0x800] = {};
};
static bool g_ndsInterpEnabled = false;
static NdsPpuDispSnap g_ndsDispPrev;
static NdsPpuDispSnap g_ndsDispCur;
static u8   g_ndsLine0Io[2][0x4C] = {};
static bool g_ndsCurRasterSplit[2] = { false, false };

static inline void NdsCaptureDisplayedAtVBlank(const NDS& s)
{
    g_ndsDispPrev = g_ndsDispCur;
    g_ndsDispCur.frameCount = s.frameCount;
    g_ndsDispCur.powcnt1 = (u16)(s.io[0x304] | (s.io[0x305] << 8));
    g_ndsDispCur.rasterSplit[0] = g_ndsCurRasterSplit[0];
    g_ndsDispCur.rasterSplit[1] = g_ndsCurRasterSplit[1];
    std::memcpy(g_ndsDispCur.io[0], s.io, 0x70);
    std::memcpy(g_ndsDispCur.io[1], s.ioB, 0x70);
    std::memcpy(g_ndsDispCur.oam, s.oam, 0x800);
    std::memcpy(g_ndsDispCur.pal, s.pal, 0x800);
    g_ndsDispCur.valid = true;
}

void NDS::RunFrame()
{

    // ★ 第 21 轮修正一：指令预算 = 真机每帧周期数（cpu.h 每条指令 bus->Tick(1)，故 1 指令 = 1 周期）
    //   旧值 560000/280000 只有真机一半 —— 实测 ARM9 TMR0（F/64 + 16 位溢出）300 帧仅触发 39 次，
    //   而真机为 1120380/64/65536*300 ≈ 80 次。改用点时钟推导：
    //     点时钟 5.586MHz；每线 355 点、每帧 263 线；ARM9 = 12 周期/点，ARM7 = 6 周期/点
    const u32 budget9 = kCyPerFrame9;         // 1,120,380
    const u32 budget7 = kCyPerFrame9 / 2;     //   560,190
    u32 b9 = budget9, b7 = budget7;
    u32 chunk = 128;

    // ★ 第 21 轮修正二：真正的扫描线推进。
    //   旧实现声明了 vblankQuota 却从未使用 ⇒ vblankFlag 与 VCOUNT=192 在**整帧**恒定不变，
    //   DISPSTAT 位0/位1 与 VCOUNT 全成静态值，任何"等 HBlank / 等 VCount 匹配 / 等 VBlank 下降沿"
    //   的轮询都会永久自旋。现在按帧内已推进的 ARM9 周期驱动扫描线：
    //     线号 = 已推进周期 / 4260；行内点号 >= 256 为 HBlank；线号 >= 192 为 VBlank（占 27% 帧）
    frameCycles9 = 0;
    vblankFlag = false;
    hblankFlag = false;
    scanline = 0;
    u32 curLineF = 0;
    u32 lineStartCyc = 0;
    u32 nextLineCyc = kCyPerLine9;
    u32 hblankCyc = 256u * kCyPerDot9;
    // ★ 第 54 轮：重置「本帧窗口相关寄存器写入」跟踪（RenderEngine 在帧末读取它做兜底判定）
    winWrLine = -1;
    winMidFrame = false;
    winWrCnt = 0;
    // ★ 第 56 轮：逐扫描线渲染模式 ⇒ 本帧尚未渲染任何行（RenderScreens 据此判断是否需要整帧补渲染）
    lineRendered = -1;
    // ★ 第 55 轮：把当前（含上一帧 VBlank 期间写入的）PPU 寄存器值铺满本帧全部 192 个扫描线快照；
    //   本帧内任何 0x000..0x06F 的写入再由 LatchPPU 从当前扫描线起逐行传播。
    //   （仅"帧末整体渲染 + 逐行快照"模式需要；逐扫描线渲染直接读实时寄存器，无需快照。）
    if (!RenderPerLine()) FillLineRegsAll();

    while (b9 > 0 || b7 > 0) {
        // 调试实验：每个 chunk 向 ARM7 写入指定值（验证"抢占触发"假设；chunk 级才能在第 1 帧内生效）
        if (__builtin_expect(g_poke7N != 0, 0)) {
            for (int pi = 0; pi < g_poke7N; pi++)
                WriteMem(1, g_poke7Addr[pi], g_poke7Val[pi], g_poke7Size[pi]);
        }
        // R1857: 双核同时停机快进 —— 当 ARM9 与 ARM7 均处于休眠且无待投递中断时，
        //   计算距离下一扫描线/HBlank 及任意活动定时器溢出之前可安全整块合并的 128 周期块数，
        //   单步推进定时器与 SPU，与逐块推进 100% 逐位等价（NDS 双哈希零漂移）。
        const bool asleep9 = (b9 > 0) && cpu9.halted && !(cpu9.bus->IRQLine() & 2);
        const bool asleep7 = (b7 > 0) && cpu7.halted && !(cpu7.bus->IRQLine() & 2);
        u32 adv9 = 0;                    // 本轮 ARM9 推进的周期（驱动扫描线）
        if (__builtin_expect(asleep9 && asleep7 && g_poke7N == 0 && lastLine == (int)curLineF && b9 >= 256u && b7 >= 128u, 0)) {
            u32 max9 = b9;
            if (b7 * 2u < max9) max9 = b7 * 2u;
            // 严格止步于本扫描线边界之前（以及可见行 HBlank 边界之前）
            if (curLineF < 192u && !hblankFlag) {
                u32 toH = (hblankCyc > frameCycles9) ? (hblankCyc - frameCycles9) : 0u;
                if (toH > 0u) toH -= 1u;
                if (toH < max9) max9 = toH;
            } else {
                u32 toL = (nextLineCyc > frameCycles9) ? (nextLineCyc - frameCycles9) : 0u;
                if (toL > 0u) toL -= 1u;
                if (toL < max9) max9 = toL;
            }
            // 严格止步于任一活动非级联定时器溢出之前，保障零漏中断
            auto boundTimers = [&](int cpu, u32 scale) {
                u32 m = timerActiveMask[cpu];
                while (m && max9 >= 256u) {
                    int t = __builtin_ctz(m);
                    m &= m - 1u;
                    const Timer& tm = timers[cpu][t];
                    if (tm.cascade) continue;
                    u32 ps = tm.prescaler ? tm.prescaler : 1u;
                    u64 rem = (u64)(0x10000u - (u32)tm.counter) * (u64)ps;
                    rem = (rem > tm.sub) ? (rem - tm.sub) : 0u;
                    u64 lim9 = rem * (u64)scale;
                    if (lim9 > 0u) lim9 -= 1u;
                    if (lim9 < (u64)max9) max9 = (u32)lim9;
                }
            };
            boundTimers(0, 1u);
            boundTimers(1, 2u);
            u32 skip9 = max9 & ~127u;    // 保持 128 周期整块对齐（ARM7 = 64 周期整块）
            if (skip9 >= 256u) {
                u32 skip7 = skip9 >> 1;
                if (timerActiveMask[0]) RunTimers(0, skip9);
                if (timerActiveMask[1]) RunTimers(1, skip7);
                if (perfDetail) {
                    const auto _a = std::chrono::steady_clock::now();
                    SpuTick(skip7);
                    perfSpuNs += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - _a).count();
                } else {
                    SpuTick(skip7);
                }
                b9 -= skip9;
                b7 -= skip7;
                frameCycles9 += skip9;
                continue;
            }
        }
        // ★ 第 20 轮死锁根因修复：CPU 停机时**绝不能**清空预算。
        if (b9 > 0) {
            u32 c = chunk < b9 ? chunk : b9;
            u32 n;
            if (__builtin_expect(perfDetail, 0)) {
                const auto _a = std::chrono::steady_clock::now();
                n = asleep9 ? 0 : cpu9.Run(c);
                perfArm9Ns += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - _a).count();
            } else {
                n = asleep9 ? 0 : cpu9.Run(c);
            }
            if (n == 0) { if (timerActiveMask[0]) RunTimers(0, c); b9 -= c; adv9 = c; }
            else        { u32 k = (n > c ? c : n); b9 -= k; adv9 = k; }
        } else if (timerActiveMask[0]) RunTimers(0, chunk);

        if (b7 > 0) {
            u32 c = (chunk / 2) < b7 ? (chunk / 2) : b7;     // ARM7 半速（33MHz vs 67MHz）
            u32 n;
            if (__builtin_expect(perfDetail, 0)) {
                const auto _a = std::chrono::steady_clock::now();
                n = asleep7 ? 0 : cpu7.Run(c);
                perfArm7Ns += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - _a).count();
            } else {
                n = asleep7 ? 0 : cpu7.Run(c);
            }
            if (n == 0) { if (timerActiveMask[1]) RunTimers(1, c); b7 -= c; }
            else        { b7 -= (n > c ? c : n); }
            if (__builtin_expect(perfDetail, 0)) {
                const auto _a = std::chrono::steady_clock::now();
                SpuTick(c);
                perfSpuNs += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - _a).count();
            } else {
                SpuTick(c);                       // 第 26 轮：SPU 通道忙计时（start 位自清）
            }
        } else { if (timerActiveMask[1]) RunTimers(1, chunk / 2); SpuTick(chunk / 2); }
        // 临时调试：io7 破坏陷阱（定位 0xF7xx 递减序列的写入者）
        if (__builtin_expect(!g_io7Trap && (*(u16*)&io7[0] == 0xF7FF || *(u16*)&io7[2] == 0xF7FE ||
                           *(u16*)&io7[0x800] == 0xF3FF || *(u16*)&io7[0xFFE] == 0xF000), 0)) {
            g_io7Trap = true;
            LOGW("io7 陷阱: 帧=%llu io7[0]=0x%04X io7[2]=0x%04X io7[0x800]=0x%04X io7[0xFFE]=0x%04X（导出 ring_io7.txt）",
                 (unsigned long long)frameCount, *(u16*)&io7[0], *(u16*)&io7[2],
                 *(u16*)&io7[0x800], *(u16*)&io7[0xFFE]);
            DumpRing("ring_io7.txt");
        }
        // ---- 扫描线推进（PPU 时序；R1857 增量阈值取代每 128 周期整除取模）----
        if (adv9) {
            int prevLine = lastLine;   // ★ 第 32 轮：跨帧保留，避免每帧第 0 行被"无变化"跳过
            bool prevH = hblankFlag;
            frameCycles9 += adv9;
            while (__builtin_expect(frameCycles9 >= nextLineCyc, 0)) {
                curLineF++;
                lineStartCyc = nextLineCyc;
                nextLineCyc += kCyPerLine9;
                hblankCyc = lineStartCyc + 256u * kCyPerDot9;
            }
            const u32 line = curLineF;
            if (line >= 192) {
                if (prevLine < 192) {
                    if (__builtin_expect(g_ndsInterpEnabled, 0)) NdsCaptureDisplayedAtVBlank(*this);
                    if (!g_ndsSkipRender && !rom.empty() && rom.size() > 0x40000u) nds3d::OnVBlank(*this);
                    vblankFlag = true; RaiseIRQ(0, 1); RaiseIRQ(1, 1);
                    DMATriggerMode(0, 1); DMATriggerMode(1, 1);
                }
                hblankFlag = false;
                scanline = (int)line;
            } else {
                vblankFlag = false;
                hblankFlag = (frameCycles9 >= hblankCyc);
                scanline = (int)line;
                if (__builtin_expect(hblankFlag && !prevH, 0)) {
                    if (dispstatEn[0][0] & 0x10) RaiseIRQ(0, 2);
                    if (dispstatEn[0][1] & 0x10) RaiseIRQ(0, 2);
                    if (dispstatEn[1][0] & 0x10) RaiseIRQ(1, 2);
                    DMATriggerMode(0, 2);
                }
            }
            // VCount 匹配中断（IE 位2）★ 第 34 轮：按 CPU 独立 —— 两核各自维护比较值与使能，
            // 各核只在"本核比较值 == 当前行"时挂起（旧实现两核共用一个比较值，ARM9 写会使 ARM7 失效）。
            if ((int)line != prevLine) {
                // ★ 第 56 轮：**逐扫描线渲染** —— 刚结束的可见行此刻的寄存器与显存内容即"该行当时"的状态。
                //   放在 VCount 中断挂起之前 ⇒ 渲染用的是"该行结束瞬间"的 PPU/显存状态。
                if (perfDetail) {
            const auto _a = std::chrono::steady_clock::now();
            if (!g_ndsSkipRender && RenderPerLine() && prevLine >= 0 && prevLine < 192) RenderLineAll(prevLine);
            perfRenderNs += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - _a).count();
        } else {
            if (!g_ndsSkipRender && RenderPerLine() && prevLine >= 0 && prevLine < 192) RenderLineAll(prevLine);
        }
                if ((dispstatEn[0][0] & 0x20) && (u16)line == (u16)((dispstatEn[0][0] >> 8) & 0xFF)) RaiseIRQ(0, 4);
                if ((dispstatEn[0][1] & 0x20) && (u16)line == (u16)((dispstatEn[0][1] >> 8) & 0xFF)) RaiseIRQ(0, 4);
                if ((dispstatEn[1][0] & 0x20) && (u16)line == (u16)((dispstatEn[1][0] >> 8) & 0xFF)) RaiseIRQ(1, 4);
                // R1858: 真机 GXFIFO 电平中断（IRQ21）—— FIFO 为空且 GXSTAT bit30..31=1/2 且 IE9 bit21 使能时每扫描线补发，
                // 既驱动 MI_SendGXCommandAsync 完整送完所有分块（解锁闪耀太阳/符文工房1），又天然防单帧风暴递归。
                if (__builtin_expect((ie[0] & (1u << 21)) != 0, 0)) {
                    const u32 gxm = (geGxStat >> 30) & 3u;
                    if (gxm == 1u || gxm == 2u) RaiseIRQ(0, 1u << 21);
                }
            }
            lastLine = (int)line;   // ★ 第 32 轮：记录本行，跨帧供 prevLine 使用
        }
        instrCount9 += 0;   // 统计
    }

    // ★ 第 131 轮：金手指逐帧应用（NDS 之前只在面板按键时应用一次，
    //   游戏一旦把那块 RAM 重写回去，金手指就"失效"了 —— 补丁必须每帧重打）。
    if (cheatApplyFrom >= 0 && (int)frameCount >= cheatApplyFrom && cheat.curGame >= 0) {
        cheat.RunEnabled(cheatState, cheatMem);
    }
    frameCount++;

    // R1324: 帧计数只在**启动前 5 秒**输出（原为每秒一行，真机 1 小时刷 3600 行）。
    //   保留启动诊断（确认核心在跑、PC 在哪），去掉长期 I/O 噪声。


    if (frameCount <= 300 && frameCount % 60 == 0) {
        LOGI("帧 %llu: ARM9 PC=0x%08X 指令=%llu | ARM7 PC=0x%08X 指令=%llu",
             (unsigned long long)frameCount, cpu9.r[15], (unsigned long long)cpu9.instrCount,
             cpu7.r[15], (unsigned long long)cpu7.instrCount);
    }
}

// ★ 第 59 轮诊断：OBJ 两条路径各自写入的像素数（用于比对"旋转路径是否与普通路径等价"）
static long g_rotPix = 0;
static long g_normPix = 0;
static long g_affPix = 0;           // ★ 第 59 轮诊断：BG 仿射路径写入像素数

// ==================== 2D 渲染（第 25 轮）====================
// 逻辑照搬 tools/render24.py：4 层文本 BG（16/256 色，支持翻转/滚动/size）与 OBJ，
// 按优先级合成（数字小=在上）。引擎 A=上屏、引擎 B=下屏（ioB/pal+0x400/oam+0x400，
// VRAM 窗口 0x06200000 / 0x06600000）。
// 未实现：旋转/缩放 BG 与 OBJ、3D 层。
// ★ 第 53 轮起 **BLDCNT/BLDALPHA/BLDY 色彩特效已实现**（见 RenderEngine 内"色彩特效"段）。
// ★ 第 54 轮起 **窗口（WIN0/WIN1/OBJ 窗口）与马赛克（MOSAIC）已实现**（见 RenderEngine 内对应段）。
// ★ 第 55 轮起 **改为「逐扫描线取寄存器」**（`NDS::lineReg`，见 nds.h）：`DISPCNT`/`BGxCNT`/`BGxOFS`/`WIN*`/`MOSAIC`/
//   `BLDCNT`/`BLDALPHA`/`BLDY`/`MASTER_BRIGHT` 都按**该行当时的值**取用 ⇒ 第 54 轮的「帧内变化兜底」（`winMidFrame`）
//   默认**不再需要**（仅在 `HMDS_WIN_MIDGUARD=1` 或 `HMDS_NOLATCH=1` 时启用）。
//   `HMDS_NOLATCH=1` ⇒ 全部退回"帧末整体渲染"（= 第 52..54 轮行为，供 A/B 对照）。
// ★ 第 102 轮订正：NDS 调色板/直色（2D 与 3D 同）= **bit0-4=R、bit5-9=G、bit10-14=B**（GBATEK 原文：
//   2D 调色板与 GBA 同格式；3D Format7 直色原文 "Bit0-4: Red, Bit5-9: Green, Bit10-14: Blue, Bit15: Alpha"）。
//   R94 曾据误判探针把 bit0-4 当 B ⇒ **R/B 整体颠倒**：绿/白/黑不变（哈希照过），但肤色画成蓝紫、
//   奶黄对话框画成青色、暖褐背景画成冷蓝——R102b 用户报告"颜色问题很大"实证；旧探针 0x04CE 的
//   "深蓝/暗橙"换算本身自相矛盾（两种位序都推不出其数值），系误判。
// R1857: BGR555 -> RGB565 32K 静态查表（消除扩展调色板与位图 OBJ 每像素 7 次位移掩码）
static u16 g_bgr555Lut[32768];
static bool g_bgr555LutReady = false;
static inline void EnsureBgr555Lut()
{
    if (__builtin_expect(g_bgr555LutReady, 1)) return;
    for (u32 v = 0; v < 32768u; v++) {
        u32 r = v & 31u, g = (v >> 5) & 31u, b = (v >> 10) & 31u;
        u32 g6 = (g << 1) | (g >> 4);
        g_bgr555Lut[v] = (u16)((r << 11) | (g6 << 5) | b);
    }
    g_bgr555LutReady = true;
}

static inline u16 Pal2RGB565(u16 v)
{
    return g_bgr555Lut[v & 0x7FFFu];
}

// A slot may be backed by several banks. Simultaneous reads are wired-OR.
struct NdsExtPaletteSlot {
    const u8* banks[3] = {};
    unsigned count = 0;

    void Add(const u8* base) { banks[count++] = base; }

    u16 Color(unsigned palette, unsigned index) const
    {
        const unsigned offset = (palette * 256u + index) * 2u;
        u16 raw = 0;
        for (unsigned i = 0; i < count; ++i) {
            const u8* entry = banks[i] + offset;
            raw |= (u16)(entry[0] | (entry[1] << 8));
        }
        return Pal2RGB565(raw);
    }
};

u8 NDS::VramByte(u32 a)
{
    int p = VramMapAddr(a);
    return p < 0 ? 0 : vram[(u32)p];
}

void NDS::RenderEngine(u16* out, bool engB, int yA, int yB)
{
    EnsureBgr555Lut();
    u8* reg = engB ? ioB : io;
    const u8* p = pal + (engB ? 0x400 : 0);
    // ★ OBJ 有**独立的调色板区**：引擎A OBJ 在 0x05000200、引擎B OBJ 在 0x05000600。
    // 曾漏掉该偏移 ⇒ OBJ 取色落到 BG 调色板上（颜色全错）。
    const u8* pobj = pal + (engB ? 0x600 : 0x200);
    const u8* o = oam + (engB ? 0x400 : 0);
    const u32 vbase = engB ? 0x06200000u : 0x06000000u;
    const u32 obase = engB ? 0x06600000u : 0x06400000u;

    // ★ 第 57 轮：调色板 → RGB565 缓存（按 `palWrites` 代数失效；前 256 = BG、后 256 = OBJ）
    const int ei = engB ? 1 : 0;
    if (pal565Gen[ei] != palWrites) {
        pal565Gen[ei] = palWrites;
        for (int i = 0; i < 256; i++) pal565[ei][i]       = Pal2RGB565((u16)(p[i * 2] | (p[i * 2 + 1] << 8)));
        for (int i = 0; i < 256; i++) pal565[ei][256 + i] = Pal2RGB565((u16)(pobj[i * 2] | (pobj[i * 2 + 1] << 8)));
    }
    const u16* palC = pal565[ei];

    // ================= ★ 第 59 轮：旋转/缩放（BG affine + OBJ rot/scale）诊断开关 =================
    // 本作 0 命中（BG 模式恒 0、OBJ attr0 位8 恒 0）⇒ 只能用强制参数做正面验证：
    //   HMDS_BGMODE_FORCE=<0..5>           覆盖 DISPCNT 位0-2（mode1 ⇒ BG2 仿射；mode2 ⇒ BG2+BG3 仿射）
    //   HMDS_AFF_FORCE=<pa>,<pb>,<pc>,<pd>[,<x>,<y>]   强制 BG2 的仿射矩阵（s16 hex）与参考点（s32 hex）
    //   HMDS_OBJROT_ALL=1                  把所有精灵当"旋转/缩放"处理
    //   HMDS_OBJROT_FORCE=<pa>,<pb>,<pc>,<pd>          强制所有旋转精灵的参数（s16 hex；恒等 = 100,0,0,100）
    static int   s_bgModeForce = -2;  static bool s_affForce = false;
    static int   s_affPA = 0, s_affPB = 0, s_affPC = 0, s_affPD = 0; static s32 s_affX = 0, s_affY = 0;
    static bool  s_objRotAll = false; static bool s_objRotForce = false;
    static int   s_orp[4] = {0x100, 0, 0, 0x100};
    static bool  s_rotInit = false;
    if (!s_rotInit) {
        s_rotInit = true;
        if (const char* e = getenv("HMDS_BGMODE_FORCE")) s_bgModeForce = atoi(e);
        if (const char* e = getenv("HMDS_OBJROT_ALL"))   s_objRotAll = (*e != 0);
        auto hx = [](const char* q, int& out) { int acc = 0; bool any = false;
            while (*q && *q != ',') { int d = (*q <= '9') ? (*q - '0') : ((*q | 0x20) - 'a' + 10);
                if (d >= 0 && d < 16) { acc = acc * 16 + d; any = true; } q++; }
            if (any) out = (int)acc; return q; };
        if (const char* e = getenv("HMDS_AFF_FORCE")) {
            const char* q = e; q = hx(q, s_affPA); if (*q==',')q++; q = hx(q, s_affPB); if (*q==',')q++;
            q = hx(q, s_affPC); if (*q==',')q++; q = hx(q, s_affPD); if (*q==',')q++;
            q = hx(q, s_affX); if (*q==',')q++; q = hx(q, s_affY);
            s_affForce = true; s_affPA = (s16)s_affPA; s_affPB = (s16)s_affPB; s_affPC = (s16)s_affPC; s_affPD = (s16)s_affPD;
        }
        if (const char* e = getenv("HMDS_OBJROT_FORCE")) {
            const char* q = e; int v[4];
            for (int k = 0; k < 4; k++) { v[k] = 0; q = hx(q, v[k]); if (*q==',')q++; }
            for (int k = 0; k < 4; k++) s_orp[k] = (s16)v[k];
            s_objRotForce = true;
        }
    }

    // ★ 第 27 轮修复：DISPCNT 在 NDS 上是 **32 位**寄存器（bits 16-26 有意义）。
    //   此前只取低 16 位 ⇒ 丢失 BG 字符/图块地图基址偏移（见下方 cb/sb 注释）。
    if (yA < 0) yA = 0;
    if (yB > 192) yB = 192;
    if (yB <= yA) return;
    auto* hd = ndshd::Begin(*this, out, yA, yB);
    u32 dcnt = (u32)reg[0x000] | ((u32)reg[0x001] << 8) | ((u32)reg[0x002] << 16) | ((u32)reg[0x003] << 24);
    u16 dispcnt = (u16)dcnt;
    if (dispcnt & 0x80) {                       // Forced blank：真机输出白屏
        for (int y = yA; y < yB; y++) { u16* r = out + y * 256; for (int x = 0; x < 256; x++) r[x] = 0xFFFF; }
        return;
    }
    // NDS DISPCNT bits 16-17 == 2：引擎 A VRAM 直出模式（Actimagine 视频/过场常直接刷写 VRAM Bank A..D）
    if (!engB && ((dcnt >> 16) & 3u) == 2u) {
        const u32 bkOff = ((dcnt >> 18) & 3u) * 0x20000u;
        const u16 mb = (u16)(reg[0x06C] | (reg[0x06D] << 8));
        const int mbMode = (mb >> 14) & 3;
        int mbEv = mb & 0x1F;
        if (mbEv > 16) mbEv = 16;
        for (int y = yA; y < yB; y++) {
            u16* row = out + y * 256;
            const u8* src = vram + bkOff + (u32)y * 512u;
            for (int x = 0; x < 256; x++) {
                u16 raw = (u16)(src[x * 2] | (src[x * 2 + 1] << 8));
                u16 c = Pal2RGB565((u16)(raw & 0x7FFFu));
                if (mbEv > 0 && (mbMode == 1 || mbMode == 2)) {
                    int r5 = (c >> 11) & 31, g6 = (c >> 5) & 63, b5 = c & 31;
                    if (mbMode == 1) {
                        r5 += ((31 - r5) * mbEv) >> 4;
                        g6 += ((63 - g6) * mbEv) >> 4;
                        b5 += ((31 - b5) * mbEv) >> 4;
                    } else {
                        r5 -= (r5 * mbEv) >> 4;
                        g6 -= (g6 * mbEv) >> 4;
                        b5 -= (b5 * mbEv) >> 4;
                    }
                    c = (u16)((r5 << 11) | (g6 << 5) | b5);
                }
                row[x] = c;
            }
        }
        return;
    }
    NdsExtPaletteSlot bgPalette[4], objPalette;
    if (engB) {
        if ((vramCnt[7] & 0x83u) == 0x82u)
            for (int slot = 0; slot < 4; ++slot)
                bgPalette[slot].Add(vram + 0x98000 + slot * 0x2000);
        if ((vramCnt[8] & 0x83u) == 0x83u)
            objPalette.Add(vram + 0xA0000);
    } else {
        if ((vramCnt[4] & 0x87u) == 0x84u)
            for (int slot = 0; slot < 4; ++slot)
                bgPalette[slot].Add(vram + 0x80000 + slot * 0x2000);
        for (int bank = 5; bank <= 6; ++bank) {
            const u8 control = vramCnt[bank];
            const u8* base = vram + (bank == 5 ? 0x90000 : 0x94000);
            if ((control & 0x87u) == 0x84u) {
                const int firstSlot = (control & 8u) ? 2 : 0;
                bgPalette[firstSlot].Add(base);
                bgPalette[firstSlot + 1].Add(base + 0x2000);
            } else if ((control & 0x87u) == 0x85u) {
                objPalette.Add(base);
            }
        }
    }
    u16 back = palC[0];
    for (int y = yA; y < yB; y++) { u16* r = out + y * 256; for (int x = 0; x < 256; x++) r[x] = back; }

    // ================= ★ 第 55 轮：扫描线级 PPU 寄存器锁存（逐行取值）=================
    // 每行一份寄存器快照（`NDS::lineReg`，见 nds.h）⇒ BGxCNT/BGxOFS/WIN*/MOSAIC/BLDCNT/BLDY/MASTER_BRIGHT/DISPCNT
    // 都按**该扫描线当时的值**取用。这使本作帧 38..63 的"扫描线级擦除式过渡"能按真机呈现。
    // 诊断开关：**HMDS_NOLATCH=1** ⇒ 关闭锁存，全部按帧末值取（= 第 52..54 轮行为，供 A/B 对照）。
    const bool perLine = RenderPerLine();                  // ★ 第 56 轮：逐扫描线渲染（默认）
    const bool latchOn = !perLine && RenderUseLineLatch();  // ★ 逐行寄存器快照（仅帧末整体渲染模式下使用）
    const u8 (*LR)[kLineRegLen] = lineReg[engB ? 1 : 0];
    // ★ 第 56 轮：逐行取寄存器的统一入口 —— 锁存模式读快照，逐行渲染/帧末模式读**实时寄存器**
    //   （逐行渲染时"实时"恰好就是该行当时的值）。
    auto LG = [&](int y) -> const u8* { return latchOn ? LR[y] : reg; };
    // 「任一行」的使能位并集（位8-15）：某层只要在**某一行**被启用，就必须参与绘制（否则整层被漏掉）
    u32 enAny = (dcnt >> 8) & 0xFFu;
    if (latchOn || perLine) {
        enAny = 0;
        for (int y = yA; y < yB; y++) {
            const u8* q = LG(y);
            u32 d = (u32)q[0] | ((u32)q[1] << 8) | ((u32)q[2] << 16) | ((u32)q[3] << 24);
            enAny |= (d >> 8) & 0xFFu;
        }
    }
    const u32 dcntEn = (dcnt & ~0x0000FF00u) | (enAny << 8);
    // ★ 第 55 轮**默认关闭**的诊断开关（勿删）：HMDS_LINE_DBG=1 ⇒ 打印每 16 行的锁存内容（引擎 A）
    {
        static const char* lineDbg = getenv("HMDS_LINE_DBG");
        if (lineDbg && *lineDbg && !engB)
            for (int y = 0; y < 192; y += 16)
                LOGI("锁存行%3d: DISPCNT=%02X%02X%02X%02X BLDCNT=%02X%02X BLDY=%02X%02X WIN0H=%02X%02X BG2CNT=%02X%02X BG2OFS=%02X%02X MB=%02X%02X",
                     y, LR[y][3], LR[y][2], LR[y][1], LR[y][0], LR[y][0x51], LR[y][0x50], LR[y][0x55], LR[y][0x54],
                     LR[y][0x41], LR[y][0x40], LR[y][0x0D], LR[y][0x0C], LR[y][0x19], LR[y][0x18],
                     LR[y][0x6D], LR[y][0x6C]);
    }

    // ================= 第 53 轮新增：色彩特效单元（BLDCNT / BLDALPHA / BLDY）=================
    // 背景：本作**确实在使用** BLDCNT（`--watch 0x04000050 0x04000058` × 3000 帧实测，引擎 A 取值集合）：
    //   0x00D1 ×53（帧9 起）= mode3(变暗)、1st=BG0+OBJ
    //   0x00D5 ×49（帧40 起）= mode3(变暗)、1st=BG0+BG2+OBJ
    //   0x0097 ×1 （帧38）   = mode2(变亮)、1st=BG0+BG1+BG2+OBJ
    //   0x0091 ×1 （帧65）   = mode2(变亮)、1st=BG0+OBJ
    //   0x2340 ×1 （帧4）    = mode1(alpha)、**1st target 为空 ⇒ 结构性 no-op**
    //   0x0000 ×2            = 关
    //   引擎 B 仅写过 0x2340/0x0000（BLDALPHA/BLDY 从未写）⇒ 同样 no-op。
    //   ⇒ **本作真正生效的只有"逐层亮度增减"**（开场淡出/淡入），alpha 混合与 OBJ 半透明(mode=1)在本作不触发
    //     （第 52 轮 OAM 普查：本作 OBJ mode 只有 0 与 3，mode=1 计数 0）。
    // 实现要点：亮度/混合都是**按层**作用的 ⇒ 渲染时必须记录"每个像素最终由哪一层画出"。
    //   tag[]  = 该像素的最上层层号：0..3=BG0..3、4=OBJ、5=backdrop、6=半透明 OBJ(mode=1)、7=位图 OBJ(不受特效影响)
    //   under[]/utag[] = 该像素在"最上层被画上之前"的颜色/层号 ⇒ 供 alpha 混合的**第二目标**使用。
    // 依据 GBATEK「DS Video BLDCNT / BLDALPHA / BLDY」与「GBA OBJ Mode 1」：
    //   位图 OBJ 忽略色彩特效（melonDS 作者说明），半透明 OBJ 恒为第一目标、第二目标仍按 BLDCNT bit8-13 选。
    static u8  s_tag[2][256 * 192];
    static u8  s_utag[2][256 * 192];
    static u16 s_bg0Under2d[256 * 192];
    static u16 s_under[2][256 * 192];
    u8*  tag   = s_tag[engB ? 1 : 0];
    u8*  utag  = s_utag[engB ? 1 : 0];
    u16* under = s_under[engB ? 1 : 0];
    // ★ 第 56 轮：只清**本次渲染的行范围**（逐扫描线渲染时每帧会调用 384 次，整块 memset 会拖慢 10× 以上）
    memset(tag + (size_t)yA * 256, 5, (size_t)(yB - yA) * 256);   // 底色初始全为 backdrop
    u16 bldcnt = (u16)(reg[0x050] | (reg[0x051] << 8));
    int efMode = (bldcnt >> 6) & 3;               // 0=关 1=alpha 2=变亮 3=变暗
    u16 blda   = (u16)(reg[0x052] | (reg[0x053] << 8));
    int eva = blda & 0x1F;        if (eva > 16) eva = 16;
    int evb = (blda >> 8) & 0x1F; if (evb > 16) evb = 16;
    u16 bldy   = (u16)(reg[0x054] | (reg[0x055] << 8));
    int evy = bldy & 0x1F;        if (evy > 16) evy = 16;
    u32 bt1 = bldcnt & 0x3F, bt2 = (bldcnt >> 8) & 0x3F;
    bool needUnder = (efMode == 1);               // 只有 alpha 混合需要第二目标
    // ★ 第 53 轮**默认关闭**的诊断开关（勿删）：HMDS_BLD_FORCE=<BLDCNT十六进制>,<BLDY十六进制>
    //   用途：本作自身的 BLDCNT 与"实际显示的层"**集合不相交**（见 r53/round53_report.md §四）⇒ 天然零命中，
    //   无法用它验证实现是否正确。本开关强制覆盖参数，用来做"实现是否按规范工作"的正面验证（A/B 用 HMDS_NOBLD=1）。
    static const char* bldForce = getenv("HMDS_BLD_FORCE");
    bool bldForced = false;                       // ★ 第 55 轮：是否被 HMDS_BLD_FORCE 强制（强制时不做逐行取）
    if (bldForce && *bldForce) {
        bldForced = true;
        u32 bc2 = 0, by2 = 0; const char* q = bldForce;
        while (*q && *q != ',') { int d = (*q <= '9') ? (*q - '0') : ((*q | 0x20) - 'a' + 10); if (d >= 0 && d < 16) bc2 = bc2 * 16 + (u32)d; q++; }
        if (*q == ',') q++;
        while (*q) { int d = (*q <= '9') ? (*q - '0') : ((*q | 0x20) - 'a' + 10); if (d >= 0 && d < 16) by2 = by2 * 16 + (u32)d; q++; }
        bldcnt = (u16)bc2; bldy = (u16)by2;
        efMode = (bldcnt >> 6) & 3; bt1 = bldcnt & 0x3F; bt2 = (bldcnt >> 8) & 0x3F;
        evy = bldy & 0x1F; if (evy > 16) evy = 16;
    }
    // ★ 第 55 轮：锁存生效时 `BLDCNT` 逐行取 ⇒ 用"任一行"判定是否进入特效段、以及是否需要维护 under[]
    bool efActive = (efMode != 0);
    if ((latchOn || perLine) && !bldForced) {
        efActive = false;
        for (int y = yA; y < yB; y++) {
            const u8* q = LG(y);
            u16 lc = (u16)(q[0x50] | (q[0x51] << 8));
            int lm = (lc >> 6) & 3;
            if (lm) efActive = true;
            if (lm == 1) needUnder = true;        // 某行是 alpha 混合 ⇒ 必须维护 under[]/utag[]
        }
    } else if (efMode == 1) needUnder = true;
    // =====================================================================================

    // ================= 第 54 轮新增：窗口单元（WIN0 / WIN1 / OBJ 窗口）=================
    // 依据 GBATEK「GBA/DS Windows」（两代约定一致）：
    //   DISPCNT **位13/14/15** = WIN0 / WIN1 / OBJ 窗口 使能；
    //   寄存器地址：**0x40=WIN0H、0x42=WIN1H、0x44=WIN0V、0x46=WIN1V、0x48=WININ、0x4A=WINOUT**
    //     （注意：两组**先 H 后 V**，WIN0V 在 0x44，不是 0x42 —— 本作写 0x04000044=0xBF 正是 WIN0V=全高）；
    //   H：高字节 = x1(左)、低字节 = x2(右)；V：高字节 = y1(上)、低字节 = y2(下)；
    //   WININ  = 窗口**内**使能：位0-3=BG0-3、位4=OBJ、位5=色彩特效；位8-11/12/13 = WIN1 的同组；
    //   WINOUT = 窗口**外**使能：位0-3=BG0-3、位4=OBJ、位5=色彩特效；位8-11/12/13 = OBJ 窗口内的同组。
    //   区域优先级：WIN0 > WIN1 > OBJ 窗口 > 外部；矩形按 melonDS/mGBA 约定 [x1,x2)（x1>x2 时环绕）。
    //   ⇒ 逐像素层掩码 s_wmask[i]（位0-3=BG0-3、位4=OBJ、位5=色彩特效），未启用窗口时全为 0x3F（快路径）。
    // ★★ 本作实测（**本轮新结论，订正 §38「本作窗口从未启用」**）：
    //   帧 38..64 的 DISPCNT = **0xC0212C50（位13=1 ⇒ WIN0 使能）**，WIN0V=0x00BF(全高)、WININ=0x08(窗内仅 BG3)、
    //   WINOUT=0x0037(窗外 BG0/1/2+OBJ+特效)；而写它的效果例程 `0x020EBB4C` 会**等待 VCount 到指定扫描线**
    //   后逐段改写 WIN0H/WININ/WINOUT 与 DISPCNT 位13，并同时改写 BG2CNT/BG2 滚动 ⇒ **扫描线级**窗口效果。
    //   本渲染器是**帧末整体渲染**（每帧一次，见 §39.6 方法学）⇒ **无法还原帧内窗口变化**；
    //   帧末快照里 WIN0H=0（窗口退化为空）⇒ 会把 BG3 整帧遮掉（比"不实现窗口"更差）。
    //   ⇒ 第 54 轮的兜底（帧末快照不可信时本帧不应用窗口）在**第 55 轮加入逐扫描线锁存后默认关闭**：
    //     现在每行按该行当时的 `DISPCNT`/`WIN*` 取值，帧 38..66 的扫描线级擦除效果得以按真机呈现。
    //     环境变量：**HMDS_WIN=0** ⇒ 彻底禁用窗口（A/B 对照）；**HMDS_WIN_MIDGUARD=1** ⇒ 重新启用第 54 轮兜底
    //     （`HMDS_NOLATCH=1` 时默认启用，以复现第 54 轮输出）；
    //     **HMDS_WIN_FORCE=<en>,<winin>,<winout>,<w0h>,<w0v>[,<w1h>,<w1v>]** ⇒ 强制参数（正面验证实现）。
    static u8 s_wmask[256 * 192];
    static u8 s_objwin[256 * 192];
    bool useWin = false;
    {
        static const char* winSel = getenv("HMDS_WIN");
        static const char* winFrc = getenv("HMDS_WIN_FORCE");
        int  en    = (int)((dcnt >> 13) & 7);
        u16 w0h = (u16)(reg[0x40] | (reg[0x41] << 8));
        u16 w1h = (u16)(reg[0x42] | (reg[0x43] << 8));
        u16 w0v = (u16)(reg[0x44] | (reg[0x45] << 8));
        u16 w1v = (u16)(reg[0x46] | (reg[0x47] << 8));
        u16 winin  = (u16)(reg[0x48] | (reg[0x49] << 8));
        u16 winout = (u16)(reg[0x4A] | (reg[0x4B] << 8));
        bool force = (winFrc && *winFrc);
        if (force) {   // 诊断：强制窗口参数（逗号分隔十六进制；缺省项保留原值）
            u32 fv[7] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
            const char* q = winFrc;
            for (int k = 0; k < 7 && q; k++) {
                if (!*q) { fv[k] = 0xFFFFFFFFu; break; }
                u32 acc = 0; bool any = false;
                while (*q && *q != ',') {
                    int d = (*q <= '9') ? (*q - '0') : ((*q | 0x20) - 'a' + 10);
                    if (d >= 0 && d < 16) { acc = acc * 16 + (u32)d; any = true; }
                    q++;
                }
                fv[k] = any ? acc : 0xFFFFFFFFu;
                if (*q == ',') q++;
            }
            if (fv[0] != 0xFFFFFFFFu) en     = (int)(fv[0] & 7);
            if (fv[1] != 0xFFFFFFFFu) winin  = (u16)fv[1];
            if (fv[2] != 0xFFFFFFFFu) winout = (u16)fv[2];
            if (fv[3] != 0xFFFFFFFFu) w0h    = (u16)fv[3];
            if (fv[4] != 0xFFFFFFFFu) w0v    = (u16)fv[4];
            if (fv[5] != 0xFFFFFFFFu) w1h    = (u16)fv[5];
            if (fv[6] != 0xFFFFFFFFu) w1v    = (u16)fv[6];
        }
        bool allow = !(winSel && *winSel == '0');
        // ★ 第 55 轮：有了扫描线级锁存后，帧内窗口变化能被正确表达 ⇒ 默认**不再需要**第 54 轮的保守兜底；
        //   仅在 HMDS_WIN_MIDGUARD=1（或关闭锁存 HMDS_NOLATCH=1 时，为复现第 54 轮行为）才启用兜底。
        static const char* midGuardEv = getenv("HMDS_WIN_MIDGUARD");
        bool guard = (midGuardEv && *midGuardEv) ? true : (!latchOn || (winSel && *winSel == '1'));
        if (force) { allow = true; guard = false; }
        const bool guardTrip = guard && winMidFrame;
        // 「任一行」窗口使能并集：某行启用了窗口 ⇒ 必须走逐像素判据（未启用的行掩码保持 0x3F）
        int enAny2 = 0;
        if (allow && !guardTrip) {
            if (force) enAny2 = en;
            else if (latchOn) {
                for (int y = yA; y < yB; y++) {
                    const u8* q = LG(y);
                    u32 d = (u32)q[0] | ((u32)q[1] << 8) | ((u32)q[2] << 16) | ((u32)q[3] << 24);
                    enAny2 |= (int)((d >> 13) & 7);
                }
            } else enAny2 = en;
        }
        if (allow && enAny2) {
            useWin = true;
            if (en & 4) {
                memset(s_objwin + (size_t)yA * 256, 0, (size_t)(yB - yA) * 256);
                // ★ 第 54 轮**默认关闭**的诊断开关（勿删）：HMDS_WIN_OBJFROM=<mode>
                //   规范值 = 2（OBJ Mode=2 的精灵构成 OBJ 窗口）。本作 0..1500 帧**一个 mode=2 精灵都没有**
                //   （见 r54/oam 普查：只有 mode 0 与 3）⇒ 该分支无法用本作正面验证。
                //   本开关允许把"参与窗口的其他 OBJ Mode（如 3=BW 位图精灵）"当作窗口源，仅用于验证本分支代码路径。
                static const char* objFromEv = getenv("HMDS_WIN_OBJFROM");
                static int objFromInit = 0, objFrom = 2;
                if (!objFromInit) { objFromInit = 1; if (objFromEv && *objFromEv) objFrom = atoi(objFromEv); }
                static const int osw[3][4] = { {8,16,32,64}, {16,32,32,64}, {8,8,16,32} };
                static const int osh[3][4] = { {8,16,32,64}, {8,8,16,32}, {16,32,32,64} };
                for (int i = 0; i < 128; i++) {
                    const u8* s = o + i * 8;
                    u16 a0 = (u16)(s[0] | (s[1] << 8));
                    u16 a1 = (u16)(s[2] | (s[3] << 8));
                    u16 a2 = (u16)(s[4] | (s[5] << 8));
                    if (((a0 >> 10) & 3) != objFrom) continue;  // 规范：只取 OBJ Mode=2（窗口）
                    if (a0 & 0x0200) continue;                  // 禁用
                    int shp = (a0 >> 14) & 3; if (shp == 3) continue;
                    int ssz = (a1 >> 14) & 3;
                    int w = osw[shp][ssz], h = osh[shp][ssz];
                    int oy = a0 & 0xFF; if (oy >= 192) oy -= 256;
                    int ox = a1 & 0x1FF; if (ox >= 256) ox -= 512;
                    (void)a2;
                    for (int py = 0; py < h; py++) {
                        int yy = oy + py; if (yy < 0 || yy >= 192) continue;
                        for (int px = 0; px < w; px++) {
                            int xx = ox + px; if (xx < 0 || xx >= 256) continue;
                            s_objwin[(u32)yy * 256 + xx] = 1;
                        }
                    }
                }
            }
            for (int y = yA; y < yB; y++) {
                // ★ 第 55 轮：逐行取窗口寄存器（HMDS_NOLATCH=1 时退回帧末值）
                const u8* lg = LG(y);
                int l_en; u16 l_winin, l_winout, l_w0h, l_w0v, l_w1h, l_w1v;
                if (force) { l_en = en; l_winin = winin; l_winout = winout; l_w0h = w0h; l_w0v = w0v; l_w1h = w1h; l_w1v = w1v; }
                else {
                    l_en = (int)((((u32)lg[0] | ((u32)lg[1] << 8) | ((u32)lg[2] << 16) | ((u32)lg[3] << 24)) >> 13) & 7);
                    l_w0h = (u16)(lg[0x40] | (lg[0x41] << 8));
                    l_w1h = (u16)(lg[0x42] | (lg[0x43] << 8));
                    l_w0v = (u16)(lg[0x44] | (lg[0x45] << 8));
                    l_w1v = (u16)(lg[0x46] | (lg[0x47] << 8));
                    l_winin  = (u16)(lg[0x48] | (lg[0x49] << 8));
                    l_winout = (u16)(lg[0x4A] | (lg[0x4B] << 8));
                }
                if (!l_en) { for (int x = 0; x < 256; x++) s_wmask[(u32)y * 256 + x] = 0x3F; continue; }
                bool y0 = false, y1 = false;
                if (l_en & 1) { int a = l_w0v >> 8, b2 = l_w0v & 0xFF; y0 = (a <= b2) ? (y >= a && y < b2) : (y >= a || y < b2); }
                if (l_en & 2) { int a = l_w1v >> 8, b2 = l_w1v & 0xFF; y1 = (a <= b2) ? (y >= a && y < b2) : (y >= a || y < b2); }
                for (int x = 0; x < 256; x++) {
                    int m;
                    bool in0 = false, in1 = false;
                    if (y0) { int a = l_w0h >> 8, b2 = l_w0h & 0xFF; in0 = (a <= b2) ? (x >= a && x < b2) : (x >= a || x < b2); }
                    if (!in0 && y1) { int a = l_w1h >> 8, b2 = l_w1h & 0xFF; in1 = (a <= b2) ? (x >= a && x < b2) : (x >= a || x < b2); }
                    if (in0)                                          m = l_winin & 0x3F;
                    else if (in1)                                     m = (l_winin >> 8) & 0x3F;
                    else if ((l_en & 4) && s_objwin[(u32)y * 256 + x]) m = (l_winout >> 8) & 0x3F;
                    else                                              m = l_winout & 0x3F;
                    s_wmask[(u32)y * 256 + x] = (u8)m;
                }
            }
        }
        static const char* winDbg = getenv("HMDS_WIN_DBG");
        if (winDbg && *winDbg)
            LOGI("窗口: eng=%s 使能位=%d%d%d 应用=%d WININ=%04X WINOUT=%04X W0H=%04X W0V=%04X W1H=%04X W1V=%04X | 本帧窗口写入=%d 首行=%d 可见区改写=%d%s",
                 engB ? "B" : "A", (en >> 2) & 1, (en >> 1) & 1, en & 1, useWin ? 1 : 0,
                 winin, winout, w0h, w0v, w1h, w1v, winWrCnt, winWrLine, winMidFrame ? 1 : 0,
                 force ? "（强制参数）" : "");
        if (allow && en && guard && winMidFrame && !force) {
            static int said = 0;
            if (said < 4) {
                said++;
                LOGI("窗口: eng=%s 使能位=%d 但本帧窗口寄存器在可见区被改写（%d 次，首行 %d）⇒ 帧末快照不可信，本帧退回无窗口合成",
                     engB ? "B" : "A", en, winWrCnt, winWrLine);
            }
        }
    }

    // ================= 第 54 轮新增：马赛克（MOSAIC）=================
    // GBATEK：`0x0400004C`（引擎 A）/ `0x0400104C`（引擎 B）——
    //   位0-3 = BG 水平尺寸-1、位4-7 = BG 垂直尺寸-1、位8-11 = OBJ 水平尺寸-1、位12-15 = OBJ 垂直尺寸-1
    //   （尺寸 = 值 + 1，即 1..16）。生效条件：BG 侧还需该层 `BGxCNT` 位6=1；OBJ 侧需该精灵 `attr0` 位12=1。
    //   语义：输出坐标 (x,y) 量化到 (x - x%h, y - y%v) 后取源像素（GBA/melonDS 一致）。
    // 本作普查（第 54 轮，帧 44/100/205/700/1500 双引擎）：**MOSAIC 恒 0x0000、BGxCNT 位6/13 全 0** ⇒ 无马赛克。
    // 诊断：HMDS_MOSAIC_FORCE=<bgh>,<bgv>,<objh>,<objv>（强制，验证实现）；HMDS_NOMOSAIC=1（跳过，A/B）。
    u16 mosaic  = (u16)(reg[0x4C] | (reg[0x4D] << 8));
    int mosBH = (mosaic & 0xF) + 1, mosBV = ((mosaic >> 4) & 0xF) + 1;
    int mosOH = ((mosaic >> 8) & 0xF) + 1, mosOV = ((mosaic >> 12) & 0xF) + 1;
    bool mosForced = false;                       // ★ 第 55 轮：HMDS_MOSAIC_FORCE 强制时不做逐行取
    {
        static const char* mosFrc = getenv("HMDS_MOSAIC_FORCE");
        if (mosFrc && *mosFrc) {
            mosForced = true;
            u32 fv[4] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
            const char* q = mosFrc;
            for (int k = 0; k < 4 && q; k++) {
                if (!*q) break;
                u32 acc = 0; bool any = false;
                while (*q && *q != ',') {
                    int d = (*q <= '9') ? (*q - '0') : ((*q | 0x20) - 'a' + 10);
                    if (d >= 0 && d < 16) { acc = acc * 16 + (u32)d; any = true; }
                    q++;
                }
                if (any) fv[k] = acc;
                if (*q == ',') q++;
            }
            if (fv[0] != 0xFFFFFFFFu) mosBH = (int)fv[0] + 1;
            if (fv[1] != 0xFFFFFFFFu) mosBV = (int)fv[1] + 1;
            if (fv[2] != 0xFFFFFFFFu) mosOH = (int)fv[2] + 1;
            if (fv[3] != 0xFFFFFFFFu) mosOV = (int)fv[3] + 1;
        }
    }
    static const char* noMos = getenv("HMDS_NOMOSAIC");
    // ★ 第 54 轮**默认关闭**的诊断开关（勿删）：HMDS_MOSAIC_ALL=1 ⇒ 无视 BGxCNT 位6 / OBJ attr0 位12
    //   的"本层是否启用马赛克"开关，对所有层施加马赛克。用途：本作这两个位恒 0（无马赛克）
    //   ⇒ 只有配合本开关才能用本作正面验证马赛克实现（与 HMDS_MOSAIC_FORCE 联合使用）。
    static const char* mosAllEv = getenv("HMDS_MOSAIC_ALL");
    bool mosAllEn = (mosAllEv && *mosAllEv);
    bool mosAny = (mosBH > 1 || mosBV > 1 || mosOH > 1 || mosOV > 1) && !(noMos && *noMos);
    // ★ 第 55 轮：逐行取 MOSAIC ⇒ 用"任一行非 0"作为活动性并集（本作恒 0，不影响）；强制参数时恒真
    if (mosForced) mosAny = !(noMos && *noMos);
    else if (latchOn || perLine) {
        mosAny = false;
        for (int y = yA; y < yB; y++) {
            const u8* q = LG(y);
            u16 lm = (u16)(q[0x4C] | (q[0x4D] << 8));
            if ((lm & 0xF) || ((lm >> 4) & 0xF) || ((lm >> 8) & 0xF) || ((lm >> 12) & 0xF)) { mosAny = true; break; }
        }
        mosAny = mosAny && !(noMos && *noMos);
    }
    static const char* mosDbg = getenv("HMDS_MOSAIC_DBG");
    if (mosDbg && *mosDbg)
        LOGI("马赛克: eng=%s MOSAIC=0x%04X BG=%dx%d OBJ=%dx%d 生效=%d", engB ? "B" : "A", mosaic,
             mosBH, mosBV, mosOH, mosOV, mosAny ? 1 : 0);
    // =====================================================================================

    // ---- 绘制顺序：优先级数字大的先画（低优先），再被高优先覆盖 ----
    // 条目：0..3 = BG 层；4..7 = OBJ 各优先级（同优先级替身时序号小的在上，见内层逆序）
    int item[8], n = 0;
    // ★ 第 53 轮：BG 使能位的"读法"存疑 ⇒ 新增**默认关闭**的诊断开关 HMDS_BGEN=<8|16>（勿删）。
    //   现状（默认 8）= 读 DISPCNT bits8-11（GBA 约定）。
    //   疑问来源：帧 9..64 期间 BLDCNT=0x00D1/0x00D5（mode3 变暗，**1st target = BG0+OBJ**）且 BLDY 高达 16，
    //   但 `bits8-11=1100` ⇒ 本实现只启用 BG2/BG3（本作这两层为空）⇒ 特效"无对象可作用"、整屏黑。
    //   而 DISPCNT 的 `bits16-19=0001` ⇒ 若按该读法则**恰好是 BG0 使能**，与 BLDCNT 的目标集合吻合。
    //   ⇒ 用本开关做 A/B 判定（见 r53/round53_report.md §四），**判定完成前不要改默认值**。
    static const char* bgenSel = nullptr;
    static int bgenInit = 0;
    if (!bgenInit) { bgenInit = 1; bgenSel = getenv("HMDS_BGEN"); }
    int bgenSh = (bgenSel && atoi(bgenSel) == 16) ? 16 : 8;
    for (int b = 0; b < 4; b++)
        if ((dcntEn >> (bgenSh + b)) & 1) item[n++] = b;  // ★ 第 55 轮：用「任一行使能」的并集（锁存后逐行判定）
    // 诊断用：HMDS_NOBJ=1 时跳过 OBJ（便于与不含 OBJ 的 tools/render24.py 逐像素对齐）
    static int noObj = -1;
    if (noObj < 0) {
        const char* ev = getenv("HMDS_NOBJ");
        noObj = (ev && *ev == '1') ? 1 : 0;
    }
    // ★ 第 27 轮：两个引擎都要打印（此前 noObj 的 static 守卫导致引擎 B 从不打印，
    //   曾因此误判"下屏画了 logo"）。
    //   ⚠️ DISPCNT(NDS) 高位真实含义（据 GBATEK，勿再照 GBA 直觉猜）：
    //     bits16-17 = 显示模式(0=关,1=图形,2=VRAM显示,3=主存显示)；18-19 = VRAM块(仅A)；
    //     20-21 = OBJ 1D边界；22 = 位图OBJ 1D边界；23 = H-Blank期间处理OBJ；
    //     24-26 = **主字符基址**(每单位64K，仅A)； 27-29 = **主图块地图基址**(每单位64K，仅A)；
    //     30 = **BG扩展调色板使能**；31 = **OBJ扩展调色板使能**。
    //   本作 DISPCNT=0xC0211F50 ⇒ bit30/31=1（扩展调色板开启），bits24-29=0（无主基址偏移）。
    // ★ 第 56 轮：这两条诊断日志原本"每次渲染调用"都打印 —— 逐扫描线渲染时每帧会调用 384 次，
    //   会造成日志刷屏并把渲染拖慢 3 倍以上（实测 33.7 µs/次）。改为**仅在本帧首行**打印。
    // R1817: 首 4 帧或显式开启 HMDS_RENDER_LOG 时打印渲染摘要，消除常规 60fps 每秒 120 次日志刷盘与 getenv
    static const char* renderLogEv = getenv("HMDS_RENDER_LOG");
    static const char* noObjEvStr = getenv("HMDS_NOBJ");
    if (yA == 0 && (frameCount < 4 || (renderLogEv && *renderLogEv))) {
    LOGI("渲染: 引擎%s DISPCNT=0x%08X OBJ=%s BG启用=%d%d%d%d BGxCNT=[%04X,%04X,%04X,%04X] 主字符基址=%d 主图块基址=%d BG扩展调色板=%d OBJ扩展调色板=%d (HMDS_NOBJ=%s)",
         engB ? "B" : "A", dcnt, ((dcnt & 0x1000) && !noObj) ? "开" : "关",
         (dcnt >> 8) & 1, (dcnt >> 9) & 1, (dcnt >> 10) & 1, (dcnt >> 11) & 1,
         (u16)(reg[0x008] | (reg[0x009] << 8)), (u16)(reg[0x00A] | (reg[0x00B] << 8)),
         (u16)(reg[0x00C] | (reg[0x00D] << 8)), (u16)(reg[0x00E] | (reg[0x00F] << 8)),
         (dcnt >> 24) & 7, (dcnt >> 27) & 7, (dcnt >> 30) & 1, (dcnt >> 31) & 1,
         noObjEvStr ? noObjEvStr : "(未设置)");
    LOGI("VRAMCNT=[%02X %02X %02X %02X %02X %02X %02X %02X %02X] (A..I) eng=%s MASTER_BRIGHT=0x%04X 背景色=0x%04X",
         vramCnt[0], vramCnt[1], vramCnt[2], vramCnt[3], vramCnt[4],
         vramCnt[5], vramCnt[6], vramCnt[7], vramCnt[8], engB ? "B" : "A",
         (u16)(reg[0x06C] | (reg[0x06D] << 8)), (u16)(p[0] | (p[1] << 8)));
    }   // ← yA == 0
    static const char* bldDbg2 = getenv("HMDS_BLD_DBG");
    if (bldDbg2 && *bldDbg2)
        LOGI("色彩特效: eng=%s BLDCNT=0x%04X(mode=%d 1st=%d 2nd=%d) BLDALPHA=0x%04X(EVA=%d EVB=%d) BLDY=0x%04X(EV=%d) BG使能位=%d",
             engB ? "B" : "A", bldcnt, efMode, (int)bt1, (int)bt2, blda, eva, evb, bldy, evy, bgenSh);
    // 引擎整体关闭（无 BG、无 OBJ）时只需输出背景色，直接返回
    if (!((dcntEn >> bgenSh) & 0xF) && !((dcntEn & 0x1000) && !noObj)) return;
    if ((dcntEn & 0x1000) && !noObj) for (int k = 0; k < 4; k++) item[n++] = 4 + k;
    auto prioOf = [&](int it) -> int {
        // 优先级仍按帧末值排序（各行的优先级极少变化；逐行重排成本高、收益低）
        return (it < 4) ? (reg[0x008 + it * 2] & 3) : (it - 4);
    };
    // ★ 第 102 轮修复：排序键 = (prio 降序, 同 prio 时 BG 在前 / OBJ 在后)。
    //   旧比较器只比 prio、平局不换位 ⇒ 平局结局取决于交换历史——本作标题画面 BG0(prio2) 恰被
    //   换到 OBJ prio2（村民队列）之后绘制 ⇒ 村民被草地整片覆盖（仅 HMDS_LAYER=OBJ 时可见）。
    //   NDS 规则（GBATEK「Priority」）：同优先级 OBJ 在 BG 之上；BG 之间号小者在上。
    //   键值：高者先画（=在下层）；BG 子键 = it+1（号小键小 ⇒ 后画 = 在上）；OBJ 子键 = 0（同 prio 恒最后画）。
    auto ordKey = [&](int it) -> u32 {
        return ((u32)prioOf(it) << 3) | (u32)(it >= 4 ? 0u : (u32)(it + 1));
    };
    for (int i = 0; i < n; i++)
        for (int j = i + 1; j < n; j++)
            if (ordKey(item[j]) > ordKey(item[i])) { int t = item[i]; item[i] = item[j]; item[j] = t; }

    // R1511: 层顺序诊断开关（HMDS_ORDER_DBG=1）
    //   打印排序后的 item[] 与各自的 ordKey，
    //   用于定位「OBJ 始终在上」这类层顺序问题。
    {
        static const char* ordDbg = getenv("HMDS_ORDER_DBG");
        if (ordDbg && *ordDbg && !engB) {
            char buf[256]; int off = 0;
            off += snprintf(buf + off, sizeof(buf) - off, "[ORDER] n=%d:", n);
            for (int k = 0; k < n && off < (int)sizeof(buf) - 24; k++) {
                int it = item[k];
                off += snprintf(buf + off, sizeof(buf) - off,
                                " %s%d(key=%u)",
                                it < 4 ? "BG" : "OBJ",
                                it < 4 ? it : it - 4,
                                (unsigned)ordKey(it));
            }
            LOGI("%s", buf);
        }
    }

    // ★ 第 39 轮调试工具：HMDS_LAYER=OBJ / BG0,BG1 / BG3,OBJ ⇒ 只画指定层（默认全部；仅诊断用，不影响正常路径）
    //   用途：把下屏右侧"青绿散乱图块"单独分离出来，判定其属于哪一层。
    {
        static const char* layerSel = nullptr;
        static int layerInit = 0;
        if (!layerInit) { layerInit = 1; layerSel = getenv("HMDS_LAYER"); }
        if (layerSel && *layerSel) {
            int n2 = 0;
            for (int k = 0; k < n; k++) {
                int it = item[k];
                char nm[4];
                if (it < 4) { nm[0] = 'B'; nm[1] = 'G'; nm[2] = (char)('0' + it); nm[3] = 0; }
                else { nm[0] = 'O'; nm[1] = 'B'; nm[2] = 'J'; nm[3] = 0; }
                if (strstr(layerSel, nm)) item[n2++] = it;
            }
            n = n2;
        }
    }

    // ★ 第 57 轮 / R1817：OBJ 按优先级分桶并按 oamWrites 缓存 —— OAM 未改写时零重复扫描（每帧 49,152 次 → ~128 次）
    const int engIdx = engB ? 1 : 0;
    u8  (*objBuck)[128] = oamBuckCache[engIdx];
    int* objBuckN = oamBuckNCache[engIdx];
    bool objBucked = (oamBuckGen[engIdx] == oamWrites);

    for (int k = 0; k < n; k++) {
        int it = item[k];
        if (it < 4) {
            // ---------------- 文本 BG ----------------
            int b = it;
            u16 cntF = (u16)(reg[0x008 + b * 2] | (reg[0x009 + b * 2] << 8));
            (void)cntF;
            // ⚠️ 第 27 轮实测结论（勿再"照 GBA 直觉"误读 DISPCNT 高位）：
            //   曾把 DISPCNT bits 16-23 当作"BG0..BG3 字符基址偏移(64KB 单位)"加上去，
            //   但 bits16-23 其实是"显示模式/VRAM块/OBJ边界"（见函数开头注释），
            //   真正的主基址偏移在 bits24-26(字符) / 27-29(图块地图)，而本作均为 0。
            //   实测数据佐证：若错误地按 bits16-23 加偏移 ⇒ BG0 字符基址落到 0x18000；
            //   而 VRAM bank A 只在 0x0000-0x0BFFF 有数据、0x06018000 起全 0，
            //   且 BG0 图块地图只引用 tile 0..45（仅 0x0000/0x8000 两处有该段数据），
            //   加偏移会让整个 BG0 变透明。故本作 **主基址偏移为 0**，BGxCNT 即唯一基址来源。
            // ★ 第 55 轮：本层的 BGxCNT / 滚动 / 使能位**逐扫描线取**（`lg`）⇒ cb/sb/尺寸/偏移都在 y 循环内解析。
            for (int y = yA; y < yB; y++) {
                const u8* lg = LG(y);
                // 逐行 BG 使能（DISPCNT 位 8+b）：某行该层被关 ⇒ 该行不画这一层
                if (latchOn && !(((((u32)lg[0] | ((u32)lg[1] << 8) | ((u32)lg[2] << 16) | ((u32)lg[3] << 24)) >> (8 + b)) & 1))) continue;
                u16 cnt = (u16)(lg[0x008 + b * 2] | (lg[0x009 + b * 2] << 8));
                // ============ ★ 第 59 轮：**BG 仿射（旋转/缩放）** ============
                // 哪些 BG 是仿射由 **`DISPCNT` 位0-2 的 BG 模式**决定（不是 BGxCNT）：
                //   mode1 ⇒ BG2；mode2 ⇒ BG2+BG3；mode3/4/5 的 BG2 为位图模式（本实现不覆盖）。
                // 寄存器：`PA/PB/PC/PD` 在 `0x20/0x22/0x24/0x26`（BG2）与 `0x30/0x32/0x34/0x36`（BG3）；
                //   `BGxX/BGxY` 在 +8 / +0xC（32 位，27.8 定点 = 1/256 纹理像素）。
                // 纹理坐标 = 参考点 + (PA·x + PB·y, PC·x + PD·y)/256；尺寸 128/256/512/1024（BGxCNT 位14-15），
                //   地图基址 = 位8-12 × 0x800（**每项 1 字节**）；位13 = 越界环绕（否则透明）。
                // 本作 BG 模式恒 0 ⇒ 从不进入本分支（诊断：`HMDS_BGMODE_FORCE=1|2` + `HMDS_AFF_FORCE=...`）。
                {
                    u32 ldcntA = (u32)lg[0] | ((u32)lg[1] << 8) | ((u32)lg[2] << 16) | ((u32)lg[3] << 24);
                    // R1858/R1859/R1862: 引擎 A DISPCNT bit3=1 时 BG0 为 3D 图层，商业 ROM 合成真机硬件 3D 帧（带 Alpha 透明混合）
                    if (!engB && b == 0 && (ldcntA & 8u)) {
                        u16* arow = out + y * 256;
                        if (nds3d::HasFrame()) {
                            if (NdsGet3DScale() > 1) {
                                std::memcpy(s_bg0Under2d + y * 256, arow, 256 * sizeof(u16));
                            }
                            const u16* c3 = nds3d::FrameColor() + y * 256;
                            const u8*  a3 = nds3d::FrameAlpha() + y * 256;
                            for (int x = 0; x < 256; x++) {
                                const u8 alp = a3[x];
                                if (alp == 0) continue;
                                const u32 pi = (u32)y * 256 + (u32)x;
                                if (useWin && !(s_wmask[pi] & 1u)) continue;
                                if (needUnder) { utag[pi] = tag[pi]; under[pi] = arow[x]; }
                                tag[pi] = 0;
                                if (alp >= 31) {
                                    arow[x] = c3[x];
                                } else {
                                    const u16 sc = c3[x], dc = arow[x];
                                    const int sr = (sc >> 11) & 31, sg = (sc >> 5) & 63, sb = sc & 31;
                                    const int dr = (dc >> 11) & 31, dg = (dc >> 5) & 63, db = dc & 31;
                                    const int r5 = (sr * (alp + 1) + dr * (31 - alp)) >> 5;
                                    const int g6 = (sg * (alp + 1) + dg * (31 - alp)) >> 5;
                                    const int b5 = (sb * (alp + 1) + db * (31 - alp)) >> 5;
                                    arow[x] = (u16)((r5 << 11) | (g6 << 5) | b5);
                                }
                            }
                        } else {
                            const u16* g3 = geFrame + y * 256;
                            for (int x = 0; x < 256; x++) {
                                const u16 raw = g3[x];
                                if (!raw) continue;
                                const u32 pi = (u32)y * 256 + (u32)x;
                                if (useWin && !(s_wmask[pi] & 1u)) continue;
                                if (needUnder) { utag[pi] = tag[pi]; under[pi] = arow[x]; }
                                tag[pi] = 0;
                                arow[x] = Pal2RGB565((u16)(raw & 0x7FFFu));
                            }
                        }
                        continue;
                    }
                    int bgmode = (s_bgModeForce >= 0) ? s_bgModeForce : (int)(ldcntA & 7);
                    bool isAff = (bgmode == 1 && b == 2) || (bgmode == 2 && (b == 2 || b == 3)) || (bgmode == 4 && b == 2);
                    bool isExt = (bgmode == 3 && b == 3) || (bgmode == 4 && b == 3) || (bgmode == 5 && (b == 2 || b == 3));
                    if (isExt) {
                        // NDS Extended BG（Mode 3/4/5：支持直色 15bpp 位图、256 色位图、16 位扩展仿射图块）
                        const int rb = (b == 2) ? 0x20 : 0x30;
                        int pa = (s16)(lg[rb] | (lg[rb + 1] << 8));
                        int pb = (s16)(lg[rb + 2] | (lg[rb + 3] << 8));
                        int pc = (s16)(lg[rb + 4] | (lg[rb + 5] << 8));
                        int pd = (s16)(lg[rb + 6] | (lg[rb + 7] << 8));
                        s32 x0 = (s32)(((u32)lg[rb + 8] | ((u32)lg[rb + 9] << 8) | ((u32)lg[rb + 10] << 16) | ((u32)lg[rb + 11] << 24)) << 4) >> 4;
                        s32 y0 = (s32)(((u32)lg[rb + 12] | ((u32)lg[rb + 13] << 8) | ((u32)lg[rb + 14] << 16) | ((u32)lg[rb + 15] << 24)) << 4) >> 4;
                        bool awrap = ((cnt >> 13) & 1) != 0;
                        s32 asx = x0 + (s32)pb * y, asy = y0 + (s32)pd * y;
                        u16* arow = out + y * 256;
                        if (cnt & 0x80) {
                            // 位图扩展模式：bit2=1 直色 RGB555，bit2=0 256 色调色板位图
                            static const int kBw[4] = {128, 256, 512, 512};
                            static const int kBh[4] = {128, 256, 256, 512};
                            int bsz = (cnt >> 14) & 3;
                            int bw = kBw[bsz], bh = kBh[bsz];
                            u32 bmpBase = ((cnt >> 8) & 0x1Fu) * 0x4000u;
                            bool direct = (cnt & 0x04) != 0;
                            for (int x = 0; x < 256; x++, asx += pa, asy += pc) {
                                int tx = asx >> 8, ty = asy >> 8;
                                if (awrap) { tx &= (bw - 1); ty &= (bh - 1); }
                                else if ((unsigned)tx >= (unsigned)bw || (unsigned)ty >= (unsigned)bh) continue;
                                u16 col = 0;
                                if (direct) {
                                    u32 off = bmpBase + (u32)(ty * bw + tx) * 2u;
                                    u16 raw = (u16)(VramByte(vbase + off) | (VramByte(vbase + off + 1) << 8));
                                    if (!(raw & 0x8000)) continue;
                                    col = Pal2RGB565((u16)(raw & 0x7FFFu));
                                } else {
                                    u8 idx = VramByte(vbase + bmpBase + (u32)(ty * bw + tx));
                                    if (!idx) continue;
                                    col = palC[idx];
                                }
                                u32 pi = (u32)y * 256 + x;
                                if (useWin && !(s_wmask[pi] & (1u << b))) continue;
                                if (needUnder) { utag[pi] = tag[pi]; under[pi] = arow[x]; }
                                tag[pi] = (u8)b;
                                arow[x] = col;
                            }
                        } else {
                            // 16 位扩展仿射图块（256 色 + 水平/垂直翻转）
                            int asize = 128 << ((cnt >> 14) & 3);
                            u32 amap = (u32)(((cnt >> 8) & 0x1F) * 0x800) + (engB ? 0u : (((ldcntA >> 27) & 7u) * 0x10000u));
                            u32 achr = (u32)(((cnt >> 2) & 0xF) * 0x4000) + (engB ? 0u : (((ldcntA >> 24) & 7u) * 0x10000u));
                            int ablk = asize >> 3;
                            for (int x = 0; x < 256; x++, asx += pa, asy += pc) {
                                int tx = asx >> 8, ty = asy >> 8;
                                if (awrap) { tx &= (asize - 1); ty &= (asize - 1); }
                                else if ((unsigned)tx >= (unsigned)asize || (unsigned)ty >= (unsigned)asize) continue;
                                u32 me = vbase + amap + (u32)((ty >> 3) * ablk + (tx >> 3)) * 2u;
                                u16 e = (u16)(VramByte(me) | (VramByte(me + 1) << 8));
                                int tn = e & 0x3FF;
                                int fxx = (e & 0x400) ? (7 - (tx & 7)) : (tx & 7);
                                int fyy = (e & 0x800) ? (7 - (ty & 7)) : (ty & 7);
                                int idx = VramByte(vbase + achr + (u32)tn * 64u + (u32)(fyy * 8 + fxx));
                                if (!idx) continue;
                                u32 pi = (u32)y * 256 + x;
                                if (useWin && !(s_wmask[pi] & (1u << b))) continue;
                                if (needUnder) { utag[pi] = tag[pi]; under[pi] = arow[x]; }
                                tag[pi] = (u8)b;
                                arow[x] = (ldcntA & (1u << 30))
                                    ? bgPalette[b].Color(e >> 12, idx) : palC[idx];
                            }
                        }
                        continue;
                    }
                    if (isAff) {
                        const int rb = (b == 2) ? 0x20 : 0x30;
                        int pa = (s16)(lg[rb] | (lg[rb + 1] << 8));
                        int pb = (s16)(lg[rb + 2] | (lg[rb + 3] << 8));
                        int pc = (s16)(lg[rb + 4] | (lg[rb + 5] << 8));
                        int pd = (s16)(lg[rb + 6] | (lg[rb + 7] << 8));
                        s32 x0 = (s32)(((u32)lg[rb + 8] | ((u32)lg[rb + 9] << 8) | ((u32)lg[rb + 10] << 16) | ((u32)lg[rb + 11] << 24)) << 4) >> 4;
                        s32 y0 = (s32)(((u32)lg[rb + 12] | ((u32)lg[rb + 13] << 8) | ((u32)lg[rb + 14] << 16) | ((u32)lg[rb + 15] << 24)) << 4) >> 4;
                        if (s_affForce) { pa = s_affPA; pb = s_affPB; pc = s_affPC; pd = s_affPD; x0 = s_affX; y0 = s_affY; }
                        int asize = 128 << ((cnt >> 14) & 3);
                        u32 amap = (u32)(((cnt >> 8) & 0x1F) * 0x800);
                        u32 achr = (u32)(((cnt >> 2) & 0xF) * 0x4000);
                        bool awrap = ((cnt >> 13) & 1) != 0;
                        int ablk = asize >> 3;
                        s32 asx = x0 + (s32)pb * y, asy = y0 + (s32)pd * y;
                        u16* arow = out + y * 256;
                        for (int x = 0; x < 256; x++, asx += pa, asy += pc) {
                            int tx = asx >> 8, ty = asy >> 8;
                            if (awrap) { tx &= (asize - 1); ty &= (asize - 1); }
                            else if ((unsigned)tx >= (unsigned)asize || (unsigned)ty >= (unsigned)asize) continue;
                            int tile = VramByte(vbase + amap + (u32)((ty >> 3) * ablk + (tx >> 3)));
                            int idx = VramByte(vbase + achr + (u32)tile * 64 + (u32)((ty & 7) * 8 + (tx & 7)));
                            if (!idx) continue;
                            u32 pi = (u32)y * 256 + x;
                            if (useWin && !(s_wmask[pi] & (1u << b))) continue;
                            if (needUnder) { utag[pi] = tag[pi]; under[pi] = arow[x]; }
                            tag[pi] = (u8)b;
                            arow[x] = palC[idx];
                            g_affPix++;
                        }
                        continue;
                    }
                }
                u32 ldcntT = (u32)lg[0] | ((u32)lg[1] << 8) | ((u32)lg[2] << 16) | ((u32)lg[3] << 24);
                u32 cb = ((cnt >> 2) & 0xF) * 0x4000u + (engB ? 0u : (((ldcntT >> 24) & 7u) * 0x10000u));
                u32 sb = ((cnt >> 8) & 0x1F) * 0x800u + (engB ? 0u : (((ldcntT >> 27) & 7u) * 0x10000u));
                bool d256 = (cnt >> 7) & 1;
                int size = (cnt >> 14) & 3;
                int mw = 256 << (size & 1), mh = 256 << (size >> 1);
                int xoff = lg[0x010 + b * 4] | (lg[0x011 + b * 4] << 8);
                int yoff = lg[0x012 + b * 4] | (lg[0x013 + b * 4] << 8);
                // ★ 第 54 轮马赛克（BG 侧：MOSAIC 非 0 且本层 BGxCNT 位6=1；诊断 HMDS_MOSAIC_ALL 可无视该位）
                // ★ 第 55 轮：MOSAIC 也逐行取
                int mBH = mosBH, mBV = mosBV;
                if (latchOn && !mosForced) { u16 lm = (u16)(lg[0x4C] | (lg[0x4D] << 8)); mBH = (lm & 0xF) + 1; mBV = ((lm >> 4) & 0xF) + 1; }
                bool bgMos = mosAny && (mosAllEn || ((cnt >> 6) & 1)) && (mBH > 1 || mBV > 1);
                int smy = bgMos ? (y - y % mBV) : y;
                int ty = (smy + yoff) & (mh - 1), fy = (smy + yoff) & 7;
                u16* orow = out + y * 256;
                // ★★★ 第 58 轮：**VRAM 物理指针按行/按图块解析**（提速正解）
                //   背景：逐扫描线渲染让 `RenderEngine` 每帧被调用 384 次，而 BG 内层每像素要做
                //   3 次 `VramByte`（= `VramMapAddr` 查表 + `vram[]` 读）—— 实测这是渲染的主要开销（≈8–9 ns/像素·层）。
                //   依据：`vramMap[]` 是**按 16 KB 页**给出的物理基址（或 -1）⇒ **同一页内地址连续**。
                //   ⇒ ① 图块地图"本行"（`(mw>>3)` 个条目 × 2 字节 = 64/128 B）若整体落在同一页内，
                //        解析一次 `mapPhysBase` 后可直接 `vram[...]` 下标；
                //      ② 图块字符数据（16 色 32 B / 256 色 64 B）按**图块**解析一次（每 8 像素一次），
                //        以 `lastTile` 为键缓存 `charPhysBase`。
                //   越界/跨页时**自动退回** `VramByte`（逐字节查表）⇒ 不改变任何语义。
                // ★ R1853 修正：NDS/GBA 文本 BG 地图按 32×32 瓦片（0x800 字节）屏幕块排布，非线性 64 宽数组：
                //   size=0(256×256):[0]；size=1(512×256):[0][1]；size=2(256×512):[0]/[1]；size=3(512×512):[0][1]/[2][3]。
                //   旧实现将 512 宽地图按 64 宽线性步进，致下半屏 y≥96 越界读零露出大块品红背景色并产生横条撕裂。
                const u32 yBlkOff = (ty >= 256) ? ((size == 3) ? 0x1000u : 0x0800u) : 0u;
                const u32 rowInBlk = (u32)((ty >> 3) & 31) * 64u;
                const u32 mapRowOff0 = sb + yBlkOff + rowInBlk;
                const u32 mapRowOff1 = mapRowOff0 + ((mw > 256) ? 0x800u : 0u);
                int mapPhys0 = -1, mapPhys1 = -1;
                {
                    u32 va0 = vbase + mapRowOff0;
                    if (((va0 & 0x3FFFu) + 64u) <= 0x4000u) mapPhys0 = VramMapAddrFast(va0);
                    if (mw > 256) {
                        u32 va1 = vbase + mapRowOff1;
                        if (((va1 & 0x3FFFu) + 64u) <= 0x4000u) mapPhys1 = VramMapAddrFast(va1);
                    } else {
                        mapPhys1 = mapPhys0;
                    }
                }
                const int extSlot = (b < 2 && ((cnt >> 13) & 1)) ? (b + 2) : b;
                const bool useBgExt = d256 && (ldcntT & (1u << 30));
                u8* tagRow = tag + (u32)y * 256u;
                // R1857: 文本 BG 图块批渲染快路径（无马赛克/无窗口/非 Alpha 混合，覆盖 99%+ 常规扫描线，逐像素 100% 等价）
                if (__builtin_expect(!hd && !bgMos && !useWin && !needUnder && mapPhys0 >= 0 && mapPhys1 >= 0 &&
                                     (!useBgExt || bgPalette[extSlot].count == 1), 1)) {
                    const u8* mapBase0 = vram + (u32)mapPhys0;
                    const u8* mapBase1 = vram + (u32)mapPhys1;
                    const u8* extBase0 = useBgExt ? bgPalette[extSlot].banks[0] : nullptr;
                    const int mwMask = mw - 1;
                    const u8 bTag = (u8)b;
                    int x = 0;
                    while (x < 256) {
                        const int tx0 = (x + xoff) & mwMask;
                        const int fx0 = tx0 & 7;
                        int run = 8 - fx0;
                        if (x + run > 256) run = 256 - x;
                        const u8* mp = ((tx0 >= 256) ? mapBase1 : mapBase0) + (u32)((tx0 >> 3) & 31) * 2u;
                        const u16 e = (u16)(mp[0] | (mp[1] << 8));
                        const int tn = e & 0x3FF;
                        const bool hf = (e & 0x400) != 0;
                        const int fyy = (e & 0x800) ? (7 - fy) : fy;
                        if (d256) {
                            const u32 ca = vbase + cb + (u32)tn * 64u;
                            const int cp = (((ca & 0x3FFFu) + 64u) <= 0x4000u) ? VramMapAddrFast(ca) : -1;
                            if (__builtin_expect(cp >= 0, 1)) {
                                const u8* trow = vram + (u32)cp + (u32)(fyy * 8);
                                if (useBgExt) {
                                    const u8* epBase = extBase0 + (u32)(e >> 12) * 512u;
                                    for (int p = 0; p < run; p++) {
                                        const int fxx = hf ? (7 - (fx0 + p)) : (fx0 + p);
                                        const u8 idx = trow[fxx];
                                        if (idx) {
                                            const u8* ep = epBase + (u32)idx * 2u;
                                            orow[x + p] = g_bgr555Lut[(u16)(ep[0] | (ep[1] << 8)) & 0x7FFFu];
                                            tagRow[x + p] = bTag;
                                        }
                                    }
                                } else {
                                    for (int p = 0; p < run; p++) {
                                        const int fxx = hf ? (7 - (fx0 + p)) : (fx0 + p);
                                        const u8 idx = trow[fxx];
                                        if (idx) {
                                            orow[x + p] = palC[idx];
                                            tagRow[x + p] = bTag;
                                        }
                                    }
                                }
                            } else {
                                const u8* epBase = useBgExt ? (extBase0 + (u32)(e >> 12) * 512u) : nullptr;
                                for (int p = 0; p < run; p++) {
                                    const int fxx = hf ? (7 - (fx0 + p)) : (fx0 + p);
                                    const u8 idx = VramByte(ca + (u32)(fyy * 8 + fxx));
                                    if (idx) {
                                        if (useBgExt) {
                                            const u8* ep = epBase + (u32)idx * 2u;
                                            orow[x + p] = g_bgr555Lut[(u16)(ep[0] | (ep[1] << 8)) & 0x7FFFu];
                                        } else {
                                            orow[x + p] = palC[idx];
                                        }
                                        tagRow[x + p] = bTag;
                                    }
                                }
                            }
                        } else {
                            const u32 ca = vbase + cb + (u32)tn * 32u;
                            const int cp = (((ca & 0x3FFFu) + 32u) <= 0x4000u) ? VramMapAddrFast(ca) : -1;
                            const u16* palSub = palC + (((e >> 12) & 0xF) << 4);
                            if (__builtin_expect(cp >= 0, 1)) {
                                const u8* trow = vram + (u32)cp + (u32)(fyy * 4);
                                for (int p = 0; p < run; p++) {
                                    const int fxx = hf ? (7 - (fx0 + p)) : (fx0 + p);
                                    const u8 by = trow[fxx >> 1];
                                    const u8 idx = (fxx & 1) ? (by >> 4) : (by & 0xF);
                                    if (idx) {
                                        orow[x + p] = palSub[idx];
                                        tagRow[x + p] = bTag;
                                    }
                                }
                            } else {
                                for (int p = 0; p < run; p++) {
                                    const int fxx = hf ? (7 - (fx0 + p)) : (fx0 + p);
                                    const u8 by = VramByte(ca + (u32)(fyy * 4 + (fxx >> 1)));
                                    const u8 idx = (fxx & 1) ? (by >> 4) : (by & 0xF);
                                    if (idx) {
                                        orow[x + p] = palSub[idx];
                                        tagRow[x + p] = bTag;
                                    }
                                }
                            }
                        }
                        x += run;
                    }
                    continue;
                }
                int lastMapKey = -1;
                u16 cachedE = 0;
                int lastTile = -1, charPhysBase = -1;
                int hdEntry = -1;
                uint64_t hdKey = 0;
                for (int x = 0; x < 256; x++) {
                    int smx = bgMos ? (x - x % mBH) : x;
                    int tx = (smx + xoff) & (mw - 1), fx = (smx + xoff) & 7;
                    const int mapKey = tx >> 3;
                    if (mapKey != lastMapKey) {
                        lastMapKey = mapKey;
                        const int blkX = (tx >= 256) ? 1 : 0;
                        const int mapCol = mapKey & 31;
                        const int mPhys = blkX ? mapPhys1 : mapPhys0;
                        if (mPhys >= 0) {
                            const u8* mp = vram + (u32)mPhys + (u32)mapCol * 2u;
                            cachedE = (u16)(mp[0] | (mp[1] << 8));
                        } else {
                            u32 me = vbase + (blkX ? mapRowOff1 : mapRowOff0) + (u32)mapCol * 2u;
                            cachedE = (u16)(VramByte(me) | (VramByte(me + 1) << 8));
                        }
                    }
                    const u16 e = cachedE;
                    int tn = e & 0x3FF;
                    int fxx = (e & 0x400) ? 7 - fx : fx;
                    int fyy = (e & 0x800) ? 7 - fy : fy;
                    int idx;
                    if (d256) {
                        if (tn != lastTile) {
                            u32 ca = vbase + cb + (u32)tn * 64;
                            lastTile = tn;
                            charPhysBase = (((ca & 0x3FFFu) + 64u) <= 0x4000u) ? VramMapAddr(ca) : -1;
                        }
                        idx = (charPhysBase >= 0) ? vram[(u32)charPhysBase + (u32)(fyy * 8 + fxx)]
                                                  : VramByte(vbase + cb + (u32)tn * 64 + fyy * 8 + fxx);
                    } else {
                        if (tn != lastTile) {
                            u32 ca = vbase + cb + (u32)tn * 32;
                            lastTile = tn;
                            charPhysBase = (((ca & 0x3FFFu) + 32u) <= 0x4000u) ? VramMapAddr(ca) : -1;
                        }
                        u8 by = (charPhysBase >= 0) ? vram[(u32)charPhysBase + (u32)(fyy * 4 + (fxx >> 1))]
                                                    : VramByte(vbase + cb + (u32)tn * 32 + fyy * 4 + (fxx >> 1));
                        idx = (fxx & 1) ? (by >> 4) : (by & 0xF);
                        if (idx) idx += ((e >> 12) & 0xF) * 16;
                    }
                    if (idx) {
                        u32 pi = (u32)y * 256 + x;
                        // ★ 第 54 轮：窗口 —— 该层在此像素被窗口关闭 ⇒ 不绘制（保持下层/底色）
                        if (useWin && !(s_wmask[pi] & (1u << b))) continue;
                        // ★ 第 53 轮：记录"该像素由哪一层画出"，并（alpha 模式下）留下"下一层"供第二目标使用
                        if (needUnder) { utag[pi] = tag[pi]; under[pi] = orow[x]; }
                        tag[pi] = (u8)b;
                        orow[x] = useBgExt ? bgPalette[extSlot].Color(e >> 12, idx) : palC[idx];
                        if (hd) {
                            // Record only text BG pixels passing transparency and window masks.
                            // Unsupported banks and mosaic pixels stay native, even above another BG.
                            if (hdEntry != e) {
                                hdEntry = e;
                                hdKey = 0;
                                if (!bgMos && charPhysBase >= 0 &&
                                    (size_t)charPhysBase + (d256 ? 64 : 32) <= sizeof(vram)) {
                                    const uint64_t palSlot = d256
                                        ? (useBgExt ? (uint64_t)(16 + extSlot * 16 + ((e >> 12) & 15)) : 0ull)
                                        : (uint64_t)((e >> 12) & 15);
                                    const uint64_t cacheTag = (uint64_t)(u32)charPhysBase
                                        | (palSlot << 20)
                                        | ((uint64_t)(d256 ? 1u : 0u) << 27)
                                        | ((uint64_t)(useBgExt ? 1u : 0u) << 28)
                                        | ((uint64_t)(engB ? 1u : 0u) << 29)
                                        | ((uint64_t)(b & 3) << 30);
                                    if (!ndshd::LookupCached(cacheTag, hdKey)) {
                                        const u8* tile = vram + charPhysBase;
                                        if (!useBgExt) {
                                            const u16* colors = palC + (d256 ? 0 : (e >> 12) * 16);
                                            hdKey = ndshd::Identify(tile, colors, d256, engB, b);
                                        } else if (bgPalette[extSlot].count) {
                                            u16 colors[256] = {};
                                            for (int j = 0; j < 64; ++j) {
                                                const u8 ci = tile[j];
                                                if (ci) colors[ci] = bgPalette[extSlot].Color(e >> 12, ci);
                                            }
                                            hdKey = ndshd::Identify(tile, colors, true, engB, b);
                                        }
                                        ndshd::StoreCached(cacheTag, hdKey);
                                    }
                                }
                            }
                            hd[pi] = {hdKey, orow[x], e, (u8)b, (u8)(fyy * 8 + fxx),
                                      (u8)(d256 ? 8 : 4), (u8)engB};
                        }
                    }
                }
            }
        } else {
            // ---------------- OBJ（1D 映射；不做旋转/缩放/马赛克）----------------
            int want = it - 4;
            // ★ 第 41 轮调试开关（默认关闭）：HMDS_NOOBJPAL=8,9 ⇒ 隐藏"调色板号为 8/9"的 OBJ 条目。
            //   用途：把下屏右侧青绿块（条目 #6-#19，pal=8/9）单独隐藏，判定"那批精灵是否本就该存在"。
            static bool noObjPal[16]; static int noObjPalInit = 0;
            if (!noObjPalInit) {
                noObjPalInit = 1;
                const char* ev = getenv("HMDS_NOOBJPAL");
                if (ev && *ev) {
                    const char* q = ev;
                    while (*q) {
                        int v = atoi(q);
                        if (v >= 0 && v < 16) noObjPal[v] = true;
                        while (*q && *q != ',') q++;
                        if (*q == ',') q++;
                    }
                }
            }
            static const int sw[3][4] = { {8,16,32,64}, {16,32,32,64}, {8,8,16,32} };
            static const int sh[3][4] = { {8,16,32,64}, {8,8,16,32}, {16,32,32,64} };
            if (!objBucked) {                       // ★ 第 57 轮 / R1817：仅在 OAM 改写后重建分桶
                objBucked = true;
                oamBuckGen[engIdx] = oamWrites;
                objBuckN[0] = objBuckN[1] = objBuckN[2] = objBuckN[3] = 0;
                for (int i = 127; i >= 0; i--) {    // 逆序：同优先级下标小的在上
                    const u8* s = o + i * 8;
                    u16 a2 = (u16)(s[4] | (s[5] << 8));
                    int pr = (a2 >> 10) & 3;
                    objBuck[pr][objBuckN[pr]++] = (u8)i;
                }
                // ★ 第 102 轮诊断（HMDS_OAMDBG=1 且帧号≥HMDS_OAMDBG_FR，默认 1700）：一次性 OAM 快照
                static const char* oamDbgEv = getenv("HMDS_OAMDBG");
                if (oamDbgEv && *oamDbgEv) {
                    int frMin = 1700; const char* frEv = getenv("HMDS_OAMDBG_FR");
                    if (frEv && *frEv) frMin = atoi(frEv);
                    if ((int)frameCount >= frMin) {
                        int shown = 0;
                        LOGI("OAMDBG 引擎=%s 帧=%llu dcnt=0x%08X VRAMCNT=[%02X %02X %02X %02X %02X %02X %02X %02X %02X]",
                             engB ? "B" : "A", (unsigned long long)frameCount, dcnt,
                             vramCnt[0], vramCnt[1], vramCnt[2], vramCnt[3], vramCnt[4],
                             vramCnt[5], vramCnt[6], vramCnt[7], vramCnt[8]);
                        {   // ★ 引擎 A OBJ 扩展调色板（bank F）与村民图块（bank B）数据抽查
                            u32 extOff = engB ? 0xA0000u : 0x90000u;
                            char pl[160]; int pn = 0;
                            for (int k = 0; k < 12; k++) {
                                u16 c = (u16)(vram[extOff + 2 * 512 + k * 2] | (vram[extOff + 2 * 512 + k * 2 + 1] << 8));
                                pn += snprintf(pl + pn, sizeof(pl) - pn, "%04X ", c);
                            }
                            LOGI("  扩展调色板 bank%d[pal2 前12] = %s", engB ? 8 : 5, pl);
                            u32 tb = (engB ? 0x60000u : 0x20000u) + 0x2D8u * 128u;   // bank B/D + 村民 tile 0x2D8
                            pn = 0;
                            for (int k = 0; k < 12; k++)
                                pn += snprintf(pl + pn, sizeof(pl) - pn, "%02X ", vram[tb + k]);
                            LOGI("  村民图块 bank%d+0x2D8*128 前12字节 = %s", engB ? 3 : 1, pl);
                            if (!engB) {   // ★ 全 VRAM 非零页扫描（只打一次）
                                // ★ 第 362 轮：这条扫描的上界原来写死 0xA8000，而 `vram` 只有
                                //   0xA4000（656KB，见 nds.h）——**最后 4 页是真的越界读**。
                                //   GCC 的 -Waggressive-loop-optimizations 一直在报它（迭代 164 次时
                                //   索引 0xA4FFF 越界），R106 当时当成误报放过了；这次按真 bug 改：
                                //   上界取 sizeof(vram)，顺手删掉算了却没用过的 buf/bn。
                                int nzPages = 0;
                                const u32 vramBytes = (u32)sizeof(vram);
                                for (u32 pg = 0; pg + 0x1000 <= vramBytes; pg += 0x1000) {
                                    int nz = 0;
                                    for (u32 k = 0; k < 0x1000; k += 2)
                                        if (vram[pg + k] | vram[pg + k + 1]) nz++;
                                    if (nz > 32 && nzPages < 42) {
                                        LOGI("  VRAM页 0x%05X 非零半字=%d", pg, nz);
                                        nzPages++;
                                    }
                                }
                                LOGI("  VRAM 非零页共 %d 个（共 %u KB）", nzPages, vramBytes / 1024);
                            }
                        }
                        for (int i = 0; i < 128 && shown < 128; i++) {
                            const u8* s = o + i * 8;
                            u16 a0 = (u16)(s[0] | (s[1] << 8));
                            u16 a1 = (u16)(s[2] | (s[3] << 8));
                            u16 a2 = (u16)(s[4] | (s[5] << 8));
                            if ((a0 & 0x0300) == 0x0200) continue;          // bit9 禁用
                            int om = (a0 >> 10) & 3;
                            int oshape = (a0 >> 14) & 3, osz = (a1 >> 14) & 3;
                            int ow = (oshape < 3) ? sw[oshape][osz] : 8, oh = (oshape < 3) ? sh[oshape][osz] : 8;
                            LOGI("  #%02d a0=%04X a1=%04X a2=%04X mode=%d %dx%d xy=(%d,%d) tile=%03X pal=%d d256=%d prio=%d",
                                 i, a0, a1, a2, om, ow, oh, a1 & 0x1FF, a0 & 0xFF,
                                 a2 & 0x3FF, (a2 >> 12) & 0xF, (a0 >> 13) & 1, (a2 >> 10) & 3);
                            shown++;
                        }
                    }
                }
            }
            for (int bi = 0; bi < objBuckN[want]; bi++) {
                int i = objBuck[want][bi];
                const u8* s = o + i * 8;
                u16 a0 = (u16)(s[0] | (s[1] << 8));
                u16 a1 = (u16)(s[2] | (s[3] << 8));
                u16 a2 = (u16)(s[4] | (s[5] << 8));
                // ★★★ 第 52 轮修复：OBJ Attribute 0 位域按 GBATEK NDS 正确解码。
                //   真值（GBATEK「DS Video OBJs / OBJ Attribute 0」）：
                //     bit8     = 旋转/缩放标志（0=正常、1=Rot/Scal）
                //     bit9     = （bit8=0 时）OBJ 禁用 /（bit8=1 时）双倍尺寸 —— 由 bit8 决定其含义
                //     bit10-11 = **OBJ Mode（0=正常 / 1=半透明 / 2=OBJ 窗口 / 3=Bitmap OBJ）**
                //     bit12    = 马赛克、bit13 = 色深、bit14-15 = 形状
                //   旧实现写的是 `int mode=(a0>>8)&3; if(mode!=0) continue;` —— 把 **bit8-9 误当成 OBJ Mode**，
                //   而真正的位 bit10-11 **从未被检查**。后果：
                //     ① mode=3（NDS 特有的 **Bitmap OBJ**，15bpp 直色 + bit15 透明掩码）被当成 4bpp 图块精灵绘制；
                //     ② mode=2（OBJ 窗口）被当成不透明精灵绘制。
                //   实证（本作）：开场帧 100/150/205 有 9/29/39 个 mode=3 精灵，其 VRAM 是**干净的 15bpp 图案**
                //   （见 r52/round52_report.md §三），旧路径按 pal8 的 4bpp 图块取色 ⇒ 画成彩色麻点
                //   （即历史上被称为「pal8/9 青绿抖动纹理」的那类伪影的真实来源之一）。
                //   ⚠️ 注意：**本作从不写 bit8/bit9**（0..1400 帧 × 256 槽全 0，见 r52/oambits.py），
                //   所以旧写法**不会**剔除任何合法精灵 —— 它是"漏判 mode"而不是"多剔精灵"。
                bool rot = (a0 & 0x0100) != 0;      // bit8 旋转/缩放（未实现）
                // R1548：bit9 在 bit8=1（仿射）时是双倍尺寸，不是禁用；只有 bit8=0 时 bit9 才是禁用。
                bool dis = ((a0 & 0x0300) == 0x0200);   // R1548: 限定 bit8=0
                const bool rotEff = rot || s_objRotAll;   // ★ 第 59 轮：旋转/缩放路径（HMDS_OBJROT_ALL 可强制）
                if (dis) continue;                  // OBJ 明确禁用
                int omode = (a0 >> 10) & 3;         // ★ 真正的 OBJ Mode
                if (omode == 2) continue;           // OBJ 窗口：本实现未做窗口 ⇒ 跳过（旧实现会当不透明精灵画）
                // ★ 第 52 轮默认关闭的诊断开关（**勿删**）：HMDS_BMPOBJ_TILE=1 ⇒ 把 Bitmap OBJ 仍按
                //   4bpp 图块路径绘制（= 第 51 轮及更早的旧行为），用于在同一份二进制上做修复前/后 A/B 对照。
                static const char* bmpAsTile = getenv("HMDS_BMPOBJ_TILE");
                bool isBmp = (omode == 3) && !(bmpAsTile && *bmpAsTile);   // ★ NDS 特有：mode=3 = Bitmap OBJ
                // ★ 第 53 轮：本 OBJ 的"层号"——普通 OBJ=4；**mode=1（半透明）=6** ⇒ 色彩特效里恒作第一目标。
                //   位图 OBJ 走 tag=7（不受 BLDCNT 影响，它自带 OAM alpha 混合）。
                u8 objTag = (u8)((omode == 1) ? 6 : 4);
                int shape = (a0 >> 14) & 3;
                int sz = (a1 >> 14) & 3;
                if (shape == 3) continue;
                int w = sw[shape][sz], h = sh[shape][sz];
                // ★ 第 51 轮修复：NDS OBJ 的 Y 负坐标阈值必须是 **192**（不是 128/160）。
                //   GBATEK「OBJ Attribute 0」：Y=0..191 = 屏内可见；Y=192..255 = 精灵位于屏幕上缘之外（Y-256）。
                //   旧实现沿用 128 ⇒ 把 **Y∈128..191 的合法屏内精灵**误判为负坐标（oy=-116 等）而整片剔除，
                //   表现为「Y 在屏幕下半区的精灵神秘消失」。本作名字界面「決定」按钮（第 6 个内嵌按钮）正落在 Y=164
                //   （另有第 5 个在 Y=140）⇒ 第 49/50 轮观察到的「sub4/sub5 已进 OAM 但看不见」的真因即此。
                //   佐证：游戏用 attr0=0x00C0（Y=192）作为"禁用/隐藏"哨兵值 ⇒ 192 才是 NDS 约定阈值。
                //   注：X 侧 `>=256` 对 NDS 是正确的（X 为 9 位，256..511 = 负）。
                int oy = a0 & 0xFF;  if (oy >= 192) oy -= 256;
                // R1857: 扫描线垂直早剔除 —— 非旋转精灵若不与 [yA,yB) 相交，跳过后续全套解码（每行过滤 90%+ OAM）
                if (__builtin_expect(!rotEff && (yB <= oy || yA >= oy + h), 1)) continue;
                int ox = a1 & 0x1FF; if (ox >= 256) ox -= 512;
                int tnum = a2 & 0x3FF;
                int palno = (a2 >> 12) & 0xF;
                if (noObjPal[palno]) continue;   // ★ 第 41 轮诊断：隐藏指定调色板号的 OBJ
                bool d256 = (a0 >> 13) & 1;
                bool hf = (a1 >> 12) & 1, vf = (a1 >> 13) & 1;
                int tsz = d256 ? 64 : 32, tpr = w >> 3;
                // ★ 第 43 轮修复：NDS 1D OBJ 图块取址必须按 DISPCNT bit20-21 的"1D 边界"缩放基址。
                //   GBATEK「OBJ Tile Mapping (DISPCNT.4,20-21)」：
                //     1D 时 **TileVramAddress = TileNumber * BoundaryValue**，
                //     BoundaryValue = 32/64/128/256 字节（随 bit20-21 = 0/1/2/3）。
                //   等价写法（melonDS `GPU2D_Soft.cpp` DrawSprite_Normal/Rotscale）：
                //     `pixelsaddr = tilenum; pixelsaddr <<= (DispCnt>>20)&3;` 之后才 <<5(×32B)，
                //     ⇒ 单位恒为 **32 字节**（与色深无关），sprite 内部各 tile 仍按 tsz 连续排布。
                //   本作两引擎 DISPCNT 均为 0xC0211F50 ⇒ bit20-21=2 ⇒ 基址 = TileNumber*128。
                //   旧实现恒用 TileNumber*tsz(32) ⇒ 引用的 tile 全部错位 4×，
                //   对白场景角色立绘被画成"抖动纹理补丁"、名字界面左侧按钮字形错乱。
                u32 tunit = 32u << ((dcnt >> 20) & 3);

                // ================= 第 52 轮新增：NDS **Bitmap OBJ**（OBJ Mode = 3）=================
                // GBATEK「DS Video OBJs」原文：
                //   "Setting the OBJ Mode bits (Attr 0, Bit10-11) to a value of 3 has been prohibited in GBA,
                //    however, in NDS it selects the new Bitmap OBJ mode; in that mode, the Color depth bit
                //    (Attr 0, Bit13) should be set to zero; also in that mode, the color bits (Attr 2, Bit 12-15)
                //    are used as Alpha-OAM value (instead of as palette setting)."
                //   "Bitmap OBJs are 15bit Direct Color data, plus 1bit Alpha flag (in bit15)."
                // 寻址（GBATEK「Bitmap OBJ Mapping (DISPCNT.6,5,22)」）：
                //   bit6=1,bit5=0,bit22=0 ⇒ **1D / 128 字节边界**，且 "Source Width = Target Width"
                //     ⇒ 1D_BitmapVramAddress = TileNumber * 128，像素按 (y*w + x)*2 连续排布；
                //   bit6=0 ⇒ 2D（源位图宽 128/256 点，由 bit5 选），见下方 best-effort 分支。
                // 本作两引擎 DISPCNT=0xC0211F50 ⇒ bit6=1、bit22=0 ⇒ 1D/128，已用真实 VRAM 逐像素核对
                //   （r52/vramB_205.bin 偏移 114*128=0x3900 处是干净的 15bpp 图案：色 (12,12,12)、bit15 构成圆角菱形掩码）。
                if (isBmp) {
                    bool bmp1d = (dcnt & 0x40) != 0;
                    u32  bmpB  = ((dcnt >> 22) & 1) ? 256u : 128u;   // 1D 边界（字节/块）
                    int  srcBpr = ((dcnt >> 5) & 1) ? 32 : 16;       // 2D 源位图每行 8x8 块数（宽 256/128 点）
                    static int bmp2dWarn = 0;
                    if (!bmp1d && !bmp2dWarn) {
                        bmp2dWarn = 1;
                        LOGI("渲染: 位图OBJ 使用 2D 映射（DISPCNT bit6=0，DC=0x%08X）—— 该路径为 best-effort，未经真机核对", dcnt);
                    }
                    // 位图精灵的"像素 alpha"来自 OAM alpha（Attr2 bit12-15）；melonDS 作者说明：
                    // "semi-transparent sprites, bitmap sprites … ignore the color effect and 1st target
                    //  selections in BLDCNT" ⇒ 位图精灵总是按该 alpha 与下层混合。
                    // 诊断开关 HMDS_BMPOBJ_OPAQUE=1 ⇒ 强制不混合（用于 A/B 对照）。
                    static const char* bmpOpaque = getenv("HMDS_BMPOBJ_OPAQUE");
                    int ev = (a2 >> 12) & 0xF; if (ev == 0) ev = 16;
                    bool blendBmp = !(bmpOpaque && *bmpOpaque);
                // ============ ★ 第 59 轮：**OBJ 旋转/缩放** ============
                // 依据 GBATEK「OBJ Attribute 0/1」：`attr0` 位8 = 旋转/缩放使能、位9 = **双倍尺寸**；
                //   `attr1` 位9-13 = 参数槽号 ⇒ 参数块位于 `OAM + (槽号&0x1F)*0x20 + 6`（4 个 s16：PA/PB/PC/PD，1.8 定点）。
                // 采样：以精灵**原始尺寸的中心**为旋转中心；包围盒 = 双倍尺寸（位9=1）或原始尺寸。
                //   `texX = ((PA·dx + PB·dy) >> 8) + w/2`、`texY = ((PC·dx + PD·dy) >> 8) + h/2`；越界透明。
                // 本作 `attr0` 位8 恒 0 ⇒ 从不进入本分支（诊断：`HMDS_OBJROT_ALL=1` [+ `HMDS_OBJROT_FORCE=` 恒等参数]）。
                    // ★ 第 54 轮：OBJ 马赛克（MOSAIC 位8-11/12-15 且本精灵 attr0 位12=1）
                    // ★ 第 56 轮：只遍历落在 [yA,yB) 内的行（逐行渲染时每精灵至多 1 行）
                    int pyLo = (yA > oy) ? (yA - oy) : 0;
                    int pyHi = (yB < oy + h) ? (yB - oy) : h;
                    if (pyLo < 0) pyLo = 0; if (pyHi > h) pyHi = h;
                    for (int py = pyLo; py < pyHi; py++) {
                        int yy = oy + py; if (yy < 0 || yy >= 192) continue;
                        // ★ 第 55 轮：逐行 OBJ 使能（DISPCNT 位12）与逐行 OBJ 马赛克尺寸
                        int mOH = mosOH, mOV = mosOV;
                        if (latchOn && !mosForced) {
                            const u8* lg = LR[yy];
                            if (!(((((u32)lg[0] | ((u32)lg[1] << 8) | ((u32)lg[2] << 16) | ((u32)lg[3] << 24)) >> 12) & 1))) continue;
                            u16 lm = (u16)(lg[0x4C] | (lg[0x4D] << 8));
                            mOH = ((lm >> 8) & 0xF) + 1; mOV = ((lm >> 12) & 0xF) + 1;
                        }
                        bool objMosB = mosAny && (mosAllEn || ((a0 >> 12) & 1)) && (mOH > 1 || mOV > 1);
                        int py0 = objMosB ? (py - py % mOV) : py;
                        int sy = vf ? (h - 1 - py0) : py0;
                        u16* orow = out + yy * 256;
                        for (int px = 0; px < w; px++) {
                            int px0 = objMosB ? (px - px % mOH) : px;
                            int xx = ox + px; if (xx < 0 || xx >= 256) continue;
                            int sx = hf ? (w - 1 - px0) : px0;
                            // ★ 第 54 轮：窗口 —— OBJ 层在此像素被关闭 ⇒ 不绘制
                            if (useWin && !(s_wmask[(u32)yy * 256 + xx] & 0x10)) continue;
                            u32 off = bmp1d
                                ? ((u32)tnum * bmpB + (u32)((sy * w + sx) * 2))
                                : (((u32)tnum + (u32)(sy >> 3) * (u32)srcBpr + (u32)(sx >> 3)) * 128u
                                   + (u32)(((sy & 7) * 8 + (sx & 7)) * 2));
                            u16 v = (u16)(VramByte(obase + off) | (VramByte(obase + off + 1) << 8));
                            if (!(v & 0x8000)) continue;          // bit15=0 ⇒ 透明像素
                            u16 c = Pal2RGB565((u16)(v & 0x7FFF)); // 15bpp 直色（BGR555）
                            if (!blendBmp) { orow[xx] = c; tag[(u32)yy * 256 + xx] = 7; continue; }
                            u16 d = orow[xx];
                            int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
                            int dr = (d >> 11) & 31, dg = (d >> 5) & 63, db = d & 31;
                            r = dr + (r - dr) * ev / 16;
                            g = dg + (g - dg) * ev / 16;
                            b = db + (b - db) * ev / 16;
                            orow[xx] = (u16)((r << 11) | (g << 5) | b);
                            tag[(u32)yy * 256 + xx] = 7;      // 位图 OBJ：不受 BLDCNT 色彩特效影响
                        }
                    }
                    continue;
                }
                // =====================================================================================

                if (rotEff) {
                    int dw = (a0 & 0x0200) ? w * 2 : w;
                    int dh = (a0 & 0x0200) ? h * 2 : h;
                    int pa, pb, pc2, pd;
                    if (s_objRotForce) { pa = s_orp[0]; pb = s_orp[1]; pc2 = s_orp[2]; pd = s_orp[3]; }
                    else {
                        const u8* pp = o + (((a1 >> 9) & 0x1F) * 0x20) + 6;
                        pa = (s16)(pp[0] | (pp[1] << 8)); pb = (s16)(pp[2] | (pp[3] << 8));
                        pc2 = (s16)(pp[4] | (pp[5] << 8)); pd = (s16)(pp[6] | (pp[7] << 8));
                    }
                    // ★ 第 59 轮诊断（默认关闭）：HMDS_ROT_DBG=1 ⇒ 打印前 6 个旋转精灵的尺寸/参数
                    static int s_rotDbg = 0;
                    static const char* s_rotDbgEv = getenv("HMDS_ROT_DBG");
                    if (s_rotDbgEv && *s_rotDbgEv && s_rotDbg < 6) { s_rotDbg++;
                        LOGI("OBJ旋转: 帧=%llu w=%d h=%d dw=%d dh=%d pa=%d pb=%d pc=%d pd=%d ox=%d oy=%d 强制=%d",
                             (unsigned long long)frameCount, w, h, dw, dh, pa, pb, pc2, pd, ox, oy, s_objRotForce ? 1 : 0); }
                    int cx = ox + w / 2, cy = oy + h / 2;
                    int bx0 = cx - dw / 2, by0 = cy - dh / 2;
                    int ry0 = by0 > yA ? by0 : yA;
                    int ry1 = (by0 + dh) < yB ? (by0 + dh) : yB;
                    for (int py = ry0; py < ry1; py++) {
                        if (py < 0 || py >= 192) continue;
                        if (latchOn || perLine) {   // 逐行 OBJ 使能
                            const u8* lgr = LG(py);
                            if (!((((u32)lgr[0] | ((u32)lgr[1] << 8) | ((u32)lgr[2] << 16) | ((u32)lgr[3] << 24)) >> 12) & 1)) continue;
                        }
                        int dy = py - cy;
                        u16* orow = out + py * 256;
                        for (int px = bx0; px < bx0 + dw; px++) {
                            if (px < 0 || px >= 256) continue;
                            int dx = px - cx;
                            int tx = ((pa * dx + pb * dy) >> 8) + w / 2;
                            int ty2 = ((pc2 * dx + pd * dy) >> 8) + h / 2;
                            if ((unsigned)tx >= (unsigned)w || (unsigned)ty2 >= (unsigned)h) continue;
                            u32 ta = obase + (u32)tnum * tunit + (u32)((ty2 >> 3) * tpr + (tx >> 3)) * tsz;
                            int idx;
                            if (d256) {
                                idx = VramByte(ta + (ty2 & 7) * 8 + (tx & 7));
                            } else {
                                u8 by = VramByte(ta + (ty2 & 7) * 4 + ((tx & 7) >> 1));
                                idx = ((tx & 7) & 1) ? (by >> 4) : (by & 0xF);
                                if (idx) idx += palno * 16;
                            }
                            if (!idx) continue;
                            u32 pi = (u32)py * 256 + px;
                            if (useWin && !(s_wmask[pi] & 0x10)) continue;
                            if (needUnder) { utag[pi] = tag[pi]; under[pi] = orow[px]; }
                            tag[pi] = 4;
                            // ★ 第 94 轮：256 色 OBJ 在扩展调色板模式下按 bank=palno 取扩展条目
                            orow[px] = d256 && (dcnt & (1u << 31))
                                ? objPalette.Color(palno, idx) : palC[256 + idx];
                            g_rotPix++;
                        }
                    }
                    continue;
                }
                // ★ 第 54 轮：OBJ 马赛克 + R1834 水平裁剪与图块物理页缓存（每 8 像素仅查表一次，100% 逐位等价）
                // ★ 第 56 轮：只遍历落在 [yA,yB) 内的行（逐行渲染时每精灵至多 1 行）
                int pyLo2 = (yA > oy) ? (yA - oy) : 0;
                int pyHi2 = (yB < oy + h) ? (yB - oy) : h;
                if (pyLo2 < 0) pyLo2 = 0; if (pyHi2 > h) pyHi2 = h;
                int pxLo2 = (ox < 0) ? -ox : 0;
                int pxHi2 = (ox + w > 256) ? (256 - ox) : w;
                if (pyLo2 >= pyHi2 || pxLo2 >= pxHi2) continue;
                const u32 objTileBase = obase + (u32)tnum * tunit;
                for (int py = pyLo2; py < pyHi2; py++) {
                    int yy = oy + py; if (yy < 0 || yy >= 192) continue;
                    // ★ 第 55 轮：逐行 OBJ 使能（DISPCNT 位12）与逐行 OBJ 马赛克尺寸
                    int mOH2 = mosOH, mOV2 = mosOV;
                    if (latchOn && !mosForced) {
                        const u8* lg = LR[yy];
                        if (!(((((u32)lg[0] | ((u32)lg[1] << 8) | ((u32)lg[2] << 16) | ((u32)lg[3] << 24)) >> 12) & 1))) continue;
                        u16 lm = (u16)(lg[0x4C] | (lg[0x4D] << 8));
                        mOH2 = ((lm >> 8) & 0xF) + 1; mOV2 = ((lm >> 12) & 0xF) + 1;
                    }
                    bool objMos = mosAny && (mosAllEn || ((a0 >> 12) & 1)) && (mOH2 > 1 || mOV2 > 1);
                    int py0 = objMos ? (py - py % mOV2) : py;
                    int sy = vf ? (h - 1 - py0) : py0;
                    const int fyy = sy & 7;
                    const u32 tileRowOff = (u32)((sy >> 3) * tpr) * (u32)tsz;
                    u16* orow = out + yy * 256;
                    u8* tagRowO = tag + (u32)yy * 256u;
                    u32 lastTa = 0xFFFFFFFFu;
                    int taPhys = -1;
                    // R1857: 常规非马赛克/非窗口/非 Alpha OBJ 快路径（逐像素 100% 等价）
                    if (__builtin_expect(!hd && !objMos && !useWin && !needUnder, 1)) {
                        const bool useObjExt = d256 && ((dcnt & (1u << 31)) != 0);
                        const u16* objPalSub = palC + 256 + (d256 ? 0 : (palno << 4));
                        const u8* objExtBank0 = (useObjExt && objPalette.count == 1)
                            ? (objPalette.banks[0] + (u32)palno * 512u) : nullptr;
                        for (int px = pxLo2; px < pxHi2; px++) {
                            const int xx = ox + px;
                            const int sx = hf ? (w - 1 - px) : px;
                            const int fxx = sx & 7;
                            const u32 ta = objTileBase + tileRowOff + (u32)(sx >> 3) * (u32)tsz;
                            if (ta != lastTa) {
                                lastTa = ta;
                                taPhys = (((ta & 0x3FFFu) + (u32)tsz) <= 0x4000u) ? VramMapAddrFast(ta) : -1;
                            }
                            if (d256) {
                                const u8 idx = (taPhys >= 0) ? vram[(u32)taPhys + (u32)(fyy * 8 + fxx)]
                                                             : VramByte(ta + (u32)(fyy * 8 + fxx));
                                if (idx) {
                                    tagRowO[xx] = objTag;
                                    if (useObjExt) {
                                        if (objExtBank0) {
                                            const u8* ep = objExtBank0 + (u32)idx * 2u;
                                            orow[xx] = g_bgr555Lut[(u16)(ep[0] | (ep[1] << 8)) & 0x7FFFu];
                                        } else {
                                            orow[xx] = objPalette.Color(palno, idx);
                                        }
                                    } else {
                                        orow[xx] = objPalSub[idx];
                                    }
                                    g_normPix++;
                                }
                            } else {
                                const u8 by = (taPhys >= 0) ? vram[(u32)taPhys + (u32)(fyy * 4 + (fxx >> 1))]
                                                            : VramByte(ta + (u32)(fyy * 4 + (fxx >> 1)));
                                const u8 idx = (fxx & 1) ? (by >> 4) : (by & 0xF);
                                if (idx) {
                                    tagRowO[xx] = objTag;
                                    orow[xx] = objPalSub[idx];
                                    g_normPix++;
                                }
                            }
                        }
                        continue;
                    }
                    uint64_t objHdKey = 0;
                    const bool useObjExt = d256 && ((dcnt & (1u << 31)) != 0);
                    for (int px = pxLo2; px < pxHi2; px++) {
                        int px0 = objMos ? (px - px % mOH2) : px;
                        int xx = ox + px;
                        int sx = hf ? (w - 1 - px0) : px0;
                        int fxx = sx & 7;
                        u32 ta = objTileBase + tileRowOff + (u32)(sx >> 3) * (u32)tsz;
                        if (ta != lastTa) {
                            lastTa = ta;
                            taPhys = (((ta & 0x3FFFu) + (u32)tsz) <= 0x4000u) ? VramMapAddr(ta) : -1;
                            if (hd) {
                                objHdKey = 0;
                                if (!objMos && taPhys >= 0 && (size_t)taPhys + (size_t)tsz <= sizeof(vram)) {
                                    const uint64_t cacheTag = (uint64_t)(u32)taPhys
                                        | ((uint64_t)(palno & 15) << 20)
                                        | ((uint64_t)(d256 ? 1u : 0u) << 27)
                                        | ((uint64_t)(useObjExt ? 1u : 0u) << 28)
                                        | ((uint64_t)(engB ? 1u : 0u) << 29)
                                        | ((uint64_t)(objTag & 7u) << 30)
                                        | (1ull << 33);
                                    if (!ndshd::LookupCached(cacheTag, objHdKey)) {
                                        const u8* tile = vram + taPhys;
                                        if (!useObjExt) {
                                            const u16* colors = palC + 256 + (d256 ? 0 : (palno << 4));
                                            objHdKey = ndshd::IdentifyObj(tile, colors, d256, engB, objTag);
                                        } else if (objPalette.count) {
                                            u16 colors[256] = {};
                                            for (int j = 0; j < 64; ++j) {
                                                const u8 ci = tile[j];
                                                if (ci) colors[ci] = objPalette.Color(palno, ci);
                                            }
                                            objHdKey = ndshd::IdentifyObj(tile, colors, true, engB, objTag);
                                        }
                                        ndshd::StoreCached(cacheTag, objHdKey);
                                    }
                                }
                            }
                        }
                        int idx;
                        if (d256) {
                            idx = (taPhys >= 0) ? vram[(u32)taPhys + (u32)(fyy * 8 + fxx)]
                                                : VramByte(ta + fyy * 8 + fxx);
                        } else {
                            u8 by = (taPhys >= 0) ? vram[(u32)taPhys + (u32)(fyy * 4 + (fxx >> 1))]
                                                  : VramByte(ta + fyy * 4 + (fxx >> 1));
                            idx = (fxx & 1) ? (by >> 4) : (by & 0xF);
                            if (idx) idx += palno * 16;
                        }
                        if (idx) {
                            u32 pi = (u32)yy * 256 + xx;
                            // ★ 第 54 轮：窗口 —— OBJ 层在此像素被关闭 ⇒ 不绘制（保持下层/底色）
                            if (useWin && !(s_wmask[pi] & 0x10)) continue;
                            if (needUnder) { utag[pi] = tag[pi]; under[pi] = orow[xx]; }
                            tag[pi] = objTag;
                            // ★ 第 94 轮：256 色 OBJ 在扩展调色板模式下按 bank=palno 取扩展条目
                            orow[xx] = useObjExt
                                ? objPalette.Color(palno, idx) : palC[256 + idx];
                            if (hd) {
                                const u16 subTile = (u16)((tnum + (sy >> 3) * tpr + (sx >> 3)) & 0x3FF);
                                const u16 objEntry = (u16)(subTile | (hf ? 0x400u : 0u) | (vf ? 0x800u : 0u) | ((palno & 0xFu) << 12));
                                hd[pi] = {objHdKey, orow[xx], objEntry, objTag, (u8)(fyy * 8 + fxx),
                                          (u8)(d256 ? 8 : 4), (u8)engB};
                            }
                            g_normPix++;
                        }
                    }
                }
            }
        }
        // R1513: HMDS_PIXDBG=x,y —— 每画完一层打印该像素颜色
        {
            static const char* pixDbg = getenv("HMDS_PIXDBG");
            static int pdx = -2, pdy = -2, pdi = 0;
            if (pixDbg && *pixDbg && !engB) {
                if (!pdi) { pdi = 1; sscanf(pixDbg, "%d,%d", &pdx, &pdy); }
                if (pdx >= 0 && pdx < 256 && pdy >= 0 && pdy < 192 && yA <= pdy && pdy < yB) {
                    LOGI("[PIXDBG] after item %d (%s%d): (%d,%d)=0x%04X",
                         it, it < 4 ? "BG" : "OBJ", it < 4 ? it : it - 4,
                         pdx, pdy, out[(size_t)pdy * 256 + pdx]);
                }
            }
        }
    }

    // ---- 第 53 轮新增：色彩特效（BLDCNT / BLDALPHA / BLDY）----
    // ⚠️ 顺序：必须在 MASTER_BRIGHT **之前**（GBATEK：先做 BLDCNT 的"第一目标 vs 第二目标"特效，
    //   再由 MASTER_BRIGHT 做整屏亮度）。本作实测只触发 mode2(变亮)/mode3(变暗)；
    //   mode1(alpha 混合) 因"第一目标为空"而结构性 no-op，半透明 OBJ(mode=1) 本作 0 个 —— 但均按规范实现。
    {
        // 诊断开关（默认关闭，勿删）：HMDS_NOBLD=1 ⇒ 跳过色彩特效，用于同一份二进制做 A/B 对照
        static const char* noBld = getenv("HMDS_NOBLD");
        if (efActive && !(noBld && *noBld)) {
            int nchg = 0;
            static const char* bldDbg = getenv("HMDS_BLD_DBG");   // 诊断（默认关闭）：打印命中数与 tag 分布
            // ★ 第 55 轮：参数（mode/1st/2nd/EV）**逐行取**（H M D S_NOLATCH=1 或 HMDS_BLD_FORCE 时退回帧级值）
            for (int y = yA; y < yB; y++) {
                int lmode = efMode, lev_y = evy, leva2 = eva, levb2 = evb;
                u32 lbt1 = bt1, lbt2 = bt2;
                if ((latchOn || perLine) && !bldForced) {
                    const u8* lg = LG(y);
                    u16 lc = (u16)(lg[0x50] | (lg[0x51] << 8));
                    u16 la = (u16)(lg[0x52] | (lg[0x53] << 8));
                    u16 ly = (u16)(lg[0x54] | (lg[0x55] << 8));
                    lmode = (lc >> 6) & 3; lbt1 = lc & 0x3F; lbt2 = (u32)(lc >> 8) & 0x3F;
                    leva2 = la & 0x1F; if (leva2 > 16) leva2 = 16;
                    levb2 = (la >> 8) & 0x1F; if (levb2 > 16) levb2 = 16;
                    lev_y = ly & 0x1F; if (lev_y > 16) lev_y = 16;
                }
                if (!lmode) continue;
                if ((lmode == 2 || lmode == 3) && !lev_y) continue;   // 变亮/变暗的 EV=0 ⇒ 无作用
                for (int x = 0; x < 256; x++) {
                    int i = y * 256 + x;
                    int tg = tag[i];
                    if (tg == 7) continue;                          // 位图 OBJ：不受色彩特效影响
                    // ★ 第 54 轮：窗口 —— 该像素的"色彩特效使能"被窗口关闭（WININ/WINOUT 位5/位13）
                    if (useWin && !(s_wmask[i] & 0x20)) continue;
                    bool isT1 = (tg == 6) ? true                    // 半透明 OBJ：恒为第一目标（GBATEK）
                                          : (bool)((lbt1 >> tg) & 1); // 0..3=BG0..3、4=OBJ、5=backdrop
                    if (!isT1) continue;
                    u16 c = out[i];
                    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
                    if (lmode == 2) {           // 变亮 → 白
                        r += (31 - r) * lev_y / 16;
                        g += (63 - g) * lev_y / 16;
                        b += (31 - b) * lev_y / 16;
                    } else if (lmode == 3) {    // 变暗 → 黑
                        r -= r * lev_y / 16;
                        g -= g * lev_y / 16;
                        b -= b * lev_y / 16;
                    } else {                    // lmode == 1：alpha 混合 = (第一目标×EVA + 第二目标×EVB)/16
                        // R1859: GBATEK 规范——引擎 A 的 3D 图层(BG0)使用自身 5 位硬件 Alpha（已在图层合成阶段混合），
                        // 绝不使用 2D BLDALPHA(EVA/EVB)，否则如《符文工房 3》设 BLDCNT=0x3F41/BLDALPHA=0 时整块 3D 人物会被乘 0 变黑！
                        if (!engB && tg == 0 && nds3d::HasFrame()) {
                            const u8* lg3 = (latchOn || perLine) ? LG(y) : reg;
                            if (lg3[0] & 8u) continue;
                        }
                        int ut = utag[i];
                        if (!((lbt2 >> ut) & 1)) continue;      // 下层不在第二目标集合 ⇒ 不混合（依 GBATEK）
                        u16 u2 = under[i];
                        int sr = (u2 >> 11) & 31, sg = (u2 >> 5) & 63, sb = u2 & 31;
                        r = (r * leva2 + sr * levb2) / 16;
                        g = (g * leva2 + sg * levb2) / 16;
                        b = (b * leva2 + sb * levb2) / 16;
                    }
                    if (r > 31) r = 31; if (r < 0) r = 0;
                    if (g > 63) g = 63; if (g < 0) g = 0;
                    if (b > 31) b = 31; if (b < 0) b = 0;
                    u16 nv = (u16)((r << 11) | (g << 5) | b);
                    if (hd) hd[i].key = 0;  // preserve hardware effects, including equal-colour blends
                    if (nv != c) nchg++;
                    out[i] = nv;
                }
            }
            int hist[8] = {0, 0, 0, 0, 0, 0, 0, 0};
            if (bldDbg && *bldDbg) {
                for (int i = 0; i < 256 * 192; i++) hist[tag[i]]++;
                LOGI("色彩特效应用: eng=%s mode=%d EV=%d 命中并改变=%d ; tag 分布 BG0..3=%d/%d/%d/%d OBJ=%d backdrop=%d 半透OBJ=%d 位图OBJ=%d",
                     engB ? "B" : "A", efMode, evy, nchg,
                     hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6], hist[7]);
            }
            (void)hist;
        }
    }

    // ---- 第 33 轮新增：主亮度 MASTER_BRIGHT（引擎 A=0x0400006C / 引擎 B=0x0400106C）----
    // 依据：本作在开场过渡里确实使用它（--watch 实测 0x0213F8D8 帧 9/33-36 写 0x8010→0x8002、
    //   0x0213F8CC 帧 103-161 写 0x4010→…、0x0213F8BC 帧 164 写 0 ⇒ 分别是"从黑淡入""从白淡入"）。
    //   位域（GBATEK）：bit0-4 = EV(0..16)，bit14-15 = 模式(0=关 / 1=变亮→白 / 2=变暗→黑 / 3=保留)。
    //   此前完全未实现 ⇒ 淡入淡出不可见；实现后 `--shot` 在淡入帧能正确看到黑屏/白屏过渡。
    //   ⚠️ 注意 `out[]` 已是 **RGB565**（Pal2RGB565），R/B 为 5 位、G 为 6 位，按各自量程缩放。
    {
        // ★ 第 39 轮调试：HMDS_NOFADE=1 ⇒ 跳过 MASTER_BRIGHT（用于"看清被淡入淡出遮蔽的画面"）
        static const char* noFade = getenv("HMDS_NOFADE");
                u16 mb = (u16)(reg[0x06C] | (reg[0x06D] << 8));
        int mbMode = (mb >> 14) & 3, mbEv = mb & 0x1F;
        if (mbEv > 16) mbEv = 16;
        if (noFade && *noFade) { mbMode = 0; }
        // ★ 第 55 轮：MASTER_BRIGHT 也**逐行取**（锁存）；任一行有效即进入（HMDS_NOLATCH=1 时退回帧级值）
        bool mbAny = (mbMode && mbEv);
        if (latchOn && !(noFade && *noFade)) {
            mbAny = false;
            for (int y = yA; y < yB; y++) {
                u16 ly = (u16)(LR[y][0x6C] | (LR[y][0x6D] << 8));
                if (((ly >> 14) & 3) && (ly & 0x1F)) { mbAny = true; break; }
            }
        }
        if (mbAny) {
            for (int y = yA; y < yB; y++) {
                int l_mode = mbMode, l_ev = mbEv;
                if ((latchOn || perLine) && !(noFade && *noFade)) {
                    const u8* q = LG(y);
                    u16 ly = (u16)(q[0x6C] | (q[0x6D] << 8));
                    l_mode = (ly >> 14) & 3; l_ev = ly & 0x1F; if (l_ev > 16) l_ev = 16;
                }
                if (!l_mode || !l_ev) continue;
                if (hd) for (int x = 0; x < 256; ++x) hd[y * 256 + x].key = 0;
                for (int x = 0; x < 256; x++) {
                    int i = y * 256 + x;
                    u16 c = out[i];
                    int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
                    if (l_mode == 1) {   // 变亮 → 白
                        r += (31 - r) * l_ev / 16;
                        g += (63 - g) * l_ev / 16;
                        b += (31 - b) * l_ev / 16;
                    } else if (l_mode == 2) {   // 变暗 → 黑
                        r -= r * l_ev / 16;
                        g -= g * l_ev / 16;
                        b -= b * l_ev / 16;
                    }
                    out[i] = (u16)((r << 11) | (g << 5) | b);
                }
            }
        }
    }
    if (hd) ndshd::Finish(hd, tag, out, yA, yB);
    // R1862: 2x/3x 高分 3D 模式在引擎 A 末行记录 2D 底层色与最终层归属（1x 零开销）
    if (!engB && yB == 192 && NdsGet3DScale() > 1 && nds3d::HasFrame()) {
        const u16 mbA = (u16)(reg[0x06C] | (reg[0x06D] << 8));
        nds3d::Record2dMask(s_bg0Under2d, tag, mbA);
    }
    // ★ 第 102 轮诊断（HMDS_PIXDBG=1）：村民像素归属探针——tag: 0..3=BG0..3、4=OBJ、6=半透明OBJ、7=位图OBJ
    {
        static const char* pixDbgEv = getenv("HMDS_PIXDBG");
        if (pixDbgEv && *pixDbgEv && (int)frameCount >= 1700 && !engB && yA == 155) {
            static int pixDbgN = 0;
            if (pixDbgN < 6) {
                pixDbgN++;
                int pi2 = 155 * 256 + 16;
                LOGI("PIXDBG 帧=%llu 行=%d (16,155) tag=%d out=%04X", (unsigned long long)frameCount, yA, tag[pi2], out[pi2]);
            }
        }
    }
}

// ★ 第 56 轮：渲染**一条可见行**（两引擎各一次）——由 RunFrame 在扫描线推进时调用，
//   此时寄存器与显存内容都恰好是"该行当时"的状态（真·扫描线渲染）。
static double g_renderClk = 0;      // ★ 第 56 轮：渲染累计时钟（诊断）
static long   g_renderCalls = 0;
void NDS::RenderLineAll(int y)
{
    if (__builtin_expect(g_ndsInterpEnabled, 0)) {
        if (y == 0) {
            std::memcpy(g_ndsLine0Io[0], io, 0x4C);
            std::memcpy(g_ndsLine0Io[1], ioB, 0x4C);
            g_ndsCurRasterSplit[0] = false;
            g_ndsCurRasterSplit[1] = false;
        } else if (y == 64 || y == 128 || y == 191) {
            if (std::memcmp(g_ndsLine0Io[0], io, 0x4C) != 0) g_ndsCurRasterSplit[0] = true;
            if (std::memcmp(g_ndsLine0Io[1], ioB, 0x4C) != 0) g_ndsCurRasterSplit[1] = true;
        }
    }
    static const char* rdbgEv = getenv("HMDS_RENDER_DBG");
    const bool profRender = (rdbgEv && *rdbgEv);
    const clock_t t0 = profRender ? clock() : (clock_t)0;
    // ★ R1852 修正：显示路由跟随 ARM9 POWCNT1(0x04000304) bit15（GBATEK：0=引擎A→下屏、1=引擎A→上屏）。
    //   本作标题页写 0x04000304=0x0203（bit15=0 ⇒ 引擎A 菜单在下屏），进入女神对话与起名界面写 0x8203（bit15=1 ⇒ 引擎B 触屏键盘在下屏）。
    bool aToTop = ((io[0x304] | (io[0x305] << 8)) >> 15) & 1;
    RenderEngine(aToTop ? screenTop : screenBot, false, y, y + 1);
    RenderEngine(aToTop ? screenBot : screenTop, true,  y, y + 1);
    if (__builtin_expect(profRender, 0)) g_renderClk += (double)(clock() - t0);
    g_renderCalls += 2;
    lineRendered = y;
    static const char* dbg = getenv("HMDS_DRAW_DBG");
    if (dbg && *dbg && (y == 0 || y == 100 || y == 50)) {
        u16 back = Pal2RGB565((u16)(pal[0] | (pal[1] << 8)));
        int na = 0, nb = 0;
        for (int x = 0; x < 256; x++) { if (screenTop[(u32)y * 256 + x] != back) na++; }
        u16 backB = Pal2RGB565((u16)(pal[0x400] | (pal[0x401] << 8)));
        for (int x = 0; x < 256; x++) { if (screenBot[(u32)y * 256 + x] != backB) nb++; }
        LOGI("逐行渲染 帧=%llu 行=%d 引擎A非底色像素=%d 引擎B非底色像素=%d DISPCNT_A=%08X DISPCNT_B=%08X",
             (unsigned long long)frameCount, y, na, nb,
             (u32)io[0] | ((u32)io[1] << 8) | ((u32)io[2] << 16) | ((u32)io[3] << 24),
             (u32)ioB[0] | ((u32)ioB[1] << 8) | ((u32)ioB[2] << 16) | ((u32)ioB[3] << 24));
    }
}

void NDS::RenderScreens(u16* top, u16* bottom)
{
    if (RenderPerLine()) {
        static const char* rdbg = getenv("HMDS_RENDER_DBG");
        if (rdbg && *rdbg)
            LOGI("渲染统计: 逐扫描线渲染 调用=%ld 累计CPU时间=%.3f s | OBJ 旋转像素=%ld 普通像素=%ld | BG仿射像素=%ld",
                 g_renderCalls, g_renderClk / CLOCKS_PER_SEC, g_rotPix, g_normPix, g_affPix);
        // 逐扫描线模式：整帧内容已在 RunFrame 内逐行写入 screenTop/screenBot；
        // 只有当本帧一行都没渲染过（例如刚复位）时才整帧补渲染一次。
        if (lineRendered < 0) {
            RenderEngine(screenTop, false);
            RenderEngine(screenBot, true);
        }
        memcpy(top, screenTop, sizeof(screenTop));
        memcpy(bottom, screenBot, sizeof(screenBot));
        return;
    }
    RenderEngine(top, false);      // 帧末整体渲染（HMDS_NOLATCH=1）
    RenderEngine(bottom, true);
}

// ============================================================================
// R1857: 1x 原速 120Hz 硬件 2D PPU 子帧运动插值（文件静态态，零新增 struct NDS 字段）
//   原理：在行 192（VBlank 中断写下一帧寄存器之前）捕获严格对齐的显示态 Frame(N-1) / Frame(N)，
//   静止优先锁定（杜绝 OAM 槽位重排导致相邻村民互跳重影），对真实移动（2..8px）精灵与卷轴
//   计算严格单调中点并临时光栅化，随后无痕恢复实时寄存器。
// ============================================================================
namespace {

static inline int WrapScrollDelta(int prev, int curr, int period)
{
    int d = (curr - prev) & (period - 1);
    if (d >= (period >> 1)) d -= period;
    return d;
}

static inline int DecodeNdsOam(const u8* s, int& ox, int& oy, int& shape, int& sz,
                               int& d256, int& palno, int& tile, int& omode)
{
    const u16 a0 = (u16)(s[0] | (s[1] << 8));
    const u16 a1 = (u16)(s[2] | (s[3] << 8));
    const u16 a2 = (u16)(s[4] | (s[5] << 8));
    if ((a0 & 0x0300u) == 0x0200u) return 0;   // disabled
    if (a0 & 0x0100u) return 0;                // affine sprite
    omode = (int)((a0 >> 10) & 3u);
    if (omode == 2) return 0;                  // OBJ window
    shape = (int)((a0 >> 14) & 3u);
    if (shape == 3) return 0;
    sz = (int)((a1 >> 14) & 3u);
    d256 = (int)((a0 >> 13) & 1u);
    oy = (int)(a0 & 0xFFu);
    ox = (int)(a1 & 0x1FFu);
    tile = (int)(a2 & 0x3FFu);
    palno = (int)((a2 >> 12) & 0xFu);
    return 1;
}

}  // namespace

void NdsSetInterpEnabled(bool on)
{
    if (!on) {
        g_ndsDispPrev.valid = false;
        g_ndsDispCur.valid = false;
    }
    g_ndsInterpEnabled = on;
}

void NdsResetInterpState()
{
    g_ndsDispPrev.valid = false;
    g_ndsDispCur.valid = false;
    g_ndsCurRasterSplit[0] = false;
    g_ndsCurRasterSplit[1] = false;
}

int NdsRenderInterpHalfFrame(NDS& s, uint16_t* outTop, uint16_t* outBot)
{
    if (!outTop || !outBot || !g_ndsDispPrev.valid || !g_ndsDispCur.valid) return 0;
    if (g_ndsDispCur.frameCount != g_ndsDispPrev.frameCount + 1) return 0;
    if (((g_ndsDispCur.powcnt1 ^ g_ndsDispPrev.powcnt1) & 0x8000u) != 0u) return 0;

    u8 midIo[2][0x70];
    u8 midOam[2][0x400];
    bool engPpuMoved[2] = { false, false };
    bool engSub1Px[2] = { false, false };

    for (int eng = 0; eng < 2; ++eng) {
        const u8* prevReg = g_ndsDispPrev.io[eng];
        const u8* currReg = g_ndsDispCur.io[eng];
        const u8* prevOam = g_ndsDispPrev.oam + eng * 0x400;
        const u8* currOam = g_ndsDispCur.oam + eng * 0x400;
        std::memcpy(midIo[eng], currReg, 0x70);
        std::memcpy(midOam[eng], currOam, 0x400);

        if (g_ndsDispPrev.rasterSplit[eng] || g_ndsDispCur.rasterSplit[eng]) continue;
        const u32 prevDcnt = (u32)prevReg[0] | ((u32)prevReg[1] << 8) | ((u32)prevReg[2] << 16) | ((u32)prevReg[3] << 24);
        const u32 currDcnt = (u32)currReg[0] | ((u32)currReg[1] << 8) | ((u32)currReg[2] << 16) | ((u32)currReg[3] << 24);
        if ((prevDcnt & 0x80u) || (currDcnt & 0x80u)) continue;
        if (eng == 0 && (((currDcnt >> 16) & 3u) == 2u || ((prevDcnt >> 16) & 3u) == 2u)) continue;
        if ((prevDcnt & 7u) != (currDcnt & 7u)) continue;
        if (((prevDcnt ^ currDcnt) & 0x1F00u) != 0u) continue;

        const int bgMode = (int)(currDcnt & 7u);
        for (int b = 0; b < 4; ++b) {
            if (!((currDcnt >> (8 + b)) & 1u)) continue;
            const bool isAffOrExt = (bgMode == 1 && b == 2) || (bgMode == 2 && b >= 2) ||
                                    (bgMode == 3 && b == 3) || (bgMode == 4 && b >= 2) ||
                                    (bgMode == 5 && b >= 2);
            if (isAffOrExt) continue;
            const u16 prevCnt = (u16)(prevReg[0x08 + b * 2] | (prevReg[0x09 + b * 2] << 8));
            const u16 currCnt = (u16)(currReg[0x08 + b * 2] | (currReg[0x09 + b * 2] << 8));
            if (prevCnt != currCnt) continue;
            const int sz = (currCnt >> 14) & 3;
            const int mw = 256 << (sz & 1);
            const int mh = 256 << (sz >> 1);
            const int px = (int)(prevReg[0x10 + b * 4] | ((prevReg[0x11 + b * 4] & 1u) << 8));
            const int py = (int)(prevReg[0x12 + b * 4] | ((prevReg[0x13 + b * 4] & 1u) << 8));
            const int cx = (int)(currReg[0x10 + b * 4] | ((currReg[0x11 + b * 4] & 1u) << 8));
            const int cy = (int)(currReg[0x12 + b * 4] | ((currReg[0x13 + b * 4] & 1u) << 8));
            const int dx = WrapScrollDelta(px, cx, mw);
            const int dy = WrapScrollDelta(py, cy, mh);
            const int adx = dx < 0 ? -dx : dx;
            const int ady = dy < 0 ? -dy : dy;
            if (adx <= 12 && ady <= 12) {
                if (adx >= 2 || ady >= 2) {
                    const int mx = (px + (dx / 2)) & 0x1FF;
                    const int my = (py + (dy / 2)) & 0x1FF;
                    midIo[eng][0x10 + b * 4] = (u8)(mx & 0xFF);
                    midIo[eng][0x11 + b * 4] = (u8)((mx >> 8) & 1);
                    midIo[eng][0x12 + b * 4] = (u8)(my & 0xFF);
                    midIo[eng][0x13 + b * 4] = (u8)((my >> 8) & 1);
                    engPpuMoved[eng] = true;
                } else if (adx == 1 || ady == 1) {
                    engSub1Px[eng] = true;
                }
            }
        }

        if (currDcnt & 0x1000u) {
            bool prevUsed[128] = {};
            bool currLocked[128] = {};
            int pOx[128], pOy[128], pSh[128], pSz[128], pD256[128], pPal[128], pTile[128], pOm[128], pValid[128];
            int cOx[128], cOy[128], cSh[128], cSz[128], cD256[128], cPal[128], cTile[128], cOm[128], cValid[128];
            for (int j = 0; j < 128; ++j) {
                pValid[j] = DecodeNdsOam(prevOam + j * 8, pOx[j], pOy[j], pSh[j], pSz[j],
                                         pD256[j], pPal[j], pTile[j], pOm[j]);
                cValid[j] = DecodeNdsOam(currOam + j * 8, cOx[j], cOy[j], cSh[j], cSz[j],
                                         cD256[j], cPal[j], cTile[j], cOm[j]);
            }
            // Pass 0: 静止优先锁定（距离 <= 1px 的同属性精灵直接认领，100% 杜绝 OAM 移位后相邻静止角色互跳虚影）
            for (int i = 0; i < 128; ++i) {
                if (!cValid[i]) continue;
                int bestJ = -1;
                int bestScore = 9999;
                for (int j = 0; j < 128; ++j) {
                    if (!pValid[j] || prevUsed[j]) continue;
                    if (pSh[j] != cSh[i] || pSz[j] != cSz[i] || pD256[j] != cD256[i] ||
                        pOm[j] != cOm[i] || pPal[j] != cPal[i]) continue;
                    const int dx = WrapScrollDelta(pOx[j], cOx[i], 512);
                    const int dy = WrapScrollDelta(pOy[j], cOy[i], 256);
                    const int adx = dx < 0 ? -dx : dx;
                    const int ady = dy < 0 ? -dy : dy;
                    if (adx <= 1 && ady <= 1) {
                        const int score = (adx + ady) * 16 + (pTile[j] == cTile[i] ? 0 : 4) + (j == i ? 0 : 1);
                        if (score < bestScore) { bestScore = score; bestJ = j; }
                    }
                }
                if (bestJ >= 0) {
                    prevUsed[bestJ] = true;
                    currLocked[i] = true;
                    if (pOx[bestJ] != cOx[i] || pOy[bestJ] != cOy[i]) engSub1Px[eng] = true;
                }
            }
            // Pass 1: 严格运动匹配（仅未锁定精灵，最大步长 <= 8px，且要求同图块或同槽动画邻近图块）
            for (int i = 0; i < 128; ++i) {
                if (!cValid[i] || currLocked[i]) continue;
                int bestJ = -1;
                int bestDist = 9999;
                for (int j = 0; j < 128; ++j) {
                    if (!pValid[j] || prevUsed[j]) continue;
                    if (pSh[j] != cSh[i] || pSz[j] != cSz[i] || pD256[j] != cD256[i] ||
                        pOm[j] != cOm[i] || pPal[j] != cPal[i]) continue;
                    const int dt = cTile[i] - pTile[j];
                    const bool tileOk = (dt == 0) || (j == i && dt >= -4 && dt <= 4);
                    if (!tileOk) continue;
                    const int dx = WrapScrollDelta(pOx[j], cOx[i], 512);
                    const int dy = WrapScrollDelta(pOy[j], cOy[i], 256);
                    const int adx = dx < 0 ? -dx : dx;
                    const int ady = dy < 0 ? -dy : dy;
                    if (adx <= 8 && ady <= 8 && (adx >= 2 || ady >= 2)) {
                        const int dist = adx + ady;
                        if (dist < bestDist) { bestDist = dist; bestJ = j; }
                    }
                }
                if (bestJ >= 0) {
                    prevUsed[bestJ] = true;
                    currLocked[i] = true;
                    const int dx = WrapScrollDelta(pOx[bestJ], cOx[i], 512);
                    const int dy = WrapScrollDelta(pOy[bestJ], cOy[i], 256);
                    const int mx = (pOx[bestJ] + (dx / 2)) & 0x1FF;
                    const int my = (pOy[bestJ] + (dy / 2)) & 0xFF;
                    midOam[eng][i * 8 + 0] = (u8)my;
                    midOam[eng][i * 8 + 2] = (u8)(mx & 0xFF);
                    midOam[eng][i * 8 + 3] = (u8)((midOam[eng][i * 8 + 3] & 0xFEu) | ((mx >> 8) & 1u));
                    engPpuMoved[eng] = true;
                }
            }
        }

        // MASTER_BRIGHT (0x6C) 淡入淡出中点
        const u16 prevMb = (u16)(prevReg[0x6C] | (prevReg[0x6D] << 8));
        const u16 currMb = (u16)(currReg[0x6C] | (currReg[0x6D] << 8));
        if (((prevMb >> 14) & 3u) == ((currMb >> 14) & 3u) && (((currMb >> 14) & 3u) == 1u || ((currMb >> 14) & 3u) == 2u)) {
            int pe = prevMb & 0x1F; if (pe > 16) pe = 16;
            int ce = currMb & 0x1F; if (ce > 16) ce = 16;
            const int de = ce - pe;
            if (de >= 2 || de <= -2) {
                const u16 mmb = (u16)((currMb & 0xFFE0u) | (u16)((pe + ce) >> 1));
                midIo[eng][0x6C] = (u8)(mmb & 0xFFu);
                midIo[eng][0x6D] = (u8)(mmb >> 8);
                engPpuMoved[eng] = true;
            }
        }
    }

    if (!engPpuMoved[0] && !engPpuMoved[1]) {
        return (engSub1Px[0] || engSub1Px[1]) ? 2 : 0;
    }

    const bool aToTop = ((g_ndsDispCur.powcnt1 >> 15) & 1u) != 0u;
    for (int eng = 0; eng < 2; ++eng) {
        uint16_t* dst = (eng == 0) ? (aToTop ? outTop : outBot)
                                   : (aToTop ? outBot : outTop);
        const uint16_t* liveScr = (eng == 0) ? (aToTop ? s.screenTop : s.screenBot)
                                             : (aToTop ? s.screenBot : s.screenTop);
        if (!engPpuMoved[eng]) {
            std::memcpy(dst, liveScr, 256u * 192u * sizeof(uint16_t));
            continue;
        }
        u8* liveReg = (eng == 0) ? s.io : s.ioB;
        u8* liveOam = s.oam + eng * 0x400;
        u8* livePal = s.pal + eng * 0x400;
        u8 savedReg[0x70];
        u8 savedOam[0x400];
        u8 savedPal[0x400];
        std::memcpy(savedReg, liveReg, 0x70);
        std::memcpy(savedOam, liveOam, 0x400);
        std::memcpy(savedPal, livePal, 0x400);
        std::memcpy(liveReg, midIo[eng], 0x70);
        std::memcpy(liveOam, midOam[eng], 0x400);
        std::memcpy(livePal, g_ndsDispCur.pal + eng * 0x400, 0x400);
        s.oamBuckGen[eng] = ~0ULL;
        s.RenderEngine(dst, eng == 1, 0, 192);
        std::memcpy(liveReg, savedReg, 0x70);
        std::memcpy(liveOam, savedOam, 0x400);
        std::memcpy(livePal, savedPal, 0x400);
        s.oamBuckGen[eng] = ~0ULL;
    }
    return 1;
}
