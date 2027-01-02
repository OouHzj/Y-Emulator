// cpu.h - ARM9/ARM7 解释器（自研，ARMv4T/v5TE 子集）
// 设计：模板类，BusT 提供内存访问接口，便于内联优化
#pragma once
#include "common.h"

// CPSR 模式
enum {
    MODE_USR = 0x10, MODE_FIQ = 0x11, MODE_IRQ = 0x12, MODE_SVC = 0x13,
    MODE_ABT = 0x17, MODE_UND = 0x1B, MODE_SYS = 0x1F
};
// 条件标志
enum {
    FLAG_N = 1u << 31, FLAG_Z = 1u << 30, FLAG_C = 1u << 29, FLAG_V = 1u << 28,
    FLAG_Q = 1u << 27, FLAG_I = 1u << 7,  FLAG_F = 1u << 6,  FLAG_T = 1u << 5
};

// BusT 需要提供：
//   u8 Read8(u32); u16 Read16(u32); u32 Read32(u32);
//   void Write8(u32,u8); void Write16(u32,u16); void Write32(u32,u32);
//   u32  IRQLine();                  // bit0=IRQ 待处理(已使能), bit1=FIQ
//   bool SWI(u32 num);               // HLE BIOS，返回 true 表示 CPU 应挂起等待
//   void OnUndefined(u32 op, bool thumb);

// R1858: ARMv4T/v5TE 架构下仅 FIQ 独立 r8-r12（其余模式共享，修复 NDS 嵌套 IRQ 污染 r12 导致风之集市等拷贝越界崩溃）
class GBA;
template<typename T> struct CpuR8BankTrait { static constexpr bool kFiqOnly = true; };
template<> struct CpuR8BankTrait<GBA>      { static constexpr bool kFiqOnly = true; };

template<typename BusT>
class CPU {
public:
    BusT* bus = nullptr;

    u32 r[16];              // 当前寄存器组；执行期间 r[15] = 当前指令地址 + 指令长度
    u32 cpsr;
    u32 bank_r8[6][5];      // r8..r12（仅 FIQ 独立，但统一按模式存储）
    u32 bank_r13[6];
    u32 bank_r14[6];
    u32 bank_spsr[6];

    bool halted = false;    // SWI Halt / 等待 FIFO 等
    u32 idleCycles = 0;     // HLE 等待（SWI 1/3 睡眠）：剩余需空转的周期数
    int cpuIdx = 0;
    u64 instrCount = 0;
    // ---- 第 19 轮事件探针（判定停机/中断死锁形态）----
    u32 haltEnterCnt = 0;     // 进入停机（SWI6 / WFI）次数
    u32 haltWakeCnt = 0;      // 停机被"中断事件"唤醒次数
    u32 haltBlockedI = 0;     // 唤醒事件可投递（IME&IE&IF）却被 CPSR.I 屏蔽的次数
    u32 irqTakeCnt = 0;       // 取 IRQ 次数
    u32 irqRetCnt = 0;        // 由 IRQ 模式异常返回（CPSR 恢复为非 IRQ）次数
    int haltBlockedLogN = 0;
    u32 vectorBase = 0x00000000;   // 异常向量基址（ARM9 可为 0xFFFF0000）
    // ARM9 DTCM 基址（CP15 c9,c1）。真机 BIOS 的 IRQ 处理函数槽 = DTCM基址+0x3FFC
    // （NitroSDK 会把 DTCM 迁到主存高端，故不能写死 0x00003FFC）。
    u32 dtcmBase = 0;
    u32 prevSp = 0;                // 最近一次异常发生前，被中断模式的 SP（BIOS 桩用）
    const char* name = "CPU";

    CPU() { memset(r, 0, sizeof(r)); memset(bank_r8, 0, sizeof(bank_r8));
            memset(bank_r13, 0, sizeof(bank_r13)); memset(bank_r14, 0, sizeof(bank_r14));
            memset(bank_spsr, 0, sizeof(bank_spsr)); cpsr = (u32)MODE_SVC | FLAG_I | FLAG_F; }

