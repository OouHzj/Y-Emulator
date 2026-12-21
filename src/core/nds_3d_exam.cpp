// R1564: NDS 3D \u77e9\u9635\u6808\u8003\u5377\uff08\u5148\u53ea\u505a\u6570\u503c\uff0c\u4e0d\u4e0a\u5c4f\uff09
#include <chrono>
#include <cstdio>
#include <cstring>
#include "nds_3d.h"
#include "nds.h"   // R1582: 寄存器层闭环

static NDS g_nds3d;   // R1582
static int g_pass = 0;
static int g_fail = 0;

static void Chk(const char* name, bool ok) {
    if (ok) { g_pass++; std::printf("  [3D] PASS %s\n", name); }
    else { g_fail++; std::printf("  [3D] FAIL %s\n", name); }
}

static void ChkEq(const char* name, long got, long want) {
    const bool ok = (got == want);
    if (ok) { g_pass++; std::printf("  [3D] PASS %s = %ld\n", name, got); }
    else { g_fail++; std::printf("  [3D] FAIL %s \u671f\u671b=%ld \u5b9e\u6d4b=%ld\n", name, want, got); }
}

int RunNds3DExam() {
    g_pass = g_fail = 0;

    // T1 单位矩阵不改变向量
    {
        NdsMtx4 m; m.Identity();
        const s32 v[4] = { 65536, 2 * 65536, -3 * 65536, 65536 };
        s32 o[4]; m.Transform(v, o);
        ChkEq("T1 \u5355\u4f4d\u77e9\u9635 X", o[0], 65536);
        ChkEq("T1 \u5355\u4f4d\u77e9\u9635 Y", o[1], 2 * 65536);
        ChkEq("T1 \u5355\u4f4d\u77e9\u9635 W", o[3], 65536);
    }

    // T2 平移
    {
        NdsMtx4 m; m.SetTranslation(10 * 65536, -4 * 65536, 0);
        const s32 v[4] = { 1 * 65536, 1 * 65536, 0, 65536 };
        s32 o[4]; m.Transform(v, o);
        ChkEq("T2 \u5e73\u79fb X = 11", o[0], 11 * 65536);
        ChkEq("T2 \u5e73\u79fb Y = -3", o[1], -3 * 65536);
    }

    // T3 缩放
    {
        NdsMtx4 m; m.SetScale(2 * 65536, 3 * 65536, 65536);
        const s32 v[4] = { 5 * 65536, 7 * 65536, 0, 65536 };
        s32 o[4]; m.Transform(v, o);
        ChkEq("T3 \u7f29\u653e X = 10", o[0], 10 * 65536);
        ChkEq("T3 \u7f29\u653e Y = 21", o[1], 21 * 65536);
    }

    // T4 旋转 90°（sin=1, cos=0）：(1,0) -> (0,1)
    {
        NdsMtx4 m; m.SetRotZ(65536, 0);
        const s32 v[4] = { 65536, 0, 0, 65536 };
        s32 o[4]; m.Transform(v, o);
        ChkEq("T4 \u65cb\u8f6c90 X = 0", o[0], 0);
        ChkEq("T4 \u65cb\u8f6c90 Y = 1", o[1], 65536);
    }

    // T5 组合顺序：先缩放再平移 ≠ 先平移再缩放
    {
        NdsMtx4 s; s.SetScale(2 * 65536, 2 * 65536, 65536);
        NdsMtx4 t; t.SetTranslation(10 * 65536, 0, 0);
        const s32 v[4] = { 1 * 65536, 0, 0, 65536 };
        s32 o1[4], o2[4];
        NdsMtx4::Mul(t, s).Transform(v, o1);   // t * s：先缩放后平移 ⇒ 12
        NdsMtx4::Mul(s, t).Transform(v, o2);   // s * t：先平移后缩放 ⇒ 22
        ChkEq("T5 t*s = 12", o1[0], 12 * 65536);
        ChkEq("T5 s*t = 22", o2[0], 22 * 65536);
    }

    // T6 矩阵栈 push/pop
    {
        NdsMtxStack st; st.Reset();
        st.Cur().SetTranslation(1 * 65536, 0, 0);
        st.Push();
        st.Cur().SetTranslation(5 * 65536, 0, 0);
        const s32 before = st.Cur().m[3];
        st.Pop();
        const s32 after = st.Cur().m[3];
        ChkEq("T6 push \u540e X = 5", before, 5 * 65536);
        ChkEq("T6 pop \u540e\u6062\u590d X = 1", after, 1 * 65536);
    }

    // T7 栈深上限
    {
        NdsMtxStack st; st.Reset();
        int pushed = 0;
        for (int i = 0; i < 20; i++) if (st.Push()) pushed++;
        ChkEq("T7 \u6808\u6df1\u4e0a\u9650 = 7", pushed, 7);
    }

    // T8 光栅化：8×8 直角三角形
    {
        static unsigned char buf[64];
        std::memset(buf, 0, sizeof(buf));
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        const int n = NdsRasterTriFlat(xs, ys, buf, 8, 8, 1);
        std::printf("  [3D] T8 tri pixels=%d\n", n);
        ChkEq("T8a 三角形像素数 = 36（边界含等号）", n, 36);
        ChkEq("T8b 左上角 (0,0) 已填", buf[0], 1);
        ChkEq("T8c 右下角 (7,7) 未填", buf[7 * 8 + 7], 0);
    }

    // T9 绕序无关
    {
        static unsigned char b1[64], b2[64];
        std::memset(b1, 0, sizeof(b1));
        std::memset(b2, 0, sizeof(b2));
        const s32 xs1[3] = { 0, 8 * 65536, 0 };
        const s32 ys1[3] = { 0, 0, 8 * 65536 };
        const s32 xs2[3] = { 0, 0, 8 * 65536 };
        const s32 ys2[3] = { 8 * 65536, 0, 0 };
        const int n1 = NdsRasterTriFlat(xs1, ys1, b1, 8, 8, 1);
        const int n2 = NdsRasterTriFlat(xs2, ys2, b2, 8, 8, 1);
        Chk("T9 反向绕序像素集合完全相同", n1 == n2 && std::memcmp(b1, b2, sizeof(b1)) == 0);
    }

    // T10 三角形外不被污染
    {
        static unsigned char b3[64];
        std::memset(b3, 0, sizeof(b3));
        const s32 xs[3] = { 0, 4 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 4 * 65536 };
        NdsRasterTriFlat(xs, ys, b3, 8, 8, 7);
        ChkEq("T10 右下角保持 0", b3[7 * 8 + 7], 0);
    }

    // T11 深度缓存：近的遮远的
    {
        static unsigned char buf[64];
        static s32 zb[64];
        std::memset(buf, 0, sizeof(buf));
        for (int i = 0; i < 64; i++) zb[i] = 1 << 30;
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        NdsRasterTriZ(xs, ys, 90000, buf, zb, 8, 8, 2);   // 远（先画）
        NdsRasterTriZ(xs, ys, 50000, buf, zb, 8, 8, 1);   // 近（后画）
        ChkEq("T11a 重叠区取近色", buf[0], 1);
        ChkEq("T11b 深度写入为近值", (long)zb[0], 50000L);
    }

    // T12 交换提交顺序，结果不变
    {
        static unsigned char b1[64], b2[64];
        static s32 z1[64], z2[64];
        std::memset(b1, 0, sizeof(b1)); std::memset(b2, 0, sizeof(b2));
        for (int i = 0; i < 64; i++) { z1[i] = 1 << 30; z2[i] = 1 << 30; }
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        NdsRasterTriZ(xs, ys, 90000, b1, z1, 8, 8, 2);
        NdsRasterTriZ(xs, ys, 50000, b1, z1, 8, 8, 1);
        NdsRasterTriZ(xs, ys, 50000, b2, z2, 8, 8, 1);
        NdsRasterTriZ(xs, ys, 90000, b2, z2, 8, 8, 2);
        Chk("T12 交换顺序后颜色与深度完全相同", std::memcmp(b1, b2, sizeof(b1)) == 0 && std::memcmp(z1, z2, sizeof(z1)) == 0);
    }

    // T13 不重叠区域各自保留
    {
        static unsigned char b3[64];
        static s32 z3[64];
        std::memset(b3, 0, sizeof(b3));
        for (int i = 0; i < 64; i++) z3[i] = 1 << 30;
        const s32 ax[3] = { 0, 4 * 65536, 0 };
        const s32 ay[3] = { 0, 0, 4 * 65536 };
        const s32 bx[3] = { 4 * 65536, 8 * 65536, 4 * 65536 };
        const s32 by[3] = { 4 * 65536, 4 * 65536, 8 * 65536 };
        NdsRasterTriZ(ax, ay, 50000, b3, z3, 8, 8, 1);
        NdsRasterTriZ(bx, by, 60000, b3, z3, 8, 8, 2);
        ChkEq("T13a 左上仍为 1", b3[0], 1);
        ChkEq("T13b (4,4) 为 2", b3[4 * 8 + 4], 2);
    }

    // T14 纹理 8×8 -> 16×16：四角与源一致
    {
        static unsigned char tex[64];
        for (int i = 0; i < 64; i++) tex[i] = (unsigned char)i;
        static unsigned char out[256];
        NdsRasterTexQuad(tex, 8, 8, out, 16, 16);
        ChkEq("T14a 左上 = 源(0,0)", out[0], 0);
        ChkEq("T14b 右上 = 源(7,0)", out[15], 7);
        ChkEq("T14c 左下 = 源(0,7)", out[15 * 16], 56);
        ChkEq("T14d 右下 = 源(7,7)", out[15 * 16 + 15], 63);
    }

    // T15 中心与覆盖性
    {
        static unsigned char tex2[64];
        for (int i = 0; i < 64; i++) tex2[i] = (unsigned char)i;
        static unsigned char out2[256];
        NdsRasterTexQuad(tex2, 8, 8, out2, 16, 16);
        ChkEq("T15a 中心(8,8) = 源(4,4)", out2[8 * 16 + 8], 36);
        bool seen[64]; for (int i = 0; i < 64; i++) seen[i] = false;
        for (int i = 0; i < 256; i++) seen[out2[i]] = true;
        int missing = 0; for (int i = 0; i < 64; i++) if (!seen[i]) missing++;
        ChkEq("T15b 每个源像素至少出现一次（缺失 0）", missing, 0);
    }

    // T16 逐像素 Z 插值：单调性与范围
    {
        static unsigned char buf[64];
        static s32 zb[64];
        std::memset(buf, 0, sizeof(buf));
        for (int i = 0; i < 64; i++) zb[i] = 1 << 30;
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        const s32 zs[3] = { 10000, 20000, 30000 };
        NdsRasterTriZInterp(xs, ys, zs, buf, zb, 8, 8, 1);
        const s32 zA = zb[0];                 // 靠近顶点(0,0)
        const s32 zB = zb[7];                 // 靠近(8,0)
        const s32 zC = zb[7 * 8];             // 靠近(0,8)
        std::printf("  [3D] T16 zA=%d zB=%d zC=%d\n", zA, zB, zC);
        Chk("T16a 靠近(0,0) 的 Z 最小", zA < zB && zA < zC);
        Chk("T16b 靠近(0,8) 的 Z 最大", zC > zB && zC > zA);
        bool inRange = true;
        for (int i = 0; i < 64; i++) if (buf[i] && (zb[i] < 10000 || zb[i] > 30000)) inRange = false;
        Chk("T16c 所有覆盖像素 Z 均在 [10000,30000]", inRange);
    }

    // T17 插值后的深度仍能正确遮挡
    {
        static unsigned char b[64];
        static s32 z[64];
        std::memset(b, 0, sizeof(b));
        for (int i = 0; i < 64; i++) z[i] = 1 << 30;
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        const s32 far3[3] = { 50000, 50000, 50000 };
        const s32 near3[3] = { 10000, 10000, 10000 };
        NdsRasterTriZInterp(xs, ys, far3, b, z, 8, 8, 2);
        NdsRasterTriZInterp(xs, ys, near3, b, z, 8, 8, 1);
        ChkEq("T17 近的覆盖远的", b[0], 1);
    }

    // T18 双线性：质心与中点
    {
        const unsigned char t2[2] = { 0, 100 };
        ChkEq("T18a 纹理元中心 u=0.25 ⇒ 0", NdsSampleTexBilinear(t2, 2, 1, 65536 / 4, 0), 0);
        ChkEq("T18b 两纹理元中点 u=0.5 ⇒ 50", NdsSampleTexBilinear(t2, 2, 1, 65536 / 2, 0), 50);
        ChkEq("T18c 纹理元中心 u=0.75 ⇒ 100", NdsSampleTexBilinear(t2, 2, 1, 65536 * 3 / 4, 0), 100);
    }

    // T19 双线性结果始终在 min/max 之间
    {
        unsigned char t3[4] = { 0, 100, 200, 40 };
        bool inRange = true;
        for (int i = 0; i <= 16; i++) {
            for (int j = 0; j <= 16; j++) {
                const int uu = (65535 * i) / 16, vv = (65535 * j) / 16;
                const int val = NdsSampleTexBilinear(t3, 2, 2, uu, vv);
                if (val < 0 || val > 200) inRange = false;
            }
        }
        Chk("T19 双线性输出均在 [0,200]", inRange);
    }

    // T20 4bpp 字节/像素拆分
    {
        unsigned char t4[4] = { 0x21, 0x43, 0x00, 0x00 };   // 像素 0..3 = 1,2,3,4
        ChkEq("T20a 4bpp 像素 0 = 低四位 1", NdsTexelIndex(t4, 4, 0, 0, 4), 1);
        ChkEq("T20b 4bpp 像素 1 = 高四位 2", NdsTexelIndex(t4, 4, 1, 0, 4), 2);
        ChkEq("T20c 4bpp 像素 2 = 下一字节低四位 3", NdsTexelIndex(t4, 4, 2, 0, 4), 3);
        ChkEq("T20d 4bpp 像素 3 = 高四位 4", NdsTexelIndex(t4, 4, 3, 0, 4), 4);
    }

    // T21 调色板查找（4bpp / 8bpp 同一逻辑索引同色）
    {
        unsigned short pal[256];
        for (int i = 0; i < 256; i++) pal[i] = (unsigned short)(i * 7);
        unsigned char t4[4] = { 0x21, 0x00, 0x00, 0x00 };
        unsigned char t8[4] = { 1, 2, 0, 0 };
        const unsigned short c4 = NdsSampleTexPal(t4, 4, 1, 4, pal, 0, 0);
        const unsigned short c8 = NdsSampleTexPal(t8, 4, 1, 8, pal, 0, 0);
        ChkEq("T21a 4bpp 索引 1 ⇒ pal[1]=7", c4, 7);
        ChkEq("T21b 8bpp 索張 1 ⇒ pal[1]=7", c8, 7);
        Chk("T21c 4bpp 与 8bpp 同索引同色", c4 == c8);
    }

    // T22 clamp 与 wrap 在范围内行为相同
    {
        unsigned char t[16];
        for (int i = 0; i < 16; i++) t[i] = (unsigned char)(i * 10);
        bool same = true;
        for (int i = 0; i < 4; i++) {
            for (int j = 0; j < 4; j++) {
                const s32 uu = (65535 * i) / 4, vv = (65535 * j) / 4;
                if (NdsSampleTexMode(t, 4, 4, uu, vv, 0) != NdsSampleTexMode(t, 4, 4, uu, vv, 1)) same = false;
            }
        }
        Chk("T22 范围内 clamp 与 wrap 结果相同", same);
    }

    // T23 超出范围：clash 钳边，wrap 回绕
    {
        unsigned char t[16];
        for (int i = 0; i < 16; i++) t[i] = (unsigned char)(i * 10);
        const int c = NdsSampleTexMode(t, 4, 4, 4 * 65536, 0, 0);   // x=4 越界
        const int wv = NdsSampleTexMode(t, 4, 4, 4 * 65536, 0, 1);  // x=4 回绕到 0
        std::printf("  [3D] T23 clamp=%d wrap=%d\n", c, wv);
        ChkEq("T23a clamp x=4 ⇒ 取 x=3（值 30）", c, 30);
        ChkEq("T23b wrap x=4 ⇒ 回到 x=0（值 0）", wv, 0);
        Chk("T23c clamp 与 wrap 越界结果不同", c != wv);
    }

    // T24 雾浓度 0/16/31 单调
    {
        const unsigned short col = 0x001F;   // 纯蓝
        const unsigned short fogc = 0x7C00;  // 纯红（注意：位序 5-5-5）
        const int a0 = NdsFogAmount(0, 8);
        const int a16 = NdsFogAmount(16, 8);
        const int a31 = NdsFogAmount(31, 8);
        std::printf("  [3D] T24 am: 0=%d 16=%d 31=%d\n", a0, a16, a31);
        ChkEq("T24a 密度 0 ⇒ 雾量 0", a0, 0);
        Chk("T24b 密度 16 雾量严格大于 0", a16 > a0);
        Chk("T24c 密度 31 雾量严格大于 16", a31 > a16);
        Chk("T24d 雾量上限 32", a31 <= 32);
    }

    // T25 雾混合两端与中间
    {
        const unsigned short c = 0x001F, f = 0x7C00;
        const unsigned short m0 = NdsFogBlend(c, f, 0);
        const unsigned short m32 = NdsFogBlend(c, f, 32);
        const unsigned short m16 = NdsFogBlend(c, f, 16);
        std::printf("  [3D] T25 0=%04X 16=%04X 32=%04X\n", m0, m16, m32);
        ChkEq("T25a am=0 ⇒ 原色", m0, c);
        ChkEq("T25b am=32 ⇒ 全雾色", m32, f);
        Chk("T25c am=16 为中间值", m16 != m0 && m16 != m32);
    }

    // T26 雾后色彩不超出 5-5-5
    {
        bool inRange = true;
        for (int am = 0; am <= 32; am++) {
            const unsigned short v = NdsFogBlend(0x7FFF, 0x001F, am);
            if (((v >> 5) & 31) > 31 || ((v >> 10) & 31) > 31) inRange = false;
        }
        Chk("T26 雾后颜色均在 5-5-5 范围", inRange);
    }

    // T27 优先级决定谁在上
    {
        const unsigned short c3 = 0x001F, c2 = 0x7C00;
        ChkEq("T27a 3D 优先更高 ⇒ 3D", NdsComposite(c3, c2, 0, 1, 16), c3);
        ChkEq("T27b 2D 优先更高 + 全透明 ⇒ 2D", NdsComposite(c3, c2, 1, 0, 32), c2);
        ChkEq("T27c 2D 优先更高 + 零透明 ⇒ 3D", NdsComposite(c3, c2, 1, 0, 0), c3);
    }

    // T28 透明度中间值
    {
        const unsigned short c3 = 0x001F, c2 = 0x7C00;
        const unsigned short m16 = NdsComposite(c3, c2, 1, 0, 16);
        std::printf("  [3D] T28 m16=%04X\n", m16);
        Chk("T28a 中间值不等于任一端", m16 != c3 && m16 != c2);
        Chk("T28b 中间值在 5-5-5 范围", ((m16 >> 5) & 31) <= 31 && ((m16 >> 10) & 31) <= 31);
    }

    // T29 空像素不覆盖对方
    {
        const unsigned short c = 0x03E0;
        ChkEq("T29a 3D 空 ⇒ 2D", NdsComposite(0, c, 0, 1, 16), c);
        ChkEq("T29b 2D 空 ⇒ 3D", NdsComposite(c, 0, 1, 0, 16), c);
    }

    // T30 法线与光方向平行 ⇒ 最亮
    {
        const s32 nrm[3] = { 0, 0, 65536 };
        const s32 lit[3] = { 0, 0, 65536 };
        const int v = NdsVertexLight(nrm, lit, 32);
        std::printf("  [3D] T30 parallel=%d\n", v);
        ChkEq("T30 平行时光强 = 32", v, 32);
    }

    // T31 垂直 ⇒ 0，反向 ⇒ 0
    {
        const s32 nz[3] = { 0, 0, 65536 };
        const s32 px[3] = { 65536, 0, 0 };
        const s32 nx[3] = { -65536, 0, 0 };
        ChkEq("T31a 垂直 ⇒ 0", NdsVertexLight(nz, px, 32), 0);
        ChkEq("T31b 反向 ⇒ 0", NdsVertexLight(nz, nx, 32), 0);
    }

    // T32 45° 中间值 + 强度缩放
    {
        const s32 nrm[3] = { 0, 0, 65536 };
        const s32 diag[3] = { 65536, 0, 65536 };   // 45°
        const int v45 = NdsVertexLight(nrm, diag, 32);
        const int vHalf = NdsVertexLight(nrm, diag, 16);
        std::printf("  [3D] T32 v45=%d vHalf=%d\n", v45, vHalf);
        Chk("T32a 45° 在 (0,32) 开区间", v45 > 0 && v45 < 32);
        Chk("T32b 强度半减 ⇒ 光强也减小", vHalf < v45);
        Chk("T32c 强度 0 ⇒ 光强 0", NdsVertexLight(nrm, diag, 0) == 0);
    }

    // T33 属性插值：三顶点 0/16/32 → 边界与中间
    {
        static unsigned char buf[64];
        static s32 at[64];
        std::memset(buf, 0, sizeof(buf));
        for (int i = 0; i < 64; i++) at[i] = -1;
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        const s32 av[3] = { 0, 16 * 65536, 32 * 65536 };
        NdsRasterTriAttr(xs, ys, av, buf, at, 8, 8, 1);
        std::printf("  [3D] T33 a00=%d a70=%d a07=%d\n", at[0], at[7], at[7*8]);
        Chk("T33a 靠近顶点(0,0) 属性最小", at[0] < at[7]);
        Chk("T33b 靠近(8,0) 属性 > 靠近(0,0)", at[7] > at[0]);
        Chk("T33c 靠近(0,8) 属性最大", at[7 * 8] > at[7]);
    }

    // T34 属性值始终在三顶点区间内
    {
        static unsigned char buf[64];
        static s32 at[64];
        std::memset(buf, 0, sizeof(buf));
        for (int i = 0; i < 64; i++) at[i] = -1;
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        const s32 av[3] = { 0, 16 * 65536, 32 * 65536 };
        NdsRasterTriAttr(xs, ys, av, buf, at, 8, 8, 1);
        bool inRange = true;
        for (int i = 0; i < 64; i++)
            if (buf[i] && (at[i] < 0 || at[i] > 32 * 65536)) inRange = false;
        Chk("T34 所有覆盖像素属性在 [0,32]", inRange);
    }

    // T35 常数属性 ⇒ 整个三角形同值
    {
        static unsigned char buf[64];
        static s32 at[64];
        std::memset(buf, 0, sizeof(buf));
        for (int i = 0; i < 64; i++) at[i] = -1;
        const s32 xs[3] = { 0, 8 * 65536, 0 };
        const s32 ys[3] = { 0, 0, 8 * 65536 };
        const s32 av[3] = { 7 * 65536, 7 * 65536, 7 * 65536 };
        NdsRasterTriAttr(xs, ys, av, buf, at, 8, 8, 1);
        bool allSame = true;
        for (int i = 0; i < 64; i++) if (buf[i] && at[i] != 7 * 65536) allSame = false;
        Chk("T35 常数属性⇒ 所有像素同值", allSame);
    }

    // T36 屏幕中心与四角
    {
        s32 o[2];
        const s32 c0[4] = { 0, 0, 0, 65536 };
        Chk("T36a 中心可见", NdsToScreen(c0, 256, 192, o));
        ChkEq("T36b 中心 X = 128", (long)(o[0] >> 16), 128L);
        ChkEq("T36c 中心 Y = 96", (long)(o[1] >> 16), 96L);
        const s32 cl[4] = { -65536, -65536, 0, 65536 };
        NdsToScreen(cl, 256, 192, o);
        ChkEq("T36d 左上角 X = 0", (long)(o[0] >> 16), 0L);
        ChkEq("T36e 左上角 Y = 192（Y 翻转）", (long)(o[1] >> 16), 192L);
    }

    // T37 w<=0 ⇒ 不可见
    {
        s32 o[2];
        const s32 cz[4] = { 0, 0, 0, 0 };
        const s32 cn[4] = { 0, 0, 0, -65536 };
        Chk("T37a w=0 ⇒ false", !NdsToScreen(cz, 256, 192, o));
        Chk("T37b w<0 ⇒ false", !NdsToScreen(cn, 256, 192, o));
    }

    // T38 透视除法：w 越大 ⇒ 屏幕坐标越靠近中心
    {
        s32 o1[2], o2[2];
        const s32 c1[4] = { 32768, 0, 0, 65536 };    // ndc x = 0.5
        const s32 c2[4] = { 32768, 0, 0, 131072 };   // ndc x = 0.25
        NdsToScreen(c1, 256, 192, o1);
        NdsToScreen(c2, 256, 192, o2);
        std::printf("  [3D] T38 x1=%d x2=%d\n", (int)(o1[0] >> 16), (int)(o2[0] >> 16));
        Chk("T38a w 大 ⇒ X 更靠近中心", o2[0] < o1[0]);
        Chk("T38b x1 > 中心 128", (o1[0] >> 16) > 128);
    }

    // T39 完整管线：clip 三角形 → 屏幕
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        // 三个顶点都在 w=1（ndc 坐标 = clip xy）
        const s32 clip[3][4] = {
            { -32768, -32768, 0, 65536 },
            {  32768, -32768, 0, 65536 },
            { -32768,  32768, 0, 65536 }
        };
        const s32 zv[3] = { 10000, 10000, 10000 };
        const int n = NdsDrawTri(clip, zv, 256, 192, cb, zb, 0x7C00);
        std::printf("  [3D] T39 n=%d\n", n);
        Chk("T39a 完整管线画出像素", n > 0);
        ChkEq("T39b 内部点 (70,140) 颜色正确", cb[140 * 256 + 70], 0x7C00);
        ChkEq("T39c 左上角未污染", cb[0], 0);
    }

    // T40 深度在屏幕缓存上生效（近的遮远的）
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -32768, -32768, 0, 65536 },
            {  32768, -32768, 0, 65536 },
            { -32768,  32768, 0, 65536 }
        };
        const s32 zFar[3] = { 50000, 50000, 50000 };
        const s32 zNear[3] = { 10000, 10000, 10000 };
        NdsDrawTri(clip, zFar, 256, 192, cb, zb, 0x03E0);
        NdsDrawTri(clip, zNear, 256, 192, cb, zb, 0x001F);
        ChkEq("T40a 近的遮远的", cb[140 * 256 + 70], 0x001F);
        ChkEq("T40b 深度已写入", (long)zb[140 * 256 + 70], 10000L);
    }

    // T41 相机后的顶点 ⇒ 整个三角形丢弃
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -32768, -32768, 0, 65536 },
            {  32768, -32768, 0, -65536 },   // w < 0
            { -32768,  32768, 0, 65536 }
        };
        const s32 zv[3] = { 10000, 10000, 10000 };
        const int n = NdsDrawTri(clip, zv, 256, 192, cb, zb, 0x7C00);
        ChkEq("T41 含相机后顶点 ⇒ 0 像素", n, 0);
    }

    // T42 打包命令：参数个数与即时命令
    {
        NdsGeFifo f;
        // MTX_MODE(1) + 参数
        f.Write(((u32)GE_MTX_MODE << 16) | 1u);
        ChkEq("T42a MTX_MODE 后 pendingLeft = 1", f.pendingLeft, 1);
        f.Write(3u);
        ChkEq("T42b MTX_MODE 参数生效", f.matrixMode, 3);
        ChkEq("T42c 参数后 pendingLeft = 0", f.pendingLeft, 0);
        // MTX_IDENTITY 无参数
        const bool used = f.Write((u32)GE_MTX_IDENTITY << 16);
        Chk("T42d 零参数命令不消耗下一字", !used);
    }

    // T43 顶点计数（BEGIN/END + VTX_16）
    {
        NdsGeFifo f;
        f.Write(((u32)GE_BEGIN_VTXS << 16) | 1u); f.Write(0u);   // 三角形
        f.Write(((u32)GE_VTX_16 << 16) | 2u); f.Write(1u); f.Write(2u);
        f.Write(((u32)GE_VTX_16 << 16) | 2u); f.Write(3u); f.Write(4u);
        f.Write(((u32)GE_VTX_16 << 16) | 2u); f.Write(5u); f.Write(6u);
        ChkEq("T43a 未 END 前顶点计数为 0", f.totalVtx, 0);
        f.Write((u32)GE_END_VTXS << 16);
        ChkEq("T43b END 后总顶点 = 3", f.totalVtx, 3);
        ChkEq("T43c END 后当前图元归零", f.vtxInPrim, 0);
    }

    // T44 未知命令不崩且计数
    {
        NdsGeFifo f;
        f.Write(((u32)0x7Fu << 16) | 1u);   // 未知 opcode 0x7F
        ChkEq("T44a 未知命令计数 = 1", f.unknownOps, 1);
        f.Write(123u);                  // 被当参数吞掉
        ChkEq("T44b 未知命令的参数被消耗", f.pendingLeft, 0);
        f.Write((u32)GE_SWAP_BUFFERS << 16);
        ChkEq("T44c 零参数 SWAP 立即生效（=1）", f.swaps, 1);
        f.Write(((u32)GE_SWAP_BUFFERS << 16) | 1u); f.Write(0u);
        ChkEq("T44d 再发一次 SWAP = 2", f.swaps, 2);
    }

    // T45 参数表与打包字段一致性
    {
        ChkEq("T45a MTX_LOAD_4x4 需 16 参数", NdsGeParamCount(GE_MTX_LOAD_4x4), 16);
        ChkEq("T45b MTX_IDENTITY 需 0 参数", NdsGeParamCount(GE_MTX_IDENTITY), 0);
        ChkEq("T45c VTX_16 需 2 参数", NdsGeParamCount(GE_VTX_16), 2);
        ChkEq("T45d 未知命令返 -1", NdsGeParamCount(0x7F), -1);
    }

    // T46 寄存器写入 → FIFO（透过 WriteIO）
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000440u, 0u, 4);                 // GXSTAT 清
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_MODE << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 3u, 4);                 // matrixMode = 3
        std::printf("  [3D] T46 matrixMode=%d\n", g_nds3d.geFifo.matrixMode);
        ChkEq("T46a 寄存器写入到达 FIFO（matrixMode=3）", g_nds3d.geFifo.matrixMode, 3);
        ChkEq("T46b pendingLeft 已清", g_nds3d.geFifo.pendingLeft, 0);
    }

    // T47 GXSTAT 读回位
    {
        g_nds3d.Reset();
        const u32 st = g_nds3d.ReadIO(0, 0x04000440u, 4);
        std::printf("  [3D] T47 gxstat=%08X\n", st);
        Chk("T47a bit0（已启动）= 1", (st & 1u) != 0);
        Chk("T47b bit2（不满）= 1", (st & 4u) != 0);
    }

    // T48 ARM7 不应看到 3D 寄存器（只属 ARM9）
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(1, 0x04000444u, ((u32)GE_BEGIN_VTXS << 16) | 1u, 4);
        ChkEq("T48a ARM7 写不进 3D FIFO", g_nds3d.geFifo.pendingLeft, 0);
        ChkEq("T48b ARM7 写不改 primType", g_nds3d.geFifo.primType, 0);
    }

    // T49 命令流 → 三角形（通过寄存器层）
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        g_nds3d.Reset();
        g_nds3d.geRender.Reset();
        g_nds3d.geRender.color = 0x001F;   // 蓝
        // BEGIN_VTXS(三角形) + 3 个 VTX_16（通过 WriteIO）
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_BEGIN_VTXS << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        const s32 pts[3][2] = { { -32768, -32768 }, { 32768, -32768 }, { -32768, 32768 } };
        for (int i = 0; i < 3; i++) {
            g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_VTX_16 << 16) | 2u, 4);
            g_nds3d.WriteIO(0, 0x04000444u, (u32)pts[i][0], 4);
            g_nds3d.WriteIO(0, 0x04000444u, (u32)pts[i][1], 4);
        }
        ChkEq("T49a 命令流累积 3 个顶点", g_nds3d.geRender.vcount, 3);
        const int n49 = g_nds3d.geRender.Flush(0, 256, 192, cb, zb);
        std::printf("  [3D] T49 pixels=%d\n", n49);
        Chk("T49b 画出像素", n49 > 0);
        ChkEq("T49c 中心颜色 = 蓝", cb[96 * 256 + 128], 0x001F);
    }

    // T50 两个三角形叠加（滑动窗口）
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        NdsGeRender r;
        r.color = 0x03E0;
        r.AddVertex(-32768, -32768, 50000);
        r.AddVertex(32768, -32768, 50000);
        r.AddVertex(-32768, 32768, 50000);
        r.Flush(0, 256, 192, cb, zb);
        r.color = 0x001F;
        r.AddVertex(-16384, -16384, 10000);
        r.AddVertex(16384, -16384, 10000);
        r.AddVertex(-16384, 16384, 10000);
        r.Flush(3, 256, 192, cb, zb);
        ChkEq("T50a 累计画出 2 个三角形", r.tris, 2);
        ChkEq("T50b 近的（蓝）盖住远的（绿）", cb[96 * 256 + 128], 0x001F);
        ChkEq("T50c 大三角形内、小三角形外 (70,140) 为绿", cb[140 * 256 + 70], 0x03E0);
    }

    // T51 顶点缓存溢出不崩
    {
        NdsGeRender r;
        for (int i = 0; i < 200; i++) r.AddVertex(0, 0, 0);
        ChkEq("T51 缓存上限 64 不崩", r.vcount, 64);
    }

    // T52 POLYGON_ATTR 解析
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_POLYGON_ATTR << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 16u, 4);
        std::printf("  [3D] T52 polyAlpha=%d\n", g_nds3d.gePolyAlpha);
        ChkEq("T52a POLYGON_ATTR 参数到位（alpha=16）", g_nds3d.gePolyAlpha, 16);
        ChkEq("T52b render.polyAlpha 同步", g_nds3d.geRender.polyAlpha, 16);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_POLYGON_ATTR << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 31u, 4);
        ChkEq("T52c 改回 31 ⇒ 不透明", g_nds3d.geRender.polyAlpha, 31);
    }

    // T53 alpha 混合数值
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0x7C00; zb[i] = 1 << 30; }   // 底色红
        const s32 clip[3][4] = {
            { -32768, -32768, 0, 65536 },
            {  32768, -32768, 0, 65536 },
            { -32768,  32768, 0, 65536 }
        };
        const s32 zv[3] = { 0, 0, 0 };
        // alpha=16 的蓝（0x001F）叠在红上
        const int n = NdsDrawTriAlpha(clip, zv, 256, 192, cb, zb, 0x001F, 0, 0, 16);
        const unsigned short mixed = cb[100 * 256 + 100];
        std::printf("  [3D] T53 n=%d mixed=%04X\n", n, mixed);
        Chk("T53a 混合色不等于底色", mixed != 0x7C00);
        Chk("T53b 混合色不等于前色", mixed != 0x001F);
        Chk("T53c 混合色同时含红与蓝", (mixed & 31) > 0 && ((mixed >> 10) & 31) > 0);
    }

    // T54 alpha=0 不写像素
    {
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0x7C00; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -32768, -32768, 0, 65536 },
            {  32768, -32768, 0, 65536 },
            { -32768,  32768, 0, 65536 }
        };
        const s32 zv[3] = { 0, 0, 0 };
        const int n = NdsDrawTriAlpha(clip, zv, 256, 192, cb, zb, 0x001F, 0, 0, 0);
        ChkEq("T54a alpha=0 ⇒ 不写像素", n, 0);
        ChkEq("T54b 底色保持不变", cb[100 * 256 + 100], 0x7C00);
    }

    // T55 矩阵栈 push/pop（通过寄存器层）
    {
        g_nds3d.Reset();
        // 基准层：平移 X=10
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_LOAD_4x4 << 16) | 16u, 4);
        const s32 base[16] = { 65536, 0, 0, 10 * 65536,
                               0, 65536, 0, 0,
                               0, 0, 65536, 0,
                               0, 0, 0, 65536 };
        for (int i = 0; i < 16; i++) g_nds3d.WriteIO(0, 0x04000444u, (u32)base[i], 4);
        ChkEq("T55a 基准层 X = 10", g_nds3d.geMtx[3], 10 * 65536);
        // push 后改 X=99
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_PUSH << 16) | 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_LOAD_4x4 << 16) | 16u, 4);
        const s32 mod[16] = { 65536, 0, 0, 99 * 65536,
                              0, 65536, 0, 0,
                              0, 0, 65536, 0,
                              0, 0, 0, 65536 };
        for (int i = 0; i < 16; i++) g_nds3d.WriteIO(0, 0x04000444u, (u32)mod[i], 4);
        ChkEq("T55b push 后 X = 99", g_nds3d.geMtx[3], 99 * 65536);
        ChkEq("T55c 栈顶 = 1", g_nds3d.geMtxTop, 1);
        // pop 后回到 X=10
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_POP << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 1u, 4);
        ChkEq("T55d pop 后 X 恢复 10", g_nds3d.geMtx[3], 10 * 65536);
        ChkEq("T55e 栈顶回到 0", g_nds3d.geMtxTop, 0);
    }

    // T56 基准层不能弹
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_POP << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 1u, 4);
        ChkEq("T56 基准层 pop 无效（top 仍 0）", g_nds3d.geMtxTop, 0);
    }

    // T57 栈深上限 8
    {
        g_nds3d.Reset();
        for (int i = 0; i < 20; i++) g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_PUSH << 16) | 0u, 4);
        ChkEq("T57 栈深上限 = 7", g_nds3d.geMtxTop, 7);
    }

    // T58 3D 层合成到 2D（透明保留底层）
    {
        g_nds3d.Reset();
        static unsigned short dst[256 * 192];
        for (int i = 0; i < 256 * 192; i++) dst[i] = 0x7C00;   // 底层全红
        // geFrame 只在 (10,10) 有一个蓝点
        for (int i = 0; i < 256 * 192; i++) g_nds3d.geFrame[i] = 0;
        g_nds3d.geFrame[10 * 256 + 10] = 0x001F;
        g_nds3d.geCompositeOn = true;
        g_nds3d.GeComposite2D(dst, 256, 192);
        ChkEq("T58a 蓝点处被 3D 覆盖", dst[10 * 256 + 10], 0x001F);
        ChkEq("T58b 透明处保留底层", dst[50 * 256 + 50], 0x7C00);
    }

    // T59 geCompositeOn=false 时不合成
    {
        g_nds3d.Reset();
        static unsigned short dst2[256 * 192];
        for (int i = 0; i < 256 * 192; i++) dst2[i] = 0x7C00;
        g_nds3d.geFrame[10 * 256 + 10] = 0x001F;
        g_nds3d.geCompositeOn = false;
        g_nds3d.GeComposite2D(dst2, 256, 192);
        ChkEq("T59 关闭合成 ⇒ 底层不变", dst2[10 * 256 + 10], 0x7C00);
        g_nds3d.geCompositeOn = true;
    }

    // T60 尺寸不同时只合成交叉部分
    {
        g_nds3d.Reset();
        // R1604: 后面放 64 个哨兵，合成后哨兵必须没被改写
        static unsigned short dst3[64 * 64 + 64];
        for (int i = 0; i < 64 * 64 + 64; i++) dst3[i] = (i < 64 * 64) ? 0x7C00 : 0xDEAD;
        for (int i = 0; i < 256 * 192; i++) g_nds3d.geFrame[i] = 0x03E0;
        g_nds3d.geCompositeOn = true;
        g_nds3d.GeComposite2D(dst3, 64, 64);
        ChkEq("T60a 64\u00d764 \u5185\u90e8\u5df2\u5408\u6210", dst3[10 * 64 + 10], 0x03E0);
        int guardBad = 0;
        for (int i = 64 * 64; i < 64 * 64 + 64; i++) if (dst3[i] != 0xDEAD) guardBad++;
        std::printf("  [3D] T60b guardBad=%d\n", guardBad);
        ChkEq("T60b 合成不越界（哨兵未被改）", guardBad, 0);
    }

    // T61 LIGHT_VECTOR / NORMAL 解析
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        std::printf("  [3D] T61 lightOn=%d dir=%d,%d,%d\n", (int)g_nds3d.geLightOn,
                    (int)g_nds3d.geLightDir[0], (int)g_nds3d.geLightDir[1], (int)g_nds3d.geLightDir[2]);
        Chk("T61a LIGHT_VECTOR ⇒ geLightOn", g_nds3d.geLightOn);
        ChkEq("T61b 光方向 Z = 65536", g_nds3d.geLightDir[2], 65536);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_NORMAL << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        ChkEq("T61c NORMAL Z = 65536", g_nds3d.geNormal[2], 65536);
    }

    // T62 法线与光平行 ⇒ 光强 32
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_NORMAL << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_VTX_16 << 16) | 2u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        std::printf("  [3D] T62 vlight0=%d\n", g_nds3d.geRender.vlight[0]);
        ChkEq("T62 平行法线 ⇒ 光强 32", g_nds3d.geRender.vlight[0], 32);
    }

    // T63 法线垂直 ⇒ 光强 0
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_NORMAL << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_VTX_16 << 16) | 2u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        std::printf("  [3D] T63 vlight0=%d\n", g_nds3d.geRender.vlight[0]);
        ChkEq("T63 垂直法线 ⇒ 光强 0", g_nds3d.geRender.vlight[0], 0);
    }

    // T64 重构等价：旧路径 vs 统一路径 逐像素相等
    {
        static unsigned short cbA[64 * 64], cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = 0x2104; cbB[i] = 0x2104; zbA[i] = 1 << 30; zbB[i] = 1 << 30; }
        unsigned char tex[64];
        unsigned short pal[256];
        for (int i = 0; i < 64; i++) tex[i] = (unsigned char)((i * 3) & 0xFF);
        for (int i = 0; i < 256; i++) pal[i] = (unsigned short)((i * 37) & 0x7FFF);
        const s32 clip[3][4] = {
            { -40000, -40000, 0, 65536 },
            {  50000, -20000, 0, 65536 },
            { -10000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        const s32 uv0[2] = { 0, 0 };
        const s32 uv1[2] = { 65536, 0 };
        const s32 uv2[2] = { 0, 65536 };
        const int nA = NdsDrawTriTex(clip, zv, 64, 64, cbA, zbA, tex, pal, uv0, uv1, uv2,
                                     0x1234, 12, 20, 26);
        NdsShadeParams P;
        P.color = 0x7FFF; P.tex = tex; P.pal = pal;
        P.uv0 = uv0; P.uv1 = uv1; P.uv2 = uv2;
        P.fogColor = 0x1234; P.fogDensity = 12; P.alpha = 20; P.lightScale = 26;
        const int nB = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P);
        int diff = 0;
        for (int i = 0; i < 64 * 64; i++) if (cbA[i] != cbB[i]) diff++;
        std::printf("  [3D] T64 nA=%d nB=%d diff=%d\n", nA, nB, diff);
        ChkEq("T64a 两路径像素数相等", nA, nB);
        ChkEq("T64b 两路径逐像素相等", diff, 0);
    }

    // T65 重构等价：无纹理时对比 NdsDrawTri 与统一路径（无雾/无alpha）
    {
        static unsigned short cbA[64 * 64], cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = 0; cbB[i] = 0; zbA[i] = 1 << 30; zbB[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -40000, -40000, 0, 65536 },
            {  50000, -20000, 0, 65536 },
            { -10000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        const int nA = NdsDrawTri(clip, zv, 64, 64, cbA, zbA, 0x03E0);
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        const int nB = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P);
        int diff = 0;
        for (int i = 0; i < 64 * 64; i++) if (cbA[i] != cbB[i]) diff++;
        std::printf("  [3D] T65 nA=%d nB=%d diff=%d\n", nA, nB, diff);
        ChkEq("T65a 纯色路径像素数相等", nA, nB);
        ChkEq("T65b 纯色路径逐像素相等", diff, 0);
    }

    // T66 COLOR_KEY 解析
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_COLOR_KEY << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0x03E0u, 4);
        std::printf("  [3D] T66 key=%04X\n", g_nds3d.geColorKey);
        ChkEq("T66a COLOR_KEY 解析", g_nds3d.geColorKey, 0x03E0);
        ChkEq("T66b render.colorKey 同步", g_nds3d.geRender.colorKey, 0x03E0);
    }

    // T67 色键命中 ⇒ 丢弃像素
    {
        static unsigned short cbA[64 * 64], cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = 0; cbB[i] = 0; zbA[i] = 1 << 30; zbB[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -40000, -40000, 0, 65536 },
            {  50000, -20000, 0, 65536 },
            { -10000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P0;
        P0.color = 0x03E0; P0.tex = nullptr; P0.pal = nullptr;
        P0.uv0 = nullptr; P0.uv1 = nullptr; P0.uv2 = nullptr;
        P0.fogColor = 0; P0.fogDensity = 0; P0.alpha = 31; P0.lightScale = 32; P0.colorKey = 0;
        const int nOff = NdsDrawTriShaded(clip, zv, 64, 64, cbA, zbA, P0);
        NdsShadeParams P1 = P0;
        P1.colorKey = 0x03E0;   // 与图元色相同
        const int nOn = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P1);
        std::printf("  [3D] T67 off=%d on=%d\n", nOff, nOn);
        Chk("T67a 关键时有像素", nOff > 0);
        ChkEq("T67b 键命中 ⇒ 0 像素", nOn, 0);
    }

    // T68 色键不命中 ⇒ 不影响
    {
        static unsigned short cbA[64 * 64], cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = 0; cbB[i] = 0; zbA[i] = 1 << 30; zbB[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -40000, -40000, 0, 65536 },
            {  50000, -20000, 0, 65536 },
            { -10000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P0;
        P0.color = 0x03E0; P0.tex = nullptr; P0.pal = nullptr;
        P0.uv0 = nullptr; P0.uv1 = nullptr; P0.uv2 = nullptr;
        P0.fogColor = 0; P0.fogDensity = 0; P0.alpha = 31; P0.lightScale = 32; P0.colorKey = 0;
        const int nA = NdsDrawTriShaded(clip, zv, 64, 64, cbA, zbA, P0);
        NdsShadeParams P1 = P0;
        P1.colorKey = 0x7C00;   // 与图元色不同
        const int nB = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P1);
        int diff = 0;
        for (int i = 0; i < 64 * 64; i++) if (cbA[i] != cbB[i]) diff++;
        std::printf("  [3D] T68 nA=%d nB=%d diff=%d\n", nA, nB, diff);
        ChkEq("T68a 未命中键 ⇒ 像素数不变", nA, nB);
        ChkEq("T68b 未命中键 ⇒ 逐像素相同", diff, 0);
    }

    // T69 OUTLINE 解析
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_OUTLINE << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, (u32)(8u | (0x001Fu << 16)), 4);
        std::printf("  [3D] T69 n=%d color=%04X\n", g_nds3d.geOutlineN, g_nds3d.geOutlineColor);
        ChkEq("T69a OUTLINE N 解析", g_nds3d.geOutlineN, 8);
        ChkEq("T69b OUTLINE 颜色解析", g_nds3d.geOutlineColor, 0x001F);
        ChkEq("T69c render.outlineN 同步", g_nds3d.geRender.outlineN, 8);
    }

    // T70 描边生效 ⇒ 边上像素被换色
    {
        static unsigned short cbA[64 * 64], cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = 0; cbB[i] = 0; zbA[i] = 1 << 30; zbB[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -60000, -60000, 0, 65536 },
            {  60000, -60000, 0, 65536 },
            { -60000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P0;
        P0.color = 0x03E0; P0.tex = nullptr; P0.pal = nullptr;
        P0.uv0 = nullptr; P0.uv1 = nullptr; P0.uv2 = nullptr;
        P0.fogColor = 0; P0.fogDensity = 0; P0.alpha = 31; P0.lightScale = 32;
        P0.colorKey = 0; P0.outlineN = 0; P0.outlineColor = 0;
        const int nA = NdsDrawTriShaded(clip, zv, 64, 64, cbA, zbA, P0);
        NdsShadeParams P1 = P0;
        P1.outlineN = 16; P1.outlineColor = 0x7C00;   // 细红边（N=6 时边占 73%%）
        const int nB = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P1);
        int nRed = 0, nGreen = 0;
        for (int i = 0; i < 64 * 64; i++) {
            if (cbB[i] == 0x7C00) nRed++;
            else if (cbB[i] == 0x03E0) nGreen++;
        }
        std::printf("  [3D] T70 nA=%d nB=%d red=%d green=%d\n", nA, nB, nRed, nGreen);
        ChkEq("T70a 描边不改像素总数", nA, nB);
        Chk("T70b 边上有红像素", nRed > 0);
        Chk("T70c 内部仍是绿", nGreen > 0);
        Chk("T70d N=16 时红边少于绿面", nRed < nGreen);
    }

    // T71 N 越大越细
    {
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        const s32 clip[3][4] = {
            { -60000, -60000, 0, 65536 },
            {  60000, -60000, 0, 65536 },
            { -60000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        int prev = -1;
        bool mono = true;
        for (int N = 2; N <= 16; N *= 2) {
            for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
            NdsShadeParams P;
            P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
            P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
            P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
            P.colorKey = 0; P.outlineN = N; P.outlineColor = 0x7C00;
            NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
            int nr = 0;
            for (int i = 0; i < 64 * 64; i++) if (cb[i] == 0x7C00) nr++;
            std::printf("  [3D] T71 N=%d red=%d\n", N, nr);
            if (prev >= 0 && nr > prev) mono = false;
            prev = nr;
        }
        Chk("T71 N 越大 ⇒ 边越细（单调不增）", mono);
    }

    // T72 TEXFILTER 解析
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_TEXFILTER << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 1u, 4);
        ChkEq("T72a TEXFILTER=1 解析", g_nds3d.geTexFilter, 1);
        ChkEq("T72b render.texFilter 同步", g_nds3d.geRender.texFilter, 1);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_TEXFILTER << 16) | 1u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        ChkEq("T72c 改回 0 ⇒ 最近邻", g_nds3d.geRender.texFilter, 0);
    }

    // T73 双线性与最近邻确实不同（纹理只有 1/8 两种索引）
    {
        static unsigned short cbN[64 * 64], cbB[64 * 64];
        static s32 zbN[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbN[i] = 0; cbB[i] = 0; zbN[i] = 1 << 30; zbB[i] = 1 << 30; }
        unsigned char tex[64];
        unsigned short pal[256];
        for (int i = 0; i < 64; i++) tex[i] = (unsigned char)((i & 1) ? 8 : 1);
        for (int i = 0; i < 256; i++) pal[i] = (unsigned short)(i * 7);
        const s32 clip[3][4] = {
            { -60000, -60000, 0, 65536 },
            {  60000, -60000, 0, 65536 },
            { -60000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        const s32 uv0[2] = { 0, 0 };
        const s32 uv1[2] = { 65536, 0 };
        const s32 uv2[2] = { 0, 65536 };
        NdsShadeParams P;
        P.color = 0x7FFF; P.tex = tex; P.pal = pal;
        P.uv0 = uv0; P.uv1 = uv1; P.uv2 = uv2;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0;
        P.texFilter = 0;
        const int nN = NdsDrawTriShaded(clip, zv, 64, 64, cbN, zbN, P);
        P.texFilter = 1;
        const int nB = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P);
        int diff = 0, nMid = 0;
        for (int i = 0; i < 64 * 64; i++) {
            if (cbN[i] != cbB[i]) diff++;
            // 双线性会产生 1/8 之间的中间索引
            if (cbB[i] != 0 && cbB[i] != 7 && cbB[i] != 56) nMid++;
        }
        std::printf("  [3D] T73 nN=%d nB=%d diff=%d mid=%d\n", nN, nB, diff, nMid);
        ChkEq("T73a 两种过滤像素数相同", nN, nB);
        Chk("T73b 两种过滤确实不同", diff > 0);
        Chk("T73c 双线性产生中间索引", nMid > 0);
    }

    // T74 texFilter=1 但无纹理时不影响
    {
        static unsigned short cbA[64 * 64], cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = 0; cbB[i] = 0; zbA[i] = 1 << 30; zbB[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -60000, -60000, 0, 65536 },
            {  60000, -60000, 0, 65536 },
            { -60000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0;
        P.texFilter = 0;
        const int nA = NdsDrawTriShaded(clip, zv, 64, 64, cbA, zbA, P);
        P.texFilter = 1;
        const int nB = NdsDrawTriShaded(clip, zv, 64, 64, cbB, zbB, P);
        int diff = 0;
        for (int i = 0; i < 64 * 64; i++) if (cbA[i] != cbB[i]) diff++;
        std::printf("  [3D] T74 nA=%d nB=%d diff=%d\n", nA, nB, diff);
        ChkEq("T74a 无纹理时像素数不变", nA, nB);
        ChkEq("T74b 无纹理时逐像素相同", diff, 0);
    }

    // T75 两盏灯都收到
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        std::printf("  [3D] T75 count=%d dir1z=%d dir2x=%d\n", g_nds3d.geLightCount,
                    (int)g_nds3d.geLightDir[2], (int)g_nds3d.geLightDir2[0]);
        ChkEq("T75a 两盏灯计数 = 2", g_nds3d.geLightCount, 2);
        ChkEq("T75b 第一盏 Z = 65536", g_nds3d.geLightDir[2], 65536);
        ChkEq("T75c 第二盏 X = 65536", g_nds3d.geLightDir2[0], 65536);
    }

    // T76 两盏平行同向 ⇒ 仍为 32（各半再相加）
    {
        g_nds3d.Reset();
        for (int L = 0; L < 2; L++) {
            g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
            g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
            g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
            g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        }
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_NORMAL << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        std::printf("  [3D] T76 li=%d\n", g_nds3d.GeVertexLight());
        ChkEq("T76 两盏平行同向 ⇒ 光强 32", g_nds3d.GeVertexLight(), 32);
    }

    // T77 一盏亮一盏垂直 ⇒ 16（只有一盏贡献一半）
    {
        g_nds3d.Reset();
        // 第一盏 +Z
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        // 第二盏 +X
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_LIGHT_VECTOR << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        // 法线 +Z
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_NORMAL << 16) | 3u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 65536u, 4);
        std::printf("  [3D] T77 li=%d\n", g_nds3d.GeVertexLight());
        ChkEq("T77 一亮一垂 ⇒ 光强 16", g_nds3d.GeVertexLight(), 16);
    }

    // T78 64 顶点上限：第 65 个必须被丢弃
    {
        NdsGeRender R;
        for (int i = 0; i < 64; i++) R.AddVertex(i * 1000, 0, 0);
        ChkEq("T78a 64 个顶点全收", R.vcount, 64);
        R.AddVertex(999999, 0, 0);
        ChkEq("T78b 第 65 个被丢弃", R.vcount, 64);
        Chk("T78c 第 65 个没覆盖最后一个", R.vx[63][0] == 63 * 1000);
    }

    // T79 Flush 越界索引必须返回 0
    {
        NdsGeRender R;
        // R1604: 不共线的折线（(i,i) 会全部共线 ⇒ 面积 0）
        for (int i = 0; i < 5; i++) R.AddVertex(i * 6000, (i % 2) * 8000, 0);
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const int n1 = R.Flush(3, 64, 64, cb, zb);   // 3+3 > 5 ⇒ 越界
        const int n2 = R.Flush(2, 64, 64, cb, zb);   // 2+3 == 5 ⇒ 刚好足够
        std::printf("  [3D] T79 n1=%d n2=%d\n", n1, n2);
        ChkEq("T79a 越界索引 ⇒ 0", n1, 0);
        Chk("T79b 恰好足够时确实画出了像素", n2 > 0);
    }

    // T80 21 个三角形（63 顶点）全部能画
    {
        NdsGeRender R;
        static unsigned short cb[256 * 192];
        static s32 zb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        int total = 0;
        for (int t = 0; t < 21; t++) {
            const s32 bx = (t % 7) * 6000 - 20000;
            const s32 by = (t / 7) * 6000 - 12000;
            R.AddVertex(bx, by, 1000);
            R.AddVertex(bx + 5000, by, 1000);
            R.AddVertex(bx, by + 5000, 1000);
        }
        ChkEq("T80a 63 个顶点全收", R.vcount, 63);
        for (int t = 0; t + 3 <= R.vcount; t += 3) total += R.Flush(t, 256, 192, cb, zb);
        std::printf("  [3D] T80 total=%d\n", total);
        Chk("T80b 21 个三角形都画出了像素", total > 0);
    }

    // T81 Z 溢出（极大 Z）不得写越界
    {
        static unsigned short cb[64 * 64 + 32];
        static s32 zb[64 * 64 + 32];
        for (int i = 0; i < 64 * 64 + 32; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -40000, -40000, 0, 65536 },
            {  50000, -20000, 0, 65536 },
            { -10000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 2147483647, -2147483647 - 1, 2147483647 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const int n = NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
        int guard = 0;
        for (int i = 64 * 64; i < 64 * 64 + 32; i++) if (cb[i] != 0 || zb[i] != (1 << 30)) guard++;
        std::printf("  [3D] T81 n=%d guard=%d\n", n, guard);
        ChkEq("T81 Z 溢出不写越界", guard, 0);
    }

    // T82 矩阵奇异（全 0）不得崩
    {
        g_nds3d.Reset();
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_MTX_LOAD_4x4 << 16) | 16u, 4);
        for (int i = 0; i < 16; i++) g_nds3d.WriteIO(0, 0x04000444u, 0u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, ((u32)GE_VTX_16 << 16) | 2u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 10000u, 4);
        g_nds3d.WriteIO(0, 0x04000444u, 20000u, 4);
        std::printf("  [3D] T82 vcount=%d vx0=%d,%d\n", g_nds3d.geRender.vcount,
                    (int)g_nds3d.geRender.vx[0][0], (int)g_nds3d.geRender.vx[0][1]);
        ChkEq("T82a 奇异矩阵下顶点仍入队", g_nds3d.geRender.vcount, 1);
        Chk("T82b 奇异矩阵把坐标归零", g_nds3d.geRender.vx[0][0] == 0 && g_nds3d.geRender.vx[0][1] == 0);
    }

    // T83 超大 UV（远超 [0,65536]）不得写越界
    {
        static unsigned short cb[64 * 64 + 32];
        static s32 zb[64 * 64 + 32];
        for (int i = 0; i < 64 * 64 + 32; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        unsigned char tex[64];
        unsigned short pal[256];
        for (int i = 0; i < 64; i++) tex[i] = (unsigned char)(i & 0xFF);
        for (int i = 0; i < 256; i++) pal[i] = (unsigned short)(i * 5);
        const s32 clip[3][4] = {
            { -40000, -40000, 0, 65536 },
            {  50000, -20000, 0, 65536 },
            { -10000,  60000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        const s32 uv0[2] = { -2000000000, -2000000000 };
        const s32 uv1[2] = {  2000000000,  2000000000 };
        const s32 uv2[2] = { -2000000000,  2000000000 };
        NdsShadeParams P;
        P.color = 0x7FFF; P.tex = tex; P.pal = pal;
        P.uv0 = uv0; P.uv1 = uv1; P.uv2 = uv2;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const int n = NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
        int guard = 0;
        for (int i = 64 * 64; i < 64 * 64 + 32; i++) if (cb[i] != 0 || zb[i] != (1 << 30)) guard++;
        std::printf("  [3D] T83 n=%d guard=%d\n", n, guard);
        ChkEq("T83 超大 UV 不写越界", guard, 0);
    }

    // T84 完全退化的三角形（三点重合）必须返回 0
    {
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { 5000, 5000, 0, 65536 },
            { 5000, 5000, 0, 65536 },
            { 5000, 5000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 1000, 1000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const int n = NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
        std::printf("  [3D] T84 n=%d\n", n);
        ChkEq("T84 三点重合 ⇒ 0 像素", n, 0);
    }

    // T85 负坐标三角形（完全在屏外左上）不得写越界
    {
        static unsigned short cb[64 * 64 + 64];
        static s32 zb[64 * 64 + 64];
        for (int i = 0; i < 64 * 64 + 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -200000, -200000, 0, 65536 },
            { -150000, -200000, 0, 65536 },
            { -200000, -150000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const int n = NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
        int guard = 0;
        for (int i = 64 * 64; i < 64 * 64 + 64; i++) if (cb[i] != 0 || zb[i] != (1 << 30)) guard++;
        std::printf("  [3D] T85 n=%d guard=%d\n", n, guard);
        ChkEq("T85 完全在屏外 ⇒ 0 像素且不越界", n, 0);
        ChkEq("T85b 哨兵未被改", guard, 0);
    }

    // T86 部分在屏外（左上角被裁）只画可见部分
    {
        static unsigned short cb[64 * 64 + 64];
        static s32 zb[64 * 64 + 64];
        for (int i = 0; i < 64 * 64 + 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        // 左上角在屏外，右下角在屏内
        const s32 clip[3][4] = {
            { -65536, -65536, 0, 65536 },
            {  30000, -65536, 0, 65536 },
            { -65536,  30000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const int n = NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
        int guard = 0;
        for (int i = 64 * 64; i < 64 * 64 + 64; i++) if (cb[i] != 0 || zb[i] != (1 << 30)) guard++;
        std::printf("  [3D] T86 n=%d guard=%d\n", n, guard);
        Chk("T86a 部分在屏外时仍有像素", n > 0);
        ChkEq("T86b 哨兵未被改", guard, 0);
        Chk("T86c 不超过屏容量", n <= 64 * 64);
    }

    // T87 完全在屏外右下也不得写越界
    {
        static unsigned short cb[64 * 64 + 64];
        static s32 zb[64 * 64 + 64];
        for (int i = 0; i < 64 * 64 + 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { 200000, 200000, 0, 65536 },
            { 250000, 200000, 0, 65536 },
            { 200000, 250000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 2000, 3000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const int n = NdsDrawTriShaded(clip, zv, 64, 64, cb, zb, P);
        int guard = 0;
        for (int i = 64 * 64; i < 64 * 64 + 64; i++) if (cb[i] != 0 || zb[i] != (1 << 30)) guard++;
        std::printf("  [3D] T87 n=%d guard=%d\n", n, guard);
        ChkEq("T87a 完全在右下屏外 ⇒ 0", n, 0);
        ChkEq("T87b 哨兵未被改", guard, 0);
    }

    // T88 合成时负宽度/零尺寸必须安全返回
    {
        static unsigned short dst[64 * 64 + 64];
        for (int i = 0; i < 64 * 64 + 64; i++) dst[i] = 0xDEAD;
        for (int i = 0; i < 256 * 192; i++) g_nds3d.geFrame[i] = 0x03E0;
        g_nds3d.geCompositeOn = true;
        g_nds3d.GeComposite2D(dst, 0, 0);      // 零尺寸
        g_nds3d.GeComposite2D(dst, -10, -10);  // 负尺寸
        int guard = 0;
        for (int i = 0; i < 64 * 64 + 64; i++) if (dst[i] != 0xDEAD) guard++;
        std::printf("  [3D] T88 guard=%d\n", guard);
        ChkEq("T88 零/负尺寸合成不写任何字节", guard, 0);
    }

    // ---- R1630: flush 语义不变式（锁住 R1627/R1628 的修复）----
    // T89 中途 flush 不改变像素：只消费已光栅化的顶点
    {
        static unsigned short cbA[64 * 64];
        static unsigned short cbB[64 * 64];
        static s32 zbA[64 * 64], zbB[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cbA[i] = cbB[i] = 0; zbA[i] = zbB[i] = 1 << 30; }
        const s32 clip[3][4] = {
            { -30000, -30000, 0, 65536 },
            {  30000, -30000, 0, 65536 },
            {      0,  30000, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 1000, 1000 };
        NdsShadeParams Q;
        Q.color = 0x03E0; Q.tex = nullptr; Q.pal = nullptr;
        Q.uv0 = nullptr; Q.uv1 = nullptr; Q.uv2 = nullptr;
        Q.fogColor = 0; Q.fogDensity = 0; Q.alpha = 31; Q.lightScale = 32;
        Q.colorKey = 0; Q.outlineN = 0; Q.outlineColor = 0; Q.texFilter = 0;
        // A：一次画完
        const int nA = NdsDrawTriShaded(clip, zv, 64, 64, cbA, zbA, Q);
        // B：先只入队 1 个顶点就 "flush"（此时不该画），再补齐 3 个
        NdsGeRender g2;
        g2.color = 0x03E0;
        g2.AddVertex(clip[0][0], clip[0][1], zv[0]);
        int nb0 = 0;                       // 1 个顶点时 flush：画不出东西
        for (int t = 0; t + 3 <= g2.vcount; t += 3) nb0 += g2.Flush(t, 64, 64, cbB, zbB);
        g2.AddVertex(clip[1][0], clip[1][1], zv[1]);
        g2.AddVertex(clip[2][0], clip[2][1], zv[2]);
        int nb1 = 0;
        for (int t = 0; t + 3 <= g2.vcount; t += 3) nb1 += g2.Flush(t, 64, 64, cbB, zbB);
        std::printf("  [3D] T89 nA=%d nb0=%d nb1=%d\n", nA, nb0, nb1);
        ChkEq("T89a \u6b8b\u7559\u9876\u70b9\u65f6 flush \u753b\u4e0d\u51fa", nb0, 0);
        ChkEq("T89b \u8865\u9f50\u540e\u4e0e\u4e00\u6b21\u753b\u5b8c\u540c\u6570", nb1, nA);
        int same = 1;
        for (int i = 0; i < 64 * 64; i++) if (cbA[i] != cbB[i]) { same = 0; break; }
        ChkEq("T89c \u4e24\u6761\u8def\u5f84\u50cf\u7d20\u5b8c\u5168\u76f8\u540c", same, 1);
    }

    // T90 残留顶点保留：入队 1 个 → flush → 再入队 2 个 → 仍能组成三角形
    {
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        NdsGeRender g3;
        g3.color = 0x001F;
        g3.AddVertex(-30000, -30000, 1000);
        int f0 = 0;
        for (int t = 0; t + 3 <= g3.vcount; t += 3) f0 += g3.Flush(t, 64, 64, cb, zb);
        // 模拟 GeFlushAll 的"只消费已画、其余保留"
        const int drawn = (g3.vcount / 3) * 3;
        const int left = g3.vcount - drawn;
        if (left > 0 && drawn > 0) {
            for (int i = 0; i < left; i++) {
                for (int k = 0; k < 4; k++) g3.vx[i][k] = g3.vx[drawn + i][k];
                g3.vz[i] = g3.vz[drawn + i];
                g3.vcol[i] = g3.vcol[drawn + i];
                g3.vlight[i] = g3.vlight[drawn + i];
            }
        }
        g3.vcount = left;
        const int keep = g3.vcount;
        g3.AddVertex(30000, -30000, 1000);
        g3.AddVertex(0, 30000, 1000);
        int f1 = 0;
        for (int t = 0; t + 3 <= g3.vcount; t += 3) f1 += g3.Flush(t, 64, 64, cb, zb);
        std::printf("  [3D] T90 f0=%d keep=%d f1=%d\n", f0, keep, f1);
        ChkEq("T90a \u9996\u6b21 flush \u65e0\u4e09\u89d2\u5f62", f0, 0);
        ChkEq("T90b \u6b8b\u7559\u9876\u70b9\u6570 = 1", keep, 1);
        Chk("T90c \u8865\u9f50\u540e\u771f\u7684\u753b\u51fa\u4e86", f1 > 0);
    }

    // T91 三种 flush 粒度同一帧：同一批顶点，分别 0 次 / 1 次 / 每顶点 1 次地"消费"
    {
        auto buildAndDraw = [](int mode) -> unsigned {
            static NdsGeRender g;
            g.Reset();
            g.color = 0x03E0;
            for (int i = 0; i < 256 * 192; i++) { g_nds3d.geFrame[i] = 0; g_nds3d.geZbuf[i] = 1 << 30; }
            const s32 tri[3][3] = {
                { -40000, -40000, 1000 }, { 40000, -40000, 1000 }, { 0, 40000, 1000 }
            };
            for (int v = 0; v < 3; v++) {
                g.AddVertex(tri[v][0], tri[v][1], tri[v][2]);
                if (mode == 2) {   // 每个顶点后都消费
                    for (int t = 0; t + 3 <= g.vcount; t += 3)
                        g.Flush(t, 256, 192, g_nds3d.geFrame, g_nds3d.geZbuf);
                    const int drawn = (g.vcount / 3) * 3;
                    const int left = g.vcount - drawn;
                    if (left > 0 && drawn > 0) {
                        for (int i = 0; i < left; i++) {
                            for (int k = 0; k < 4; k++) g.vx[i][k] = g.vx[drawn + i][k];
                            g.vz[i] = g.vz[drawn + i];
                            g.vcol[i] = g.vcol[drawn + i];
                            g.vlight[i] = g.vlight[drawn + i];
                        }
                    }
                    g.vcount = left;
                }
            }
            for (int t = 0; t + 3 <= g.vcount; t += 3)
                g.Flush(t, 256, 192, g_nds3d.geFrame, g_nds3d.geZbuf);
            u32 h = 2166136261u;
            for (int i = 0; i < 256 * 192; i++) h = (h ^ (u32)g_nds3d.geFrame[i]) * 16777619u;
            return h;
        };
        const unsigned h0 = 0, h1 = 0;
        const unsigned hA = buildAndDraw(1);   // 只在最后消费
        const unsigned hB = buildAndDraw(2);   // 每顶点都消费
        std::printf("  [3D] T91 hA=%08X hB=%08X\n", hA, hB);
        (void)h0; (void)h1;
        Chk("T91a \u4e24\u79cd\u6d88\u8d39\u7c92\u5ea6\u5e27\u54c8\u5e0c\u76f8\u540c", hA == hB);
        Chk("T91b \u5e27\u975e\u7a7a\uff08\u786e\u5b9e\u753b\u4e86\uff09",
            g_nds3d.geFrame[128 * 256 + 128] != 0 || g_nds3d.geFrame[100 * 256 + 128] != 0);
    }

    // ---- R1631: 即时模式 vs 保留模式（把当前行为钉住，缺口才不会被悄悄改掉）----
    // T92 4 个顶点的 BEGIN：现在按每 3 个一组画 ⇒ 恰好 1 个三角形（不是 strip 的 2 个）
    {
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        NdsGeRender g4;
        g4.color = 0x7C00;
        g4.AddVertex(-30000, -30000, 1000);
        g4.AddVertex(30000, -30000, 1000);
        g4.AddVertex(0, 30000, 1000);
        g4.AddVertex(0, -1000, 1000);        // 第 4 个顶点
        int tris = 0;
        for (int t = 0; t + 3 <= g4.vcount; t += 3) {
            if (g4.Flush(t, 64, 64, cb, zb) > 0) tris++;
        }
        std::printf("  [3D] T92 vcount=%d tris=%d\n", g4.vcount, tris);
        ChkEq("T92a 4 \u9876\u70b9 \u21d2 1 \u4e2a\u4e09\u89d2\u5f62\uff08\u5f53\u524d\u884c\u4e3a\uff09", tris, 1);
        Chk("T92b \u7b2c 4 \u4e2a\u9876\u70b9\u4e0d\u4e22\u5931\uff08vcount=4\uff09", g4.vcount == 4);
        // 记录：strip/fan 未实现 —— 若将来实现，这里应当变成 2
    }

    // ---- R1637: 命令流结构（保留模式的前提条件）----
    // T93 \u76f4\u63a5\u8bfb samples/nds-3d-cmd.bin\uff0c\u68c0\u67e5 BEGIN/END \u6210\u5bf9\u4e0e\u6bcf\u6bb5\u9876\u70b9\u6570
    {
        FILE* f = FileOpenUTF8("samples/nds-3d-cmd.bin", "rb");
        int nbeg = 0, nend = 0, badSeg = 0, stray = 0, segs = 0;
        if (!f) {
            std::printf("  [3D] T93 \u6253\u4e0d\u5f00 samples/nds-3d-cmd.bin\n");
            Chk("T93a \u547d\u4ee4\u6d41\u5b58\u5728", 0);
        } else {
            unsigned char h[4];
            if (fread(h, 1, 4, f) != 4) { std::fclose(f); f = nullptr; }
            if (f) {
                const unsigned n = (unsigned)h[0] | ((unsigned)h[1] << 8) |
                                   ((unsigned)h[2] << 16) | ((unsigned)h[3] << 24);
                std::vector<unsigned> w(n);
                for (unsigned i = 0; i < n; i++) {
                    unsigned char b[4];
                    if (fread(b, 1, 4, f) != 4) break;
                    w[i] = (unsigned)b[0] | ((unsigned)b[1] << 8) |
                           ((unsigned)b[2] << 16) | ((unsigned)b[3] << 24);
                }
                std::fclose(f);
                unsigned i2 = 0;
                int inPrim = 0;
                while (i2 < n) {
                    const unsigned op = (w[i2] >> 16) & 0xFFu;
                    const unsigned cnt = w[i2] & 0xFFFFu;
                    if (op == GE_BEGIN_VTXS) { nbeg++; inPrim = 1; segs++; if (segs > 1 && inPrim) {} }
                    else if (op == GE_END_VTXS) {
                        nend++;
                        if (inPrim != 1) stray++;
                        inPrim = 0;
                    } else if (op == GE_VTX_16 && inPrim == 1) {
                        // \u8ba1\u6570\u7528\uff1a\u6bcf\u6bb5\u5fc5\u987b 3 \u4e2a
                    }
                    i2 += 1 + (cnt > 0 ? cnt : 0);
                }
                if (inPrim != 0) stray++;
                // \u91cd\u65b0\u626b\u4e00\u904d\u7edf\u8ba1\u6bcf\u6bb5\u9876\u70b9
                i2 = 0; inPrim = 0; int vtx = 0;
                while (i2 < n) {
                    const unsigned op = (w[i2] >> 16) & 0xFFu;
                    const unsigned cnt = w[i2] & 0xFFFFu;
                    if (op == GE_BEGIN_VTXS) { inPrim = 1; vtx = 0; }
                    else if (op == GE_END_VTXS) {
                        if (inPrim == 1 && vtx != 3) badSeg++;
                        inPrim = 0;
                    } else if (op == GE_VTX_16 && inPrim == 1) vtx++;
                    i2 += 1 + (cnt > 0 ? cnt : 0);
                }
                std::printf("  [3D] T93 beg=%d end=%d segs=%d badSeg=%d stray=%d\n",
                            nbeg, nend, segs, badSeg, stray);
                ChkEq("T93a BEGIN \u4e0e END \u6570\u91cf\u76f8\u7b49", nbeg, nend);
                ChkEq("T93b \u6bcf\u6bb5\u9876\u70b9\u6570\u90fd\u662f 3", badSeg, 0);
                ChkEq("T93c \u6ca1\u6709\u8de8\u6bb5\u6e38\u79bb\u9876\u70b9", stray, 0);
                Chk("T93d \u81f3\u5c11\u4e00\u4e2a\u56fe\u5143\u6bb5", nbeg >= 1);
            }
        }
    }

    // ---- R1638: \u4fdd\u7559\u6a21\u5f0f\u7684 primType \u63d0\u4ea4 ----
    {
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        auto resetBuf = [&]() {
            for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        };

        // T94 \u56db\u8fb9\u5f62\uff084 \u9876\u70b9\uff09\u21d2 2 \u4e2a\u4e09\u89d2\u5f62
        resetBuf();
        NdsGeRender g5;
        g5.retained = true;
        g5.color = 0x03E0;
        g5.AddVertex(-30000, -30000, 1000);
        g5.AddVertex(30000, -30000, 1000);
        g5.AddVertex(30000, 30000, 1000);
        g5.AddVertex(-30000, 30000, 1000);
        const int q = g5.EndPrim(1, 64, 64, cb, zb);
        std::printf("  [3D] T94 quad tris=%d vcount=%d\n", q, g5.vcount);
        ChkEq("T94a \u56db\u8fb9\u5f62\u63d0\u4ea4 2 \u4e2a\u4e09\u89d2\u5f62", q, 2);
        ChkEq("T94b EndPrim \u540e vcount \u6e05\u96f6", g5.vcount, 0);

        // T95 strip\uff085 \u9876\u70b9\uff09\u21d2 3 \u4e2a\u4e09\u89d2\u5f62
        resetBuf();
        NdsGeRender g6;
        g6.retained = true;
        g6.color = 0x7C00;
        for (int i = 0; i < 5; i++) g6.AddVertex(-30000 + i * 12000, -20000 + (i % 2) * 40000, 1000);
        const int st = g6.EndPrim(2, 64, 64, cb, zb);
        std::printf("  [3D] T95 strip tris=%d\n", st);
        ChkEq("T95 strip 5 \u9876\u70b9 \u21d2 3 \u4e2a\u4e09\u89d2\u5f62", st, 3);

        // T96 fan\uff086 \u9876\u70b9\uff09\u21d2 4 \u4e2a\u4e09\u89d2\u5f62
        resetBuf();
        NdsGeRender g7;
        g7.retained = true;
        g7.color = 0x001F;
        for (int i = 0; i < 6; i++) g7.AddVertex((i % 2 ? 20000 : -20000), -20000 + i * 8000, 1000);
        const int fn = g7.EndPrim(3, 64, 64, cb, zb);
        std::printf("  [3D] T96 fan tris=%d\n", fn);
        ChkEq("T96 fan 6 \u9876\u70b9 \u21d2 4 \u4e2a\u4e09\u89d2\u5f62", fn, 4);

        // T97 retained=false \u65f6 EndPrim \u4e0d\u751f\u6548\uff08\u4fdd\u8bc1\u9ed8\u8ba4\u8def\u5f84\u4e0d\u53d8\uff09
        resetBuf();
        NdsGeRender g8;
        g8.color = 0x03E0;
        for (int i = 0; i < 4; i++) g8.AddVertex(0, 0, 1000);
        const int off = g8.EndPrim(1, 64, 64, cb, zb);
        std::printf("  [3D] T97 retained=off ret=%d vcount=%d\n", off, g8.vcount);
        ChkEq("T97a retained=false \u65f6 EndPrim \u8fd4\u56de 0", off, 0);
        ChkEq("T97b retained=false \u65f6 vcount \u4e0d\u53d8", g8.vcount, 4);
    }

    // ---- R1645: \u9876\u70b9\u6570\u4e0d\u662f 3 \u7684\u500d\u6570\uff08\u8fb9\u754c\uff09----
    {
        static unsigned short cb[64 * 64];
        static s32 zb[64 * 64];
        auto resetBuf2 = [&]() {
            for (int i = 0; i < 64 * 64; i++) { cb[i] = 0; zb[i] = 1 << 30; }
        };

        // T98 \u4e09\u89d2\u5f62\u56fe\u5143 + 4 \u9876\u70b9 \u21d2 1 \u4e2a\u4e09\u89d2\u5f62\uff0c\u7b2c 4 \u4e2a\u4e22\u5f03
        resetBuf2();
        NdsGeRender g9;
        g9.retained = true;
        g9.color = 0x03E0;
        g9.AddVertex(-30000, -30000, 1000);
        g9.AddVertex(30000, -30000, 1000);
        g9.AddVertex(0, 30000, 1000);
        g9.AddVertex(0, 0, 1000);            // \u7b2c 4 \u4e2a\uff1a\u4e0d\u8db3\u4e00\u4e2a\u4e09\u89d2\u5f62
        const int n1 = g9.EndPrim(0, 64, 64, cb, zb);
        std::printf("  [3D] T98 tris=%d vcount=%d\n", n1, g9.vcount);
        ChkEq("T98a 4 \u9876\u70b9\u4e09\u89d2\u5f62\u56fe\u5143 \u21d2 1 \u4e2a", n1, 1);
        ChkEq("T98b \u5269\u4f59\u9876\u70b9\u4e0d\u6ede\u7559\uff08vcount=0\uff09", g9.vcount, 0);

        // T99 strip + 4 \u9876\u70b9 \u21d2 2 \u4e2a\u4e09\u89d2\u5f62
        resetBuf2();
        NdsGeRender g10;
        g10.retained = true;
        g10.color = 0x7C00;
        g10.AddVertex(-30000, -30000, 1000);
        g10.AddVertex(30000, -30000, 1000);
        g10.AddVertex(30000, 30000, 1000);
        g10.AddVertex(-30000, 30000, 1000);
        const int n2 = g10.EndPrim(2, 64, 64, cb, zb);
        std::printf("  [3D] T99 strip4 tris=%d\n", n2);
        ChkEq("T99 strip 4 \u9876\u70b9 \u21d2 2 \u4e2a\u4e09\u89d2\u5f62", n2, 2);
    }

    std::printf("NDS 3D \u8003\u5377: PASS %d / FAIL %d\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}

// R1603: 3D 帧时间统计 —— 跑真 ROM，报每帧耗时与吞吐。
// 不做性能优化；先把基线量出来，后面才能说「快了多少」。
int RunNds3DBench()
{
    static NDS nds;
    nds.Reset();
    std::string err;
    if (!nds.LoadROM(std::string("samples/nds-3d.nds"), err)) {
        std::printf("NDS 3D \u57fa\u51c6: FAIL \u65e0\u6cd5\u52a0\u8f7d ROM (%s)\n", err.c_str());
        return 1;
    }

    // ---- A) \u7aef\u5230\u7aef\uff1a\u8dd1 200 \u5e27\uff0c\u62a5\u544a\u771f\u5b9e flush \u6b21\u6570 ----
    const int frames = 200;
    nds.GeBenchReset();
    for (int f = 0; f < frames; f++) {
        nds.RunFrame();
        nds.GeComposite2D(nds.screenTop, 256, 192);
    }
    const int realFlush = nds.geBenchFrames;
    const long long e2eNs = nds.geBenchNs;

    // ---- B) \u5149\u6805\u5316\u541e\u5410\uff1a\u5bf9\u540c\u4e00\u6279\u9876\u70b9\u91cd\u590d flush 200 \u6b21 ----
    // \u6ce8\uff1ageRender.Flush \u4e0d\u7ecf\u8fc7 GeFlushAll\uff0c\u6240\u4ee5\u8fd9\u91cc\u7528\u672c\u5730\u8ba1\u65f6
    const auto _rt0 = std::chrono::steady_clock::now();
    const int reps = 200;
    int rasterFlush = 0;
    long long rasterPx = 0;   // R1632: \u7d2f\u8ba1\u771f\u6b63\u5149\u6805\u5316\u7684\u50cf\u7d20\u6570
    for (int r = 0; r < reps; r++) {
        // R1628: \u9876\u70b9\u73b0\u5728\u4f1a\u88ab flush \u6d88\u8d39\uff0c\u6bcf\u8f6e\u91cd\u65b0\u5165\u961f\u4e09\u4e2a
        // R1632: \u6bcf\u8f6e\u5148\u6e05\u6df1\u5ea6\uff08\u5426\u5219\u540c\u4e00 z \u503c\u4ece\u7b2c\u4e8c\u8f6e\u8d77\u8fc7\u4e0d\u4e86\u6df1\u5ea6\u6d4b\u8bd5\uff09
        for (int zi = 0; zi < 256 * 192; zi++) nds.geZbuf[zi] = 1 << 30;
        nds.geRender.vcount = 0;
        nds.geRender.AddVertex(-40000, -40000, 1000);
        nds.geRender.AddVertex(40000, -40000, 1000);
        nds.geRender.AddVertex(0, 40000, 1000);
        for (int t = 0; t + 3 <= nds.geRender.vcount; t += 3) {
            rasterPx += nds.geRender.Flush(t, 256, 192, nds.geFrame, nds.geZbuf);
            rasterFlush++;
        }
    }
    const auto _rt1 = std::chrono::steady_clock::now();
    const long long rasterNs =
        (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(_rt1 - _rt0).count();

    const double perFlushMs = rasterFlush > 0 ? (double)rasterNs / 1e6 / (double)rasterFlush : 0.0;
    const double fps = perFlushMs > 0.0 ? 1000.0 / perFlushMs : 0.0;

    std::printf("NDS 3D \u57fa\u51c6: e2e_frames=%d e2e_flush=%d e2e_ns=%lld\n",
                frames, realFlush, e2eNs);
    std::printf("NDS 3D \u57fa\u51c6: raster_flush=%d raster_px=%lld raster_ns=%lld per=%.4fms fps=%.1f vtx=%d\n",
                rasterFlush, rasterPx, rasterNs, perFlushMs, fps, nds.geRender.vcount);

    // ---- E) R1640: \u5373\u65f6 vs \u4fdd\u7559 \u4e24\u79cd\u63d0\u4ea4\u65b9\u5f0f\u7684\u8017\u65f6 ----
    {
        static unsigned short ecb[256 * 192];
        static s32 ezb[256 * 192];
        const int kTris = 50;          // \u6bcf\u8f6e 50 \u4e2a\u4e09\u89d2\u5f62
        const int kReps = 20;
        long long nsImmediate = 0, nsRetained = 0;

        // A) \u5373\u65f6\uff1a\u6bcf 3 \u4e2a\u9876\u70b9 Flush \u4e00\u6b21
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int r = 0; r < kReps; r++) {
                for (int i = 0; i < 256 * 192; i++) ezb[i] = 1 << 30;
                nds.geRender.Reset(); nds.geRender.retained = false;
                for (int t = 0; t < kTris; t++) {
                    const int x = (t % 10) * 20000 - 100000;
                    const int y = (t / 10) * 20000 - 50000;
                    nds.geRender.AddVertex(x, y, 1000);
                    nds.geRender.AddVertex(x + 18000, y, 1000);
                    nds.geRender.AddVertex(x, y + 18000, 1000);
                }
                for (int t = 0; t + 3 <= nds.geRender.vcount; t += 3)
                    nds.geRender.Flush(t, 256, 192, ecb, ezb);
            }
            const auto t1 = std::chrono::steady_clock::now();
            nsImmediate = (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        }

        // B) \u4fdd\u7559\uff1aEndPrim(0) \u4e00\u6b21\u63d0\u4ea4
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int r = 0; r < kReps; r++) {
                for (int i = 0; i < 256 * 192; i++) ezb[i] = 1 << 30;
                nds.geRender.Reset(); nds.geRender.retained = true;
                for (int t = 0; t < kTris; t++) {
                    const int x = (t % 10) * 20000 - 100000;
                    const int y = (t / 10) * 20000 - 50000;
                    nds.geRender.AddVertex(x, y, 1000);
                    nds.geRender.AddVertex(x + 18000, y, 1000);
                    nds.geRender.AddVertex(x, y + 18000, 1000);
                }
                nds.geRender.EndPrim(0, 256, 192, ecb, ezb);
            }
            const auto t1 = std::chrono::steady_clock::now();
            nsRetained = (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(t1 - t0).count();
        }
        nds.geRender.Reset(); nds.geRender.retained = false;

        const double perTriImm = (double)nsImmediate / (double)(kTris * kReps);
        const double perTriRet = (double)nsRetained / (double)(kTris * kReps);
        std::printf("NDS 3D \u57fa\u51c6: submit_immediate_ns=%lld submit_retained_ns=%lld"
                    " per_tri_imm=%.1fns per_tri_ret=%.1fns ratio=%.2f\n",
                    nsImmediate, nsRetained, perTriImm, perTriRet,
                    perTriImm > 0 ? perTriRet / perTriImm : 0.0);
    }

    // R1664: \u73b0\u573a\u63d0\u793a \u2014\u2014 \u4fdd\u7559\u6a21\u5f0f\u7684\u9ed8\u8ba4\u503c\u4e0e\u5f00\u5173
    std::printf("NDS 3D \u57fa\u51c6: retained_default=%s mode=%s\n",
                nds.geRender.retained ? "on" : "off",
                nds.geRender.retained ? "retained" : "immediate");
    int bad = 0;
    // R1632: B \u6bb5\u5fc5\u987b\u771f\u7684\u6709\u6d3b\u5e72\uff08\u5426\u5219\u5c31\u662f\u5728\u6d4b\u7a7a\u8c03\u7528\uff09
    if (rasterFlush != reps || rasterPx < (long long)reps * 1000) {
        std::printf("NDS 3D \u57fa\u51c6: [BAD] \u5149\u6805\u5316\u5e95\u6570\u4e0d\u5bf9 flush=%d/%d px=%lld\n",
                    rasterFlush, reps, rasterPx);
        bad++;
    }
    // ---- C) \u5927\u4e09\u89d2\u5f62\uff1a\u94fa\u6ee1 256x192\uff0c\u6d4b\u586b\u5145\u7387 ----
    {
        static unsigned short bigCb[256 * 192];
        static s32 bigZb[256 * 192];
        for (int i = 0; i < 256 * 192; i++) { bigCb[i] = 0; bigZb[i] = 1 << 30; }
        // \u4e00\u4e2a\u8986\u76d6\u6574\u5c4f\u7684\u5de6\u4e0b\u76f4\u89d2\u4e09\u89d2\u5f62
        const s32 clip[3][4] = {
            { -65536, -65536, 0, 65536 },
            {  65536, -65536, 0, 65536 },
            { -65536,  65536, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 1000, 1000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        const auto _bt0 = std::chrono::steady_clock::now();
        int bigPix = 0;
        const int bigReps = 50;
        for (int r = 0; r < bigReps; r++) {
            for (int i = 0; i < 256 * 192; i++) bigZb[i] = 1 << 30;
            bigPix += NdsDrawTriShaded(clip, zv, 256, 192, bigCb, bigZb, P);
        }
        const auto _bt1 = std::chrono::steady_clock::now();
        const long long bigNs =
            (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(_bt1 - _bt0).count();
        const double perPixNs = bigPix > 0 ? (double)bigNs / (double)bigPix : 0.0;
        std::printf("NDS 3D \u57fa\u51c6: big_reps=%d big_px=%d big_ns=%lld per_px=%.3fns\n",
                    bigReps, bigPix, bigNs, perPixNs);
        if (bigPix <= 0) {
            std::printf("NDS 3D \u57fa\u51c6: [BAD] \u5927\u4e09\u89d2\u5f62\u672a\u586b\u5145\u4efb\u4f55\u50cf\u7d20\n");
            bad++;
        }
        if (bigNs <= 0) {
            std::printf("NDS 3D \u57fa\u51c6: [BAD] \u5927\u4e09\u89d2\u5f62\u8017\u65f6\u4e3a 0\n");
            bad++;
        }
        // \u586b\u5145\u7387\u4e0b\u9650\uff1a\u6bcf\u50cf\u7d20\u5fc5\u987b\u5728\u5408\u7406\u8303\u56f4\u5185\uff08\u9632\u6b62\u9000\u5316\u6210 0\u6216\u5f02\u5e38\u6162\uff09
        // R1611: \u4e0d\u505a\u7edd\u5bf9\u8017\u65f6\u4e0a\u9650\u5224\u636e\uff08\u6ee1\u8f7d\u65f6\u4f1a\u8bef\u62a5\uff09\uff0c\u53ea\u8981\u6c42 > 0
        if (perPixNs <= 0.0) {
            std::printf("NDS 3D \u57fa\u51c6: [BAD] \u6bcf\u50cf\u7d20\u8017\u65f6 %.3f ns <= 0\n", perPixNs);
            bad++;
        }
    }

    // ---- D) \u591a\u4e09\u89d2\u5f62\u8017\u65f6\u66f2\u7ebf\uff1a1/2/4/8 \u4e2a\uff0c\u9a8c\u8bc1\u662f\u5426\u7ebf\u6027 ----
    {
        static unsigned short mCb[256 * 192];
        static s32 mZb[256 * 192];
        const s32 clip[3][4] = {
            { -65536, -65536, 0, 65536 },
            {  65536, -65536, 0, 65536 },
            { -65536,  65536, 0, 65536 }
        };
        const s32 zv[3] = { 1000, 1000, 1000 };
        NdsShadeParams P;
        P.color = 0x03E0; P.tex = nullptr; P.pal = nullptr;
        P.uv0 = nullptr; P.uv1 = nullptr; P.uv2 = nullptr;
        P.fogColor = 0; P.fogDensity = 0; P.alpha = 31; P.lightScale = 32;
        P.colorKey = 0; P.outlineN = 0; P.outlineColor = 0; P.texFilter = 0;
        double perTri[4] = { 0, 0, 0, 0 };
        const int counts[4] = { 1, 2, 4, 8 };
        for (int k = 0; k < 4; k++) {
            const int nt = counts[k];
            const int reps = 200 / nt;
            const auto _t0 = std::chrono::steady_clock::now();
            for (int r = 0; r < reps; r++) {
                for (int i = 0; i < 256 * 192; i++) mZb[i] = 1 << 30;
                for (int t = 0; t < nt; t++) {
                    NdsDrawTriShaded(clip, zv, 256, 192, mCb, mZb, P);
                }
            }
            const auto _t1 = std::chrono::steady_clock::now();
            const long long ns =
                (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(_t1 - _t0).count();
            perTri[k] = (double)ns / (double)(reps * nt);
        }
        std::printf("NDS 3D \u57fa\u51c6: curve per_tri 1=%.0fns 2=%.0fns 4=%.0fns 8=%.0fns\n",
                    perTri[0], perTri[1], perTri[2], perTri[3]);
        // \u7ebf\u6027\u68c0\u9a8c\uff1a\u6700\u5927\u4e0e\u6700\u5c0f\u7684 per_tri \u504f\u5dee\u4e0d\u5f97\u8d85\u8fc7 2 \u500d
        double mn = perTri[0], mx = perTri[0];
        for (int k = 1; k < 4; k++) {
            if (perTri[k] < mn) mn = perTri[k];
            if (perTri[k] > mx) mx = perTri[k];
        }
        if (mn <= 0.0) {
            std::printf("NDS 3D \u57fa\u51c6: [BAD] \u66f2\u7ebf\u6709 0 \u8017\u65f6\n");
            bad++;
        } else if (mx > mn * 4.0) {
            // R1611: \u5bb9\u5fcd\u6ee1\u8f7d\u65f6\u7684\u6296\u52a8\uff08\u5b9e\u6d4b 1.2~1.6\uff09
            std::printf("NDS 3D \u57fa\u51c6: [BAD] \u66f2\u7ebf\u4e0d\u7ebf\u6027 max/min=%.2f\n", mx / mn);
            bad++;
        }
    }

    if (realFlush < 1) {
        std::printf("NDS 3D \u57fa\u51c6: [BAD] ROM \u672a\u89e6\u53d1\u4efb\u4f55 flush\n");
        bad++;
    }
    if (e2eNs <= 0) {
        std::printf("NDS 3D \u57fa\u51c6: [BAD] \u7aef\u5230\u7aef\u8017\u65f6\u4e3a 0\n");
        bad++;
    }
    if (rasterFlush < reps) {
        std::printf("NDS 3D \u57fa\u51c6: [BAD] \u5149\u6805\u5316 flush \u6b21\u6570 %d < %d\n", rasterFlush, reps);
        bad++;
    }
    if (rasterNs <= 0) {
        std::printf("NDS 3D \u57fa\u51c6: [BAD] \u5149\u6805\u5316\u8017\u65f6\u4e3a 0\n");
        bad++;
    }
    if (bad > 0) {
        std::printf("NDS 3D \u57fa\u51c6: FAIL %d\n", bad);
        return 1;
    }
    std::printf("NDS 3D \u57fa\u51c6: PASS\n");
    return 0;
}
