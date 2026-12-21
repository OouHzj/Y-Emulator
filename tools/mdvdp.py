#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mdvdp.py —— 第 95 轮：MD VDP 渲染考卷的**独立像素期望模型**。

协议：
  场景由 C++ 侧考卷装载器直接注入（--md-vdp-exam 内置，见 main.cpp RunMdVdpExam）：
    寄存器/CRAM/字符区瓦片/平面 A·B·窗口名称表/精灵表 全部在 C++ 写死；
    渲染一帧（224 行）后按本脚本输出的 VP 行校验 fbMd[y*320+x]。
  本脚本只产期望表：--expect → gba/hmds-md-vdp.expect（VP <x> <y> 0x<565>）。
  ★ model() 是独立实现（按 Sega 手册语义现算），不抄 md_vdp.cpp 渲染器——两侧不一致即打红。

场景设计（每项针对一个 VDP 特性，取错必红）：
  V1 背景/字符解码：平面 A 4bpp 纯色块三色 + CRAM → 钉位平面解码与调色板
  V2 名称表调色板位：pal2（B 平面紫）→ 钉 bit13-14
  V3 优先级：B 高优先 tile 盖 A 低优先 → 钉 bit15 双档
  V4 滚动：A 平面 hscr=8 → 图案右移 8px（A_color 按 (x+8)//8 取列）
  V5 窗口：winRight=64 起窗口平面（奇瓦片列青、偶列透明→露背景白）→ 钉窗口分界与替换语义
  V6 精灵：8x8 pal1 高优先 @ (48,100) → 钉精灵层与优先
  V7 精灵翻转：同图案水平翻转 @ (80,100)（左 4 列实 → 翻转后右 4 列实）
  V8 背景色：CRAM[0] 白，窗口/B 透明处露背景

MD VDP 关键规格（本考卷实际钉住的部分）：
  · CRAM = 9 位 RRRGGGBBB（MdCram565 扩位到 RGB565）
  · 名称表条目：bit0-10=瓦片号、bit11=H 翻转、bit12=V 翻转、bit13-14=调色板、bit15=优先级
    ★ e=0 不是"空"——就是 tile0！场景里"透明条目"必须指向全零透明瓦片（tile5）
  · 精灵属性 8 字节：Y(word0,s16, 屏幕=Y-128) / X(word1 低字节) + 链(word1 高字节) /
    word2 = tile(bit0-10)+HF(bit11)+VF(bit12)+pal(bit13-14)+prio(bit15)
    ★ 尺寸位与 HF 在 word2 的 bit8-11 区间冲突（真机双档尺寸待权威手册复核，登记 R96）：
      本核心权宜 = 宽 bit10、高 bit8（8/16 两档），HF/VF 用 bit11/12
  · 窗口替换语义：窗口区不画平面 A（透明处只透 B/背景），B 有自己的 H 滚动项（hsram[4]）
"""
import sys

EXPECT = {}
VP = []          # (x, y, 565)

W, H = 320, 224

def c565(c555):
    """CRAM 9 位（真实位序 0000 BBB0 GGG0 RRR0：bit0-2=R、bit4-6=G、bit8-10=B）→ RGB565。
    ★ 第 102 轮订正：与 md_vdp.cpp MdCram565 同式（旧版 R/B 颠倒系 R95 误判）。"""
    r = c555 & 7; g = (c555 >> 4) & 7; b = (c555 >> 8) & 7
    r5 = (r << 2) | (r >> 1)
    g6 = (g << 3) | (g << 2) | (g << 1) | (g >> 1)
    b5 = (b << 2) | (b >> 1)
    return (r5 << 11) | (g6 << 5) | b5

def want(tag, v): EXPECT[tag] = v & 0xFFFFFFFF

# ---- 独立像素模型：直接建模最终画面（每格 8x8 瓦片的网格）----
# 画面布局（H40）：
#   全屏 = 平面 A 图案（pal0 三色横条，hscr=8）
#   x>=64 = 窗口平面（pal3 竖纹）
#   B 平面只在 y<32 画（pal1/2/3 各一瓦片 + 优先级测试）
#   精灵两只在 y=100
# 由于 68K 手写编码较繁，本生成器只做「期望表」：场景由 C++ 侧考卷装载器直接注入
# （--md-vdp-exam 内置，见 main.cpp RunMdVdpExam），场景字段与本脚本 model() 一一对应。
def model():
    """独立像素模型：按场景规则算 (x,y) 期望 565（与 main.cpp RunMdVdpExam 注入场景逐字段对照）。"""
    CRAM = [0x000] * 64
    CRAM[0] = 0x7FF       # 背景白（真实位序 bit0-10 全 1）
    CRAM[1] = 0x007; CRAM[2] = 0x070; CRAM[3] = 0x700   # pal0 红/绿/蓝（★R102 订正位序）
    CRAM[16 + 1] = 0x077  # pal1 黄（精灵；与 C++ 场景同值）
    CRAM[32 + 1] = 0x707  # pal2 紫（B 平面）
    CRAM[48 + 1] = 0x770  # pal3 青（窗口）

    def A_color(x, y):
        """平面 A：名称表 4 列周期 tile0/1/2/0（纯色块），hscr=8 ⇒ 源列 = (x+8)//8。"""
        tx = ((x + 8) // 8) % 4
        r = 0 if tx == 3 else tx                 # 周期 0,1,2,0
        return CRAM[r + 1]

    def px(x, y):
        # 1) 精灵（高优先）：黄 8x8 @ (48,100)；@ (80,100) 水平翻转——tile 图案「左 4 列实」
        #    翻转后 ⇒ 屏幕上**右 4 列实、左 4 列透明**（透明处落 A 平面）
        #    ★ 第 98 轮：16x16 @ (200,60)（word3 尺寸位考卷用例）
        if 200 <= x < 216 and 60 <= y < 76: return CRAM[16 + 1]
        if 48 <= x < 56 and 100 <= y < 108: return CRAM[16 + 1]
        if 80 <= x < 88 and 100 <= y < 108:
            if (x - 80) >= 4: return CRAM[16 + 1]
            # 左半透明 → 落窗口区（x>=64，偶列 ⇒ 背景白）
        # 2) 窗口（x>=64）：奇瓦片列青；**偶列透明 ⇒ 露背景白**——窗口区平面 A 整个被替换
        #    （MD 语义：窗口不是"叠在 A 上"而是"替换 A 的取图源"，透明处只透 B/背景）
        if x >= 64:
            if ((x // 8) & 1): return CRAM[48 + 1]
            return CRAM[0]
        # 3) B 平面高优先（y<32 且 16<=x<48，紫 tile3+pal2+高优先）——B 高优先 > A 低优先
        if y < 32 and 16 <= x < 48: return CRAM[32 + 1]
        # 4) A 平面（低优先纯色块）
        return A_color(x, y)

    for (x, y) in ((10, 10), (2, 2), (40, 40), (100, 100), (200, 50),
                   (49, 104), (82, 104), (86, 104), (70, 20), (20, 20), (5, 120),
                   (208, 68), (218, 68)):
        VP.append((x, y, c565(px(x, y))))

def main():
    model()
    if '--expect' in sys.argv:
        print('# MD VDP 考卷期望（mdvdp.py 独立模型）')
        for k, v in sorted(EXPECT.items()):
            print('%s 0x%08X' % (k, v))
        for x, y, c in VP:
            print('VP %d %d 0x%04X' % (x, y, c))
        return 0
    print('VP 像素', len(VP))
    return 0

if __name__ == '__main__':
    sys.exit(main())
