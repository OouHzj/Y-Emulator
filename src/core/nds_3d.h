#ifndef NDS_3D_H
#define NDS_3D_H
// R1564: NDS 3D \u77e9\u9635\u6808\uff0816.16 \u5b9a\u70b9\uff09\u3002\u53ea\u505a\u6570\u503c\uff0c\u4e0d\u4e0a\u5c4f\u3002
#include <cstring>
#include <cmath>

// R1589: 用定宽类型，避开 LP64 下 int64_t == long 的 typedef 冲突
#include <cstdint>
typedef std::int32_t  s32;
typedef std::uint32_t u32;
typedef std::int64_t  s64;

struct NdsMtx4 {
    s32 m[16];   // row-major, 16.16 fixed point

    void Identity() {
        for (int i = 0; i < 16; i++) m[i] = 0;
        m[0] = m[5] = m[10] = m[15] = 65536;
    }
    static s32 MulFix(s32 a, s32 b) { return (s32)(((s64)a * (s64)b) >> 16); }
    static NdsMtx4 Mul(const NdsMtx4& a, const NdsMtx4& b) {
        NdsMtx4 r;
        for (int i = 0; i < 4; i++)
            for (int j = 0; j < 4; j++) {
                s64 acc = 0;
                for (int k = 0; k < 4; k++) acc += (s64)a.m[i * 4 + k] * (s64)b.m[k * 4 + j];
                r.m[i * 4 + j] = (s32)(acc >> 16);
            }
        return r;
    }
    void SetTranslation(s32 x, s32 y, s32 z) {
        Identity();
        m[3] = x; m[7] = y; m[11] = z;
    }
    void SetScale(s32 x, s32 y, s32 z) {
        Identity();
        m[0] = x; m[5] = y; m[10] = z;
    }
    void SetRotZ(s32 sinv, s32 cosv) {
        Identity();
        m[0] = cosv; m[1] = -sinv;
        m[4] = sinv; m[5] = cosv;
    }
    void Transform(const s32 v[4], s32 out[4]) const {
        for (int i = 0; i < 4; i++) {
            s64 acc = 0;
            for (int k = 0; k < 4; k++) acc += (s64)m[i * 4 + k] * (s64)v[k];
            out[i] = (s32)(acc >> 16);
        }
    }
};

// \u6700\u5c0f\u77e9\u9635\u6808\uff08\u6700\u591a 8 \u5c42\uff09
struct NdsMtxStack {
    NdsMtx4 st[8];
    int top;   // \u6307\u5411\u5f53\u524d\u9876\uff08-1 = \u7a7a\uff09
    NdsMtxStack() : top(0) {}
    void Reset() { top = 0; st[0].Identity(); }
    NdsMtx4& Cur() { return st[top]; }
    bool Push() {
        if (top + 1 >= 8) return false;
        st[top + 1] = st[top];
        top++;
        return true;
    }
    bool Pop() {
        if (top <= 0) return false;
        top--;
        return true;
    }
};


// ---- R1565: 平面三角形光栅化（中心采样）----
inline s32 NdsEdge(s32 ax, s32 ay, s32 bx, s32 by, s32 px, s32 py) {
    return (s32)(((s64)(bx - ax) * (s64)(py - ay) - (s64)(by - ay) * (s64)(px - ax)) >> 16);
}

inline int NdsRasterTriFlat(const s32 xs[3], const s32 ys[3], unsigned char* buf, int w, int h, unsigned char color) {
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (xs[i] < minx) minx = xs[i];
        if (xs[i] > maxx) maxx = xs[i];
        if (ys[i] < miny) miny = ys[i];
        if (ys[i] > maxy) maxy = ys[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            const s32 e0 = NdsEdge(xs[0], ys[0], xs[1], ys[1], cx, cy);
            const s32 e1 = NdsEdge(xs[1], ys[1], xs[2], ys[2], cx, cy);
            const s32 e2 = NdsEdge(xs[2], ys[2], xs[0], ys[0], cx, cy);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) {
                buf[py * w + px] = color;
                n++;
            }
        }
    }
    return n;
}


// ---- R1566: 带深度缓存的光栅化（平面 Z）----
inline int NdsRasterTriZ(const s32 xs[3], const s32 ys[3], s32 zval,
                         unsigned char* buf, s32* zbuf, int w, int h, unsigned char color) {
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (xs[i] < minx) minx = xs[i];
        if (xs[i] > maxx) maxx = xs[i];
        if (ys[i] < miny) miny = ys[i];
        if (ys[i] > maxy) maxy = ys[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            const s32 e0 = NdsEdge(xs[0], ys[0], xs[1], ys[1], cx, cy);
            const s32 e1 = NdsEdge(xs[1], ys[1], xs[2], ys[2], cx, cy);
            const s32 e2 = NdsEdge(xs[2], ys[2], xs[0], ys[0], cx, cy);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) {
                const int idx = py * w + px;
                if (zval < zbuf[idx]) { zbuf[idx] = zval; buf[idx] = color; n++; }
            }
        }
    }
    return n;
}


// ---- R1567: 最近邻纹理采样（双线留 R1568+）----
inline unsigned char NdsSampleTex(const unsigned char* tex, int tw, int th, s32 u, s32 v) {
    int tx = (int)(((s64)u * tw) >> 16);
    int ty = (int)(((s64)v * th) >> 16);
    if (tx < 0) tx = 0;
    if (ty < 0) ty = 0;
    if (tx >= tw) tx = tw - 1;
    if (ty >= th) ty = th - 1;
    return tex[ty * tw + tx];
}

