#pragma once
// ============================================================================
// R1031: PS1 CD-ROM —— 最小通路
//   规格：PSX-SPX 的 CDROM 章节（0x1F801800 四个寄存器窗口）
//   本轮：索引/参数/响应 FIFO、GetStat、Test、GetTN、GetTD、GetID、读扇区
//   未实现（明确记录）：CD-DA 音频、XA-ADPCM、中断定时、双速切换
// ============================================================================
#include <cstdint>
#include <vector>
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;

struct Cd {
    // 3 字节索引 + 参数 FIFO + 响应 FIFO
    u8 index = 0;
    u8 param[16] = {};
    int paramN = 0;
    u8 resp[16] = {};
    int respN = 0;
    int respRd = 0;

    u8 irq = 0;          // IRQ 标志（bit0..2 = 原因）

    // R1042: 中断是**延迟**产生的 —— 命令完成后要过若干周期才真正触发
    int irqDelay = 0;        // 剩余周期
    bool irqPending = false; // 已到点、等待确认
    u32 irqRaised = 0;       // 统计共触发过几次（可观测）

    void Tick(int cycles);   // 由 CPU 每步调用
    bool error = false;

    // 介质：直接给一块 2048 字节/扇区的镜像
    std::vector<u8> image;
    u32 sectors = 0;

    void Reset() {
        index = 0; paramN = respN = respRd = 0;
        irq = 0; error = false;
        irqDelay = 0; irqPending = false; irqRaised = 0;
        for (int i = 0; i < 16; i++) { param[i] = 0; resp[i] = 0; }
        ResetExt();
    }

    // R1866: 真机 CD-ROM 寻道/读扇区/DMA3 静态扩展接口（零新增 struct Cd 成员）
    static void ResetExt();
    static int  DataAvailable();
    static u8   ReadDataByte();
    static u32  ReadDataWord();
    static u32  CurrentLba();
    // Step 3: CD-DA 音轨与 XA-ADPCM 语音解码输出（零新增 struct Cd 成员，保持 2,775,704 B 存档格式不变）
    static void DecodeXaSectorToAudio(const u8* subheader4, const u8* body2324);
    static void PushCddaSector(const u8* pcm2352);
    static bool HasCdAudio();
    static int  PopCdAudio(int16_t* outStereo, int frames);
    static bool IsCddaPlaying();

    void SetImage(const u8* data, size_t size) {
        image.assign(data, data + size);
        sectors = (u32)(size / 2048);
    }

    // 由 Psx 的 IO 写入调用
    void RegWr(u32 off, u8 v);
    u8   RegRd(u32 off);

    // 执行一条命令（参数已进 FIFO）
    void Exec(u8 cmd);

    bool ReadSector(u32 lba, u8* out2048) const {
        if (lba >= sectors) return false;
        for (int i = 0; i < 2048; i++) out2048[i] = image[lba * 2048u + (u32)i];
        return true;
    }
};

extern Cd g_cd;
