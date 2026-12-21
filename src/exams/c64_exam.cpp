// ============================================================================
// src/exams/c64_exam.cpp —— R1801: Commodore 64 考卷（MOS 6510 / PLA 银行 / PRG / 存档）
// ============================================================================
#include "common.h"
#include "core/c64.h"
#include "exams/exams_decls.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunC64Exam()
{
    SetConsoleOutputCP(CP_UTF8);
    int pass = 0, fail = 0;
    auto chk = [&](const char* what, long long got, long long want) {
        if (got == want) { pass++; LOGI("  PASS %s = %lld", what, got); }
        else { fail++; LOGE("  FAIL %s 期望=%lld 实测=%lld", what, want, got); }
    };

    C64 c;
    auto runAt = [&](u16 org, const std::vector<u8>& code, int steps) {
        c.hasPrg = false;
        c.Reset();
        for (size_t i = 0; i < code.size(); i++) c.ram[(org + i) & 0xFFFFu] = code[i];
        c.pc = org;
        for (int i = 0; i < steps && !c.halted; i++) c.StepCpu();
    };

    // ---- C1–C6: 6510 片上端口 $00/$01 与 PLA 银行切换 ----
    c.Reset();
    chk("C1 复位后 $01 默认值 = 0x37（LORAM|HIRAM|CHAREN）", (long long)c.Rd8(0x0001), 0x37);
    chk("C2 复位后 PC 取自 KERNAL $FFFC = 0xFCE2", (long long)c.pc, 0xFCE2);
    // C3: 写 $00/$01 不破坏底层 DRAM ram[0]/ram[1]
    c.ram[0] = 0xAA; c.ram[1] = 0x55;
    c.Wr8(0x0000, 0x07);
    c.Wr8(0x0001, 0x05);
    chk("C3 写 $00/$01 不破坏底层 DRAM ram[0..1]",
        (long long)(c.ram[0] == 0xAA && c.ram[1] == 0x55 && c.Rd8(0x0000) == 0x07 && (c.Rd8(0x0001) & 0x07) == 0x05 ? 1 : 0), 1);
    // C4: $00 方向位为输入(0) 时 bit0..2 经上拉电阻读回 1
    c.Wr8(0x0000, 0x00);
    c.Wr8(0x0001, 0x00);
    chk("C4 $00=0 输入态上拉 bit0..2=1 ⇒ $A000 见 BASIC 签名 0xBA",
        (long long)((c.Rd8(0x0001) & 0x07) == 0x07 && c.Rd8(0xA000) == 0xBA ? 1 : 0), 1);
    // C5: 向 BASIC/KERNAL ROM 写入穿透到底层 RAM，切全 RAM ($01=0x30) 可读回
    c.Reset();
    c.Wr8(0xA000, 0x42);
    c.Wr8(0xE000, 0x77);
    const u8 romA = c.Rd8(0xA000);
    const u8 romE = c.Rd8(0xE000);
    c.Wr8(0x0001, 0x30); // LORAM=0, HIRAM=0 => 全 64KB RAM
    chk("C5 ROM 区写入穿透底层 RAM，切全 RAM 读回 0x42/0x77",
        (long long)(romA == 0xBA && romE == 0xEA && c.Rd8(0xA000) == 0x42 && c.Rd8(0xE000) == 0x77 ? 1 : 0), 1);
    // C6: CHAREN=0 (mode=3) 时 $D000 映射清洁室 CHAR ROM，切回 mode=7 见 VIC-II
    c.Wr8(0x0001, 0x33); // LORAM=1, HIRAM=1, CHAREN=0 => CHAR ROM
    const u8 glyphA0 = c.Rd8(0xD008); // 'A' (code=1) 第 0 行 = 0x18
    c.Wr8(0x0001, 0x37); // CHAREN=1 => I/O
    c.Wr8(0xD020, 0x05); // VIC 边框色 = 5
    chk("C6 CHAREN=0 读 CHAR ROM('A'=0x18)，CHAREN=1 见 VIC 寄存器",
        (long long)(glyphA0 == 0x18 && (c.Rd8(0xD020) & 0x0F) == 0x05 ? 1 : 0), 1);

    // ---- C7–C18: MOS 6510 指令集（寻址 / 算术 / BCD / 移位 / BIT / 栈 / 子程序）----
    // C7: 累加循环（ZP / INX / CPX / BNE） 1+2+3+4+5 = 15
    runAt(0x1000, {
        0xA9, 0x00,             // LDA #0
        0xA2, 0x01,             // LDX #1
        0x85, 0x10,             // STA $10
        // loop ($1006):
        0x18,                   // CLC
        0x86, 0x11,             // STX $11
        0x65, 0x11,             // ADC $11
        0xE8,                   // INX
        0xE0, 0x06,             // CPX #6
        0xD0, 0xF7,             // BNE loop (-9)
        0x02                    // JAM
    }, 80);
    chk("C7 6510 循环求 1..5 和 = 15", (long long)c.a, 15);

    // C8: 二进制 ADC 有符号溢出 V=1 (0x7F + 0x01 = 0x80, N=1, V=1, C=0)
    runAt(0x1000, { 0xD8, 0x18, 0xA9, 0x7F, 0x69, 0x01, 0x02 }, 10);
    chk("C8 ADC 0x7F+1 = 0x80 且 N=1/V=1/C=0",
        (long long)(c.a == 0x80 && (c.p & 0xC3) == 0xC0 ? 1 : 0), 1);

    // C9: 二进制 SBC 借位与溢出 (0x80 - 0x01 = 0x7F, N=0, V=1, C=1)
    runAt(0x1000, { 0xD8, 0x38, 0xA9, 0x80, 0xE9, 0x01, 0x02 }, 10);
    chk("C9 SBC 0x80-1 = 0x7F 且 N=0/V=1/C=1",
        (long long)(c.a == 0x7F && (c.p & 0xC3) == 0x41 ? 1 : 0), 1);

    // C10: BCD 模式 ADC ($19 + $27 = $46, C=0) 与 ($99 + $01 = $00, C=1)
    runAt(0x1000, { 0xF8, 0x18, 0xA9, 0x19, 0x69, 0x27, 0x85, 0x20, 0xA9, 0x99, 0x69, 0x01, 0xD8, 0x02 }, 20);
    chk("C10 BCD ADC $19+$27=$46 与 $99+$01=$00/C=1",
        (long long)(c.ram[0x20] == 0x46 && c.a == 0x00 && (c.p & 0x01) == 1 ? 1 : 0), 1);

    // C11: BCD 模式 SBC ($50 - $01 = $49, C=1) 与 ($00 - $01 = $99, C=0)
    runAt(0x1000, { 0xF8, 0x38, 0xA9, 0x50, 0xE9, 0x01, 0x85, 0x21, 0x38, 0xA9, 0x00, 0xE9, 0x01, 0xD8, 0x02 }, 20);
    chk("C11 BCD SBC $50-$01=$49 与 $00-$01=$99/C=0",
        (long long)(c.ram[0x21] == 0x49 && c.a == 0x99 && (c.p & 0x01) == 0 ? 1 : 0), 1);

    // C12: 间接寻址 (zp,X) 与 (zp),Y（含跨页加 1 周期）
    {
        c.hasPrg = false; c.Reset();
        // $0032/$0033 -> $20F0; $0040/$0041 -> $20FF
        c.ram[0x32] = 0xF0; c.ram[0x33] = 0x20;
        c.ram[0x40] = 0xFF; c.ram[0x41] = 0x20;
        c.ram[0x20F0] = 0x3A;
        c.ram[0x2105] = 0xC5; // $20FF + 6 = $2105 (跨页!)
        const u8 prog[] = {
            0xA2, 0x02,       // LDX #2
            0xA1, 0x30,       // LDA ($30,X) -> [$20F0]=0x3A
            0x85, 0x50,       // STA $50
            0xA0, 0x06,       // LDY #6
            0xB1, 0x40,       // LDA ($40),Y -> [$2105]=0xC5 (5+1=6 cycles)
            0x02
        };
        std::memcpy(c.ram + 0x1000, prog, sizeof(prog));
        c.pc = 0x1000;
        c.StepCpu(); c.StepCpu(); c.StepCpu(); c.StepCpu();
        const int cycCross = c.StepCpu(); // LDA ($40),Y 跨页 = 6 周期
        chk("C12 (zp,X) 与 (zp),Y 跨页读取准确且耗时 6 周期",
            (long long)(c.ram[0x50] == 0x3A && c.a == 0xC5 && cycCross == 6 ? 1 : 0), 1);
    }

    // C13: 移位与循环移位 ASL/LSR/ROL/ROR (A 与内存)
    runAt(0x1000, {
        0x18,             // CLC
        0xA9, 0x81,       // LDA #$81
        0x0A,             // ASL A -> 0x02, C=1
        0x2A,             // ROL A -> 0x05, C=0
        0x85, 0x60,       // STA $60 (=0x05)
        0x46, 0x60,       // LSR $60 -> 0x02, C=1
        0x66, 0x60,       // ROR $60 -> 0x81, C=0
        0x02
    }, 20);
    chk("C13 ASL/ROL/LSR/ROR 链结果 = 0x81 且 C=0",
        (long long)(c.ram[0x60] == 0x81 && (c.p & 0x01) == 0 ? 1 : 0), 1);

    // C14: BIT 测试 N/V 来自内存 bit7/6，Z 来自 (A & mem)==0
    {
        c.hasPrg = false; c.Reset();
        c.ram[0x70] = 0xC0; // bit7=1, bit6=1
        const u8 prog[] = { 0xA9, 0x0F, 0x24, 0x70, 0x02 }; // A & 0xC0 == 0 => Z=1, N=1, V=1
        std::memcpy(c.ram + 0x1000, prog, sizeof(prog));
        c.pc = 0x1000;
        for (int i = 0; i < 5 && !c.halted; i++) c.StepCpu();
        chk("C14 BIT 置 N=1/V=1/Z=1", (long long)((c.p & 0xC2) == 0xC2 ? 1 : 0), 1);
    }

    // C15: PHP/PLP 遵守 B/U 位规则（PHP 压栈带 0x30，PLP 弹出清除 B 保留 U）
    runAt(0x1000, { 0x38, 0x08, 0x68, 0x85, 0x71, 0xA9, 0xFF, 0x48, 0x28, 0x02 }, 20);
    chk("C15 PHP 压栈含 B|U(0x30) 且 PLP 清 B 保 U",
        (long long)((c.ram[0x71] & 0x31) == 0x31 && (c.p & 0x30) == 0x20 ? 1 : 0), 1);

    // C16: JSR / RTS 嵌套调用与栈平衡
    {
        c.hasPrg = false; c.Reset();
        // $1000: JSR $1010; ADC #$05; JAM
        // $1010: LDA #$20; CLC; RTS
        const u8 mainCode[] = { 0x20, 0x10, 0x10, 0x69, 0x05, 0x02 };
        const u8 subCode[]  = { 0xA9, 0x20, 0x18, 0x60 };
        std::memcpy(c.ram + 0x1000, mainCode, sizeof(mainCode));
        std::memcpy(c.ram + 0x1010, subCode, sizeof(subCode));
        c.pc = 0x1000;
        const u8 sp0 = c.sp;
        for (int i = 0; i < 20 && !c.halted; i++) c.StepCpu();
        chk("C16 JSR/RTS 返回准确且栈指针复原 (A=0x25)",
            (long long)(c.a == 0x25 && c.sp == sp0 ? 1 : 0), 1);
    }

    // C17: INC/DEC 内存（ZP/ABS）更新 N/Z
    {
        c.hasPrg = false; c.Reset();
        c.ram[0x80] = 0xFF; c.ram[0x2000] = 0x01;
        const u8 prog[] = { 0xE6, 0x80, 0xCE, 0x00, 0x20, 0x02 };
        std::memcpy(c.ram + 0x1000, prog, sizeof(prog));
        c.pc = 0x1000;
        for (int i = 0; i < 10 && !c.halted; i++) c.StepCpu();
        chk("C17 INC $80(FF->00) 与 DEC $2000(01->00) 置 Z=1",
            (long long)(c.ram[0x80] == 0 && c.ram[0x2000] == 0 && (c.p & 0x02) != 0 ? 1 : 0), 1);
    }

    // C18: ORA / AND / EOR 组合逻辑
    runAt(0x1000, { 0xA9, 0xF0, 0x09, 0x0A, 0x29, 0x3F, 0x49, 0xFF, 0x02 }, 20);
    // (0xF0 | 0x0A)=0xFA; (0xFA & 0x3F)=0x3A; (0x3A ^ 0xFF)=0xC5
    chk("C18 ORA/AND/EOR 结果 = 0xC5", (long long)c.a, 0xC5);

    // ---- C19–C22: NMOS 硬件边界（JMP 间接页回绕 / BRK / IRQ / NMI）----
    // C19: NMOS 6502/6510 JMP ($10FF) 页内回绕——高字节从 $1000 取而非 $1100！
    {
        c.hasPrg = false; c.Reset();
        c.ram[0x10FF] = 0x34;
        c.ram[0x1000] = 0x12; // 正确的 NMOS 页回绕目标 = $1234
        c.ram[0x1100] = 0x99; // 若未回绕会错跳 $9934
        const u8 prog[] = { 0x6C, 0xFF, 0x10 }; // JMP ($10FF)
        std::memcpy(c.ram + 0x2000, prog, sizeof(prog));
        c.pc = 0x2000;
        c.StepCpu();
        chk("C19 NMOS JMP ($10FF) 页内回绕至 0x1234（非 0x9934）", (long long)c.pc, 0x1234);
    }

    // C20: BRK 压入 PC+2 与 P|0x30，并经全 RAM 向量 $FFFE 跳转
    {
        c.hasPrg = false; c.Reset();
        c.Wr8(0x0001, 0x30); // 全 RAM 方便自定义硬件向量
        c.ram[0xFFFE] = 0x00; c.ram[0xFFFF] = 0x30; // IRQ/BRK -> $3000
        c.ram[0x1000] = 0x00; c.ram[0x1001] = 0x99; // BRK #$99
        c.pc = 0x1000;
        c.p = 0x20; // I=0
        c.StepCpu();
        const u8 pushedP  = c.ram[0x0100 + (u8)(c.sp + 1)];
        const u16 pushedPc = (u16)(c.ram[0x0100 + (u8)(c.sp + 2)] | ((u16)c.ram[0x0100 + (u8)(c.sp + 3)] << 8));
        chk("C20 BRK 跳 $3000、压栈 PC+2($1002)、B=1 且置 I=1",
            (long long)(c.pc == 0x3000 && pushedPc == 0x1002 && (pushedP & 0x30) == 0x30 && (c.p & 0x04) != 0 ? 1 : 0), 1);
    }

    // C21: IRQ 在 SEI 时屏蔽、CLI 后立即响应并 RTI 复原
    {
        c.hasPrg = false; c.Reset();
        c.Wr8(0x0001, 0x30);
        c.ram[0xFFFE] = 0x00; c.ram[0xFFFF] = 0x32;
        // 主程序: SEI; NOP; CLI; NOP; JAM
        const u8 mainCode[] = { 0x78, 0xEA, 0x58, 0xEA, 0x02 };
        // ISR @ $3200: INC $90; RTI
        const u8 isr[] = { 0xE6, 0x90, 0x40 };
        std::memcpy(c.ram + 0x1000, mainCode, sizeof(mainCode));
        std::memcpy(c.ram + 0x3200, isr, sizeof(isr));
        c.pc = 0x1000;
        c.SetIrqLine(true);
        c.StepCpu(); // SEI
        c.StepCpu(); // NOP (I=1 不响应)
        const u8 beforeCli = c.ram[0x90];
        c.StepCpu(); // CLI (I->0)
        c.StepCpu(); // 响应 IRQ 进 $3200
        c.StepCpu(); // INC $90
        c.SetIrqLine(false);
        c.StepCpu(); // RTI 回到主程序
        chk("C21 IRQ 受 SEI 屏蔽、CLI 后响应并经 RTI 返回",
            (long long)(beforeCli == 0 && c.ram[0x90] == 1 && c.pc == 0x1003 ? 1 : 0), 1);
    }

    // C22: NMI 边沿触发不可屏蔽（即便 I=1 仍响应，电平保持不重复触发）
    {
        c.hasPrg = false; c.Reset();
        c.Wr8(0x0001, 0x30);
        c.ram[0xFFFA] = 0x00; c.ram[0xFFFB] = 0x34;
        const u8 mainCode[] = { 0x78, 0xEA, 0xEA, 0x02 };
        const u8 nmiIsr[]   = { 0xE6, 0x91, 0x40 };
        std::memcpy(c.ram + 0x1000, mainCode, sizeof(mainCode));
        std::memcpy(c.ram + 0x3400, nmiIsr, sizeof(nmiIsr));
        c.pc = 0x1000;
        c.StepCpu(); // SEI (I=1)
        c.TriggerNmi(true);
        for (int i = 0; i < 6 && !c.halted; i++) c.StepCpu();
        chk("C22 NMI 边沿突破 SEI 仅触发 1 次", (long long)c.ram[0x91], 1);
    }

    // ---- C23–C26: Color RAM 4 位、I/O 镜像与清洁室 KERNAL 间接向量 ----
    c.Reset();
    c.Wr8(0xD800, 0x3A);
    chk("C23 Color RAM 仅存低 4 位且高 4 位读回 0xF0 (0xFA)", (long long)c.Rd8(0xD800), 0xFA);

    c.Wr8(0xD021, 0x03);
    chk("C24 VIC-II 每 64 字节镜像（$D021 == $D061）", (long long)(c.Rd8(0xD061) & 0x0F), 0x03);

    c.Wr8(0xDC04, 0x34); c.Wr8(0xDC05, 0x12);
    chk("C25 CIA #1 每 16 字节镜像（$DC14/$DC15 读回 Timer A=0x1234）",
        (long long)((c.Rd8(0xDC14) | (c.Rd8(0xDC15) << 8))), 0x1234);

    // C26: 清洁室 KERNAL IRQ 跳板（$FFFE -> $FF48 -> JMP ($0314) -> $EA31）可走通自定义 $0314 回调
    {
        c.hasPrg = false; c.Reset();
        // 自定义 IRQ 回调放 $1800: INC $92; JMP $EA31
        const u8 cb[] = { 0xE6, 0x92, 0x4C, 0x31, 0xEA };
        std::memcpy(c.ram + 0x1800, cb, sizeof(cb));
        c.ram[0x0314] = 0x00; c.ram[0x0315] = 0x18;
        c.ram[0x1000] = 0x58; c.ram[0x1001] = 0xEA; c.ram[0x1002] = 0x02;
        c.pc = 0x1000;
        c.StepCpu(); // CLI
        c.SetIrqLine(true);
        for (int i = 0; i < 25 && !c.halted; i++) {
            c.StepCpu();
            if (c.ram[0x92] == 1) c.SetIrqLine(false);
        }
        chk("C26 清洁室 KERNAL 跳板经 $0314 执行用户回调并返回",
            (long long)(c.ram[0x92] == 1 && c.halted ? 1 : 0), 1);
    }

    // ---- C27–C30: PRG 装载器与确定性即时存档 ----
    // C27: 原始机器码 PRG（装载到 $C000）
    {
        const u8 prg[] = { 0x00, 0xC0, 0xA9, 0x5A, 0x8D, 0x00, 0x04, 0x02 }; // LDA #$5A; STA $0400; JAM
        std::string err;
        const bool ok = c.LoadPRGBytes(prg, sizeof(prg), err);
        for (int i = 0; i < 10 && !c.halted; i++) c.StepCpu();
        chk("C27 原始 PRG 装入 $C000 并执行写屏 $0400=0x5A",
            (long long)(ok && c.prgLoadAddr == 0xC000 && c.ram[0x0400] == 0x5A ? 1 : 0), 1);
    }

    // C28: 标准 $0801 BASIC stub 含 SYS 2064 ($0810) 自动识别入口并执行
    {
        std::vector<u8> prg = {
            0x01, 0x08,                         // 装载地址 $0801
            0x0C, 0x08, 0x0A, 0x00,             // next=$080C, line 10
            0x9E, '2', '0', '6', '4', 0x00,     // SYS 2064
            0x00, 0x00,                         // BASIC 结束
            0xEA, 0xEA, 0xEA,                   // 填充到 $0810 (偏移 15 -> 0x0801+15=0x0810)
            0xA9, 0x7E, 0x85, 0x95, 0x02        // $0810: LDA #$7E; STA $95; JAM
        };
        std::string err;
        const bool ok = c.LoadPRGBytes(prg.data(), prg.size(), err);
        for (int i = 0; i < 10 && !c.halted; i++) c.StepCpu();
        chk("C28 $0801 BASIC SYS 2064 自动跳转 $0810 并写入 $95=0x7E",
            (long long)(ok && c.prgEntryPc == 0x0810 && c.ram[0x95] == 0x7E ? 1 : 0), 1);
    }

    // C29: 截断/空 PRG 明确拒绝
    {
        const u8 bad[2] = { 0x01, 0x08 };
        std::string err;
        const bool rej = !c.LoadPRGBytes(bad, sizeof(bad), err) && !err.empty();
        chk("C29 截断 PRG 被拒并返回原因", (long long)(rej ? 1 : 0), 1);
    }

    // C30: SaveState / LoadState 确定性往返（逐字节一致 + 状态完全恢复）
    {
        c.hasPrg = false; c.Reset();
        c.a = 0x33; c.x = 0x44; c.y = 0x55; c.pc = 0x1234;
        c.Wr8(0x0001, 0x35);
        c.Wr8(0xD805, 0x09);
        c.ram[0x2345] = 0xAB;
        std::vector<u8> s1, s2;
        const bool ok1 = c.SaveState(s1);
        c.Reset();
        const bool ok2 = c.LoadState(s1);
        const bool ok3 = c.SaveState(s2);
        const bool same = ok1 && ok2 && ok3 && (s1 == s2) &&
                          c.a == 0x33 && c.x == 0x44 && c.y == 0x55 && c.pc == 0x1234 &&
                          c.cpuPort == 0x35 && c.colorRam[5] == 0x09 && c.ram[0x2345] == 0xAB;
        std::vector<u8> corrupt = { 'B', 'A', 'D' };
        chk("C30 SaveState/LoadState 逐字节一致且拒绝坏档", (long long)(same && !c.LoadState(corrupt) ? 1 : 0), 1);
    }

    LOGI("C64 考卷结论: PASS %d / FAIL %d", pass, fail);
    printf("C64 考卷: PASS %d / FAIL %d\n", pass, fail);
    return fail == 0 ? 0 : 1;
}
