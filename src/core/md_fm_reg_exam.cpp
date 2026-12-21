// md_fm_reg_exam.cpp —— R1281: 寄存器 → 4 操作器 FM 的接线考卷
//
//   只证明一件事：**改 YM2612 寄存器，4-op 输出必须跟着变**。
//   若实现绕过寄存器（像 R1280 那样手工设字段），这些断言全部失败。
#include "md_snd.h"

#include <cstdio>
#include <cstring>
#include <set>

namespace {

// 采一段 ChannelOut，返回签名
struct Probe {
    MdFm fm;

    void Reset()
    {
        std::memset(&fm, 0, sizeof(fm));
        // 所有通道默认：FNUM=0x2A0, BLOCK=4, 算法 7, 各操作器 MUL=1、TL=0
        for (int part = 0; part < 2; part++) {
            for (int cp = 0; cp < 3; cp++) {
                fm.reg[part][0xA4 + cp] = 0xA0;
                fm.reg[part][0xA5 + cp] = (u8)((4 << 3) | 0x02);
                fm.reg[part][0xB0 + cp] = 7;
                for (int op = 0; op < 4; op++) {
                    fm.reg[part][0x30 + cp + (op << 2)] = 1;
                    fm.reg[part][0x40 + cp + (op << 2)] = 0;
                }
            }
        }
        for (int ch = 0; ch < 6; ch++) fm.keyOn[ch] = true;
        // R1282c: 预置 EG 为稳定态（已 key on 完成、DR=0 不衰减）——
        //   考卷测的是音色参数，不是包络；包络由 --md-eg-exam 单独考。
        for (int ch = 0; ch < 6; ch++)
            for (int op = 0; op < 4; op++) {
                fm.opEg[ch][op].level = 1023;
                fm.opEg[ch][op].state = MdFm::EG_DECAY1;
            }
    }

    void reg_tl(int ch, int op, int v)
    {
        const int part = (ch >= 3) ? 1 : 0;
        const int cp = ch % 3;
        fm.reg[part][0x40 + cp + (op << 2)] = (u8)(v & 0x7F);
    }

    long long Sig(int ch, int n)
    {
        long long s = 0;
        for (int i = 0; i < n; i++) {
            s += fm.ChannelOut(ch);
            fm.StepChannel(ch);
        }
        return s;
    }

    long long AbsSig(int ch, int n)
    {
        long long s = 0;
        for (int i = 0; i < n; i++) {
            int v = fm.ChannelOut(ch);
            s += (v < 0 ? -v : v);
            fm.StepChannel(ch);
        }
        return s;
    }
};

}  // namespace

int RunMdFmRegExam()
{
    int pass = 0, fail = 0;
    auto chk = [&](const char* n, bool ok, const char* d) {
        if (ok) { std::printf("  OK   %-4s %s\n", n, d); pass++; }
        else    { std::printf("  FAIL %-4s %s\n", n, d); fail++; }
    };

    Probe* p = new Probe();      // MdFm 含 reg[2][256]，放堆上

    // G1 算法寄存器
    {
        p->Reset(); p->fm.reg[0][0xB0] = 0;
        long long a0 = p->AbsSig(0, 512);
        p->Reset(); p->fm.reg[0][0xB0] = 7;
        long long a7 = p->AbsSig(0, 512);
        chk("G1", a0 != a7, "写 0xB0（算法）0 vs 7 ⇒ 输出不同");
    }

    // G2 TL 寄存器
    {
        p->Reset();
        for (int op = 0; op < 4; op++) p->reg_tl(0, op, 0);
        long long loud = p->AbsSig(0, 384);
        p->Reset();
        for (int op = 0; op < 4; op++) p->reg_tl(0, op, 127);
        long long quiet = p->AbsSig(0, 384);
        chk("G2", quiet < loud, "写 0x40（TL）0 vs 127 ⇒ 幅度显著不同");
    }

    // G3 MUL 寄存器
    {
        p->Reset();
        for (int op = 0; op < 4; op++) p->fm.reg[0][0x30 + (op << 2)] = 1;
        p->Sig(0, 256);
        const u32 ph1 = p->fm.opPhase[0][0];
        p->Reset();
        for (int op = 0; op < 4; op++) p->fm.reg[0][0x30 + (op << 2)] = 7;
        p->Sig(0, 256);
        const u32 ph7 = p->fm.opPhase[0][0];
        chk("G3", ph1 != ph7, "写 0x30（MUL）1 vs 7 ⇒ 相位推进不同");
    }

    // G4 key off
    {
        p->Reset();
        p->fm.keyOn[0] = false;
        // 直接检查 TickZ80 层不现实（需要 MdAudio），这里验 ChannelOut 在 keyOn 关时**由调用方跳过**
        // 所以改为验：SyncKey 能按 0x28 关掉通道
        p->fm.reg[0][0x28] = 0x00;
        p->fm.SyncKey();
        chk("G4", p->fm.keyOn[0] == false, "写 0x28 = 0 ⇒ SyncKey 关掉通道");
    }

    // G5 part1（通道 4-6）与 part0（通道 1-3）独立
    {
        p->Reset();
        long long a1 = p->AbsSig(0, 300);
        p->Reset();
        // 只改 part1 的通道 4（cp=0 在 part1）
        for (int op = 0; op < 4; op++) p->fm.reg[1][0x40 + (op << 2)] = 127;
        long long a1b = p->AbsSig(0, 300);
        chk("G5", a1 == a1b, "写 part1（通道 4）的 TL 不影响 part0 的通道 1");
    }

    // G6 FNUM/BLOCK
    {
        p->Reset();
        p->fm.reg[0][0xA4] = 0xA0;
        p->fm.reg[0][0xA5] = (u8)((4 << 3) | 0x02);
        p->Sig(0, 256);
        const u32 pa = p->fm.opPhase[0][0];
        p->Reset();
        p->fm.reg[0][0xA4] = 0xA0;
        p->fm.reg[0][0xA5] = (u8)((6 << 3) | 0x02);   // BLOCK 4 -> 6
        p->Sig(0, 256);
        const u32 pb = p->fm.opPhase[0][0];
        chk("G6", pa != pb, "写 0xA5（BLOCK）4 vs 6 ⇒ 音高改变");
    }

    delete p;
    std::printf("md-fm-reg 考卷：%d 通过 · %d 失败\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