    // ---------- 基本访问 ----------
    inline u32 Mode() const { return cpsr & 0x1F; }
    inline bool Thumb() const { return (cpsr & FLAG_T) != 0; }
    inline int  ModeIdx() const { return ModeIdxOf(cpsr); }
    static inline int ModeIdxOf(u32 cs) {
        switch (cs & 0x1F) {
            case MODE_FIQ: return 1;
            case MODE_IRQ: return 2;
            case MODE_SVC: return 3;
            case MODE_ABT: return 4;
            case MODE_UND: return 5;
            default:       return 0;   // USR/SYS 共用
        }
    }
    // ★★ 已知架构偏差（第 75 轮实测，**故意保留**）：本实现对 r8-r12 做"每个模式各一份"的存储体，
    //   而 ARM7TDMI 只有 FIQ 独立 r8-r12 ⇒ 非 FIQ 模式之间切换时 r8-r12 会被读成该模式自己的（首次为 0）。
    //   改成正确口径（`R8Idx`：只有 FIQ 分体）实测会打断 NDS：SPU start 1614→0、
    //   cpu1 停机进入 36550→10、cpu0 取IRQ 15928→17330 ⇒ 该游戏的 ARM7 异常/线程代码依赖了这个差异。
    //   ⇒ 未查清之前不动共享 CPU；GBA 侧的规避是"IRQ 处理程序自带 r10 重载 + 先压后弹"（见 tools/gbademo.py）。
    //   待办：R76 起用 --pccount/写监视定位 ARM7 到底在哪一步依赖 r8-r12 被清零。

    // 当前指令地址（r[15] 减去指令长度）
    inline u32 CurPC() const { return r[15] - (Thumb() ? 2 : 4); }
    // 读寄存器（i==15 时返回 pc+8 / pc+4；pc 为本指令地址）
    inline u32 Reg(int i, u32 pc) const {
        if (i == 15) return pc + (Thumb() ? 4 : 8);
        return r[i];
    }
    inline void SetFlag(u32 f, bool v) { cpsr = (cpsr & ~f) | (v ? f : 0u); }
    inline bool GetFlag(u32 f) const { return (cpsr & f) != 0; }

    // ---------- 存储体切换 ----------
    inline void SwapBanks(int oldi, int newi) {
        if (oldi == newi) return;
        if constexpr (CpuR8BankTrait<BusT>::kFiqOnly) {
            if (oldi == 1 || newi == 1) {
                const int r8Old = (oldi == 1) ? 1 : 0;
                const int r8New = (newi == 1) ? 1 : 0;
                for (int i = 0; i < 5; i++) bank_r8[r8Old][i] = r[8 + i];
                for (int i = 0; i < 5; i++) r[8 + i] = bank_r8[r8New][i];
            }
        } else {
            for (int i = 0; i < 5; i++) bank_r8[oldi][i] = r[8 + i];
            for (int i = 0; i < 5; i++) r[8 + i] = bank_r8[newi][i];
        }
        bank_r13[oldi] = r[13]; bank_r14[oldi] = r[14];
        r[13] = bank_r13[newi]; r[14] = bank_r14[newi];
    }

    void SwitchMode(u32 newMode) {
        int oldi = ModeIdx(), newi = ModeIdxOf(newMode);
        if (oldi == newi) { cpsr = (cpsr & ~0x1Fu) | (newMode & 0x1F); return; }
        bank_spsr[oldi] = cpsr;   // 注意：调用者按需覆盖
        SwapBanks(oldi, newi);
        cpsr = (cpsr & ~0x1Fu) | (newMode & 0x1F);
    }

