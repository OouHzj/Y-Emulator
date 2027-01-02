// ============================================================================
// opm_wrap.h —— ★ R583：Nuked-OPM（opm.c/opm.h，LGPL）的 C++ 包装
// 接口：Init(ic=1) 复位；Write(port,data) 经 Z80 总线；Clock() 推一个芯片时钟并
// 返回当前 DAC 输出（int16）。OPM 时钟 = 3.579545MHz（与 Z80 同源）。
// ============================================================================
#pragma once
#include "opm.h"

class OpmWrap {
public:
    opm_t chip = {};
    int32_t lastMixL = 0;            // ★ R583：内部混合累加器快照（考卷用）
    int32_t maxAbsMix = 0;           // 全帧最大 |mix|
    bool written = false;            // 无寄存器写入时 OPM 输出恒 0，避免空跑 59,659 次门级时钟
    void Init() { OPM_Reset(&chip, opm_flags_none); lastMixL = 0; maxAbsMix = 0; written = false; konDbg[0] = konDbg[1] = konDbg[2] = konDbg[3] = 0; }
    void Write(uint32_t port, uint8_t data) {
        written = true;
        OPM_Write(&chip, port, data);
        // ★ R583 订正（深化）：真实芯片写经 32 时钟 busy 窗口 + DoRegWrite 相位提交——
        //   集中跑的 OpmStep 与 Z80 写时序错位。同步提交 + **等相位**：slot 写需
        //   (reg_address & 0x1f) == cycles 相位命中（TL 撞对、MUL/AR 没撞对——探针实证）。
        //   最长等 32 时钟必命中。
        if (port & 1) {
            // 数据写：等 cycles == reg_address & 0x1f（slot 相位）
            for (int i = 0; i < 34 && (chip.cycles & 31) != (chip.reg_address & 0x1f); i++)
                OPM_Clock(&chip, nullptr, nullptr, nullptr, nullptr);
            OPM_Clock(&chip, nullptr, nullptr, nullptr, nullptr);
            OPM_Clock(&chip, nullptr, nullptr, nullptr, nullptr);
        } else {
            OPM_Clock(&chip, nullptr, nullptr, nullptr, nullptr);
            OPM_Clock(&chip, nullptr, nullptr, nullptr, nullptr);
        }
    }
    uint8_t Read(uint32_t port) { return OPM_Read(&chip, port); }
    uint8_t ReadIRQ() { return OPM_ReadIRQ(&chip); }
    // 推一个 3.579545MHz 时钟；返回当前 DAC 输出（int16）
    int16_t Clock() {
        int32_t out[2] = { 0, 0 };
        uint8_t sh1 = 0, sh2 = 0, so = 0;
        OPM_Clock(&chip, out, &sh1, &sh2, &so);
        if (chip.kon[0]) konDbg[0] = 1;
        if (chip.kon[8]) konDbg[1] = 1;
        if (chip.kon[16]) konDbg[2] = 1;
        if (chip.kon[24]) konDbg[3] = 1;
        lastMixL = chip.mix[0];
        int32_t a = lastMixL < 0 ? -lastMixL : lastMixL;
        if (a > maxAbsMix) maxAbsMix = a;
        return (int16_t)(out[0] + out[1]);
    }
    int konDbg[4] = { 0 };           // ★ R583 诊断：kon[0/8/16/24] 曾置 1 的记录
};
