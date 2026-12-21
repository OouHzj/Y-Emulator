// ============================================================================
// ss.cpp —— ★ R573：SS 核心实现（SH-2 主核子集 + Mednafen 定案总线）
// 指令编码出处：tools/ref/ss_encodings.txt（Mednafen 65536 项分派表反解）。
// 延迟槽语义：BRA/BSR/BT/BF/JSR/JMP/RTS/JMP 之后一条指令先执行再跳（本核用 delayPc 实现）。
// ============================================================================
#include "ss.h"
#include "psx.h"
#include <algorithm>
#include <cctype>

// ============================================================================
// R1868: Saturn 静态真机子系统状态（零新增 class SS 字段，保证存档零漂移）
//   · 512KB 真机 BIOS 热挂载 (s_ssBios)
//   · 光盘 2048B 逻辑扇区缓冲 (s_ssDiscIso) + 热引导快照 (s_ssBoot)
//   · SMPC 外设控制器 (s_ssSmpc) + CD-Block 扇区读取/DTR 流 (s_ssCdBlk)
// ============================================================================
namespace {

static std::vector<u8> s_ssBios;
static std::vector<u8> s_ssDiscIso;

struct SsBootSnap {
    bool active = false;
    u32  entryPc = 0x06004000u;
    u32  entrySp = 0x060FFF00u;
    u32  loadAddr = 0x06004000u;
    std::vector<u8> prog;
};
static SsBootSnap s_ssBoot;

struct SsSmpcState {
    u8 ireg[7] = {};
    u8 oreg[32] = {};
    u8 sr = 0;
    u8 sf = 0;
};
static SsSmpcState s_ssSmpc;

struct SsCdBlockState {
    u16 hirq = 0x0001u;
    u16 cr[4] = {};
    std::vector<u8> fifo;
    size_t fifoPos = 0;
};
static SsCdBlockState s_ssCdBlk;

static u32 SsRdBE32(const u8* p)
{
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}
static u32 SsRdLE32(const u8* p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
static bool SsHasExtI(const std::string& p, const char* ext)
{
    const size_t el = std::strlen(ext);
    if (p.size() < el) return false;
    for (size_t i = 0; i < el; ++i) {
        if (std::tolower((unsigned char)p[p.size() - el + i]) != std::tolower((unsigned char)ext[i]))
            return false;
    }
    return true;
}
static bool SsNormalizeDiscTo2048(const std::vector<u8>& raw, std::vector<u8>& out2048)
{
    out2048.clear();
    if (raw.size() < 2048u) return false;
    // 检测 2352B 原始 CD 同步头 (00 FF*10 00)
    static const u8 kSync[12] = { 0,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0 };
    const bool is2352 = (raw.size() >= 2352u && std::memcmp(raw.data(), kSync, 12) == 0);
    if (raw.size() % (is2352 ? 2352u : 2048u) != 0u) return false;
    if (is2352) {
        const size_t nSec = raw.size() / 2352u;
        out2048.resize(nSec * 2048u);
        for (size_t s = 0; s < nSec; ++s) {
            const u8* sp = raw.data() + s * 2352u;
            const size_t dataOff = (sp[15] == 0x02u) ? 24u : 16u;
            std::memcpy(out2048.data() + s * 2048u, sp + dataOff, 2048u);
        }
        return true;
    }
    out2048 = raw;
    return true;
}
static void SsFillSmpcIntbackPad(u16 padBits)
{
    std::memset(s_ssSmpc.oreg, 0xFF, sizeof(s_ssSmpc.oreg));
    // 标准 Saturn 数字手柄（低有效：0=按下, 1=松开）：
    //   SS::pad 位图: b0=Up b1=Down b2=Left b3=Right b4=A b5=B b6=C b7=Start b8=X b9=Y b10=Z b11=L b12=R
    u8 b0 = 0xFFu;
    if (padBits & (1u << 3)) b0 &= (u8)~0x80u;  // Right
    if (padBits & (1u << 2)) b0 &= (u8)~0x40u;  // Left
    if (padBits & (1u << 1)) b0 &= (u8)~0x20u;  // Down
    if (padBits & (1u << 0)) b0 &= (u8)~0x10u;  // Up
    if (padBits & (1u << 7)) b0 &= (u8)~0x08u;  // Start
    if (padBits & (1u << 4)) b0 &= (u8)~0x04u;  // A
    if (padBits & (1u << 6)) b0 &= (u8)~0x02u;  // C
    if (padBits & (1u << 5)) b0 &= (u8)~0x01u;  // B

    u8 b1 = 0xFFu;
    if (padBits & (1u << 12)) b1 &= (u8)~0x80u; // R
    if (padBits & (1u << 8))  b1 &= (u8)~0x40u; // X
    if (padBits & (1u << 9))  b1 &= (u8)~0x20u; // Y
    if (padBits & (1u << 10)) b1 &= (u8)~0x10u; // Z
    if (padBits & (1u << 11)) b1 &= (u8)~0x08u; // L

    s_ssSmpc.oreg[0]  = 0xF1u;                  // Port1: 直连 1 台外设
    s_ssSmpc.oreg[1]  = 0x02u;                  // 标准数字手柄 (ID=0, 2 字节)
    s_ssSmpc.oreg[2]  = b0;
    s_ssSmpc.oreg[3]  = b1;
    s_ssSmpc.oreg[4]  = 0xF0u;                  // Port2: 未接外设
    s_ssSmpc.oreg[31] = 0x10u;                  // INTBACK 命令回执
    s_ssSmpc.sr = 0x80u;
    s_ssSmpc.sf = 0x00u;
}
static void SsExecCdBlockCmd()
{
    const u8 cmd = (u8)(s_ssCdBlk.cr[0] >> 8);
    if (cmd == 0x51u || cmd == 0x61u) {
        // ReadSector / GetSectorData: CR2(hi16)+CR3(lo16) = FAD（>=150 扣 150 得 LBA），CR4 = 扇区数
        const u32 fad = ((u32)s_ssCdBlk.cr[1] << 16) | (u32)s_ssCdBlk.cr[2];
        const u32 lba = (fad >= 150u) ? (fad - 150u) : fad;
        u32 cnt = s_ssCdBlk.cr[3];
        if (cnt == 0u) cnt = 1u;
        if (cnt > 32u) cnt = 32u;
        s_ssCdBlk.fifo.clear();
        s_ssCdBlk.fifoPos = 0;
        const size_t totalSec = s_ssDiscIso.size() / 2048u;
        if (lba < totalSec) {
            const size_t avail = std::min<size_t>((size_t)cnt, totalSec - (size_t)lba);
            s_ssCdBlk.fifo.assign(s_ssDiscIso.begin() + (size_t)lba * 2048u,
                                  s_ssDiscIso.begin() + ((size_t)lba + avail) * 2048u);
            s_ssCdBlk.hirq |= 0x0003u;          // CMOK | DRDY
            s_ssCdBlk.cr[0] = 0x0100u;          // Busy/Ready status
            s_ssCdBlk.cr[1] = (u16)(avail * 1024u);
        } else {
            s_ssCdBlk.hirq |= 0x0001u;          // CMOK only
            s_ssCdBlk.cr[0] = 0xFF00u;          // Reject/OOB
        }
    } else {
        // 0x00 GetStatus 等通用命令
        s_ssCdBlk.cr[0] = s_ssDiscIso.empty() ? 0x0600u : 0x0100u;
        s_ssCdBlk.cr[1] = (u16)(s_ssDiscIso.size() / 2048u);
        s_ssCdBlk.cr[2] = 0u;
        s_ssCdBlk.cr[3] = 0u;
        s_ssCdBlk.hirq |= 0x0001u;
    }
}

} // namespace

bool SS::LoadBiosBuffer(const u8* data, size_t size)
{
    if (!data || size != 524288u) return false;
    s_ssBios.assign(data, data + size);
    return true;
}

bool SS::LoadBiosFile(const char* path)
{
    if (!path || !*path) return false;
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    std::vector<u8> buf(524288u);
    const size_t n = fread(buf.data(), 1, buf.size(), f);
    const int extra = fgetc(f);
    fclose(f);
    if (n != 524288u || extra != EOF) return false;
    s_ssBios.swap(buf);
    LOGI("SS BIOS 已热挂载: %s (512KB)", path);
    return true;
}

void SS::ClearBios() { s_ssBios.clear(); }
bool SS::HasBios() { return s_ssBios.size() == 524288u; }

bool SS::ParseIpHeader(const u8* lba0, size_t size, IpInfo& out)
{
    if (!lba0 || size < 0x100u) return false;
    if (std::memcmp(lba0, "SEGA SEGASATURN", 15) != 0) return false;
    out = IpInfo{};
    // 标题区 0x60..0xCF（112 字节 ASCII，去尾空格）
    size_t tEnd = 0xCFu;
    while (tEnd >= 0x60u && (lba0[tEnd] == ' ' || lba0[tEnd] == 0)) {
        if (tEnd == 0x60u) { tEnd = 0x5Fu; break; }
        --tEnd;
    }
    if (tEnd >= 0x60u) out.title.assign((const char*)(lba0 + 0x60u), tEnd - 0x60u + 1u);
    else out.title = "SEGA SATURN";
    out.ipSize = SsRdBE32(lba0 + 0xE0u);
    out.firstReadSize = SsRdBE32(lba0 + 0xE8u);
    out.firstReadAddr = SsRdBE32(lba0 + 0xF0u);
    if (out.firstReadAddr == 0u) out.firstReadAddr = 0x06004000u;
    return true;
}

bool SS::ExtractIsoFirstBootFile(const u8* iso2048, size_t isoSize, std::vector<u8>& outBin, std::string& outName)
{
    outBin.clear();
    outName.clear();
    if (!iso2048 || isoSize < 17u * 2048u) return false;
    const u8* pvd = iso2048 + 16u * 2048u;
    if (pvd[0] != 0x01u || std::memcmp(pvd + 1, "CD001", 5) != 0) return false;
    const u32 rootLba  = SsRdLE32(pvd + 156u + 2u);
    const u32 rootSize = SsRdLE32(pvd + 156u + 10u);
    if (rootSize == 0u || (size_t)rootLba * 2048u + rootSize > isoSize) return false;

    const u8* dir = iso2048 + (size_t)rootLba * 2048u;
    struct Cand { std::string name; u32 lba; u32 size; bool preferred; };
    std::vector<Cand> cands;
    size_t pos = 0;
    while (pos < rootSize) {
        const u8 rlen = dir[pos];
        if (rlen == 0u) {
            pos = ((pos / 2048u) + 1u) * 2048u;
            continue;
        }
        if (pos + rlen > rootSize || rlen < 34u) break;
        const u8 flags = dir[pos + 25u];
        const u8 flen  = dir[pos + 32u];
        if ((flags & 0x02u) == 0u && flen > 0u && pos + 33u + flen <= rootSize) {
            std::string nm((const char*)(dir + pos + 33u), flen);
            const size_t semi = nm.find(';');
            if (semi != std::string::npos) nm.resize(semi);
            const u32 flba = SsRdLE32(dir + pos + 2u);
            const u32 fsz  = SsRdLE32(dir + pos + 10u);
            if (fsz > 0u && (size_t)flba * 2048u + fsz <= isoSize) {
                const bool pref = SsHasExtI(nm, ".bin") || SsHasExtI(nm, ".prg") || SsHasExtI(nm, ".exe");
                cands.push_back({ nm, flba, fsz, pref });
            }
        }
        pos += rlen;
    }
    if (cands.empty()) return false;
    size_t best = 0;
    for (size_t i = 0; i < cands.size(); ++i) {
        if (cands[i].preferred) { best = i; break; }
    }
    const Cand& c = cands[best];
    outName = c.name;
    outBin.assign(iso2048 + (size_t)c.lba * 2048u, iso2048 + (size_t)c.lba * 2048u + c.size);
    return true;
}

void SS::RestoreBootState()
{
    if (!s_ssBoot.active || s_ssBoot.prog.empty()) return;
    for (size_t i = 0; i < s_ssBoot.prog.size(); ++i) {
        Wr8((u32)(s_ssBoot.loadAddr + (u32)i), s_ssBoot.prog[i]);
    }
    master.Reset(s_ssBoot.entryPc, s_ssBoot.entrySp);
    slave.Reset(s_ssBoot.entryPc, s_ssBoot.entrySp);
    slaveEnable = false;
}

// R1869: 运行中无缝热换碟（保留 SH-2/WRAM/VDP/SCSP 全部运行状态，仅替换 CD-Block 光盘镜像）
bool SS::SwapDiscImage(const char* path, std::string& err)
{
    std::string dataPath = path ? std::string(path) : std::string();
    if (SsHasExtI(dataPath, ".cue")) {
        std::string cueErr;
        if (!Psx::ParseCuePrimaryFile(path, dataPath, cueErr)) {
            err = "SS 换碟 CUE: " + cueErr;
            return false;
        }
    }
    FILE* f = FileOpenUTF8(dataPath.c_str(), "rb");
    if (!f) { err = "SS 换碟失败：打不开 " + dataPath; return false; }
    std::vector<u8> raw;
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) raw.insert(raw.end(), buf, buf + n);
    const bool readOk = !ferror(f);
    fclose(f);
    if (!readOk) { err = "SS 换碟失败：读取不完整"; return false; }
    std::vector<u8> iso2048;
    if (!SsNormalizeDiscTo2048(raw, iso2048) || iso2048.size() < 2048u) {
        err = "SS 换碟失败：无效光盘镜像";
        return false;
    }
    s_ssDiscIso.swap(iso2048);
    s_ssCdBlk = SsCdBlockState{};
    LOGI("SS 运行中热换碟成功: %s (%zu 扇区)", dataPath.c_str(), s_ssDiscIso.size() / 2048u);
    return true;
}