inline void NdsRasterTexQuad(const unsigned char* tex, int tw, int th,
                             unsigned char* out, int dw, int dh) {
    for (int y = 0; y < dh; y++) {
        const int ty = (int)(((s64)y * th) / dh);
        for (int x = 0; x < dw; x++) {
            const int tx = (int)(((s64)x * tw) / dw);
            out[y * dw + x] = tex[ty * tw + tx];
        }
    }
}


// ---- R1568: 逐像素 Z 插值（重心坐标）----
inline s64 NdsEdge64(s32 ax, s32 ay, s32 bx, s32 by, s32 px, s32 py) {
    return (s64)(bx - ax) * (s64)(py - ay) - (s64)(by - ay) * (s64)(px - ax);
}

inline int NdsRasterTriZInterp(const s32 xs[3], const s32 ys[3], const s32 zs[3],
                               unsigned char* buf, s32* zbuf, int w, int h, unsigned char color) {
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (xs[i] < minx) minx = xs[i];
        if (xs[i] > maxx) maxx = xs[i];
        if (ys[i] < miny) miny = ys[i];
        if (ys[i] > maxy) maxy = ys[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    s64 area = NdsEdge64(xs[0], ys[0], xs[1], ys[1], xs[2], ys[2]);
    if (area == 0) return 0;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(xs[1], ys[1], xs[2], ys[2], cx, cy);
            s64 e1 = NdsEdge64(xs[2], ys[2], xs[0], ys[0], cx, cy);
            s64 e2 = NdsEdge64(xs[0], ys[0], xs[1], ys[1], cx, cy);
            if (area < 0) { e0 = -e0; e1 = -e1; e2 = -e2; area = -area; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s64 zsum = e0 * (s64)zs[0] + e1 * (s64)zs[1] + e2 * (s64)zs[2];
            const s32 z = (s32)(zsum / area);
            const int idx = py * w + px;
            if (z < zbuf[idx]) { zbuf[idx] = z; buf[idx] = color; n++; }
        }
    }
    return n;
}


// ---- R1569: 双线性纹理过滤 ----
inline unsigned char NdsSampleTexBilinear(const unsigned char* tex, int tw, int th, s32 u, s32 v) {
    const float fx = (float)(((s64)u * tw) >> 16) + (float)((((s64)u * tw) & 0xFFFF)) / 65536.0f - 0.5f;
    const float fy = (float)(((s64)v * th) >> 16) + (float)((((s64)v * th) & 0xFFFF)) / 65536.0f - 0.5f;
    int x0 = (int)std::floor(fx), y0 = (int)std::floor(fy);
    const float ax = fx - (float)x0, ay = fy - (float)y0;
    int x1 = x0 + 1, y1 = y0 + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x0 >= tw) x0 = tw - 1;
    if (x1 >= tw) x1 = tw - 1;
    if (y0 >= th) y0 = th - 1;
    if (y1 >= th) y1 = th - 1;
    const float c00 = tex[y0 * tw + x0], c10 = tex[y0 * tw + x1];
    const float c01 = tex[y1 * tw + x0], c11 = tex[y1 * tw + x1];
    const float top = c00 * (1.0f - ax) + c10 * ax;
    const float bot = c01 * (1.0f - ax) + c11 * ax;
    const float c = top * (1.0f - ay) + bot * ay;
    int r = (int)(c + 0.5f);
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    return (unsigned char)r;
}


// ---- R1571: 调色板纹理（4bpp / 8bpp）----
// 注意：4bpp 下**字节 i = 像素 2i 与 2i+1**（低四位在前）。
inline int NdsTexelIndex(const unsigned char* tex, int tw, int x, int y, int bpp) {
    if (bpp == 4) {
        const unsigned char b = tex[y * (tw / 2) + (x >> 1)];
        return (x & 1) ? (b >> 4) : (b & 0x0F);
    }
    return tex[y * tw + x];
}

inline unsigned short NdsSampleTexPal(const unsigned char* tex, int tw, int th, int bpp,
                                      const unsigned short* pal, s32 u, s32 v) {
    int x = (int)(((s64)u * tw) >> 16);
    int y = (int)(((s64)v * th) >> 16);
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= tw) x = tw - 1;
    if (y >= th) y = th - 1;
    return pal[NdsTexelIndex(tex, tw, x, y, bpp) & 0xFF];
}


// ---- R1572: 纹理坐标模式（clamp / wrap）----
inline int NdsWrapCoord(int v, int n, int mode) {
    if (mode == 0) {                       // clamp
        if (v < 0) return 0;
        if (v >= n) return n - 1;
        return v;
    }
    int r = v % n;                         // wrap
    if (r < 0) r += n;
    return r;
}

inline unsigned char NdsSampleTexMode(const unsigned char* tex, int tw, int th,
                                      s32 u, s32 v, int mode) {
    const int rawx = (int)(((s64)u * tw) >> 16);
    const int rawy = (int)(((s64)v * th) >> 16);
    const int x = NdsWrapCoord(rawx, tw, mode);
    const int y = NdsWrapCoord(rawy, th, mode);
    return tex[y * tw + x];
}


// ---- R1573: 雾表查找与混合 ----
// fogTable: 32 项（0..31），density 越大遮盖越强。
inline int NdsFogAmount(int density, int depthIdx) {
    if (density <= 0) return 0;
    if (density >= 31) return 32;
    const int a = (density * (depthIdx + 1)) / 32;
    return a > 32 ? 32 : a;
}

