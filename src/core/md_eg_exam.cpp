// md_eg_exam.cpp —— R1282: YM2612 包络生成器考卷
#include "md_snd.h"

#include <cstdio>
#include <cstring>

namespace {

struct EgProbe {
    MdFm fm;

    void Reset()
    {
        std::memset(&fm, 0, sizeof(fm));
        for (int part = 0; part < 2; part++) {
            for (int cp = 0; cp < 3; cp++) {
                fm.reg[part][0xA4 + cp] = 0xA0;
                fm.reg[part][0xA5 + cp] = (u8)((4 << 3) | 0x02);
                fm.reg[part][0xB0 + cp] = 7;
                for (int op = 0; op < 4; op++) {
                    fm.reg[part][0x30 + cp + (op << 2)] = 1;   // MUL
                    fm.reg[part][0x40 + cp + (op << 2)] = 0;   // TL
                    fm.reg[part][0x50 + cp + (op << 2)] = 31;  // AR 最大
                    fm.reg[part][0x60 + cp + (op << 2)] = 0;   // DR 不衰减
                    fm.reg[part][0x70 + cp + (op << 2)] = 0;   // SR 不衰减
                    fm.reg[part][0x80 + cp + (op << 2)] = 0;   // SL=0, RR=0
                }
            }
        }
        for (int ch = 0; ch < 6; ch++) fm.keyOn[ch] = true;
    }

    void Run(int ch, int n)
    {
        for (int i = 0; i < n; i++) fm.StepChannel(ch);
    }

    int Level(int ch, int op) const { return fm.opEg[ch][op].level; }
    int Out(int ch) const { return fm.ChannelOut(ch); }
};

}  // namespace

int RunMdEgExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    EgProbe* p = new EgProbe();

    // E1 key on 后从 0 上升
    {
        p->Reset();
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 0; p->fm.opEg[0][op].state = MdFm::EG_ATTACK; }
        p->Run(0, 8);
        chk("E1", p->Level(0, 0) > 0, "key on 后 level 从 0 上升");
    }

    // E2 AR 大比 AR 小上升快
    {
        p->Reset();
        p->fm.reg[0][0x50] = 4;    // 通道 0 / op0 的 AR = 4
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 0; p->fm.opEg[0][op].state = MdFm::EG_ATTACK; }
        p->Run(0, 6);
        const int slow = p->Level(0, 0);

        p->Reset();
        p->fm.reg[0][0x50] = 28;   // AR = 28
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 0; p->fm.opEg[0][op].state = MdFm::EG_ATTACK; }
        p->Run(0, 6);
        const int fast = p->Level(0, 0);
        chk("E2", fast > slow, "AR 28 比 AR 4 上升快");
    }

    // E3 key off 进 RELEASE 并下降
    {
        p->Reset();
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 1023; p->fm.opEg[0][op].state = MdFm::EG_DECAY1; }
        p->fm.reg[0][0x80] = 0x0F;   // RR = 15（最快）
        p->fm.EgKeyOff(0);
        p->Run(0, 12);
        chk("E3", p->fm.opEg[0][0].state == MdFm::EG_RELEASE || p->fm.opEg[0][0].state == MdFm::EG_OFF,
            "key off 后进 RELEASE 且开始释放");
    }

    // E4 RR 大比 RR 小下降快
    {
        p->Reset();
        p->fm.reg[0][0x80] = 0x01;   // RR = 1
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 1023; p->fm.opEg[0][op].state = MdFm::EG_RELEASE; }
        p->Run(0, 10);
        const int slow = p->Level(0, 0);

        p->Reset();
        p->fm.reg[0][0x80] = 0x0F;   // RR = 15
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 1023; p->fm.opEg[0][op].state = MdFm::EG_RELEASE; }
        p->Run(0, 10);
        const int fast = p->Level(0, 0);
        chk("E4", fast < slow, "RR 15 比 RR 1 下降快");
    }

    // E5 DR=0 保持 1023
    {
        p->Reset();
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 1023; p->fm.opEg[0][op].state = MdFm::EG_DECAY1; }
        p->Run(0, 200);
        chk("E5", p->Level(0, 0) == 1023, "DR=0 时 level 保持 1023（默认不衰减）");
    }

    // E6 AR=0 不发声
    {
        p->Reset();
        for (int op = 0; op < 4; op++) p->fm.reg[0][0x50 + (op << 2)] = 0;   // AR = 0
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 0; p->fm.opEg[0][op].state = MdFm::EG_ATTACK; }
        p->Run(0, 20);
        chk("E6", p->Level(0, 0) == 0, "AR=0 时 level 停在 0（真机语义：不发声）");
    }

    // E7 每个操作器独立
    {
        p->Reset();
        p->fm.reg[0][0x50] = 0;      // op0 的 AR = 0
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 0; p->fm.opEg[0][op].state = MdFm::EG_ATTACK; }
        p->Run(0, 20);
        chk("E7", p->Level(0, 0) == 0 && p->Level(0, 1) > 0,
            "op0 的 AR=0 不影响 op1（每操作器独立）");
    }

    // E8 EG 电平真的影响输出幅度
    {
        p->Reset();
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 1023; p->fm.opEg[0][op].state = MdFm::EG_DECAY1; }
        long long loud = 0;
        for (int i = 0; i < 256; i++) { int v = p->Out(0); loud += (v < 0 ? -v : v); p->fm.StepChannel(0); }

        p->Reset();
        for (int op = 0; op < 4; op++) { p->fm.opEg[0][op].level = 128; p->fm.opEg[0][op].state = MdFm::EG_DECAY1; }
        long long quiet = 0;
        for (int i = 0; i < 256; i++) { int v = p->Out(0); quiet += (v < 0 ? -v : v); p->fm.StepChannel(0); }

        chk("E8", quiet > 0 && loud >= quiet * 4, "level=1023 的输出 >= level=128 的 4 倍（EG 真的影响幅度）");
    }

    delete p;
    std::printf("md-eg 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