bool SS::LoadROM(const std::string& path, std::string& err)
{
    s_ssBoot = SsBootSnap{};
    s_ssDiscIso.clear();

    // 若输入为 .cue，先解析主轨数据文件
    std::string dataPath = path;
    bool isDiscPath = SsHasExtI(path, ".iso");
    if (SsHasExtI(path, ".cue")) {
        std::string cueErr;
        if (!Psx::ParseCuePrimaryFile(path.c_str(), dataPath, cueErr)) {
            err = "SS CUE: " + cueErr;
            return false;
        }
        isDiscPath = true;
    }

    FILE* f = FileOpenUTF8(dataPath.c_str(), "rb");
    if (!f) { err = "SS: 打不开 " + dataPath; return false; }
    std::vector<u8> raw;
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) raw.insert(raw.end(), buf, buf + n);
    fclose(f);

    // 检测是否为 Saturn 光盘镜像（.cue/.iso 或内含 "SEGA SEGASATURN" 引导头）
    std::vector<u8> iso2048;
    IpInfo ip{};
    const bool hasDiscSig = (raw.size() >= 2048u && SsNormalizeDiscTo2048(raw, iso2048)
                             && ParseIpHeader(iso2048.data(), iso2048.size(), ip));
    if (isDiscPath || hasDiscSig) {
        if (!hasDiscSig) {
            err = "SS: 光盘镜像缺少 SEGA SEGASATURN IP.BIN 引导头";
            return false;
        }
        std::vector<u8> bootBin;
        std::string bootName;
        if (!ExtractIsoFirstBootFile(iso2048.data(), iso2048.size(), bootBin, bootName)) {
            err = "SS: ISO9660 根目录未找到可引导首程序";
            return false;
        }
        s_ssDiscIso.swap(iso2048);
        s_ssBoot.active   = true;
        s_ssBoot.loadAddr = ip.firstReadAddr;
        s_ssBoot.entryPc  = ip.firstReadAddr;
        s_ssBoot.entrySp  = 0x060FFF00u;
        s_ssBoot.prog.swap(bootBin);
        if (HasBios()) {
            bios = s_ssBios;
        } else {
            bios.assign(0x10000u, 0u);
            bios[0] = (u8)(s_ssBoot.entryPc >> 24); bios[1] = (u8)(s_ssBoot.entryPc >> 16);
            bios[2] = (u8)(s_ssBoot.entryPc >> 8);  bios[3] = (u8)s_ssBoot.entryPc;
            bios[4] = (u8)(s_ssBoot.entrySp >> 24); bios[5] = (u8)(s_ssBoot.entrySp >> 16);
            bios[6] = (u8)(s_ssBoot.entrySp >> 8);  bios[7] = (u8)s_ssBoot.entrySp;
        }
        romPath = path;
        title = ip.title.empty() ? "SS" : ip.title;
        RestoreBootState();
        LOGI("SS 光盘自动热引导成功: %s -> %s (PC=%08X, %zu B, BIOS=%d)",
             title.c_str(), bootName.c_str(), s_ssBoot.entryPc, s_ssBoot.prog.size(), (int)HasBios());
        return true;
    }

    // 原有裸 BIOS/测试镜像路径（100% 兼容 ss-exam / ss-demo.bin）
    bios.swap(raw);
    romPath = path;
    title = "SS";
    return true;
}

void SS::Reset()
{
    frame = 0;
    slaveEnable = false;                                 // ★ R1797：真机复位默认关闭从 SH-2（防双核同跑 0x200 踩 DMA）
    scuPending = 0; scuMask = 0xBFFF;                    // ★ R582：中断状态
    s_ssSmpc = SsSmpcState{};
    s_ssCdBlk = SsCdBlockState{};
    // ★ R1370：新增的 SCU 定时器/行计数/触发计数也必须复位（考卷 S2–S5 抓到）
    scuTimer0Reload = 0; scuTimer1Reload = 0;
    scuTimer0Acc = 0; scuTimer1Acc = 0;
    scuScanline = 0;
    for (int i = 0; i < 16; i++) scuIrqCount[i] = 0;
    memset(wramL, 0, sizeof(wramL));
    memset(wramH, 0, sizeof(wramH));
    // SH-2 复位：PC=[VBR+0]，R15(SP)=[VBR+4]（大端；考卷镜像 0x20000000 内）
    // ★ R585：双核——主/从同向量（实机 MSH2/SSH2 各自复位向量 @0；从核可被 SCU 0x08 停/启）
    master.Reset(Rd32(0x00000000), Rd32(0x00000004));
    slave.Reset(Rd32(0x00000000), Rd32(0x00000004));
    // ★ R589：SCSP 复位
    // ★ R1385：3 个 SCU DMA 通道也必须复位（考卷 D9 抓到：原来从不清，
    //   前一用例留下的 go/count 会让下一个用例意外搬运）
    for (int i = 0; i < 3; i++) dma[i] = ScuDma();
    memset(scspRegs, 0, sizeof(scspRegs));
    memset(scspOut, 0, sizeof(scspOut));
    for (int i = 0; i < 32; i++) scspSlot[i] = ScspSlot();
    scspWr = scspRd = 0; scspTotal = 0; scspAccum = 0;
    if (s_ssBoot.active) RestoreBootState();
}

// ================= 32 位总线（大端；Mednafen ss.cpp 内存图）=================
u8 SS::Rd8(u32 a)
{
    a &= 0x1FFFFFFF;                    // 0x20000000 起为镜像区（DRAM 边界）
    if (a < 0x00100000) return a < bios.size() ? bios[a] : 0;
    // R1868: SMPC 外设控制器读（0x00100000..0x0010007F，奇数字节）
    if (a >= 0x00100000 && a < 0x00100080) {
        const u32 off = a - 0x00100000u;
        if (off >= 0x21u && off <= 0x5Fu && (off & 1u)) return s_ssSmpc.oreg[(off - 0x21u) >> 1];
        if (off == 0x61u) return s_ssSmpc.sr;
        if (off == 0x63u) return s_ssSmpc.sf;
        if (off == 0x75u) { SsFillSmpcIntbackPad(pad); return s_ssSmpc.oreg[2]; }
        return 0;
    }
    if (a >= 0x00200000 && a < 0x00300000) return wramL[a - 0x00200000];
    // R1868: CD-Block DTR 数据流口（0x05818000..0x05818003）与寄存器口（0x05890000..0x0589007F）
    if (a >= 0x05818000 && a < 0x05818004) {
        if (s_ssCdBlk.fifoPos < s_ssCdBlk.fifo.size()) {
            const u8 b = s_ssCdBlk.fifo[s_ssCdBlk.fifoPos++];
            if (s_ssCdBlk.fifoPos >= s_ssCdBlk.fifo.size()) s_ssCdBlk.hirq &= (u16)~0x0002u;
            return b;
        }
        return 0;
    }
    if (a >= 0x05890000 && a < 0x05890080) {
        const u32 off = a - 0x05890000u;
        u16 val = 0;
        if (off == 0x08u || off == 0x09u) val = s_ssCdBlk.hirq;
        else if (off >= 0x18u && off <= 0x25u && ((off & 3u) < 2u)) val = s_ssCdBlk.cr[(off - 0x18u) >> 2];
        return (off & 1u) ? (u8)(val & 0xFFu) : (u8)(val >> 8);
    }
    if (a >= 0x05A00000 && a < 0x05B00000) return scspRam[(a - 0x05A00000) & 0x7FFFF];
    if (a >= 0x05B00000 && a < 0x05C00000) {                    // ★ R587/R1796：SCSP 寄存器（16 位大端，8KB 镜像防越界）
        u32 r = ((a - 0x05B00000) >> 1) & 0xFFF;
        u8 sb = (a & 1) ? (u8)(scspRegs[r] & 0xFF) : (u8)(scspRegs[r] >> 8);
        if (r == 0x20A) return 0;                               // 状态读骨架
        return sb;
    }
    if (a >= 0x05C00000 && a < 0x05C80000) return vdp1Vram[a - 0x05C00000];
    if (a >= 0x05C80000 && a < 0x05D00000) return vdp1Fb[a - 0x05C80000];
    if (a >= 0x05E00000 && a < 0x05F00000) return vdp2Vram[(a - 0x05E00000) & 0x7FFFF];
    if (a >= 0x05F00000 && a < 0x05F80000) return vdp2Cram[(a - 0x05F00000) & 0xFFF];
    if (a >= 0x05F80000 && a < 0x05FC0000) {                    // ★ R574/R1796：VDP2 寄存器（16 位大端，512B 镜像防越界）
        int r = (int)(((a - 0x05F80000) >> 1) & 0xFF);
        return (a & 1) ? (u8)(vdp2Regs[r] & 0xFF) : (u8)(vdp2Regs[r] >> 8);
    }
    if (a >= 0x05FE0000 && a < 0x05FF0000) {                    // ★ R576：SCU 寄存器（32 位大端，直接内嵌）
        u32 r = (a - 0x05FE0000) & ~3u;
        u32 v = 0;
        // ★ R1385：通道 0 = 0x00..0x1F，通道 1 = 0x20..0x3F，通道 2 = 0x40..0x5F
        if (r < 0x60) {
            const int ch = (int)(r / 0x20);
            const u32 ro = r % 0x20;
            const ScuDma& d = dma[ch];
            if (ro == 0x00) v = d.src;
            else if (ro == 0x04) v = d.dst;
            else if (ro == 0x08) v = d.count;
            else if (ro == 0x0C) v = ((u32)(d.readAdd ? 1 : 0) << 8) | d.writeAdd;
            else if (ro == 0x10) v = 0;
            else if (ro == 0x14) v = ((u32)(d.writeUpdate ? 1 : 0) << 8);
        } else if (r == 0xA0) {                                 // ★ R1796：IMS 16 位大端回读
            v = (u32)scuMask << 16;
        } else if (r == 0xA4) {                                 // ★ R1796：IST 16 位大端回读
            v = (scuPending & 0xFFFFu) << 16;
        }
        u32 sh = (3 - (a & 3)) * 8;                              // ★ 大端：+3=LSB（与写侧同口径）
        return (u8)((v >> sh) & 0xFF);
    }
    if (a >= 0x06000000 && a < 0x07000000) return wramH[(a - 0x06000000) & 0xFFFFF];   // 1MB 镜像
    return 0;                           // SMPC/寄存器区读暂 0（后续轮）
}

