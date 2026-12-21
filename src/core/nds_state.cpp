// ============================================================================
// nds_state.cpp —— ★ 第 70 轮：即时存档 / 读档（save state）
//   格式：`HMDSSTATE` 魔数 + 版本 + 逐块（标签/长度/数据）。
//   ★ 取舍（诚实记录）：
//     · 大内存区（主存/DTCM/WRAM/VRAM/PAL/OAM/BIOSTUB/IO/扫描线锁存）与 CPU 完整状态（含各模式 Bank）**全量**保存；
//     · 标量：IE/IF/定时器/DMA/IPC FIFO/卡带传输/除法平方根/RTC/触摸/按键/扫描线/帧号 + SPU 通道 + 存档芯片状态机；
//     · **不保存**：ROM 与固件内容（外部文件）、`.sav`（独立持久化）、金手指引擎状态（由配置重建）、
//       各类诊断计数（ioHist/vramBucket/事件探针——统计性质，不影响执行）、`g_spi`（固件 SPI 状态机，
//       文件级静态；读档后调用 SPIReset 清零，处于传输中间态的概率≈0）。
//     · 读档后**重建派生态**：调色板缓存代数（pal565Gen 置 0）+ 下一帧 `FillLineRegsAll` 自然重铺。
// ============================================================================
#include "nds.h"
#include "nds_hd.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

constexpr u32 kMagic = 0x53534D48;   // 'HMSS'
constexpr u32 kVer   = 2;

struct Writer {
    FILE* f = nullptr;
    std::vector<u8>* mem = nullptr;
    bool ok = true;
    template <typename T> void put(const T& v) { blob(&v, sizeof(T)); }
    void blob(const void* p, size_t n) {
        if (!ok || n == 0) return;
        if (mem) {
            const size_t o = mem->size();
            mem->resize(o + n);
            std::memcpy(mem->data() + o, p, n);
        } else if (f) {
            if (fwrite(p, 1, n, f) != n) ok = false;
        }
    }
};

struct Reader {
    FILE* f = nullptr;
    const u8* memPtr = nullptr;
    size_t memLen = 0;
    size_t memPos = 0;
    bool ok = true;
    size_t bytes = 0;
    template <typename T> bool get(T& v) { return blob(&v, sizeof(T)); }
    bool blob(void* p, size_t n) {
        bytes += n;
        if (!ok || n == 0) return ok;
        if (memPtr) {
            if (memPos + n > memLen) { ok = false; return false; }
            std::memcpy(p, memPtr + memPos, n);
            memPos += n;
        } else if (f) {
            if (fread(p, 1, n, f) != n) ok = false;
        }
        return ok;
    }
};

template <typename T> void Wv(Writer& w, const T& v) { w.put(v); }
template <typename T> void Rv(Reader& r, T& v) { r.get(v); }

void WCpu(Writer& w, const CPU<BusView>& c)
{
    w.blob(c.r, sizeof(c.r));
    Wv(w, c.cpsr);
    w.blob(c.bank_r8,   sizeof(c.bank_r8));
    w.blob(c.bank_r13,  sizeof(c.bank_r13));
    w.blob(c.bank_r14,  sizeof(c.bank_r14));
    w.blob(c.bank_spsr, sizeof(c.bank_spsr));
    Wv(w, c.halted); Wv(w, c.idleCycles); Wv(w, c.cpuIdx);
    Wv(w, c.vectorBase); Wv(w, c.dtcmBase); Wv(w, c.prevSp);
}

void RCpu(Reader& r, CPU<BusView>& c)
{
    r.blob(c.r, sizeof(c.r));
    Rv(r, c.cpsr);
    r.blob(c.bank_r8,   sizeof(c.bank_r8));
    r.blob(c.bank_r13,  sizeof(c.bank_r13));
    r.blob(c.bank_r14,  sizeof(c.bank_r14));
    r.blob(c.bank_spsr, sizeof(c.bank_spsr));
    Rv(r, c.halted); Rv(r, c.idleCycles); Rv(r, c.cpuIdx);
    Rv(r, c.vectorBase); Rv(r, c.dtcmBase); Rv(r, c.prevSp);
}

// Older snapshots lack ITCM. NitroSDK keeps the original autoload table and
// initialized bytes in uncompressed ARM9 ROMs, even after RAM is reused.
static u32 ReadLe32(const u8* p)
{
    return u32(p[0]) | (u32(p[1]) << 8) | (u32(p[2]) << 16) | (u32(p[3]) << 24);
}

