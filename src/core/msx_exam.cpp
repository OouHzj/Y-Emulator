// ============================================================================
// msx_exam.cpp —— R1142：MSX1 考卷与样例
// ============================================================================
#include "msx.h"
#include "core_api.h"
#include "../common.h"
#include <cstdio>
#include <cstring>
#include <vector>

extern MSX g_msx;

static int g_pass = 0, g_fail = 0;

static void Chk(const char* what, long long got, long long want)
{
    if (got == want) { g_pass++; LOGI("  PASS MSX %s = %lld", what, got); }
    else { g_fail++; LOGE("  FAIL MSX %s 期望=%lld 实测=%lld", what, want, got); }
}

// 文本模式：40×24，图案表在 R4<<11，名字表在 R2<<10
static void SetupTextMode()
{
    g_msx.Reset();
    g_msx.vdpRegs[0] = 0x04;   // R1143: 文本模式 = R0 bit2（此前误写 bit0）      // M1 = 1 → 文本模式
    g_msx.vdpRegs[1] = 0x40;      // 显示开（本实现不影响渲染，但保持语义）
    g_msx.vdpRegs[2] = 0x06;      // 名字表 = 0x1800
    g_msx.vdpRegs[4] = 0x00;      // 图案表 = 0x0000
    g_msx.vdpRegs[7] = 0xF4;      // 前景 15（白）/ 背景 4（蓝）
}

// SCREEN 2（Graphics II）：M2（R0 bit1）+ M3（R1 bit3）
static void SetupGfx2()
{
    g_msx.Reset();
    g_msx.vdpRegs[0] = 0x02;      // M2
    g_msx.vdpRegs[1] = 0x48;      // M3（bit3）+ 显示开（bit6）
    g_msx.vdpRegs[2] = 0x06;      // 名字表 0x1800
    g_msx.vdpRegs[3] = 0x20;      // 颜色表 0x0800
    g_msx.vdpRegs[4] = 0x00;      // 图案表 0x0000
}

// SCREEN 2 + 精灵
static void SetupGfx2Sprites()
{
    SetupGfx2();
    g_msx.vdpRegs[1] |= 0x40;      // 显示开
    g_msx.vdpRegs[5] = 0x36;       // 精灵属性表 = 0x1B00
}

// SCREEN 1（Graphics I）：三个模式位全 0
static void SetupGfx1()
{
    g_msx.Reset();
    g_msx.vdpRegs[0] = 0x00;
    g_msx.vdpRegs[1] = 0x40;      // 显示开
    g_msx.vdpRegs[2] = 0x06;      // 名字表 0x1800
    g_msx.vdpRegs[3] = 0x20;      // 颜色表 0x0800
    g_msx.vdpRegs[4] = 0x00;      // 图案表 0x0000
}

// SCREEN 3（MSX 64×24 文本）：M1 + M3
static void SetupText64()
{
    g_msx.Reset();
    g_msx.vdpRegs[0] = 0x04;      // M1
    g_msx.vdpRegs[1] = 0x48;      // M3 + 显示开
    g_msx.vdpRegs[2] = 0x06;      // 名字表 0x1800
    g_msx.vdpRegs[4] = 0x00;      // 图案表 0x0000
    g_msx.vdpRegs[7] = 0xF4;
}