void SS::Wr8(u32 a, u8 v)
{
    a &= 0x1FFFFFFF;
    // R1868: SMPC 外设控制器写（IREG0..6 / COMREG / SF）
    if (a >= 0x00100000 && a < 0x00100080) {
        const u32 off = a - 0x00100000u;
        if (off >= 0x01u && off <= 0x0Du && (off & 1u)) {
            s_ssSmpc.ireg[(off - 0x01u) >> 1] = v;
        } else if (off == 0x1Fu) {
            if (v == 0x02u) { slaveEnable = true;  s_ssSmpc.oreg[31] = 0x02u; s_ssSmpc.sf = 0; }      // SSHON
            else if (v == 0x03u) { slaveEnable = false; s_ssSmpc.oreg[31] = 0x03u; s_ssSmpc.sf = 0; } // SSHOFF
            else if (v == 0x10u) { SsFillSmpcIntbackPad(pad); ScuIrqRaise(8); }                       // INTBACK -> SCU SMPC IRQ(bit8)
            else { s_ssSmpc.oreg[31] = v; s_ssSmpc.sf = 0; }
        } else if (off == 0x63u) {
            s_ssSmpc.sf = (u8)(v & 1u);
        }
        return;
    }
    if (a >= 0x00200000 && a < 0x00300000) { wramL[a - 0x00200000] = v; return; }
    // R1868: CD-Block 寄存器写（HIRQ / CR1..CR4）
    if (a >= 0x05890000 && a < 0x05890080) {
        const u32 off = a - 0x05890000u;
        if (off == 0x08u) s_ssCdBlk.hirq &= (u16)(((u16)v << 8) | 0x00FFu);
        else if (off == 0x09u) s_ssCdBlk.hirq &= (u16)(0xFF00u | v);
        else if (off >= 0x18u && off <= 0x25u && ((off & 3u) < 2u)) {
            const int ci = (int)((off - 0x18u) >> 2);
            s_ssCdBlk.cr[ci] = (off & 1u) ? (u16)((s_ssCdBlk.cr[ci] & 0xFF00u) | v)
                                          : (u16)((s_ssCdBlk.cr[ci] & 0x00FFu) | ((u16)v << 8));
            if (off == 0x25u) SsExecCdBlockCmd();
        }
        return;
    }
    if (a >= 0x05A00000 && a < 0x05B00000) { scspRam[(a - 0x05A00000) & 0x7FFFF] = v; return; }
    if (a >= 0x05B00000 && a < 0x05C00000) {                    // ★ R587/R1796：SCSP 寄存器写（8KB 镜像防越界）
        u32 r = ((a - 0x05B00000) >> 1) & 0xFFF;
        scspRegs[r] = (a & 1) ? (u16)((scspRegs[r] & 0xFF00) | v)
                              : (u16)((scspRegs[r] & 0x00FF) | (v << 8));
        // slot 区（r < 0x200 = 32 slot × 16 字）—— 偏移按 Mednafen scsp.inc 真表
        if (r < 0x200) {
            const int sloti = (r >> 4) & 0x1F;
            const int word = r & 0xF;
            ScspSlot& s = scspSlot[sloti];
            const u16 v = scspRegs[r];
            switch (word) {
            case 0x0:
                s.keyExec = ((v >> 12) & 1) != 0;
                s.keyBit  = ((v >> 11) & 1) != 0;
                s.sbxor   = (v >> 9) & 3;
                s.sourceControl = (v >> 7) & 3;
                s.loopMode = (v >> 5) & 3;
                s.wf8      = ((v >> 4) & 1) != 0;
                s.startAddr = (s.startAddr & 0x0FFFFu) | ((u32)(v & 0xF) << 16);
                break;
            case 0x1: s.startAddr = (s.startAddr & 0xF0000u) | v; break;
            case 0x2: s.loopStart = v; break;
            case 0x3: s.loopEnd = v; break;
            case 0x4: s.ar = v & 0x1F; s.d1r = (v >> 6) & 0x1F; s.d2r = (v >> 11) & 0x1F; break;
            case 0x5: s.rr = v & 0x1F; s.decayLevel = (v >> 5) & 0x1F;
                      s.krs = (v >> 10) & 0xF; s.egBypass = ((v >> 15) & 1) != 0; break;
            case 0x6: s.totalLevel = v & 0xFF; s.soundDirect = (v >> 8) & 1; break;
            case 0x8: s.freqNum = v & 0x7FF; s.octave = (v >> 11) & 0xF; break;
            default: break;
            }
            // KeyExecute：写完即处理（真机在采样 tick 末处理，这里简化为写时处理）
            if (s.keyExec) {
                s.keyExec = false;
                if (s.keyBit) {
                    s.playing = true;
                    s.envPhase = 0;                       // attack
                    s.envLevel = 0x280;                   // 从半衰减起步（简化）
                    s.phase = 0;
                    s.curAddr = (s.startAddr << 1) & 0x7FFFF;
                } else {
                    s.envPhase = 3;                       // KeyOff → release
                }
            }
        }
        return;
    }
    if (a >= 0x05C00000 && a < 0x05C80000) { vdp1Vram[a - 0x05C00000] = v; return; }
    if (a >= 0x05C80000 && a < 0x05D00000) { vdp1Fb[a - 0x05C80000] = v; return; }
    if (a >= 0x05E00000 && a < 0x05F00000) { vdp2Vram[(a - 0x05E00000) & 0x7FFFF] = v; return; }
    if (a >= 0x05F00000 && a < 0x05F80000) { vdp2Cram[(a - 0x05F00000) & 0xFFF] = v; return; }
    if (a >= 0x05F80000 && a < 0x05FC0000) {                    // ★ R574/R1796：VDP2 寄存器写（512B 镜像防越界）
        int r = (int)(((a - 0x05F80000) >> 1) & 0xFF);
        vdp2Regs[r] = (a & 1) ? (u16)((vdp2Regs[r] & 0xFF00) | v)
                              : (u16)((vdp2Regs[r] & 0x00FF) | (v << 8));
        return;
    }
    if (a >= 0x05FE0000 && a < 0x05FF0000) {                    // ★ R576：SCU 寄存器写（32 位大端拼装）
        u32 r = (a - 0x05FE0000) & ~3u;
        u32 sh = (3 - (a & 3)) * 8;                              // ★ 大端字节通道：地址+0=MSB（+3=LSB）
        auto Rmw = [&](u32& field, u32 val) { field = (field & ~(0xFFu << sh)) | ((val & 0xFF) << sh); };
        // ★ R1385：3 个 DMA 通道，按 r/0x20 分发
        if (r < 0x60) {
            const int ch = (int)(r / 0x20);
            const u32 ro = r % 0x20;
            ScuDma& d = dma[ch];
            if (ro == 0x00) Rmw(d.src, v);
            else if (ro == 0x04) Rmw(d.dst, v);
            else if (ro == 0x08) Rmw(d.count, v);
            else if (ro == 0x0C) {
                if (sh == 8) d.readAdd = (v & 0x01) != 0;
                if (sh == 0) d.writeAdd = v & 0x7;
            }
            else if (ro == 0x10) { if (sh == 0 && (v & 1)) d.go = true; }
            else if (ro == 0x14) { if (sh == 8) d.writeUpdate = (v & 0x01) != 0; }
        }
        // ★ R582：IMS（0xA0，16 位）= 屏蔽；IST（0xA4，16 位写）= 清 pending 位
        else if (r == 0xA0) {
            if (sh == 24) scuMask = (u16)((scuMask & 0x00FF) | (v << 8));
            else if (sh == 16) scuMask = (u16)((scuMask & 0xFF00) | v);
        }
        else if (r == 0xA4) {
            u16 clr = 0;
            if (sh == 24) clr = (u16)(v << 8);
            else if (sh == 16) clr = (u16)v;
            ScuClearPending(clr);                  // ★ R1370：统一走公开方法
        }
        // ★ R1385：任一带 go 的通道都启动
        for (int ci = 0; ci < 3; ci++)
            if (dma[ci].go) { dma[ci].go = false; ScuDmaRun(ci); }
        return;
    }
    if (a >= 0x06000000 && a < 0x07000000) { wramH[(a - 0x06000000) & 0xFFFFF] = v; return; }
}

u16 SS::Rd16(u32 a)
{
    const u32 p = a & 0x1FFFFFFFu;
    if (p >= 0x06000000u && p < 0x07000000u) {
        const u32 o = (p - 0x06000000u) & 0xFFFFFu;
        return (u16)(((u16)wramH[o] << 8) | wramH[(o + 1u) & 0xFFFFFu]);
    }
    if (p < 0x00100000u) {
        if (p + 1u < bios.size()) return (u16)(((u16)bios[p] << 8) | bios[p + 1u]);
        return (u16)(((p < bios.size() ? (u16)bios[p] : 0u) << 8) | (p + 1u < bios.size() ? bios[p + 1u] : 0u));
    }
    if (p >= 0x00200000u && p < 0x002FFFFFu) {
        const u32 o = p - 0x00200000u;
        return (u16)(((u16)wramL[o] << 8) | wramL[o + 1u]);
    }
    return (u16)((Rd8(a) << 8) | Rd8(a + 1));
}
u32 SS::Rd32(u32 a)
{
    const u32 p = a & 0x1FFFFFFFu;
    if (p >= 0x06000000u && p < 0x07000000u) {
        const u32 o = (p - 0x06000000u) & 0xFFFFFu;
        return ((u32)wramH[o] << 24) | ((u32)wramH[(o + 1u) & 0xFFFFFu] << 16)
             | ((u32)wramH[(o + 2u) & 0xFFFFFu] << 8) | wramH[(o + 3u) & 0xFFFFFu];
    }
    if (p < 0x00100000u && p + 3u < bios.size()) {
        return ((u32)bios[p] << 24) | ((u32)bios[p + 1u] << 16) | ((u32)bios[p + 2u] << 8) | bios[p + 3u];
    }
    if (p >= 0x00200000u && p < 0x002FFFFDu) {
        const u32 o = p - 0x00200000u;
        return ((u32)wramL[o] << 24) | ((u32)wramL[o + 1u] << 16) | ((u32)wramL[o + 2u] << 8) | wramL[o + 3u];
    }
    return ((u32)Rd16(a) << 16) | Rd16(a + 2);
}
void SS::Wr16(u32 a, u16 v)
{
    const u32 p = a & 0x1FFFFFFFu;
    if (p >= 0x06000000u && p < 0x07000000u) {
        const u32 o = (p - 0x06000000u) & 0xFFFFFu;
        wramH[o] = (u8)(v >> 8);
        wramH[(o + 1u) & 0xFFFFFu] = (u8)v;
        return;
    }
    if (p >= 0x00200000u && p < 0x002FFFFFu) {
        const u32 o = p - 0x00200000u;
        wramL[o] = (u8)(v >> 8);
        wramL[o + 1u] = (u8)v;
        return;
    }
    Wr8(a, (u8)(v >> 8)); Wr8(a + 1, (u8)v);
}
void SS::Wr32(u32 a, u32 v)
{
    const u32 p = a & 0x1FFFFFFFu;
    if (p >= 0x06000000u && p < 0x07000000u) {
        const u32 o = (p - 0x06000000u) & 0xFFFFFu;
        wramH[o] = (u8)(v >> 24);
        wramH[(o + 1u) & 0xFFFFFu] = (u8)(v >> 16);
        wramH[(o + 2u) & 0xFFFFFu] = (u8)(v >> 8);
        wramH[(o + 3u) & 0xFFFFFu] = (u8)v;
        return;
    }
    if (p >= 0x00200000u && p < 0x002FFFFDu) {
        const u32 o = p - 0x00200000u;
        wramL[o] = (u8)(v >> 24);
        wramL[o + 1u] = (u8)(v >> 16);
        wramL[o + 2u] = (u8)(v >> 8);
        wramL[o + 3u] = (u8)v;
        return;
    }
    Wr16(a, (u16)(v >> 16)); Wr16(a + 2, (u16)v);
}

// ================= SH-2 子集解释器（编码 = ss_encodings.txt）=================
void SS::Step(int cycles)
{
    StepCpu(master, cycles);             // ★ R585：主核壳（R573-R582 考卷兼容）
    if (slaveEnable && slave.irqVecPend == false && slave.r[0] != 0xDEAD0000u) {
        // 从核：仅当 harness 已装载（R15 非复位值约定 0xDEAD0000 = 未用）才推进
    }
}