// 5-bit 各通道向雾色靠拢，am=0 不变、am=32 全雾色
inline unsigned short NdsFogBlend(unsigned short c, unsigned short fog, int am) {
    if (am <= 0) return c;
    if (am >= 32) return fog;
    const int r = ((c & 31) * (32 - am) + (fog & 31) * am) / 32;
    const int g = (((c >> 5) & 31) * (32 - am) + ((fog >> 5) & 31) * am) / 32;
    const int b = (((c >> 10) & 31) * (32 - am) + ((fog >> 10) & 31) * am) / 32;
    return (unsigned short)(r | (g << 5) | (b << 10));
}


// ---- R1574: 3D 层与 2D 层合成 ----
// prio3d / prio2d：数字小 = 更靠前。alpha2d：0..32（NDS BLDALPHA 口径）。
// 3D 层不带 alpha（不透明）；2D 层按 alpha2d 与 3D 混合。
inline unsigned short NdsComposite(unsigned short c3d, unsigned short c2d,
                                   int prio3d, int prio2d, int alpha2d) {
    if (c3d == 0) return c2d;                 // 3D 本像素为空 ⇒ 2D 直接输出
    if (c2d == 0) return c3d;                 // 2D 本像素为空 ⇒ 3D 直接输出
    if (prio3d < prio2d) return c3d;          // 3D 更靠前，且不透明
    if (prio2d < prio3d) {                    // 2D 更靠前：按 alpha 与 3D 混合
        if (alpha2d <= 0) return c3d;
        if (alpha2d >= 32) return c2d;
        const int r = ((c2d & 31) * alpha2d + (c3d & 31) * (32 - alpha2d)) / 32;
        const int g = (((c2d >> 5) & 31) * alpha2d + ((c3d >> 5) & 31) * (32 - alpha2d)) / 32;
        const int b = (((c2d >> 10) & 31) * alpha2d + ((c3d >> 10) & 31) * (32 - alpha2d)) / 32;
        return (unsigned short)(r | (g << 5) | (b << 10));
    }
    return c2d;                               // 同优先：2D 在上
}


// ---- R1576: 顶点光照（法线点积，16.16 定点）----
// 光强 = clamp(dot(normal, lightDir), 0, 1) * intensity，返回 0..32。
inline int NdsVertexLight(const s32 n[3], const s32 lightDir[3], int intensity) {
    // 先把两个向量归一化到 16.16（近似：除以模长）
    s64 nl = 0, ll = 0;
    for (int i = 0; i < 3; i++) {
        nl += (s64)n[i] * n[i];
        ll += (s64)lightDir[i] * lightDir[i];
    }
    if (nl == 0 || ll == 0) return 0;
    // 模长开方（整数迭代，避免浮点）
    s64 sn = 0, sl = 0;
    while ((sn + 1) * (sn + 1) <= nl) sn++;
    while ((sl + 1) * (sl + 1) <= ll) sl++;
    if (sn == 0 || sl == 0) return 0;
    s64 dot = 0;
    for (int i = 0; i < 3; i++) dot += (s64)n[i] * lightDir[i];
    if (dot <= 0) return 0;
    // dot / (sn*sl) ∈ [0,1] ⇒ * 32
    const s64 v = (dot * 32) / (sn * sl);
    int r = (int)v;
    if (r > 32) r = 32;
    if (r < 0) r = 0;
    if (intensity < 32) r = (r * intensity) / 32;
    return r;
}


// ---- R1577: 重心属性插值（颜色 / UV）----
// 每个顶点带 attr[3]（一个 16.16 标量），逐像素插值后写入 outAttr。
inline int NdsRasterTriAttr(const s32 xs[3], const s32 ys[3], const s32 attrs[3],
                            unsigned char* buf, s32* outAttr, int w, int h, unsigned char color) {
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (xs[i] < minx) minx = xs[i];
        if (xs[i] > maxx) maxx = xs[i];
        if (ys[i] < miny) miny = ys[i];
        if (ys[i] > maxy) maxy = ys[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w) x1 = w;
    if (y1 > h) y1 = h;
    s64 area = NdsEdge64(xs[0], ys[0], xs[1], ys[1], xs[2], ys[2]);
    if (area == 0) return 0;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(xs[1], ys[1], xs[2], ys[2], cx, cy);
            s64 e1 = NdsEdge64(xs[2], ys[2], xs[0], ys[0], cx, cy);
            s64 e2 = NdsEdge64(xs[0], ys[0], xs[1], ys[1], cx, cy);
            s64 ar = area;
            if (ar < 0) { e0 = -e0; e1 = -e1; e2 = -e2; ar = -ar; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s64 asum = e0 * (s64)attrs[0] + e1 * (s64)attrs[1] + e2 * (s64)attrs[2];
            const int idx = py * w + px;
            buf[idx] = color;
            outAttr[idx] = (s32)(asum / ar);
            n++;
        }
    }
    return n;
}


// ---- R1578: NDC → 屏幕坐标（透视除法 + 视口变换）----
// 输入 clip 坐标（x,y,z,w，16.16）；输出屏幕坐标（同样 16.16，含 0.5 像素中心偏移）。
// w <= 0 ⇒ 在相机后面，返回 false。
inline bool NdsToScreen(const s32 clip[4], int sw, int sh, s32 out[2]) {
    if (clip[3] <= 0) return false;
    const s64 invw = ((s64)65536 * 65536) / clip[3];          // 1/w in 16.16
    const s64 ndcx = ((s64)clip[0] * invw) >> 16;             // x/w
    const s64 ndcy = ((s64)clip[1] * invw) >> 16;             // y/w
    // NDC [-1,1] -> [0,sw]
    const s64 sx = ((ndcx + 65536) * (s64)sw * 65536) / (2 * 65536);
    const s64 sy = ((65536 - ndcy) * (s64)sh * 65536) / (2 * 65536);   // Y 轴翻转
    out[0] = (s32)sx;
    out[1] = (s32)sy;
    return true;
}


