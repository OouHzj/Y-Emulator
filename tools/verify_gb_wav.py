#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 85 轮：GB APU **波形通道** 的外部核对器（判定基准 = 落盘 WAV，由另一进程读）。

夹具 T26（tools/gbtest.py）：波形 RAM 全 0xF0（nibble 序列 F,0 交替）、NR32=100%、freq=0x700、
NR51=FF/NR50=77 ⇒ 混音里只有 ch3：
  模型样本值 = (nibble - 8) * 2048 / 15 * 7/8   ← 7/8 = NR50 主音量（夹具写 0x77）
  nibble 每 (2048-0x700)*2/64 = 8 个输出样本换一个，序列 F,0,F,0,...
用法: python tools/verify_gb_wav.py [r85/gb_wave.wav] [对拍样本数=256]
退出码 0 = 全部对上。
"""
import sys
import wave

Amp = 2048
Vol7of8 = 7.0 / 8.0


def model(i):
    nib = 0xF if (i // 8) % 2 == 0 else 0x0
    return round((nib - 8) * Amp / 15 * Vol7of8)


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'r85/gb_wave.wav'
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 256
    w = wave.open(path, 'rb')
    ch, width, rate, frames = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
    if ch != 2 or width != 2:
        print('FAIL 格式：ch=%d width=%d（需 2ch/16bit）' % (ch, width))
        return 1
    raw = w.readframes(frames)
    w.close()
    left = [int.from_bytes(raw[k * 4:k * 4 + 2], 'little', signed=True) for k in range(frames)]
    print('文件 %s：%d 帧 @%dHz' % (path, frames, rate))
    # 找对拍起点：F 平台后紧跟 0 平台的模式；并在 ±8 样本内选**逐点最齐**的相位
    # （触发重置与 64T 产样栅格的边沿语义未取证 ⇒ 允许半平台内的相位滑动，只验频率/幅度/序列）
    cand = [i for i in range(max(0, frames - n))
            if abs(left[i] - 836) <= 2 and abs(left[i + 8] - (-956)) <= 2]
    if not cand:
        print('FAIL 找不到 F/0 交替模式（峰值=%d）' % (max(map(abs, left)) if left else 0))
        return 1
    start, best = -1, 1 << 30
    for i in cand[:64]:
        err = sum(abs(left[i + k] - model(k)) for k in range(32))
        if err < best:
            best, start = err, i
    print('对拍起点 %d（候选 %d 个，相位误差和=%d）' % (start, len(cand), best))
    bad = 0
    for k in range(n):
        if start + k >= frames:
            break
        m = model(k)
        if abs(left[start + k] - m) > 2:
            if bad < 4:
                print('FAIL 样本 %d：实测=%d 模型=%d' % (k, left[start + k], m))
            bad += 1
    if bad == 0:
        print('PASS %d 样本逐点对上（起点 %d；F/0 交替、每 8 样本换 nibble、7/8 主音量）' % (n, start))
        return 0
    print('FAIL %d 处不符' % bad)
    return 1


if __name__ == '__main__':
    sys.exit(main())
