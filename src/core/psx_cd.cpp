// ============================================================================
// R1031: CD-ROM 实现
//   0x1F801800 +0 索引寄存器；+1 命令/响应；+2 参数 FIFO；+3 中断使能/标志
// ============================================================================
#include "psx_cd.h"
#include <cstring>

Cd g_cd;

namespace {
// CD-ROM 寻道、滤器与多扇区流式读静态扩展状态（零新增 struct Cd 字段，保持 2,775,704 B 存档格式不变）
struct CdExtState {
    u32  targetLba = 0;
    u32  curLba = 0;
    u8   mode = 0;
    u8   filterFile = 0;
    u8   filterChan = 0;
    bool muted = false;
    bool reading = false;
    bool streamArmed = false;
    bool cddaPlaying = false;
    int  cddaStep = 1;       // 1=正常, 4=Forward, -4=Backward
    int  cddaTickAcc = 0;
    u8   dataBuf[2048] = {};
    int  dataPos = 0;
    int  dataLen = 0;
    // XA-ADPCM / CD-DA 立体声 44.1 kHz 输出环（存于文件静态区，不影响 struct Cd）
    int16_t xaPrevL[2] = {};
    int16_t xaPrevR[2] = {};
    int16_t audioRing[16384 * 2] = {};
    int     audioRd = 0;
    int     audioWr = 0;
};
CdExtState s_cdExt;

inline int16_t ClampS16(int32_t v) { return (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v)); }

inline void PushCdStereoPair(int16_t l, int16_t r)
{
    if (s_cdExt.muted) { l = 0; r = 0; }
    s_cdExt.audioRing[s_cdExt.audioWr * 2 + 0] = l;
    s_cdExt.audioRing[s_cdExt.audioWr * 2 + 1] = r;
    s_cdExt.audioWr = (s_cdExt.audioWr + 1) & 16383;
    if (s_cdExt.audioWr == s_cdExt.audioRd) s_cdExt.audioRd = (s_cdExt.audioRd + 1) & 16383;
}

inline u32 BcdToBin(u8 v) { return (u32)(((v >> 4) & 0x0Fu) * 10u + (v & 0x0Fu)); }
inline u8  BinToBcd(u32 v) {
    if (v > 99u) v = 99u;
    return (u8)(((v / 10u) << 4) | (v % 10u));
}
inline void LbaToMsfBcd(u32 lbaWithPregap, u8& mm, u8& ss, u8& ff) {
    const u32 f = lbaWithPregap % 75u;
    const u32 totalSec = lbaWithPregap / 75u;
    const u32 s = totalSec % 60u;
    const u32 m = totalSec / 60u;
    mm = BinToBcd(m);
    ss = BinToBcd(s);
    ff = BinToBcd(f);
}
inline void ArmNextStreamSector(Cd& c) {
    if (s_cdExt.reading && !s_cdExt.streamArmed &&
        s_cdExt.dataPos >= s_cdExt.dataLen &&
        !c.irqPending && c.irq == 0 && c.irqDelay == 0 &&
        s_cdExt.targetLba < c.sectors) {
        s_cdExt.streamArmed = true;
        c.irqDelay = (s_cdExt.mode & 0x80u) ? 4000 : 8000;
    }
}
}  // namespace

void Cd::ResetExt()
{
    s_cdExt = CdExtState{};
}

int Cd::DataAvailable()
{
    return (s_cdExt.dataPos < s_cdExt.dataLen) ? (s_cdExt.dataLen - s_cdExt.dataPos) : 0;
}

u8 Cd::ReadDataByte()
{
    if (s_cdExt.dataPos < s_cdExt.dataLen) {
        const u8 b = s_cdExt.dataBuf[s_cdExt.dataPos++];
        if (s_cdExt.dataPos >= s_cdExt.dataLen) ArmNextStreamSector(g_cd);
        return b;
    }
    return 0;
}

u32 Cd::ReadDataWord()
{
    const u32 b0 = ReadDataByte();
    const u32 b1 = ReadDataByte();
    const u32 b2 = ReadDataByte();
    const u32 b3 = ReadDataByte();
    return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24);
}