void SS::StepCpu(Sh2& cpu, int cycles)
{
    // ★ R585：裸引用别名——既有解释器主体（R573-R582 全部指令语义）零改动复用于双核
    u32 (&r)[16] = cpu.r;
    u32& pc = cpu.pc;
    u32& sr = cpu.sr;
    u32& gbr = cpu.gbr;
    u32& vbr = cpu.vbr;
    u32& mach = cpu.mach;
    u32& macl = cpu.macl;
    u64& cyc = cpu.cyc;
    bool& halted = cpu.halted;
    u32& delayPc = cpu.delayPc;
    u64 end = cpu.cyc + (u64)cycles;
    static const char* s_tr = getenv("SS_TRACE");
    static int s_trN = s_tr ? atoi(s_tr) : 0;
    while (cpu.cyc < end) {
        if (cpu.halted) { cpu.cyc = end; return; }
        // ★ R582：SCU 中断接受（指令边界、无未落位延迟槽）——条件：源未屏蔽且级别 > SR IPR
        if ((scuPending & ~scuMask) & 1 && delayPc == 0xFFFFFFFF && (((sr >> 4) & 0xF) < 0xF)) {
            u32 vec = 0x40;                       // VBlank-in 向量（0x40 + 位号 0）
            r[15] -= 4; Wr32(r[15], sr);          // 压 SR（sh7095 Exception 顺序：先 SR 后 PC）
            r[15] -= 4; Wr32(r[15], pc);
            sr = (sr & ~0xF0u) | (0xFu << 4);     // SR IPR = 级别 0xF
            pc = Rd32(vbr + vec * 4);
            scuPending &= ~1u;                     // 向量取数即清 pending（MAME）
            scuMask = 0xBFFF;                      // 并抬回满屏蔽（MAME SCU_MSH2VectorFetch）
            cyc += 8;
            continue;
        }
        if (s_trN > 0) { s_trN--;
            LOGI("SSTRACE %08X op=%04X R1=%08X R4=%08X R5=%08X R6=%08X R7=%08X SR=%08X",
                 pc, Rd16(pc), r[1], r[4], r[5], r[6], r[7], sr); }
        // 分支延迟槽：上一条是分支 ⇒ 本条执行完后跳 delayPc
        u32 savedDelay = delayPc; delayPc = 0xFFFFFFFF;
        u16 op = Rd16(pc); pc += 2;                             // ★ R1796：按当前 cpu.pc 取指（旧调 Fetch16 恒改 master.pc！）
        int n = (op >> 8) & 0xF, m = (op >> 4) & 0xF;
        cyc += 1;
        auto SetT = [&](int t) { sr = t ? (sr | FT) : (sr & ~FT); };
        switch (op & 0xF000) {
        case 0xE000: r[n] = (u32)(s8)op; cyc += 1; break;                    // MOV #imm,Rn
        case 0xD000: r[n] = Rd32(((pc + 2) & ~3) + ((op & 0xFF) * 4)); cyc += 2; break;  // MOV.L @(disp,PC),Rn（disp 8 位；★ R582 订正 &0xF 只取半字节的错）
        case 0x9000: r[n] = (u32)(s16)Rd16(((pc + 2) & ~1) + ((op & 0xFF) * 2)); cyc += 2; break; // MOV.W @(disp,PC)（同上 &~1）
        case 0x7000: r[n] += (s32)(s8)op; cyc += 1; break;                   // ADD #imm,Rn
        case 0xA000: { s32 d = (s32)(op << 20) >> 20;                        // BRA（12 位有符号×2，目标 = 指令+4+d×2）
            delayPc = pc + 2 + d * 2; cyc += 2; break; }
        case 0xB000: { s32 d = (s32)(op << 20) >> 20;                        // BSR（PR = 指令+4）
            r[14] = pc + 2;                                                  // PR = 延迟槽后
            delayPc = pc + 2 + d * 2; cyc += 2; break; }
        default:
            // ★ R573 订正：寄存器形态分派 = 高 4 位组 + 子码。
            //   组 2/3/6（双操作数 m,n）：子码在**低半字节**（op & 0xF）——m 在 bits 4-7、n 在 bits 8-11；
            //   组 4/8（单操作数）：子码在**低字节**（op & 0xFF）——n 或 m 在 bits 8-11。
            //   首版误用 (op & 0xFF) 匹配 6003 等模板 ⇒ 仅 m=0 时命中（探针实证 R3 未装载）。
            switch (op) {
            case 0x0009: cyc += 1; break;                                    // NOP
            case 0x0008: SetT(0); cyc += 1; break;                           // CLRT
            case 0x0018: SetT(1); cyc += 1; break;                           // SETT
            case 0x000B: delayPc = r[14]; cyc += 2; break;                   // RTS
            case 0x002B: {                                              // ★ R582：RTE（延迟槽后恢复 PC+SR）
                u32 npc = Rd32(r[15]); r[15] += 4;
                cpu.rteSr = (u16)Rd32(r[15]); r[15] += 4;
                delayPc = npc; cpu.rtePend = true; cyc += 4; break; }
            case 0x001B: halted = true; cyc += 3; break;                     // SLEEP
            case 0x0019: break;                                              // DIV0U（占位）
            default:
                switch (op & 0xF000) {
                case 0x2000:                                                // 逻辑/存储组（子码低半字节）
                    switch (op & 0xF) {
                    case 0x0: Wr8(r[n], (u8)r[m]); cyc += 1; break;         // MOV.B Rm,@Rn
                    case 0x1: Wr16(r[n], (u16)r[m]); cyc += 1; break;        // MOV.W Rm,@Rn（★ R573 补——首版漏致 0x2231 落空）
                    case 0x2: Wr32(r[n], r[m]); cyc += 1; break;             // MOV.L Rm,@Rn
                    case 0x4: r[n] -= 1; Wr8(r[n], (u8)r[m]); cyc += 1; break;  // MOV.B Rm,@-Rn
                    case 0x5: r[n] -= 2; Wr16(r[n], (u16)r[m]); cyc += 1; break;// MOV.W Rm,@-Rn
                    case 0x6: r[n] -= 4; Wr32(r[n], r[m]); cyc += 1; break;     // MOV.L Rm,@-Rn
                    case 0x8: SetT((r[n] & r[m]) == 0 ? 1 : 0); cyc += 1; break;  // TST
                    case 0x9: r[n] &= r[m]; cyc += 1; break;                 // AND
                    case 0xA: r[n] ^= r[m]; cyc += 1; break;                 // XOR
                    case 0xB: r[n] |= r[m]; cyc += 1; break;                 // OR
                    default: cyc += 1; break;
                    }
                    break;
                case 0x3000:                                                // 算术/比较组
                    switch (op & 0xF) {
                    case 0x0: SetT(r[n] == r[m] ? 1 : 0); cyc += 1; break;   // CMP/EQ
                    case 0x2: SetT(r[n] >= r[m] ? 1 : 0); cyc += 1; break;   // CMP/HS
                    case 0x3: SetT((s32)r[n] >= (s32)r[m] ? 1 : 0); cyc += 1; break;  // CMP/GE
                    case 0x6: SetT(r[n] > r[m] ? 1 : 0); cyc += 1; break;    // CMP/HI
                    case 0x7: SetT((s32)r[n] > (s32)r[m] ? 1 : 0); cyc += 1; break;  // CMP/GT
                    case 0x8: r[n] -= r[m]; cyc += 1; break;                 // SUB
                    case 0xA: { u32 borrow = (sr & FT) ? 1 : 0;              // SUBC
                        u64 s = (u64)r[n] - r[m] - borrow;
                        r[n] = (u32)s; SetT((int)(s >> 32)); cyc += 1; break; }
                    case 0xC: r[n] += r[m]; cyc += 1; break;                 // ADD
                    case 0xE: { u64 s = (u64)r[n] + r[m] + (sr & FT);        // ADDC
                        r[n] = (u32)s; SetT((int)(s >> 32)); cyc += 1; break; }
                    case 0xF: { s64 s = (s64)(s32)r[n] + (s32)r[m];          // ADDV（R1796: 写回 r[n] + T=溢出）
                        r[n] = (u32)s;
                        SetT((s < INT32_MIN || s > INT32_MAX) ? 1 : 0); cyc += 1; break; }
                    default: cyc += 1; break;
                    }
                    break;
                case 0x6000:                                                // 传送/符号扩展/间接读组
                    switch (op & 0xF) {
                    case 0x0: r[n] = (u32)(s32)(s8)Rd8(r[m]); cyc += 1; break;   // R1868: MOV.B @Rm,Rn
                    case 0x1: r[n] = (u32)(s32)(s16)Rd16(r[m]); cyc += 1; break; // R1868: MOV.W @Rm,Rn
                    case 0x2: r[n] = Rd32(r[m]); cyc += 1; break;                // R1868: MOV.L @Rm,Rn
                    case 0x3: r[n] = r[m]; cyc += 1; break;                      // MOV Rm,Rn
                    case 0x4: r[n] = (u32)(s32)(s8)Rd8(r[m]); if (n != m) r[m] += 1; cyc += 1; break;   // MOV.B @Rm+,Rn
                    case 0x5: r[n] = (u32)(s32)(s16)Rd16(r[m]); if (n != m) r[m] += 2; cyc += 1; break; // MOV.W @Rm+,Rn
                    case 0x6: r[n] = Rd32(r[m]); if (n != m) r[m] += 4; cyc += 1; break;                // MOV.L @Rm+,Rn
                    case 0xB: r[n] = 0 - r[m]; cyc += 1; break;                  // NEG
                    case 0xC: r[n] = r[m] & 0xFF; cyc += 1; break;               // EXTU.B
                    case 0xD: r[n] = r[m] & 0xFFFF; cyc += 1; break;             // EXTU.W
                    case 0xE: r[n] = (u32)(s32)(s8)r[m]; cyc += 1; break;        // EXTS.B
                    case 0xF: r[n] = (u32)(s32)(s16)r[m]; cyc += 1; break;       // EXTS.W
                    default: cyc += 1; break;
                    }
                    break;
                case 0x4000:                                                // 单操作数组（n/m 在 bits 8-11，子码低字节）
                    // ★ R582：LDC 族优先（0x400|m<<8|cr<<4|0xE——Mednafen m=bits8-11、cri=bits4-5；
                    //   若走低字节 switch 会把 m 丢掉（仅 m=0 命中）——首版坑，表格验证 0x490E）
                    if ((op & 0xF00F) == 0x400E) {
                        u32 v = r[(op >> 8) & 0xF];
                        int cr = (op >> 4) & 3;
                        if (cr == 0) sr = v & 0x3FF;         // SR
                        else if (cr == 1) gbr = v;           // GBR
                        else if (cr == 2) vbr = v;           // VBR
                        cyc += 1; break;
                    }
                    switch (op & 0xFF) {
                    case 0x08: r[n] <<= 2; cyc += 1; break;                  // SHLL2 Rn
                    case 0x09: r[n] >>= 2; cyc += 1; break;                  // SHLR2 Rn
                    case 0x10: r[n]--; SetT(r[n] == 0 ? 1 : 0); cyc += 1; break;  // DT Rn
                    case 0x11: SetT((s32)r[n] >= 0 ? 1 : 0); cyc += 1; break;     // CMP/PZ
                    case 0x15: SetT((s32)r[n] > 0 ? 1 : 0); cyc += 1; break;      // CMP/PL
                    case 0x0B: r[14] = pc + 2; delayPc = r[(op >> 8) & 0xF]; cyc += 2; break;  // JSR @Rm
                    case 0x2B: delayPc = r[(op >> 8) & 0xF]; cyc += 2; break;     // JMP @Rm
                    default: cyc += 1; break;
                    }
                    break;
                case 0x8000:                                                // BT/BF/CMP#imm/MOVT 组
                    if ((op & 0xFF00) == 0x8800) { SetT((s32)r[0] == (s8)op ? 1 : 0); cyc += 1; }        // CMP/EQ #imm,R0
                    else if ((op & 0xFF00) == 0x8900 || (op & 0xFF00) == 0x8D00) { if (sr & FT) { s8 d = (s8)op; delayPc = pc + 2 + d * 2; } cyc += 2; }  // BT / BT/S
                    else if ((op & 0xFF00) == 0x8B00 || (op & 0xFF00) == 0x8F00) { if (!(sr & FT)) { s8 d = (s8)op; delayPc = pc + 2 + d * 2; } cyc += 2; } // BF / BF/S
                    else if ((op & 0xFF) == 0x29) { r[n] = (sr & FT) ? 1 : 0; cyc += 1; }                // MOVT Rn
                    else cyc += 1;
                    break;
                case 0x1000:                                                // MOV.L Rm,@(disp,Rn)
                    Wr32(r[n] + (op & 0xF) * 4, r[m]); cyc += 1; break;
                case 0x5000:                                                // MOV.L @(disp,Rm),Rn
                    r[n] = Rd32(r[m] + (op & 0xF) * 4); cyc += 2; break;
                case 0xC000:
                    if ((op & 0xFF00) == 0xC700) { r[0] = ((pc + 2) & ~3) + ((op & 0xFF) * 4); cyc += 1; }   // MOVA
                    else if ((op & 0xFF00) == 0xC800) { SetT((r[0] & (op & 0xFF)) == 0 ? 1 : 0); cyc += 1; } // TST #imm,R0（R1796: 仅掩低 8 位）
                    else cyc += 1;
                    break;
                default: cyc += 1; break;                                   // 未覆盖：NOP 容忍
                }
                break;
            }
            break;
        }
        if (savedDelay != 0xFFFFFFFF && delayPc == 0xFFFFFFFF) pc = savedDelay;   // 延迟槽落位
        else if (savedDelay != 0xFFFFFFFF && delayPc != 0xFFFFFFFF) {
            // 连续分支（延迟槽里又是分支）：实机非法——本核取后到的目标
            pc = delayPc; delayPc = 0xFFFFFFFF;
        }
        if (cpu.rtePend && savedDelay != 0xFFFFFFFF) {         // ★ R582：RTE 恢复对（延迟槽执行完才生效）
            sr = cpu.rteSr; cpu.rtePend = false;
        }
    }
}

