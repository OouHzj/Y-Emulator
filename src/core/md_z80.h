// ============================================================================
// md_z80.h —— ★ 第 95 轮：MD 副 CPU **Z80 自研解释器**（轻量、表驱动 switch）
//
// 范围（MD 音驱常用指令全集 + 考卷覆盖）：
//   主操作码 0x00-0xFF 全族（LD/ALU/旋转/跳转/调用/栈/交换/DJNZ/IN/OUT/HALT/DI/EI）
//   CB 前缀：旋转/移位/BIT/RES/SET 全 256
//   ED 前缀：块传送/块比较/16 位 LD/IN(r),C/OUT(C),r/NEG/RETI/RETN/ADC,SBC HL
//   DD/FD 前缀：IX/IY 的 LD/ADD/INC/DEC/(I?+d) 存取与 ALU（含 (IX+d),n）
// 不实现：IM 2 向量表细节（按 IM1 固定 0x38 中断）、未文档化 F 位精确性（X/Y 位按常规置位）
// ============================================================================
#pragma once
#include "../common.h"

struct Z80 {
    // 主寄存器（拆字节存放，交换/半寄存器访问直截）
    u8 a = 0, f = 0, b = 0, c = 0, d = 0, e = 0, h = 0, l = 0;
    u8 a_ = 0, f_ = 0, b_ = 0, c_ = 0, d_ = 0, e_ = 0, h_ = 0, l_ = 0;
    u16 ix = 0, iy = 0, sp = 0, pc = 0;
    bool iff1 = false, iff2 = false, halted = false;
    int  im = 0;
    u8   i = 0;                      // R1194: 中断向量基址（IM 2）
    u8   r = 0;                      // R1194: 刷新寄存器（bit7 保持）
    u8   im2Vector = 0xFF;           // R1195: IM2 中断数据总线值（外设提供；ZX 上 ULA 常见 0xFF）
    u8   im0Bus = 0xFF;              // R1199: IM0 总线上的指令字节（ZX 上 ULA 常见 0xFF = RST 38h）
    int  im0Fallback = 0;            // R1199: 总线值不是 RST 时按 0x38 处理的次数
    u64  cyc = 0;                    // 累计 T 周期
    u64  instrCount = 0;

    // 记忆接口（md.cpp 注入）
    u8  (*Rd)(void* ctx, u16 a) = nullptr;
    void (*Wr)(void* ctx, u16 a, u8 v) = nullptr;
    // R1205: 16 位端口回调（可选）。设置后用完整地址；未设置则退回下面的 8 位路径
    u8  (*In16)(void* ctx, u16 addr) = nullptr;
    void (*Out16)(void* ctx, u16 addr, u8 v) = nullptr;
    u8  (*In)(void* ctx, u8 port) = nullptr;
    void (*Out)(void* ctx, u8 port, u8 v) = nullptr;
    void* ctx = nullptr;

    void Reset();
    // 执行到累计周期 >= target；返回实际消耗
    u64  Run(u64 targetCycles);
    void Interrupt();                // 可屏蔽中断（IM0/1 → RST 38h 语义）

    // R1205: 端口访问统一入口 —— 有 16 位回调用 16 位，否则退回低 8 位
    u8 PortIn(u16 addr)
    {
        if (In16) return In16(ctx, addr);
        return In ? In(ctx, (u8)(addr & 0xFF)) : 0xFF;
    }
    void PortOut(u16 addr, u8 v)
    {
        if (Out16) { Out16(ctx, addr, v); return; }
        if (Out) Out(ctx, (u8)(addr & 0xFF), v);
    }

    // ---- 内部助手（md_z80.cpp 内联）----
    u16 AF() const { return (u16)((a << 8) | f); }
    u16 BC() const { return (u16)((b << 8) | c); }
    u16 DE() const { return (u16)((d << 8) | e); }
    u16 HL() const { return (u16)((h << 8) | l); }
    void SetAF(u16 v) { a = (u8)(v >> 8); f = (u8)v; }
    void SetBC(u16 v) { b = (u8)(v >> 8); c = (u8)v; }
    void SetDE(u16 v) { d = (u8)(v >> 8); e = (u8)v; }
    void SetHL(u16 v) { h = (u8)(v >> 8); l = (u8)v; }
};

// 标志位
enum ZF { ZF_C = 0x01, ZF_N = 0x02, ZF_PV = 0x04, ZF_X = 0x08, ZF_H = 0x10, ZF_Y = 0x20, ZF_Z = 0x40, ZF_S = 0x80 };