// ---- R1579: 完整管线（clip 顶点 → 屏幕像素）----
// clip: 3 顶点 x 4 分量（x,y,z,w，16.16）；zUsed 为 3 个深度。
inline int NdsDrawTri(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                      unsigned short* colorBuf, s32* zBuf, unsigned short color) {
    s32 sx[3], sy[3];
    for (int i = 0; i < 3; i++) {
        s32 o[2];
        if (!NdsToScreen(clip[i], sw, sh, o)) return 0;   // 任一顶点在相机后 ⇒ 整个丢弃
        sx[i] = o[0];
        sy[i] = o[1];
    }
    // 用已有的 Z 插值光栅化（输出到临时 8bit 缓存再转 u16）
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    s64 area = NdsEdge64(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
    if (area == 0) return 0;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(sx[1], sy[1], sx[2], sy[2], cx, cy);
            s64 e1 = NdsEdge64(sx[2], sy[2], sx[0], sy[0], cx, cy);
            s64 e2 = NdsEdge64(sx[0], sy[0], sx[1], sy[1], cx, cy);
            s64 ar = area;
            if (ar < 0) { e0 = -e0; e1 = -e1; e2 = -e2; ar = -ar; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s32 z = (s32)((e0 * (s64)zvals[0] + e1 * (s64)zvals[1] + e2 * (s64)zvals[2]) / ar);
            const int idx = py * sw + px;
            if (z < zBuf[idx]) { zBuf[idx] = z; colorBuf[idx] = color; n++; }
        }
    }
    return n;
}


// ---- R1581: GE 命令 FIFO（打包命令解析）----
// 打包格式：cmd = (paramCount & 0xFFFF) | (opcode << 16)
//   paramCount > 0  ⇒ 后续 paramCount 个字为参数
//   paramCount == 0 ⇒ 当前字的低 16 位即参数（即时命令）
enum {
    GE_MTX_MODE      = 0x10,
    GE_MTX_PUSH      = 0x11,
    GE_MTX_POP       = 0x12,
    GE_MTX_IDENTITY  = 0x14,
    GE_MTX_LOAD_4x4  = 0x15,
    GE_COLOR         = 0x20,
    GE_NORMAL        = 0x21,
    GE_TEXCOORD      = 0x22,
    GE_VTX_16        = 0x23,
    GE_VTX_XY        = 0x25,
    GE_POLYGON_ATTR  = 0x29,
    GE_COLOR_KEY     = 0x3A,
    GE_OUTLINE       = 0x3B,
    GE_TEXFILTER     = 0x3C,
    GE_TEXIMAGE      = 0x2A,
    GE_LIGHT_VECTOR  = 0x31,
    GE_FOG_COLOR     = 0x38,
    GE_FOG_OFFSET    = 0x39,
    GE_BEGIN_VTXS    = 0x40,
    GE_END_VTXS      = 0x41,
    GE_SWAP_BUFFERS  = 0x50,
};

// 每条命令的参数个数（打包格式下 paramCount 字段与之不符时以本表为准修正）
inline int NdsGeParamCount(int opcode) {
    switch (opcode) {
    case GE_MTX_MODE: return 1;
    case GE_MTX_PUSH: return 0;
    case GE_MTX_POP: return 1;
    case GE_MTX_IDENTITY: return 0;
    case GE_MTX_LOAD_4x4: return 16;
    case GE_COLOR: return 1;
    case GE_NORMAL: return 1;
    case GE_TEXCOORD: return 1;
    case GE_VTX_16: return 2;
    case GE_VTX_XY: return 1;
    case GE_POLYGON_ATTR: return 1;
    case GE_COLOR_KEY: return 1;
    case GE_OUTLINE: return 1;
    case GE_TEXFILTER: return 1;
    case GE_TEXIMAGE: return 1;
    case GE_LIGHT_VECTOR: return 1;
    case GE_FOG_COLOR: return 1;
    case GE_FOG_OFFSET: return 1;
    case GE_BEGIN_VTXS: return 1;
    case GE_END_VTXS: return 0;
    case GE_SWAP_BUFFERS: return 1;
    default: return -1;   // 未知命令
    }
}

struct NdsGeFifo {
    u32 pendingOp;        // 正在等参数的 opcode（-1 = 空）
    int pendingLeft;      // 还需几个参数
    int matrixMode;
    int vtxInPrim;        // 当前 BEGIN_VTXS 下已收到多少顶点
    int primType;
    int totalVtx;
    int unknownOps;
    int overflows;        // 参数溢出计数
    int swaps;
    NdsGeFifo() { Reset(); }
    void Reset() {
        pendingOp = 0xFFFFFFFFu; pendingLeft = 0;
        matrixMode = 0; vtxInPrim = 0; primType = 0;
        totalVtx = 0; unknownOps = 0; overflows = 0; swaps = 0;
    }
    void Dispatch(u32 opcode, u32 param) {
        switch (opcode) {
        case GE_MTX_MODE: matrixMode = (int)(param & 3); break;
        case GE_MTX_PUSH: case GE_MTX_IDENTITY: case GE_MTX_LOAD_4x4: break;
        case GE_MTX_POP: break;
        case GE_BEGIN_VTXS: primType = (int)(param & 3); vtxInPrim = 0; break;
        case GE_END_VTXS: totalVtx += vtxInPrim; vtxInPrim = 0; break;
        case GE_VTX_16: case GE_VTX_XY: vtxInPrim++; break;
        case GE_SWAP_BUFFERS: swaps++; break;
        default: break;
        }
    }
    // 写入一个 32 位字；返回是否被当作参数消耗
    bool Write(u32 word) {
        if (pendingLeft > 0) {
            // 只在**最后一个参数**到达时派发一次：
            // 否则 VTX_16 的 2 个参数会被数成 2 个顶点。
            pendingLeft--;
            if (pendingLeft == 0) {
                Dispatch(pendingOp, word);
                pendingOp = 0xFFFFFFFFu;
            }
            return true;
        }
        const u32 cnt = word & 0xFFFFu;
        const u32 op = (word >> 16) & 0xFFu;
        if (cnt == 0) {
            // 即时命令：低 16 位就是参数
            const int need = NdsGeParamCount((int)op);
            if (need < 0) { unknownOps++; return false; }
            Dispatch(op, word & 0xFFFFu);
            return false;
        }
        const int need = NdsGeParamCount((int)op);
        if (need < 0) { unknownOps++; pendingLeft = (int)cnt; pendingOp = op; return false; }
        pendingOp = op;
        pendingLeft = (int)cnt;
        return false;
    }
};


