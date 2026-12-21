#pragma once
// R1113: 由**客机程序**通过 SPU 寄存器启动声部，渲染后导出 WAV。
//   返回：0 = 成功；2 = 失败（文件头/静音/无声部/RAM 未写入）
int RunPsxWavExport();

// R1114: 导出 demo 的 20 帧音频，并用哈希自证（返回 0=一致）
int RunPsxDemoWav();