static bool RestoreLegacyItcm(const NDS& nds)
{
    if (nds.arm9RomOff > nds.rom.size() || nds.arm9Size > nds.rom.size() - nds.arm9RomOff)
        return false;
    const u8* image = nds.rom.data();
    if (nds.arm9Size < 36) return false;
    image += nds.arm9RomOff;
    for (size_t p = 0; p + 36 <= nds.arm9Size; p += 4) {
        if (ReadLe32(image + p + 28) != 0xDEC00621u ||
            ReadLe32(image + p + 32) != 0x2106C0DEu || ReadLe32(image + p + 20) != 0)
            continue;
        const u32 start = ReadLe32(image + p);
        const u32 end = ReadLe32(image + p + 4);
        const u32 data = ReadLe32(image + p + 8);
        if (data < nds.arm9Ram || start < data || end <= start ||
            end - nds.arm9Ram > nds.arm9Size || (end - start) % 12 != 0)
            continue;
        u32 src = data;
        bool haveItcm = false;
        u8 restored[sizeof(NDS::itcm9)] = {};
        for (u32 pos = start; pos < end; pos += 12) {
            const u8* row = image + (pos - nds.arm9Ram);
            const u32 dest = ReadLe32(row);
            const u32 size = ReadLe32(row + 4);
            const u32 bss = ReadLe32(row + 8);
            if (size > start - src) { haveItcm = false; break; }
            if (dest < 0x02000000u) {
                const u32 off = dest & 0x7FFFu;
                if (u64(off) + size + bss > sizeof(restored)) { haveItcm = false; break; }
                memcpy(restored + off, image + (src - nds.arm9Ram), size);
                memset(restored + off + size, 0, bss);
                haveItcm = true;
            }
            src += size;
        }
        if (haveItcm) {
            memcpy(NDS::itcm9, restored, sizeof(restored));
            return true;
        }
    }
    return false;
}

template <typename Self>
static void WriteNdsBody(const Self& s, Writer& w)
{
    Wv(w, kMagic); Wv(w, kVer);
    Wv(w, s.frameCount); Wv(w, s.scanline); Wv(w, s.lastLine);
    Wv(w, s.wramCnt); w.blob(s.vramCnt, sizeof(s.vramCnt));
    w.blob(s.ie, sizeof(s.ie)); w.blob(s.if_, sizeof(s.if_)); w.blob(s.ime, sizeof(s.ime));
    Wv(w, s.scanlineTime);
    Wv(w, s.spiCnt); Wv(w, s.spiCmd); Wv(w, s.spiCmdBits); w.blob(s.spiOutBuf, sizeof(s.spiOutBuf)); Wv(w, s.spiOut);
    w.blob(s.dispstatEn, sizeof(s.dispstatEn));
    w.blob(s.timers, sizeof(s.timers));
    w.blob(s.dma, sizeof(s.dma));
    w.blob(s.fifo, sizeof(s.fifo)); w.blob(s.fifoCount, sizeof(s.fifoCount)); w.blob(s.fifoLast, sizeof(s.fifoLast));
    w.blob(s.ipcSync, sizeof(s.ipcSync)); w.blob(s.ipcFifoCtrl, sizeof(s.ipcFifoCtrl));
    Wv(w, s.romCnt); w.blob(s.cardCmd, sizeof(s.cardCmd));
    Wv(w, s.romReadZero); Wv(w, s.romReadPos); Wv(w, s.romReadActive); Wv(w, s.romDataLatch); Wv(w, s.romBlockRemaining);
    Wv(w, s.divCnt); Wv(w, s.sqrtCnt);
    w.blob(s.divNumer, sizeof(s.divNumer)); w.blob(s.divDenom, sizeof(s.divDenom));
    w.blob(s.divQuot, sizeof(s.divQuot));   w.blob(s.divRem, sizeof(s.divRem));
    Wv(w, s.sqrtRes); w.blob(s.sqrtVal, sizeof(s.sqrtVal));
    Wv(w, s.rtcIO); Wv(w, s.rtcInput); Wv(w, s.rtcInputBit); Wv(w, s.rtcInputPos);
    w.blob(s.rtcOutput, sizeof(s.rtcOutput)); Wv(w, s.rtcOutputBit); Wv(w, s.rtcOutputPos);
    Wv(w, s.rtcCurCmd); Wv(w, s.rtcStatus1); Wv(w, s.rtcStatus2);
    Wv(w, s.keyInput); Wv(w, s.extKeyInput); Wv(w, s.touching); Wv(w, s.touchX); Wv(w, s.touchY);
    w.blob(s.spuChan, sizeof(s.spuChan));
    Wv(w, s.spuOutWr); Wv(w, s.spuOutRd); Wv(w, s.spuSamples); Wv(w, s.spuMixAcc);
    Wv(w, s.saveCmd); Wv(w, s.saveWriteEnable); Wv(w, s.saveAddr); Wv(w, s.saveState);
    Wv(w, s.saveAddrLen); Wv(w, s.saveCnt); Wv(w, s.saveDummy); Wv(w, s.saveHoldPrev); Wv(w, s.saveAddrBytesCfg);
    w.blob(s.mainRAM, 0x400000);
    w.blob(s.dtcm9, sizeof(s.dtcm9));
    w.blob(s.wramShared, sizeof(s.wramShared));
    w.blob(s.wram7, sizeof(s.wram7));
    w.blob(s.vram, sizeof(s.vram));
    w.blob(s.pal, sizeof(s.pal));
    w.blob(s.oam, sizeof(s.oam));
    w.blob(s.bios9, sizeof(s.bios9));
    w.blob(s.bios7, sizeof(s.bios7));
    w.blob(s.io, sizeof(s.io));
    w.blob(s.ioB, sizeof(s.ioB));
    w.blob(s.io7, sizeof(s.io7));
    w.blob(s.lineReg, sizeof(s.lineReg));
    WCpu(w, s.cpu9); WCpu(w, s.cpu7);
    w.blob(NDS::itcm9, sizeof(NDS::itcm9));
}

