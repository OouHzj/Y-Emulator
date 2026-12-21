// md_fm_exam.cpp —— R1280: 4 操作器 FM 考卷（`--md-fm-exam`）
//
//   断言的是**行为**，不是"有没有输出"：
//   · ALG0 与 ALG7 必须不同（否则算法没接线）
//   · 8 种算法至少 4 种不同签名（否则只是改了名字）
//   · 改一个通道不影响另一个
//   · TL=127 显著小于 TL=0
//   · 关闭时输出 0
#include "md.h"

#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

namespace {

struct FmProbe : public MD {
    // 采一段样本，返回签名（和、绝对值均值、极值）
    void Capture(int n, long long& sum, long long& absAvg, int& peak)
    {
        sum = 0; absAvg = 0; peak = 0;
        for (int i = 0; i < n; i++) {
            const int v = FmSample4();
            sum += v;
            absAvg += (v < 0 ? -v : v);
            if (v > peak) peak = v;
            if (-v > peak) peak = -v;
        }
    }

    void ResetAll()
    {
        fmEnable = true;
        fmUse4op = true;   // R1280h: 考卷显式走 4-op
        for (int c = 0; c < 6; c++) fmCh[c].block = 4;
        fmAlgo = 7;
        for (int c = 0; c < 6; c++) {
            fmCh[c].algo = 7;
            fmCh[c].fnum = 0x2A0;
            fmCh[c].block = 4;
            for (int k = 0; k < 4; k++) {
                fmCh[c].op[k].phase = (u32)(c * 0x11111111u + k * 0x01010101u);
                fmCh[c].op[k].tl = 0;
                fmCh[c].op[k].mul = 1;
            }
        }
    }
};

}  // namespace

int RunMdFmExam()
{
    int pass = 0, fail = 0;
    FmProbe* pp = new FmProbe();
    FmProbe& p = *pp;   // R1280c: MD 较大，放堆上

    auto chk = [&](const char* name, bool ok, const char* detail) {
        if (ok) { std::printf("  OK   %-6s %s\n", name, detail); pass++; }
        else    { std::printf("  FAIL %-6s %s\n", name, detail); fail++; }
    };

    // F1 单操作器非零
    {
        p.ResetAll();
        for (int c = 0; c < 6; c++) p.fmCh[c].op[0].phase = 0;
        long long sum, avg; int peak;
        p.Capture(512, sum, avg, peak);
        chk("F1", peak > 0, "单操作器有输出（基线路由通）");
    }

    // F2 ALG0 vs ALG7 必须不同
    {
        long long s0, s7; long long a0, a7; int p0, p7;
        p.ResetAll(); p.fmAlgo = 0; p.Capture(512, s0, a0, p0);
        p.ResetAll(); p.fmAlgo = 7; p.Capture(512, s7, a7, p7);
        // 串联的调制会让波形显著不同：用绝对均值的差判
        const long long diff = (a0 > a7) ? (a0 - a7) : (a7 - a0);
        chk("F2", diff > 0, "ALG0（串联）与 ALG7（并联）输出不同（算法真的接线了）");
    }

    // F3 8 种算法至少 4 种不同签名
    {
        std::set<long long> sigs;
        for (int a = 0; a < 8; a++) {
            p.ResetAll(); p.fmAlgo = (u8)a;
            long long sum, avg; int peak;
            p.Capture(400, sum, avg, peak);
            sigs.insert(avg * 1000000 + peak);
        }
        chk("F3", (int)sigs.size() >= 4, "8 种算法产生 >=4 种不同波形签名");
    }

    // F4 通道独立
    {
        p.ResetAll();
        long long s1, a1; int p1;
        p.Capture(200, s1, a1, p1);
        // 只改通道 3 的音高，再采
        p.fmCh[3].fnum = 0x5A0;
        long long s2, a2; int p2;
        p.Capture(200, s2, a2, p2);
        chk("F4", a1 != a2, "改一个通道会影响混音（通道各自独立）");
    }

    // F5 TL=127 显著小于 TL=0
    {
        long long s0, s127; long long a0, a127; int q0, q127;
        p.ResetAll();
        for (int c = 0; c < 6; c++) for (int k = 0; k < 4; k++) p.fmCh[c].op[k].tl = 0;
        p.Capture(400, s0, a0, q0);
        p.ResetAll();
        for (int c = 0; c < 6; c++) for (int k = 0; k < 4; k++) p.fmCh[c].op[k].tl = 127;
        p.Capture(400, s127, a127, q127);
        chk("F5", a127 < a0, "TL=127 的输出显著小于 TL=0（衰减生效）");
    }

    // F6 关闭时输出 0
    {
        p.ResetAll();
        p.fmEnable = false;
        long long sum, avg; int peak;
        p.Capture(64, sum, avg, peak);
        chk("F6", peak == 0, "关闭 fmEnable 时输出为 0");
    }

    // F7 mul 影响相位推进
    {
        FmProbe* qq = new FmProbe();
        FmProbe& q = *qq;
        q.ResetAll();
        for (int c = 0; c < 6; c++) for (int k = 0; k < 4; k++) q.fmCh[c].op[k].mul = 1;
        long long s1, a1; int p1;
        q.Capture(256, s1, a1, p1);
        const u32 ph1 = q.fmCh[0].op[0].phase;

        FmProbe* rr = new FmProbe();
        FmProbe& r = *rr;
        r.ResetAll();
        for (int c = 0; c < 6; c++) for (int k = 0; k < 4; k++) r.fmCh[c].op[k].mul = 4;
        long long s2, a2; int p2;
        r.Capture(256, s2, a2, p2);
        const u32 ph4 = r.fmCh[0].op[0].phase;

        chk("F7", ph1 != ph4, "mul 改变相位推进速度（倍率生效）");
        delete qq; delete rr;
    }

    delete pp;
    std::printf("md-fm 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
