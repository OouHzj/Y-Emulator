#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 79 轮：GBA 音频导出的**外部**核对器。

判定基准 = `gba/hmds-demo.expect` 里的 `AUDH/AUD` 行（由 tools/gbademo.py 用 Python 现算），
被核对对象 = 模拟器导出的 WAV 文件本身。⇒ 不是"模拟器自己说对"。

用法: python tools/verify_gba_wav.py r78/gba_audio.wav [gba/hmds-demo.expect]
退出码 0 = 平台序列在 WAV 里逐样本对上。
"""
import os
import struct
import sys
import wave


def load_expect(path):
    hold, seq = 0, []
    with open(path, encoding='utf-8') as f:
        for ln in f:
            if ln.startswith('AUDH '):
                hold = int(ln.split()[1])
            elif ln.startswith('AUD '):
                seq.append(int(ln.split()[1]))
    return hold, seq


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    wavPath = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'r78', 'gba_audio.wav')
    expPath = sys.argv[2] if len(sys.argv) > 2 else os.path.join(root, 'gba', 'hmds-demo.expect')
    hold, seq = load_expect(expPath)
    if not hold or not seq:
        print('FAIL 期望表里没有 AUDH/AUD 行 ⇒ 先跑 tools/gbademo.py')
        return 1
    with wave.open(wavPath, 'rb') as w:
        nch, sw, rate, nfr = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        raw = w.readframes(nfr)
    print('WAV %s  %d 声道 / %d 位 / %d Hz / %d 帧' % (wavPath, nch, sw * 8, rate, nfr))
    if nch != 2 or sw != 2 or rate != 32768:
        print('FAIL WAV 格式不是 2 声道 16 位 32768 Hz')
        return 1
    smp = struct.unpack('<%dh' % (nfr * 2), raw)
    need = len(seq) * hold
    if nfr < need:
        print('FAIL 只有 %d 帧，不足 %d 帧' % (nfr, need))
        return 1
    start = -1
    for i in range(0, nfr - need + 1):
        if all(smp[(i + k) * 2] == seq[0] and smp[(i + k) * 2 + 1] == seq[0] for k in range(hold)):
            start = i
            break
    if start < 0:
        print('FAIL 找不到首平台（期望值 %d，保持 %d 样本）' % (seq[0], hold))
        return 1
    bad = []
    for j, want in enumerate(seq):
        for k in range(hold):
            idx = (start + j * hold + k) * 2
            if smp[idx] != want or smp[idx + 1] != want:
                bad.append((j, want, smp[idx], smp[idx + 1]))
                break
    if bad:
        print('FAIL %d 个平台不符，首个: 平台#%d 期望=%d 实测 L=%d R=%d' % (len(bad), bad[0][0], bad[0][1], bad[0][2], bad[0][3]))
        return 1
    print('PASS %d 个平台 × %d 样本 逐样本相符（起点帧 %d；左右声道相同）' % (len(seq), hold, start))
    print('     平台值 = %s' % ', '.join(str(v) for v in seq))
    return 0


if __name__ == '__main__':
    sys.exit(main())
