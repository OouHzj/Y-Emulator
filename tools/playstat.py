#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""playstat.py —— 截图客观量化（判"这一屏到底画没画出东西"）。

为什么需要它：第 124 轮发现只看整帧哈希会误判——SFC 与 PCE 的哈希完全相同
（8B0035AFE0878383），其实是两个核都画了一张**全黑图**。所以判画面必须看像素统计。

口径（本项目统一，勿自行改）：
  · 非黑像素 = max(R,G,B) >= 8 的像素（阈值 8 是为了滤掉极暗但非零的噪点）
  · 纯黑像素 = max(R,G,B) <  8
  · 另报"非背景色像素"：取出现次数最多的颜色为背景色，统计与之不同的像素比例
    （有些核的背景是深蓝/深灰，纯按"黑"判会误伤）

用法:
  python tools/playstat.py shots/a.bmp [shots/b.bmp ...]
  python tools/playstat.py --json shots/a.bmp      # 机器可读，便于闸门断言
"""
import struct
import sys
import json


def load_bmp(path):
    """返回 (W, H, rows)；rows[0] = 图像最上面一行，每行是 [(r,g,b), ...]。
    BMP 头高度为正 ⇒ 数据行自下而上，这里统一翻正（教训见 shot2png.py 第 40 轮）。"""
    d = open(path, 'rb').read()
    if d[:2] != b'BM':
        raise ValueError('%s 不是 BMP' % path)
    off = struct.unpack_from('<I', d, 10)[0]
    W = struct.unpack_from('<i', d, 18)[0]
    Hraw = struct.unpack_from('<i', d, 22)[0]
    bpp = struct.unpack_from('<H', d, 28)[0]
    if bpp not in (24, 32):
        raise ValueError('%s: 仅支持 24/32bpp，实际 %d' % (path, bpp))
    H = abs(Hraw)
    bottom_up = Hraw > 0
    bypp = bpp // 8
    rowsz = (W * bypp + 3) // 4 * 4
    rows = []
    for r in range(H):
        src = (H - 1 - r) if bottom_up else r
        base = off + src * rowsz
        row = []
        for x in range(W):
            p = base + x * bypp
            row.append((d[p + 2], d[p + 1], d[p]))
        rows.append(row)
    return W, H, rows


def stats(path, thresh=8):
    W, H, rows = load_bmp(path)
    total = W * H
    nonblack = 0
    counts = {}
    sumr = sumg = sumb = 0
    for row in rows:
        for (r, g, b) in row:
            mx = r if r > g else g
            if b > mx:
                mx = b
            if mx >= thresh:
                nonblack += 1
            key = (r, g, b)
            counts[key] = counts.get(key, 0) + 1
            sumr += r
            sumg += g
            sumb += b
    # 背景色 = 出现最多的颜色
    bg, bg_n = None, -1
    for c, n in counts.items():
        if n > bg_n:
            bg, bg_n = c, n
    notbg = total - bg_n
    top = sorted(counts.items(), key=lambda kv: -kv[1])[:8]
    return {
        'file': path,
        'w': W, 'h': H, 'total': total,
        'nonblack': nonblack,
        'nonblack_pct': round(100.0 * nonblack / total, 2),
        'notbg_pct': round(100.0 * notbg / total, 2),
        'bg': '#%02X%02X%02X' % bg,
        'bg_pct': round(100.0 * bg_n / total, 2),
        'colors': len(counts),
        'mean': (sumr // total, sumg // total, sumb // total),
        'top': [('#%02X%02X%02X' % c, round(100.0 * n / total, 2)) for c, n in top],
    }


def main(argv):
    as_json = '--json' in argv
    files = [a for a in argv if not a.startswith('--')]
    if not files:
        print(__doc__)
        return 2
    out = [stats(f) for f in files]
    if as_json:
        print(json.dumps(out, ensure_ascii=False, indent=1))
        return 0
    for s in out:
        print('%s  %dx%d' % (s['file'], s['w'], s['h']))
        print('  非黑 %.2f%%   非背景色 %.2f%%   颜色数 %d   背景 %s(%.2f%%)   均值 RGB%s'
              % (s['nonblack_pct'], s['notbg_pct'], s['colors'], s['bg'], s['bg_pct'], s['mean']))
        print('  前 %d 色: %s' % (len(s['top']), ' '.join('%s %.1f%%' % t for t in s['top'])))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
