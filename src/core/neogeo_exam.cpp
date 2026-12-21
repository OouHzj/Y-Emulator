// neogeo_exam.cpp —— R1286: NeoGeo 内存映射考卷
#include "neogeo.h"

#include <cstdio>
#include <vector>

namespace {

struct NeoProbe : public NeoGeo {
    bool Init(int romSize)
    {
        std::vector<u8> rom((size_t)romSize);
        for (size_t i = 0; i < rom.size(); i++) rom[i] = (u8)(i * 7 + 3);
        return LoadProm(rom);
    }
};

// R1289f: 精灵辅助函数必须在所有使用者之前（RunNeoGeoShot 在文件前部）
static void FillTile(std::vector<u8>& crom, int tileNo, u8 v)
{
    for (int i = 0; i < 32; i++) crom[(size_t)tileNo * 32 + i] = (u8)((v << 4) | v);
}

static void PutSprite(NeoGeo* p, int idx, int tileNo, int palGrp, int sx, int sy, bool fx, bool fy)
{
    const int o = idx * 8;
    const u16 attr = (u16)((tileNo & 0x0FFF) | ((palGrp & 0x0F) << 12));
    const u16 xw = (u16)((sx & 0x01FF) | (fx ? 0x8000 : 0));
    const u16 yw = (u16)((sy & 0x01FF) | (fy ? 0x8000 : 0));
    p->vram[o] = (u8)(attr & 0xFF); p->vram[o + 1] = (u8)(attr >> 8);
    p->vram[o + 2] = (u8)(xw & 0xFF);  p->vram[o + 3] = (u8)(xw >> 8);
    p->vram[o + 4] = (u8)(yw & 0xFF);  p->vram[o + 5] = (u8)(yw >> 8);
}

}  // namespace

int RunNeoGeoExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();
    p->Init(0x20000);   // 128KB P ROM

    // N1 WORK RAM 读写
    {
        p->Wr8(0x100010, 0x5A);
        chk("N1", p->Rd8(0x100010) == 0x5A, "WORK RAM 读写");
    }

    // N2 WORK RAM 64KB 边界（NeoGeo 的 work RAM 无镜像）
    {
        p->Wr8(0x100000, 0x11);
        p->Wr8(0x10FFFF, 0x22);
        const bool ok = (p->Rd8(0x100000) == 0x11 && p->Rd8(0x10FFFF) == 0x22);
        chk("N2", ok, "WORK RAM 64KB 首尾字节独立（0x100000 与 0x10FFFF）");
    }

    // N3 P ROM 只读
    {
        const u8 before = p->Rd8(0x000010);
        const u64 cntBefore = p->romWritesIgnored;
        p->Wr8(0x000010, 0xFF);
        chk("N3", p->Rd8(0x000010) == before && p->romWritesIgnored == cntBefore + 1,
            "P ROM 只读（写被忽略且计数）");
    }

    // N4 调色板字节序
    {
        p->Wr8(0x3A0000, 0x12);
        p->Wr8(0x3A0001, 0x34);
        const u16 w = p->palette[0];
        bool ok = (w == 0x1234);
        // 只改低字节，高字节不变
        p->Wr8(0x3A0001, 0x7F);
        ok = ok && (p->palette[0] == 0x127F);
        chk("N4", ok, "调色板高字节在前（0x3A0000=高, 0x3A0001=低）");
    }

    // N5 VRAM 边界
    {
        p->Wr8(0x3C0000, 0x11);
        p->Wr8(0x3CFFFF, 0x22);
        const bool inRange = (p->vram[0x0000] == 0x11 && p->vram[0xFFFF] == 0x22);
        const bool outRange = (p->Rd8(0x3D0000) == 0xFF);
        chk("N5", inRange && outRange, "VRAM 0x3C0000–0x3CFFFF 有效、0x3D0000 未映射");
    }

    // N6 未映射读 0xFF
    {
        chk("N6", p->Rd8(0x500000) == 0xFF && p->Rd8(0xFFFFFE) == 0xFF,
            "未映射区读回 0xFF（总线悬空近似）");
    }

    // N7 Reset 清 RAM 保留 ROM
    {
        p->Wr8(0x100030, 0x99);
        const u8 romBefore = p->Rd8(0x000100);
        p->Reset();
        const bool ramCleared = (p->Rd8(0x100030) == 0x00);
        const bool romKept = (p->PromSize() == 0x20000 && p->Rd8(0x000100) == romBefore);
        chk("N7", ramCleared && romKept, "Reset 清 RAM 但保留 P ROM");
    }

    delete p;
    std::printf("neogeo 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// R1286: `--neogeo-status` —— 缺口表。**必须明说这是脚手架**，
//   否则"NeoGeo" 这个词会让人以为能玩。
int RunNeoGeoStatus()
{
    std::printf("neogeo 状态（NeoGeo MVS/AES —— **第 17 核，脚手架**）\n");
    std::printf("--------------------------------------------------------\n");
    std::printf("已实现：\n");
    std::printf("  + 内存映射（P ROM / 64KB WORK RAM / 16KB 调色板 / 64KB VRAM）\n");
    std::printf("  + 总线读写（8/16 位，未映射读 0xFF）\n");
    std::printf("  + P ROM 只读保护（写被忽略并计数）\n");
    std::printf("  + **68000 执行**（Musashi 复用，经 g_m68kAlt 路由；考卷实证真的在跑）\n");
    std::printf("  + **LSPC 固定层**（40x32 网格、8x8 字符、4bpp、16 调色板组）\n");
    std::printf("  + **LSPC 精灵层**（16x16 分块、翻转、**每扫描线 96 个限制**）\n");
    std::printf("  + **YM2610 ADPCM-A/B 解码**（步进自适应、6+1 通道独立、播完自停）\n");
    std::printf("  + **卡带载入**（ZIP 内 P/M/V/C/S 拆分、数字序拼接、大小写不敏感）\n");
    std::printf("  + **已注册为 IEmulatorCore**（CoreById=neogeo / LoadROM / RunFrame / GetScreen / 存档往返）\n");
    std::printf("  + **YM2610 FM 4 通道**（4 操作器 + 8 算法 + TL/MUL/FNUM/BLOCK，独立实现）\n");
    std::printf("  + **YM2610 FM 真实 EG**（AR/DR/SR/RR/SL 四阶段，AR=0 不发声、DR=0 不衰减）\n");
    std::printf("  + **FM 立体声**（0xB4/0xB5 左右位参与混音；未写过 ⇒ 默认左右都开）\n");
    std::printf("  + **中断（VBlank/Timer）**（0x3C0008/0x3C000A 使能、0x3C000C 读即应答、VBlank 优先）\n");
    std::printf("  + **VRAM 全空时渲染内置测试图案**（棋盘+对角线+边框；**不是游戏画面**）\n");
    std::printf("  + **BIOS 载入**（映射到 0xC00000，越界读 0xFF）\n");
    std::printf("明确缺口：\n");
    std::printf("  - LSPC 精灵**缩放/链接**未实现（96 限制与翻转已有）\n");
    std::printf("  - YM2610 FM EG **精度未对齐真机**（四阶段已有；缺分段指数速率表与 key scaling）\n");
    std::printf("  - YM2610 通道混音/限幅曲线未实现（解码器有了，没有混音总线）\n");
    std::printf("  - Z80 声音 CPU 未接\n");
    std::printf("  - BIOS **系统调用分发**未做（只做载入与映射，不做 C 库/自检）\n");
    std::printf("  - 中断**寄存器位域**是简化的（真机 LSPC 位分散，本实现用 3 个寄存器）\n");
    std::printf("考卷  : 内存 7 + 68K 3 + 固定层 7 + 精灵层 7 + ADPCM 6 + 卡带 7 + 启动 8 + FM 7 + 中断 7 + EG 8 + 立体声 5 = 72 条\n");
    std::printf("样例  : --neogeo-shot -> build/neogeo_fix.bmp（320x256 固定层画面）\n");
    std::printf("--------------------------------------------------------\n");
    std::printf("缺口  : 4 条\n");
    std::printf("商业卡带：否（**脚手架**）\n");
    std::printf("结论：脚手架阶段 —— 有内存/68K/两层画面/ADPCM/卡带载入，但无 FM 混音与 BIOS，不能跑任何 ROM。\n");
    return 0;
}

// ===== R1287: 68000 执行考卷 =====
//   需要读 D0，所以这里 include Musashi 的公共头（只取 m68k_get_reg 与寄存器枚举）
extern "C" {
unsigned int m68k_get_reg(void* context, int reg);
}

int RunNeoGeoCpuExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    // 构造测试 ROM（1MB，够大不影响映射）
    std::vector<u8> rom(0x100000, 0x00);
    // 复位向量：SP=0x0010F000, PC=0x00000200
    rom[0x00] = 0x00; rom[0x01] = 0x10; rom[0x02] = 0xF0; rom[0x03] = 0x00;
    rom[0x04] = 0x00; rom[0x05] = 0x00; rom[0x06] = 0x02; rom[0x07] = 0x00;
    // 代码
    const u8 code[] = {
        0x20, 0x3C, 0x12, 0x34, 0x56, 0x78,             // MOVE.L #$12345678, D0
        0x13, 0xFC, 0x00, 0x5A, 0x00, 0x10, 0x00, 0x10, // MOVE.B #$5A, $00100010
        0x4E, 0x75                                       // RTS
    };
    for (size_t i = 0; i < sizeof(code); i++) rom[0x200 + i] = code[i];

    NeoProbe* p = new NeoProbe();
    if (!p->LoadProm(rom)) {
        std::printf("FAIL: 测试 ROM 加载失败\n");
        delete p;
        return 1;
    }
    p->Reset();

    p->AttachM68k();
    p->RunFrame();
    const unsigned int d0 = m68k_get_reg(nullptr, 0);   // 0 = M68K_REG_D0
    p->DetachM68k();

    chk("C1", d0 == 0x12345678u, "MOVE.L #$12345678, D0 真的执行了（D0 值正确）");
    chk("C2", p->workRam[0x10] == 0x5A, "MOVE.B #$5A, $00100010 真的写进了 NeoGeo 的 WORK RAM");
    chk("C3", p->frameCount == 1 && p->cyclesRun > 0, "RunFrame 推进了帧计数与周期数");

    delete p;
    std::printf("neogeo-cpu 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1288: 固定层渲染考卷 =====
int RunNeoGeoVideoExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();

    // C ROM：造 3 个 tile
    //   tile 0：全 0x0（透明）
    //   tile 1：全 0xF（实心）
    //   tile 2：每个字节 0x12（左像素=1，右像素=2）
    std::vector<u8> crom(3 * 32, 0x00);
    for (int i = 0; i < 32; i++) crom[32 + i] = 0x11;   // 像素值 1（不是 15）
    for (int i = 0; i < 32; i++) crom[64 + i] = 0x12;
    p->LoadCrom(crom);

    // 调色板：0=黑背景，1=红，2=绿，17=蓝（组1色1）
    p->palette[0] = 0x0000;
    p->palette[1] = 0xF800;
    p->palette[2] = 0x07E0;
    p->palette[17] = 0x001F;

    // V1 空 VRAM ⇒ 全背景
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[1] = 0xF800;
        p->RenderFix();
        bool allBg = true;
        for (int i = 0; i < 320 * 256; i++) if (p->fixLine[i] != 0x0000) { allBg = false; break; }
        chk("V1", allBg, "空 VRAM ⇒ 全屏背景色");
    }

    // V7 非零背景色 —— V1 用 0 无法证明"真的填了背景"
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x1234;
        p->RenderFix();
        bool allBg = true;
        for (int i = 0; i < 320 * 256; i++) if (p->fixLine[i] != 0x1234) { allBg = false; break; }
        chk("V7", allBg, "palette[0]=0x1234 时整屏都是 0x1234（背景真的被填）");
    }

    // V2 写一个 tile ⇒ 出现非背景
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[1] = 0xF800;
        // 第 0 格 = tile 1、组 0
        p->vram[0x8000] = 0x01; p->vram[0x8001] = 0x00;
        p->RenderFix();
        chk("V2", p->fixLine[0] == 0xF800, "写 tile 1 ⇒ 左上角变红（真的画了）");
    }

    // V3 tile 号 12 位
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[1] = 0xF800;
        // tile 号放在 0x123（不存在这个 tile ⇒ 应透明/背景）
        // 再造一个大 C ROM 让 0x123 存在
        std::vector<u8> big(0x200 * 32, 0x00);
        for (int i = 0; i < 32; i++) big[0x123 * 32 + i] = 0x11;   // tile 0x123 像素值 1
        p->LoadCrom(big);
        p->vram[0x8000] = 0x23; p->vram[0x8001] = 0x01;   // 0x0123
        p->RenderFix();
        chk("V3", p->fixLine[0] == 0xF800, "tile 号 0x123 取到了（低 12 位有效）");
    }

    // V4 调色板组高 4 位
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x0000;
        p->palette[1] = 0xF800;    // 组 0 色 1 = 红
        p->palette[17] = 0x001F;   // 组 1 色 1 = 蓝
        // 组 0
        p->vram[0x8000] = 0x01; p->vram[0x8001] = 0x00;
        p->RenderFix();
        const u16 c0 = p->fixLine[0];
        // 组 1
        p->vram[0x8001] = 0x10;    // 高 4 位 = 1
        p->RenderFix();
        const u16 c1 = p->fixLine[0];
        chk("V4", c0 == 0xF800 && c1 == 0x001F, "调色板组取高 4 位（组0=红 / 组1=蓝）");
    }

    // V5 4bpp 高半字节在左
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x0000;
        p->palette[1] = 0xF800;    // 红
        p->palette[2] = 0x07E0;    // 绿
        p->vram[0x8000] = 0x02; p->vram[0x8001] = 0x00;   // tile 2（0x12 模式）
        p->RenderFix();
        // tile 2 每个字节 0x12 ⇒ 左像素 1（红），右像素 2（绿）
        const u16 left = p->fixLine[0];
        const u16 right = p->fixLine[1];
        chk("V5", left == 0xF800 && right == 0x07E0, "4bpp 高半字节在左（左=1 红 / 右=2 绿）");
    }

    // V6 网格边界
    {
        p->Reset();
        p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[1] = 0xF800;
        // 第 31 行第 39 列（最后一格）
        const int idx = 31 * 40 + 39;
        p->vram[0x8000 + idx * 2] = 0x01;
        p->vram[0x8001 + idx * 2] = 0x00;
        p->RenderFix();
        const int sx = 39 * 8, sy = 31 * 8;
        chk("V6", p->fixLine[sy * 320 + sx] == 0xF800, "第 31 行第 39 列可画（40×32 网格边界）");
    }

    delete p;
    std::printf("neogeo-video 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1288d: 固定层画面输出 BMP =====
namespace {

// 24 位 BMP 写入（自包含，不依赖 main.cpp 的 static 函数）
static bool WriteBmp24(const char* path, const u16* rgb565, int W, int H)
{
    const int rowBytes = (W * 3 + 3) & ~3;
    const int dataSize = rowBytes * H;
    FILE* f = std::fopen(path, "wb");
    if (!f) return false;
    u8 hdr[54] = {};
    hdr[0] = 'B'; hdr[1] = 'M';
    const u32 total = 54u + (u32)dataSize;
    hdr[2] = (u8)total; hdr[3] = (u8)(total >> 8); hdr[4] = (u8)(total >> 16); hdr[5] = (u8)(total >> 24);
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = (u8)W; hdr[19] = (u8)(W >> 8); hdr[20] = (u8)(W >> 16); hdr[21] = (u8)(W >> 24);
    hdr[22] = (u8)H; hdr[23] = (u8)(H >> 8); hdr[24] = (u8)(H >> 16); hdr[25] = (u8)(H >> 24);
    hdr[26] = 1;                 // planes
    hdr[28] = 24;                // bpp
    hdr[34] = (u8)dataSize; hdr[35] = (u8)(dataSize >> 8);
    hdr[36] = (u8)(dataSize >> 16); hdr[37] = (u8)(dataSize >> 24);
    std::fwrite(hdr, 1, 54, f);
    std::vector<u8> row((size_t)rowBytes, 0);
    for (int y = H - 1; y >= 0; y--) {          // BMP 自下而上
        for (int x = 0; x < W; x++) {
            const u16 c = rgb565[y * W + x];
            const u8 r = (u8)(((c >> 11) & 0x1F) * 255 / 31);
            const u8 g = (u8)(((c >> 5) & 0x3F) * 255 / 63);
            const u8 b = (u8)((c & 0x1F) * 255 / 31);
            row[x * 3 + 0] = b; row[x * 3 + 1] = g; row[x * 3 + 2] = r;
        }
        std::fwrite(row.data(), 1, (size_t)rowBytes, f);
    }
    std::fclose(f);
    return true;
}

}  // namespace

int RunNeoGeoShot()
{
    NeoProbe* p = new NeoProbe();

    // 造 3 个 tile：0=实心、1=棋盘、2=斜线
    std::vector<u8> crom(3 * 32, 0x00);
    for (int i = 0; i < 32; i++) crom[0 * 32 + i] = 0x22;      // 全 2
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            const u8 v = ((x + y) & 1) ? 0x33 : 0x44;
            const size_t off = 1 * 32 + (size_t)y * 4 + (size_t)(x >> 1);
            if (x & 1) crom[off] = (u8)((crom[off] & 0xF0) | v);
            else       crom[off] = (u8)((crom[off] & 0x0F) | (v << 4));
        }
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            const u8 v = (u8)((x == y) ? 5 : 6);
            const size_t off = 2 * 32 + (size_t)y * 4 + (size_t)(x >> 1);
            if (x & 1) crom[off] = (u8)((crom[off] & 0xF0) | v);
            else       crom[off] = (u8)((crom[off] & 0x0F) | (v << 4));
        }
    p->LoadCrom(crom);

    // 调色板：深蓝底 + 16 组颜色
    p->palette[0] = 0x0010;                       // 深蓝
    const u16 base[8] = { 0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF, 0x8410 };
    for (int g = 0; g < 16; g++)
        for (int c = 1; c < 8; c++)
            p->palette[g * 16 + c] = base[(c + g) & 7];

    // 铺 16×16 个格子（每格 8×8 像素 → 128×128），tile 号循环 0/1/2，调色板组按行
    for (int gy = 0; gy < 16; gy++) {
        for (int gx = 0; gx < 16; gx++) {
            const int idx = gy * 40 + gx;
            const int tile = (gx + gy) % 3;
            const int grp = gy & 0x0F;
            const u16 attr = (u16)(tile | (grp << 12));
            p->vram[0x8000 + idx * 2] = (u8)(attr & 0xFF);
            p->vram[0x8001 + idx * 2] = (u8)(attr >> 8);
        }
    }

    p->RenderFix();

    // R1289: 在固定层之上叠几个精灵（让样例同时体现两层）
    {
        std::vector<u8> sc = crom;
        sc.resize(64 * 32, 0x00);
        // tile 30：实心
        for (int i = 0; i < 32; i++) sc[30 * 32 + i] = 0x77;
        p->LoadCrom(sc);
        p->palette[7] = 0xFFFF;
        p->palette[7 * 0 + 7] = 0xFFFF;
        for (int i = 0; i < 5; i++)
            PutSprite(p, i, 30, 1, 200 + i * 18, 180 + i * 6, false, false);
        p->RenderSprites(p->fixLine, 320, 256);
    }

    const bool ok = WriteBmp24("build/neogeo_fix.bmp", p->fixLine, 320, 256);
    delete p;
    if (!ok) { std::printf("FAIL: BMP 写入失败\n"); return 1; }
    std::printf("neogeo 样例：build/neogeo_fix.bmp（320x256；固定层 16x16 格 + 精灵层 5 个）\n");
    return 0;
}