template <typename Self>
static void ReadNdsBody(Self& s, Reader& r, u32 ver)
{
    Rv(r, s.frameCount); Rv(r, s.scanline); Rv(r, s.lastLine);
    Rv(r, s.wramCnt); r.blob(s.vramCnt, sizeof(s.vramCnt));
    r.blob(s.ie, sizeof(s.ie)); r.blob(s.if_, sizeof(s.if_)); r.blob(s.ime, sizeof(s.ime));
    Rv(r, s.scanlineTime);
    Rv(r, s.spiCnt); Rv(r, s.spiCmd); Rv(r, s.spiCmdBits); r.blob(s.spiOutBuf, sizeof(s.spiOutBuf)); Rv(r, s.spiOut);
    r.blob(s.dispstatEn, sizeof(s.dispstatEn));
    r.blob(s.timers, sizeof(s.timers));
    r.blob(s.dma, sizeof(s.dma));
    r.blob(s.fifo, sizeof(s.fifo)); r.blob(s.fifoCount, sizeof(s.fifoCount)); r.blob(s.fifoLast, sizeof(s.fifoLast));
    r.blob(s.ipcSync, sizeof(s.ipcSync)); r.blob(s.ipcFifoCtrl, sizeof(s.ipcFifoCtrl));
    Rv(r, s.romCnt); r.blob(s.cardCmd, sizeof(s.cardCmd));
    Rv(r, s.romReadZero); Rv(r, s.romReadPos); Rv(r, s.romReadActive); Rv(r, s.romDataLatch); Rv(r, s.romBlockRemaining);
    Rv(r, s.divCnt); Rv(r, s.sqrtCnt);
    r.blob(s.divNumer, sizeof(s.divNumer)); r.blob(s.divDenom, sizeof(s.divDenom));
    r.blob(s.divQuot, sizeof(s.divQuot));   r.blob(s.divRem, sizeof(s.divRem));
    Rv(r, s.sqrtRes); r.blob(s.sqrtVal, sizeof(s.sqrtVal));
    Rv(r, s.rtcIO); Rv(r, s.rtcInput); Rv(r, s.rtcInputBit); Rv(r, s.rtcInputPos);
    r.blob(s.rtcOutput, sizeof(s.rtcOutput)); Rv(r, s.rtcOutputBit); Rv(r, s.rtcOutputPos);
    Rv(r, s.rtcCurCmd); Rv(r, s.rtcStatus1); Rv(r, s.rtcStatus2);
    Rv(r, s.keyInput); Rv(r, s.extKeyInput); Rv(r, s.touching); Rv(r, s.touchX); Rv(r, s.touchY);
    r.blob(s.spuChan, sizeof(s.spuChan));
    Rv(r, s.spuOutWr); Rv(r, s.spuOutRd); Rv(r, s.spuSamples); Rv(r, s.spuMixAcc);
    Rv(r, s.saveCmd); Rv(r, s.saveWriteEnable); Rv(r, s.saveAddr); Rv(r, s.saveState);
    Rv(r, s.saveAddrLen); Rv(r, s.saveCnt); Rv(r, s.saveDummy); Rv(r, s.saveHoldPrev); Rv(r, s.saveAddrBytesCfg);
    r.blob(s.mainRAM, 0x400000);
    r.blob(s.dtcm9, sizeof(s.dtcm9));
    r.blob(s.wramShared, sizeof(s.wramShared));
    r.blob(s.wram7, sizeof(s.wram7));
    r.blob(s.vram, sizeof(s.vram));
    r.blob(s.pal, sizeof(s.pal));
    r.blob(s.oam, sizeof(s.oam));
    r.blob(s.bios9, sizeof(s.bios9));
    r.blob(s.bios7, sizeof(s.bios7));
    r.blob(s.io, sizeof(s.io));
    r.blob(s.ioB, sizeof(s.ioB));
    r.blob(s.io7, sizeof(s.io7));
    r.blob(s.lineReg, sizeof(s.lineReg));
    RCpu(r, s.cpu9); RCpu(r, s.cpu7);
    if (ver >= 2) r.blob(NDS::itcm9, sizeof(NDS::itcm9));
}

