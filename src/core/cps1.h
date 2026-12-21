// ============================================================================
// cps1.h —— ★ R578：CPS1（Capcom System 1，街机）核心（多机种第十二核）
//
// 规格 = tools/ref/cps1.cpp + cps1_v.cpp（MAME master 原文）+ cps1_notes.md 定案：
//   · 68K @10MHz（Musashi 复用，经 g_m68kAlt 钩子）+ Z80 @3.58MHz（复用自研）+ YM2151/OKI（后续轮）。
//   · 68K 总线：0x000000-3FFFFF ROM | 0x800000-800007 IN1 | 0x800018+ DSW |
//     0x800100-80013F CPS-A（滚动/基址，0x40 字）| 0x800140+ CPS-B（后续轮）|
//     0x900000-92FFFF GFX RAM（192KB：调色板/OBJ/三层图，基址由 CPS-A 寄存器×256 动态指定）|
//     0xFF0000-FFFFFF 主 RAM 64KB。
//   · 调色板：每项 16 位 = 亮度(bit12-15) + R(bit8-11) + G(bit4-7) + B(bit0-3)；
//     bright=0xF+(v>>12)*2；r=((v>>8)&F)*0x11*bright/0x2D；6 页×0x200 项共 0xC00。
//   · 图块 4bpp：32 位字内**每字节一平面、bit7=px0**（大端字）；行距=8B(8x8)/8B(16x16)/16B(32x32)；
//     8x8 瓦片=64B 且 **gfxset 交替**（tile_index bit5=0 用行字 0、=1 用行字 1）；
//     16x16=128B（px0-7=字0、px8-15=字1）；32x32=512B（4 字/行）。
//   · 层瓦片条目（scroll RAM，2 字/瓦片）：字0=tile 号（层3 &0x3FFF）；字1=attr：
//     bit0-4 调色板（层段基：L1 +0x20 / L2 +0x40 / L3 +0x80）、bit5-6 TILE_FLIPYX、bit7-8 group。
//   · 精灵（OBJ 8B/项）：x y tile attr；attr bit0-4 调色板、bit5 X 翻、bit6 Y 翻、
//     bit8-11 X 块尺寸、bit12-15 Y 块尺寸、**0xFF00=表尾**。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"
#include "md_z80.h"          // ★ R579：Z80 复用（MD 侧自研）
#include "opm_wrap.h"        // ★ R583：Nuked-OPM（YM2151）
#include "okim6295.h"        // ★ R584：OKI MSM6295（最小 ADPCM 模型）
#include <string>
#include <vector>

class CPS1 {
public:
    // ---- 68K 主 RAM / GFX RAM / 寄存器 ----
    std::vector<u8> rom;            // 68K 程序 ROM（0x000000-3FFFFF）
    std::vector<u8> gfxRom;         // 图块 ROM（4bpp；考卷/harness 注入或文件 "+gfx" 追加——后续轮）
    u8  mainRam[0x10000] = {};      // 0xFF0000-FFFFFF 64KB
    u8  gfxRam[0x30000] = {};       // 0x900000-92FFFF 192KB（调色板/OBJ/层图动态分区）
    u16 cpsA[0x40] = {};            // CPS-A 寄存器（0x800100+，字）
    u16 fbCps[384 * 224] = {};      // 帧缓冲（RGB565）
    u32 pal565[0xC00] = {};         // 调色板 → 565 缓存（6 页×0x200）
    u16 in1 = 0xFFFF, dip = 0xFFFF;   // ★ R596：手柄/DIP（低有效）
    // CPS-A 寄存器下标（cps1.h 定案；/2 后的数组下标）
    static const int A_OBJ_BASE = 0x00 / 2, A_SC1_BASE = 0x02 / 2, A_SC2_BASE = 0x04 / 2,
                     A_SC3_BASE = 0x06 / 2, A_OTHER_BASE = 0x08 / 2, A_PAL_BASE = 0x0A / 2,
                     A_SC1_X = 0x0C / 2, A_SC1_Y = 0x0E / 2, A_SC2_X = 0x10 / 2, A_SC2_Y = 0x12 / 2,
                     A_SC3_X = 0x14 / 2, A_SC3_Y = 0x16 / 2, A_VIDEOCTL = 0x22 / 2;