    // 异常入口：向量偏移、进入模式、返回地址、是否屏蔽 IRQ/FIQ
    void EnterException(u32 vecOfs, u32 mode, u32 retAddr, bool setI, bool setF, bool setT0) {
        u32 oldcpsr = cpsr;
        int oldi = ModeIdx(), newi = ModeIdxOf(mode);
        if (oldi != newi) {
            SwapBanks(oldi, newi);
        } else {
            bank_r13[oldi] = r[13]; bank_r14[oldi] = r[14];
        }
        r[14] = retAddr;
        prevSp = bank_r13[oldi];
        bank_spsr[newi] = oldcpsr;
        u32 nc = (oldcpsr & ~0x1Fu) | (mode & 0x1F);
        if (setI) nc |= FLAG_I;
        if (setF) nc |= FLAG_F;
        if (setT0) nc &= ~FLAG_T;
        cpsr = nc;
        r[15] = vectorBase + vecOfs;
    }

    // ---------- 复位与运行 ----------
    void Reset(u32 pc, u32 sp, u32 mode = MODE_SVC) {
        memset(r, 0, sizeof(r));
        memset(bank_r8, 0, sizeof(bank_r8)); memset(bank_r13, 0, sizeof(bank_r13));
        memset(bank_r14, 0, sizeof(bank_r14)); memset(bank_spsr, 0, sizeof(bank_spsr));
        cpsr = (mode & 0x1F) | FLAG_I | FLAG_F;
        r[13] = sp; r[15] = pc;
        halted = false;
        instrCount = 0;
    }

    // 冷路径：停机唤醒（noinline 避免日志与异常处理栈帧污染 Run 热循环）
    [[gnu::noinline]] void HandleHaltWake(u32 irqf) {
        halted = false;              // 中断事件到来，唤醒（随后按 I 位正常判定是否取中断）
        haltWakeCnt++;
        if ((irqf & 1) && (cpsr & FLAG_I)) {
            haltBlockedI++;
            if (haltBlockedLogN < 8) {
                haltBlockedLogN++;
                LOGW("停机唤醒被 I 屏蔽 cpu%d 停机点PC=0x%08X CPSR=0x%08X 模式=0x%02X LR=0x%08X SP=0x%08X",
                     cpuIdx, r[15], cpsr, cpsr & 0x1F, r[14], r[13]);
            }
            if (g_haltWakeIrq) TakeIRQ();
        }
    }

