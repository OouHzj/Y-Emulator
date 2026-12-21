// ============================================================================
// core_status.cpp —— R1209：通用 `--<核>-status` 一屏摘要（表驱动）
//
// 只写**能被源码核对**的事实：部件、缺口、命令名、实时存档长度、商业口径。
// **不写考卷条数** —— 只有 MSX/ZX 有统一 PASS/FAIL 汇总，其余核没有，
// 硬写一个数字就是编造。
// ============================================================================
#include "core_api.h"
#include "../common.h"   // R1211d: CP_UTF8 / SetConsoleOutputCP 垫片
#include <cstdio>
#include <vector>
#include <string>

namespace {

struct StatusInfo {
    const char* id;
    const char* title;
    const char* memLine;
    const char* features[8];      // 已实现（nullptr 结尾）
    const char* gaps[5];          // 明确缺口（nullptr 结尾）
    const char* exams;            // 可用的考卷命令（逗号分隔）
    const char* samples;          // 样例
    const char* claim;            // 商业卡带口径
};

static const StatusInfo kInfo[] = {
    { "md",  "MD/Genesis（68000 + Z80 + VDP + PSG）",
      "内存：主 68K 直访 + Z80 窗口；VDP VRAM 64KB；PSG 3 声道 + FM",
      { "68000 主 CPU", "Z80 副 CPU（复用 md_z80）", "VDP 平面 + 精灵 + 窗口",
        "PSG 3 声道方波", "手柄输入（含 6 键）", nullptr },
      { "FM 精度未对齐真机（4-op/8 算法/寄存器/EG/反馈/立体声/SSG-EG 已实现；缺 key scaling 与分段指数速率表）",
  "VDP 逐像素时序未建模", "商业卡带可玩性不承诺", nullptr },
      "--md-exam / --md-vdp-exam / --md-psg-exam / --md-psg-full-exam / --md-z80-exam / --md-pad-exam / --md-fm-exam / --md-fm-reg-exam / --md-eg-exam / --md-fb-pan-exam / --md-ssg-exam",
      "见 gba/ 下的 md 样例", "否（脚手架）" },

    { "pce", "PC Engine / TurboGrafx-16（HuC6280 + VDC + PSG）",
      "内存：8KB 工作 RAM + VDC VRAM 64KB",
      { "HuC6280 CPU", "VDC 背景 + 精灵", "PSG 6 声道",
        "ADPCM（OKI MSM5205 风格 4 位解码 + 播放引擎，R1352）", "手柄输入", nullptr },
      { "SuperGrafx 未实现", "CD-ROM 未实现（ADPCM 解码器已做，但**不从 CD 扇区取数**）",
        "商业卡带可玩性不承诺", nullptr },
      "--pce-exam / --pce-vdc-exam / --pce-psg-exam / --pce-psg-full-exam / --pce-adpcm-exam / --pce-irq-exam / --pce-pad-exam",
      "见 gba/ 下的 pce 样例", "否（脚手架）" },

    { "wsc", "WonderSwan Color（V30MZ + 自定义显示）",
      "内存：内部 RAM + 显示缓冲区",
      { "V30MZ CPU", "显示控制器",
        "横竖屏切换（$60 bit0：横 224×144 / 竖 144×224，整块转置，R1353）",
        "声音", "按键输入", nullptr },
      { "商业卡带可玩性不承诺", nullptr },
      "--wsc-exam / --wsc-snd-exam / --wsc-snd-full-exam / --wsc-irq-exam / --wsc-rotate-exam",
      "见 gba/ 下的 wsc 样例", "否（脚手架）" },

    { "nes", "NES / Famicom（6502 + PPU + APU）",
      "内存：2KB 工作 RAM + PPU VRAM 2KB + 卡带映射",
      { "6502 CPU", "PPU 背景 + 精灵", "APU", "手柄输入",
        "nestest 指令级校验", "电池 SRAM 存档（R1337：8KB 落盘 + iNES bit1）", nullptr },
      { "Mapper 只覆盖常见几种", "APU 精确混音未建模", "商业卡带可玩性不承诺", nullptr },
      "--nes-exam（20 条）/ --nes-ppu-exam / --nes-dmc-exam / --nes-nmi-exam / --nes-steps / --nes-nestest",
      "见 gba/ 下的 nes 样例", "未验证" },

    { "nds", "Nintendo DS（ARM9 + ARM7 + 双屏 + 触屏）",
      "内存：主 RAM + VRAM 分 bank + 卡带",
      { "ARM9 主 CPU", "ARM7 副 CPU", "双屏渲染（TOP/BOT）", "触屏坐标",
        "事件探头（IRQ / 停机唤醒）", "内容哈希（VRAM/PAL/OAM）", nullptr },
      { "3D 几何单元未实现", "无线联机未实现", "商业卡带（除实测那款）不承诺", nullptr },
      "--nds-vhash900 / --nds-screen900 / --nds-touch / --nds-guard",
      "双屏哈希基线逐位固定", "是（实测）" },
};

static const StatusInfo* Find(const char* id)
{
    for (size_t i = 0; i < sizeof(kInfo) / sizeof(kInfo[0]); i++)
        if (strcmp(kInfo[i].id, id) == 0) return &kInfo[i];
    return nullptr;
}

}  // namespace

int RunCoreStatus(const char* id)
{
    SetConsoleOutputCP(CP_UTF8);
    const StatusInfo* s = Find(id);
    if (!s) {
        printf("未知核：%s\n", id ? id : "(null)");
        return 2;
    }
    printf("%s 核状态（%s）\n", s->id, s->title);
    printf("--------------------------------------------------------\n");
    printf("%s\n", s->memLine);

    printf("已实现：\n");
    for (int i = 0; s->features[i]; i++) printf("  + %s\n", s->features[i]);

    printf("明确缺口：\n");
    int gapN = 0;
    for (int i = 0; s->gaps[i]; i++) { printf("  - %s\n", s->gaps[i]); gapN++; }

    // R1209: 存档长度**实时算**，不写死
    IEmulatorCore* core = CoreById(s->id);
    if (core) {
        std::vector<u8> snap;
        core->Reset();
        if (core->SaveState(snap)) {
            printf("存档  : %u 字节（SaveState 实测）\n", (unsigned)snap.size());
        } else {
            printf("存档  : 该核未实现 SaveState\n");
        }
        printf("画面  : %dx%d\n", core->ScreenWidth(), core->ScreenHeight());
    } else {
        printf("存档  : 核未注册\n");
    }

    printf("考卷  : %s\n", s->exams);
    printf("样例  : %s\n", s->samples);
    printf("--------------------------------------------------------\n");
    printf("缺口  : %d 条\n", gapN);
    printf("商业卡带：%s\n", s->claim);
    if (strcmp(s->claim, "否（脚手架）") == 0 || strcmp(s->claim, "未验证") == 0) {
        printf("结论：脚手架阶段 —— 不承诺能跑商业游戏。\n");
    } else {
        printf("结论：达到可宣称口径（详见 docs/COMPAT.md）。\n");
    }
    return 0;
}