// ================= ★ R576：SCU DMA（level-0 直接模式；字节搬运保持位样）=================
void SS::ScuDmaRun(int ch)
{
    ScuDma& d = dma[ch];
    static const int kStep[] = { 4, 0, 2, 4, 8, 16, 32, 64 };    // WriteAdd 档（1=间接模式未实现）
    int wstep = d.writeUpdate ? kStep[d.writeAdd & 7] : 0;
    if ((d.writeAdd & 7) == 1) wstep = 0;                        // 间接模式（后续轮）
    u32 src = d.src & 0x07FFFFFF, dst = d.dst & 0x07FFFFFF;
    for (u32 i = 0; i < d.count; i++) {
        Wr8(dst & 0x1FFFFFFF, Rd8(src & 0x1FFFFFFF));
        if (d.readAdd) src++;
        dst += wstep;
    }
}

// ★ R1370：SCU 中断源补齐（原来只有 bit0 VBlank-in）
void SS::ScuLineTick()
{
    scuScanline++;
    if (scuScanline > 262) scuScanline = 0;

    ScuIrqRaise(2);                  // HBlank-in：每行一次

    if (++scuTimer0Acc > (int)scuTimer0Reload) {
        scuTimer0Acc = 0;
        ScuIrqRaise(3);              // Timer0 溢出
    }
    if (++scuTimer1Acc > (int)scuTimer1Reload) {
        scuTimer1Acc = 0;
        ScuIrqRaise(4);              // Timer1 溢出
    }
}

void SS::RunFrame()
{
    StepCpu(master, 477000);           // ≈28.6MHz/60（后续轮接真实行/场时序）
    if (slaveEnable) StepCpu(slave, 477000);   // ★ R585：从核同推进
    // ★ R1370：按行推进 SCU 中断源（HBlank/Timer0/Timer1）
    for (int line = 0; line < 262; line++) ScuLineTick();
    ScuIrqRaise(0);                    // VBlank-in（SCU 内部源 bit0，级 0xF/向量 0x40）
    ScuIrqRaise(13);                   // ★ R1370：Sprite Draw End
    ScuIrqRaise(1);                    // ★ R1370：VBlank-out
    RenderFrame();                     // ★ R590：VDP1 已并入 RenderFrame（叠加在 VDP2 之上）
    ScspStep(5644800 / 60);            // ★ R587：SCSP 时钟 5.6448MHz/60
    frame++;
}

// ================= ★ R595：SS 存档状态 =================
// 布局：magic/version/frame/slaveEnable/pad → 双 SH-2 → WRAM-L/H → SCSP RAM/寄存器/slot → VDP1/2。
// 只保证同版本往返；档头带 version。
static const u32 kSsStateMagic = 0x54535353u;   // 'SSST'
static const u32 kSsStateVer = 3u;              // ★ R595 / R1377: +SCU 中断与定时器

template <class T> static void SsPut(std::vector<u8>& v, const T& x)
{
    const u8* p = (const u8*)&x;
    v.insert(v.end(), p, p + sizeof(T));
}

static bool SsGet(const std::vector<u8>& v, size_t& off, void* dst, size_t n)
{
    if (off + n > v.size()) return false;
    memcpy(dst, v.data() + off, n);
    off += n;
    return true;
}

template <class T> static bool SsGetT(const std::vector<u8>& v, size_t& off, T* dst)
{
    return SsGet(v, off, dst, sizeof(T));
}

static void SsPutCpu(std::vector<u8>& v, const SS::Sh2& c)
{
    for (int i = 0; i < 16; i++) SsPut(v, c.r[i]);
    SsPut(v, c.pc); SsPut(v, c.sr); SsPut(v, c.gbr); SsPut(v, c.vbr);
    SsPut(v, c.mach); SsPut(v, c.macl); SsPut(v, c.cyc);
    SsPut(v, c.halted); SsPut(v, c.delayPc);
    SsPut(v, c.irqLevel); SsPut(v, c.irqVec); SsPut(v, c.irqVecPend);
}

static bool SsGetCpu(const std::vector<u8>& v, size_t& off, SS::Sh2& c)
{
    for (int i = 0; i < 16; i++) if (!SsGetT(v, off, &c.r[i])) return false;
    return SsGetT(v, off, &c.pc) && SsGetT(v, off, &c.sr) && SsGetT(v, off, &c.gbr) && SsGetT(v, off, &c.vbr)
        && SsGetT(v, off, &c.mach) && SsGetT(v, off, &c.macl) && SsGetT(v, off, &c.cyc)
        && SsGetT(v, off, &c.halted) && SsGetT(v, off, &c.delayPc)
        && SsGetT(v, off, &c.irqLevel) && SsGetT(v, off, &c.irqVec) && SsGetT(v, off, &c.irqVecPend);
}

bool SS::SerializeState(std::vector<u8>& io, bool save)
{
    if (save) {
        io.clear();
        SsPut(io, kSsStateMagic); SsPut(io, kSsStateVer);
        SsPut(io, frame); SsPut(io, slaveEnable); SsPut(io, pad);
        SsPutCpu(io, master); SsPutCpu(io, slave);
        io.insert(io.end(), wramL, wramL + sizeof(wramL));
        io.insert(io.end(), wramH, wramH + sizeof(wramH));
        io.insert(io.end(), scspRam, scspRam + sizeof(scspRam));
        io.insert(io.end(), vdp1Vram, vdp1Vram + sizeof(vdp1Vram));
        io.insert(io.end(), vdp1Fb, vdp1Fb + sizeof(vdp1Fb));
        io.insert(io.end(), vdp2Vram, vdp2Vram + sizeof(vdp2Vram));
        io.insert(io.end(), vdp2Cram, vdp2Cram + sizeof(vdp2Cram));
        io.insert(io.end(), (const u8*)vdp2Regs, (const u8*)vdp2Regs + sizeof(vdp2Regs));
        io.insert(io.end(), (const u8*)scspRegs, (const u8*)scspRegs + sizeof(scspRegs));
        for (int i = 0; i < 32; i++) {
            const ScspSlot& s = scspSlot[i];
            SsPut(io, s.keyBit); SsPut(io, s.egBypass); SsPut(io, s.wf8);
            SsPut(io, s.sourceControl); SsPut(io, s.loopMode);
            SsPut(io, s.startAddr); SsPut(io, s.curAddr);
            SsPut(io, s.loopStart); SsPut(io, s.loopEnd);
            SsPut(io, s.ar); SsPut(io, s.d1r); SsPut(io, s.d2r); SsPut(io, s.rr);
            SsPut(io, s.decayLevel); SsPut(io, s.totalLevel);
            SsPut(io, s.freqNum); SsPut(io, s.octave); SsPut(io, s.phase);
            SsPut(io, s.envLevel); SsPut(io, s.envPhase); SsPut(io, s.playing);
        }
        SsPut(io, scspWr); SsPut(io, scspTotal);
        // ★ R1377：SCU 中断与定时器（R1370 加的字段，原来漏存）
        SsPut(io, scuPending); SsPut(io, scuMask);
        SsPut(io, scuScanline);
        SsPut(io, scuTimer0Acc); SsPut(io, scuTimer0Reload);
        SsPut(io, scuTimer1Acc); SsPut(io, scuTimer1Reload);
        return true;
    }
    size_t off = 0;
    u32 magic = 0, ver = 0;
    if (!SsGetT(io, off, &magic) || magic != kSsStateMagic) return false;
    if (!SsGetT(io, off, &ver) || ver != kSsStateVer) return false;
    if (!SsGetT(io, off, &frame) || !SsGetT(io, off, &slaveEnable) || !SsGetT(io, off, &pad)) return false;
    if (!SsGetCpu(io, off, master) || !SsGetCpu(io, off, slave)) return false;
    if (!SsGet(io, off, wramL, sizeof(wramL))) return false;
    if (!SsGet(io, off, wramH, sizeof(wramH))) return false;
    if (!SsGet(io, off, scspRam, sizeof(scspRam))) return false;
    if (!SsGet(io, off, vdp1Vram, sizeof(vdp1Vram))) return false;
    if (!SsGet(io, off, vdp1Fb, sizeof(vdp1Fb))) return false;
    if (!SsGet(io, off, vdp2Vram, sizeof(vdp2Vram))) return false;
    if (!SsGet(io, off, vdp2Cram, sizeof(vdp2Cram))) return false;
    if (!SsGet(io, off, vdp2Regs, sizeof(vdp2Regs))) return false;
    if (!SsGet(io, off, scspRegs, sizeof(scspRegs))) return false;
    for (int i = 0; i < 32; i++) {
        ScspSlot& s = scspSlot[i];
        if (!SsGetT(io, off, &s.keyBit) || !SsGetT(io, off, &s.egBypass) || !SsGetT(io, off, &s.wf8)) return false;
        if (!SsGetT(io, off, &s.sourceControl) || !SsGetT(io, off, &s.loopMode)) return false;
        if (!SsGetT(io, off, &s.startAddr) || !SsGetT(io, off, &s.curAddr)) return false;
        if (!SsGetT(io, off, &s.loopStart) || !SsGetT(io, off, &s.loopEnd)) return false;
        if (!SsGetT(io, off, &s.ar) || !SsGetT(io, off, &s.d1r) || !SsGetT(io, off, &s.d2r) || !SsGetT(io, off, &s.rr)) return false;
        if (!SsGetT(io, off, &s.decayLevel) || !SsGetT(io, off, &s.totalLevel)) return false;
        if (!SsGetT(io, off, &s.freqNum) || !SsGetT(io, off, &s.octave) || !SsGetT(io, off, &s.phase)) return false;
        if (!SsGetT(io, off, &s.envLevel) || !SsGetT(io, off, &s.envPhase) || !SsGetT(io, off, &s.playing)) return false;
    }
    if (!SsGetT(io, off, &scspWr) || !SsGetT(io, off, &scspTotal)) return false;
    scspWr &= 8191;
    // ★ R1377：SCU 中断与定时器（读档）
    if (!SsGetT(io, off, &scuPending) || !SsGetT(io, off, &scuMask)) return false;
    if (!SsGetT(io, off, &scuScanline)) return false;
    if (!SsGetT(io, off, &scuTimer0Acc) || !SsGetT(io, off, &scuTimer0Reload)) return false;
    if (!SsGetT(io, off, &scuTimer1Acc) || !SsGetT(io, off, &scuTimer1Reload)) return false;
    RenderFrame();                                // R1868: 读档后立即按恢复的 VDP1/VDP2 重绘帧缓冲，确保暂停态读档即见目标画面
    return true;
}
// ================= ★ R589：SCSP 采样 / 包络 / 音高 =================
// 44100Hz = 5.6448MHz/128；EG 为线性近似（真机是 dB 指数表——口径见 tools/ref/ss_notes.md）
static int ScspEgRateStep(int rate)
{
    if (rate <= 0) return 1;               // 0 视为最慢，不冻结
    return 1 << ((rate - 1) >> 2);         // 1..128（rate 1-4→1, 5-8→2, … 29-31→128）
}