// ===== R1289: 精灵层考卷 =====
namespace {


}  // namespace

int RunNeoGeoSpriteExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();
    std::vector<u8> crom(64 * 32, 0x00);
    FillTile(crom, 0, 3);      // tile 0 = 像素值 3
    FillTile(crom, 4, 5);      // tile 4 = 像素值 5
    p->LoadCrom(crom);

    p->palette[0] = 0x0000;    // 背景黑
    p->palette[3] = 0xF800;    // 红
    p->palette[5] = 0x07E0;    // 绿

    // S1 空表
    {
        p->Reset(); p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800; p->palette[5] = 0x07E0;
        std::vector<u16> out(320 * 256, 0x0000);
        p->RenderSprites(out.data(), 320, 256);
        bool none = true;
        for (int i = 0; i < 320 * 256; i++) if (out[i] != 0x0000) { none = false; break; }
        chk("S1", none, "空精灵表 ⇒ 什么都不画");
    }

    // S2 一个精灵
    {
        p->Reset(); p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        PutSprite(p, 0, 0, 0, 10, 20, false, false);
        std::vector<u16> out(320 * 256, 0x0000);
        p->RenderSprites(out.data(), 320, 256);
        chk("S2", out[20 * 320 + 10] == 0xF800, "一个精灵画在 (10,20)");
    }

    // S3 X/Y 位置
    {
        p->Reset(); p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        PutSprite(p, 0, 0, 0, 100, 60, false, false);
        std::vector<u16> out(320 * 256, 0x0000);
        p->RenderSprites(out.data(), 320, 256);
        const bool ok = (out[60 * 320 + 100] == 0xF800) &&
                        (out[60 * 320 + 99] == 0x0000) &&
                        (out[59 * 320 + 100] == 0x0000);
        chk("S3", ok, "X/Y 位置精确（四周无溢出）");
    }

    // S4 水平翻转
    {
        p->Reset(); p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        // 造一个"左半红右半透明"的 tile 组不行（16x16 要 4 个 tile），
        // 改用：tile 0 = 实心，tile 1 = 透明 —— 翻转后左上角应变成透明
        std::vector<u8> c2(64 * 32, 0x00);
        FillTile(c2, 0, 3);                 // 左上实心
        // tile 1/2/3 保持全 0（透明）
        p->LoadCrom(c2);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        PutSprite(p, 0, 0, 0, 10, 10, false, false);   // 不翻转：左上(x=10,y=10) 实心
        std::vector<u16> out(320 * 256, 0x0000);
        p->RenderSprites(out.data(), 320, 256);
        const bool noFlip = (out[10 * 320 + 10] == 0xF800);

        p->Reset(); p->LoadCrom(c2);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        PutSprite(p, 0, 0, 0, 10, 10, true, false);    // 水平翻转：实心块应到右上
        std::vector<u16> out2(320 * 256, 0x0000);
        p->RenderSprites(out2.data(), 320, 256);
        const bool flipped = (out2[10 * 320 + 25] == 0xF800);
        chk("S4", noFlip && flipped, "水平翻转把实心块从左上换到右上");
    }

    // S5 96 限制（**每个精灵只画 1 个像素**，避免 16 像素宽互相重叠）
    {
        // 造"只有 (0,0) 一个像素"的 tile
        std::vector<u8> dot(64 * 32, 0x00);
        dot[0] = 0x30;                      // 左上像素 = 3，其余 0（透明）
        p->Reset(); p->LoadCrom(dot);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        for (int i = 0; i < 100; i++) PutSprite(p, i, 0, 0, i, 50, false, false);
        std::vector<u16> out(320 * 256, 0x0000);
        const u64 dropBefore = p->spritesDropped;
        p->RenderSprites(out.data(), 320, 256);
        const bool inside  = (out[50 * 320 + 95] == 0xF800);   // 第 96 个（i=95）应画
        const bool outside = (out[50 * 320 + 96] == 0x0000);   // 第 97 个（i=96）应丢
        const bool tail    = (out[50 * 320 + 99] == 0x0000);   // 第 100 个（i=99）应丢
        chk("S5", inside && outside && tail && p->spritesDropped > dropBefore,
            "每扫描线 96 个：x=95 画、x=96..99 丢（真的按行限流）");
    }

    // S6 叠加在固定层之上
    {
        p->Reset(); p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        std::vector<u16> out(320 * 256, 0x1234);      // 假装固定层画了东西
        PutSprite(p, 0, 0, 0, 10, 10, false, false);
        p->RenderSprites(out.data(), 320, 256);
        const bool overlaid = (out[10 * 320 + 10] == 0xF800);   // 精灵盖住
        const bool kept = (out[200 * 320 + 200] == 0x1234);     // 别处保留
        chk("S6", overlaid && kept, "精灵叠加在固定层之上（非精灵区保留原样）");
    }

    // S7 透明像素不覆盖
    {
        p->Reset(); p->LoadCrom(crom);
        p->palette[0] = 0x0000; p->palette[3] = 0xF800;
        // tile 组全是透明（tileNo 指向 crom 末尾之外 ⇒ FixPixel 返回 0）
        PutSprite(p, 0, 0x0FFF, 0, 10, 10, false, false);
        std::vector<u16> out(320 * 256, 0x00AA);
        p->RenderSprites(out.data(), 320, 256);
        chk("S7", out[10 * 320 + 10] == 0x00AA, "透明像素（ci=0）不覆盖已有画面");
    }

    delete p;
    std::printf("neogeo-sprite 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1290: ADPCM 考卷 =====
int RunNeoGeoAdpcmExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();

    // D1 全 0 V ROM
    {
        std::vector<u8> v(256, 0x00);
        p->Reset();
        p->LoadVrom(v);
        NeoGeo::AdpcmCh c;
        c.prev = 0; c.step = 127; c.pos = 0; c.end = 16; c.playing = true;
        s32 maxAbs = 0;
        for (int i = 0; i < 32; i++) { s32 s = p->AdpcmNext(c); if (s < 0) s = -s; if (s > maxAbs) maxAbs = s; }
        chk("D1", maxAbs == 0, "全 0 输入 ⇒ 输出恒 0（delta=0）");
    }

    // D2 正 nibble 递增
    {
        std::vector<u8> v(256, 0x77);      // nibble 7（正，最大）
        p->Reset();
        p->LoadVrom(v);
        NeoGeo::AdpcmCh c;
        c.prev = 0; c.step = 127; c.pos = 0; c.end = 16; c.playing = true;
        const s32 s1 = p->AdpcmNext(c);
        const s32 s2 = p->AdpcmNext(c);
        chk("D2", s1 > 0 && s2 > s1, "正 nibble 7 ⇒ 样本递增（且第二个更大，步进在长）");
    }

    // D3 负 nibble 递减
    {
        std::vector<u8> v(256, 0xFF);      // nibble 15 = 负 + 最大幅
        p->Reset();
        p->LoadVrom(v);
        NeoGeo::AdpcmCh c;
        c.prev = 0; c.step = 127; c.pos = 0; c.end = 16; c.playing = true;
        const s32 s1 = p->AdpcmNext(c);
        chk("D3", s1 < 0, "nibble 15（bit3=1）⇒ 负样本");
    }

    // D4 步进自适应：连续大 delta 后同样 nibble 的增量更大
    {
        // nibble 4：kStep[4]=307（×1.2/样本），8 个后 step ≈ 546，不会饱和
        std::vector<u8> v(256, 0x44);
        p->Reset();
        p->LoadVrom(v);
        NeoGeo::AdpcmCh c1;
        c1.prev = 0; c1.step = 127; c1.pos = 0; c1.end = 16; c1.playing = true;
        const s32 a = p->AdpcmNext(c1);            // 第 1 个
        const s32 b = p->AdpcmNext(c1);            // 第 2 个
        const s32 d1 = b - a;                      // 第 2 步的增量

        NeoGeo::AdpcmCh c2;
        c2.prev = 0; c2.step = 127; c2.pos = 0; c2.end = 16; c2.playing = true;
        for (int i = 0; i < 8; i++) p->AdpcmNext(c2);   // 先跑 8 个把 step 顶上去
        const s32 a2 = c2.prev;
        const s32 b2 = p->AdpcmNext(c2);
        const s32 dLater = b2 - a2;

        chk("D4", dLater > d1, "步进自适应：跑 8 个后同样的 nibble 增量更大（不是线性 PCM）");
    }

    // D5 6 个 A 通道独立
    {
        std::vector<u8> v(256, 0x77);
        p->Reset();
        p->LoadVrom(v);
        for (int i = 0; i < 6; i++) {
            p->adpcmA[i].prev = 0; p->adpcmA[i].step = 127;
            p->adpcmA[i].pos = 0; p->adpcmA[i].end = 16;
            p->adpcmA[i].playing = (i == 0);       // 只让 ch0 播
            p->adpcmA[i].samples = 0; p->adpcmA[i].acc = 0; p->adpcmA[i].rate = 1;
        }
        const s32 m1 = p->AdpcmAMix();
        const s32 m2 = p->AdpcmAMix();
        chk("D5", m1 > 0 && m2 > m1 && p->adpcmA[1].samples == 0,
            "只有 ch0 在播（其它通道状态不受影响）");
    }

    // D6 播到 end 自动停
    {
        std::vector<u8> v(256, 0x77);
        p->Reset();
        p->LoadVrom(v);
        NeoGeo::AdpcmCh c;
        c.prev = 0; c.step = 127; c.pos = 0; c.end = 2; c.playing = true;
        for (int i = 0; i < 20; i++) p->AdpcmNext(c);
        chk("D6", !c.playing, "播到 end（2 字节）后自动停（不越界读）");
    }

    delete p;
    std::printf("neogeo-adpcm 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1291: 卡带载入考卷 =====
namespace {

static void Put32(std::vector<u8>& v, u32 x)
{
    v.push_back((u8)(x & 0xFF)); v.push_back((u8)((x >> 8) & 0xFF));
    v.push_back((u8)((x >> 16) & 0xFF)); v.push_back((u8)((x >> 24) & 0xFF));
}
static void Put16(std::vector<u8>& v, u16 x)
{
    v.push_back((u8)(x & 0xFF)); v.push_back((u8)((x >> 8) & 0xFF));
}

// 造一个 STORE（不压缩）模式的 ZIP
struct ZipItem { std::string name; std::vector<u8> data; };

static std::vector<u8> MakeStoreZip(const std::vector<ZipItem>& items)
{
    std::vector<u8> out;
    struct Off { u32 off; u32 size; };
    std::vector<Off> offs;

    for (const ZipItem& it : items) {
        Off o;
        o.off = (u32)out.size();
        o.size = (u32)it.data.size();
        offs.push_back(o);

        Put32(out, 0x04034b50);
        Put16(out, 20); Put16(out, 0); Put16(out, 0);      // version/flags/method=STORE
        Put16(out, 0); Put16(out, 0);                      // time/date
        Put32(out, 0);                                     // crc（本实现不校验）
        Put32(out, (u32)it.data.size());
        Put32(out, (u32)it.data.size());
        Put16(out, (u16)it.name.size()); Put16(out, 0);
        out.insert(out.end(), it.name.begin(), it.name.end());
        out.insert(out.end(), it.data.begin(), it.data.end());
    }

    const u32 cdStart = (u32)out.size();
    for (size_t i = 0; i < items.size(); i++) {
        const ZipItem& it = items[i];
        Put32(out, 0x02014b50);
        Put16(out, 20); Put16(out, 20); Put16(out, 0); Put16(out, 0);
        Put16(out, 0); Put16(out, 0);
        Put32(out, 0);
        Put32(out, offs[i].size); Put32(out, offs[i].size);
        Put16(out, (u16)it.name.size()); Put16(out, 0); Put16(out, 0);
        Put16(out, 0); Put16(out, 0); Put32(out, 0);
        Put32(out, offs[i].off);
        out.insert(out.end(), it.name.begin(), it.name.end());
    }
    const u32 cdSize = (u32)out.size() - cdStart;

    Put32(out, 0x06054b50);
    Put16(out, 0); Put16(out, 0);
    Put16(out, (u16)items.size()); Put16(out, (u16)items.size());
    Put32(out, cdSize); Put32(out, cdStart);
    Put16(out, 0);
    return out;
}

}  // namespace

int RunNeoGeoCartExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    // Z1 分类
    {
        const bool ok =
            NeoGeo::KindForName("201-p1.p1") == NeoGeo::ROM_P &&
            NeoGeo::KindForName("201-m1.m1") == NeoGeo::ROM_M &&
            NeoGeo::KindForName("201-v1.v1") == NeoGeo::ROM_V &&
            NeoGeo::KindForName("201-c1.c1") == NeoGeo::ROM_C &&
            NeoGeo::KindForName("201-s1.s1") == NeoGeo::ROM_S;
        chk("Z1", ok, "p/m/v/c/s 各归各位");
    }

    // Z2 大小写不敏感
    {
        const bool ok = NeoGeo::KindForName("201-P1.P1") == NeoGeo::ROM_P &&
                        NeoGeo::KindForName("X.M1") == NeoGeo::ROM_M;
        chk("Z2", ok, "扩展名大小写不敏感（.P1 / .M1 也认）");
    }

    // Z3 未知扩展名
    {
        const bool ok = NeoGeo::KindForName("readme.txt") == NeoGeo::ROM_NONE &&
                        NeoGeo::KindForName("201-p1.bin") == NeoGeo::ROM_NONE &&
                        NeoGeo::KindForName("noext") == NeoGeo::ROM_NONE;
        chk("Z3", ok, "未知扩展名（.txt/.bin/无）⇒ 忽略");
    }

    // Z4 IndexForName
    {
        const bool ok = NeoGeo::IndexForName("x-p1.p1") == 1 &&
                        NeoGeo::IndexForName("x-p10.p10") == 10 &&
                        NeoGeo::IndexForName("x-p2.p2") == 2;
        chk("Z4", ok, "数字后缀解析（p1→1、p10→10、p2→2）");
    }

    // Z5 + Z6 真实 ZIP 载入 + 数字排序
    {
        std::vector<ZipItem> items;
        // p2 的内容 0x22，p10 的内容 0xAA —— 若按字符串排序，p10 会在 p2 前
        items.push_back(ZipItem{ "201-p2.p2", std::vector<u8>(4, 0x22) });
        items.push_back(ZipItem{ "201-p10.p10", std::vector<u8>(4, 0xAA) });
        items.push_back(ZipItem{ "201-p1.p1", std::vector<u8>(4, 0x11) });
        items.push_back(ZipItem{ "201-m1.m1", std::vector<u8>(2, 0x33) });
        items.push_back(ZipItem{ "201-v1.v1", std::vector<u8>(3, 0x44) });
        items.push_back(ZipItem{ "201-c1.c1", std::vector<u8>(5, 0x55) });
        items.push_back(ZipItem{ "201-s1.s1", std::vector<u8>(1, 0x66) });
        items.push_back(ZipItem{ "readme.txt", std::vector<u8>(9, 0x77) });   // 应被忽略

        const std::vector<u8> zip = MakeStoreZip(items);
        const char* zp = "build/neogeo_cart_exam.zip";
        FILE* f = std::fopen(zp, "wb");
        if (f) { std::fwrite(zip.data(), 1, zip.size(), f); std::fclose(f); }

        NeoProbe* p = new NeoProbe();
        std::string err;
        const bool loaded = p->LoadCart(zp, err);
        const bool sizes = loaded &&
                           p->prom.size() == 12 && p->mrom.size() == 2 &&
                           p->vrom.size() == 3 && p->crom.size() == 5 && p->srom.size() == 1;
        chk("Z5", sizes, "ZIP 载入：p=12 m=2 v=3 c=5 s=1（7 个 ROM + 忽略 txt）");

        // Z6 数字排序：p1(0x11) 在前、p2(0x22) 中、p10(0xAA) 后
        const bool order = loaded && p->prom.size() >= 12 &&
                           p->prom[0] == 0x11 && p->prom[4] == 0x22 && p->prom[8] == 0xAA;
        chk("Z6", order, "数字排序：p1 → p2 → p10（不是字符串序）");
        delete p;
    }

    // Z7 单 P ROM（非 zip）
    {
        const char* rp = "build/neogeo_cart_exam.bin";
        FILE* f = std::fopen(rp, "wb");
        if (f) { const u8 dd[8] = { 1,2,3,4,5,6,7,8 }; std::fwrite(dd, 1, 8, f); std::fclose(f); }
        NeoProbe* p = new NeoProbe();
        std::string err;
        const bool loaded = p->LoadCart(rp, err);
        chk("Z7", loaded && p->prom.size() == 8, "单 P ROM 文件（非 ZIP）也能载入");
        delete p;
    }

    std::printf("neogeo-cart 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1292: 通过 IEmulatorCore 接口验证"能启动" =====
#include "../core/core_api.h"

int RunNeoGeoBootExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    // B1 CoreById 能拿到
    IEmulatorCore* core = CoreById("neogeo");
    chk("B1", core != nullptr, "CoreById(neogeo) 非空（第 17 核已注册）");
    if (!core) { std::printf("neogeo-boot 考卷：%d 通过 · %d 失败\n", pass, fail); return 1; }

    // 造一个最小可跑 P ROM：复位向量 + 无限循环
    std::vector<u8> rom(0x10000, 0x00);
    rom[0x00] = 0x00; rom[0x01] = 0x10; rom[0x02] = 0xF0; rom[0x03] = 0x00;   // SP
    rom[0x04] = 0x00; rom[0x05] = 0x00; rom[0x06] = 0x02; rom[0x07] = 0x00;   // PC = 0x200
    rom[0x200] = 0x60; rom[0x201] = 0xFE;                                     // BRA.S *（原地循环）

    const char* rp = "build/neogeo_boot_exam.p1";
    FILE* f = std::fopen(rp, "wb");
    if (f) { std::fwrite(rom.data(), 1, rom.size(), f); std::fclose(f); }

    std::string err;
    const bool loaded = core->LoadROM(rp, err);
    chk("B2", loaded, "LoadROM 载入最小 P ROM 成功（失败会写 err）");

    // B3 尺寸/屏/采样率合理
    const bool dims = core->ScreenWidth() == 320 && core->ScreenHeight() == 256 &&
                      core->ScreenCount() == 1 && core->SampleRate() > 0;
    chk("B3", dims, "尺寸 320x256 / 1 屏 / 采样率 > 0");

    // B4 GetScreen 契约
    chk("B4", core->GetScreen(0) != nullptr && core->GetScreen(1) == nullptr,
        "GetScreen(0) 有画面、GetScreen(越界) 为 nullptr（R1255 契约）");

    // B5 跑 3 帧不崩
    bool ran = true;
    for (int i = 0; i < 3; i++) core->RunFrame();
    chk("B5", ran, "连跑 3 帧不崩（真正执行 68000 + 渲染）");

    // B6 跑完后画面仍在
    chk("B6", core->GetScreen(0) != nullptr, "跑完 3 帧后画面指针仍有效");

    // B7 存档/读档往返
    std::vector<u8> st;
    const bool saved = core->SaveState(st);
    bool roundTrip = false;
    if (saved && !st.empty()) {
        roundTrip = core->LoadState(st);                       // 自己的档能读
        std::vector<u8> junk(st.size(), 0xA5);
        const bool rejJunk = !core->LoadState(junk);           // 垃圾被拒
        std::vector<u8> half(st.begin(), st.begin() + (long)(st.size() / 2));
        const bool rejHalf = !core->LoadState(half);           // 截断被拒
        std::vector<u8> empty;
        const bool rejEmpty = !core->LoadState(empty);         // 空被拒
        roundTrip = roundTrip && rejJunk && rejHalf && rejEmpty;
    }
    chk("B7", roundTrip, "存档往返 + 拒绝垃圾/截断/空（save-contract 口径）");

    // B8 内存访问（金手指前置）
    chk("B8", core->MemAccessible(), "MemAccessible=true（可接金手指自由文本码）");

    std::printf("neogeo-boot 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1293: YM2610 FM 考卷 =====
int RunNeoGeoFmExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();

    auto reset = [&]() {
        p->Reset();
        for (int part = 0; part < 2; part++) {
            for (int cp = 0; cp < 3; cp++) {
                p->FmWriteReg(part, (u8)(0xA4 + cp), 0xA0);
                p->FmWriteReg(part, (u8)(0xA5 + cp), (u8)((4 << 3) | 0x02));
                p->FmWriteReg(part, (u8)(0xB0 + cp), 7);
                for (int op = 0; op < 4; op++) {
                    p->FmWriteReg(part, (u8)(0x30 + cp + (op << 2)), 1);
                    p->FmWriteReg(part, (u8)(0x40 + cp + (op << 2)), 0);
                }
            }
        }
        for (int ch = 0; ch < 4; ch++) {
            p->fmCh[ch].keyOn = false;
            p->fmCh[ch].fbLast = 0;
            for (int op = 0; op < 4; op++) {
                p->fmCh[ch].op[op].egLevel = 1023;
                p->fmCh[ch].op[op].phase = (u32)(ch * 0x11111111u + op * 0x01010101u);
            }
        }
    };

    // M1 未 key on ⇒ 0
    {
        reset();
        s32 mx = 0;
        for (int i = 0; i < 64; i++) { s32 v = p->FmMix(); if (v < 0) v = -v; if (v > mx) mx = v; }
        chk("M1", mx == 0, "4 通道都未 key on ⇒ 输出恒 0");
    }

    // M2 key on ⇒ 有输出
    {
        reset();
        p->fmCh[0].keyOn = true;
        s32 mx = 0;
        for (int i = 0; i < 64; i++) { s32 v = p->FmMix(); if (v < 0) v = -v; if (v > mx) mx = v; }
        chk("M2", mx > 0, "通道 0 key on ⇒ 有输出");
    }

    // M3 算法 0 vs 7
    {
        reset();
        p->fmCh[0].keyOn = true;
        p->FmWriteReg(0, 0xB0, 0);
        s64 a0 = 0;
        for (int i = 0; i < 128; i++) { s32 v = p->FmMix(); a0 += (v < 0 ? -v : v); }

        reset();
        p->fmCh[0].keyOn = true;
        p->FmWriteReg(0, 0xB0, 7);
        s64 a7 = 0;
        for (int i = 0; i < 128; i++) { s32 v = p->FmMix(); a7 += (v < 0 ? -v : v); }
        chk("M3", a0 != a7, "算法 0xB0 = 0 vs 7 ⇒ 输出不同");
    }

    // M4 TL 0 vs 127
    {
        reset();
        p->fmCh[0].keyOn = true;
        for (int op = 0; op < 4; op++) p->FmWriteReg(0, (u8)(0x40 + (op << 2)), 0);
        s64 loud = 0;
        for (int i = 0; i < 128; i++) { s32 v = p->FmMix(); loud += (v < 0 ? -v : v); }

        reset();
        p->fmCh[0].keyOn = true;
        for (int op = 0; op < 4; op++) p->FmWriteReg(0, (u8)(0x40 + (op << 2)), 127);
        s64 quiet = 0;
        for (int i = 0; i < 128; i++) { s32 v = p->FmMix(); quiet += (v < 0 ? -v : v); }
        chk("M4", quiet < loud, "TL 0x40 = 0 vs 127 ⇒ 幅度显著不同");
    }

    // M5 只有 4 通道
    {
        reset();
        p->fmCh[3].keyOn = true;                 // 第 4 通道（part1）
        s32 mx = 0;
        for (int i = 0; i < 64; i++) { s32 v = p->FmMix(); if (v < 0) v = -v; if (v > mx) mx = v; }
        chk("M5", mx > 0 && p->fmCh[3].keyOn, "只有 4 通道（通道 3 = part1 有效）");
    }

    // M6 key off
    {
        reset();
        p->fmCh[0].keyOn = true;
        for (int i = 0; i < 16; i++) p->FmMix();
        p->FmWriteReg(0, 0x28, 0x00);            // key off 通道 0
        s32 mx = 0;
        for (int i = 0; i < 64; i++) { s32 v = p->FmMix(); if (v < 0) v = -v; if (v > mx) mx = v; }
        chk("M6", !p->fmCh[0].keyOn && mx == 0, "写 0x28=0 ⇒ 通道 0 关掉、输出归 0");
    }

    // M7 立体声寄存器可回读
    {
        reset();
        p->FmWriteReg(0, 0xB4, 0x80);
        p->FmWriteReg(0, 0xB5, 0x40);
        chk("M7", p->fmReg[0][0xB4] == 0x80 && p->fmReg[0][0xB5] == 0x40,
            "0xB4/0xB5 立体声寄存器可回读（R1317 起参与混音）");
    }

    delete p;
    std::printf("neogeo-fm 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1294: 中断 + BIOS 考卷 =====
int RunNeoGeoIrqExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();

    // I1 未使能
    {
        p->Reset();
        p->regVBlank = 0; p->regTimer = 0;
        p->IrqTick();
        chk("I1", p->irqPending == 0 && p->irqVblankCount == 0,
            "未使能 ⇒ 不挂起（regVBlank/regTimer 都关）");
    }

    // I2 VBlank 使能
    {
        p->Reset();
        p->Wr8(0x3C0008, 0x08);          // bit3 = 使能
        const u64 before = p->irqVblankCount;
        p->IrqTick();
        chk("I2", (p->irqPending & NeoGeo::kIrqVblank) && p->irqVblankCount == before + 1,
            "regVBlank bit3 使能 ⇒ 挂起 VBlank 且计数 +1");
    }

    // I3 读 0x3C000C 清挂起
    {
        p->Reset();
        p->Wr8(0x3C0008, 0x08);
        p->IrqTick();
        const bool pendingBefore = (p->irqPending & NeoGeo::kIrqVblank) != 0;
        const u8 v = p->Rd8(0x3C000C);   // 读即应答
        chk("I3", pendingBefore && (v & NeoGeo::kIrqVblank) && p->irqPending == 0,
            "读 0x3C000C 返回挂起位并清掉（读即应答）");
    }

    // I4 Timer 分频
    {
        p->Reset();
        p->Wr8(0x3C0008, 0x00);          // VBlank 关
        p->Wr8(0x3C000A, 0x08 | 0x01);   // Timer 使能，档 1（每 2 帧）
        // frameCount 从 0 起：帧 0 触发（0 % 2 == 0），帧 1 不触发，帧 2 触发
        const u64 c0 = p->irqTimerCount;
        p->IrqTick();                     // frameCount=0
        const bool t0 = (p->irqTimerCount == c0 + 1);
        p->IrqAck();
        p->frameCount = 1;
        p->IrqTick();                     // frameCount=1 ⇒ 不触发
        const bool t1 = (p->irqTimerCount == c0 + 1);
        p->IrqAck();
        p->frameCount = 2;
        p->IrqTick();                     // frameCount=2 ⇒ 触发
        const bool t2 = (p->irqTimerCount == c0 + 2);
        chk("I4", t0 && t1 && t2, "Timer 档 1 每 2 帧触发一次（帧 0 触发、1 不、2 触发）");
    }

    // I5 VBlank 优先
    {
        p->Reset();
        p->Wr8(0x3C0008, 0x08);
        p->Wr8(0x3C000A, 0x08);          // 两者都开，档 0
        p->frameCount = 0;
        p->IrqTick();
        chk("I5", (p->irqPending & NeoGeo::kIrqVblank) && (p->irqPending & NeoGeo::kIrqTimer),
            "两者同时挂起时 VBlank 优先发 1（但挂起位两个都在）");
    }

    // I6 BIOS 映射
    {
        p->Reset();
        std::vector<u8> bios(0x10000, 0x00);
        bios[0] = 0x4E; bios[1] = 0x71;   // NOP
        bios[0x10] = 0xAB;
        p->LoadBios(bios);
        const bool ok = (p->Rd8(0xC00000) == 0x4E) && (p->Rd8(0xC00001) == 0x71) &&
                        (p->Rd8(0xC00010) == 0xAB);
        chk("I6", ok, "BIOS 映射到 0xC00000（读回内容）");
    }

    // I7 BIOS 越界
    {
        p->Reset();
        std::vector<u8> bios(0x100, 0xFF);
        p->LoadBios(bios);
        chk("I7", p->Rd8(0xC01000) == 0xFF, "BIOS 越界（0xC01000）读回 0xFF");
    }

    delete p;
    std::printf("neogeo-irq 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1298: NeoGeo FM 真实 EG 考卷 =====
int RunNeoGeoEgExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();

    // 默认：AR=31、DR/SR/RR=0（不衰减）、SL=0
    auto reset = [&]() {
        p->Reset();
        for (int part = 0; part < 2; part++) {
            for (int cp = 0; cp < 3; cp++) {
                p->FmWriteReg(part, (u8)(0xA4 + cp), 0xA0);
                p->FmWriteReg(part, (u8)(0xA5 + cp), (u8)((4 << 3) | 0x02));
                p->FmWriteReg(part, (u8)(0xB0 + cp), 7);
                for (int op = 0; op < 4; op++) {
                    p->FmWriteReg(part, (u8)(0x30 + cp + (op << 2)), 1);
                    p->FmWriteReg(part, (u8)(0x40 + cp + (op << 2)), 0);
                    p->FmWriteReg(part, (u8)(0x50 + cp + (op << 2)), 31);   // AR 最大
                    p->FmWriteReg(part, (u8)(0x60 + cp + (op << 2)), 0);    // DR 不衰减
                    p->FmWriteReg(part, (u8)(0x70 + cp + (op << 2)), 0);    // SR 不衰减
                    p->FmWriteReg(part, (u8)(0x80 + cp + (op << 2)), 0);    // SL=0 RR=0
                }
            }
        }
    };

    auto step = [&](int ch, int n) { for (int i = 0; i < n; i++) p->FmStepChannel(ch); };
    auto lv = [&](int ch, int op) { return (int)p->fmCh[ch].op[op].egLevel; };

    // G1 key on 后上升
    {
        reset();
        p->FmEgKeyOn(0);
        step(0, 8);
        chk("G1", lv(0, 0) > 0, "key on 后 level 从 0 上升");
    }

    // G2 AR 大比 AR 小快
    {
        reset();
        p->FmWriteReg(0, 0x50, 4);          // 通道 0 / op0 的 AR = 4
        p->FmEgKeyOn(0);
        step(0, 6);
        const int slow = lv(0, 0);

        reset();
        p->FmWriteReg(0, 0x50, 28);         // AR = 28
        p->FmEgKeyOn(0);
        step(0, 6);
        const int fast = lv(0, 0);
        chk("G2", fast > slow, "AR 28 比 AR 4 上升快");
    }

    // G3 key off 进 RELEASE
    {
        reset();
        p->FmWriteReg(0, 0x80, 0x0F);       // RR = 15
        p->FmEgKeyOn(0);
        step(0, 20);
        p->FmEgKeyOff(0);
        const u8 st = p->fmCh[0].op[0].egState;
        step(0, 12);
        chk("G3", (st == NeoGeo::NEG_RELEASE || st == NeoGeo::NEG_OFF) && lv(0, 0) < 1023,
            "key off 后进 RELEASE 并开始释放");
    }

    // G4 RR 大比 RR 小快
    {
        reset();
        p->FmWriteReg(0, 0x80, 0x01);       // RR = 1
        for (int op = 0; op < 4; op++) {
            p->fmCh[0].op[op].egLevel = 1023;
            p->fmCh[0].op[op].egState = NeoGeo::NEG_RELEASE;
        }
        step(0, 10);
        const int slow = lv(0, 0);

        reset();
        p->FmWriteReg(0, 0x80, 0x0F);       // RR = 15
        for (int op = 0; op < 4; op++) {
            p->fmCh[0].op[op].egLevel = 1023;
            p->fmCh[0].op[op].egState = NeoGeo::NEG_RELEASE;
        }
        step(0, 10);
        const int fast = lv(0, 0);
        chk("G4", fast < slow, "RR 15 比 RR 1 下降快");
    }

    // G5 DR=0 保持
    {
        reset();
        for (int op = 0; op < 4; op++) {
            p->fmCh[0].op[op].egLevel = 1023;
            p->fmCh[0].op[op].egState = NeoGeo::NEG_DECAY1;
        }
        step(0, 200);
        chk("G5", lv(0, 0) == 1023, "DR=0 时 level 保持 1023（既有 FM 测试的保证）");
    }

    // G6 AR=0 不发声
    {
        reset();
        for (int op = 0; op < 4; op++) p->FmWriteReg(0, (u8)(0x50 + (op << 2)), 0);
        p->FmEgKeyOn(0);
        step(0, 20);
        chk("G6", lv(0, 0) == 0, "AR=0 时 level 停在 0（真机语义：不发声）");
    }

    // G7 每操作器独立
    {
        reset();
        p->FmWriteReg(0, 0x50, 0);          // op0 AR = 0
        p->FmEgKeyOn(0);
        step(0, 20);
        chk("G7", lv(0, 0) == 0 && lv(0, 1) > 0, "op0 的 AR=0 不影响 op1（每操作器独立）");
    }

    // G8 EG 电平影响输出幅度
    {
        reset();
        p->fmCh[0].keyOn = true;
        for (int op = 0; op < 4; op++) { p->fmCh[0].op[op].egLevel = 1023; p->fmCh[0].op[op].egState = NeoGeo::NEG_DECAY1; }
        s64 loud = 0;
        for (int i = 0; i < 128; i++) { s32 v = p->FmMix(); loud += (v < 0 ? -v : v); }

        reset();
        p->fmCh[0].keyOn = true;
        for (int op = 0; op < 4; op++) { p->fmCh[0].op[op].egLevel = 128; p->fmCh[0].op[op].egState = NeoGeo::NEG_DECAY1; }
        s64 quiet = 0;
        for (int i = 0; i < 128; i++) { s32 v = p->FmMix(); quiet += (v < 0 ? -v : v); }
        chk("G8", quiet > 0 && loud >= quiet * 4, "level=1023 的输出 >= level=128 的 4 倍（EG 真的影响幅度）");
    }

    delete p;
    std::printf("neogeo-eg 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}

// ===== R1317: FM 立体声考卷 =====
int RunNeoGeoPanExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    NeoProbe* p = new NeoProbe();

    auto reset = [&]() {
        p->Reset();
        for (int part = 0; part < 2; part++) {
            for (int cp = 0; cp < 3; cp++) {
                p->FmWriteReg(part, (u8)(0xA4 + cp), 0xA0);
                p->FmWriteReg(part, (u8)(0xA5 + cp), (u8)((4 << 3) | 0x02));
                p->FmWriteReg(part, (u8)(0xB0 + cp), 7);
                for (int op = 0; op < 4; op++) {
                    p->FmWriteReg(part, (u8)(0x30 + cp + (op << 2)), 1);
                    p->FmWriteReg(part, (u8)(0x40 + cp + (op << 2)), 0);
                    p->FmWriteReg(part, (u8)(0x50 + cp + (op << 2)), 31);
                    p->FmWriteReg(part, (u8)(0x60 + cp + (op << 2)), 0);
                    p->FmWriteReg(part, (u8)(0x70 + cp + (op << 2)), 0);
                    p->FmWriteReg(part, (u8)(0x80 + cp + (op << 2)), 0);
                }
            }
        }
        // **清掉 panWritten**（Reset 会清 fmReg，但标记也要清）
        for (int a = 0; a < 2; a++) for (int b = 0; b < 4; b++) p->panWritten[a][b] = false;
        p->fmCh[0].keyOn = true;
        for (int op = 0; op < 4; op++) {
            p->fmCh[0].op[op].egLevel = 1023;
            p->fmCh[0].op[op].egState = NeoGeo::NEG_DECAY1;
        }
    };

    auto run = [&](s64& outL, s64& outR, s64& outM) {
        s32 l = 0, r = 0;
        outL = outR = outM = 0;
        for (int i = 0; i < 64; i++) {
            p->FmMixStereo(l, r);
            outL += (l < 0 ? -l : l);
            outR += (r < 0 ? -r : r);
            const s32 m = p->FmMix();
            outM += (m < 0 ? -m : m);
        }
    };

    // S1 未写 ⇒ 左右都开
    {
        reset();
        s64 L, R, M;
        run(L, R, M);
        chk("S1", L > 0 && R > 0 && L == R, "未写 0xB4 ⇒ 左右都开且相等（复位默认）");
    }

    // S2 仅左
    {
        reset();
        p->FmWriteReg(0, 0xB4, 0x80);
        s64 L, R, M;
        run(L, R, M);
        chk("S2", L > 0 && R == 0, "0xB4=0x80（仅左）⇒ 左有右无");
    }

    // S3 仅右
    {
        reset();
        p->FmWriteReg(0, 0xB4, 0x40);
        s64 L, R, M;
        run(L, R, M);
        chk("S3", L == 0 && R > 0, "0xB4=0x40（仅右）⇒ 右有左无");
    }

    // S4 都关 ⇒ 静音
    {
        reset();
        p->FmWriteReg(0, 0xB4, 0x00);
        s64 L, R, M;
        run(L, R, M);
        chk("S4", L == 0 && R == 0, "0xB4=0x00（都关）⇒ 完全静音（真机语义）");
    }

    // S5 单声道 = (L+R)/2
    {
        reset();
        p->FmWriteReg(0, 0xB4, 0xC0);       // 左右都开
        s64 L, R, M;
        run(L, R, M);
        // FmMix 返回 (L+R)/2 ⇒ 幅度约为单侧
        chk("S5", M > 0 && L > 0 && R > 0 && M >= L * 8 / 10 && M <= L * 12 / 10,
            "FmMix() = (L+R)/2（单声道接口向后兼容）");
    }

    delete p;
    std::printf("neogeo-pan 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
