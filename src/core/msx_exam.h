#pragma once
// R1142: MSX1 考卷与样例
int RunMsxExam();
int RunMsxSample();
// R1149: 载入真实 ROM 跑几帧，验证 读文件→Z80→VDP 全链
int RunMsxRomTest(const char* path);
// R1157: 一屏状态摘要
int RunMsxStatus();
// R1172: 长跑 + 画面哈希稳定性
int RunMsxSoak(const char* path, int frames);
// R1368: VDP 中断（IE0）
int RunMsxIrqExam();
// R1174: 存档文件往返
int RunMsxRoundTrip(const char* rom, const char* file, int frames);