    // 冷路径：带调试探针的慢速执行循环（将 char buf[400] 栈帧与探针判断完全移出常规热路径）
    [[gnu::noinline]] u32 RunWithDebug(u32 budget) {
        u32 done = 0;
        while (done < budget) {
            u32 irqf = bus->IRQLine();
            if (__builtin_expect(halted, 0)) {
                if (!(irqf & 2)) break;
                HandleHaltWake(irqf);
            }
            if (__builtin_expect((irqf & 1) && !(cpsr & FLAG_I), 0)) TakeIRQ();
            if (__builtin_expect(idleCycles != 0, 0)) {
                u32 k = idleCycles < (budget - done) ? idleCycles : (budget - done);
                idleCycles -= k;
                done += k;
                instrCount += k;
                bus->Tick(k);
                continue;
            }
            u32 pc = r[15];
            if (g_guard && g_ringSize && !g_guardFired) {
                u32 pc0 = pc;
                bool ok;
                if (cpuIdx == 0)
                    ok = (pc0 < 0x02400000u) || (pc0 >= 0x03000000u && pc0 < 0x03008000u) ||
                         (pc0 >= 0x08000000u && pc0 < 0x0A000000u) || pc0 >= 0xFFFF0000u;
                else
                    ok = (pc0 < 0x00004000u) ||
                         (pc0 >= 0x02000000u && pc0 < 0x03000000u) ||
                         (pc0 >= 0x03000000u && pc0 < 0x03810000u) ||
                         (pc0 >= 0x08000000u && pc0 < 0x0A000000u);
                if (!ok) {
                    g_guardFired = true;
                    LogWrite(LogLevel::Warn, "代码区守卫触发: cpu%d PC=0x%08X（已导出 ring_bad.txt）", cpuIdx, pc0);
                    DumpRing("ring_bad.txt");
                    halted = true;
                    break;
                }
            }
            if (g_ringSize > 0 && cpuIdx == 1 && !g_spGuardFired && pc >= 0x037F0000u &&
                (r[13] < 0x02000000u || r[13] > 0x03810000u)) {
                g_spGuardFired = true;
                LOGW("SP 异常: cpu%d PC=0x%08X SP=0x%08X LR=0x%08X r0=0x%08X r1=0x%08X（已冻结 ring）",
                     cpuIdx, pc, r[13], r[14], r[0], r[1]);
                if (r[0] >= 0x02000000u && r[0] < 0x03810000u) {
                    char buf[400]; int q = 0;
                    for (int i = 0; i < 20; i++) {
                        u32 v = bus->Read32(r[0] + i * 4);
                        q += snprintf(buf + q, sizeof(buf) - q, " %08X", v);
                    }
                    LOGI("  上下文块 0x%08X+20字:%s", r[0], buf);
                }
                g_ringFrozen = true;
            }
            if (g_pcCountN) {
                for (int i = 0; i < g_pcCountN; i++)
                    if (pc == g_pcCountAddr[i]) { g_pcCountHit[cpuIdx & 1][i]++; break; }
            }
            if (g_pcLogN) {
                bool hit = false;
                int hi = -1;
                for (int i = 0; i < g_pcLogN; i++) if (pc == g_pcLogAddrs[i]) { hit = true; hi = i; break; }
                static u64 lastSig[8] = {};
                static int sigInit = 0;
                u64 sig = ((u64)r[0] << 32) ^ ((u64)r[1] << 16) ^ r[2] ^ ((u64)r[3] << 48) ^ ((u64)r[13] << 4);
                if (hit && (!(sigInit & (1 << hi)) || lastSig[hi] != sig) && g_pcLogCount < 4000) {
                    sigInit |= (1 << hi);
                    lastSig[hi] = sig;
                    LOGI("PC触发(cpu%d 0x%08X) r0=0x%X r1=0x%X r2=0x%X r3=0x%X r4=0x%X r5=0x%X r6=0x%X r7=0x%X r8=0x%X sp=0x%08X lr=0x%08X",
                         cpuIdx, pc, r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], r[13], r[14]);
                    if (r[0] >= 0x02000000u && r[0] < 0x03810000u) {
                        char buf[400]; int q = 0;
                        for (int i = 0; i < 20; i++) {
                            u32 v = bus->Read32(r[0] + i * 4);
                            q += snprintf(buf + q, sizeof(buf) - q, " %08X", v);
                        }
                        LOGI("  块 0x%08X+20字:%s", r[0], buf);
                    }
                }
                if (hit) { g_pcLogCount++; g_ringFrozen = true; }
            }
            if (Thumb()) {
                u16 op = bus->Read16(pc & ~1u);
                r[15] = pc + 2;
                g_curCpsr[cpuIdx] = cpsr;
                if (g_traceOn || g_ringSize) TraceInstr(cpuIdx, pc, op, true, r);
                ExecThumb(op);
            } else {
                u32 op = bus->Read32(pc & ~3u);
                r[15] = pc + 4;
                g_curCpsr[cpuIdx] = cpsr;
                if (g_traceOn || g_ringSize) TraceInstr(cpuIdx, pc, op, false, r);
                ExecARM(op);
            }
            instrCount++;
            done++;
            bus->Tick(1);
            if (g_histOn && (instrCount & 15) == 0) HistAdd(cpuIdx, pc);
        }
        return done;
    }

    // 执行预算内的指令；返回实际执行条数
    u32 Run(u32 budget) {
        // 将 6 项调试探针一次性隔离开，常规游玩热路径零栈帧膨胀、零调试分支
        const bool dbgAny = (g_guard && g_ringSize && !g_guardFired) ||
                            (g_ringSize > 0) || (g_pcCountN != 0) ||
                            (g_pcLogN != 0) || g_traceOn || g_histOn;
        if (__builtin_expect(dbgAny, 0)) return RunWithDebug(budget);

        BusT* const b = this->bus;
        u32 done = 0;
        while (done < budget) {
            u32 irqf = b->IRQLine();
            if (__builtin_expect(halted, 0)) {
                if (!(irqf & 2)) break;      // 无中断事件：继续休眠，交由系统层推进时间
                HandleHaltWake(irqf);
            }
            if (__builtin_expect((irqf & 1) && !(cpsr & FLAG_I), 0)) TakeIRQ();   // IRQ 受 CPSR I 位屏蔽
            if (__builtin_expect(idleCycles != 0, 0)) {
                u32 k = idleCycles < (budget - done) ? idleCycles : (budget - done);
                idleCycles -= k;
                done += k;
                b->Tick(k);
                continue;
            }
            u32 pc = r[15];
            if (Thumb()) {
                u16 op = b->Read16(pc & ~1u);
                if (__builtin_expect(op == 0xE7FEu && (pc & 1u) == 0u && b->CanFastIdleSpin(), 0)) {
                    done = budget;
                    break;
                }
                r[15] = pc + 2;
                ExecThumb(op);
            } else {
                u32 op = b->Read32(pc & ~3u);
                if (__builtin_expect(op == 0xEAFFFFFEu && (pc & 3u) == 0u && b->CanFastIdleSpin(), 0)) {
                    done = budget;
                    break;
                }
                r[15] = pc + 4;
                ExecARM(op);
            }
            done++;
            b->Tick(1);
        }
        instrCount += done;
        return done;
    }

    void TakeIRQ() {
        // 返回地址 = 下一条指令地址 + 4（Thumb 时置 bit0 以便返回时切回）
        u32 ret = r[15] + 4 + (Thumb() ? 1 : 0);
        irqTakeCnt++;
        static int lgirq = 0;
        if (lgirq < 40) {
            LOGI("IRQ取 cpu%d 返回=0x%08X 原CPSR=0x%08X(模式=0x%02X) 原SP=0x%08X 原LR=0x%08X 第%u次",
                 cpuIdx, ret, cpsr, cpsr & 0x1F, r[13], r[14], irqTakeCnt);
            lgirq++;
        }
        EnterException(0x18, MODE_IRQ, ret, true, false, true);   // 异常入口必进 ARM 态
        bus->PostException(0x18, *this);   // 由总线模拟 BIOS 桩（压栈 + 跳转处理器）
    }
    void TakeFIQ() {
        u32 ret = r[15] + 4 + (Thumb() ? 1 : 0);
        EnterException(0x1C, MODE_FIQ, ret, true, true, true);
        bus->PostException(0x1C, *this);
    }

    // SWI：真机会进入 SVC 模式（保存 SPSR_svc / LR_svc、屏蔽 IRQ），BIOS 处理完再用 SPSR 返回。
    // 自研 HLE 必须复刻这一步：**停机（ARM7 SWI6=Halt）要发生在 SVC 上下文**。
    // 若像以前那样原地调用、停在调用者的 IRQ 模式里，唤醒中断就变成"IRQ 模式内嵌套 IRQ"，
    // 覆盖 SPSR_irq/LR_irq → 异常返回地址错乱（第 18 轮实测：返回后 PC 落在 SWI 桩的 BX LR，
    // LR=自身+1 → BX LR 自环，两核全冻结）。非停机时立即异常返回，等价于原来"原地返回"。
    void DoSwi(u32 num) {
        u32 ret = r[15];                                  // 已指向 SWI 之后的指令
        // 调试（第 19 轮）：记录 SWI6(Halt) 的**调用者**上下文，判定等待原语是否运行在 IRQ 模式
        if (num == 6) {
            static int lg6caller = 0;
            if (lg6caller < 60) {
                LOGI("SWI6调用 cpu%d 调用者CPSR=0x%08X mode=0x%02X LR=0x%08X SP=0x%08X r0=0x%X r1=0x%X r2=0x%X",
                     cpuIdx, cpsr, cpsr & 0x1F, r[14], r[13], r[0], r[1], r[2]);
                lg6caller++;
            }
        }
        EnterException(0x08, MODE_SVC, ret, true, false, true);
        bool halt = bus->SWI(num);
        if (halt && g_haltInSvc) {
            // 真机语义：Halt 发生在 SVC/BIOS 上下文（BIOS 尚未返回调用者就被停机）。
            // 停机点 = BIOS 续点桩 0x1E0（`LDR LR,[SP],#4; MOVS PC,LR`）：
            //   · 本桩从**栈**取返回地址 ⇒ 唤醒后能正确回到调用者（不依赖寄存器 LR）；
            //   · 唤醒时若取 IRQ，是 SVC→IRQ 跨模式进入，不会覆盖调用者 IRQ 存储体的 LR/SPSR；
            //   · RTOS 把该上下文存入线程块再恢复时，恢复例程 `SUBS PC,LR,#4` 回到本桩，
            //     本桩仍从栈取回真实返回地址 ⇒ 上下文往返不被"BIOS 地址"毒化。
            // 取代第 18 轮"停机点=调用者上下文"的做法（那会让嵌套 IRQ 覆盖续点所需的 LR）。
            r[13] -= 4;
            bus->Write32(r[13], r[14]);                   // 返回值压入 SVC 栈（保留 HLE 对 LR 的回卷，如 GBA IntrWait）
            r[15] = vectorBase + 0x1E0;
            halted = true; haltEnterCnt++;
            return;
        }
        ExceptionReturn(r[14]);                           // 立刻返回调用者（真机 BIOS 处理完也是用 SPSR 返回）
        if (halt) {
            // 停机点 = 调用者下一条指令（PC/模式/存储体都是调用者的）；
            // 若该指令是 `BX LR`，把停机点前移到 LR 目标（见 AdvanceHaltPointPastBxLr）。
            AdvanceHaltPointPastBxLr();
            halted = true; haltEnterCnt++;
        }
    }

    // 停机点前移：若停机续点是 `BX LR`（Thumb 0x4770 / ARM 0xE12FFF1E），说明续点靠寄存器
    // LR 兜底。停机期间若有中断被取走，异常入口会把 LR 写成"续点+4"的约定值，返回后 `BX LR`
    // 就会跳到野地址（第 18/19 轮实测：ARM7 卡 0x037FDBA8 自环、ARM9 卡 0x02143654 自环）。
    // 处理：等价于"先替调用者执行这条 BX LR"，把停机点直接设为 LR 目标 —— 续点不再依赖 LR。
    inline void AdvanceHaltPointPastBxLr() {
        if (!g_haltSkipBx) return;
        u32 nx = r[15];
        bool isBxLr = Thumb() ? (bus->Read16(nx & ~1u) == 0x4770)
                              : (bus->Read32(nx & ~3u) == 0xE12FFF1Eu);
        if (isBxLr) {
            r[15] = r[14] & ~1u;
            SetFlag(FLAG_T, (r[14] & 1) != 0);
        }
    }

    // 从当前异常模式直接返回（HLE 用）
    void ExceptionReturn(u32 targetPc) {
        u32 spsr = bank_spsr[ModeIdx()];
        int oldi = ModeIdx(), newi = ModeIdxOf(spsr);
        if (oldi != newi) SwapBanks(oldi, newi);
        cpsr = spsr;
        if (targetPc & 1) { cpsr |= FLAG_T; targetPc &= ~1u; }
        r[15] = targetPc;
    }

    // ALU 结果写 PC（ARMv5：bit0 决定目标状态，1=Thumb 0=ARM）
    inline void BranchTo(u32 target) {
        if (target & 1) cpsr |= FLAG_T;
        else            cpsr &= ~FLAG_T;
        r[15] = target & ~1u;
    }
    inline void BranchToKeepState(u32 target) { r[15] = target & ~1u; cpsr &= ~FLAG_T; }

    // 条件判断（32 字节无分支位掩码查找表，NZCV = cpsr >> 28）
    inline bool Cond(u32 cond) const {
        static constexpr u16 kCondLut[16] = {
            0xF0F0u, 0x0F0Fu, 0xCCCCu, 0x3333u,
            0xFF00u, 0x00FFu, 0xAAAAu, 0x5555u,
            0x0C0Cu, 0xF3F3u, 0xAA55u, 0x55AAu,
            0x0A05u, 0xF5FAu, 0xFFFFu, 0x0000u
        };
        return ((kCondLut[cond] >> (cpsr >> 28)) & 1u) != 0;
    }

    // 移位（返回结果，carry 通过引用）
    inline u32 Shift(u32 v, int type, u32 amt, bool& carry) {
        switch (type) {
            case 0: // LSL
                if (amt == 0) return v;
                if (amt < 32) { carry = (v >> (32 - amt)) & 1; return v << amt; }
                if (amt == 32) { carry = v & 1; return 0; }
                carry = false; return 0;
            case 1: // LSR
                if (amt == 0 || amt == 32) { carry = (amt == 32) ? ((v >> 31) & 1) : carry; return 0; }
                if (amt < 32) { carry = (v >> (amt - 1)) & 1; return v >> amt; }
                carry = false; return 0;
            case 2: // ASR
                if (amt == 0 || amt >= 32) { carry = (v >> 31) & 1; s32 sv = (s32)v; return (u32)(sv >> 31); }
                { carry = (v >> (amt - 1)) & 1; s32 sv = (s32)v; return (u32)(sv >> amt); }
            default: // ROR
                if (amt == 0) return v;
                { u32 a = amt & 31; if (a == 0) { carry = (v >> 31) & 1; return v; }
                  carry = (v >> (a - 1)) & 1;
                  return (v >> a) | (v << (32 - a)); }
        }
    }

    // 逻辑运算标志（单次无分支写回 CPSR；FLAG_N == 0x80000000u）
    inline u32 SetNZ(u32 v) {
        cpsr = (cpsr & ~(FLAG_N | FLAG_Z)) | (v & FLAG_N) | (v == 0u ? FLAG_Z : 0u);
        return v;
    }
    // 加法及标志（单次无分支构造 NZCV）
    inline u32 AddWithCarry(u32 a, u32 b, u32 cin, bool setFlags) {
        u64 res = (u64)a + b + cin;
        u32 outv = (u32)res;
        if (setFlags) {
            u32 f = (outv & FLAG_N)
                  | (outv == 0u ? FLAG_Z : 0u)
                  | (((u32)(res >> 32)) << 29)
                  | (((~(a ^ b) & (a ^ outv)) >> 3) & FLAG_V);
            cpsr = (cpsr & ~(FLAG_N | FLAG_Z | FLAG_C | FLAG_V)) | f;
        }
        return outv;
    }
    inline u32 SubWithCarry(u32 a, u32 b, u32 cin, bool setFlags) {
        u64 res = (u64)a - b - (cin ? 0u : 1u);
        u32 outv = (u32)res;
        if (setFlags) {
            u32 f = (outv & FLAG_N)
                  | (outv == 0u ? FLAG_Z : 0u)
                  | ((!(res >> 63)) ? FLAG_C : 0u)
                  | ((((a ^ b) & (a ^ outv)) >> 3) & FLAG_V);
            cpsr = (cpsr & ~(FLAG_N | FLAG_Z | FLAG_C | FLAG_V)) | f;
        }
        return outv;
    }

    inline void ExecARM(u32 op);
    [[gnu::noinline]] void ExecARMSlow(u32 op, u32 pc);
    [[gnu::noinline]] void ExecARMExceptionReturn(u32 res);
    void ExecThumb(u16 op);
};

#include "cpu_arm.inc"
#include "cpu_thumb.inc"