    int frame = 0;
    std::string romPath, title;

    // ---- ★ R579：Z80 音频（sub_map 定案）----
    Z80  z80;                       // @3.579545MHz
    std::vector<u8> z80Rom;         // 0x0000-0xBFFF（前 0x8000 固定 + 0x4000 bank 窗）
    u8   z80Ram[0x800] = {};        // 0xD000-0xD7FF
    u8   soundLatch = 0;            // 68K 写 0x800180（字节 lane）→ Z80 @0xF008 读
    u8   ym2151Regs[0x100] = {};    // 寄存器窗（R579 骨架：写存读回，FM 合成后续轮）
    u8   z80Bank = 0;               // 0xF004 写（bank 切换位）
    // YM2151 骨架：地址 0xF000=寄存器选择、0xF001=数据写
    u8   Z80Rd(u16 a);
    void Z80Wr(u16 a, u8 v);
    // ---- ★ R583：YM2151（Nuked-OPM）----
    OpmWrap opm;
    short opmOut[8192 * 2] = {};    // 输出环（单声道复制到立体声对）
    int opmWr = 0, opmRd = 0;
    long opmTotal = 0;
    double opmAccum = 0;            // OPM 时钟（3.579545MHz）→ 35795Hz 降采样
    static const int kCps1SndRate = 35795;
    void OpmStep(int clocks);       // Z80 时钟喂 OPM；降采样进环
    // ---- ★ R584：OKI MSM6295（最小 ADPCM）----
    Okim6295 oki;
    std::vector<u8> okiRom;         // 采样 ROM（harness 注入）
    short okiOut[8192 * 2] = {};
    int okiWr = 0, okiRd = 0;
    long okiTotal = 0;
    double okiAccum = 0;            // 1MHz 源 → 35795Hz 降采样
    void OkiStep(int clocks);       // 源时钟 1MHz（16MHz/4/4）

    bool LoadROM(const std::string& path, std::string& err);
    bool LoadZ80ROM(const std::string& path, std::string& err);   // ★ R579：音频 ROM（单独文件）
    void Reset();
    bool SerializeState(std::vector<u8>& io, bool save);   // ★ R598
    void RunFrame();

    // ================= ★ R1367：中断（此前 irq/interrupt 计数为 0）=================
    //   真机 CPS1：CPS-A 在 VBlank 拉 IRQ（级别 1），游戏写 $800030 应答。
    u8   irqEnable  = 1;             // bit0 = VBlank 使能（默认开）
    u8   irqPending = 0;
    u64  irqVblankCount = 0;
    u64  irqAckCount = 0;
    void IrqTick();                  // 每帧调用（VBlank 触发）
    void IrqAck();                   // 应答（清挂起 + 清 68K 侧）
    void IrqSetEnable(u8 e) { irqEnable = e; }
    bool IrqPending() const { return (irqPending & irqEnable) != 0; }                // R578：渲染（68K 执行经 Musashi，声音后续轮）
    // 68K 总线（大端 16 位为主）
    u8   Rd8(u32 a);
    u16  Rd16(u32 a);
    u32  Rd32(u32 a);
    void Wr8(u32 a, u8 v);
    void Wr16(u32 a, u16 v);
    void Wr32(u32 a, u32 v);
    // 渲染
    void BuildPalette();            // gfxram 调色板区 → pal565（cps1_build_palette 同式）
    void RenderFrame();             // 三层滚动 + 精灵（R578：L1/L2/L3 + 精灵基础）
    // 图块像素：layer 0/1/2 = 8x8/16x16/32x32；code 瓦片号；px,py 0..size-1；返回 4bpp 色 0-15
    u8   TilePix(int layer, u32 code, int px, int py) const;

    // ---- 金手指（码地址 = 68K 24 位总线）----
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;
};