// R1591 forward decl
inline int NdsDrawTriAlpha(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                           unsigned short* colorBuf, s32* zBuf, unsigned short color,
                           unsigned short fogColor, int fogDensity, int alpha);

// ---- R1595: 统一像素着色参数 ----
// 设计目的：以前每加一个效果（雾/alpha/光照/纹理）都要
// 新增一个 NdsDrawTriXxx 变体并修改签名；现在只填这个结构体。
struct NdsShadeParams {
    unsigned short color;            // 基础颜色（5-5-5）
    const unsigned char* tex;        // 8x8 索引纹理（可空）
    const unsigned short* pal;       // 调色板（可空）
    const s32* uv0;                  // 三个顶点的 UV（可空）
    const s32* uv1;
    const s32* uv2;
    unsigned short fogColor;
    int fogDensity;                  // 0..31
    int alpha;                       // 0..31（31 = 不透明）
    int lightScale;                  // 0..32（32 = 原色）
    unsigned short colorKey;         // R1598: 0 = 关，否则该色丢弃
    int outlineN;                    // R1600: 0 = 关；否则 min(e)/area < 1/N ⇒ 描边
    unsigned short outlineColor;     // R1600: 描边色
    int texFilter;                   // R1601: 0=最近邻 1=双线性
};

// 单一光栅化 + 着色：顺序 = 采样→光照→雾→alpha→深度写入
inline int NdsDrawTriShaded(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                            unsigned short* colorBuf, s32* zBuf, const NdsShadeParams& P) {
    s32 sx[3], sy[3];
    for (int i = 0; i < 3; i++) {
        s32 o[2];
        if (!NdsToScreen(clip[i], sw, sh, o)) return 0;
        sx[i] = o[0]; sy[i] = o[1];
    }
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    s64 area = NdsEdge64(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
    if (area == 0) return 0;
    const bool useTex = (P.tex && P.pal && P.uv0 && P.uv1 && P.uv2);
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(sx[1], sy[1], sx[2], sy[2], cx, cy);
            s64 e1 = NdsEdge64(sx[2], sy[2], sx[0], sy[0], cx, cy);
            s64 e2 = NdsEdge64(sx[0], sy[0], sx[1], sy[1], cx, cy);
            s64 ar = area;
            if (ar < 0) { e0 = -e0; e1 = -e1; e2 = -e2; ar = -ar; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s32 z = (s32)((e0 * (s64)zvals[0] + e1 * (s64)zvals[1] + e2 * (s64)zvals[2]) / ar);
            const int idx = py * sw + px;
            if (z >= zBuf[idx]) continue;

            unsigned short c = P.color;
            // R1598: 纯色路径也要比对色键
            if (!useTex && P.colorKey != 0 && c == P.colorKey) continue;
            if (useTex) {
                const s32 uu = (s32)((e0 * (s64)P.uv0[0] + e1 * (s64)P.uv1[0] + e2 * (s64)P.uv2[0]) / ar);
                const s32 vv = (s32)((e0 * (s64)P.uv0[1] + e1 * (s64)P.uv1[1] + e2 * (s64)P.uv2[1]) / ar);
                int tx = (int)(((s64)uu * 8) >> 16), ty = (int)(((s64)vv * 8) >> 16);
                if (tx < 0) tx = 0;
                if (ty < 0) ty = 0;
                if (tx > 7) tx = 7;
                if (ty > 7) ty = 7;
                if (P.texFilter == 1) {
                    // R1601: 双线性 —— 先插值索引，再查调色板
                    const unsigned char fi = NdsSampleTexBilinear(P.tex, 8, 8, uu, vv);
                    c = P.pal[fi];
                } else {
                    c = P.pal[P.tex[ty * 8 + tx] & 0xFF];
                }
                // R1598: 色键比对「采样原始色」（在雾之前）
                if (P.colorKey != 0 && c == P.colorKey) continue;
            }
            if (P.fogDensity > 0) {
                int am = (int)(((s64)z * P.fogDensity) / 65536);
                if (am < 0) am = 0;
                if (am > 32) am = 32;
                c = NdsFogBlend(c, P.fogColor, am);
            }
            if (P.lightScale < 32) {
                const int k = P.lightScale < 0 ? 0 : P.lightScale;
                const int lr = ((c & 31) * k) / 32;
                const int lg = (((c >> 5) & 31) * k) / 32;
                const int lb = (((c >> 10) & 31) * k) / 32;
                c = (unsigned short)(lr | (lg << 5) | (lb << 10));
            }
            if (P.alpha < 31) {
                if (P.alpha <= 0) continue;
                const unsigned short bg = colorBuf[idx];
                const int r = ((c & 31) * P.alpha + (bg & 31) * (31 - P.alpha)) / 31;
                const int g = (((c >> 5) & 31) * P.alpha + ((bg >> 5) & 31) * (31 - P.alpha)) / 31;
                const int b = (((c >> 10) & 31) * P.alpha + ((bg >> 10) & 31) * (31 - P.alpha)) / 31;
                c = (unsigned short)(r | (g << 5) | (b << 10));
            }
            // R1600: 卡通描边 —— 重心最小分量 < 1/N 则在边上
            if (P.outlineN > 0) {
                s64 emin = e0;
                if (e1 < emin) emin = e1;
                if (e2 < emin) emin = e2;
                if (emin * (s64)P.outlineN < ar) c = P.outlineColor;
            }
            zBuf[idx] = z;
            colorBuf[idx] = c;
            n++;
        }
    }
    return n;
}

