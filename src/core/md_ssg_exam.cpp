// md_ssg_exam.cpp —— R1284: SSG-EG 考卷
#include "md_snd.h"

#include <cstdio>
#include <cstring>

namespace {

struct Probe {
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
                    fm.reg[part][0x30 + cp + (op << 2)] = 1;
                    fm.reg[part][0x40 + cp + (op << 2)] = 0;
                    fm.reg[part][0x50 + cp + (op << 2)] = 31;
                    fm.reg[part][0x60 + cp + (op << 2)] = 0;
                    fm.reg[part][0x70 + cp + (op << 2)] = 31;   // 快速衰减，便于观察循环
                    fm.reg[part][0x80 + cp + (op << 2)] = 0;
                    fm.reg[part][0x90 + cp + (op << 2)] = 0;    // SSG 关
                }
            }
        }
        for (int ch = 0; ch < 6; ch++) fm.keyOn[ch] = true;
    }

    // 把 op0 放到 DECAY2 的 0 电平附近，方便观察反转
    void ArmDecay0(int ch)
    {
        fm.opEg[ch][0].level = 0;
        fm.opEg[ch][0].state = MdFm::EG_DECAY2;
        fm.opEg[ch][0].ssgUp = false;
        fm.opEg[ch][0].ssgCycles = 0;
    }

    void Run(int ch, int n) { for (int i = 0; i < n; i++) fm.StepChannel(ch); }
    int Level(int ch, int op) const { return fm.opEg[ch][op].level; }
};

}  // namespace

int RunMdSsgExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    Probe* p = new Probe();

    // S1 SSG 关：到 0 就停在 OFF
    {
        p->Reset();
        p->fm.reg[0][0x90] = 0x00;         // SSG 关
        p->ArmDecay0(0);
        p->Run(0, 20);
        chk("S1", p->Level(0, 0) == 0 && p->fm.opEg[0][0].state == MdFm::EG_OFF,
            "SSG 关时到 0 就结束（原行为不变）");
    }

    // S2 SSG 开（偶模式）：到 0 后重新上升
    {
        p->Reset();
        p->fm.reg[0][0x90] = 0x08;         // 使能，模式 0（偶）
        p->ArmDecay0(0);
        p->Run(0, 60);
        chk("S2", p->Level(0, 0) > 0, "SSG 开（模式 0）到 0 后重新上升");
    }

    // S3 奇模式：只响一个周期后保持 0
    {
        p->Reset();
        p->fm.reg[0][0x90] = 0x09;         // 使能，模式 1（奇）
        p->ArmDecay0(0);
        p->Run(0, 60);
        chk("S3", p->Level(0, 0) == 0 && p->fm.opEg[0][0].state == MdFm::EG_OFF,
            "SSG 奇模式（1）到 0 后保持结束（不循环）");
    }

    // S4 使能位是 bit3
    {
        p->Reset();
        p->fm.reg[0][0x90] = 0x07;         // 模式 7 但**未使能**
        p->ArmDecay0(0);
        p->Run(0, 40);
        chk("S4", p->fm.opEg[0][0].state == MdFm::EG_OFF,
            "0x90=0x07（未置 bit3）⇒ 不启用 SSG（使能位是 bit3）");
    }

    // S5 循环可观测：ssgCycles 会递增
    {
        p->Reset();
        p->fm.reg[0][0x90] = 0x08;
        p->ArmDecay0(0);
        p->Run(0, 400);
        chk("S5", p->fm.opEg[0][0].ssgCycles >= 1, "SSG 循环计数 >= 1（真的在循环）");
    }

    // S6 每操作器独立
    {
        p->Reset();
        p->fm.reg[0][0x90] = 0x08;         // 只开 op0 的 SSG
        p->ArmDecay0(0);
        p->fm.opEg[0][1].level = 0;
        p->fm.opEg[0][1].state = MdFm::EG_DECAY2;
        p->fm.opEg[0][1].ssgUp = false;
        p->Run(0, 60);
        chk("S6", p->Level(0, 0) > 0 && p->fm.opEg[0][1].state == MdFm::EG_OFF,
            "op0 开 SSG 会循环、op1 没开就结束（每操作器独立）");
    }

    delete p;
    std::printf("md-ssg 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