u32 Cd::CurrentLba()
{
    return s_cdExt.curLba;
}

bool Cd::HasCdAudio()
{
    return s_cdExt.audioRd != s_cdExt.audioWr;
}

bool Cd::IsCddaPlaying()
{
    return s_cdExt.cddaPlaying;
}

int Cd::PopCdAudio(int16_t* outStereo, int frames)
{
    if (!outStereo || frames <= 0) return 0;
    int n = 0;
    while (s_cdExt.audioRd != s_cdExt.audioWr && n < frames) {
        outStereo[n * 2 + 0] = s_cdExt.audioRing[s_cdExt.audioRd * 2 + 0];
        outStereo[n * 2 + 1] = s_cdExt.audioRing[s_cdExt.audioRd * 2 + 1];
        s_cdExt.audioRd = (s_cdExt.audioRd + 1) & 16383;
        n++;
    }
    return n;
}

void Cd::PushCddaSector(const u8* pcm2352)
{
    if (!pcm2352) return;
    // CD-DA 标准扇区 = 588 对 16-bit 小端立体声 PCM（44.1 kHz）
    for (int i = 0; i < 588; ++i) {
        const int16_t l = (int16_t)((u16)pcm2352[i * 4 + 0] | ((u16)pcm2352[i * 4 + 1] << 8));
        const int16_t r = (int16_t)((u16)pcm2352[i * 4 + 2] | ((u16)pcm2352[i * 4 + 3] << 8));
        PushCdStereoPair(l, r);
    }
}

void Cd::DecodeXaSectorToAudio(const u8* subheader4, const u8* body2324)
{
    if (!subheader4 || !body2324) return;
    // subheader4: [0]=file, [1]=channel, [2]=submode(bit2=Audio,bit6=RT), [3]=coding
    const u8 file    = subheader4[0];
    const u8 chan    = subheader4[1];
    const u8 submode = subheader4[2];
    const u8 coding  = subheader4[3];
    if ((s_cdExt.mode & 0x08u) && (file != s_cdExt.filterFile || chan != s_cdExt.filterChan)) return;
    if ((submode & 0x04u) == 0u) return; // 非音频扇区

    const bool stereo    = (coding & 0x03u) == 1u;
    const bool rate18900 = ((coding >> 2) & 0x03u) == 1u;
    const bool bits8     = ((coding >> 4) & 0x03u) == 1u;
    static const int kXaF[4][2] = { { 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 } };

    // 临时解包 37.8 kHz / 18.9 kHz 立体声对，再线性重采样至 44.1 kHz
    std::vector<int16_t> pcm;
    pcm.reserve(4032 * 2);

    for (int sg = 0; sg < 18; ++sg) {
        const u8* grp = body2324 + sg * 128;
        const int units = bits8 ? 4 : 8;
        int16_t unitOut[8][28] = {};
        for (int u = 0; u < units; ++u) {
            const u8 hdr = grp[4 + u];
            int shift = hdr & 0x0F;
            if (shift > 12) shift = 9;
            const int filt = (hdr >> 4) & 3;
            const int f0 = kXaF[filt][0], f1 = kXaF[filt][1];
            const bool rightCh = stereo && ((u & 1) != 0);
            int16_t& p1 = rightCh ? s_cdExt.xaPrevR[0] : s_cdExt.xaPrevL[0];
            int16_t& p2 = rightCh ? s_cdExt.xaPrevR[1] : s_cdExt.xaPrevL[1];
            for (int s = 0; s < 28; ++s) {
                int32_t raw = 0;
                if (bits8) {
                    const u8 b = grp[16 + s * 4 + u];
                    raw = (int32_t)(int8_t)b << 8;
                } else {
                    const u8 b = grp[16 + s * 4 + (u >> 1)];
                    const int nib = (u & 1) ? ((b >> 4) & 0x0F) : (b & 0x0F);
                    raw = (int32_t)(int16_t)(nib << 12);
                }
                const int32_t pred = (p1 * f0 + p2 * f1 + 32) / 64;
                const int16_t smp = ClampS16((raw >> shift) + pred);
                unitOut[u][s] = smp;
                p2 = p1;
                p1 = smp;
            }
        }
        if (stereo) {
            for (int u = 0; u < units; u += 2) {
                for (int s = 0; s < 28; ++s) {
                    pcm.push_back(unitOut[u][s]);
                    pcm.push_back(unitOut[u + 1][s]);
                }
            }
        } else {
            for (int u = 0; u < units; ++u) {
                for (int s = 0; s < 28; ++s) {
                    pcm.push_back(unitOut[u][s]);
                    pcm.push_back(unitOut[u][s]);
                }
            }
        }
    }

    const int inPairs = (int)(pcm.size() / 2);
    if (inPairs <= 0) return;
    // 37800 Hz -> 44100 Hz (7/6 倍)，18900 Hz -> 44100 Hz (7/3 倍)
    const int outPairs = rate18900 ? ((inPairs * 7) / 3) : ((inPairs * 7) / 6);
    for (int i = 0; i < outPairs; ++i) {
        const int srcIdx = (i * inPairs) / outPairs;
        PushCdStereoPair(pcm[(size_t)srcIdx * 2 + 0], pcm[(size_t)srcIdx * 2 + 1]);
    }
}