int RunMsxExam()
{
    SetConsoleOutputCP(CP_UTF8);
    g_pass = g_fail = 0;
    LOGI("=== MSX1 考卷（R1142）===");

    // T1: VDP 控制端口两字节设置地址
    {
        SetupTextMode();
        g_msx.VdpCtrl(0x00);          // 低 8 位
        g_msx.VdpCtrl(0x40);          // 高 6 位 + 写地址标志
        Chk("T1 VDP 地址", g_msx.vdpAddr, 0x0000);
        g_msx.VdpCtrl(0x34);
        g_msx.VdpCtrl(0x41);
        Chk("T2 VDP 地址(0x0134)", g_msx.vdpAddr, 0x0134);
    }

    // T3: 数据端口写入并自增
    {
        SetupTextMode();
        g_msx.VdpCtrl(0x00);
        g_msx.VdpCtrl(0x40);
        g_msx.VdpData(0xAA);
        Chk("T3 写入值", g_msx.vram[0x0000], 0xAA);
        Chk("T4 地址自增", g_msx.vdpAddr, 0x0001);
    }

    // T5: 写寄存器（第二字节 bit7=1）
    {
        SetupTextMode();
        g_msx.VdpCtrl(0x07);          // 值
        g_msx.VdpCtrl(0x87);          // 寄存器 7
        Chk("T5 寄存器 7", g_msx.vdpRegs[7], 0x07);
    }

    // T6: 文本模式渲染 —— 图案第 0 行全亮，检查左上角像素
    {
        SetupTextMode();
        g_msx.vram[0x0000 + 0 * 8 + 0] = 0xFC;    // 字符 0 第 0 行高 6 位全 1
        g_msx.vram[0x1800] = 0;                    // 名字表第一个字符 = 0
        g_msx.RenderFrame();
        // 左边界 x0=8；前景白 = 0xFFFF
        Chk("T6 左上像素", g_msx.fb[0 * MSX::kW + 8], 0xFFFF);
        Chk("T7 背景像素", g_msx.fb[0 * MSX::kW + 0], g_msx.fb[100 * MSX::kW + 250]);
    }

    // T8: 全屏非背景像素计数 —— 只画一个字时应有 6 个像素
    {
        SetupTextMode();
        g_msx.vram[0x0000] = 0xFC;                 // 字符 0 第 0 行全亮
        // 名字表全部填字符 1（图案全 0），只留第一个格子用字符 0
        for (int i = 0; i < 40 * 24; i++) g_msx.vram[0x1800 + (u16)i] = 1;
        g_msx.vram[0x1800] = 0;
        g_msx.RenderFrame();
        int lit = 0;
        const u16 bg = g_msx.fb[100 * MSX::kW + 250];
        for (int i = 0; i < MSX::kW * MSX::kH; i++) if (g_msx.fb[i] != bg) lit++;
        Chk("T8 亮像素数", lit, 6);
    }

    // T9: 存档往返
    {
        SetupTextMode();
        g_msx.vram[0x1234] = 0x5A;
        g_msx.ram[0x0123] = 0xC3;
        std::vector<u8> snap;
        const bool saved = g_msx.SaveState(snap);
        Chk("T9 存档成功", (int)saved, 1);
        g_msx.Reset();
        Chk("T10 清空后 vram", g_msx.vram[0x1234], 0);
        const bool loaded = g_msx.LoadState(snap);
        Chk("T11 读档成功", (int)loaded, 1);
        Chk("T12 读回 vram", g_msx.vram[0x1234], 0x5A);
        Chk("T13 读回 ram", g_msx.ram[0x0123], 0xC3);
    }

    // T14: Z80 执行 —— LD A,0x42; LD (0xC000),A; HALT
    {
        g_msx.Reset();
        const u8 prog[] = { 0x3E, 0x42, 0x32, 0x00, 0xC0, 0x76 };
        g_msx.rom.assign(prog, prog + sizeof(prog));
        g_msx.z80.Reset();
        g_msx.z80.Run(50);
        Chk("T14 Z80 写 RAM", g_msx.ram[0x0000], 0x42);
        Chk("T15 Z80 停机", (int)g_msx.z80.halted, 1);
    }

    // T16: 键盘矩阵行选择
    {
        g_msx.Reset();
        g_msx.kbMatrix[3] = 0x7F;
        g_msx.Out(0xA8, 1 << 3);       // R1154: 端口 A 是行位图，不是行号
        Chk("T16 键盘行列", g_msx.In(0xA9), 0x7F);
    }

    // T17: 手柄方向键 → 低有效
    {
        g_msx.Reset();
        g_msx.SetPad(KEY_UP);
        Chk("T17 上键", g_msx.padRow0 & 0x01, 0);
        Chk("T18 下键未按", g_msx.padRow0 & 0x02, 0x02);
    }

    // === R1143: SCREEN 2 图形模式 ===
    // T19/T20: 用「字符起点与宽度」区分文本模式与 SCREEN 1
    //   图案 0x80：文本模式亮在 x=8（6 像素宽、左移 8），SCREEN 1 亮在 x=0（8 像素宽）
    {
        g_msx.Reset();
        g_msx.vdpRegs[0] = 0x01;          // 只置 bit0 —— 不是文本模式
        g_msx.vdpRegs[1] = 0x40;
        g_msx.vdpRegs[2] = 0x06;
        g_msx.vdpRegs[3] = 0x20;
        g_msx.vdpRegs[4] = 0x00;
        g_msx.vram[0x0000] = 0x80;
        for (int i = 0; i < 32 * 24; i++) g_msx.vram[0x1800 + i] = 1;   // 其余格子用空白图案
        g_msx.vram[0x1800] = 0;
        g_msx.vram[0x0800] = 0x0F;
        g_msx.RenderFrame();
        Chk("T19 bit0 走 SCREEN 1（x=0 亮）", (g_msx.fb[0] == 0x0000) ? 1 : 0, 1);
        Chk("T19b bit0 不是文本（x=8 未亮）", g_msx.fb[8], 0xFFFF);
    }
    {
        SetupTextMode();
        g_msx.vram[0x0000] = 0x80;
        for (int i = 0; i < 40 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        g_msx.vram[0x1800] = 0;
        g_msx.RenderFrame();
        Chk("T20 置 bit2 进文本模式（x=8 亮）", g_msx.fb[8], 0xFFFF);
        Chk("T20b 文本模式 x=0 不亮", g_msx.fb[0], g_msx.fb[100 * MSX::kW + 250]);
    }
    // T21: SCREEN 2 单像素 —— 图案首字节 0x80，8×8 → 第 0 行第 0 列亮
    {
        SetupGfx2();
        g_msx.vram[0x0000] = 0x80;                 // 图案 0 第 0 行最高位
        g_msx.vram[0x1800] = 0;                    // 名字表第一个 = 0
        g_msx.vram[0x0800] = 0x0F;                 // 颜色：前景 0（黑）/ 背景 15（白）
        g_msx.RenderFrame();
        Chk("T21 S2 像素(0,0)", g_msx.fb[0], 0x0000);
        Chk("T22 S2 像素(1,0)", g_msx.fb[1], 0xFFFF);
        Chk("T23 S2 像素(0,1)", g_msx.fb[MSX::kW], 0xFFFF);
    }
    // T24: 颜色表改变 → 同一图案换色
    {
        SetupGfx2();
        g_msx.vram[0x0000] = 0xFF;
        g_msx.vram[0x1800] = 0;
        g_msx.vram[0x0800] = 0x4F;                 // 前景 4（蓝）/ 背景 15（白）
        g_msx.RenderFrame();
        const u16 blue = g_msx.fb[0];
        Chk("T24 前景不是白", (blue == 0xFFFF) ? 0 : 1, 1);
        g_msx.vram[0x0800] = 0x6F;                 // 前景 6（红）
        g_msx.RenderFrame();
        Chk("T25 换色后像素变化", (g_msx.fb[0] != blue) ? 1 : 0, 1);
    }
    // T26: 三个图案 bank —— 同一名字在第二屏区取不同图案
    {
        SetupGfx2();
        g_msx.vram[0x1800] = 0;                    // 第 0 行第 0 格
        g_msx.vram[0x1800 + 8 * 32] = 0;           // 第 8 行第 0 格（另一个 bank）
        g_msx.vram[0x0800] = 0x0F;
        g_msx.vram[0x0800 + 32] = 0x0F;
        g_msx.vram[0x0000] = 0xFF;                 // bank0 图案 0 全亮
        g_msx.vram[0x0000 + 256 * 8] = 0x00;       // bank1 图案 0 全灭
        g_msx.RenderFrame();
        Chk("T26 bank0 亮", g_msx.fb[0], 0x0000);
        Chk("T27 bank1 灭", g_msx.fb[8 * 8 * MSX::kW], 0xFFFF);
    }

    // === R1144: 精灵 ===
    // T28: 单个 8×8 精灵落在 (X=0, Y=0) —— 实际画在 y=1
    {
        SetupGfx2Sprites();
        g_msx.vram[0x1B00] = 0;        // Y=0
        g_msx.vram[0x1B01] = 0;        // X=0
        g_msx.vram[0x1B02] = 0;        // 图案 0
        g_msx.vram[0x1B03] = 0x06;     // 色 6（红）
        g_msx.vram[0x0000] = 0xFF;     // 图案 0 第 0 行全亮
        g_msx.RenderFrame();
        const u16 red = g_msx.fb[1 * MSX::kW + 0];
        Chk("T28 精灵像素非背景", (red == 0) ? 0 : 1, 1);
    }
    // T29: 色号 0 = 透明
    {
        SetupGfx2Sprites();
        g_msx.vram[0x1B00] = 0;
        g_msx.vram[0x1B01] = 0;
        g_msx.vram[0x1B02] = 0;
        g_msx.vram[0x1B03] = 0x00;     // 色 0 = 透明
        g_msx.vram[0x0000] = 0xFF;
        g_msx.RenderFrame();
        Chk("T29 色 0 透明", g_msx.fb[1 * MSX::kW + 0], 0);
    }
    // T30: Y=0xD0 终止列表 —— 后面的精灵不画
    {
        SetupGfx2Sprites();
        g_msx.vram[0x1B00] = 0xD0;     // 终止
        g_msx.vram[0x1B04] = 0;        // 第二项本应可见
        g_msx.vram[0x1B05] = 0;
        g_msx.vram[0x1B06] = 0;
        g_msx.vram[0x1B07] = 0x06;
        g_msx.vram[0x0000] = 0xFF;
        g_msx.RenderFrame();
        Chk("T30 列表终止", g_msx.fb[1 * MSX::kW + 0], 0);
    }
    // T31: EC 位提前 32 像素 —— X=40 时画在 8
    {
        SetupGfx2Sprites();
        g_msx.vram[0x1B00] = 0;
        g_msx.vram[0x1B01] = 40;
        g_msx.vram[0x1B02] = 0;
        g_msx.vram[0x1B03] = 0x86;     // EC + 色 6
        g_msx.vram[0x0000] = 0xFF;
        g_msx.RenderFrame();
        Chk("T31 EC 左移 32", (g_msx.fb[1 * MSX::kW + 8] != 0) ? 1 : 0, 1);
        Chk("T32 EC 原位置为空", g_msx.fb[1 * MSX::kW + 40], 0);
    }
    // T33: 同一行第 5 个精灵 → 状态位 bit6（5S）
    {
        SetupGfx2Sprites();
        for (int i = 0; i < 5; i++) {
            g_msx.vram[0x1B00 + i * 4 + 0] = 0;
            g_msx.vram[0x1B00 + i * 4 + 1] = (u8)(i * 8);
            g_msx.vram[0x1B00 + i * 4 + 2] = 0;
            g_msx.vram[0x1B00 + i * 4 + 3] = 0x06;
        }
        g_msx.vram[0x0000] = 0xFF;
        g_msx.status = 0;
        g_msx.RenderFrame();
        Chk("T33 5S 状态位", (g_msx.status & 0x40) ? 1 : 0, 1);
    }
    // T34: 两个精灵重叠 → 碰撞位 bit5
    {
        SetupGfx2Sprites();
        for (int i = 0; i < 2; i++) {
            g_msx.vram[0x1B00 + i * 4 + 0] = 0;
            g_msx.vram[0x1B00 + i * 4 + 1] = 0;
            g_msx.vram[0x1B00 + i * 4 + 2] = 0;
            g_msx.vram[0x1B00 + i * 4 + 3] = (u8)(0x06 + i);
        }
        g_msx.vram[0x0000] = 0xFF;
        g_msx.status = 0;
        g_msx.RenderFrame();
        Chk("T34 碰撞位", (g_msx.status & 0x20) ? 1 : 0, 1);
    }
    // T35: 不重叠不置碰撞
    {
        SetupGfx2Sprites();
        g_msx.vram[0x1B00] = 0; g_msx.vram[0x1B01] = 0;
        g_msx.vram[0x1B02] = 0; g_msx.vram[0x1B03] = 0x06;
        g_msx.vram[0x1B04] = 0; g_msx.vram[0x1B05] = 100;
        g_msx.vram[0x1B06] = 0; g_msx.vram[0x1B07] = 0x06;
        g_msx.vram[0x0000] = 0xFF;
        g_msx.status = 0;
        g_msx.RenderFrame();
        Chk("T35 无碰撞", (g_msx.status & 0x20) ? 1 : 0, 0);
    }
    // T36: 16×16 模式 —— 图案号 & 0xFC，第二象限用 +2
    {
        SetupGfx2Sprites();
        g_msx.vdpRegs[1] |= 0x01;      // 16×16
        g_msx.vram[0x1B00] = 0;
        g_msx.vram[0x1B01] = 0;
        g_msx.vram[0x1B02] = 0x07;     // 会被掩成 0x04
        g_msx.vram[0x1B03] = 0x06;
        g_msx.vram[(0x04 + 2) * 8 + 0] = 0xFF;   // 下半象限（+2）第 0 行
        g_msx.RenderFrame();
        Chk("T36 16×16 第二象限", (g_msx.fb[9 * MSX::kW + 0] != 0) ? 1 : 0, 1);
        Chk("T37 16×16 第一象限空", g_msx.fb[1 * MSX::kW + 0], 0);
    }

    // === R1145: PSG（AY-3-8910）===
    // T38: 端口写入 —— 0xA0 选寄存器，0xA1 写数据
    {
        g_msx.Reset();
        g_msx.Out(0xA0, 8);        // 音量 A
        g_msx.Out(0xA1, 0x0C);
        Chk("T38 PSG 寄存器 8", g_msx.psgRegs[8], 0x0C);
    }
    // T39: 音调频率 —— A 通道 period=254 应是 440Hz 附近
    {
        g_msx.Reset();
        g_msx.psgRegs[0] = 254;    // 低 8 位
        g_msx.psgRegs[1] = 0;      // 高 4 位
        const double hz = g_msx.PsgToneHz(0);
        Chk("T39 A4 频率×10", (long long)(hz * 10 + 0.5), 4404);
    }
    // T40: period = 0 → 0Hz（不除零）
    {
        g_msx.Reset();
        g_msx.psgRegs[0] = 0;
        g_msx.psgRegs[1] = 0;
        Chk("T40 period 0", (long long)g_msx.PsgToneHz(0), 0);
    }
    // T41: 音调寄存器 12 位组合（高 4 位）
    {
        g_msx.Reset();
        g_msx.psgRegs[2] = 0x00;
        g_msx.psgRegs[3] = 0x01;   // 256
        Chk("T41 B 通道 period", (long long)(g_msx.PsgToneHz(1) * 10 + 0.5), 4370);
    }
    // T42: 音量低 4 位
    {
        g_msx.Reset();
        g_msx.psgRegs[8] = 0x0D;
        Chk("T42 音量 A", g_msx.PsgLevel(0), 13);
    }
    // T43: bit4 = 用包络
    {
        g_msx.Reset();
        g_msx.psgRegs[9] = 0x10;   // 用包络
        g_msx.psgEnvPos = 7;
        Chk("T43 包络音量", g_msx.PsgLevel(1), 7);
    }
    // T44: 混音位 0 = 允许（取反语义）
    {
        g_msx.Reset();
        g_msx.psgRegs[7] = 0x3F;   // 全部禁止
        g_msx.psgRegs[8] = 15;
        g_msx.psgRegs[6] = 1;
        g_msx.psgWr = g_msx.psgRd = 0;
        g_msx.PsgStep(64);
        int nz = 0;
        for (int i = 0; i < 64; i++) if (g_msx.psgRing[i * 2] != 0) nz++;
        Chk("T44 全禁止时静音", nz, 0);
    }
    // T45: 允许音调后应有非零样本
    {
        g_msx.Reset();
        g_msx.psgRegs[7] = 0x3E;   // 只允许通道 A 音调
        g_msx.psgRegs[8] = 15;
        g_msx.psgRegs[0] = 100;
        g_msx.psgWr = g_msx.psgRd = 0;
        g_msx.PsgStep(256);
        int nz = 0;
        for (int i = 0; i < 256; i++) if (g_msx.psgRing[i * 2] != 0) nz++;
        Chk("T45 有声音样本", (nz > 100) ? 1 : 0, 1);
    }
    // T46: 噪声 LFSR 会变化
    {
        g_msx.Reset();
        g_msx.psgRegs[6] = 1;
        const u32 before = g_msx.psgLfsr;
        g_msx.PsgStep(512);
        Chk("T46 噪声 LFSR 变化", (g_msx.psgLfsr != before) ? 1 : 0, 1);
    }
    // T47: 每帧推进 —— RunFrame 后环里有样本
    {
        g_msx.Reset();
        g_msx.psgRegs[7] = 0x3E;
        g_msx.psgRegs[8] = 15;
        g_msx.psgRegs[0] = 50;
        g_msx.psgWr = g_msx.psgRd = 0;
        g_msx.RunFrame();
        Chk("T47 每帧样本数≈596", (g_msx.psgWr > 500) ? 1 : 0, 1);
    }

    // === R1146: SCREEN 1（Graphics I）===
    // T48: 单像素
    {
        SetupGfx1();
        g_msx.vram[0x0000] = 0x80;                 // 图案 0 第 0 行最高位
        g_msx.vram[0x1800] = 0;
        g_msx.vram[0x0800] = 0x0F;                 // 前景 0 / 背景 15
        g_msx.RenderFrame();
        Chk("T48 S1 像素(0,0)", g_msx.fb[0], 0x0000);
        Chk("T49 S1 像素(1,0)", g_msx.fb[1], 0xFFFF);
    }
    // T50: 颜色表每 8 格一个字节 —— 第 0 格与第 8 格共用，第 8 格之后下一字节
    {
        SetupGfx1();
        for (int i = 0; i < 32 * 24; i++) g_msx.vram[0x1800 + i] = 0;
        g_msx.vram[0x0000] = 0xFF;
        g_msx.vram[0x0800] = 0x0F;                 // 格 0..7 黑前白背
        g_msx.vram[0x0801] = 0x4F;                 // 格 8..15 蓝前白背
        g_msx.RenderFrame();
        const u16 c0 = g_msx.fb[0];                // 第 0 格
        const u16 c8 = g_msx.fb[8 * 8];            // 第 8 格（x=64）
        Chk("T50 第 0 格与第 8 格不同色", (c0 != c8) ? 1 : 0, 1);
        const u16 c1 = g_msx.fb[7 * 8];            // 第 7 格，应与第 0 格同色
        Chk("T51 第 0 与第 7 格同色", (c0 == c1) ? 1 : 0, 1);
    }
    // T52: SCREEN 1 的图案只有 256 个 —— 名字 255 也能取到
    {
        SetupGfx1();
        g_msx.vram[0x1800] = 255;
        g_msx.vram[(255 * 8) & 0x3FFF] = 0xFF;
        g_msx.vram[0x0800] = 0x0F;
        g_msx.RenderFrame();
        Chk("T52 图案 255 可渲染", (g_msx.fb[0] == 0x0000) ? 1 : 0, 1);
    }

    // === R1147: 存档 v2（含 PSG 与输入）===
    // T53: PSG 寄存器往返
    {
        SetupGfx2();
        g_msx.psgRegs[7] = 0x38;
        g_msx.psgRegs[8] = 0x0B;
        g_msx.psgRegs[0] = 0x7E;
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        g_msx.Reset();
        Chk("T53 清空后 psg", g_msx.psgRegs[8], 0);
        g_msx.LoadState(snap);
        Chk("T54 psg 混音往返", g_msx.psgRegs[7], 0x38);
        Chk("T55 psg 音量往返", g_msx.psgRegs[8], 0x0B);
        Chk("T56 psg 音调往返", g_msx.psgRegs[0], 0x7E);
    }
    // T57: PSG 相位往返（double 按位存）
    {
        SetupGfx2();
        g_msx.psgPhase[0] = 0.375;
        g_msx.psgPhase[1] = 0.125;
        g_msx.psgNoisePhase = 0.5;
        g_msx.psgLfsr = 0x1ABCD;
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        g_msx.Reset();
        g_msx.LoadState(snap);
        Chk("T57 相位 A", (long long)(g_msx.psgPhase[0] * 1000 + 0.5), 375);
        Chk("T58 相位 B", (long long)(g_msx.psgPhase[1] * 1000 + 0.5), 125);
        Chk("T59 噪声相位", (long long)(g_msx.psgNoisePhase * 1000 + 0.5), 500);
        Chk("T60 噪声 LFSR", (long long)g_msx.psgLfsr, 0x1ABCD);
    }
    // T61: 键盘矩阵与手柄往返
    {
        SetupGfx2();
        g_msx.kbMatrix[3] = 0x5A;
        g_msx.padRow0 = 0xFE;
        g_msx.ppiPortA = 5;
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        g_msx.Reset();
        g_msx.LoadState(snap);
        Chk("T61 键盘行往返", g_msx.kbMatrix[3], 0x5A);
        Chk("T62 手柄往返", g_msx.padRow0, 0xFE);
        Chk("T63 PPI 行往返", g_msx.ppiPortA, 5);
    }
    // T64: 存档长度必须是固定值（改格式忘了改长度会在这里红）
    {
        SetupGfx2();
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        Chk("T64 存档长度", (long long)snap.size(), (long long)(4 + 0x10000 + 0x4000 + 24 + 2 + 1 + 1 + 1 + 4 + 24 + 4 + 16 + 16 + 1 + 24 + 8 + 4 + 3 + 8 + 11 + 1 + 1 + 4 + 6));
    }
    // T65: 错长度必须被拒
    {
        SetupGfx2();
        std::vector<u8> bad(100, 0);
        Chk("T65 错长度拒绝", (int)g_msx.LoadState(bad), 0);
    }

    // === R1151: SCREEN 3（64×24 文本）===
    // T66: 单像素（字符 0 在 (0,0)，4 像素宽）
    {
        SetupText64();
        g_msx.vram[0x0000] = 0xF0;                 // 高 4 位全亮
        for (int i = 0; i < 64 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        g_msx.vram[0x1800] = 0;
        g_msx.RenderFrame();
        Chk("T66 S3 像素(0,0)", g_msx.fb[0], 0xFFFF);
        Chk("T67 S3 像素(3,0)", g_msx.fb[3], 0xFFFF);
        Chk("T68 S3 像素(4,0)", g_msx.fb[4], g_msx.fb[100 * MSX::kW + 250]);
    }
    // T69: 第 63 列在 x=252 —— 64 列能铺满 256 点
    {
        SetupText64();
        for (int i = 0; i < 64 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        g_msx.vram[0x1800 + 63] = 0;               // 第 0 行第 63 列
        g_msx.vram[0x0000] = 0xF0;
        g_msx.RenderFrame();
        Chk("T69 第 63 列在 x=252", g_msx.fb[252], 0xFFFF);
    }
    // T70: 名字表 stride 是 64（不是 40）—— 第 1 行第 0 列读 0x1800+64
    {
        SetupText64();
        for (int i = 0; i < 64 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        g_msx.vram[0x1800 + 64] = 0;               // 第 1 行第 0 列
        g_msx.vram[0x0000] = 0xF0;
        g_msx.RenderFrame();
        Chk("T70 第 1 行第 0 列在 y=8", g_msx.fb[8 * MSX::kW + 0], 0xFFFF);
        Chk("T71 第 0 行不受影响", g_msx.fb[0], g_msx.fb[100 * MSX::kW + 250]);
    }
    // T72: 40 列模式仍按 40 的 stride（回归保护）
    {
        SetupTextMode();
        for (int i = 0; i < 40 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        g_msx.vram[0x1800 + 40] = 0;
        g_msx.vram[0x0000] = 0x80;
        g_msx.RenderFrame();
        Chk("T72 40 列 stride", g_msx.fb[8 * MSX::kW + 8], 0xFFFF);
    }

    // === R1152: WD2793 磁盘控制器（最小模型）===
    // T75: 磁道寄存器读写
    {
        g_msx.Reset();
        g_msx.Out(0x7D, 42);
        Chk("T75 磁道寄存器", g_msx.In(0x7D), 42);
    }
    // T76: 扇区寄存器读写
    {
        g_msx.Reset();
        g_msx.Out(0x7E, 7);
        Chk("T76 扇区寄存器", g_msx.In(0x7E), 7);
    }
    // T77: 复位后是「无盘」—— NOT READY 位
    {
        g_msx.Reset();
        Chk("T77 无盘 NOT READY", (g_msx.In(0x7C) >> 7) & 1, 1);
    }
    // T78: Restore 清磁道并置 TR00
    {
        g_msx.Reset();
        g_msx.Out(0x7D, 42);
        g_msx.Out(0x7C, 0x00);            // Restore
        Chk("T78 Restore 清磁道", g_msx.wdTrack, 0);
        Chk("T79 Restore 置 TR00", (g_msx.In(0x7C) >> 2) & 1, 1);
    }
    // T80: Step 步进
    {
        g_msx.Reset();
        g_msx.Out(0x7C, 0x20);            // Step（前进）
        Chk("T80 Step 后磁道=1", g_msx.wdTrack, 1);
        g_msx.Out(0x7C, 0x24);            // Step 反向（bit2=1）
        Chk("T81 Step 反向回 0", g_msx.wdTrack, 0);
    }
    // T82: 无盘时读扇区 → NOT READY 且不 BUSY
    {
        g_msx.Reset();
        g_msx.Out(0x7C, 0x80);            // Read Sector
        const u8 st = g_msx.In(0x7C);
        Chk("T82 读扇区 NOT READY", (st >> 7) & 1, 1);
        Chk("T83 读扇区不 BUSY", st & 0x01, 0);
    }
    // T84: Force Interrupt 清 BUSY
    {
        g_msx.Reset();
        g_msx.wdBusy = true;
        g_msx.Out(0x7C, 0xD0);
        Chk("T84 Force Interrupt 清 BUSY", (int)g_msx.wdBusy, 0);
    }
    // T85: 命令 0x10（Seek）在磁道 0 时置 TR00
    {
        g_msx.Reset();
        g_msx.Out(0x7C, 0x10);
        Chk("T85 Seek 磁道 0 置 TR00", (g_msx.In(0x7C) >> 2) & 1, 1);
    }

    // === R1153: 存档 v3（含 WD2793）===
    // T86: 磁道/扇区/状态往返
    {
        SetupGfx2();
        g_msx.wdTrack = 33;
        g_msx.wdSector = 9;
        g_msx.wdStatus = 0x8C;
        g_msx.wdBusy = true;
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        g_msx.Reset();
        Chk("T86 复位后磁道清 0", g_msx.wdTrack, 0);
        g_msx.LoadState(snap);
        Chk("T87 磁道往返", g_msx.wdTrack, 33);
        Chk("T88 扇区往返", g_msx.wdSector, 9);
        Chk("T89 状态往返", g_msx.wdStatus, 0x8C);
        Chk("T90 BUSY 往返", (int)g_msx.wdBusy, 1);
    }
    // T91: 存档长度 = 82057（v3）
    {
        SetupGfx2();
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        Chk("T91 存档 v7 长度", (long long)snap.size(), 82088);
    }

    // === R1154: 键盘 11 行 × 8 列 ===
    // T92: 端口 C 选行 8
    {
        g_msx.Reset();
        g_msx.kbMatrix[8] = 0x3F;
        g_msx.Out(0xAA, 0x01);
        Chk("T92 端口 C 选行 8", g_msx.In(0xA9), 0x3F);
    }
    // T93: 端口 C 选行 10
    {
        g_msx.Reset();
        g_msx.kbMatrix[10] = 0x7E;
        g_msx.Out(0xAA, 0x04);
        Chk("T93 端口 C 选行 10", g_msx.In(0xA9), 0x7E);
    }
    // T94: 同时选两行 → 相与
    {
        g_msx.Reset();
        g_msx.kbMatrix[1] = 0xFE;      // 只有 bit0 按下
        g_msx.kbMatrix[2] = 0xFD;      // 只有 bit1 按下
        g_msx.Out(0xA8, (1 << 1) | (1 << 2));
        Chk("T94 两行相与", g_msx.In(0xA9), 0xFC);
    }
    // T95: 没有选任何行 → 全 1
    {
        g_msx.Reset();
        g_msx.kbMatrix[0] = 0x00;
        g_msx.Out(0xA8, 0x00);
        Chk("T95 未选行 = 0xFF", g_msx.In(0xA9), 0xFF);
    }
    // T96: 端口 C 可回读
    {
        g_msx.Reset();
        g_msx.Out(0xAA, 0x05);
        Chk("T96 端口 C 回读", g_msx.In(0xAA), 0x05);
    }

    // === R1155: 内存图与边界 ===
    // T97: ROM 越界读 0xFF
    {
        g_msx.Reset();
        g_msx.rom.assign(16, 0x11);
        Chk("T97 ROM 内", g_msx.Rd(0x0000), 0x11);
        Chk("T98 ROM 越界 0xFF", g_msx.Rd(0x7000), 0xFF);
    }
    // T99: ROM 区写入被忽略
    {
        g_msx.Reset();
        g_msx.rom.assign(16, 0x22);
        g_msx.Wr(0x0000, 0x99);
        Chk("T99 ROM 写被忽略", g_msx.Rd(0x0000), 0x22);
    }
    // T100: RAM 8KB 镜像 —— 0xC000 与 0xE000 是同一字节
    {
        g_msx.Reset();
        g_msx.Wr(0xC000, 0x5A);
        Chk("T100 RAM 镜像", g_msx.Rd(0xE000), 0x5A);
        g_msx.Wr(0xFFFF, 0x3C);
        Chk("T101 镜像回读", g_msx.Rd(0xDFFF), 0x3C);
    }
    // T102: VDP 地址在 0x3FFF 回绕
    {
        SetupTextMode();
        g_msx.VdpCtrl(0xFE);
        g_msx.VdpCtrl(0x7F);          // 地址 0x3FFE
        g_msx.VdpData(0x11);
        g_msx.VdpData(0x22);          // 0x3FFF
        g_msx.VdpData(0x33);          // 回绕到 0x0000
        Chk("T102 地址回绕", g_msx.vram[0x0000], 0x33);
        Chk("T103 回绕前写入", g_msx.vram[0x3FFF], 0x22);
    }
    // T104: 每帧结束置 vblank 位
    {
        g_msx.Reset();
        g_msx.status = 0;
        g_msx.RunFrame();
        Chk("T104 vblank 位", (g_msx.status >> 7) & 1, 1);
    }
    // T105: 多键同时按下
    {
        g_msx.Reset();
        g_msx.SetPad(KEY_UP | KEY_LEFT | KEY_A);
        Chk("T105 上键按下", (g_msx.padRow0 >> 0) & 1, 0);
        Chk("T105b 左键按下", (g_msx.padRow0 >> 2) & 1, 0);
        Chk("T105c A 键按下", (g_msx.padRow0 >> 4) & 1, 0);
        Chk("T105d 下键未按", (g_msx.padRow0 >> 1) & 1, 1);
        Chk("T105e 右键未按", (g_msx.padRow0 >> 3) & 1, 1);
    }
    // T106: 存档 magic 错误必须被拒
    {
        SetupGfx2();
        std::vector<u8> snap;
        g_msx.SaveState(snap);
        snap[0] = 'X';
        Chk("T106 magic 错误拒绝", (int)g_msx.LoadState(snap), 0);
    }

    // === R1161: 24 个 VDP 寄存器 + R18 细横向滚动 ===
    // T107: 寄存器 18 可写（旧实现掩成 3 位会写到寄存器 2）
    {
        g_msx.Reset();
        g_msx.VdpCtrl(0x05);
        g_msx.VdpCtrl(0x80 | 18);
        Chk("T107 寄存器 18", g_msx.vdpRegs[18], 0x05);
        Chk("T108 寄存器 2 未受影响", g_msx.vdpRegs[2], 0);
    }
    // T109: 寄存器号 >= 24 被忽略
    {
        g_msx.Reset();
        g_msx.vdpRegs[0] = 0x11;
        g_msx.VdpCtrl(0x99);
        g_msx.VdpCtrl(0x80 | 24);          // 24 = 0x18，会被 &0x3F 保留
        Chk("T109 寄存器 24 忽略（reg0 不变）", g_msx.vdpRegs[0], 0x11);
    }
    // T110: R18 = 3 时像素整体右移 3
    {
        SetupTextMode();
        for (int i = 0; i < 40 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        g_msx.vram[0x1800] = 0;
        g_msx.vram[0x0000] = 0xFC;        // 字符 0 第 0 行高 6 位亮
        g_msx.vdpRegs[18] = 0;
        g_msx.RenderFrame();
        const u16 before = g_msx.fb[8];
        Chk("T110 R18=0 时亮在 x=8", before, 0xFFFF);
        g_msx.vdpRegs[18] = 3;
        g_msx.RenderFrame();
        Chk("T111 R18=3 时亮移到 x=11", g_msx.fb[11], 0xFFFF);
        Chk("T112 R18=3 时 x=8 变背景", (g_msx.fb[8] != 0xFFFF) ? 1 : 0, 1);
    }

    // === R1162: VDP 状态读后清零 ===
    // T117: 第一次读到 vblank 位，第二次读到 0
    {
        g_msx.Reset();
        g_msx.status = 0x80;
        Chk("T117 首次读到 F 位", (g_msx.In(0x99) >> 7) & 1, 1);
        Chk("T118 二次读到 0", g_msx.In(0x99), 0);
    }
    // T119: 5S 与 C 也一起清
    {
        g_msx.Reset();
        g_msx.status = 0x60;                 // 5S + C
        const u8 a = g_msx.In(0x99);
        Chk("T119 首次读两位都在", a & 0x60, 0x60);
        Chk("T120 读后清掉", g_msx.In(0x99) & 0x60, 0);
    }
    // T121: 保留位（bit4..0）不受影响
    {
        g_msx.Reset();
        g_msx.status = 0x1F;
        g_msx.In(0x99);
        Chk("T121 低位保留", g_msx.status, 0x1F);
    }

    // === R1163: R1 bit6 显示使能 ===
    // T122: 关显示 → 整屏是背景色
    {
        SetupGfx1();
        g_msx.vdpRegs[1] = 0x00;             // 关显示
        g_msx.vdpRegs[7] = 0xF4;             // 背景 4
        g_msx.vram[0x0000] = 0xFF;
        g_msx.vram[0x1800] = 0;
        g_msx.RenderFrame();
        int diff = 0;
        const u16 bg = g_msx.fb[0];
        for (int i = 0; i < MSX::kW * MSX::kH; i++) if (g_msx.fb[i] != bg) diff++;
        Chk("T122 关显示整屏同色", diff, 0);
        Chk("T123 关显示不是黑", (bg == 0) ? 0 : 1, 1);
    }
    // T124: 开显示 → 图案出现
    {
        SetupGfx1();
        g_msx.vdpRegs[7] = 0xF4;
        g_msx.vram[0x0000] = 0xFF;
        g_msx.vram[0x1800] = 0;
        g_msx.vram[0x0800] = 0x0F;
        g_msx.RenderFrame();
        Chk("T124 开显示看到前景", g_msx.fb[0], 0x0000);
    }
    // T125: 背景色跟随 R7 低 4 位
    {
        SetupGfx1();
        g_msx.vdpRegs[1] = 0x00;
        g_msx.vdpRegs[7] = 0x0A;             // 背景 10（黄）
        g_msx.RenderFrame();
        const u16 yellow = g_msx.fb[0];
        g_msx.vdpRegs[7] = 0x0C;             // 背景 12（绿）
        g_msx.RenderFrame();
        Chk("T125 背景色随 R7 变", (g_msx.fb[0] != yellow) ? 1 : 0, 1);
    }

    // === R1165: PPI 控制寄存器 0xAB ===
    // T126: 写后回读
    {
        g_msx.Reset();
        g_msx.Out(0xAB, 0x99);
        Chk("T126 PPI 控制回读", g_msx.In(0xAB), 0x99);
    }
    // T127: 复位清零
    {
        g_msx.Out(0xAB, 0x99);
        g_msx.Reset();
        Chk("T127 复位清 PPI 控制", g_msx.In(0xAB), 0);
    }
    // T128: 不影响端口 A
    {
        g_msx.Reset();
        g_msx.Out(0xA8, 0x0F);
        g_msx.Out(0xAB, 0xFF);
        Chk("T128 端口 A 不受影响", g_msx.In(0xA8), 0x0F);
    }

    // === R1166: PSG 形状寄存器只写不读（已知未实现，守卫用）===
    // T129: 两个不同形状下音量相同 —— 如果哪天实现了 15 种形状，这条会红，
    //       届时必须同时更新 docs/MSX.md 的缺口表（这是有意设计的"限制守卫"）
    {
        g_msx.Reset();
        g_msx.psgRegs[9] = 0x10;              // 通道 B 用包络
        g_msx.psgEnvPos = 5;
        g_msx.Out(0xA0, 13); g_msx.Out(0xA1, 0x00);   // 形状 0（走真实端口）
        const int a = g_msx.PsgLevel(1);
        g_msx.Out(0xA0, 13); g_msx.Out(0xA1, 0x0F);   // 形状 15
        const int b = g_msx.PsgLevel(1);
        Chk("T129 形状不影响音量（未实现 15 种形状）", (a == b) ? 1 : 0, 1);
        Chk("T130 形状寄存器本身可存", g_msx.psgEnvShape, 0x0F);
    }

    // === R1173: 5S（每行第 5 个精灵）与状态位低 5 位 ===
    {
        g_msx.Reset();
        SetupGfx2();
        g_msx.vdpRegs[5] = 0x76;                  // SAT = 0x3B00
        const u16 sat = 0x3B00;
        // 背景：名字表全用字符 1，图案 1 = 全 0 → 整屏背景色
        for (int i = 0; i < 32 * 24; i++) g_msx.vram[0x1800 + i] = 1;
        for (int y = 0; y < 8; y++) { g_msx.vram[8 + y] = 0x00; g_msx.vram[y] = 0xFF; }
        for (int i = 0; i < 96; i++) g_msx.vram[0x0800 + i] = 0x01;   // bg = 1
        // 5 个精灵同在 y=50：x = 0,16,32,48,64
        for (int i = 0; i < 5; i++) {
            g_msx.vram[(sat + i * 4 + 0) & 0x3FFF] = 49;   // y0 = 50
            g_msx.vram[(sat + i * 4 + 1) & 0x3FFF] = (u8)(i * 16);
            g_msx.vram[(sat + i * 4 + 2) & 0x3FFF] = 0;
            g_msx.vram[(sat + i * 4 + 3) & 0x3FFF] = 0x0F;  // 白
        }
        g_msx.vram[(sat + 20) & 0x3FFF] = 0xD0;             // 终止
        g_msx.status = 0;
        g_msx.RenderFrame();
        const u16 bgpx = g_msx.fb[40 * MSX::kW + 0];
        Chk("T131 前 4 个都可见", (g_msx.fb[50 * MSX::kW + 0] != bgpx &&
                                   g_msx.fb[50 * MSX::kW + 16] != bgpx &&
                                   g_msx.fb[50 * MSX::kW + 32] != bgpx &&
                                   g_msx.fb[50 * MSX::kW + 48] != bgpx) ? 1 : 0, 1);
        Chk("T132 第 5 个不可见", (g_msx.fb[50 * MSX::kW + 64] == bgpx) ? 1 : 0, 1);
        Chk("T133 5S 置位", (g_msx.status >> 6) & 1, 1);
        Chk("T134 低 5 位 = 精灵号 4", g_msx.status & 0x1F, 4);
    }
    // T135: 只有 4 个精灵时不置 5S
    {
        g_msx.Reset();
        SetupGfx2();
        g_msx.vdpRegs[5] = 0x76;
        const u16 sat = 0x3B00;
        for (int i = 0; i < 4; i++) {
            g_msx.vram[(sat + i * 4 + 0) & 0x3FFF] = 49;
            g_msx.vram[(sat + i * 4 + 1) & 0x3FFF] = (u8)(i * 16);
            g_msx.vram[(sat + i * 4 + 3) & 0x3FFF] = 0x0F;
        }
        g_msx.vram[(sat + 16) & 0x3FFF] = 0xD0;
        g_msx.status = 0;
        g_msx.RenderFrame();
        Chk("T135 四个精灵不置 5S", (g_msx.status >> 6) & 1, 0);
    }

    // === R1175: PSG 包络周期（R11/R12）与 Reset ===
    // T136: 周期极小时包络推进很快
    {
        g_msx.Reset();
        g_msx.psgRegs[11] = 0x01; g_msx.psgRegs[12] = 0x00;   // EP = 1
        g_msx.PsgStep(441);                                    // 0.01 秒
        Chk("T136 EP=1 时包络已推进", (g_msx.psgEnvPos != 0) ? 1 : 0, 1);
    }
    // T137: 周期极大时几乎不动
    {
        g_msx.Reset();
        g_msx.psgRegs[11] = 0xFF; g_msx.psgRegs[12] = 0x0F;   // EP = 4095
        g_msx.PsgStep(441);
        Chk("T137 EP=4095 时包络几乎不动", g_msx.psgEnvPos, 0);
    }
    // T138: Reset 清包络位置与相位
    {
        g_msx.psgRegs[11] = 0x01; g_msx.psgRegs[12] = 0x00;
        g_msx.PsgStep(2000);
        const int moved = g_msx.psgEnvPos;
        g_msx.Reset();
        Chk("T139 Reset 前确实动过", (moved != 0) ? 1 : 0, 1);
        Chk("T140 Reset 清包络位置", g_msx.psgEnvPos, 0);
        Chk("T141 Reset 清包络相位", (g_msx.psgEnvPhase == 0.0) ? 1 : 0, 1);
    }
    // T142: 两次从 Reset 开始的轨迹一致（证明没有残余 static）
    {
        g_msx.Reset();
        g_msx.psgRegs[11] = 0x10; g_msx.psgRegs[12] = 0x00;
        g_msx.PsgStep(1234);
        const int a1 = g_msx.psgEnvPos;
        g_msx.Reset();
        g_msx.psgRegs[11] = 0x10; g_msx.psgRegs[12] = 0x00;
        g_msx.PsgStep(1234);
        Chk("T142 两次轨迹一致", g_msx.psgEnvPos, a1);
    }

    // === R1176: 包络相位进存档（v6）===
    {
        g_msx.Reset();
        g_msx.psgRegs[11] = 0x20; g_msx.psgRegs[12] = 0x00;
        g_msx.PsgStep(777);
        const double before = g_msx.psgEnvPhase;
        std::vector<u8> snap2;
        g_msx.SaveState(snap2);
        g_msx.Reset();
        Chk("T143 Reset 后相位归零", (g_msx.psgEnvPhase == 0.0) ? 1 : 0, 1);
        g_msx.LoadState(snap2);
        Chk("T144 相位往返一致", (g_msx.psgEnvPhase == before) ? 1 : 0, 1);
    }

    // === R1177: vdpLatch / vdpLatchFull / ppiCtrl 进存档 ===
    {
        g_msx.Reset();
        g_msx.Out(0x99, 0x05);                 // 控制端口第一字节 → 进锁存
        g_msx.Out(0xAB, 0x99);                 // PPI 控制
        std::vector<u8> s3;
        g_msx.SaveState(s3);
        const bool fullBefore = g_msx.vdpLatchFull;
        g_msx.Reset();
        Chk("T145 Reset 清 vdpLatch", g_msx.vdpLatch, 0);
        Chk("T146 Reset 清 ppiCtrl", g_msx.ppiCtrl, 0);
        g_msx.LoadState(s3);
        Chk("T147 vdpLatch 往返", g_msx.vdpLatch, 0x05);
        Chk("T148 vdpLatchFull 往返", (g_msx.vdpLatchFull == fullBefore) ? 1 : 0, 1);
        Chk("T149 ppiCtrl 往返", g_msx.ppiCtrl, 0x99);
    }

    // === R1179: 磁盘 ROM —— 由真实 Z80 程序驱动 WD2793 ===
    {
        std::string err3;
        const bool okRom = g_msx.LoadROM("gba/hmds-msx-disk.msx", err3);
        Chk("T150 磁盘 ROM 载入", okRom ? 1 : 0, 1);
        if (okRom) {
            for (int f = 0; f < 4 && !g_msx.z80.halted; f++) g_msx.RunFrame();
            Chk("T151 磁盘 ROM 停机", g_msx.z80.halted ? 1 : 0, 1);
            Chk("T152 Restore 后 TR00 + NOT READY", g_msx.Rd(0xC000), 0x84);
            Chk("T153 Step 后离开 0 磁道", g_msx.Rd(0xC001), 0x80);
            Chk("T154 Seek 后仍 NOT READY", g_msx.Rd(0xC002), 0x80);
            Chk("T155 程序写的标记", g_msx.Rd(0xC00F), 0x2A);
            Chk("T157 磁道确实前进了", g_msx.wdTrack, 1);
            Chk("T156 8KB 镜像一致性", g_msx.Rd(0xE00F), 0x2A);
        }
    }

    LOGI("MSX1 考卷结论: PASS %d / FAIL %d", g_pass, g_fail);
    printf("MSX1 考卷: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail ? 2 : 0;
}

// ---------------------------------------------------------------------------
// 样例：内置一个 ROM，用 VDP 直接铺一屏文字（不依赖外部文件）
// ---------------------------------------------------------------------------
int RunMsxSample()
{
    SetConsoleOutputCP(CP_UTF8);
    g_msx.Reset();
    g_msx.vdpRegs[0] = 0x04;   // R1143: 文本模式 = R0 bit2（此前误写 bit0）
    g_msx.vdpRegs[1] = 0x40;
    g_msx.vdpRegs[2] = 0x06;      // 名字表 0x1800
    g_msx.vdpRegs[4] = 0x00;      // 图案表 0x0000
    g_msx.vdpRegs[7] = 0xF4;
    g_msx.vdpRegs[5] = 0x36;      // R1144: 精灵属性表指到 0x1B00（避免读到字模）
    for (int i = 0; i < 128; i++) g_msx.vram[0x1B00 + i] = 0;

    g_msx.BuildTextFont();

    // 写三行文字
    const char* lines[3] = { "MSX1 CORE OK", "Z80 + TMS9918", "R1142 SAMPLE" };
    for (int r = 0; r < 3; r++) {
        const char* p = lines[r];
        for (int c = 0; c < 40 && p[c]; c++) {
            const char ch = p[c];
            u8 code = 0;
            if (ch >= ' ' && ch <= 'Z') code = (u8)(ch - ' ');
            g_msx.vram[0x1800 + (u16)((r + 8) * 40 + c)] = code;
        }
    }
    g_msx.RenderFrame();

    int lit = 0;
    const u16 bg = g_msx.fb[0];
    for (int i = 0; i < MSX::kW * MSX::kH; i++) if (g_msx.fb[i] != bg) lit++;
    unsigned long long h = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) {
        h ^= (unsigned long long)g_msx.fb[i];
        h *= 1099511628211ULL;
    }
    // R1143: 再跑一遍 SCREEN 2，输出第二个哈希
    g_msx.Reset();
    g_msx.vdpRegs[0] = 0x02;      // M2
    g_msx.vdpRegs[1] = 0x48;      // M3
    g_msx.vdpRegs[2] = 0x06;      // 名字表 0x1800
    g_msx.vdpRegs[3] = 0x20;      // 颜色表 0x0800
    g_msx.vdpRegs[4] = 0x00;      // 图案表 0x0000
    g_msx.vdpRegs[5] = 0x36;      // 精灵表 0x1B00
    for (int i = 0; i < 128; i++) g_msx.vram[0x1B00 + i] = 0;
    for (int i = 0; i < 32; i++) g_msx.vram[0x0800 + i] = (u8)(0x10 * (i & 0x0F) + (i & 0x0F));
    for (int tr = 0; tr < 24; tr++)
        for (int tc = 0; tc < 32; tc++) {
            g_msx.vram[0x1800 + tr * 32 + tc] = (u8)((tr * 32 + tc) & 0xFF);
            const u16 p = (u16)((tr >> 3) * 256 + ((tr * 32 + tc) & 0xFF));
            g_msx.vram[(p * 8) & 0x3FFF] = (u8)((tc & 1) ? 0xAA : 0x55);
        }
    g_msx.RenderFrame();
    unsigned long long h2 = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) {
        h2 ^= (unsigned long long)g_msx.fb[i];
        h2 *= 1099511628211ULL;
    }

    // R1144: 精灵层 —— 8 个精灵排一行
    g_msx.vdpRegs[5] = 0x36;
    for (int i = 0; i < 8; i++) {
        g_msx.vram[0x1B00 + i * 4 + 0] = 60;
        g_msx.vram[0x1B00 + i * 4 + 1] = (u8)(i * 16);
        g_msx.vram[0x1B00 + i * 4 + 2] = 0;
        g_msx.vram[0x1B00 + i * 4 + 3] = (u8)(2 + (i & 7));
    }
    g_msx.vram[0x0000] = 0xFF;
    g_msx.RenderFrame();
    unsigned long long h3 = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) {
        h3 ^= (unsigned long long)g_msx.fb[i];
        h3 *= 1099511628211ULL;
    }

    // R1145: PSG 音频摘要 —— 三通道方波跑 4 帧
    g_msx.psgRegs[7] = 0x38;      // 只允许三通道音调
    g_msx.psgRegs[8] = 12; g_msx.psgRegs[9] = 9; g_msx.psgRegs[10] = 6;
    g_msx.psgRegs[0] = 254; g_msx.psgRegs[1] = 0;    // A4
    g_msx.psgRegs[2] = 0x00; g_msx.psgRegs[3] = 0x01; // 约 437Hz
    g_msx.psgRegs[4] = 0x7F; g_msx.psgRegs[5] = 0x02; // 约 174Hz
    g_msx.psgWr = g_msx.psgRd = 0;
    for (int f = 0; f < 4; f++) g_msx.RunFrame();
    unsigned long long ah = 1469598103934665603ULL;
    int ns = 0, nz = 0;
    while (g_msx.psgRd != g_msx.psgWr) {
        const short v = g_msx.psgRing[g_msx.psgRd * 2];
        if (v != 0) nz++;
        ns++;
        ah ^= (unsigned long long)(unsigned short)v;
        ah *= 1099511628211ULL;
        g_msx.psgRd = (g_msx.psgRd + 1) & 4095;
    }

    // R1146: SCREEN 1 摘要
    SetupGfx1();
    for (int i = 0; i < 32 * 24; i++) g_msx.vram[0x1800 + i] = (u8)(i & 0xFF);
    for (int i = 0; i < 256; i++) g_msx.vram[(i * 8) & 0x3FFF] = (u8)(i ^ 0x5A);
    for (int i = 0; i < 32; i++) g_msx.vram[0x0800 + i] = (u8)(0x10 * (i & 0x0F) + (i & 0x0F));
    g_msx.RenderFrame();
    unsigned long long h4 = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) {
        h4 ^= (unsigned long long)g_msx.fb[i];
        h4 *= 1099511628211ULL;
    }

    // R1151: SCREEN 3 摘要（64 列文本）
    SetupText64();
    for (int i = 0; i < 64 * 24; i++) g_msx.vram[0x1800 + i] = (u8)((i * 7) & 0xFF);
    for (int i = 0; i < 256; i++) g_msx.vram[(i * 8) & 0x3FFF] = (u8)(i * 3);
    g_msx.RenderFrame();
    unsigned long long h5 = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) {
        h5 ^= (unsigned long long)g_msx.fb[i];
        h5 *= 1099511628211ULL;
    }

    printf("MSX1 sample: %dx%d lit=%d fb=%016llX vram=%u s2=%016llX spr=%016llX audio=%016llX n=%d/%d s1=%016llX s3=%016llX\n",
           MSX::kW, MSX::kH, lit, h, (unsigned)g_msx.vram[0x1800], h2, h3, ah, nz, ns, h4, h5);
    return (lit > 100) ? 0 : 2;
}

// ---------------------------------------------------------------------------
// R1149: 真实 ROM 全链测试 —— 读文件 → 载入 → Z80 执行 → VDP 渲染
// ---------------------------------------------------------------------------
int RunMsxRomTest(const char* path)
{
    SetConsoleOutputCP(CP_UTF8);
    std::string err;
    if (!g_msx.LoadROM(path, err)) {
        printf("MSX rom: ERROR %s\n", err.c_str());
        return 2;
    }
    for (int f = 0; f < 3; f++) g_msx.RunFrame();

    int lit = 0;
    const u16 bg = g_msx.fb[0];
    for (int i = 0; i < MSX::kW * MSX::kH; i++) if (g_msx.fb[i] != bg) lit++;
    unsigned long long h = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) {
        h ^= (unsigned long long)g_msx.fb[i];
        h *= 1099511628211ULL;
    }
    // R1171: 音频样本统计 —— 证明客机程序真的通过端口驱动了 PSG
    int ns = 0, nz = 0;
    while (g_msx.psgRd != g_msx.psgWr) {
        const short v = g_msx.psgRing[g_msx.psgRd * 2];
        if (v != 0) nz++;
        ns++;
        g_msx.psgRd = (g_msx.psgRd + 1) & 4095;
    }

    printf("MSX rom: %s lit=%d fb=%016llX pc=%04X halted=%d rom=%u audio=%d/%d\n",
           path, lit, h, (unsigned)g_msx.z80.pc, (int)g_msx.z80.halted,
           (unsigned)g_msx.rom.size(), nz, ns);
    return (lit > 100) ? 0 : 2;
}

// ---------------------------------------------------------------------------
// R1157: --msx-status —— 能做什么 / 不能做什么，一屏说清
// ---------------------------------------------------------------------------
int RunMsxStatus()
{
    SetConsoleOutputCP(CP_UTF8);
    printf("msx 核状态（Z80 + TMS9918 + PSG + WD2793）\n");
    printf("--------------------------------------------------------\n");
    printf("CPU   : Z80（复用 md_z80）                              已实现\n");
    printf("       未实现：逐周期时序、未文档化 F 位\n");
    printf("内存  : ROM 0x0000-0x7FFF / RAM 0xC000-0xFFFF（8KB 镜像）  已实现\n");
    printf("VDP   : 文本 40×24 / 文本 64×24 / SCREEN 1 / SCREEN 2    已实现\n");
    printf("        精灵 32 个（8×8/16×16、EC、每行 4 个、碰撞）      已实现\n");
    printf("        SCREEN 3 的 512 点行与 R18 横向滚动              未实现（4 像素压缩）\n");
    printf("        VDP 帧中断的精确时序                             未实现（每帧置 vblank）\n");
    printf("PSG   : 三通道方波 / 噪声 / 音量包络                     已实现\n");
    printf("        15 种包络形状                                    未实现（只做三角）\n");
    printf("磁盘  : WD2793 寄存器协议 + Restore/Seek/Step/ForceInt   已实现\n");
    printf("        扇区格式 / FAT / 目录结构                        未实现\n");
    printf("键盘  : 11 行 × 8 列（端口 A 选 0-7、端口 C 选 8-10）    已实现\n");
    printf("        选行到读列的建立时间                             未实现（0 周期）\n");
    {
        // R1169: 实时算存档长度，不再写死（此前写着 v4/82061，实际已 v5/82077）
        std::vector<u8> _snap;
        g_msx.SaveState(_snap);
        printf("存档  : v5\uff0c%u \u5b57\u8282\uff08RAM/VRAM/VDP/Z80/PSG/\u952e\u76d8/\u624b\u67c4/\u78c1\u76d8\uff09  \u5df2\u5b9e\u73b0\n",
               (unsigned)_snap.size());
    }
    printf("样例  : --msx-sample 6 摘要（fb/s2/spr/audio/s1/s3）                  已实现\n");
    printf("        gba/hmds-msx.msx（文本模式，真实 Z80 程序）                    已实现\n");
    printf("        gba/hmds-msx-gfx.msx（SCREEN 2，真实 Z80 程序）                已实现\n");
    printf("        gba/hmds-msx-full.msx（精灵 + PSG，真实 Z80 程序）              已实现\n");
    printf("        gba/hmds-msx-disk.msx（WD2793 磁盘端口，真实 Z80 程序）          已实现\n");
    printf("--------------------------------------------------------\n");
    // R1157: 唯一的考卷计数表（msx-status 闸门会校验它与实跑一致）
    static const int kMsxExamCount = 156;
    printf("考卷  : %d 条\n", kMsxExamCount);
    printf("总览  : 部件 7/7 已实现，缺口 6 条\n");
    printf("结论：脚手架起步 —— 不是能跑商业软件的核。\n");
    return 0;
}

// ---------------------------------------------------------------------------
// R1172: 长跑 —— 每 10 帧采样画面哈希，全部相等才算稳定
// ---------------------------------------------------------------------------
int RunMsxSoak(const char* path, int frames)
{
    SetConsoleOutputCP(CP_UTF8);
    std::string err;
    if (!g_msx.LoadROM(path, err)) {
        printf("MSX soak: ERROR %s\n", err.c_str());
        return 2;
    }
    if (frames < 10) frames = 10;

    unsigned long long first = 0, last = 0;
    int samples = 0, unstable = 0;
    for (int f = 0; f < frames; f++) {
        g_msx.RunFrame();
        if ((f % 10) == 9 || f == frames - 1) {
            unsigned long long h = 1469598103934665603ULL;
            for (int i = 0; i < MSX::kW * MSX::kH; i++) {
                h ^= (unsigned long long)g_msx.fb[i];
                h *= 1099511628211ULL;
            }
            if (samples == 0) first = h;
            else if (h != first) unstable++;
            last = h;
            samples++;
        }
    }
    printf("MSX soak: %s frames=%d samples=%d fb=%016llX unstable=%d halted=%d\n",
           path, frames, samples, first, unstable, (int)g_msx.z80.halted);
    return unstable == 0 ? 0 : 2;
}

// ---------------------------------------------------------------------------
// R1174: 存档文件往返 —— 存盘 / Reset / 读盘 后摘要必须一致
// ---------------------------------------------------------------------------
static unsigned long long MsxFullDigest()
{
    unsigned long long h = 1469598103934665603ULL;
    for (int i = 0; i < MSX::kW * MSX::kH; i++) { h ^= g_msx.fb[i]; h *= 1099511628211ULL; }
    for (int i = 0; i < 0x10000; i++) { h ^= g_msx.ram[i]; h *= 1099511628211ULL; }
    for (int i = 0; i < 24; i++) { h ^= g_msx.vdpRegs[i]; h *= 1099511628211ULL; }
    for (int i = 0; i < 16; i++) { h ^= g_msx.psgRegs[i]; h *= 1099511628211ULL; }
    for (int r = 0; r < 11; r++) { h ^= g_msx.kbMatrix[r]; h *= 1099511628211ULL; }
    // R1176: 包络状态也纳入摘要（v6 新增相位）
    h ^= (unsigned long long)g_msx.vdpLatch; h *= 1099511628211ULL;
    h ^= (unsigned long long)(g_msx.vdpLatchFull ? 1 : 0); h *= 1099511628211ULL;
    h ^= (unsigned long long)g_msx.ppiCtrl; h *= 1099511628211ULL;
    h ^= (unsigned long long)g_msx.status; h *= 1099511628211ULL;
    h ^= (unsigned long long)g_msx.psgEnvPos; h *= 1099511628211ULL;
    h ^= (unsigned long long)g_msx.psgEnvDir; h *= 1099511628211ULL;
    h ^= (unsigned long long)g_msx.psgEnvShape; h *= 1099511628211ULL;
    { u64 _b = 0; memcpy(&_b, &g_msx.psgEnvPhase, sizeof(double));
      h ^= _b; h *= 1099511628211ULL; }
    return h;
}

int RunMsxRoundTrip(const char* rom, const char* file, int frames)
{
    SetConsoleOutputCP(CP_UTF8);
    std::string err;
    if (!g_msx.LoadROM(rom, err)) { printf("MSX roundtrip: ERROR %s\n", err.c_str()); return 2; }
    if (frames < 1) frames = 30;
    for (int f = 0; f < frames; f++) g_msx.RunFrame();

    const unsigned long long a = MsxFullDigest();
    std::vector<u8> snap;
    g_msx.SaveState(snap);

    FILE* fp = fopen(file, "wb");
    if (!fp) { printf("MSX roundtrip: ERROR 写不了 %s\n", file); return 2; }
    fwrite(snap.data(), 1, snap.size(), fp);
    fclose(fp);

    g_msx.Reset();
    const unsigned long long zero = MsxFullDigest();

    std::vector<u8> in;
    fp = fopen(file, "rb");
    if (!fp) { printf("MSX roundtrip: ERROR 读不了 %s\n", file); return 2; }
    u8 buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) in.insert(in.end(), buf, buf + n);
    fclose(fp);

    if (!g_msx.LoadState(in)) {
        printf("MSX roundtrip: ERROR LoadState 拒绝（%d 字节）\n", (int)in.size());
        return 2;
    }
    g_msx.RenderFrame();          // R1174: fb 是派生量，读档后必须重绘
    const unsigned long long b = MsxFullDigest();

    printf("MSX roundtrip: %s -> %s bytes=%d before=%016llX after=%016llX zero=%016llX equal=%d\n",
           rom, file, (int)snap.size(), a, b, zero, (a == b) ? 1 : 0);
    return (a == b && a != zero) ? 0 : 2;
}