template <typename Self>
static void FinalizeNdsLoad(Self& s, u32 ver)
{
    ndshd::Invalidate(s);
    if (ver == 1 && RestoreLegacyItcm(s))
        LOGI("状态: 已从 ARM9 ROM 重建旧版快照缺失的静态 ITCM");
    if (ver == 1 && s.fifoCount[0] > 0 && s.fifoCount[0] <= 16 &&
        s.fifoCount[1] > 0 && s.fifoCount[1] <= 16) {
        for (int cpu = 0; cpu < 2; ++cpu) {
            if ((s.ipcFifoCtrl[cpu] & 0x8400) == 0x8400 && !(s.if_[cpu] & (1u << 18)))
                s.RaiseIRQ(cpu, 1u << 18);
        }
    }
    s.SetWRAMCnt(s.wramCnt);
    s.pal565Gen[0] = s.pal565Gen[1] = ~0ULL;
    s.oamBuckGen[0] = s.oamBuckGen[1] = ~0ULL;
    s.SyncTimerMask(0); s.SyncTimerMask(1);
    s.RemapVRAM();
    s.SPIReset(0); s.SPIReset(1);
}

}   // namespace

bool NDS::SaveState(const std::string& path, std::string& err)
{
    Writer w; w.f = FileOpenUTF8(path.c_str(), "wb");
    if (!w.f) { err = "无法创建状态文件"; return false; }
    WriteNdsBody(*this, w);
    if (fclose(w.f) != 0) w.ok = false;
    if (!w.ok) { err = "写入中断（磁盘满？）"; return false; }
    LOGI("状态: 已保存 %s（帧 %llu，含 4MB 主存 + 656KB VRAM）", path.c_str(), (unsigned long long)frameCount);
    return true;
}

bool NDS::SaveStateMem(std::vector<u8>& out)
{
    if (!mainRAM) return false;
    out.clear();
    out.reserve(5200000);
    Writer w; w.mem = &out;
    WriteNdsBody(*this, w);
    return w.ok && !out.empty();
}

bool NDS::LoadState(const std::string& path, std::string& err)
{
    Reader r; r.f = FileOpenUTF8(path.c_str(), "rb");
    if (!r.f) { err = "无法打开状态文件"; return false; }
    u32 magic = 0, ver = 0;
    Rv(r, magic); Rv(r, ver);
    if (magic != kMagic) { fclose(r.f); err = "不是本模拟器的状态文件"; return false; }
    if (ver != 1 && ver != kVer)     { fclose(r.f); err = "状态文件版本不兼容"; return false; }
    Reader layout;
    ReadNdsBody(*this, layout, ver);
    const long body = ftell(r.f);
    if (body < 0 || fseek(r.f, 0, SEEK_END) != 0 || ftell(r.f) < body + (long)layout.bytes ||
        fseek(r.f, body, SEEK_SET) != 0) {
        fclose(r.f);
        err = "状态文件不完整";
        return false;
    }
    ReadNdsBody(*this, r, ver);
    fclose(r.f);
    if (!r.ok) { err = "读取中断（文件损坏或不完整）"; return false; }
    FinalizeNdsLoad(*this, ver);
    LOGI("状态: 已载入 %s（回到帧 %llu）", path.c_str(), (unsigned long long)frameCount);
    return true;
}

bool NDS::LoadStateMem(const std::vector<u8>& in)
{
    if (!mainRAM || in.size() < 8) return false;
    Reader r; r.memPtr = in.data(); r.memLen = in.size();
    u32 magic = 0, ver = 0;
    Rv(r, magic); Rv(r, ver);
    if (!r.ok || magic != kMagic || (ver != 1 && ver != kVer)) return false;
    Reader layout;
    ReadNdsBody(*this, layout, ver);
    if (r.memPos + layout.bytes > r.memLen) return false;
    ReadNdsBody(*this, r, ver);
    if (!r.ok) return false;
    FinalizeNdsLoad(*this, ver);
    return true;
}