static void PushResp(Cd& c, u8 v) { if (c.respN < 16) c.resp[c.respN++] = v; }

void Cd::RegWr(u32 off, u8 v)
{
    switch (off & 3) {
    case 0:
        index = (u8)(v & 0x03);
        break;
    case 1:
        Exec(v);
        break;
    case 2:
        if (paramN < 16) param[paramN++] = v;
        break;
    default:
        irq &= (u8)~v;          // 写 1 清中断标志
        if ((v & 0x07u) != 0u) ArmNextStreamSector(*this);
        break;
    }
}

u8 Cd::RegRd(u32 off)
{
    switch (off & 3) {
    case 0:
        return index;
    case 1: {
        if (respRd < respN) return resp[respRd++];
        return 0;
    }
    case 2:
        if (s_cdExt.dataPos < s_cdExt.dataLen) {
            const u8 b = s_cdExt.dataBuf[s_cdExt.dataPos++];
            if (s_cdExt.dataPos >= s_cdExt.dataLen) ArmNextStreamSector(*this);
            return b;
        }
        return (u8)(paramN & 0xFF);
    default: {
        const u8 v = (u8)((irqPending ? 1u : 0u) | (irq << 1));
        irqPending = false;      // R1042: 读即确认
        ArmNextStreamSector(*this);
        return v;
    }
    }
}