// R1590 forward decl
inline int NdsDrawTriFog(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                         unsigned short* colorBuf, s32* zBuf,
                         unsigned short color, unsigned short fogColor, int density);

// R1588 forward decl
inline int NdsDrawTriTex(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                         unsigned short* colorBuf, s32* zBuf,
                         const unsigned char* tex, const unsigned short* pal,
                         const s32 uv0[2], const s32 uv1[2], const s32 uv2[2],
                         unsigned short fogColor, int fogDensity, int alpha, int lightScale);

// ---- R1583: GE 命令流 → 画面 ----
// 把 FIFO 收到的顶点累积起来，每收满 3 个就画一个三角形。
struct NdsGeRender {
    s32 vx[64][4];      // 最多 64 个顶点缓存
    s32 vz[64];
    unsigned short vcol[64];   // R1585: 每个顶点入队时的颜色
    s32 vuv[64][2];            // R1588: 每个顶点的 UV（16.16）
    int vlight[64];            // R1594: 每个顶点的光强 0..32（32=原色）
    // R1628: 按顶点快照的着色参数——使 flush 时机不再影响结果
    unsigned short vfog[64];   // 雾色
    unsigned char vfogd[64];   // 雾浓度
    unsigned char valpha[64];  // 半透明
    unsigned short vkey[64];   // 色键
    unsigned char voutn[64];   // 描边宽
    unsigned short voutc[64];  // 描边色
    unsigned char vflt[64];    // 纹理滤波
    unsigned char vusetex[64]; // 是否用纹理
    bool useTex = false;       // R1588: 是否走纹理
    const unsigned char* tex = nullptr;
    const unsigned short* texPal = nullptr;
    unsigned short fogColor = 0;   // R1590: 雾色（5-5-5）
    int fogDensity = 0;            // R1590: 0..31
    int polyAlpha = 31;            // R1591: 0..31（ 31 = 不透明）
    unsigned short colorKey = 0;   // R1598: 0 = 关
    int outlineN = 0;              // R1600: 0 = 关
    unsigned short outlineColor = 0;
    int texFilter = 0;             // R1601
    int vtxPushed = 0;   // R1628: 累计入队顶点数（不受 flush 消费影响）
    int vcount;
    unsigned short color;   // 当前颜色（5-5-5）
    int drawn;
    int tris;
    NdsGeRender() { Reset(); }
    void Reset() {
        vcount = 0; vtxPushed = 0; drawn = 0; tris = 0; color = 0x7C00;
    }
    void AddVertex(s32 x, s32 y, s32 z) {
        if (vcount >= 64) return;
        vx[vcount][0] = x; vx[vcount][1] = y; vx[vcount][2] = z; vx[vcount][3] = 65536;
        vz[vcount] = z;
        vcol[vcount] = color;   // R1585: 颜色跟顶点走
        vuv[vcount][0] = 0; vuv[vcount][1] = 0;
        vlight[vcount] = 32;   // R1594: 默认全亮
        // R1628: 快照着色参数
        vfog[vcount] = fogColor; vfogd[vcount] = (unsigned char)fogDensity;
        valpha[vcount] = (unsigned char)polyAlpha; vkey[vcount] = colorKey;
        voutn[vcount] = (unsigned char)outlineN; voutc[vcount] = outlineColor;
        vflt[vcount] = (unsigned char)texFilter;
        vusetex[vcount] = useTex ? 1 : 0;
        vtxPushed++;   // R1628
        vcount++;
    }
    // 每收到 3 个顶点就画一个三角形（不消费缓存，按滑动窗口）
    // R1638: \u4fdd\u7559\u6a21\u5f0f\u5f00\u5173\uff08false = \u73b0\u6709\u5373\u65f6\u6a21\u5f0f\uff0c\u884c\u4e3a\u4e0d\u53d8\uff09
    bool retained = false;