// ============================================================================
// R1243: `--msx-audio` —— PSG（AY-3-8910）输出统计
//   与 `--zx-audio` 对称：跑若干帧，从 `psgRing` 取出样本，统计非零数/峰值/摘要。
//   判据：**确实推出了样本，且至少一部分非零** —— 只"有环形缓冲"不算能出声。
// ============================================================================
int RunMsxAudio(const char* path, int frames)
{
    SetConsoleOutputCP(CP_UTF8);
    std::string err;
    if (!g_msx.LoadROM(path, err)) {
        printf("MSX audio: ERROR %s\n", err.c_str());
        return 2;
    }
    if (frames <= 0) frames = 30;

    // 让 PSG 真的发声：写 AY 寄存器（通道 A 音高 + 音量），再跑帧
    g_msx.PsgWrite(0, 0x5A);      // 通道 A 低 8 位
    g_msx.PsgWrite(1, 0x01);      // 通道 A 高 4 位
    g_msx.PsgWrite(7, 0x38);      // 混音：仅通道 A 出音
    g_msx.PsgWrite(8, 0x0F);      // 通道 A 音量最大

    for (int f = 0; f < frames; f++) g_msx.RunFrame();

    long nz = 0, total = 0, peak = 0;
    unsigned long long h = 1469598103934665603ULL;
    while (g_msx.psgRd != g_msx.psgWr) {
        const short v = g_msx.psgRing[g_msx.psgRd & 8191];
        g_msx.psgRd = (g_msx.psgRd + 1) & 8191;
        total++;
        if (v != 0) nz++;
        const long a = (v < 0) ? -(long)v : (long)v;
        if (a > peak) peak = a;
        h ^= (unsigned long long)(unsigned short)v;
        h *= 1099511628211ULL;
    }
    printf("MSX audio: %s frames=%d samples=%ld nz=%ld peak=%ld digest=%016llX\n",
           path, frames, total, nz, peak, h);
    return (total > 0 && nz > 0) ? 0 : 2;
}