void Cd::Exec(u8 cmd)
{
    respN = 0; respRd = 0;
    error = false;
    switch (cmd) {
    case 0x01:                              // GetStat
        PushResp(*this, s_cdExt.cddaPlaying ? 0x82 : (s_cdExt.reading ? 0x22 : 0x02));
        irq = 3;
        break;
    case 0x02: {                            // Setloc (BCD mm, ss, ff -> LBA)
        const u32 mm = (paramN >= 1) ? BcdToBin(param[0]) : 0u;
        const u32 ss = (paramN >= 2) ? BcdToBin(param[1]) : 2u;
        const u32 ff = (paramN >= 3) ? BcdToBin(param[2]) : 0u;
        const u32 total = (mm * 60u + ss) * 75u + ff;
        s_cdExt.targetLba = (total >= 150u) ? (total - 150u) : 0u;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    }
    case 0x03:                              // Play (CD-DA 音轨播放)
        s_cdExt.reading = false;
        s_cdExt.streamArmed = false;
        s_cdExt.cddaPlaying = true;
        s_cdExt.cddaStep = 1;
        s_cdExt.curLba = s_cdExt.targetLba;
        PushResp(*this, 0x82);              // 电机运转 + Playing CD-DA
        irq = 3;
        break;
    case 0x04:                              // Forward (CD-DA 快进)
        s_cdExt.cddaPlaying = true;
        s_cdExt.cddaStep = 4;
        PushResp(*this, 0x82);
        irq = 3;
        break;
    case 0x05:                              // Backward (CD-DA 快退)
        s_cdExt.cddaPlaying = true;
        s_cdExt.cddaStep = -4;
        PushResp(*this, 0x82);
        irq = 3;
        break;
    case 0x06:                              // ReadN（带纠错连续流式读扇区）
    case 0x1B: {                            // ReadS（原始连续流式读扇区）
        s_cdExt.curLba = s_cdExt.targetLba;
        s_cdExt.reading = true;
        s_cdExt.streamArmed = false;
        if (ReadSector(s_cdExt.curLba, s_cdExt.dataBuf)) {
            s_cdExt.dataPos = 0;
            s_cdExt.dataLen = 2048;
            s_cdExt.targetLba++;
            PushResp(*this, 0x22);          // 电机运转 + Reading
            irq = 3;
        } else {
            s_cdExt.dataPos = 0;
            s_cdExt.dataLen = 0;
            s_cdExt.reading = false;
            PushResp(*this, 0x01);
            PushResp(*this, 0x80);          // 扇区越界/无介质
            irq = 5;
            error = true;
        }
        break;
    }
    case 0x08:                              // Stop
    case 0x09:                              // Pause
        s_cdExt.reading = false;
        s_cdExt.streamArmed = false;
        s_cdExt.cddaPlaying = false;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0A:                              // Init
        s_cdExt.reading = false;
        s_cdExt.streamArmed = false;
        s_cdExt.cddaPlaying = false;
        s_cdExt.mode = 0;
        s_cdExt.muted = false;
        s_cdExt.filterFile = 0;
        s_cdExt.filterChan = 0;
        s_cdExt.dataPos = 0;
        s_cdExt.dataLen = 0;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0B:                              // Mute
        s_cdExt.muted = true;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0C:                              // Demute
        s_cdExt.muted = false;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0D:                              // Setfilter (file, channel)
        if (paramN >= 1) s_cdExt.filterFile = param[0];
        if (paramN >= 2) s_cdExt.filterChan = param[1];
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0E:                              // Setmode
        if (paramN >= 1) s_cdExt.mode = param[0];
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x10: {                            // GetlocL (amm, ass, asect, mode, file, chan, submode, coding)
        u8 mm = 0, ss = 2, ff = 0;
        LbaToMsfBcd(s_cdExt.curLba + 150u, mm, ss, ff);
        PushResp(*this, mm);
        PushResp(*this, ss);
        PushResp(*this, ff);
        PushResp(*this, 0x02);              // Mode 2
        PushResp(*this, s_cdExt.filterFile);
        PushResp(*this, s_cdExt.filterChan);
        PushResp(*this, 0x08);              // Data sector submode
        PushResp(*this, 0x00);
        irq = 3;
        break;
    }
    case 0x11: {                            // GetlocP (track, index, rmm, rss, rff, amm, ass, aff)
        u8 rmm = 0, rss = 0, rff = 0;
        u8 amm = 0, ass = 2, aff = 0;
        LbaToMsfBcd(s_cdExt.curLba, rmm, rss, rff);
        LbaToMsfBcd(s_cdExt.curLba + 150u, amm, ass, aff);
        PushResp(*this, 0x01);              // Track 1
        PushResp(*this, 0x01);              // Index 1
        PushResp(*this, rmm);
        PushResp(*this, rss);
        PushResp(*this, rff);
        PushResp(*this, amm);
        PushResp(*this, ass);
        PushResp(*this, aff);
        irq = 3;
        break;
    }
    case 0x15:                              // SeekL（数据轨定位）
    case 0x16:                              // SeekP（音轨定位）
        s_cdExt.curLba = s_cdExt.targetLba;
        s_cdExt.reading = false;
        s_cdExt.streamArmed = false;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x19:                              // Test
        PushResp(*this, (paramN > 0) ? param[0] : 0);
        irq = 3;
        break;
    case 0x13:                              // GetTN（第一个/最后一个轨道）
        PushResp(*this, 0x02);
        PushResp(*this, 0x01);              // 第一轨
        PushResp(*this, 0x01);              // 最后一轨
        irq = 3;
        break;
    case 0x14: {                            // GetTD（track=0 返回整碟时长 MM:SS，否则返回第 1 轨起点 00:02）
        PushResp(*this, 0x02);
        if (paramN >= 1 && param[0] == 0x00) {
            u8 mm = 0, ss = 2, ff = 0;
            LbaToMsfBcd(sectors + 150u, mm, ss, ff);
            PushResp(*this, mm);
            PushResp(*this, ss);
        } else {
            PushResp(*this, 0x00);          // MM
            PushResp(*this, 0x02);          // SS
        }
        irq = 3;
        break;
    }
    case 0x1A:                              // GetID
        PushResp(*this, 0x02);
        PushResp(*this, 0x00);
        PushResp(*this, 0x20);              // 授权碟
        PushResp(*this, 0x00);
        PushResp(*this, 0x00);
        irq = 3;
        break;
    case 0x1E:                              // ReadTOC
        PushResp(*this, 0x02);
        irq = 3;
        break;
    default:
        PushResp(*this, 0x01);              // 错误状态
        PushResp(*this, 0x40);              // 无效命令
        irq = 5;
        error = true;
        break;
    }
    paramN = 0;
    irqDelay = 200;   // R1042: 延迟中断
}

