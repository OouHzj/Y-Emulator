// ============================================================================
// R1031: CD-ROM 实现
//   0x1F801800 +0 索引寄存器；+1 命令/响应；+2 参数 FIFO；+3 中断使能/标志
// ============================================================================
#include "psx_cd.h"
#include <cstring>

Cd g_cd;

namespace {
// R1866: CD-ROM 寻道与扇区数据 FIFO 静态扩展状态（零新增 struct Cd 字段）
struct CdExtState {
    u32  targetLba = 0;
    u32  curLba = 0;
    u8   mode = 0;
    bool reading = false;
    u8   dataBuf[2048] = {};
    int  dataPos = 0;
    int  dataLen = 0;
};
CdExtState s_cdExt;

inline u32 BcdToBin(u8 v) { return (u32)(((v >> 4) & 0x0Fu) * 10u + (v & 0x0Fu)); }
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
        return s_cdExt.dataBuf[s_cdExt.dataPos++];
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
        if (s_cdExt.dataPos < s_cdExt.dataLen) return s_cdExt.dataBuf[s_cdExt.dataPos++];
        return (u8)(paramN & 0xFF);
    default: {
        const u8 v = (u8)((irqPending ? 1u : 0u) | (irq << 1));
        irqPending = false;      // R1042: 读即确认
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
        PushResp(*this, s_cdExt.reading ? 0x22 : 0x02);   // 有盘、就绪/读盘中
        irq = 3;
        break;
    case 0x02: {                            // R1866: Setloc (BCD mm, ss, ff -> LBA)
        const u32 mm = (paramN >= 1) ? BcdToBin(param[0]) : 0u;
        const u32 ss = (paramN >= 2) ? BcdToBin(param[1]) : 2u;
        const u32 ff = (paramN >= 3) ? BcdToBin(param[2]) : 0u;
        const u32 total = (mm * 60u + ss) * 75u + ff;
        s_cdExt.targetLba = (total >= 150u) ? (total - 150u) : 0u;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    }
    case 0x06:                              // R1866: ReadN（带纠错流式读扇区）
    case 0x1B: {                            // R1866: ReadS（原始流式读扇区）
        s_cdExt.curLba = s_cdExt.targetLba;
        s_cdExt.reading = true;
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
    case 0x08:                              // R1866: Stop
    case 0x09:                              // R1866: Pause
        s_cdExt.reading = false;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0A:                              // R1866: Init
        s_cdExt.reading = false;
        s_cdExt.mode = 0;
        s_cdExt.dataPos = 0;
        s_cdExt.dataLen = 0;
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x0E:                              // R1866: Setmode
        if (paramN >= 1) s_cdExt.mode = param[0];
        PushResp(*this, 0x02);
        irq = 3;
        break;
    case 0x15:                              // R1866: SeekL（数据轨定位）
    case 0x16:                              // R1866: SeekP（音轨定位）
        s_cdExt.curLba = s_cdExt.targetLba;
        s_cdExt.reading = false;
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
    case 0x14:                              // GetTD（某轨起点）
        PushResp(*this, 0x02);
        PushResp(*this, 0x00);              // MM
        PushResp(*this, 0x02);              // SS
        irq = 3;
        break;
    case 0x1A:                              // GetID
        PushResp(*this, 0x02);
        PushResp(*this, 0x00);
        PushResp(*this, 0x20);              // 授权碟
        PushResp(*this, 0x00);
        PushResp(*this, 0x00);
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
// R1042: 延迟中断 —— 命令完成时只排程，过 200 周期才置 irqPending
// ============================================================================
void Cd::Tick(int cycles)
{
    if (irqPending || irqDelay <= 0) return;
    irqDelay -= cycles;
    if (irqDelay <= 0) {
        irqDelay = 0;
        irqPending = true;
        irqRaised++;
    }
}