    // R1638: \u4efb\u610f\u4e09\u4e2a\u4e0b\u6807\u7684\u4e09\u89d2\u5f62\u63d0\u4ea4
    int Flush3(int ia, int ib, int ic, int sw, int sh, unsigned short* cb, s32* zb) {
        if (ia < 0 || ib < 0 || ic < 0 || ia >= vcount || ib >= vcount || ic >= vcount) return 0;
        const int idx3[3] = { ia, ib, ic };
        s32 clip[3][4];
        s32 zs[3];
        for (int i = 0; i < 3; i++) {
            const int si = idx3[i];
            for (int k = 0; k < 4; k++) clip[i][k] = vx[si][k];
            zs[i] = vz[si];
        }
        NdsShadeParams P;
        P.color = vcol[ia];
        const bool ut = (vusetex[ia] != 0);
        P.tex = ut ? tex : nullptr;
        P.pal = ut ? texPal : nullptr;
        P.uv0 = ut ? vuv[ia] : nullptr;
        P.uv1 = ut ? vuv[ib] : nullptr;
        P.uv2 = ut ? vuv[ic] : nullptr;
        P.fogColor = vfog[ia];
        P.fogDensity = vfogd[ia];
        P.alpha = valpha[ia];
        P.lightScale = vlight[ia];
        P.colorKey = vkey[ia];
        P.outlineN = voutn[ia];
        P.outlineColor = voutc[ia];
        P.texFilter = vflt[ia];
        const int n = NdsDrawTriShaded(clip, zs, sw, sh, cb, zb, P);
        if (n > 0) tris++;
        drawn += n;
        return n;
    }

    // R1638: \u5373\u65f6\u6a21\u5f0f\u7684\u63d0\u4ea4\uff08\u8fde\u7eed\u4e09\u4e2a\u4e0b\u6807\uff09
    int Flush(s32 startIdx, int sw, int sh, unsigned short* cb, s32* zb) {
        return Flush3((int)startIdx, (int)startIdx + 1, (int)startIdx + 2, sw, sh, cb, zb);
    }

    // R1638: END_VTXS \u65f6\u6309 primType \u63d0\u4ea4\uff08\u4ec5 retained \u751f\u6548\uff09
    //   0=\u4e09\u89d2\u5f62 1=\u56db\u8fb9\u5f62 2=strip 3=fan
    int EndPrim(int primType, int sw, int sh, unsigned short* cb, s32* zb) {
        if (!retained) return 0;
        int nt = 0;
        const int n = vcount;
        if (primType == 0) {
            for (int t = 0; t + 3 <= n; t += 3) { Flush3(t, t + 1, t + 2, sw, sh, cb, zb); nt++; }
        } else if (primType == 1) {
            for (int t = 0; t + 4 <= n; t += 4) {
                Flush3(t, t + 1, t + 2, sw, sh, cb, zb);
                Flush3(t, t + 2, t + 3, sw, sh, cb, zb);
                nt += 2;
            }
        } else if (primType == 2) {
            for (int t = 0; t + 3 <= n; t++) {
                if (t & 1) Flush3(t + 1, t, t + 2, sw, sh, cb, zb);
                else       Flush3(t, t + 1, t + 2, sw, sh, cb, zb);
                nt++;
            }
        } else if (primType == 3) {
            for (int t = 1; t + 2 <= n; t++) { Flush3(0, t, t + 1, sw, sh, cb, zb); nt++; }
        }
        vcount = 0;
        return nt;
    }
};


// ---- R1588: 带纹理的三角形（UV 重心插值 + 最近邻采样）----
inline int NdsDrawTriTex(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                         unsigned short* colorBuf, s32* zBuf,
                         const unsigned char* tex, const unsigned short* pal,
                         const s32 uv0[2], const s32 uv1[2], const s32 uv2[2],
                         unsigned short fogColor, int fogDensity, int alpha, int lightScale) {
    s32 sx[3], sy[3];
    for (int i = 0; i < 3; i++) {
        s32 o[2];
        if (!NdsToScreen(clip[i], sw, sh, o)) return 0;
        sx[i] = o[0]; sy[i] = o[1];
    }
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    s64 area = NdsEdge64(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
    if (area == 0) return 0;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(sx[1], sy[1], sx[2], sy[2], cx, cy);
            s64 e1 = NdsEdge64(sx[2], sy[2], sx[0], sy[0], cx, cy);
            s64 e2 = NdsEdge64(sx[0], sy[0], sx[1], sy[1], cx, cy);
            s64 ar = area;
            if (ar < 0) { e0 = -e0; e1 = -e1; e2 = -e2; ar = -ar; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s32 z = (s32)((e0 * (s64)zvals[0] + e1 * (s64)zvals[1] + e2 * (s64)zvals[2]) / ar);
            const int idx = py * sw + px;
            if (z >= zBuf[idx]) continue;
            // UV 插值
            const s32 uu = (s32)((e0 * (s64)uv0[0] + e1 * (s64)uv1[0] + e2 * (s64)uv2[0]) / ar);
            const s32 vv = (s32)((e0 * (s64)uv0[1] + e1 * (s64)uv1[1] + e2 * (s64)uv2[1]) / ar);
            // 8x8 最近邻采样（UV ∈ [0,65536)）
            int tx = (int)(((s64)uu * 8) >> 16), ty = (int)(((s64)vv * 8) >> 16);
            if (tx < 0) tx = 0;
            if (ty < 0) ty = 0;
            if (tx > 7) tx = 7;
            if (ty > 7) ty = 7;
            const int palIdx = tex[ty * 8 + tx] & 0xFF;
            unsigned short c = pal[palIdx];
            // R1590: 按 Z 混雾
            if (fogDensity > 0) {
                int am = (int)(((s64)z * fogDensity) / 65536);
                if (am < 0) am = 0;
                if (am > 32) am = 32;
                c = NdsFogBlend(c, fogColor, am);
            }
            zBuf[idx] = z;
            // R1594: 按光强缩放
            if (lightScale < 32) {
                const int k = lightScale < 0 ? 0 : lightScale;
                const int lr = ((c & 31) * k) / 32;
                const int lg = (((c >> 5) & 31) * k) / 32;
                const int lb = (((c >> 10) & 31) * k) / 32;
                c = (unsigned short)(lr | (lg << 5) | (lb << 10));
            }
            // R1591: alpha 混合（alpha=0 ⇒ 不写）
            if (alpha < 31) {
                if (alpha <= 0) continue;
                const unsigned short bg = colorBuf[idx];
                const int rr = ((c & 31) * alpha + (bg & 31) * (31 - alpha)) / 31;
                const int gg = (((c >> 5) & 31) * alpha + ((bg >> 5) & 31) * (31 - alpha)) / 31;
                const int bb = (((c >> 10) & 31) * alpha + ((bg >> 10) & 31) * (31 - alpha)) / 31;
                c = (unsigned short)(rr | (gg << 5) | (bb << 10));
            }
            colorBuf[idx] = c;
            n++;
        }
    }
    return n;
}