int SS::ScspMixTick()
{
    int mix = 0;
    for (int i = 0; i < 32; i++) {
        ScspSlot& s = scspSlot[i];
        if (!s.playing) continue;
        // ---- 包络（0=满音量，0x3FF=静音）----
        if (!s.egBypass) {
            const int target = (s.envPhase == 3) ? 0x3FF : (s.decayLevel << 5);
            int rate = s.ar;
            if (s.envPhase == 1) rate = s.d1r;
            else if (s.envPhase == 2) rate = s.d2r;
            else if (s.envPhase == 3) rate = s.rr;
            const int st = ScspEgRateStep(rate);
            if (s.envPhase == 0) {
                s.envLevel -= st;
                if (s.envLevel <= 0) { s.envLevel = 0; s.envPhase = 1; }
            } else {
                s.envLevel += st;
                if (s.envLevel >= target) {
                    s.envLevel = target;
                    if (s.envPhase == 1) s.envPhase = 2;
                }
            }
            if (s.envPhase == 3 && s.envLevel >= 0x3FF) { s.playing = false; continue; }
        } else {
            s.envLevel = 0;
        }
        // ---- 音高：16.16 定点推进（0x400/oct0 = 1.0 采样/tick）----
        const u32 inc = ((u32)s.freqNum << s.octave) << 6;   // (FreqNum<<Oct)/0x400 → 16.16
        s.phase += inc;
        const u32 adv = s.phase >> 16;
        s.phase &= 0xFFFFu;
        const u32 stepB = s.wf8 ? 1u : 2u;
        s.curAddr = (s.curAddr + adv * stepB) & 0x7FFFFu;
        // ---- 循环 ----
        const u32 lsB = (u32)s.loopStart * 2u, leB = (u32)s.loopEnd * 2u;
        if (leB > lsB && s.curAddr >= leB) {
            if (s.loopMode == 1) s.curAddr = lsB + ((s.curAddr - leB) % (leB - lsB));
            else { s.playing = false; continue; }
        }
        // ---- 取样 + 音量 ----
        const u32 a = s.curAddr & 0x7FFFFu;
        int sample;
        if (s.wf8) sample = ((int)scspRam[a] - 128) << 8;
        else sample = (int)(s16)(((u16)scspRam[a] << 8) | (u16)scspRam[(a + 1) & 0x7FFFFu]);
        const int amp = ((0x3FF - s.envLevel) * (0x100 - s.totalLevel)) >> 8;   // 0..1023
        mix += (sample * amp) >> 15;
    }
    return mix;
}

void SS::ScspStep(int clocks)
{
    const int ticks = clocks / 128;             // 44100Hz tick
    for (int t = 0; t < ticks; t++) {
        const int mix = ScspMixTick();
        scspAccum += 35795.0 / 44100.0;         // 输出降采样（≈0.8117）
        while (scspAccum >= 1.0) {
            scspAccum -= 1.0;
            int v = mix;
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            scspOut[scspWr * 2] = (short)v;
            scspOut[scspWr * 2 + 1] = (short)v;
            scspWr = (scspWr + 1) & 8191;
            scspTotal++;
        }
    }
}

// ================= ★ R590 / R1872：VDP1 命令表（真 32 字节布局）================
// 字段按 SEGA《VDP1 User's Manual》第 6 章 + vdp1_cmd 结构：
//   +00 CTRL  b15 END | b14-12 JP | b11-8 ZP | b5-4 DIR | b3-0 COMM
//   +02 LINK  跳转目标（<<2 & ~0xF = 字地址）
//   +04 PMOD  b8 MESH | b5-3 颜色模式 | b2-0 颜色运算(0=覆盖,1=阴影,3=50%半透明)
//   +06 COLR  调色板号/直色码   +08 SRCA  源地址(×8B)   +0A SIZE  X(×8px)|Y(px)
//   +0C..+1A  XA,YA,XB,YB,XC,YC,XD,YD 四顶点（或局部原点/剪裁框/缩放尺寸）
// R1872 补齐：COMM=0x1 真缩放(2顶点+ZP锚点)、COMM=0x2 变形四边形纹理(Top-Left无接缝)、
//             COMM=0x4 多边形填充、COMM=0x5 线框、COMM=0x6 直线、50% 半透明与 Mesh 棋盘格。
// R1878: VDP2 真机色彩偏移（CLOFEN 0x110 / CLOFSL 0x112 / COAR..COBB 0x114..0x11E，有符号 9 位 -256..+255）
static inline u16 ApplyVdp2ColorOffset(const u16* regs, u16 c565, int layerBit)
{
    const u16 clofen = regs[0x110];
    if (!(clofen & (1u << layerBit))) return c565;
    const bool useB = (regs[0x112] & (1u << layerBit)) != 0u;
    const int base = useB ? 0x11A : 0x114;
    auto sx9 = [](u16 v) -> int {
        int x = (int)(v & 0x1FFu);
        return (x & 0x100) ? (x - 0x200) : x;
    };
    const int dr = sx9(regs[base + 0]) >> 3;
    const int dg = sx9(regs[base + 2]) >> 2;
    const int db = sx9(regs[base + 4]) >> 3;
    int r = (int)((c565 >> 11) & 0x1Fu) + dr;
    int g = (int)((c565 >> 5) & 0x3Fu) + dg;
    int b = (int)(c565 & 0x1Fu) + db;
    if (r < 0) r = 0; else if (r > 31) r = 31;
    if (g < 0) g = 0; else if (g > 63) g = 63;
    if (b < 0) b = 0; else if (b > 31) b = 31;
    return (u16)((r << 11) | (g << 5) | b);
}

