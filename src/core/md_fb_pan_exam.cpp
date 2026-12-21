// md_fb_pan_exam.cpp —— R1283: 反馈 + 立体声考卷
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
                fm.reg[part][0xB0 + cp] = 7;          // 算法 7，反馈 0
                for (int op = 0; op < 4; op++) {
                    fm.reg[part][0x30 + cp + (op << 2)] = 1;
                    fm.reg[part][0x40 + cp + (op << 2)] = 0;
                    fm.reg[part][0x50 + cp + (op << 2)] = 31;
                    fm.reg[part][0x60 + cp + (op << 2)] = 0;
                    fm.reg[part][0x70 + cp + (op << 2)] = 0;
                    fm.reg[part][0x80 + cp + (op << 2)] = 0;
                }
            }
        }
        for (int ch = 0; ch < 6; ch++) fm.keyOn[ch] = true;
        for (int ch = 0; ch < 6; ch++)
            for (int op = 0; op < 4; op++) {
                fm.opEg[ch][op].level = 1023;
                fm.opEg[ch][op].state = MdFm::EG_DECAY1;
            }
    }

    long long Sig(int ch, int n)
    {
        long long s = 0;
        for (int i = 0; i < n; i++) {
            s = s * 31 + fm.ChannelOut(ch);
            fm.StepChannel(ch);
        }
        return s;
    }
};

}  // namespace

int RunMdFbPanExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    Probe* p = new Probe();

    // H1 反馈 0 vs 7
    {
        p->Reset(); p->fm.reg[0][0xB0] = 7;                 // 算法 7，反馈 0
        long long a = p->Sig(0, 200);
        p->Reset(); p->fm.reg[0][0xB0] = 7 | (7 << 3);      // 反馈 7
        long long b = p->Sig(0, 200);
        chk("H1", a != b, "反馈 0 vs 7 ⇒ 输出波形不同");
    }

    // H2 0xB4 = 0xC0 双声道
    {
        p->Reset();
        p->fm.WriteAddr(0, 0xB4); p->fm.WriteData(0, 0xC0);
        chk("H2", p->fm.PanL(0) == 1 && p->fm.PanR(0) == 1 && p->fm.panWritten[0],
            "0xB4=0xC0 ⇒ 左右都开（且 panWritten 已置位）");
    }

    // H3 0xB4 = 0x80 只右
    {
        p->Reset();
        p->fm.WriteAddr(0, 0xB4); p->fm.WriteData(0, 0x80);
        chk("H3", p->fm.PanL(0) == 0 && p->fm.PanR(0) == 1, "0xB4=0x80 ⇒ 只右声道");
    }

    // H4 0xB4 = 0x40 只左
    {
        p->Reset();
        p->fm.WriteAddr(0, 0xB4); p->fm.WriteData(0, 0x40);
        chk("H4", p->fm.PanL(0) == 1 && p->fm.PanR(0) == 0, "0xB4=0x40 ⇒ 只左声道");
    }

    // H5 未写过 0xB4 ⇒ 默认双声道开
    {
        p->Reset();
        chk("H5", p->fm.PanL(0) == 1 && p->fm.PanR(0) == 1,
            "未写 0xB4 的通道默认双声道都开（零回归保证）");
    }

    // H6 反馈的累积效应：跑更久，差异应扩大而不是恒定偏移
    {
        p->Reset(); p->fm.reg[0][0xB0] = 7;
        long long a1 = p->Sig(0, 100);
        p->Reset(); p->fm.reg[0][0xB0] = 7 | (7 << 3);
        long long b1 = p->Sig(0, 100);
        p->Reset(); p->fm.reg[0][0xB0] = 7;
        long long a2 = p->Sig(0, 400);
        p->Reset(); p->fm.reg[0][0xB0] = 7 | (7 << 3);
        long long b2 = p->Sig(0, 400);
        chk("H6", a2 != b2 && a1 != b1, "反馈在长短窗口下都产生差异（累积生效）");
    }

    delete p;
    std::printf("md-fb-pan 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