// ---- R1590: 带雾的三角形（按逐像素 Z 混雾）----
inline int NdsDrawTriFog(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                         unsigned short* colorBuf, s32* zBuf,
                         unsigned short color, unsigned short fogColor, int density) {
    s32 sx[3], sy[3];
    for (int i = 0; i < 3; i++) {
        s32 o[2];
        if (!NdsToScreen(clip[i], sw, sh, o)) return 0;
        sx[i] = o[0]; sy[i] = o[1];
    }
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    s64 area = NdsEdge64(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
    if (area == 0) return 0;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(sx[1], sy[1], sx[2], sy[2], cx, cy);
            s64 e1 = NdsEdge64(sx[2], sy[2], sx[0], sy[0], cx, cy);
            s64 e2 = NdsEdge64(sx[0], sy[0], sx[1], sy[1], cx, cy);
            s64 ar = area;
            if (ar < 0) { e0 = -e0; e1 = -e1; e2 = -e2; ar = -ar; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s32 z = (s32)((e0 * (s64)zvals[0] + e1 * (s64)zvals[1] + e2 * (s64)zvals[2]) / ar);
            const int idx2 = py * sw + px;
            if (z >= zBuf[idx2]) continue;
            // Z ∈ [0, 65536] 映射到雾量 0..32
            int am = (int)(((s64)z * density) / 65536);
            if (am < 0) am = 0;
            if (am > 32) am = 32;
            const unsigned short c = NdsFogBlend(color, fogColor, am);
            zBuf[idx2] = z;
            colorBuf[idx2] = c;
            n++;
        }
    }
    return n;
}


// ---- R1591: 带 alpha 与雾的三角形 ----
inline int NdsDrawTriAlpha(const s32 clip[3][4], const s32 zvals[3], int sw, int sh,
                           unsigned short* colorBuf, s32* zBuf, unsigned short color,
                           unsigned short fogColor, int fogDensity, int alpha) {
    s32 sx[3], sy[3];
    for (int i = 0; i < 3; i++) {
        s32 o[2];
        if (!NdsToScreen(clip[i], sw, sh, o)) return 0;
        sx[i] = o[0]; sy[i] = o[1];
    }
    int minx = 1 << 30, maxx = -(1 << 30), miny = 1 << 30, maxy = -(1 << 30);
    for (int i = 0; i < 3; i++) {
        if (sx[i] < minx) minx = sx[i];
        if (sx[i] > maxx) maxx = sx[i];
        if (sy[i] < miny) miny = sy[i];
        if (sy[i] > maxy) maxy = sy[i];
    }
    int x0 = (minx + 65535) >> 16, x1 = (maxx + 65535) >> 16;
    int y0 = (miny + 65535) >> 16, y1 = (maxy + 65535) >> 16;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    s64 area = NdsEdge64(sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]);
    if (area == 0) return 0;
    int n = 0;
    for (int py = y0; py < y1; py++) {
        for (int px = x0; px < x1; px++) {
            const s32 cx = px * 65536 + 32768, cy = py * 65536 + 32768;
            s64 e0 = NdsEdge64(sx[1], sy[1], sx[2], sy[2], cx, cy);
            s64 e1 = NdsEdge64(sx[2], sy[2], sx[0], sy[0], cx, cy);
            s64 e2 = NdsEdge64(sx[0], sy[0], sx[1], sy[1], cx, cy);
            s64 ar = area;
            if (ar < 0) { e0 = -e0; e1 = -e1; e2 = -e2; ar = -ar; }
            if (e0 < 0 || e1 < 0 || e2 < 0) continue;
            const s32 z = (s32)((e0 * (s64)zvals[0] + e1 * (s64)zvals[1] + e2 * (s64)zvals[2]) / ar);
            const int idx2 = py * sw + px;
            if (z >= zBuf[idx2]) continue;
            unsigned short c = color;
            if (fogDensity > 0) {
                int am = (int)(((s64)z * fogDensity) / 65536);
                if (am < 0) am = 0;
                if (am > 32) am = 32;
                c = NdsFogBlend(c, fogColor, am);
            }
            if (alpha < 31) {
                // 与已有背景混合：alpha=0 → 全透明（不写）
                if (alpha <= 0) continue;
                const unsigned short bg = colorBuf[idx2];
                const int a = alpha;
                const int r = ((c & 31) * a + (bg & 31) * (31 - a)) / 31;
                const int g = (((c >> 5) & 31) * a + ((bg >> 5) & 31) * (31 - a)) / 31;
                const int b = (((c >> 10) & 31) * a + ((bg >> 10) & 31) * (31 - a)) / 31;
                c = (unsigned short)(r | (g << 5) | (b << 10));
            }
            zBuf[idx2] = z;
            colorBuf[idx2] = c;
            n++;
        }
    }
    return n;
}

#endif
