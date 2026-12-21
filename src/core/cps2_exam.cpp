// cps2_exam.cpp —— R1296: CPS2 加密检测考卷 + 状态表
#include "cps2.h"
#include "neogeo.h"   // R1299: L2 要验证两核互不干扰
#include "../core/core_api.h"   // R1304: CoreById 验证

#include <cstdio>
#include <vector>

namespace {

// 造一个"已解密"的 CPS2 ROM：SP 在 0xFF0000、PC 在 0x000200、PC 处是合法指令
static std::vector<u8> MakeDecryptedRom()
{
    std::vector<u8> r(0x1000, 0x4E);      // 0x4E71 = NOP 的填充
    // SP = 0x00FF0000
    r[0] = 0x00; r[1] = 0xFF; r[2] = 0x00; r[3] = 0x00;
    // PC = 0x00000200
    r[4] = 0x00; r[5] = 0x00; r[6] = 0x02; r[7] = 0x00;
    r[0x200] = 0x4E; r[0x201] = 0x71;      // NOP
    r[0x202] = 0x4E; r[0x203] = 0x75;      // RTS
    return r;
}

// 造一个"加密"的 ROM：复位向量不合法
static std::vector<u8> MakeEncryptedRom()
{
    std::vector<u8> r(0x1000, 0xA7);
    r[0] = 0xDE; r[1] = 0xAD; r[2] = 0xBE; r[3] = 0xEF;   // SP 不合法
    r[4] = 0xCA; r[5] = 0xFE; r[6] = 0xBA; r[7] = 0xBE;   // PC 不合法
    return r;
}

}  // namespace