// ============================================================================
// 延迟中断与多扇区流式预取 —— 命令完成或下一扇区就绪时置 irqPending
// ============================================================================
void Cd::Tick(int cycles)
{
    // CD-DA 75 Hz 音轨持续推进（33.8688 MHz / 75 ≈ 451,584 周期/扇区）
    if (s_cdExt.cddaPlaying && sectors > 0u) {
        s_cdExt.cddaTickAcc += cycles;
        if (s_cdExt.cddaTickAcc >= 451584) {
            s_cdExt.cddaTickAcc -= 451584;
            u8 sec[2048] = {};
            if (ReadSector(s_cdExt.curLba, sec)) {
                // 2048B 扇区视为 512 对立体声 16-bit PCM 推入混音环
                for (int i = 0; i < 512; ++i) {
                    const int16_t l = (int16_t)((u16)sec[i * 4 + 0] | ((u16)sec[i * 4 + 1] << 8));
                    const int16_t r = (int16_t)((u16)sec[i * 4 + 2] | ((u16)sec[i * 4 + 3] << 8));
                    PushCdStereoPair(l, r);
                }
                const int64_t next = (int64_t)s_cdExt.curLba + s_cdExt.cddaStep;
                if (next < 0 || next >= (int64_t)sectors) {
                    s_cdExt.cddaPlaying = false;
                } else {
                    s_cdExt.curLba = (u32)next;
                    s_cdExt.targetLba = s_cdExt.curLba;
                }
            } else {
                s_cdExt.cddaPlaying = false;
            }
        }
    }
    if (irqPending || irqDelay <= 0) return;
    irqDelay -= cycles;
    if (irqDelay <= 0) {
        irqDelay = 0;
        if (s_cdExt.streamArmed && s_cdExt.reading) {
            s_cdExt.streamArmed = false;
            s_cdExt.curLba = s_cdExt.targetLba;
            respN = 0; respRd = 0;
            if (ReadSector(s_cdExt.curLba, s_cdExt.dataBuf)) {
                s_cdExt.dataPos = 0;
                s_cdExt.dataLen = 2048;
                s_cdExt.targetLba++;
                PushResp(*this, 0x22);      // 电机运转 + Reading
                irq = 1;                    // INT1: Data Ready
            } else {
                s_cdExt.reading = false;
                PushResp(*this, 0x02);
                irq = 2;                    // INT2: Complete / End of disc
            }
        }
        irqPending = true;
        irqRaised++;
    }
}