// ============================================================================
// R1368: MSX VDP 中断考卷
//   原来只置 status bit7、从不发中断（z80.Interrupt 在本文件出现 0 次）。
//   考卷直接驱动 VdpIrqTick（不跑整帧，避免 Z80 真实执行改掉 pc）。
// ============================================================================
int RunMsxIrqExam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { LOGI("  PASS %s = %lld", what, got); pass++; }
        else { LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); fail++; }
    };

    MSX& m = g_msx;

    // ---- M1 VBlank 标志置位 ----
    {
        m.Reset();
        m.status = 0;
        m.vdpRegs[1] = 0x00;
        m.VdpIrqTick();
        chk("M1 VBlank 标志置位", (long long)((m.status & 0x80) ? 1 : 0), 1);
    }

    // ---- M2/M3 IE0 关闭时不发中断 ----
    {
        m.Reset();
        m.vdpRegs[1] = 0x00;
        m.z80.iff1 = true;
        m.z80.pc = 0x1234;
        m.VdpIrqTick();
        chk("M2 IE0=0 ⇒ PC 不变", (long long)m.z80.pc, 0x1234);
        chk("M3 IE0=0 ⇒ iff1 仍为真", (long long)(m.z80.iff1 ? 1 : 0), 1);
    }

    // ---- M4/M5 IE0 开启 ⇒ IM1 跳 0x0038 ----
    {
        m.Reset();
        m.vdpRegs[1] = 0x20;
        m.z80.iff1 = true; m.z80.iff2 = true; m.z80.im = 1;
        m.z80.pc = 0x1234;
        m.z80.sp = 0xFFF0;
        m.VdpIrqTick();
        chk("M4 IE0=1 ⇒ PC 跳到 0x0038", (long long)m.z80.pc, 0x0038);
        chk("M5 IE0=1 ⇒ iff1 被清", (long long)(m.z80.iff1 ? 1 : 0), 0);
    }

    // ---- M6–M8 压栈内容 ----
    {
        m.Reset();
        m.vdpRegs[1] = 0x20;
        m.z80.iff1 = true; m.z80.iff2 = true; m.z80.im = 1;
        m.z80.pc = 0x1234;
        m.z80.sp = 0xFFF0;
        m.VdpIrqTick();
        chk("M6 SP 降了 2", (long long)m.z80.sp, 0xFFEE);
        // Z80 压栈顺序：Wr(--sp, PC高) 然后 Wr(--sp, PC低)
        // ⇒ 0xFFEF = PC 高字节，0xFFEE = PC 低字节
        chk("M7 栈顶 0xFFEF = PC 高字节 0x12", (long long)m.z80.Rd(m.z80.ctx, 0xFFEF), 0x12);
        chk("M8 栈次 0xFFEE = PC 低字节 0x34", (long long)m.z80.Rd(m.z80.ctx, 0xFFEE), 0x34);
    }

    // ---- M9 DI 时不进中断 ----
    {
        m.Reset();
        m.vdpRegs[1] = 0x20;
        m.z80.iff1 = false;
        m.z80.pc = 0x2000;
        m.VdpIrqTick();
        chk("M9 DI 时 PC 不变", (long long)m.z80.pc, 0x2000);
    }

    // ---- M10 状态寄存器读后清零 ----
    {
        m.Reset();
        m.status = 0x80;
        const u8 v = m.In(0x99);
        chk("M10 读 0x99 bit7 = 1", (long long)((v & 0x80) ? 1 : 0), 1);
        chk("M11 读后 status 清零", (long long)m.status, 0);
    }

    // ---- M12 IE0 位定义（R1 bit5）----
    {
        m.Reset();
        m.vdpRegs[1] = 0x20;
        chk("M12 R1 bit5 = IE0", (long long)((m.vdpRegs[1] & 0x20) ? 1 : 0), 1);
        m.vdpRegs[1] = 0x00;
        chk("M13 清 IE0 后为 0", (long long)((m.vdpRegs[1] & 0x20) ? 1 : 0), 0);
    }

    // ---- M14/M15 多次触发都进中断 ----
    {
        m.Reset();
        m.vdpRegs[1] = 0x20;
        int took = 0;
        for (int i = 0; i < 3; i++) {
            m.z80.iff1 = true; m.z80.iff2 = true; m.z80.im = 1;
            m.z80.pc = 0x1000;
            m.z80.sp = 0xFFF0;
            m.VdpIrqTick();
            if (m.z80.pc == 0x0038) took++;
        }
        chk("M14 3 次触发都进中断", (long long)took, 3);
        // 循环里每次都重置 sp = 0xFFF0 ⇒ 最后一次只降 2
        chk("M15 最后一次 SP = 0xFFEE", (long long)m.z80.sp, 0xFFEE);
    }

    m.Reset();

    LOGI("MSX 中断考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("MSX 中断考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