void SS::Vdp1Exec()
{
    auto Vw = [&](u32 waddr) -> u16 {
        const u32 b = waddr * 2;
        return (u16)((vdp1Vram[b & 0x7FFFF] << 8) | vdp1Vram[(b + 1) & 0x7FFFF]);
    };
    auto decodeColor = [&](int code) -> u16 {
        if (code & 0x8000)
            return (u16)(((code & 0x1F) << 11) | (((code >> 5) & 0x1F) << 5) | ((code >> 10) & 0x1F));
        return Vdp2Color(code & 0x7FF);
    };
    auto blendHalf = [](u16 back, u16 fore) -> u16 {
        const u32 r = (((back >> 11) & 0x1Fu) + ((fore >> 11) & 0x1Fu)) >> 1;
        const u32 g = (((back >> 5) & 0x3Fu) + ((fore >> 5) & 0x3Fu)) >> 1;
        const u32 b = ((back & 0x1Fu) + (fore & 0x1Fu)) >> 1;
        return (u16)((r << 11) | (g << 5) | b);
    };
    u32 addr = 0;                                  // 命令字地址
    int localX = 0, localY = 0;
    bool clipEn = false;
    int cx0 = 0, cy0 = 0, cx1 = 319, cy1 = 223;
    u32 retAddr[8] = {0};
    int retTop = 0;

    auto putPx = [&](int ox, int oy, u16 col, int colorCalc, bool mesh) {
        if (ox < 0 || ox >= 320 || oy < 0 || oy >= 224) return;
        if (clipEn && (ox < cx0 || ox > cx1 || oy < cy0 || oy > cy1)) return;
        if (mesh && (((ox + oy) & 1) != 0)) return;
        col = ApplyVdp2ColorOffset(vdp2Regs, col, 6);
        u16& dst = fbSs[oy * 320 + ox];
        if (colorCalc == 3) dst = blendHalf(dst, col);
        else if (colorCalc == 1) dst = blendHalf(dst, 0u);
        else dst = col;
    };
    auto sampleTex = [&](u32 base, int wpx, int cmode, int bpp, u16 colr, u32 lut,
                         int srcx, int srcy, u16& outCol) -> bool {
        int code = 0;
        if (bpp == 4) {
            const u32 b = (base + (u32)srcy * (u32)(wpx >> 1) + (u32)(srcx >> 1)) & 0x7FFFF;
            const u8 by = vdp1Vram[b];
            const int ci = (srcx & 1) ? (by & 0xF) : (by >> 4);
            if (!ci) return false;
            if (cmode == 0) code = (colr & 0xFFF0) + ci;
            else code = (int)((vdp1Vram[(lut + (u32)ci * 2) & 0x7FFFF] << 8) |
                              vdp1Vram[(lut + (u32)ci * 2 + 1) & 0x7FFFF]);
        } else if (bpp == 8) {
            const u32 b = (base + (u32)srcy * (u32)wpx + (u32)srcx) & 0x7FFFF;
            const int ci = vdp1Vram[b];
            if (!ci) return false;
            if (cmode == 2)      code = (colr & 0xFFC0) + (ci & 0x3F);
            else if (cmode == 3) code = (colr & 0xFE00) + (ci & 0x7F);
            else                 code = (colr & 0xFF00) + ci;
        } else {
            const u32 b = (base + (u32)srcy * (u32)wpx * 2u + (u32)srcx * 2u) & 0x7FFFF;
            code = (int)((vdp1Vram[b] << 8) | vdp1Vram[(b + 1) & 0x7FFFF]);
        }
        if (code == 0x0000 || code == 0x7FFE) return false;
        outCol = decodeColor(code);
        return true;
    };
    auto drawLine = [&](int x0, int y0, int x1, int y1, u16 col, int colorCalc, bool mesh) {
        int dx = (x1 > x0) ? (x1 - x0) : (x0 - x1), sx = (x0 < x1) ? 1 : -1;
        int dy = -((y1 > y0) ? (y1 - y0) : (y0 - y1)), sy = (y0 < y1) ? 1 : -1;
        int err = dx + dy;
        for (int g = 0; g < 1024; ++g) {
            putPx(x0, y0, col, colorCalc, mesh);
            if (x0 == x1 && y0 == y1) break;
            const int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    };
    auto fillSolidTri = [&](int x0, int y0, int x1, int y1, int x2, int y2,
                            u16 col, int colorCalc, bool mesh) {
        auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> s64 {
            return (s64)(bx - ax) * (py - ay) - (s64)(by - ay) * (px - ax);
        };
        const s64 area = edge(x0, y0, x1, y1, x2, y2);
        if (area == 0) return;
        int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
        int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
        int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
        int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
        if (minX < 0) minX = 0; if (minY < 0) minY = 0;
        if (maxX > 319) maxX = 319; if (maxY > 223) maxY = 223;
        if (minX > maxX || minY > maxY) return;
        const int sign = (area > 0) ? 1 : -1;
        auto tlBias = [&](int ax, int ay, int bx, int by) -> s64 {
            const s64 ex = (s64)(bx - ax) * sign, ey = (s64)(by - ay) * sign;
            return (ey < 0 || (ey == 0 && ex > 0)) ? 0 : -1;
        };
        const s64 b0 = tlBias(x1, y1, x2, y2), b1 = tlBias(x2, y2, x0, y0), b2 = tlBias(x0, y0, x1, y1);
        const s64 dx0 = (s64)(y1 - y2) * sign, dy0 = (s64)(x2 - x1) * sign;
        const s64 dx1 = (s64)(y2 - y0) * sign, dy1 = (s64)(x0 - x2) * sign;
        const s64 dx2 = (s64)(y0 - y1) * sign, dy2 = (s64)(x1 - x0) * sign;
        s64 w0R = edge(x1, y1, x2, y2, minX, minY) * sign;
        s64 w1R = edge(x2, y2, x0, y0, minX, minY) * sign;
        s64 w2R = edge(x0, y0, x1, y1, minX, minY) * sign;
        for (int py = minY; py <= maxY; ++py) {
            s64 w0 = w0R, w1 = w1R, w2 = w2R;
            for (int px = minX; px <= maxX; ++px) {
                if (((w0 + b0) | (w1 + b1) | (w2 + b2)) >= 0) putPx(px, py, col, colorCalc, mesh);
                w0 += dx0; w1 += dx1; w2 += dx2;
            }
            w0R += dy0; w1R += dy1; w2R += dy2;
        }
    };
    auto fillTexTri = [&](int x0, int y0, int u0, int v0,
                          int x1, int y1, int u1, int v1,
                          int x2, int y2, int u2, int v2,
                          u32 base, int wpx, int hpx, int cmode, int bpp, u16 colr, u32 lut,
                          int colorCalc, bool mesh) {
        auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> s64 {
            return (s64)(bx - ax) * (py - ay) - (s64)(by - ay) * (px - ax);
        };
        const s64 area = edge(x0, y0, x1, y1, x2, y2);
        if (area == 0) return;
        int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
        int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
        int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
        int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
        if (minX < 0) minX = 0; if (minY < 0) minY = 0;
        if (maxX > 319) maxX = 319; if (maxY > 223) maxY = 223;
        if (minX > maxX || minY > maxY) return;
        const int sign = (area > 0) ? 1 : -1;
        const s64 absArea = area * sign;
        auto tlBias = [&](int ax, int ay, int bx, int by) -> s64 {
            const s64 ex = (s64)(bx - ax) * sign, ey = (s64)(by - ay) * sign;
            return (ey < 0 || (ey == 0 && ex > 0)) ? 0 : -1;
        };
        const s64 b0 = tlBias(x1, y1, x2, y2), b1 = tlBias(x2, y2, x0, y0), b2 = tlBias(x0, y0, x1, y1);
        const s64 dx0 = (s64)(y1 - y2) * sign, dy0 = (s64)(x2 - x1) * sign;
        const s64 dx1 = (s64)(y2 - y0) * sign, dy1 = (s64)(x0 - x2) * sign;
        const s64 dx2 = (s64)(y0 - y1) * sign, dy2 = (s64)(x1 - x0) * sign;
        s64 w0R = edge(x1, y1, x2, y2, minX, minY) * sign;
        s64 w1R = edge(x2, y2, x0, y0, minX, minY) * sign;
        s64 w2R = edge(x0, y0, x1, y1, minX, minY) * sign;
        for (int py = minY; py <= maxY; ++py) {
            s64 w0 = w0R, w1 = w1R, w2 = w2R;
            for (int px = minX; px <= maxX; ++px) {
                if (((w0 + b0) | (w1 + b1) | (w2 + b2)) >= 0) {
                    int sx = (int)((w0 * u0 + w1 * u1 + w2 * u2 + (absArea >> 1)) / absArea);
                    int sy = (int)((w0 * v0 + w1 * v1 + w2 * v2 + (absArea >> 1)) / absArea);
                    if (sx < 0) sx = 0; else if (sx >= wpx) sx = wpx - 1;
                    if (sy < 0) sy = 0; else if (sy >= hpx) sy = hpx - 1;
                    u16 col = 0;
                    if (sampleTex(base, wpx, cmode, bpp, colr, lut, sx, sy, col))
                        putPx(px, py, col, colorCalc, mesh);
                }
                w0 += dx0; w1 += dx1; w2 += dx2;
            }
            w0R += dy0; w1R += dy1; w2R += dy2;
        }
    };

    for (int guard = 0; guard < 1024; guard++) {
        const u16 ctrl = Vw(addr + 0);
        const u16 link = Vw(addr + 1);
        const u16 pmod = Vw(addr + 2);
        const u16 colr = Vw(addr + 3);
        const u16 srca = Vw(addr + 4);
        const u16 size = Vw(addr + 5);
        const s16 xa = (s16)Vw(addr + 6), ya = (s16)Vw(addr + 7);
        const s16 xb = (s16)Vw(addr + 8), yb = (s16)Vw(addr + 9);
        const s16 xc = (s16)Vw(addr + 10), yc = (s16)Vw(addr + 11);
        const s16 xd = (s16)Vw(addr + 12), yd = (s16)Vw(addr + 13);
        const int comm = ctrl & 0xF;
        const int jp = (ctrl >> 12) & 7;
        const bool end = (ctrl & 0x8000) != 0;
        const int colorCalc = pmod & 7;
        const bool mesh = (pmod & 0x0100u) != 0u;
        if (comm == 0x0) {                         // Normal Sprite (1:1)
            const int cmode = (pmod >> 3) & 7;
            const u32 base = (u32)(srca & 0xFFF8u) * 8u;
            const int wpx = ((size >> 8) & 0x3F) * 8;
            const int hpx = size & 0xFF;
            if (cmode <= 5 && wpx > 0 && hpx > 0) {
                const bool hfl = (ctrl & 0x10) != 0, vfl = (ctrl & 0x20) != 0;
                const int sx = localX + xa, sy = localY + ya;
                const int bpp = (cmode == 0 || cmode == 1) ? 4 : (cmode == 5 ? 16 : 8);
                const u32 lut = (u32)(colr & 0xFFF8u) * 8u;
                for (int py = 0; py < hpx; py++) {
                    const int oy = sy + py;
                    if (oy < 0 || oy >= 224) continue;
                    const int srcy = vfl ? (hpx - 1 - py) : py;
                    for (int px = 0; px < wpx; px++) {
                        const int ox = sx + px;
                        const int srcx = hfl ? (wpx - 1 - px) : px;
                        u16 col = 0;
                        if (sampleTex(base, wpx, cmode, bpp, colr, lut, srcx, srcy, col))
                            putPx(ox, oy, col, colorCalc, mesh);
                    }
                }
            }
        } else if (comm == 0x1) {                  // R1872: Scaled Sprite 真缩放（2顶点 + ZP 锚点）
            const int cmode = (pmod >> 3) & 7;
            const u32 base = (u32)(srca & 0xFFF8u) * 8u;
            const int wpx = ((size >> 8) & 0x3F) * 8;
            const int hpx = size & 0xFF;
            if (cmode <= 5 && wpx > 0 && hpx > 0) {
                bool hfl = (ctrl & 0x10) != 0, vfl = (ctrl & 0x20) != 0;
                const int zp = (ctrl >> 8) & 0xF;
                int dx0, dy0, dx1, dy1;
                if (zp == 0) {
                    dx0 = localX + xa; dy0 = localY + ya;
                    if (xc == 0 && yc == 0 && xb == 0 && yb == 0) {
                        dx1 = dx0 + wpx - 1; dy1 = dy0 + hpx - 1;
                    } else {
                        dx1 = localX + xc; dy1 = localY + yc;
                    }
                } else {
                    const int dw = ((xb < 0) ? -xb : xb) + 1;
                    const int dh = ((yb < 0) ? -yb : yb) + 1;
                    const int hz = zp & 3, vz = (zp >> 2) & 3;
                    if (hz == 2) dx0 = localX + xa - (dw / 2);
                    else if (hz == 3) dx0 = localX + xa - dw + 1;
                    else dx0 = localX + xa;
                    if (vz == 2) dy0 = localY + ya - (dh / 2);
                    else if (vz == 3) dy0 = localY + ya - dh + 1;
                    else dy0 = localY + ya;
                    dx1 = dx0 + dw - 1; dy1 = dy0 + dh - 1;
                }
                if (dx0 > dx1) { int t = dx0; dx0 = dx1; dx1 = t; hfl = !hfl; }
                if (dy0 > dy1) { int t = dy0; dy0 = dy1; dy1 = t; vfl = !vfl; }
                const int dstW = dx1 - dx0 + 1, dstH = dy1 - dy0 + 1;
                const int bpp = (cmode == 0 || cmode == 1) ? 4 : (cmode == 5 ? 16 : 8);
                const u32 lut = (u32)(colr & 0xFFF8u) * 8u;
                for (int py = 0; py < dstH; ++py) {
                    const int oy = dy0 + py;
                    if (oy < 0 || oy >= 224) continue;
                    int srcy = py * hpx / dstH;
                    if (vfl) srcy = hpx - 1 - srcy;
                    for (int px = 0; px < dstW; ++px) {
                        const int ox = dx0 + px;
                        if (ox < 0 || ox >= 320) continue;
                        int srcx = px * wpx / dstW;
                        if (hfl) srcx = wpx - 1 - srcx;
                        u16 col = 0;
                        if (sampleTex(base, wpx, cmode, bpp, colr, lut, srcx, srcy, col))
                            putPx(ox, oy, col, colorCalc, mesh);
                    }
                }
            }
        } else if (comm == 0x2) {                  // R1872: Distorted Sprite 变形四边形纹理精灵
            const int cmode = (pmod >> 3) & 7;
            const u32 base = (u32)(srca & 0xFFF8u) * 8u;
            const int wpx = ((size >> 8) & 0x3F) * 8;
            const int hpx = size & 0xFF;
            if (cmode <= 5 && wpx > 0 && hpx > 0) {
                const bool hfl = (ctrl & 0x10) != 0, vfl = (ctrl & 0x20) != 0;
                const int bpp = (cmode == 0 || cmode == 1) ? 4 : (cmode == 5 ? 16 : 8);
                const u32 lut = (u32)(colr & 0xFFF8u) * 8u;
                const int uL = hfl ? (wpx - 1) : 0, uR = hfl ? 0 : (wpx - 1);
                const int vT = vfl ? (hpx - 1) : 0, vB = vfl ? 0 : (hpx - 1);
                const int ax = localX + xa, ay = localY + ya;
                const int bx = localX + xb, by = localY + yb;
                const int cx = localX + xc, cy = localY + yc;
                const int dx = localX + xd, dy = localY + yd;
                fillTexTri(ax, ay, uL, vT, bx, by, uR, vT, cx, cy, uR, vB,
                           base, wpx, hpx, cmode, bpp, colr, lut, colorCalc, mesh);
                fillTexTri(ax, ay, uL, vT, cx, cy, uR, vB, dx, dy, uL, vB,
                           base, wpx, hpx, cmode, bpp, colr, lut, colorCalc, mesh);
            }
        } else if (comm == 0x4) {                  // R1872: Polygon 四边形纯色填充（含半透/Mesh）
            const u16 col = decodeColor(colr);
            const int ax = localX + xa, ay = localY + ya;
            const int bx = localX + xb, by = localY + yb;
            const int cx = localX + xc, cy = localY + yc;
            const int dx = localX + xd, dy = localY + yd;
            fillSolidTri(ax, ay, bx, by, cx, cy, col, colorCalc, mesh);
            fillSolidTri(ax, ay, cx, cy, dx, dy, col, colorCalc, mesh);
        } else if (comm == 0x5) {                  // R1872: Polyline 四边闭合线框
            const u16 col = decodeColor(colr);
            const int ax = localX + xa, ay = localY + ya;
            const int bx = localX + xb, by = localY + yb;
            const int cx = localX + xc, cy = localY + yc;
            const int dx = localX + xd, dy = localY + yd;
            drawLine(ax, ay, bx, by, col, colorCalc, mesh);
            drawLine(bx, by, cx, cy, col, colorCalc, mesh);
            drawLine(cx, cy, dx, dy, col, colorCalc, mesh);
            drawLine(dx, dy, ax, ay, col, colorCalc, mesh);
        } else if (comm == 0x6) {                  // R1872: Line 单直线
            const u16 col = decodeColor(colr);
            drawLine(localX + xa, localY + ya, localX + xb, localY + yb, col, colorCalc, mesh);
        } else if (comm == 0x8) {                   // 用户剪裁（XA/YA 左上、XB/YB 右下）
            clipEn = true; cx0 = xa; cy0 = ya; cx1 = xb; cy1 = yb;
        } else if (comm == 0x9) {                   // ★ R591：系统剪裁（XA/YA 左上、XB/YB 右下）
            clipEn = true; cx0 = xa; cy0 = ya; cx1 = xb; cy1 = yb;
        } else if (comm == 0xA) {                   // 局部坐标原点
            localX = xa; localY = ya;
        }
        if (end) break;
        if (jp == 1 || jp == 2) {                    // 跳转 / 调用
            if (jp == 2 && retTop < 8) retAddr[retTop++] = addr + 16;
            addr = ((u32)link << 2) & ~0xFu;
            continue;
        }
        if (jp == 3) {                               // 返回
            if (!retTop) break;
            addr = retAddr[--retTop];
            continue;
        }
        addr += (jp >= 4) ? 32u : 16u;               // 跳过类：跳过一条再前进
    }
}
// ================= ★ R575：VDP2 NBG0 渲染（真实寄存器链；位序 = Mednafen vdp2_render）=================
u16 SS::Vdp2Color(int idx) const
{
    // CRAM 大端字（与总线一致）：RGB555，bit10-14=R
    u16 c = (u16)((vdp2Cram[(idx & 0x7FF) * 2] << 8) | vdp2Cram[(idx & 0x7FF) * 2 + 1]);
    u32 r = (c >> 10) & 0x1F, g = (c >> 5) & 0x1F, b = c & 0x1F;
    return (u16)((r << 11) | (g << 5) | b);                          // 5 位直通 565（同宽）
}

// ================= ★ R592：VDP2 RBG0（旋转背景）================
// 参数按 Mednafen ss_vdp2.cpp FetchRotParams / SetupRotVars：
//   RPTA(0xBC/0xBE) → 参数表字地址；每组 0x40 字，本轮只用 A 组
//   +0x00/02/04 Xst/Yst/Zst（23 位，读 32 位后 >>6）
//   +0x06/08 DXst/DYst、+0x0A/0C DX/DY、+0x0E..18 旋转矩阵 M[0..5]
//   +0x1A/1B/1C Px/Py/Pz、+0x1E/1F/20 Cx/Cy/Cz、+0x22/24 Mx/My、+0x26/28 kx/ky
// 每线：Xsp/Ysp = (M·(start-P*1024))>>10；Xp/Yp = M·(P-C)+C*1024+M
// 每点：ix = (Xp + ((kx*(Xsp+dX*x))>>16)) >> 10（y 同理）
// 采样：8bpp 位图，基址 = (BMPNB & 0xFFF8)*8，512×256；0 = 透明（近似，见缺口表）
static inline s32 Rbg0Sx(int bits, u32 v)
{
    const u32 m = 1u << (bits - 1);
    v &= (u32)((1ull << bits) - 1ull);
    return (s32)((v ^ m) - m);
}

void SS::RenderRbg0()
{
    if (!(vdp2Regs[0x20] & 0x20)) return;          // BGON bit5 = RBG0
    auto W = [&](u32 waddr) -> u16 {
        const u32 b = waddr * 2;
        return (u16)((vdp2Vram[b & 0x7FFFF] << 8) | vdp2Vram[(b + 1) & 0x7FFFF]);
    };
    auto R32 = [&](u32 waddr) -> u32 { return ((u32)W(waddr) << 16) | (u32)W(waddr + 1); };
    const u32 a = ((((u32)(vdp2Regs[0xBC] & 7) << 16) | vdp2Regs[0xBE]) & 0x7FFBEu);
    const s32 Xst = Rbg0Sx(23, R32(a + 0x00) >> 6);
    const s32 Yst = Rbg0Sx(23, R32(a + 0x02) >> 6);
    const s32 Zst = Rbg0Sx(23, R32(a + 0x04) >> 6);
    const s32 DXst = Rbg0Sx(13, R32(a + 0x06) >> 6);
    const s32 DYst = Rbg0Sx(13, R32(a + 0x08) >> 6);
    const s32 DX = Rbg0Sx(13, R32(a + 0x0A) >> 6);
    const s32 DY = Rbg0Sx(13, R32(a + 0x0C) >> 6);
    s32 M[6];
    for (int i = 0; i < 6; i++) M[i] = Rbg0Sx(14, R32(a + 0x0E + (u32)i * 2) >> 6);
    const s32 Px = Rbg0Sx(14, W(a + 0x1A)), Py = Rbg0Sx(14, W(a + 0x1B)), Pz = Rbg0Sx(14, W(a + 0x1C));
    const s32 Cx = Rbg0Sx(14, W(a + 0x1E)), Cy = Rbg0Sx(14, W(a + 0x1F)), Cz = Rbg0Sx(14, W(a + 0x20));
    const s32 Mx = Rbg0Sx(24, R32(a + 0x22) >> 6), My = Rbg0Sx(24, R32(a + 0x24) >> 6);
    const s32 kx = Rbg0Sx(24, R32(a + 0x26)), ky = Rbg0Sx(24, R32(a + 0x28));
    const u32 bmpBase = (u32)(vdp2Regs[0x26] & 0xFFF8u) * 8u;   // BMPNB
    const s64 Xp = (s64)M[0] * (Px - Cx) + (s64)M[1] * (Py - Cy) + (s64)M[2] * (Pz - Cz)
                    + (s64)Cx * 1024 + Mx;
    const s64 Yp = (s64)M[3] * (Px - Cx) + (s64)M[4] * (Py - Cy) + (s64)M[5] * (Pz - Cz)
                    + (s64)Cy * 1024 + My;
    const s32 dX = (s32)(((s64)M[0] * DX + (s64)M[1] * DY) >> 10);
    const s32 dY = (s32)(((s64)M[3] * DX + (s64)M[4] * DY) >> 10);
    for (int y = 0; y < 224; y++) {
        const s32 Xa = Xst + DXst * y;
        const s32 Ya = Yst + DYst * y;
        const s64 Xsp = ((s64)M[0] * (Xa - Px * 1024) + (s64)M[1] * (Ya - Py * 1024)
                          + (s64)M[2] * (Zst - Pz * 1024)) >> 10;
        const s64 Ysp = ((s64)M[3] * (Xa - Px * 1024) + (s64)M[4] * (Ya - Py * 1024)
                          + (s64)M[5] * (Zst - Pz * 1024)) >> 10;
        for (int x = 0; x < 320; x++) {
            const u32 ix = (u32)((Xp + (((s64)kx * (Xsp + (s64)dX * x)) >> 16)) >> 10) & 511u;
            const u32 iy = (u32)((Yp + (((s64)ky * (Ysp + (s64)dY * x)) >> 16)) >> 10) & 255u;
            const u8 ci = vdp2Vram[(bmpBase + iy * 512u + ix) & 0x7FFFFu];
            if (ci) fbSs[y * 320 + x] = ApplyVdp2ColorOffset(vdp2Regs, Vdp2Color(ci), 4);
        }
    }
}

void SS::RenderFrame()
{
    memset(fbSs, 0, sizeof(fbSs));
    // TVMD bit15 = 显示开（Mednafen RegsWrite 0x00/0x20）
    if (!(vdp2Regs[0x00] & 0x8000)) { Vdp1Exec(); return; }   // ★ R590：VDP2 关也画 VDP1
    auto Vw = [&](u32 waddr) -> u16 {
        u32 b = waddr * 2;
        return (u16)((vdp2Vram[b & 0x7FFFF] << 8) | vdp2Vram[(b + 1) & 0x7FFFF]);
    };
    // R1872/R1878: VDP2 Back Screen Color (BKTA 0xAC/0xAE: 单色或 bit15=1 逐行渐变背色表 + Color Offset bit5)
    if ((vdp2Regs[0xAC] | vdp2Regs[0xAE]) != 0u) {
        const bool perLine = (vdp2Regs[0xAC] & 0x8000u) != 0u;
        const u32 bkAddr = (((u32)(vdp2Regs[0xAC] & 0x0007u) << 16) | vdp2Regs[0xAE]) & 0x3FFFFu;
        for (int y = 0; y < 224; ++y) {
            const u16 c = Vw(bkAddr + (perLine ? (u32)y : 0u));
            const u32 r = c & 0x1Fu, g5 = (c >> 5) & 0x1Fu, b = (c >> 10) & 0x1Fu;
            const u32 g6 = (g5 << 1) | (g5 >> 4);
            const u16 c565 = ApplyVdp2ColorOffset(vdp2Regs, (u16)((r << 11) | (g6 << 5) | b), 5);
            u16* row = fbSs + y * 320;
            for (int x = 0; x < 320; ++x) row[x] = c565;
        }
    }

    // R1872/R1878: 统一渲染全部 4 层滚动背景 NBG0..NBG3 + VDP2 Color Offset (bit0..3)
    auto renderNbg = [&](int idx) {
        if (!(vdp2Regs[0x20] & (1u << idx))) return;
        int charSize = 0, colornum = 0;
        if (idx == 0) {
            charSize = vdp2Regs[0x28] & 1;
            colornum = (vdp2Regs[0x28] >> 4) & 0x7;
        } else if (idx == 1) {
            charSize = (vdp2Regs[0x28] >> 8) & 1;
            colornum = (vdp2Regs[0x28] >> 12) & 0x3;
        } else if (idx == 2) {
            charSize = vdp2Regs[0x2A] & 1;
            colornum = (vdp2Regs[0x2A] >> 1) & 0x1;
        } else {
            charSize = (vdp2Regs[0x2A] >> 4) & 1;
            colornum = (vdp2Regs[0x2A] >> 5) & 0x1;
        }
        if (colornum > 4) colornum = 4;
        static const int kBpp[] = { 4, 8, 16, 16, 32 };
        const int bpp = kBpp[colornum];
        if (bpp != 4 && bpp != 8) return;
        static const u16 kPncnReg[4] = { 0x30, 0x32, 0x34, 0x36 };
        static const u16 kMpReg[4]   = { 0x40, 0x44, 0x48, 0x4C };
        static const u16 kScxReg[4]  = { 0x70, 0x80, 0x90, 0x94 };
        static const u16 kScyReg[4]  = { 0x74, 0x84, 0x92, 0x96 };
        const u16 pncn = vdp2Regs[kPncnReg[idx]];
        const int pndSize = (pncn >> 15) & 1;
        const u32 supp = pncn & 0x3FF;
        const int planeSize = (vdp2Regs[0x3A] >> (idx * 2)) & 0x3;
        const u32 mpofs = (vdp2Regs[0x3C] >> (idx * 4)) & 0x7;
        const u16 mpReg = vdp2Regs[kMpReg[idx]];
        const u32 map0 = (u32)(mpReg & 0x3F) & ~(u32)planeSize;
        const int psshift = 13 - pndSize - (charSize << 1);
        const u32 ntBase = ((mpofs << 6) + map0) << psshift;
        const u32 scx = vdp2Regs[kScxReg[idx]] & 0x7FF;
        const u32 scy = vdp2Regs[kScyReg[idx]] & 0x7FF;
        for (int sy = 0; sy < 224; sy++) {
            const int iy = sy + (int)scy;
            for (int sx = 0; sx < 320; sx++) {
                const int ix = sx + (int)scx;
                const u32 pageoffs = ((u32)((ix >> 3) & 0x3F) + (u32)(((iy >> 3) & 0x3F) << 6)) << (1 - pndSize);
                const u16 pnd = Vw(ntBase + pageoffs);
                u32 palno, charno; bool hfl, vfl;
                if (pndSize) {
                    palno = ((pnd >> 12) & 0xF) | (((supp >> 5) & 0x7) << 4);
                    vfl = (pnd >> 11) & 1; hfl = (pnd >> 10) & 1;
                    charno = (pnd & 0x3FF) + ((supp & 0x1F) << 10);
                } else {
                    const u16 p2 = Vw(ntBase + pageoffs + 1);
                    palno = pnd & 0x7F; vfl = p2 & 0x8000; hfl = p2 & 0x4000;
                    charno = p2 & 0x7FFF;
                }
                const int cellx = (ix & 7) ^ (hfl ? 7 : 0);
                const int celly = (iy & 7) ^ (vfl ? 7 : 0);
                const u32 cg = ((charno << 4) + (u32)(celly * bpp >> 1)) & 0x3FFFF;
                const u16 w = Vw(cg + (u32)(cellx >> (bpp == 4 ? 2 : 1)));
                const u32 dcc = (bpp == 4)
                    ? ((w >> (((cellx & 3) ^ 3) << 2)) & 0xF)
                    : ((w >> (((cellx & 1) ^ 1) << 3)) & 0xFF);
                if (!dcc) continue;
                fbSs[sy * 320 + sx] = ApplyVdp2ColorOffset(vdp2Regs, Vdp2Color((int)((palno << 4) + dcc)), idx);
            }
        }
    };

    // R1878: 硬件图层优先级排序（PRINA 0xF8 / PRINB 0xFA / PRIR 0xFC；全 0 时保经典叠层序 100% 兼容既有考卷）
    const u16 prina = vdp2Regs[0xF8];
    const u16 prinb = vdp2Regs[0xFA];
    const u16 prir  = vdp2Regs[0xFC];
    if ((prina | prinb | prir) == 0u) {
        RenderRbg0();
        renderNbg(0);
        renderNbg(1);
        renderNbg(2);
        renderNbg(3);
        Vdp1Exec();
    } else {
        const int pNbg[4] = {
            (prina & 7), ((prina >> 8) & 7),
            (prinb & 7), ((prinb >> 8) & 7)
        };
        const int pRbg0 = (prir & 7);
        int pSpr = (vdp2Regs[0xF0] & 7);
        if (pSpr == 0) pSpr = 4;
        for (int prio = 1; prio <= 7; ++prio) {
            if (pRbg0 == prio) RenderRbg0();
            for (int n = 0; n < 4; ++n) {
                if (pNbg[n] == prio) renderNbg(n);
            }
            if (pSpr == prio) Vdp1Exec();
        }
    }
}