int RunCps2Exam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    // K1 已解密 ROM 判定为"未加密"
    {
        const std::vector<u8> r = MakeDecryptedRom();
        chk("K1", !CPS2::IsEncrypted(r), "已解密 ROM（SP=0xFF0000 / PC=0x200）判定为未加密");
    }

    // K2 加密 ROM 判定为"加密"
    {
        const std::vector<u8> r = MakeEncryptedRom();
        chk("K2", CPS2::IsEncrypted(r), "复位向量不合法 ⇒ 判定为加密");
    }

    // K3 PC 处全 0 ⇒ 判定为加密
    {
        std::vector<u8> r = MakeDecryptedRom();
        r[0x200] = 0x00; r[0x201] = 0x00; r[0x202] = 0x00; r[0x203] = 0x00;
        chk("K3", CPS2::IsEncrypted(r), "PC 处全 0x0000 ⇒ 判定为加密（合法代码极少如此）");
    }

    // K4 过小 ROM
    {
        std::vector<u8> r(0x10, 0x00);
        chk("K4", !CPS2::IsEncrypted(r), "过小 ROM（< 256B）不判加密（由 LoadRom 拒绝）");
    }

    // K5 LoadRom 拒绝加密 ROM 并给出明确原因
    {
        CPS2 c;
        std::string err;
        const bool ok = c.LoadRom(MakeEncryptedRom(), err);
        chk("K5", !ok && err.find("加密") != std::string::npos && err.find("不做") != std::string::npos,
            "LoadRom 拒绝加密 ROM，且错误信息明说「不做加密破解」");
    }

    // K6 LoadRom 接受已解密 ROM
    {
        CPS2 c;
        std::string err;
        const bool ok = c.LoadRom(MakeDecryptedRom(), err);
        chk("K6", ok && !c.encrypted && c.rom.size() == 0x1000,
            "LoadRom 接受已解密 ROM");
    }

    // K7 解密表校验：正确的表通过
    {
        u8 table[256];
        for (int i = 0; i < 256; i++) table[i] = (u8)(i ^ 0x5A);
        const u8 enc[4] = { 0x00, 0x01, 0xFF, 0x5A };
        const u8 plain[4] = { 0x5A, 0x5B, 0xA5, 0x00 };
        chk("K7", CPS2::VerifyTable(table, 256, enc, plain, 4),
            "解密表校验：正确的表（table[i] = i ^ 0x5A）通过");
    }

    // K8 解密表校验：错误的表被拒
    {
        u8 table[256];
        for (int i = 0; i < 256; i++) table[i] = (u8)i;      // 恒等表（错）
        const u8 enc[2] = { 0x00, 0x01 };
        const u8 plain[2] = { 0x5A, 0x5B };
        chk("K8", !CPS2::VerifyTable(table, 256, enc, plain, 2),
            "解密表校验：错误的表（恒等映射）被拒");
    }

    // K9 解密表校验：越界索引被拒
    {
        u8 table[16];
        for (int i = 0; i < 16; i++) table[i] = 0;
        const u8 enc[1] = { 0xF0 };                           // 索引 240 >= 16
        const u8 plain[1] = { 0 };
        chk("K9", !CPS2::VerifyTable(table, 16, enc, plain, 1),
            "解密表校验：索引越界（0xF0 对 16 字节表）被拒");
    }

    std::printf("cps2 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

int RunCps2Status()
{
    std::printf("cps2 状态（Capcom System 2 —— **骨架**）\n");
    std::printf("--------------------------------------------------------\n");
    std::printf("已实现：\n");
    std::printf("  + 加密 ROM 检测（复位向量合法性 + PC 处指令合理性）\n");
    std::printf("  + 解密表校验（已知明文对，不生成密钥）\n");
    std::printf("  + LoadRom 对加密 ROM **明确拒绝**并说明原因\n");
    std::printf("明确缺口：\n");
    std::printf("  + **68K 执行**（Musashi 复用，经 g_m68kAlt；与 NeoGeo 共用需成对 Attach/Detach）\n");
    std::printf("  + **QSound**（16 通道 ADPCM，**复用 NeoGeo::AdpcmDecode** 纯函数、左右声道独立）\n");
    std::printf("  + **图形层**（三层 8x8/16x16/32x32 + 调色板 + 滚动 + 翻转）\n");
    std::printf("  + **CPS-B 寄存器接入总线**（0x800100 滚动 / 0x800140 层基址，真实地址可读写）\n");
    std::printf("  + **精灵优先级交错**（0x800150+layer 层优先级 / 0x800154 精灵，0=最上）\n");
    std::printf("  + **CPS-B 位定义精确化**（滚动 bit0-9 位置 / bit10-15 模式；层基址低 4 位丢弃；行滚动表）\n");
    std::printf("  + **逐行优先级**（0x800170+layer 表指针，每扫描线独立决定精灵在层之上/之下）\n");
    std::printf("  + **精灵层**（16x16 块、尺寸 1..8 倍、翻转、0xFF00 表尾、独立瓦片区 0x20000）\n");
    std::printf("  - 加密破解 **明确不做**（只做解密后的 ROM 可直接跑）\n");
    std::printf("考卷  : 加密 9 + 68K 7 + 图形 16 + 精灵 8 + QSound 7 + 中断 7 + 逐行优先级 4 = 58 条\n");
    std::printf("命令  : --cps2-perf / --cps2-cheat / --cps2-sample / --cps2-audio\n");
    std::printf("样例  : gfxRam 全空时渲染内置图案（棋盘+对角线+边框；**不是游戏画面**）\n");
    std::printf("--------------------------------------------------------\n");
    std::printf("缺口  : 1 条\n");
    std::printf("商业卡带：否（**脚手架**）\n");
    std::printf("结论：脚手架阶段 —— 九层齐备（加密/68K/三层/精灵/QSound/中断），但**CPS-B 寄存器是简化布局**，不能跑任何商业 ROM。\n");
    return 0;
}

// ===== R1299: CPS2 68K 考卷 =====
extern "C" {
unsigned int m68k_get_reg(void* context, int reg);
}

int RunCps2CpuExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    // 造已解密的 CPS2 测试 ROM：SP=0x0090F000、PC=0x000200
    std::vector<u8> rom(0x10000, 0x4E);   // 0x4E71 = NOP
    rom[0] = 0x00; rom[1] = 0x90; rom[2] = 0xF0; rom[3] = 0x00;   // SP
    rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;   // PC = 0x200
    // 只做一件事：MOVE.L #$CAFE1234, D0 然后原地循环（BRA.S *）
    //   **不用 RTS** —— 没有调用者，RTS 会跳到垃圾地址执行后面的填充字节
    const u8 code[] = {
        0x20, 0x3C, 0xCA, 0xFE, 0x12, 0x34,   // MOVE.L #$CAFE1234, D0
        0x60, 0xFE                             // BRA.S *（原地循环）
    };
    for (size_t i = 0; i < sizeof(code); i++) rom[0x200 + i] = code[i];

    CPS2* c = new CPS2();
    std::string err;
    if (!c->LoadRom(rom, err)) {
        std::printf("FAIL: 测试 ROM 加载失败: %s\n", err.c_str());
        delete c;
        return 1;
    }

    // L1 真的执行
    c->AttachM68k();
    c->RunFrame();
    const unsigned int d0 = m68k_get_reg(nullptr, 0);
    c->DetachM68k();
    std::printf("    [诊断] d0=0x%08X mainRam[0x10]=0x%02X frames=%llu cycles=%llu encrypted=%d\n",
                d0, c->mainRam[0x10],
                (unsigned long long)c->frameCount, (unsigned long long)c->cyclesRun,
                (int)c->encrypted);
    chk("L1", d0 == 0xCAFE1234u, "MOVE.L #$CAFE1234, D0 真的执行（D0 值正确）");

    // L1b 主 RAM 写入（独立 ROM）
    {
        std::vector<u8> rom2(0x10000, 0x4E);
        rom2[0] = 0x00; rom2[1] = 0x90; rom2[2] = 0xF0; rom2[3] = 0x00;
        rom2[4] = 0x00; rom2[5] = 0x00; rom2[6] = 0x02; rom2[7] = 0x00;
        const u8 code2[] = {
            0x13, 0xFC, 0x00, 0x77, 0x00, 0x90, 0x00, 0x10,   // MOVE.B #$77, $00900010
            0x60, 0xFE                                          // BRA.S *
        };
        for (size_t i = 0; i < sizeof(code2); i++) rom2[0x200 + i] = code2[i];
        CPS2* c2 = new CPS2();
        std::string e2;
        bool ok2 = false;
        if (c2->LoadRom(rom2, e2)) {
            c2->AttachM68k();
            c2->RunFrame();
            c2->DetachM68k();
            ok2 = (c2->mainRam[0x10] == 0x77);
        }
        delete c2;
        chk("L1b", ok2, "MOVE.B #$77, $00900010 真的写进 CPS2 主 RAM");
    }

    // L2 两核互不干扰（**本轮最关键**）
    {
        NeoGeo* n = new NeoGeo();
        std::vector<u8> nrom(0x1000, 0x00);
        nrom[0] = 0x00; nrom[1] = 0x10; nrom[2] = 0xF0; nrom[3] = 0x00;
        nrom[4] = 0x00; nrom[5] = 0x00; nrom[6] = 0x02; nrom[7] = 0x00;
        nrom[0x200] = 0x60; nrom[0x201] = 0xFE;   // BRA.S *（原地循环）
        n->LoadProm(nrom);
        n->Reset();

        n->AttachM68k();        // NeoGeo 先占
        c->AttachM68k();        // CPS2 后占（覆盖）
        n->DetachM68k();        // NeoGeo 撤销 —— **不应清掉 CPS2 的**
        c->Reset();             // 重跑
        c->AttachM68k();
        c->RunFrame();
        const unsigned int d0b = m68k_get_reg(nullptr, 0);
        c->DetachM68k();
        chk("L2", d0b == 0xCAFE1234u,
            "NeoGeo attach→CPS2 attach→NeoGeo detach ⇒ CPS2 仍有效（Detach 只清自己的）");
        delete n;
    }

    // L3 detach 后 hooks 为空
    {
        c->AttachM68k();
        c->DetachM68k();
        // 无法直接读 g_m68kAlt（extern 声明在 .cpp），改用"再跑一帧不崩"间接验
        c->frameCount = 0;
        c->RunFrame();
        chk("L3", c->frameCount == 1, "detach 后再跑帧不崩（hooks 已清）");
    }

    // L4 ROM 只读
    {
        const u8 before = c->Rd8(0x000010);
        const u64 cntBefore = c->romWritesIgnored;
        c->Wr8(0x000010, 0xFF);
        chk("L4", c->Rd8(0x000010) == before && c->romWritesIgnored == cntBefore + 1,
            "ROM 只读（写被忽略并计数）");
    }

    // L5 主 RAM 在 0x900000
    {
        c->Wr8(0x900020, 0xAB);
        const bool inRange = (c->Rd8(0x900020) == 0xAB);
        const bool notCps1 = (c->Rd8(0xFF0020) == 0xFF);   // CPS1 的地址在 CPS2 上未映射
        chk("L5", inRange && notCps1, "主 RAM 在 0x900000（0xFF0000 未映射）");
    }

    // L6 未映射
    {
        chk("L6", c->Rd8(0x500000) == 0xFF && c->Rd8(0xFFFFFE) == 0xFF,
            "未映射区读 0xFF");
    }

    delete c;
    std::printf("cps2-cpu 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1301: CPS2 图形层考卷 =====
int RunCps2VideoExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    CPS2* c = new CPS2();
    std::vector<u8> rom(0x1000, 0x00);
    rom[0] = 0x00; rom[1] = 0x90; rom[2] = 0xF0; rom[3] = 0x00;
    rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;
    rom[0x200] = 0x60; rom[0x201] = 0xFE;
    std::string err;
    c->LoadRom(rom, err);

    // 设调色板：0 = 黑，1 = 红（满亮），2 = 绿
    auto setPal = [&](int idx, u16 v) {
        c->gfxRam[idx * 2] = (u8)(v >> 8);
        c->gfxRam[idx * 2 + 1] = (u8)(v & 0xFF);
    };

    // V1 空 gfxRam ⇒ 全背景
    {
        c->Reset();
        setPal(0, 0x0000);
        c->RenderFrame();
        bool allBg = true;
        for (int i = 0; i < 384 * 224; i++) if (c->fbCps2[i] != 0) { allBg = false; break; }
        chk("V1", allBg, "空 gfxRam ⇒ 全背景色");
    }

    // V2 写一个瓦片 ⇒ 出现非背景
    {
        c->Reset();
        setPal(0, 0x0000);
        setPal(1, 0x0F00);          // 红（亮度 0 + R=0xF）
        // 层 0 第 0 格 = code 0，调色板 0
        const u32 e = 0x6000;
        c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;        // code = 0
        c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;    // attr = 0（pal 0）
        // 瓦片 0 的数据：全 1（像素值 1）
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        c->RenderFrame();
        chk("V2", c->fbCps2[0] == c->pal565[1], "写一个瓦片 ⇒ 左上角出现像素值 1 的颜色");
    }

    // V3 透明不覆盖
    {
        c->Reset();
        setPal(0, 0x0F00);          // 背景 = 红
        setPal(1, 0x00F0);          // 绿
        const u32 e = 0x6000;
        c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
        c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x00;   // 全 0 = 透明
        c->RenderFrame();
        chk("V3", c->fbCps2[0] == c->pal565[0], "透明像素（ci=0）不覆盖背景");
    }

    // V4 调色板项不同 ⇒ 颜色不同
    {
        c->Reset();
        setPal(0, 0x0000);
        setPal(1, 0x0F00);          // 组 0 色 1 = 红
        setPal(17, 0x00F0);         // **组 1 色 1 = 绿**（pal=1 时取 pal565[1*16+1]）
        // attr 的 pal 字段 = 0 vs 1（同 ci=1，不同调色板组）
        const u32 e = 0x6000;
        c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
        c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;      // pal 0
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        c->RenderFrame();
        const u16 c0 = c->fbCps2[0];

        c->gfxRam[e + 3] = 1;                              // pal 1
        c->RenderFrame();
        const u16 c1 = c->fbCps2[0];
        chk("V4", c0 == c->pal565[1] && c1 == c->pal565[17] && c0 != c1,
            "调色板组 0 vs 1 ⇒ 取到不同颜色");
    }

    // V5 滚动寄存器生效
    {
        c->Reset();
        setPal(0, 0x0000);
        setPal(1, 0x0F00);
        const u32 e = 0x6000;
        c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
        c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        // 只让**第 1 格**有瓦片（第 0 格留空）—— 这样滚动可观测
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x00;      // 瓦片 0 = 透明
        for (int i = 0; i < 64; i++) c->gfxRam[0x16040 + i] = 0x11;      // 瓦片 1 = 全 1
        const u32 e1 = 0x6000 + 4;                                       // 第 1 格
        c->gfxRam[e1] = 0; c->gfxRam[e1 + 1] = 1;                        // code = 1
        c->gfxRam[e1 + 2] = 0; c->gfxRam[e1 + 3] = 0;                    // pal 0

        // 滚动 X = 0 ⇒ 第 1 格在 x=8..15，x=0 是背景
        // R1310: 写**真实 CPS-B 地址**（0x800100 = 层 0 滚动 X）
        c->Wr8(0x800100, 0x00); c->Wr8(0x800101, 0x00);   // 滚动 X = 0
        c->RenderFrame();
        const bool before = (c->fbCps2[0] == c->pal565[0]) && (c->fbCps2[8] == c->pal565[1]);
        // 滚动 X = 8 ⇒ 第 1 格移到 x=0..7
        c->Wr8(0x800100, 0x00); c->Wr8(0x800101, 0x08);
        c->RenderFrame();
        const bool after = (c->fbCps2[0] == c->pal565[1]);
        chk("V5", before && after, "滚动 X=0→8 ⇒ 第 1 格从 x=8 移到 x=0（寄存器生效）");
    }

    // V6 三层叠加顺序（R1311: 显式设优先级，层 0 = 0 最上）
    {
        c->Reset();
        setPal(0, 0x0000);
        setPal(1, 0x0F00);          // 红（层 0）
        setPal(2, 0x00F0);          // 绿（层 2）
        c->Wr8(0x800150, 0);        // 层 0 优先级 0（最上）
        c->Wr8(0x800151, 1);        // 层 1 优先级 1
        c->Wr8(0x800152, 2);        // 层 2 优先级 2
        c->Wr8(0x800154, 3);        // 精灵优先级 3（最下）
        // 层 2（最底）：格子 0 = code 0，pal 1 → 色 17
        const u32 e2 = 0x6000u + 2u * 0x800u;
        c->gfxRam[e2] = 0; c->gfxRam[e2 + 1] = 0;
        c->gfxRam[e2 + 2] = 0; c->gfxRam[e2 + 3] = 1;
        for (int i = 0; i < 64; i++) c->gfxRam[0x18000 + i] = 0x22;   // 层 2 瓦片全 2
        // 层 0（最上）：格子 0 = code 0，pal 0 → 色 1
        const u32 e0 = 0x6000;
        c->gfxRam[e0] = 0; c->gfxRam[e0 + 1] = 0;
        c->gfxRam[e0 + 2] = 0; c->gfxRam[e0 + 3] = 0;
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;     // 层 0 瓦片全 1
        c->RenderFrame();
        chk("V6", c->fbCps2[0] == c->pal565[1], "层 0（最上）覆盖层 2（最底）");
    }

    // V7 CPS-B 区可读写（R1310）
    {
        c->Reset();
        c->Wr8(0x800100, 0x12);
        c->Wr8(0x800101, 0x34);
        const bool ok = (c->Rd8(0x800100) == 0x12) && (c->Rd8(0x800101) == 0x34);
        // 边界：0x800180 不该被当寄存器
        const bool edge = (c->Rd8(0x800180) == 0xFF);
        chk("V7", ok && edge, "CPS-B 区 0x800100 可读写、0x800180 边界外读 0xFF");
    }

    // V8 层基址寄存器（R1312: 16 位 + >>4<<12 语义）
    {
        c->Reset();
        // 0x0040 >> 4 = 0x4 ⇒ <<12 = 0x4000
        c->Wr8(0x800140, 0x00); c->Wr8(0x800141, 0x40);
        const u32 b0 = c->CpsLayerBase(0);
        // 0x004F >> 4 = 0x4 ⇒ 仍是 0x4000（低 4 位被丢弃）
        c->Wr8(0x800140, 0x00); c->Wr8(0x800141, 0x4F);
        const u32 b1 = c->CpsLayerBase(0);
        // 0x0080 >> 4 = 0x8 ⇒ 0x8000
        c->Wr8(0x800140, 0x00); c->Wr8(0x800141, 0x80);
        const u32 b2 = c->CpsLayerBase(0);
        chk("V8", b0 == 0x4000 && b1 == 0x4000 && b2 == 0x8000,
            "层基址 = (寄存器>>4)<<12（0x40→0x4000, 0x4F→0x4000, 0x80→0x8000）");
    }

    // B1 滚动 bit0-9 有效、bit10-15 不参与位置（R1312）
    {
        c->Reset();
        // 0x03FF ⇒ 低 10 位 = 0x3FF、模式 0
        c->Wr8(0x800100, 0x03); c->Wr8(0x800101, 0xFF);
        const int x1 = c->CpsScrollX(0);
        // 0xFFFF ⇒ 低 10 位 = 0x3FF、模式 = 0x3F
        c->Wr8(0x800100, 0xFF); c->Wr8(0x800101, 0xFF);
        const int x2 = c->CpsScrollX(0);
        const int mode = c->CpsScrollMode(0);
        chk("B1", x1 == 0x3FF && x2 == 0x3FF && mode == 0x3F,
            "滚动 bit0-9 是位置、bit10-15 是模式位（0xFFFF ⇒ 位置 0x3FF、模式 0x3F）");
    }

    // B2 层基址位域（R1312c: 低 4 位丢弃，高位 × 0x1000）
    {
        c->Reset();
        // 0x0123 → (0x123>>4)&0xFF = 0x12 ⇒ 0x12 * 0x1000 = 0x12000
        c->Wr8(0x800140, 0x01); c->Wr8(0x800141, 0x23);
        const u32 b1 = c->CpsLayerBase(0);
        // 0x0127 → 同样 0x12 ⇒ 0x12000（低 4 位被丢弃）
        c->Wr8(0x800140, 0x01); c->Wr8(0x800141, 0x27);
        const u32 b2 = c->CpsLayerBase(0);
        // 0x0010 → 0x1 ⇒ 0x1000
        c->Wr8(0x800140, 0x00); c->Wr8(0x800141, 0x10);
        const u32 b3 = c->CpsLayerBase(0);
        chk("B2", b1 == 0x12000 && b2 == 0x12000 && b3 == 0x1000,
            "层基址低 4 位丢弃（0x123→0x12000, 0x127→0x12000, 0x010→0x1000）");
    }

    // B3 行滚动模式生效
    {
        c->Reset();
        setPal(0, 0x0010); setPal(1, 0x0F00);
        // 层 0 瓦片 0 = 全 1（红）
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        // 层 0 层图：全 code 0
        for (int gy = 0; gy < 64; gy++)
            for (int gx = 0; gx < 64; gx++) {
                const u32 e = 0x6000u + (u32)(gy * 64 + gx) * 4u;
                c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
                c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
            }
        // 行滚动表在 gfxRam[0x100]（指针 0x100/2 = 0x80）
        c->Wr8(0x800160, 0x00); c->Wr8(0x800161, 0x80);
        // 表：第 0 行偏移 0、第 1 行偏移 8
        c->gfxRam[0x100] = 0x00; c->gfxRam[0x101] = 0x00;
        c->gfxRam[0x102] = 0x00; c->gfxRam[0x103] = 0x08;

        // 模式关：两行相同
        c->Wr8(0x800100, 0x00); c->Wr8(0x800101, 0x00);
        c->RenderFrame();
        const bool modeOff = (c->CpsRowScroll(0, 0) == 0 && c->CpsRowScroll(0, 1) == 8);

        // 模式开（bit10 = 1）：第 1 行偏移 8 ⇒ 瓦片号变 1（该格 code 0，瓦片 0 全红，看不出）
        //   改成：让瓦片 1 全绿，第 1 行偏移 8 后取到第 1 格（code 1）
        for (int i = 0; i < 64; i++) c->gfxRam[0x16040 + i] = 0x22;
        for (int gx = 0; gx < 64; gx++) {
            const u32 e = 0x6000u + (u32)(1 * 64 + gx) * 4u;
            c->gfxRam[e + 3] = 1;      // 第 1 行全用 pal 1
        }
        // 第 1 格（gx=0）code 改成 1 ⇒ 瓦片 1（0x22 ⇒ ci=2，查 pal565[18]，需设）
        setPal(18, 0x00F0);
        const u32 e1 = 0x6000u + (u32)(1 * 64 + 1) * 4u;   // 第 1 行第 1 格
        c->gfxRam[e1] = 0; c->gfxRam[e1 + 1] = 1;          // code = 1
        c->Wr8(0x800100, 0x04); c->Wr8(0x800101, 0x00);    // bit10 = 1 ⇒ 行滚动模式
        c->RenderFrame();
        // 第 1 行 (y=1) 的 x=0 处：scx=0 + rowAdd=8 ⇒ tx=1 ⇒ code 1 ⇒ 瓦片 1 ⇒ 绿
        const u16 px = c->fbCps2[1 * 384 + 0];
        chk("B3", modeOff && px == c->pal565[18],
            "行滚动模式开 ⇒ 第 1 行 x=0 取到第 1 格（绿），第 0 行不受影响");
    }

    // B4 行滚动表越界安全
    {
        c->Reset();
        c->Wr8(0x800160, 0xFF); c->Wr8(0x800161, 0xFF);   // 指针极大
        const int v = c->CpsRowScroll(0, 100);
        c->Wr8(0x800100, 0x04); c->Wr8(0x800101, 0x00);    // 模式开
        c->RenderFrame();                                  // 不崩
        chk("B4", v == 0 && c->renderedFrames > 0, "行滚动表指针越界 ⇒ 返回 0 且渲染不崩");
    }

    // P1 默认（精灵 0、层 1/2/3）⇒ 精灵在最上
    {
        c->Reset();
        setPal(0, 0x0010); setPal(1, 0x0F00); setPal(2, 0x00F0);   // 背景非零，可区分
        c->Wr8(0x800150, 1); c->Wr8(0x800151, 2); c->Wr8(0x800152, 3);
        c->Wr8(0x800154, 0);                 // 精灵最上
        // 层 0 铺红
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        for (int g = 0; g < 40 * 32; g++) {
            const u32 e = 0x6000 + (u32)g * 4;
            c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
            c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        }
        // 精灵铺绿（pal 1 ⇒ 色 17）
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x11;   // ci=1 ⇒ pal565[17]
        const u32 e0 = 0x5000;
        c->gfxRam[e0] = 0; c->gfxRam[e0 + 1] = 10;
        c->gfxRam[e0 + 2] = 0; c->gfxRam[e0 + 3] = 10;
        c->gfxRam[e0 + 4] = 0; c->gfxRam[e0 + 5] = 0;
        c->gfxRam[e0 + 6] = 0; c->gfxRam[e0 + 7] = 1;      // pal 1
        const u32 e1 = 0x5008;
        c->gfxRam[e1 + 6] = 0xFF; c->gfxRam[e1 + 7] = 0;   // 表尾
        c->RenderFrame();
        chk("P1", c->fbCps2[10 * 384 + 10] == c->pal565[17],
            "精灵优先级 0 / 层 1,2,3 ⇒ 精灵在最上");
    }

    // P2 精灵最下、层 0 最上 ⇒ 层 0 盖住精灵
    {
        c->Reset();
        setPal(0, 0x0010); setPal(1, 0x0F00); setPal(2, 0x00F0);   // 背景非零，可区分
        c->Wr8(0x800150, 0);                 // 层 0 最上
        c->Wr8(0x800151, 1); c->Wr8(0x800152, 2);
        c->Wr8(0x800154, 3);                 // 精灵最下
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;   // 层 0 红
        for (int g = 0; g < 40 * 32; g++) {
            const u32 e = 0x6000 + (u32)g * 4;
            c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
            c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        }
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x11;   // ci=1 ⇒ pal565[17]   // 精灵绿
        const u32 e0 = 0x5000;
        c->gfxRam[e0] = 0; c->gfxRam[e0 + 1] = 10;
        c->gfxRam[e0 + 2] = 0; c->gfxRam[e0 + 3] = 10;
        c->gfxRam[e0 + 4] = 0; c->gfxRam[e0 + 5] = 0;
        c->gfxRam[e0 + 6] = 0; c->gfxRam[e0 + 7] = 1;
        const u32 e1 = 0x5008;
        c->gfxRam[e1 + 6] = 0xFF; c->gfxRam[e1 + 7] = 0;
        c->RenderFrame();
        chk("P2", c->fbCps2[10 * 384 + 10] == c->pal565[1],
            "精灵优先级 3 / 层 0 优先级 0 ⇒ 层 0 盖住精灵（红）");
    }

    // P3 同优先级时精灵在层之上
    {
        c->Reset();
        setPal(0, 0x0010); setPal(1, 0x0F00); setPal(2, 0x00F0);   // 背景非零，可区分
        c->Wr8(0x800150, 0); c->Wr8(0x800151, 1); c->Wr8(0x800152, 2);
        c->Wr8(0x800154, 0);                 // 精灵与层 0 同为 0
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        for (int g = 0; g < 40 * 32; g++) {
            const u32 e = 0x6000 + (u32)g * 4;
            c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
            c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        }
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x11;   // ci=1 ⇒ pal565[17]
        const u32 e0 = 0x5000;
        c->gfxRam[e0] = 0; c->gfxRam[e0 + 1] = 10;
        c->gfxRam[e0 + 2] = 0; c->gfxRam[e0 + 3] = 10;
        c->gfxRam[e0 + 4] = 0; c->gfxRam[e0 + 5] = 0;
        c->gfxRam[e0 + 6] = 0; c->gfxRam[e0 + 7] = 1;
        const u32 e1 = 0x5008;
        c->gfxRam[e1 + 6] = 0xFF; c->gfxRam[e1 + 7] = 0;
        c->RenderFrame();
        chk("P3", c->fbCps2[10 * 384 + 10] == c->pal565[17],
            "精灵与层 0 同为优先级 0 ⇒ 精灵在层之上（绿）");
    }

    // P4 三层相对顺序随优先级改变
    {
        c->Reset();
        setPal(0, 0x0010); setPal(1, 0x0F00); setPal(2, 0x00F0);   // 背景非零，可区分
        c->Wr8(0x800154, 3);                 // 精灵最下
        // 层 0 用瓦片 0（红）、层 2 用瓦片 1（绿），三层都铺满
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        for (int g = 0; g < 40 * 32; g++) {
            const u32 e = 0x6000 + (u32)g * 4;
            c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
            c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        }
        // 层 2 用 pal 1 ⇒ 色 17
        const u32 e2 = 0x6000 + 2u * 0x4000u;
        c->gfxRam[e2] = 0; c->gfxRam[e2 + 1] = 0;
        c->gfxRam[e2 + 2] = 0; c->gfxRam[e2 + 3] = 1;
        // 层 2 的瓦片数据（32x32 基 0x18000）—— ci=1 ⇒ 查 pal565[17]
        for (int i = 0; i < 64 * 16; i++) c->gfxRam[0x18000 + i] = 0x11;

        // 情况 A：层 0 优先 0、层 2 优先 2 ⇒ 层 0（红）在上
        c->Wr8(0x800150, 0); c->Wr8(0x800151, 1); c->Wr8(0x800152, 2);
        c->RenderFrame();
        const u16 a = c->fbCps2[0];
        // 情况 B：层 0 优先 2、层 2 优先 0 ⇒ 层 2（绿）在上
        c->Wr8(0x800150, 2); c->Wr8(0x800152, 0);
        c->RenderFrame();
        const u16 b = c->fbCps2[0];
        chk("P4", a == c->pal565[1] && b == c->pal565[17] && a != b,
            "层优先级互换 ⇒ 上层从红变绿（三层相对顺序可变）");
    }

    delete c;
    std::printf("cps2-video 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1302: CPS2 精灵层考卷 =====
int RunCps2SpriteExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    CPS2* c = new CPS2();
    std::vector<u8> rom(0x1000, 0x00);
    rom[0] = 0x00; rom[1] = 0x90; rom[2] = 0xF0; rom[3] = 0x00;
    rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;
    rom[0x200] = 0x60; rom[0x201] = 0xFE;
    std::string err;
    c->LoadRom(rom, err);

    auto setPal = [&](int idx, u16 v) {
        c->gfxRam[idx * 2] = (u8)(v >> 8);
        c->gfxRam[idx * 2 + 1] = (u8)(v & 0xFF);
    };
    // 写一个精灵项
    auto putSprite = [&](int i, int x, int y, int code, int pal,
                         bool fx, bool fy, int bw, int bh) {
        const u32 e = 0x5000 + (u32)i * 8;
        c->gfxRam[e]     = (u8)(x >> 8); c->gfxRam[e + 1] = (u8)(x & 0xFF);
        c->gfxRam[e + 2] = (u8)(y >> 8); c->gfxRam[e + 3] = (u8)(y & 0xFF);
        c->gfxRam[e + 4] = (u8)(code >> 8); c->gfxRam[e + 5] = (u8)(code & 0xFF);
        const u16 attr = (u16)((pal & 0x1F) | (fx ? 0x20 : 0) | (fy ? 0x40 : 0)
                               | (((bw == 2) ? 1 : 0) << 8) | (((bh == 2) ? 1 : 0) << 12));
        c->gfxRam[e + 6] = (u8)(attr >> 8); c->gfxRam[e + 7] = (u8)(attr & 0xFF);
    };
    auto putEnd = [&](int i) {
        const u32 e = 0x5000 + (u32)i * 8;
        c->gfxRam[e + 6] = 0xFF; c->gfxRam[e + 7] = 0x00;
    };
    // 层 1（16x16）瓦片全 v
    auto fillTile16 = [&](int code, u8 v) {
        // R1302d: 精灵瓦片在 0x20000（与层 1 的 0x10000 分开）
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + code * 4 * 64 + i] = (u8)((v << 4) | v);
    };

    // S1 空表
    {
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        putEnd(0);
        c->RenderFrame();
        bool none = true;
        for (int i = 0; i < 384 * 224; i++) if (c->fbCps2[i] != 0) { none = false; break; }
        chk("S1", none, "空 OBJ 表（attr=0xFF00）⇒ 什么都不画");
    }

    // S2 一个精灵
    {
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        fillTile16(0, 1);
        putSprite(0, 10, 20, 0, 0, false, false, 1, 1);
        putEnd(1);
        c->RenderFrame();
        chk("S2", c->fbCps2[20 * 384 + 10] == c->pal565[1], "一个精灵画在 (10,20)");
    }

    // S3 X/Y 精确
    {
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        fillTile16(0, 1);
        putSprite(0, 100, 60, 0, 0, false, false, 1, 1);
        putEnd(1);
        c->RenderFrame();
        const bool ok = (c->fbCps2[60 * 384 + 100] == c->pal565[1]) &&
                        (c->fbCps2[60 * 384 + 99] == 0) &&
                        (c->fbCps2[59 * 384 + 100] == 0);
        chk("S3", ok, "X/Y 位置精确（四周无溢出）");
    }

    // S4 水平翻转
    {
        // 造"左半实心、右半透明"的 16x16 瓦片
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x00;
        // 左上 8x8 实心（子瓦片 0）
        for (int i = 0; i < 64; i++) c->gfxRam[0x20000 + i] = 0x11;
        putSprite(0, 10, 10, 0, 0, false, false, 1, 1);
        putEnd(1);
        c->RenderFrame();
        const bool noFlip = (c->fbCps2[10 * 384 + 10] == c->pal565[1]);

        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x00;
        for (int i = 0; i < 64; i++) c->gfxRam[0x20000 + i] = 0x11;
        putSprite(0, 10, 10, 0, 0, true, false, 1, 1);
        putEnd(1);
        c->RenderFrame();
        const bool flipped = (c->fbCps2[10 * 384 + 25] == c->pal565[1]);
        chk("S4", noFlip && flipped, "水平翻转把实心块从左上换到右上");
    }

    // S5 表尾停止
    {
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        fillTile16(0, 1);
        putEnd(0);                                    // 第 0 项即表尾
        putSprite(1, 50, 50, 0, 0, false, false, 1, 1);   // 后面有精灵也不该画
        c->RenderFrame();
        chk("S5", c->fbCps2[50 * 384 + 50] == 0, "表尾 0xFF00 停止（后面的精灵不被画）");
    }

    // S6 块尺寸 bw=2
    {
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        fillTile16(0, 1);
        fillTile16(1, 1);
        putSprite(0, 10, 10, 0, 0, false, false, 2, 1);
        putEnd(1);
        c->RenderFrame();
        // bw=2 ⇒ 32 像素宽，x=10..41
        const bool wide = (c->fbCps2[10 * 384 + 40] == c->pal565[1]);
        chk("S6", wide, "块尺寸 bw=2 ⇒ 画到 x=40（32 像素宽）");
    }

    // S7 精灵在层之上
    {
        c->Reset();
        setPal(0, 0x0000);
        setPal(1, 0x0F00);   // 层用红
        setPal(2, 0x00F0);   // 精灵用绿
        // 层 0 铺满瓦片 0（全 1）
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        for (int g = 0; g < 40 * 32; g++) {
            const u32 e = 0x6000 + (u32)g * 4;
            c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
            c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        }
        // 精灵：pal=1 ⇒ 色 17 = 绿
        fillTile16(0, 2);
        putSprite(0, 10, 10, 0, 1, false, false, 1, 1);
        putEnd(1);
        c->RenderFrame();
        chk("S7", c->fbCps2[10 * 384 + 10] == c->pal565[17],
            "精灵（绿）覆盖层（红）");
    }

    // S8 透明不覆盖
    {
        c->Reset();
        setPal(0, 0x0000); setPal(1, 0x0F00);
        // 层铺红
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        for (int g = 0; g < 40 * 32; g++) {
            const u32 e = 0x6000 + (u32)g * 4;
            c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
            c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
        }
        // 精灵瓦片全透明
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x00;
        putSprite(0, 10, 10, 0, 0, false, false, 1, 1);
        putEnd(1);
        c->RenderFrame();
        chk("S8", c->fbCps2[10 * 384 + 10] == c->pal565[1],
            "透明精灵像素不覆盖层（保留红色）");
    }

    delete c;
    std::printf("cps2-sprite 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1303: QSound 考卷 =====
int RunCps2QsoundExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    CPS2* c = new CPS2();
    std::vector<u8> rom(0x1000, 0x00);
    rom[0] = 0x00; rom[1] = 0x90; rom[2] = 0xF0; rom[3] = 0x00;
    rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;
    rom[0x200] = 0x60; rom[0x201] = 0xFE;
    std::string err;
    c->LoadRom(rom, err);

    // 采样 ROM：256 字节全 0x77（正 nibble 7，递增）
    std::vector<u8> qs(256, 0x77);
    c->LoadQsRom(qs);

    // Q1 无通道
    {
        c->Reset();
        c->LoadQsRom(qs);
        s32 l = 0, r = 0;
        for (int i = 0; i < 32; i++) c->QsMix(l, r);
        chk("Q1", l == 0 && r == 0, "无通道播放 ⇒ 输出 0");
    }

    // Q2 一个通道
    {
        c->Reset();
        c->LoadQsRom(qs);
        c->QsStart(0, 0, 64, 1, 63, 63);
        s32 l = 0, r = 0;
        s32 mx = 0;
        for (int i = 0; i < 32; i++) {
            c->QsMix(l, r);
            if (l < 0) { if (-l > mx) mx = -l; } else if (l > mx) mx = l;
        }
        chk("Q2", mx > 0, "一个通道播放 ⇒ 有输出");
    }

    // Q3 16 通道独立
    {
        c->Reset();
        c->LoadQsRom(qs);
        c->QsStart(0, 0, 64, 1, 63, 63);          // 只开 ch0
        s32 l = 0, r = 0;
        for (int i = 0; i < 16; i++) c->QsMix(l, r);
        const u64 ch0 = c->qsCh[0].samples;
        const u64 ch1 = c->qsCh[1].samples;
        chk("Q3", ch0 > 0 && ch1 == 0, "只有 ch0 在播（其它通道状态不受影响）");
    }

    // Q4 左右声道独立
    {
        c->Reset();
        c->LoadQsRom(qs);
        c->QsStart(0, 0, 64, 1, 0, 63);           // 左 0、右满
        s32 l = 0, r = 0;
        s32 mxL = 0, mxR = 0;
        for (int i = 0; i < 32; i++) {
            c->QsMix(l, r);
            if (l < 0 ? -l > mxL : l > mxL) mxL = (l < 0 ? -l : l);
            if (r < 0 ? -r > mxR : r > mxR) mxR = (r < 0 ? -r : r);
        }
        chk("Q4", mxL == 0 && mxR > 0, "volL=0 / volR=63 ⇒ 左静右响（声道独立）");
    }

    // Q5 播到 end 自停
    {
        c->Reset();
        c->LoadQsRom(qs);
        c->QsStart(0, 0, 4, 1, 63, 63);           // 4 字节 = 8 nibble
        s32 l = 0, r = 0;
        for (int i = 0; i < 64; i++) c->QsMix(l, r);
        chk("Q5", !c->qsCh[0].playing, "播到 end（4 字节）后自动停");
    }

    // Q6 速率生效
    {
        c->Reset();
        c->LoadQsRom(qs);
        c->QsStart(0, 0, 64, 1, 63, 63);
        s32 l = 0, r = 0;
        for (int i = 0; i < 64; i++) c->QsMix(l, r);
        const u64 n1 = c->qsTotal;

        c->Reset();
        c->LoadQsRom(qs);
        c->QsStart(0, 0, 64, 2, 63, 63);          // rate=2
        for (int i = 0; i < 64; i++) c->QsMix(l, r);
        const u64 n2 = c->qsTotal;
        chk("Q6", n2 > 0 && n2 < n1, "rate=2 ⇒ 输出样本数少于 rate=1");
    }

    // Q7 解码器复用验证
    {
        s32 p1 = 0, s1 = 127;
        s32 p2 = 0, s2 = 127;
        const s32 a = NeoGeo::AdpcmDecode(p1, s1, 0x7);
        const s32 b = NeoGeo::AdpcmDecode(p2, s2, 0x7);
        chk("Q7", a == b && p1 == p2 && s1 == s2,
            "同输入下两次 AdpcmDecode 结果一致（纯函数，可安全复用）");
    }

    delete c;
    std::printf("cps2-qsound 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1304: 中断 + 接入 yeng 考卷 =====
int RunCps2IrqExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    CPS2* c = new CPS2();
    std::vector<u8> rom(0x1000, 0x00);
    rom[0] = 0x00; rom[1] = 0x90; rom[2] = 0xF0; rom[3] = 0x00;
    rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;
    rom[0x200] = 0x60; rom[0x201] = 0xFE;
    std::string err;
    c->LoadRom(rom, err);

    // I1 未使能 ⇒ 不挂起
    {
        c->Reset();
        c->gfxRam[0x2100] = 0x00;
        c->IrqTick();
        chk("I1", c->irqPending == 0 && c->irqVblankCount == 0, "未使能 ⇒ 不挂起");
    }

    // I2 使能 ⇒ 挂起 + 计数
    {
        c->Reset();
        c->gfxRam[0x2100] = 0x01;
        const u64 before = c->irqVblankCount;
        c->IrqTick();
        chk("I2", (c->irqPending & CPS2::kIrqVblank) && c->irqVblankCount == before + 1,
            "bit0 使能 ⇒ 挂起 VBlank 且计数 +1");
    }

    // I3 应答清挂起
    {
        c->Reset();
        c->gfxRam[0x2100] = 0x01;
        c->IrqTick();
        const bool pending = (c->irqPending & CPS2::kIrqVblank) != 0;
        const u64 ackBefore = c->irqAckCount;
        c->IrqAck();
        chk("I3", pending && c->irqPending == 0 && c->irqAckCount == ackBefore + 1,
            "应答清挂起并计数");
    }

    // I4 RunFrame 每帧发一次
    {
        c->Reset();
        c->AttachM68k();
        c->gfxRam[0x2100] = 0x01;
        const u64 before = c->irqVblankCount;
        c->RunFrame();
        c->RunFrame();
        c->DetachM68k();
        chk("I4", c->irqVblankCount == before + 2, "RunFrame 每帧发一次 VBlank");
    }

    // I5 存档往返
    {
        c->Reset();
        c->gfxRam[0x2100] = 0x01;
        c->mainRam[0x10] = 0xAB;
        c->gfxRam[0x8000] = 0xCD;
        std::vector<u8> st;
        const bool saved = c->SaveState(st);
        c->mainRam[0x10] = 0;
        c->gfxRam[0x8000] = 0;
        const bool loaded = c->LoadState(st);
        chk("I5", saved && loaded && c->mainRam[0x10] == 0xAB && c->gfxRam[0x8000] == 0xCD,
            "存档往返：主 RAM 与 gfxRam 都恢复");
    }

    // I6 存档拒绝垃圾/截断/空
    {
        c->Reset();
        std::vector<u8> st;
        c->SaveState(st);
        std::vector<u8> junk(st.size(), 0xA5);
        const bool rejJunk = !c->LoadState(junk);
        std::vector<u8> half(st.begin(), st.begin() + (long)(st.size() / 2));
        const bool rejHalf = !c->LoadState(half);
        std::vector<u8> empty;
        const bool rejEmpty = !c->LoadState(empty);
        chk("I6", rejJunk && rejHalf && rejEmpty, "存档拒绝垃圾/截断/空");
    }

    // I7 接入 yeng（CoreById + 契约）
    {
        IEmulatorCore* core = CoreById("cps2");
        bool ok = (core != nullptr);
        if (ok) {
            ok = (core->ScreenWidth() == 384 && core->ScreenHeight() == 224 &&
                  core->ScreenCount() == 1 && core->SampleRate() > 0 &&
                  core->GetScreen(1) == nullptr);      // 越界 nullptr
        }
        chk("I7", ok, "CoreById(cps2) 非空、尺寸 384x224、GetScreen(越界) 为 nullptr");
    }

    delete c;
    std::printf("cps2-irq 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1316: 逐行优先级考卷 =====
int RunCps2RowPriExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    CPS2* c = new CPS2();
    std::vector<u8> rom(0x1000, 0x00);
    rom[0] = 0x00; rom[1] = 0x90; rom[2] = 0xF0; rom[3] = 0x00;
    rom[4] = 0x00; rom[5] = 0x00; rom[6] = 0x02; rom[7] = 0x00;
    rom[0x200] = 0x60; rom[0x201] = 0xFE;
    std::string err;
    c->LoadRom(rom, err);

    auto setPal = [&](int idx, u16 v) {
        c->gfxRam[idx * 2] = (u8)(v >> 8);
        c->gfxRam[idx * 2 + 1] = (u8)(v & 0xFF);
    };

    // 场景：层 0 全红（pal0/ci1）、精灵全绿（pal1/ci1）
    auto setup = [&]() {
        c->Reset();
        setPal(0, 0x0010);          // 背景深蓝
        setPal(1, 0x0F00);          // 层用红
        setPal(17, 0x00F0);         // 精灵组 1 色 1 = 绿
        // 层 0 瓦片 0 全 1
        for (int i = 0; i < 64; i++) c->gfxRam[0x16000 + i] = 0x11;
        // 层 0 层图全 code 0 / pal 0
        for (int gy = 0; gy < 64; gy++)
            for (int gx = 0; gx < 64; gx++) {
                const u32 e = 0x6000u + (u32)(gy * 64 + gx) * 4u;
                c->gfxRam[e] = 0; c->gfxRam[e + 1] = 0;
                c->gfxRam[e + 2] = 0; c->gfxRam[e + 3] = 0;
            }
        // 精灵瓦片全 1（ci=1 ⇒ 查 pal565[17] 绿）
        for (int i = 0; i < 4 * 64; i++) c->gfxRam[0x20000 + i] = 0x11;
        // 精灵在 (0,0)，16×16，pal 1
        const u32 e0 = 0x5000;
        c->gfxRam[e0] = 0; c->gfxRam[e0 + 1] = 0;      // x = 0
        c->gfxRam[e0 + 2] = 0; c->gfxRam[e0 + 3] = 0;  // y = 0
        c->gfxRam[e0 + 4] = 0; c->gfxRam[e0 + 5] = 0;  // code = 0
        c->gfxRam[e0 + 6] = 0; c->gfxRam[e0 + 7] = 1;  // attr: pal 1
        const u32 e1 = 0x5008;
        c->gfxRam[e1 + 6] = 0xFF; c->gfxRam[e1 + 7] = 0;  // 表尾
        // 整层：层 0 优先级 0（最上）、精灵优先级 3（最下）⇒ 层盖精灵
        c->Wr8(0x800150, 0);
        c->Wr8(0x800151, 1); c->Wr8(0x800152, 2);
        c->Wr8(0x800154, 3);
    };

    // R1 无逐行表 ⇒ 层覆盖精灵（与整层一致）
    {
        setup();
        c->RenderFrame();
        const bool layerOnTop = (c->fbCps2[0] == c->pal565[1]);   // 红
        chk("R1", layerOnTop, "无逐行表 ⇒ 层 0（红）覆盖精灵（零回归）");
    }

    // R2 逐行表 bit0=1 ⇒ 该行精灵覆盖层
    {
        setup();
        // 逐行表在 gfxRam[0x800]（指针 0x800/2 = 0x400）
        c->Wr8(0x800170, 0x00); c->Wr8(0x800171, 0x08);   // 0x8 * 0x100 = 0x800
        // 第 0 行 bit0 = 1（精灵在该行之上）
        c->gfxRam[0x800] = 0x01;
        c->RenderFrame();
        const bool sprOnTop = (c->fbCps2[0] == c->pal565[17]);    // 绿
        chk("R2", sprOnTop, "逐行表第 0 行 bit0=1 ⇒ 精灵（绿）覆盖层");
    }

    // R3 逐行表 bit0=0 ⇒ 层覆盖精灵
    {
        setup();
        c->Wr8(0x800170, 0x00); c->Wr8(0x800171, 0x08);   // 0x8 * 0x100 = 0x800
        c->gfxRam[0x800] = 0x00;                                   // bit0 = 0
        c->RenderFrame();
        const bool layerOnTop = (c->fbCps2[0] == c->pal565[1]);    // 红
        chk("R3", layerOnTop, "逐行表第 0 行 bit0=0 ⇒ 层（红）覆盖精灵");
    }

    // R4 表指针越界安全
    {
        setup();
        c->Wr8(0x800170, 0xFF); c->Wr8(0x800171, 0xFF);            // 指针极大
        const bool safe = !c->CpsRowSpriteOnTop(0, 100);
        c->RenderFrame();                                          // 不崩
        chk("R4", safe && c->renderedFrames > 0, "逐行表指针越界 ⇒ 返回 false 且渲染不崩");
    }

    delete c;
    std::printf("cps2-rowpri 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
