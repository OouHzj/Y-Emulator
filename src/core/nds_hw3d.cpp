// nds_hw3d.cpp —— R1859: 自研 NDS 真机硬件 3D 几何引擎与透视校正纹理光栅化管线
//   设计目标：零第三方库、零新增 struct NDS 存档字段、支持真实商业 3D NDS 作品完整显示 3D 场景与角色。
#include "nds_hw3d.h"
#include "nds.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace nds3d {

namespace {

constexpr int kW = 256;
constexpr int kH = 192;
constexpr int kMaxPolys = 6144;
constexpr int kMaxVerts = 24576;

struct Mtx4 {
    s32 m[16];
};

static inline void MtxIdentity(Mtx4& d)
{
    std::memset(d.m, 0, sizeof(d.m));
    d.m[0] = d.m[5] = d.m[10] = d.m[15] = 4096;
}

// 行向量约定：res = a * b（先应用 a 再应用 b）
static inline Mtx4 MtxMul(const Mtx4& a, const Mtx4& b)
{
    Mtx4 r;
    for (int row = 0; row < 4; ++row) {
        const s32* ar = a.m + row * 4;
        for (int col = 0; col < 4; ++col) {
            const s64 sum = (s64)ar[0] * b.m[0 * 4 + col]
                          + (s64)ar[1] * b.m[1 * 4 + col]
                          + (s64)ar[2] * b.m[2 * 4 + col]
                          + (s64)ar[3] * b.m[3 * 4 + col];
            r.m[row * 4 + col] = (s32)(sum >> 12);
        }
    }
    return r;
}

static inline s32 SignExtend10(u32 v)
{
    v &= 0x3FFu;
    return (v & 0x200u) ? (s32)(v | 0xFFFFFC00u) : (s32)v;
}

static inline u16 Bgr555ToRgb565(u16 c)
{
    const u32 r = c & 31u;
    const u32 g = (c >> 5) & 31u;
    const u32 b = (c >> 10) & 31u;
    const u32 g6 = (g << 1) | (g >> 4);
    return (u16)((r << 11) | (g6 << 5) | b);
}

static inline u16 Rgb5ToRgb565(int r5, int g5, int b5)
{
    if (r5 < 0) r5 = 0; else if (r5 > 31) r5 = 31;
    if (g5 < 0) g5 = 0; else if (g5 > 31) g5 = 31;
    if (b5 < 0) b5 = 0; else if (b5 > 31) b5 = 31;
    const int g6 = (g5 << 1) | (g5 >> 4);
    return (u16)((r5 << 11) | (g6 << 5) | b5);
}

struct ClipVert {
    float x, y, z, w;
    float u, v;
    float r, g, b;   // 0..31
};

struct PolyRec {
    u32  attr;
    u32  texParam;
    u32  plttBase;
    u8   vpX1, vpY1, vpX2, vpY2;
    u8   vCount;     // 3 or 4
    ClipVert v[4];
};

// VRAM 纹理与调色板槽位视图（按 VBlank 瞬间快照映射，无额外拷贝）
struct VramTexView {
    const u8* texSlot[4] = {};   // 4 × 128 KB (512 KB)
    const u8* palSlot[6] = {};   // 6 × 16 KB (96 KB)

    void Build(const NDS& nds)
    {
        for (int i = 0; i < 4; ++i) texSlot[i] = nullptr;
        for (int i = 0; i < 6; ++i) palSlot[i] = nullptr;
        // Bank A..D -> Texture Slots 0..3（enable=0x80, MST=3）
        for (int b = 0; b < 4; ++b) {
            const u8 c = nds.vramCnt[b];
            if ((c & 0x87u) == 0x83u) {
                const int slot = (c >> 3) & 3;
                texSlot[slot] = nds.vram + (size_t)b * 0x20000u;
            }
        }
        // Bank E (64KB @ 0x80000, MST=3 -> Pal Slots 0..3)
        if ((nds.vramCnt[4] & 0x87u) == 0x83u) {
            for (int s = 0; s < 4; ++s) palSlot[s] = nds.vram + 0x80000u + (size_t)s * 0x4000u;
        }
        // Bank F (16KB @ 0x90000) & Bank G (16KB @ 0x94000), MST=3 -> Pal Slot (ofs&1) + (ofs&2)*2
        for (int b = 5; b <= 6; ++b) {
            const u8 c = nds.vramCnt[b];
            if ((c & 0x87u) == 0x83u) {
                const int ofs = (c >> 3) & 3;
                const int slot = (ofs & 1) + ((ofs & 2) ? 4 : 0);
                if (slot < 6) {
                    palSlot[slot] = nds.vram + (b == 5 ? 0x90000u : 0x94000u);
                }
            }
        }
    }

    inline u8 ReadTex8(u32 addr) const
    {
        const u32 slot = (addr >> 17) & 3u;
        const u8* p = texSlot[slot];
        return p ? p[addr & 0x1FFFFu] : 0u;
    }

    inline u16 ReadTex16(u32 addr) const
    {
        const u32 slot = (addr >> 17) & 3u;
        const u8* p = texSlot[slot];
        if (!p) return 0u;
        const u32 o = addr & 0x1FFFEu;
        return (u16)(p[o] | (p[o + 1] << 8));
    }

    inline u32 ReadTex32(u32 addr) const
    {
        const u32 slot = (addr >> 17) & 3u;
        const u8* p = texSlot[slot];
        if (!p) return 0u;
        const u32 o = addr & 0x1FFFCu;
        return (u32)p[o] | ((u32)p[o + 1] << 8) | ((u32)p[o + 2] << 16) | ((u32)p[o + 3] << 24);
    }

    inline u16 ReadPal16(u32 byteAddr) const
    {
        const u32 slot = byteAddr >> 14;
        if (slot >= 6u) return 0u;
        const u8* p = palSlot[slot];
        if (!p) return 0u;
        const u32 o = byteAddr & 0x3FFEu;
        return (u16)(p[o] | (p[o + 1] << 8));
    }
};

struct Hw3dState {
    // 打包 FIFO 解码器
    u32  packedCmds = 0;
    u8   curCmd = 0;
    int  paramNeed = 0;
    int  paramHave = 0;
    u32  params[32] = {};

    // 4 套矩阵与栈
    int  mtxMode = 0;
    Mtx4 projMtx;
    Mtx4 posMtx;
    Mtx4 vecMtx;
    Mtx4 texMtx;
    Mtx4 clipMtx;
    bool clipDirty = true;

    Mtx4 projStack;
    Mtx4 posStack[32];
    Mtx4 vecStack[32];
    Mtx4 texStack;
    int  projSp = 0;
    int  posSp = 0;
    int  texSp = 0;

    // 顶点与材质状态
    s16  vtxX = 0, vtxY = 0, vtxZ = 0;
    s16  texS = 0, texT = 0;
    s16  rawS = 0, rawT = 0;
    u8   colR = 31, colG = 31, colB = 31;

    u16  matDif = 0x7FFF, matAmb = 0, matSpe = 0, matEmi = 0;
    bool useShininess = false;
    u8   shininessTbl[128] = {};
    s32  lightDir[4][3] = {};
    s32  halfVec[4][3] = {};
    u16  lightCol[4] = {};

    u32  nextPolyAttr = 0x001F00C0u;
    u32  curPolyAttr = 0x001F00C0u;
    u32  texParam = 0;
    u32  plttBase = 0;
    u8   vpX1 = 0, vpY1 = 0, vpX2 = 255, vpY2 = 191;

    // 当前图元装配
    bool inPrim = false;
    int  primType = 0;
    int  stripCount = 0;
    ClipVert primBuf[4];
    int  primVCount = 0;

    // 硬件测试回读寄存器
    bool boxTestPass = true;
    s32  posResult[4] = {};
    s16  vecResult[3] = {};

    // 3D 渲染控制寄存器（0x04000320..0x040003FF）
    u16  disp3dCnt = 0;
    u16  edgeColors[8] = {};
    u8   alphaTestRef = 0;
    u32  clearColor = 0;
    u16  clearDepth = 0x7FFF;
    u16  clrImgOfs = 0;
    u32  fogColor = 0;
    u16  fogOffset = 0;
    u8   fogTable[32] = {};
    u16  toonTable[32] = {};

    // 双缓冲多边形提交队列
    std::vector<PolyRec> buildList;
    std::vector<PolyRec> renderList;
    bool swapPending = false;
    bool wBuffering = false;
    bool nextWBuffering = false;

    // 最终光栅化帧缓冲（1x 固定缓冲 + 2x/3x 按需高分缓冲与边缘/雾效辅助缓冲）
    u16  frameColor[kW * kH] = {};
    u8   frameAlpha[kW * kH] = {};
    std::vector<u16>   hiColor;
    std::vector<u8>    hiAlpha;
    std::vector<float> hiDepth;
    std::vector<u8>    hiPolyId;
    std::vector<u8>    hiFogFlag;
    std::vector<u8>    hiStencil;
    std::vector<u8>    hiTransPid;
    int  hiW = kW;
    int  hiH = kH;
    int  lastScale = 1;
    bool hasFrame = false;
    u32  swapCount = 0;
    u32  lastPolyCount = 0;
    u32  lastTriDrawn = 0;

    // R1862: 2x/3x 高分合成时保存引擎 A 底层 2D 色与顶层优先遮挡掩码（1x 零开销）
    u16  savedUnder2d[kW * kH] = {};
    u8   savedTag[kW * kH] = {};
    u16  savedMasterBrightA = 0;
    bool has2dMask = false;

    void EnsureTargetSize(int scale)
    {
        if (scale < 1) scale = 1;
        if (scale > 3) scale = 3;
        const int tw = kW * scale;
        const int th = kH * scale;
        const size_t n = (size_t)tw * (size_t)th;
        if (hiColor.size() != n) {
            hiColor.assign(n, 0);
            hiAlpha.assign(n, 0);
            hiDepth.assign(n, 1.0f);
            hiPolyId.assign(n, 0);
            hiFogFlag.assign(n, 0);
            hiStencil.assign(n, 0);
            hiTransPid.assign(n, 0xFFu);
        }
        hiW = tw;
        hiH = th;
        lastScale = scale;
    }

    void ResetAll()
    {
        packedCmds = 0; curCmd = 0; paramNeed = 0; paramHave = 0;
        mtxMode = 0;
        MtxIdentity(projMtx); MtxIdentity(posMtx); MtxIdentity(vecMtx); MtxIdentity(texMtx);
        MtxIdentity(clipMtx); MtxIdentity(projStack); MtxIdentity(texStack);
        for (int i = 0; i < 32; ++i) { MtxIdentity(posStack[i]); MtxIdentity(vecStack[i]); }
        clipDirty = false;
        projSp = 0; posSp = 0; texSp = 0;
        vtxX = vtxY = vtxZ = 0;
        texS = texT = rawS = rawT = 0;
        colR = colG = colB = 31;
        matDif = 0x7FFF; matAmb = matSpe = matEmi = 0;
        useShininess = false;
        std::memset(shininessTbl, 0, sizeof(shininessTbl));
        std::memset(lightDir, 0, sizeof(lightDir));
        std::memset(halfVec, 0, sizeof(halfVec));
        std::memset(lightCol, 0, sizeof(lightCol));
        nextPolyAttr = curPolyAttr = 0x001F00C0u;
        texParam = 0; plttBase = 0;
        vpX1 = 0; vpY1 = 0; vpX2 = 255; vpY2 = 191;
        inPrim = false; primType = 0; stripCount = 0; primVCount = 0;
        boxTestPass = true;
        std::memset(posResult, 0, sizeof(posResult));
        std::memset(vecResult, 0, sizeof(vecResult));
        disp3dCnt = 0;
        std::memset(edgeColors, 0, sizeof(edgeColors));
        alphaTestRef = 0; clearColor = 0; clearDepth = 0x7FFF; clrImgOfs = 0;
        fogColor = 0; fogOffset = 0;
        std::memset(fogTable, 0, sizeof(fogTable));
        std::memset(toonTable, 0, sizeof(toonTable));
        buildList.clear();
        renderList.clear();
        buildList.reserve(2048);
        renderList.reserve(2048);
        swapPending = false; wBuffering = false; nextWBuffering = false;
        std::memset(frameColor, 0, sizeof(frameColor));
        std::memset(frameAlpha, 0, sizeof(frameAlpha));
        hiColor.clear(); hiAlpha.clear(); hiDepth.clear(); hiPolyId.clear(); hiFogFlag.clear();
        hiStencil.clear(); hiTransPid.clear();
        hiW = kW; hiH = kH; lastScale = 1;
        hasFrame = false;
        swapCount = 0; lastPolyCount = 0; lastTriDrawn = 0;
        std::memset(savedUnder2d, 0, sizeof(savedUnder2d));
        std::memset(savedTag, 0, sizeof(savedTag));
        savedMasterBrightA = 0;
        has2dMask = false;
    }

    inline void EnsureClipMtx()
    {
        if (clipDirty) {
            clipMtx = MtxMul(posMtx, projMtx);
            clipDirty = false;
        }
    }

    void ApplyMult(const Mtx4& m, bool affectVec)
    {
        switch (mtxMode) {
            case 0: projMtx = MtxMul(m, projMtx); clipDirty = true; break;
            case 1: posMtx  = MtxMul(m, posMtx);  clipDirty = true; break;
            case 2:
                posMtx = MtxMul(m, posMtx);
                if (affectVec) vecMtx = MtxMul(m, vecMtx);
                clipDirty = true;
                break;
            case 3: texMtx = MtxMul(m, texMtx); break;
        }
    }

    void ApplyLoad(const Mtx4& m)
    {
        switch (mtxMode) {
            case 0: projMtx = m; clipDirty = true; break;
            case 1: posMtx  = m; clipDirty = true; break;
            case 2: posMtx  = m; vecMtx = m; clipDirty = true; break;
            case 3: texMtx  = m; break;
        }
    }

    void ComputeNormalAndLight(u32 p)
    {
        const s32 nx0 = SignExtend10(p) << 3;         // 1.9 -> 4.12 ([-4096, 4088])
        const s32 ny0 = SignExtend10(p >> 10) << 3;
        const s32 nz0 = SignExtend10(p >> 20) << 3;

        // 纹理坐标模式 2：法线映射
        if (((texParam >> 30) & 3u) == 2u) {
            const s32 ts = (s32)(((s64)nx0 * texMtx.m[0] + (s64)ny0 * texMtx.m[4] + (s64)nz0 * texMtx.m[8]) >> 21);
            const s32 tt = (s32)(((s64)nx0 * texMtx.m[1] + (s64)ny0 * texMtx.m[5] + (s64)nz0 * texMtx.m[9]) >> 21);
            texS = (s16)(ts + rawS);
            texT = (s16)(tt + rawT);
        }

        // 法线经 vecMtx 变换（行向量 * 上 3x3）
        const s32 nx = (s32)(((s64)nx0 * vecMtx.m[0] + (s64)ny0 * vecMtx.m[4] + (s64)nz0 * vecMtx.m[8]) >> 12);
        const s32 ny = (s32)(((s64)nx0 * vecMtx.m[1] + (s64)ny0 * vecMtx.m[5] + (s64)nz0 * vecMtx.m[9]) >> 12);
        const s32 nz = (s32)(((s64)nx0 * vecMtx.m[2] + (s64)ny0 * vecMtx.m[6] + (s64)nz0 * vecMtx.m[10]) >> 12);

        int r = (int)(matEmi & 31u);
        int g = (int)((matEmi >> 5) & 31u);
        int b = (int)((matEmi >> 10) & 31u);

        const int dr = (int)(matDif & 31u), dg = (int)((matDif >> 5) & 31u), db = (int)((matDif >> 10) & 31u);
        const int ar = (int)(matAmb & 31u), ag = (int)((matAmb >> 5) & 31u), ab = (int)((matAmb >> 10) & 31u);
        const int sr = (int)(matSpe & 31u), sg = (int)((matSpe >> 5) & 31u), sb = (int)((matSpe >> 10) & 31u);

        const u32 lightMask = (inPrim ? curPolyAttr : nextPolyAttr) & 0xFu;
        for (int i = 0; i < 4; ++i) {
            if (!(lightMask & (1u << i))) continue;
            const int lr = (int)(lightCol[i] & 31u);
            const int lg = (int)((lightCol[i] >> 5) & 31u);
            const int lb = (int)((lightCol[i] >> 10) & 31u);

            // 漫反射系数 = max(0, -dot(N, L))
            s32 dif = (s32)(-((s64)nx * lightDir[i][0] + (s64)ny * lightDir[i][1] + (s64)nz * lightDir[i][2]) >> 12);
            if (dif < 0) dif = 0;
            if (dif > 4096) dif = 4096;

            // 镜面反射系数 = max(0, -dot(N, H))^2
            s32 spe = (s32)(-((s64)nx * halfVec[i][0] + (s64)ny * halfVec[i][1] + (s64)nz * halfVec[i][2]) >> 12);
            if (spe < 0) spe = 0;
            if (spe > 4096) spe = 4096;
            spe = (s32)(((s64)spe * spe) >> 12);
            if (useShininess) {
                const int si = std::min(127, std::max(0, (int)(spe >> 5)));
                spe = (s32)shininessTbl[si] << 4;
            }

            r += ((sr * lr * spe) >> 17) + ((dr * lr * dif) >> 17) + ((ar * lr) >> 5);
            g += ((sg * lg * spe) >> 17) + ((dg * lg * dif) >> 17) + ((ag * lg) >> 5);
            b += ((sb * lb * spe) >> 17) + ((db * lb * dif) >> 17) + ((ab * lb) >> 5);
        }
        colR = (u8)std::min(31, std::max(0, r));
        colG = (u8)std::min(31, std::max(0, g));
        colB = (u8)std::min(31, std::max(0, b));
    }

    void SubmitVertex()
    {
        if (!inPrim) return;
        EnsureClipMtx();

        // 纹理坐标模式 3：顶点位置变换
        s16 uFix = texS, vFix = texT;
        if (((texParam >> 30) & 3u) == 3u) {
            uFix = (s16)((((s64)vtxX * texMtx.m[0] + (s64)vtxY * texMtx.m[4] + (s64)vtxZ * texMtx.m[8]) >> 24) + rawS);
            vFix = (s16)((((s64)vtxX * texMtx.m[1] + (s64)vtxY * texMtx.m[5] + (s64)vtxZ * texMtx.m[9]) >> 24) + rawT);
        }

        const s64 cx = ((s64)vtxX * clipMtx.m[0] + (s64)vtxY * clipMtx.m[4] + (s64)vtxZ * clipMtx.m[8]  + ((s64)clipMtx.m[12] << 12)) >> 12;
        const s64 cy = ((s64)vtxX * clipMtx.m[1] + (s64)vtxY * clipMtx.m[5] + (s64)vtxZ * clipMtx.m[9]  + ((s64)clipMtx.m[13] << 12)) >> 12;
        const s64 cz = ((s64)vtxX * clipMtx.m[2] + (s64)vtxY * clipMtx.m[6] + (s64)vtxZ * clipMtx.m[10] + ((s64)clipMtx.m[14] << 12)) >> 12;
        const s64 cw = ((s64)vtxX * clipMtx.m[3] + (s64)vtxY * clipMtx.m[7] + (s64)vtxZ * clipMtx.m[11] + ((s64)clipMtx.m[15] << 12)) >> 12;

        ClipVert cv;
        cv.x = (float)cx;
        cv.y = (float)cy;
        cv.z = (float)cz;
        cv.w = (float)cw;
        cv.u = (float)uFix * (1.0f / 16.0f);
        cv.v = (float)vFix * (1.0f / 16.0f);
        cv.r = (float)colR;
        cv.g = (float)colG;
        cv.b = (float)colB;

        auto pushPoly = [&](const ClipVert* pts, int cnt) {
            if ((int)buildList.size() >= kMaxPolys) return;
            PolyRec pr;
            pr.attr = curPolyAttr;
            pr.texParam = texParam;
            pr.plttBase = plttBase;
            pr.vpX1 = vpX1; pr.vpY1 = vpY1; pr.vpX2 = vpX2; pr.vpY2 = vpY2;
            pr.vCount = (u8)cnt;
            for (int i = 0; i < cnt; ++i) pr.v[i] = pts[i];
            buildList.push_back(pr);
        };

        switch (primType) {
            case 0: {  // Separate Triangles
                primBuf[primVCount++] = cv;
                if (primVCount == 3) {
                    pushPoly(primBuf, 3);
                    primVCount = 0;
                }
                break;
            }
            case 1: {  // Separate Quads
                primBuf[primVCount++] = cv;
                if (primVCount == 4) {
                    pushPoly(primBuf, 4);
                    primVCount = 0;
                }
                break;
            }
            case 2: {  // Triangle Strips
                if (primVCount < 3) {
                    primBuf[primVCount++] = cv;
                    if (primVCount == 3) {
                        pushPoly(primBuf, 3);
                        stripCount = 1;
                    }
                } else {
                    if (stripCount & 1) {
                        ClipVert tri[3] = { primBuf[2], primBuf[1], cv };
                        pushPoly(tri, 3);
                    } else {
                        ClipVert tri[3] = { primBuf[1], primBuf[2], cv };
                        pushPoly(tri, 3);
                    }
                    primBuf[0] = primBuf[1];
                    primBuf[1] = primBuf[2];
                    primBuf[2] = cv;
                    stripCount++;
                }
                break;
            }
            case 3: {  // Quad Strips
                if (primVCount < 4) {
                    primBuf[primVCount++] = cv;
                    if (primVCount == 4) {
                        // GBATEK Quad Strip 顺序：v0, v1, v3, v2
                        ClipVert q[4] = { primBuf[0], primBuf[1], primBuf[3], primBuf[2] };
                        pushPoly(q, 4);
                        primBuf[0] = primBuf[2];
                        primBuf[1] = primBuf[3];
                        primVCount = 2;
                    }
                }
                break;
            }
        }
    }

    void DoBoxTest()
    {
        EnsureClipMtx();
        const s32 x0 = (s16)(params[0] & 0xFFFFu);
        const s32 y0 = (s16)(params[0] >> 16);
        const s32 z0 = (s16)(params[1] & 0xFFFFu);
        const s32 dx = (s16)(params[1] >> 16);
        const s32 dy = (s16)(params[2] & 0xFFFFu);
        const s32 dz = (s16)(params[2] >> 16);

        u32 allOut = 0x3Fu;
        for (int i = 0; i < 8; ++i) {
            const s32 x = x0 + ((i & 1) ? dx : 0);
            const s32 y = y0 + ((i & 2) ? dy : 0);
            const s32 z = z0 + ((i & 4) ? dz : 0);
            const s64 cx = ((s64)x * clipMtx.m[0] + (s64)y * clipMtx.m[4] + (s64)z * clipMtx.m[8]  + ((s64)clipMtx.m[12] << 12)) >> 12;
            const s64 cy = ((s64)x * clipMtx.m[1] + (s64)y * clipMtx.m[5] + (s64)z * clipMtx.m[9]  + ((s64)clipMtx.m[13] << 12)) >> 12;
            const s64 cz = ((s64)x * clipMtx.m[2] + (s64)y * clipMtx.m[6] + (s64)z * clipMtx.m[10] + ((s64)clipMtx.m[14] << 12)) >> 12;
            const s64 cw = ((s64)x * clipMtx.m[3] + (s64)y * clipMtx.m[7] + (s64)z * clipMtx.m[11] + ((s64)clipMtx.m[15] << 12)) >> 12;
            u32 code = 0;
            if (cx < -cw) code |= 1u;
            if (cx >  cw) code |= 2u;
            if (cy < -cw) code |= 4u;
            if (cy >  cw) code |= 8u;
            if (cz < -cw) code |= 16u;
            if (cz >  cw) code |= 32u;
            allOut &= code;
        }
        boxTestPass = (allOut == 0u);
    }

    void ExecuteCmd(u8 cmd)
    {
        switch (cmd) {
            case 0x00: break;
            case 0x10: mtxMode = (int)(params[0] & 3u); break;
            case 0x11: {  // MTX_PUSH
                if (mtxMode == 0) {
                    projStack = projMtx;
                    projSp = (projSp + 1) & 1;
                } else if (mtxMode == 1 || mtxMode == 2) {
                    posStack[posSp & 31] = posMtx;
                    vecStack[posSp & 31] = vecMtx;
                    posSp = (posSp + 1) & 63;
                } else {
                    texStack = texMtx;
                    texSp = (texSp + 1) & 1;
                }
                break;
            }
            case 0x12: {  // MTX_POP
                const s32 ofs = ((s32)(params[0] << 26)) >> 26;
                if (mtxMode == 0) {
                    projSp = (projSp - 1) & 1;
                    projMtx = projStack;
                    clipDirty = true;
                } else if (mtxMode == 1 || mtxMode == 2) {
                    posSp = (posSp - ofs) & 63;
                    posMtx = posStack[posSp & 31];
                    vecMtx = vecStack[posSp & 31];
                    clipDirty = true;
                } else {
                    texSp = (texSp - 1) & 1;
                    texMtx = texStack;
                }
                break;
            }
            case 0x13: {  // MTX_STORE
                const int idx = (int)(params[0] & 31u);
                if (mtxMode == 0) projStack = projMtx;
                else if (mtxMode == 1 || mtxMode == 2) { posStack[idx] = posMtx; vecStack[idx] = vecMtx; }
                else texStack = texMtx;
                break;
            }
            case 0x14: {  // MTX_RESTORE
                const int idx = (int)(params[0] & 31u);
                if (mtxMode == 0) { projMtx = projStack; clipDirty = true; }
                else if (mtxMode == 1 || mtxMode == 2) { posMtx = posStack[idx]; vecMtx = vecStack[idx]; clipDirty = true; }
                else texMtx = texStack;
                break;
            }
            case 0x15: {  // MTX_IDENTITY
                Mtx4 id; MtxIdentity(id);
                ApplyLoad(id);
                break;
            }
            case 0x16: {  // MTX_LOAD_4x4
                Mtx4 m;
                for (int i = 0; i < 16; ++i) m.m[i] = (s32)params[i];
                ApplyLoad(m);
                break;
            }
            case 0x17: {  // MTX_LOAD_4x3
                Mtx4 m; MtxIdentity(m);
                for (int r = 0; r < 4; ++r) {
                    m.m[r * 4 + 0] = (s32)params[r * 3 + 0];
                    m.m[r * 4 + 1] = (s32)params[r * 3 + 1];
                    m.m[r * 4 + 2] = (s32)params[r * 3 + 2];
                }
                ApplyLoad(m);
                break;
            }
            case 0x18: {  // MTX_MULT_4x4
                Mtx4 m;
                for (int i = 0; i < 16; ++i) m.m[i] = (s32)params[i];
                ApplyMult(m, true);
                break;
            }
            case 0x19: {  // MTX_MULT_4x3
                Mtx4 m; MtxIdentity(m);
                for (int r = 0; r < 4; ++r) {
                    m.m[r * 4 + 0] = (s32)params[r * 3 + 0];
                    m.m[r * 4 + 1] = (s32)params[r * 3 + 1];
                    m.m[r * 4 + 2] = (s32)params[r * 3 + 2];
                }
                ApplyMult(m, true);
                break;
            }
            case 0x1A: {  // MTX_MULT_3x3
                Mtx4 m; MtxIdentity(m);
                for (int r = 0; r < 3; ++r) {
                    m.m[r * 4 + 0] = (s32)params[r * 3 + 0];
                    m.m[r * 4 + 1] = (s32)params[r * 3 + 1];
                    m.m[r * 4 + 2] = (s32)params[r * 3 + 2];
                }
                ApplyMult(m, true);
                break;
            }
            case 0x1B: {  // MTX_SCALE（仅作用于 Position/Projection/Texture，不污染 Vector 法线阵）
                const s64 sx = (s32)params[0];
                const s64 sy = (s32)params[1];
                const s64 sz = (s32)params[2];
                auto scaleMtx = [&](Mtx4& d) {
                    for (int c = 0; c < 4; ++c) {
                        d.m[0 + c] = (s32)((sx * d.m[0 + c]) >> 12);
                        d.m[4 + c] = (s32)((sy * d.m[4 + c]) >> 12);
                        d.m[8 + c] = (s32)((sz * d.m[8 + c]) >> 12);
                    }
                };
                if (mtxMode == 0) {
                    scaleMtx(projMtx);
                    clipDirty = true;
                } else if (mtxMode == 1 || mtxMode == 2) {
                    scaleMtx(posMtx);
                    clipDirty = true;
                } else {
                    scaleMtx(texMtx);
                }
                break;
            }
            case 0x1C: {  // MTX_TRANS（直接更新第 3 行，与 MtxMul 逐位一致）
                const s64 tx = (s32)params[0];
                const s64 ty = (s32)params[1];
                const s64 tz = (s32)params[2];
                auto transMtx = [&](Mtx4& d) {
                    for (int c = 0; c < 4; ++c) {
                        const s64 sum = tx * d.m[0 + c] + ty * d.m[4 + c] + tz * d.m[8 + c]
                                      + ((s64)d.m[12 + c] << 12);
                        d.m[12 + c] = (s32)(sum >> 12);
                    }
                };
                switch (mtxMode) {
                    case 0: transMtx(projMtx); clipDirty = true; break;
                    case 1: transMtx(posMtx);  clipDirty = true; break;
                    case 2: transMtx(posMtx);  transMtx(vecMtx); clipDirty = true; break;
                    case 3: transMtx(texMtx);  break;
                }
                break;
            }
            case 0x20: {  // COLOR
                const u32 p = params[0];
                colR = (u8)(p & 31u);
                colG = (u8)((p >> 5) & 31u);
                colB = (u8)((p >> 10) & 31u);
                break;
            }
            case 0x21: ComputeNormalAndLight(params[0]); break;
            case 0x22: {  // TEXCOORD
                rawS = (s16)(params[0] & 0xFFFFu);
                rawT = (s16)(params[0] >> 16);
                if (((texParam >> 30) & 3u) == 1u) {
                    texS = (s16)(((s64)rawS * texMtx.m[0] + (s64)rawT * texMtx.m[4] + ((s64)texMtx.m[8] << 4) + ((s64)texMtx.m[12] << 4)) >> 12);
                    texT = (s16)(((s64)rawS * texMtx.m[1] + (s64)rawT * texMtx.m[5] + ((s64)texMtx.m[9] << 4) + ((s64)texMtx.m[13] << 4)) >> 12);
                } else {
                    texS = rawS;
                    texT = rawT;
                }
                break;
            }
            case 0x23: {  // VTX_16
                vtxX = (s16)(params[0] & 0xFFFFu);
                vtxY = (s16)(params[0] >> 16);
                vtxZ = (s16)(params[1] & 0xFFFFu);
                SubmitVertex();
                break;
            }
            case 0x24: {  // VTX_10
                vtxX = (s16)(SignExtend10(params[0]) << 6);
                vtxY = (s16)(SignExtend10(params[0] >> 10) << 6);
                vtxZ = (s16)(SignExtend10(params[0] >> 20) << 6);
                SubmitVertex();
                break;
            }
            case 0x25: {  // VTX_XY
                vtxX = (s16)(params[0] & 0xFFFFu);
                vtxY = (s16)(params[0] >> 16);
                SubmitVertex();
                break;
            }
            case 0x26: {  // VTX_XZ
                vtxX = (s16)(params[0] & 0xFFFFu);
                vtxZ = (s16)(params[0] >> 16);
                SubmitVertex();
                break;
            }
            case 0x27: {  // VTX_YZ
                vtxY = (s16)(params[0] & 0xFFFFu);
                vtxZ = (s16)(params[0] >> 16);
                SubmitVertex();
                break;
            }
            case 0x28: {  // VTX_DIFF
                vtxX = (s16)(vtxX + SignExtend10(params[0]));
                vtxY = (s16)(vtxY + SignExtend10(params[0] >> 10));
                vtxZ = (s16)(vtxZ + SignExtend10(params[0] >> 20));
                SubmitVertex();
                break;
            }
            case 0x29: nextPolyAttr = params[0]; break;
            case 0x2A: texParam = params[0]; break;
            case 0x2B: plttBase = params[0] & 0x1FFFu; break;
            case 0x30: {  // DIF_AMB
                matDif = (u16)(params[0] & 0x7FFFu);
                matAmb = (u16)((params[0] >> 16) & 0x7FFFu);
                if (params[0] & 0x8000u) {
                    colR = (u8)(matDif & 31u);
                    colG = (u8)((matDif >> 5) & 31u);
                    colB = (u8)((matDif >> 10) & 31u);
                }
                break;
            }
            case 0x31: {  // SPE_EMI
                matSpe = (u16)(params[0] & 0x7FFFu);
                useShininess = (params[0] & 0x8000u) != 0;
                matEmi = (u16)((params[0] >> 16) & 0x7FFFu);
                break;
            }
            case 0x32: {  // LIGHT_VECTOR
                const int id = (int)((params[0] >> 30) & 3u);
                const s32 lx0 = SignExtend10(params[0]) << 3;
                const s32 ly0 = SignExtend10(params[0] >> 10) << 3;
                const s32 lz0 = SignExtend10(params[0] >> 20) << 3;
                const s32 lx = (s32)(((s64)lx0 * vecMtx.m[0] + (s64)ly0 * vecMtx.m[4] + (s64)lz0 * vecMtx.m[8]) >> 12);
                const s32 ly = (s32)(((s64)lx0 * vecMtx.m[1] + (s64)ly0 * vecMtx.m[5] + (s64)lz0 * vecMtx.m[9]) >> 12);
                const s32 lz = (s32)(((s64)lx0 * vecMtx.m[2] + (s64)ly0 * vecMtx.m[6] + (s64)lz0 * vecMtx.m[10]) >> 12);
                lightDir[id][0] = lx; lightDir[id][1] = ly; lightDir[id][2] = lz;
                halfVec[id][0] = lx >> 1;
                halfVec[id][1] = ly >> 1;
                halfVec[id][2] = (lz - 4096) >> 1;
                break;
            }
            case 0x33: {  // LIGHT_COLOR
                const int id = (int)((params[0] >> 30) & 3u);
                lightCol[id] = (u16)(params[0] & 0x7FFFu);
                break;
            }
            case 0x34: {  // SHININESS
                for (int i = 0; i < 32; ++i) {
                    shininessTbl[i * 4 + 0] = (u8)(params[i] & 0xFFu);
                    shininessTbl[i * 4 + 1] = (u8)((params[i] >> 8) & 0xFFu);
                    shininessTbl[i * 4 + 2] = (u8)((params[i] >> 16) & 0xFFu);
                    shininessTbl[i * 4 + 3] = (u8)((params[i] >> 24) & 0xFFu);
                }
                break;
            }
            case 0x40: {  // BEGIN_VTXS
                inPrim = true;
                primType = (int)(params[0] & 3u);
                primVCount = 0;
                stripCount = 0;
                curPolyAttr = nextPolyAttr;
                break;
            }
            case 0x41: inPrim = false; break;
            case 0x50: {  // SWAP_BUFFERS
                nextWBuffering = (params[0] & 2u) != 0;
                renderList.swap(buildList);
                buildList.clear();
                swapPending = true;
                swapCount++;
                break;
            }
            case 0x60: {  // VIEWPORT
                vpX1 = (u8)(params[0] & 0xFFu);
                vpY1 = (u8)((params[0] >> 8) & 0xFFu);
                vpX2 = (u8)((params[0] >> 16) & 0xFFu);
                vpY2 = (u8)((params[0] >> 24) & 0xFFu);
                break;
            }
            case 0x70: DoBoxTest(); break;
            case 0x71: {  // POS_TEST
                EnsureClipMtx();
                vtxX = (s16)(params[0] & 0xFFFFu);
                vtxY = (s16)(params[0] >> 16);
                vtxZ = (s16)(params[1] & 0xFFFFu);
                posResult[0] = (s32)(((s64)vtxX * clipMtx.m[0] + (s64)vtxY * clipMtx.m[4] + (s64)vtxZ * clipMtx.m[8]  + ((s64)clipMtx.m[12] << 12)) >> 12);
                posResult[1] = (s32)(((s64)vtxX * clipMtx.m[1] + (s64)vtxY * clipMtx.m[5] + (s64)vtxZ * clipMtx.m[9]  + ((s64)clipMtx.m[13] << 12)) >> 12);
                posResult[2] = (s32)(((s64)vtxX * clipMtx.m[2] + (s64)vtxY * clipMtx.m[6] + (s64)vtxZ * clipMtx.m[10] + ((s64)clipMtx.m[14] << 12)) >> 12);
                posResult[3] = (s32)(((s64)vtxX * clipMtx.m[3] + (s64)vtxY * clipMtx.m[7] + (s64)vtxZ * clipMtx.m[11] + ((s64)clipMtx.m[15] << 12)) >> 12);
                break;
            }
            case 0x72: {  // VEC_TEST
                const s32 nx0 = SignExtend10(params[0]) << 3;
                const s32 ny0 = SignExtend10(params[0] >> 10) << 3;
                const s32 nz0 = SignExtend10(params[0] >> 20) << 3;
                vecResult[0] = (s16)(((s64)nx0 * vecMtx.m[0] + (s64)ny0 * vecMtx.m[4] + (s64)nz0 * vecMtx.m[8]) >> 12);
                vecResult[1] = (s16)(((s64)nx0 * vecMtx.m[1] + (s64)ny0 * vecMtx.m[5] + (s64)nz0 * vecMtx.m[9]) >> 12);
                vecResult[2] = (s16)(((s64)nx0 * vecMtx.m[2] + (s64)ny0 * vecMtx.m[6] + (s64)nz0 * vecMtx.m[10]) >> 12);
                break;
            }
            default: break;
        }
    }

    static inline int ParamCountFor(u8 cmd)
    {
        switch (cmd) {
            case 0x10: return 1;
            case 0x11: return 0;
            case 0x12: return 1;
            case 0x13: return 1;
            case 0x14: return 1;
            case 0x15: return 0;
            case 0x16: return 16;
            case 0x17: return 12;
            case 0x18: return 16;
            case 0x19: return 12;
            case 0x1A: return 9;
            case 0x1B: return 3;
            case 0x1C: return 3;
            case 0x20: return 1;
            case 0x21: return 1;
            case 0x22: return 1;
            case 0x23: return 2;
            case 0x24: return 1;
            case 0x25: return 1;
            case 0x26: return 1;
            case 0x27: return 1;
            case 0x28: return 1;
            case 0x29: return 1;
            case 0x2A: return 1;
            case 0x2B: return 1;
            case 0x30: return 1;
            case 0x31: return 1;
            case 0x32: return 1;
            case 0x33: return 1;
            case 0x34: return 32;
            case 0x40: return 1;
            case 0x41: return 0;
            case 0x50: return 1;
            case 0x60: return 1;
            case 0x70: return 3;
            case 0x71: return 2;
            case 0x72: return 1;
            default:   return 0;
        }
    }

    void DrainZeroParamCmds()
    {
        while (paramNeed == 0 && packedCmds != 0) {
            const u8 c = (u8)(packedCmds & 0xFFu);
            packedCmds >>= 8;
            if (c == 0) continue;
            const int n = ParamCountFor(c);
            if (n == 0) {
                ExecuteCmd(c);
            } else {
                curCmd = c;
                paramNeed = n;
                paramHave = 0;
                break;
            }
        }
    }

    void PushFifoWord(u32 v)
    {
        if (paramNeed > 0) {
            params[paramHave++] = v;
            if (paramHave >= paramNeed) {
                const u8 doneCmd = curCmd;
                paramNeed = 0;
                paramHave = 0;
                ExecuteCmd(doneCmd);
                DrainZeroParamCmds();
            }
            return;
        }
        packedCmds = v;
        DrainZeroParamCmds();
    }

    void PushDirectPort(u8 cmd, u32 v)
    {
        // 直接写端口 0x440..0x5FC 立即生效（零参数命令写任意值即触发）
        const int n = ParamCountFor(cmd);
        if (n == 0) {
            ExecuteCmd(cmd);
            return;
        }
        if (curCmd != cmd || paramNeed != n) {
            curCmd = cmd;
            paramNeed = n;
            paramHave = 0;
        }
        params[paramHave++] = v;
        if (paramHave >= paramNeed) {
            paramNeed = 0;
            paramHave = 0;
            ExecuteCmd(cmd);
        }
    }
};

Hw3dState g_hw3d;

// ---- 6 平面齐次视锥裁剪（Sutherland-Hodgman，防止 w<=0 除零或投影翻转）----
static inline float PlaneDist(const ClipVert& v, int plane)
{
    switch (plane) {
        case 0: return v.w + v.z;   // Near:  z >= -w
        case 1: return v.w - v.z;   // Far:   z <=  w
        case 2: return v.w + v.x;   // Left:  x >= -w
        case 3: return v.w - v.x;   // Right: x <=  w
        case 4: return v.w + v.y;   // Bot:   y >= -w
        default:return v.w - v.y;   // Top:   y <=  w
    }
}

static inline ClipVert LerpVert(const ClipVert& a, const ClipVert& b, float t)
{
    ClipVert o;
    o.x = a.x + (b.x - a.x) * t;
    o.y = a.y + (b.y - a.y) * t;
    o.z = a.z + (b.z - a.z) * t;
    o.w = a.w + (b.w - a.w) * t;
    o.u = a.u + (b.u - a.u) * t;
    o.v = a.v + (b.v - a.v) * t;
    o.r = a.r + (b.r - a.r) * t;
    o.g = a.g + (b.g - a.g) * t;
    o.b = a.b + (b.b - a.b) * t;
    return o;
}

static int ClipPolygon(const ClipVert* in, int inCount, ClipVert* out)
{
    // 6 平面 Cohen-Sutherland 出界码快速剔除 / 快速全内直通
    u32 andCode = 0x3Fu;
    u32 orCode = 0u;
    bool anyWBad = false;
    bool anyFront = false;
    for (int i = 0; i < inCount; ++i) {
        const float x = in[i].x;
        const float y = in[i].y;
        const float z = in[i].z;
        const float w = in[i].w;
        u32 code = 0u;
        if (x < -w) code |= 1u;
        if (x >  w) code |= 2u;
        if (y < -w) code |= 4u;
        if (y >  w) code |= 8u;
        if (z < -w) code |= 16u;
        if (z >  w) code |= 32u;
        if (w <= 1e-4f) anyWBad = true;
        if (w > 0.0f && z >= -w) anyFront = true;
        andCode &= code;
        orCode |= code;
    }
    if (andCode != 0u || !anyFront) return 0;
    if (orCode == 0u && !anyWBad) {
        for (int i = 0; i < inCount; ++i) out[i] = in[i];
        return inCount;
    }

    ClipVert bufA[12], bufB[12];
    for (int i = 0; i < inCount; ++i) bufA[i] = in[i];
    int cnt = inCount;

    static constexpr u32 kPlaneBit[6] = { 16u, 32u, 1u, 2u, 4u, 8u };
    ClipVert* src = bufA;
    ClipVert* dst = bufB;
    for (int plane = 0; plane < 6; ++plane) {
        if (!(orCode & kPlaneBit[plane])) continue;
        if (cnt < 3) return 0;
        int outN = 0;
        ClipVert prev = src[cnt - 1];
        float prevD = PlaneDist(prev, plane);
        for (int i = 0; i < cnt; ++i) {
            const ClipVert& cur = src[i];
            const float curD = PlaneDist(cur, plane);
            const bool prevIn = (prevD >= 0.0f);
            const bool curIn  = (curD >= 0.0f);
            if (curIn != prevIn) {
                const float denom = prevD - curD;
                const float t = (std::fabs(denom) > 1e-6f) ? (prevD / denom) : 0.0f;
                if (outN < 12) dst[outN++] = LerpVert(prev, cur, t);
            }
            if (curIn) {
                if (outN < 12) dst[outN++] = cur;
            }
            prev = cur;
            prevD = curD;
        }
        cnt = outN;
        std::swap(src, dst);
    }
    if (cnt < 3) return 0;
    for (int i = 0; i < cnt; ++i) out[i] = src[i];
    return cnt;
}

// 预解码纹理采样器：每个三角形仅解码一次参数，并预展开 4/16 色（及 A5I3）调色板，内循环零 VRAM 调色板查询
struct TexSampler {
    const VramTexView* tv = nullptr;
    int  texFmt = 0;
    int  w = 8, h = 8;
    int  wMask = 7, hMask = 7;
    int  wShift = 3;
    bool repS = false, repT = false;
    bool flipS = false, flipT = false;
    bool c0Trans = false;
    u32  texBase = 0;
    u32  palBase = 0;
    u16  pal16[16] = {};

    void Init(const VramTexView& view, u32 texParam, u32 plttBase)
    {
        tv      = &view;
        texFmt  = (int)((texParam >> 26) & 7u);
        const int ws = (int)((texParam >> 20) & 7u);
        const int hs = (int)((texParam >> 23) & 7u);
        wShift  = ws + 3;
        w       = 8 << ws;
        h       = 8 << hs;
        wMask   = w - 1;
        hMask   = h - 1;
        repS    = (texParam & (1u << 16)) != 0;
        repT    = (texParam & (1u << 17)) != 0;
        flipS   = (texParam & (1u << 18)) != 0;
        flipT   = (texParam & (1u << 19)) != 0;
        c0Trans = (texParam & (1u << 29)) != 0;
        texBase = (texParam & 0xFFFFu) << 3;
        palBase = (texFmt == 2) ? (plttBase << 3) : (plttBase << 4);
        if (texFmt == 2) {
            for (u32 i = 0; i < 4u; ++i) pal16[i] = view.ReadPal16(palBase + i * 2u);
        } else if (texFmt == 3) {
            for (u32 i = 0; i < 16u; ++i) pal16[i] = view.ReadPal16(palBase + i * 2u);
        } else if (texFmt == 6) {
            for (u32 i = 0; i < 8u; ++i) pal16[i] = view.ReadPal16(palBase + i * 2u);
        }
    }

    static inline int WrapCoord(int c, int size, int mask, bool rep, bool flip)
    {
        if (!rep) {
            if (c < 0) return 0;
            if (c >= size) return mask;
            return c;
        }
        if (flip && (c & size)) return mask - (c & mask);
        return c & mask;
    }

    // 采样 NDS 全部 7 种硬件纹理格式 -> 输出 r5, g5, b5, a5 (0..31)
    inline void Sample(int s, int t, int& outR, int& outG, int& outB, int& outA) const
    {
        const int u = WrapCoord(s, w, wMask, repS, flipS);
        const int v = WrapCoord(t, h, hMask, repT, flipT);
        const u32 pixIdx = (u32)((v << wShift) + u);

        u16 col15 = 0;
        outA = 31;

        switch (texFmt) {
            case 1: {  // A3I5
                const u8 b = tv->ReadTex8(texBase + pixIdx);
                const u32 idx = b & 31u;
                const u32 a3 = (b >> 5) & 7u;
                outA = (int)((a3 << 2) | (a3 >> 1));
                col15 = tv->ReadPal16(palBase + idx * 2u);
                break;
            }
            case 2: {  // 4-color (2bpp)
                const u8 b = tv->ReadTex8(texBase + (pixIdx >> 2));
                const u32 idx = (b >> ((pixIdx & 3u) * 2u)) & 3u;
                if (c0Trans && idx == 0u) { outA = 0; return; }
                col15 = pal16[idx];
                break;
            }
            case 3: {  // 16-color (4bpp)
                const u8 b = tv->ReadTex8(texBase + (pixIdx >> 1));
                const u32 idx = (pixIdx & 1u) ? (b >> 4) : (b & 15u);
                if (c0Trans && idx == 0u) { outA = 0; return; }
                col15 = pal16[idx];
                break;
            }
            case 4: {  // 256-color (8bpp)
                const u32 idx = tv->ReadTex8(texBase + pixIdx);
                if (c0Trans && idx == 0u) { outA = 0; return; }
                col15 = tv->ReadPal16(palBase + idx * 2u);
                break;
            }
            case 5: {  // 4x4 Compressed Texel (GBATEK 规范)
                const u32 blkX = (u32)(u >> 2), blkY = (u32)(v >> 2);
                const u32 blkIdx = (blkY << (wShift - 2)) + blkX;
                const u32 blkAddr = texBase + (blkIdx << 2);
                const u32 texelWord = tv->ReadTex32(blkAddr);
                const u32 pxInBlk = (u32)(((v & 3) << 2) | (u & 3));
                const u32 code = (texelWord >> (pxInBlk << 1)) & 3u;
                const u32 palIdxAddr = 0x20000u + ((blkAddr & 0x1FFFFu) >> 1) + ((blkAddr >= 0x40000u) ? 0x10000u : 0u);
                const u16 palData = tv->ReadTex16(palIdxAddr);
                const u32 pAddr = palBase + ((u32)(palData & 0x3FFFu) << 2);
                const u32 mode = (palData >> 14) & 3u;
                if (code == 0u) {
                    col15 = tv->ReadPal16(pAddr);
                } else if (code == 1u) {
                    col15 = tv->ReadPal16(pAddr + 2u);
                } else if (code == 2u) {
                    if (mode == 0u || mode == 2u) {
                        col15 = tv->ReadPal16(pAddr + 4u);
                    } else if (mode == 1u) {
                        const u16 c0 = tv->ReadPal16(pAddr), c1 = tv->ReadPal16(pAddr + 2u);
                        outR = (int)(((c0 & 31u) + (c1 & 31u)) >> 1);
                        outG = (int)((((c0 >> 5) & 31u) + ((c1 >> 5) & 31u)) >> 1);
                        outB = (int)((((c0 >> 10) & 31u) + ((c1 >> 10) & 31u)) >> 1);
                        return;
                    } else {
                        const u16 c0 = tv->ReadPal16(pAddr), c1 = tv->ReadPal16(pAddr + 2u);
                        outR = (int)(((c0 & 31u) * 5u + (c1 & 31u) * 3u) >> 3);
                        outG = (int)((((c0 >> 5) & 31u) * 5u + ((c1 >> 5) & 31u) * 3u) >> 3);
                        outB = (int)((((c0 >> 10) & 31u) * 5u + ((c1 >> 10) & 31u) * 3u) >> 3);
                        return;
                    }
                } else {
                    if (mode == 0u || mode == 1u) { outA = 0; return; }
                    if (mode == 2u) {
                        col15 = tv->ReadPal16(pAddr + 6u);
                    } else {
                        const u16 c0 = tv->ReadPal16(pAddr), c1 = tv->ReadPal16(pAddr + 2u);
                        outR = (int)(((c0 & 31u) * 3u + (c1 & 31u) * 5u) >> 3);
                        outG = (int)((((c0 >> 5) & 31u) * 3u + ((c1 >> 5) & 31u) * 5u) >> 3);
                        outB = (int)((((c0 >> 10) & 31u) * 3u + ((c1 >> 10) & 31u) * 5u) >> 3);
                        return;
                    }
                }
                break;
            }
            case 6: {  // A5I3
                const u8 b = tv->ReadTex8(texBase + pixIdx);
                const u32 idx = b & 7u;
                outA = (int)((b >> 3) & 31u);
                col15 = pal16[idx];
                break;
            }
            case 7: {  // Direct 15bpp
                const u16 raw = tv->ReadTex16(texBase + (pixIdx << 1));
                if (!(raw & 0x8000u)) { outA = 0; return; }
                col15 = raw;
                break;
            }
            default:
                outR = outG = outB = 31;
                return;
        }
        outR = (int)(col15 & 31u);
        outG = (int)((col15 >> 5) & 31u);
        outB = (int)((col15 >> 10) & 31u);
    }
};

struct ScrVert {
    float sx, sy, depth, invW;
    float uW, vW, rW, gW, bW;
    float r, g, b;
};

static inline float EdgeFn(float ax, float ay, float bx, float by, float cx, float cy)
{
    return (cx - ax) * (by - ay) - (cy - ay) * (bx - ax);
}

static void RasterTriangle(const ScrVert& v0, const ScrVert& v1, const ScrVert& v2,
                           const PolyRec& pr, const VramTexView& tv, bool isTranslucent,
                           int scale, int rw, int rh)
{
    const float area = EdgeFn(v0.sx, v0.sy, v1.sx, v1.sy, v2.sx, v2.sy);
    if (std::fabs(area) < 1e-4f) return;

    // 背面/正面剔除：NDC Y 向上逆时针正面经屏幕 Y 向下翻转后 EdgeFn(v0,v1,v2) > 0 为正面
    const bool renderBack  = (pr.attr & (1u << 6)) != 0;
    const bool renderFront = (pr.attr & (1u << 7)) != 0;
    if (!renderBack && !renderFront) return;
    const bool isFront = (area > 0.0f);
    if (isFront && !renderFront) return;
    if (!isFront && !renderBack) return;

    ScrVert a = v0, b = v1, c = v2;
    float invArea = 1.0f / area;
    if (area < 0.0f) {
        std::swap(b, c);
        invArea = -invArea;
    }

    int minX = (int)std::floor(std::min({ a.sx, b.sx, c.sx }));
    int maxX = (int)std::ceil(std::max({ a.sx, b.sx, c.sx }));
    int minY = (int)std::floor(std::min({ a.sy, b.sy, c.sy }));
    int maxY = (int)std::ceil(std::max({ a.sy, b.sy, c.sy }));

    const int vpMinX = (int)pr.vpX1 * scale;
    const int vpMaxX = std::min(rw - 1, ((int)pr.vpX2 + 1) * scale - 1);
    const int vpMinY = std::max(0, (191 - (int)pr.vpY2) * scale);
    const int vpMaxY = std::min(rh - 1, (192 - (int)pr.vpY1) * scale - 1);

    if (minX < vpMinX) minX = vpMinX;
    if (maxX > vpMaxX) maxX = vpMaxX;
    if (minY < vpMinY) minY = vpMinY;
    if (maxY > vpMaxY) maxY = vpMaxY;
    if (minX > maxX || minY > maxY) return;

    const int texFmt = (int)((pr.texParam >> 26) & 7u);
    const bool useTex = ((g_hw3d.disp3dCnt & 1u) != 0) && (texFmt != 0);
    const int polyMode = (int)((pr.attr >> 4) & 3u);
    const int polyAlpha = (int)((pr.attr >> 16) & 31u);
    const int baseAlpha = (polyAlpha == 0) ? 31 : polyAlpha;
    const bool alphaTest = (g_hw3d.disp3dCnt & 4u) != 0;
    const bool alphaBlend = (g_hw3d.disp3dCnt & 8u) != 0;
    const bool toonHighlight = (g_hw3d.disp3dCnt & 2u) != 0;
    const bool wBuf = g_hw3d.wBuffering;
    const bool xluDepthWr = (pr.attr & (1u << 11)) != 0;
    const bool equalDepth = (pr.attr & (1u << 14)) != 0;
    const u8   polyFog    = (u8)((pr.attr >> 15) & 1u);
    const u8   polyId     = (u8)((pr.attr >> 24) & 63u);
    const int aRef = alphaTest ? (int)g_hw3d.alphaTestRef : 0;

    if (!useTex && !(polyMode == 3 && polyId == 0) && alphaTest && baseAlpha <= aRef) return;

    TexSampler texSampler;
    if (useTex) texSampler.Init(tv, pr.texParam, pr.plttBase);

    // 增量边函数偏导 + Top-Left 填充规则（左/顶边含 0，右/底边严格 > 0，消除共享边重绘与缝隙）
    const float d0x = c.sy - b.sy, d0y = b.sx - c.sx;
    const float d1x = a.sy - c.sy, d1y = c.sx - a.sx;
    const float d2x = b.sy - a.sy, d2y = a.sx - b.sx;

    const float kStrictPos = std::numeric_limits<float>::min();
    const float th0 = ((d0x > 0.0f) || (d0x == 0.0f && d0y > 0.0f)) ? 0.0f : kStrictPos;
    const float th1 = ((d1x > 0.0f) || (d1x == 0.0f && d1y > 0.0f)) ? 0.0f : kStrictPos;
    const float th2 = ((d2x > 0.0f) || (d2x == 0.0f && d2y > 0.0f)) ? 0.0f : kStrictPos;

    const float startX = (float)minX + 0.5f;
    const float startY = (float)minY + 0.5f;
    float w0Row = EdgeFn(b.sx, b.sy, c.sx, c.sy, startX, startY);
    float w1Row = EdgeFn(c.sx, c.sy, a.sx, a.sy, startX, startY);
    float w2Row = EdgeFn(a.sx, a.sy, b.sx, b.sy, startX, startY);

    // 预计算屏幕空间仿射梯度（内循环单次累加，零重心乘加）
    const float l0x = d0x * invArea, l1x = d1x * invArea;
    const float l0y = d0y * invArea, l1y = d1y * invArea;
    const float l0Start = w0Row * invArea, l1Start = w1Row * invArea;

    const float aInvW = a.invW - c.invW, bInvW = b.invW - c.invW;
    const float dInvW_dx = aInvW * l0x + bInvW * l1x;
    const float dInvW_dy = aInvW * l0y + bInvW * l1y;
    float invWRow = c.invW + aInvW * l0Start + bInvW * l1Start;

    float dZ_dx = 0.0f, dZ_dy = 0.0f, zRow = 0.0f;
    if (!wBuf) {
        const float aZ = a.depth - c.depth, bZ = b.depth - c.depth;
        dZ_dx = aZ * l0x + bZ * l1x;
        dZ_dy = aZ * l0y + bZ * l1y;
        zRow = c.depth + aZ * l0Start + bZ * l1Start;
    }

    float dUW_dx = 0.0f, dUW_dy = 0.0f, uWRow = 0.0f;
    float dVW_dx = 0.0f, dVW_dy = 0.0f, vWRow = 0.0f;
    if (useTex) {
        const float aU = a.uW - c.uW, bU = b.uW - c.uW;
        const float aV = a.vW - c.vW, bV = b.vW - c.vW;
        dUW_dx = aU * l0x + bU * l1x;
        dUW_dy = aU * l0y + bU * l1y;
        uWRow = c.uW + aU * l0Start + bU * l1Start;
        dVW_dx = aV * l0x + bV * l1x;
        dVW_dy = aV * l0y + bV * l1y;
        vWRow = c.vW + aV * l0Start + bV * l1Start;
    }

    // 纯色三角形快速路径：三顶点 RGB 相同则跳过逐像素顶点色插值与 Toon 查表
    const bool flatCol = (a.r == b.r && a.r == c.r &&
                          a.g == b.g && a.g == c.g &&
                          a.b == b.b && a.b == c.b);
    int flatR = 0, flatG = 0, flatB = 0;
    u16 flatRgb565 = 0;
    float dRW_dx = 0.0f, dRW_dy = 0.0f, rWRow = 0.0f;
    float dGW_dx = 0.0f, dGW_dy = 0.0f, gWRow = 0.0f;
    float dBW_dx = 0.0f, dBW_dy = 0.0f, bWRow = 0.0f;
    if (flatCol) {
        flatR = (int)(a.r + 0.5f);
        flatG = (int)(a.g + 0.5f);
        flatB = (int)(a.b + 0.5f);
        if (flatR > 31) flatR = 31; else if (flatR < 0) flatR = 0;
        if (flatG > 31) flatG = 31; else if (flatG < 0) flatG = 0;
        if (flatB > 31) flatB = 31; else if (flatB < 0) flatB = 0;
        if (polyMode == 2) {
            const u16 tc = g_hw3d.toonTable[flatR & 31];
            if (toonHighlight) {
                flatR = std::min(31, flatR + (int)(tc & 31u));
                flatG = std::min(31, flatG + (int)((tc >> 5) & 31u));
                flatB = std::min(31, flatB + (int)((tc >> 10) & 31u));
            } else {
                flatR = (int)(tc & 31u);
                flatG = (int)((tc >> 5) & 31u);
                flatB = (int)((tc >> 10) & 31u);
            }
        }
        flatRgb565 = Rgb5ToRgb565(flatR, flatG, flatB);
    } else {
        const float aR = a.rW - c.rW, bR = b.rW - c.rW;
        const float aG = a.gW - c.gW, bG = b.gW - c.gW;
        const float aB = a.bW - c.bW, bB = b.bW - c.bW;
        dRW_dx = aR * l0x + bR * l1x; dRW_dy = aR * l0y + bR * l1y;
        rWRow = c.rW + aR * l0Start + bR * l1Start;
        dGW_dx = aG * l0x + bG * l1x; dGW_dy = aG * l0y + bG * l1y;
        gWRow = c.gW + aG * l0Start + bG * l1Start;
        dBW_dx = aB * l0x + bB * l1x; dBW_dy = aB * l0y + bB * l1y;
        bWRow = c.bW + aB * l0Start + bB * l1Start;
    }

    const bool needWAfterZ = !wBuf && (useTex || !flatCol);

    u16*   const baseCol  = (scale == 1) ? g_hw3d.frameColor : g_hw3d.hiColor.data();
    u8*    const baseAlp  = (scale == 1) ? g_hw3d.frameAlpha : g_hw3d.hiAlpha.data();
    float* const baseZ    = g_hw3d.hiDepth.data();
    u8*    const basePid  = g_hw3d.hiPolyId.data();
    u8*    const baseFog  = g_hw3d.hiFogFlag.data();
    u8*    const baseStn  = g_hw3d.hiStencil.data();
    u8*    const baseTpid = g_hw3d.hiTransPid.data();

    g_hw3d.lastTriDrawn++;

    for (int y = minY; y <= maxY; ++y) {
        const size_t rowOff = (size_t)y * (size_t)rw;
        u16*   dstCol  = baseCol  + rowOff;
        u8*    dstAlp  = baseAlp  + rowOff;
        float* dstZ    = baseZ    + rowOff;
        u8*    dstPid  = basePid  + rowOff;
        u8*    dstFog  = baseFog  + rowOff;
        u8*    dstStn  = baseStn  + rowOff;
        u8*    dstTpid = baseTpid + rowOff;

        float w0 = w0Row, w1 = w1Row, w2 = w2Row;
        float invW = 0.0f, zVal = 0.0f, uW = 0.0f, vW = 0.0f;
        float rW = 0.0f, gW = 0.0f, bW = 0.0f;
        bool entered = false;

        for (int x = minX; x <= maxX; ++x, w0 += d0x, w1 += d1x, w2 += d2x) {
            if (w0 < th0 || w1 < th1 || w2 < th2) {
                if (entered) break;
                continue;
            }
            if (!entered) {
                entered = true;
                const float dx = (float)(x - minX);
                invW = invWRow + dx * dInvW_dx;
                if (!wBuf) zVal = zRow + dx * dZ_dx;
                if (useTex) {
                    uW = uWRow + dx * dUW_dx;
                    vW = vWRow + dx * dVW_dx;
                }
                if (!flatCol) {
                    rW = rWRow + dx * dRW_dx;
                    gW = gWRow + dx * dGW_dx;
                    bW = bWRow + dx * dBW_dx;
                }
            } else {
                invW += dInvW_dx;
                if (!wBuf) zVal += dZ_dx;
                if (useTex) {
                    uW += dUW_dx;
                    vW += dVW_dx;
                }
                if (!flatCol) {
                    rW += dRW_dx;
                    gW += dGW_dx;
                    bW += dBW_dx;
                }
            }

            if (invW <= 1e-8f) continue;
            float w = 0.0f;
            float depth;
            if (wBuf) {
                w = 1.0f / invW;
                depth = w;
            } else {
                depth = zVal;
            }
            const float eqTol = wBuf ? std::max(256.0f, dstZ[x] * 0.002f) : 0.002f;
            const bool depthPass = equalDepth ? (std::fabs(depth - dstZ[x]) <= eqTol) : (depth < dstZ[x]);

            if (polyMode == 3) {
                if (polyId == 0) {
                    // 阴影体积掩码：深度测试失败时置位模板，不写色/深
                    if (!depthPass) dstStn[x] = 1u;
                    continue;
                }
                const bool stnHit = (dstStn[x] != 0u);
                dstStn[x] = 0u;
                if (!stnHit || !depthPass || dstPid[x] == polyId) continue;
            } else {
                if (!depthPass) continue;
                if (isTranslucent && dstTpid[x] == polyId) continue;
            }

            if (needWAfterZ) w = 1.0f / invW;

            int vr, vg, vb, fr, fg, fb;
            int fa = baseAlpha;
            if (flatCol) {
                vr = fr = flatR;
                vg = fg = flatG;
                vb = fb = flatB;
            } else {
                vr = (int)(rW * w + 0.5f);
                vg = (int)(gW * w + 0.5f);
                vb = (int)(bW * w + 0.5f);
                if (vr > 31) vr = 31; else if (vr < 0) vr = 0;
                if (vg > 31) vg = 31; else if (vg < 0) vg = 0;
                if (vb > 31) vb = 31; else if (vb < 0) vb = 0;
                if (polyMode == 2) {
                    const u16 tc = g_hw3d.toonTable[vr & 31];
                    if (toonHighlight) {
                        vr = std::min(31, vr + (int)(tc & 31u));
                        vg = std::min(31, vg + (int)((tc >> 5) & 31u));
                        vb = std::min(31, vb + (int)((tc >> 10) & 31u));
                    } else {
                        vr = (int)(tc & 31u);
                        vg = (int)((tc >> 5) & 31u);
                        vb = (int)((tc >> 10) & 31u);
                    }
                }
                fr = vr; fg = vg; fb = vb;
            }

            if (useTex) {
                const int tu = (int)std::floor(uW * w);
                const int tvC = (int)std::floor(vW * w);
                int tr = 31, tg = 31, tb = 31, ta = 31;
                texSampler.Sample(tu, tvC, tr, tg, tb, ta);
                if (ta == 0) continue;
                if (polyMode == 1) {  // Decal
                    fr = (tr * ta + vr * (31 - ta)) / 31;
                    fg = (tg * ta + vg * (31 - ta)) / 31;
                    fb = (tb * ta + vb * (31 - ta)) / 31;
                } else {              // Modulate / Toon
                    fr = ((tr + 1) * (vr + 1) - 1) >> 5;
                    fg = ((tg + 1) * (vg + 1) - 1) >> 5;
                    fb = ((tb + 1) * (vb + 1) - 1) >> 5;
                    fa = ((ta + 1) * (fa + 1) - 1) >> 5;
                }
            }

            if (fa == 0 || (alphaTest && fa <= aRef)) continue;

            if (isTranslucent && alphaBlend && fa < 31 && dstAlp[x] > 0) {
                const u16 dc = dstCol[x];
                const int dr5 = (dc >> 11) & 31;
                const int dg5 = (dc >> 6) & 31;
                const int db5 = dc & 31;
                const int outR = (fr * (fa + 1) + dr5 * (31 - fa)) >> 5;
                const int outG = (fg * (fa + 1) + dg5 * (31 - fa)) >> 5;
                const int outB = (fb * (fa + 1) + db5 * (31 - fa)) >> 5;
                dstCol[x] = Rgb5ToRgb565(outR, outG, outB);
                dstAlp[x] = (u8)std::max((int)dstAlp[x], fa);
                dstFog[x] &= polyFog;
                if (polyMode != 3) dstTpid[x] = polyId;
                else dstPid[x] = polyId;
                if (xluDepthWr) dstZ[x] = depth;
            } else {
                dstCol[x] = (flatCol && !useTex) ? flatRgb565 : Rgb5ToRgb565(fr, fg, fb);
                dstAlp[x] = (u8)fa;
                dstFog[x] = polyFog;
                if (!isTranslucent || polyMode == 3) {
                    dstPid[x] = polyId;
                    if (polyMode != 3 || xluDepthWr) dstZ[x] = depth;
                } else {
                    dstTpid[x] = polyId;
                    if (xluDepthWr) dstZ[x] = depth;
                }
            }
        }
        w0Row += d0y;
        w1Row += d1y;
        w2Row += d2y;
        invWRow += dInvW_dy;
        if (!wBuf) zRow += dZ_dy;
        if (useTex) {
            uWRow += dUW_dy;
            vWRow += dVW_dy;
        }
        if (!flatCol) {
            rWRow += dRW_dy;
            gWRow += dGW_dy;
            bWRow += dBW_dy;
        }
    }
}

// R1862: GBATEK 硬件边缘描边后处理（DISP3DCNT bit5=1，利用 PolyID 与深度差勾勒卡通轮廓）
static void ApplyEdgeMarking(u16* col, const u8* alp, const float* zBuf, const u8* pid, int rw, int rh)
{
    if (rw <= 0 || rh <= 0) return;
    const bool aaBlend = (g_hw3d.disp3dCnt & (1u << 4)) != 0;
    const float zEps = g_hw3d.wBuffering ? 1.0f : 1e-4f;
    const size_t stride = (size_t)rw;

    u16 edge565[8];
    int edgeR[8], edgeG[8], edgeB[8];
    for (int i = 0; i < 8; ++i) {
        const u16 ec15 = g_hw3d.edgeColors[i];
        edgeR[i] = (int)(ec15 & 31u);
        edgeG[i] = (int)((ec15 >> 5) & 31u);
        edgeB[i] = (int)((ec15 >> 10) & 31u);
        edge565[i] = Rgb5ToRgb565(edgeR[i], edgeG[i], edgeB[i]);
    }

    auto markPixel = [&](size_t idx, u8 myPid) {
        const u32 ei = (myPid >> 3) & 7u;
        if (aaBlend) {
            const u16 sc = col[idx];
            const int sr = (sc >> 11) & 31;
            const int sg = (sc >> 6) & 31;
            const int sb = sc & 31;
            col[idx] = Rgb5ToRgb565((edgeR[ei] + sr) >> 1, (edgeG[ei] + sg) >> 1, (edgeB[ei] + sb) >> 1);
        } else {
            col[idx] = edge565[ei];
        }
    };

    // 内区 [1..rw-2] x [1..rh-2]：无逐像素边界判断
    for (int y = 1; y < rh - 1; ++y) {
        const size_t row = (size_t)y * stride;
        for (int x = 1; x < rw - 1; ++x) {
            const size_t idx = row + (size_t)x;
            if (alp[idx] == 0) continue;
            const u8 myPid = pid[idx];
            const float thresh = zBuf[idx] + zEps;
            if ((pid[idx - 1u]     != myPid && zBuf[idx - 1u]     > thresh) ||
                (pid[idx + 1u]     != myPid && zBuf[idx + 1u]     > thresh) ||
                (pid[idx - stride] != myPid && zBuf[idx - stride] > thresh) ||
                (pid[idx + stride] != myPid && zBuf[idx + stride] > thresh)) {
                markPixel(idx, myPid);
            }
        }
    }

    // 外圈边界像素
    auto checkBorder = [&](int x, int y) {
        const size_t idx = (size_t)y * stride + (size_t)x;
        if (alp[idx] == 0) return;
        const u8 myPid = pid[idx];
        const float thresh = zBuf[idx] + zEps;
        bool isEdge = false;
        if (x > 0      && pid[idx - 1u]     != myPid && zBuf[idx - 1u]     > thresh) isEdge = true;
        else if (x + 1 < rw && pid[idx + 1u]     != myPid && zBuf[idx + 1u]     > thresh) isEdge = true;
        else if (y > 0      && pid[idx - stride] != myPid && zBuf[idx - stride] > thresh) isEdge = true;
        else if (y + 1 < rh && pid[idx + stride] != myPid && zBuf[idx + stride] > thresh) isEdge = true;
        if (isEdge) markPixel(idx, myPid);
    };
    for (int x = 0; x < rw; ++x) {
        checkBorder(x, 0);
        if (rh > 1) checkBorder(x, rh - 1);
    }
    for (int y = 1; y < rh - 1; ++y) {
        checkBorder(0, y);
        if (rw > 1) checkBorder(rw - 1, y);
    }
}

// R1862: GBATEK 硬件距离雾效后处理（DISP3DCNT bit7=1, bit6=仅Alpha, bits8..11=步进移位）
static void ApplyFog(u16* col, u8* alp, const float* zBuf, const u8* fogFlag, int rw, int rh)
{
    const bool alphaOnly = (g_hw3d.disp3dCnt & (1u << 6)) != 0;
    const int fogShift = (int)((g_hw3d.disp3dCnt >> 8) & 15u);
    const int stepBits = (fogShift <= 10) ? (10 - fogShift) : 0;
    const int fogStep = 1 << stepBits;
    const int stepMask = fogStep - 1;
    const int fogOff = (int)g_hw3d.fogOffset;
    const int fr = (int)(g_hw3d.fogColor & 31u);
    const int fg = (int)((g_hw3d.fogColor >> 5) & 31u);
    const int fb = (int)((g_hw3d.fogColor >> 10) & 31u);
    const int fa = (int)((g_hw3d.fogColor >> 16) & 31u);
    const float zScale = g_hw3d.wBuffering ? (32767.0f / 65536.0f) : 32767.0f;

    const size_t total = (size_t)rw * (size_t)rh;
    for (size_t i = 0; i < total; ++i) {
        if (!fogFlag[i]) continue;
        if (alp[i] == 0 && fa == 0) continue;

        const float scaledZ = zBuf[i] * zScale;
        const int z15 = (scaledZ <= 0.0f) ? 0 : ((scaledZ >= 32767.0f) ? 32767 : (int)scaledZ);

        int density = 0;
        if (z15 <= fogOff) {
            density = g_hw3d.fogTable[0] & 127;
        } else {
            const int diff = z15 - fogOff;
            const int idx = diff >> stepBits;
            if (idx >= 31) {
                density = g_hw3d.fogTable[31] & 127;
            } else {
                const int rem = diff & stepMask;
                const int d0 = g_hw3d.fogTable[idx] & 127;
                const int d1 = g_hw3d.fogTable[idx + 1] & 127;
                density = (d0 * (fogStep - rem) + d1 * rem) >> stepBits;
            }
        }
        if (density <= 0) continue;
        if (density > 128) density = 128;
        const int invD = 128 - density;

        if (!alphaOnly) {
            const u16 sc = col[i];
            const int sr = (sc >> 11) & 31;
            const int sg = (sc >> 6) & 31;
            const int sb = sc & 31;
            const int outR = (fr * density + sr * invD) >> 7;
            const int outG = (fg * density + sg * invD) >> 7;
            const int outB = (fb * density + sb * invD) >> 7;
            col[i] = Rgb5ToRgb565(outR, outG, outB);
        }
        alp[i] = (u8)((fa * density + (int)alp[i] * invD) >> 7);
    }
}

// R1862: 2x/3x 高清 3D 缓冲 SSAA 盒式降采样到 256x192（定点数倒数表消除每像素整数除法）
static void DownsampleHiTo1x(int scale)
{
    static constexpr u32 kRecip[10] = {
        0u, 65536u, 32768u, 21846u, 16384u, 13108u, 10923u, 9363u, 8192u, 7282u
    };
    const int rw = kW * scale;
    const u16* srcC = g_hw3d.hiColor.data();
    const u8*  srcA = g_hw3d.hiAlpha.data();
    const int div = scale * scale;
    const int divHalf = div >> 1;
    const u32 divRecip = kRecip[div];

    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            int sumR = 0, sumG = 0, sumB = 0, sumA = 0, covCnt = 0;
            for (int sy = 0; sy < scale; ++sy) {
                const size_t row = (size_t)(y * scale + sy) * (size_t)rw + (size_t)(x * scale);
                for (int sx = 0; sx < scale; ++sx) {
                    const u8 a = srcA[row + (size_t)sx];
                    sumA += a;
                    if (a > 0) {
                        const u16 c = srcC[row + (size_t)sx];
                        sumR += (c >> 11) & 31;
                        sumG += (c >> 6) & 31;
                        sumB += c & 31;
                        covCnt++;
                    }
                }
            }
            const int idx = y * kW + x;
            if (covCnt == 0) {
                g_hw3d.frameColor[idx] = 0;
                g_hw3d.frameAlpha[idx] = 0;
            } else {
                const int half = covCnt >> 1;
                const u32 rec = kRecip[covCnt];
                const int r5 = (int)(((u32)(sumR + half) * rec) >> 16);
                const int g5 = (int)(((u32)(sumG + half) * rec) >> 16);
                const int b5 = (int)(((u32)(sumB + half) * rec) >> 16);
                g_hw3d.frameColor[idx] = Rgb5ToRgb565(r5, g5, b5);
                g_hw3d.frameAlpha[idx] = (u8)(((u32)(sumA + divHalf) * divRecip) >> 16);
            }
        }
    }
}

static void RenderSubmittedFrame(const NDS& nds)
{
    const int sc = std::min(3, std::max(1, NdsGet3DScale()));
    g_hw3d.EnsureTargetSize(sc);
    const int rw = g_hw3d.hiW;
    const int rh = g_hw3d.hiH;
    const size_t total = (size_t)rw * (size_t)rh;

    g_hw3d.wBuffering = g_hw3d.nextWBuffering;
    g_hw3d.lastPolyCount = (u32)g_hw3d.renderList.size();
    g_hw3d.lastTriDrawn = 0;

    // 预扫 renderList，按需清理阴影模板与半透明 PolyID 缓冲
    bool hasShadow = false;
    bool hasXlu = false;
    for (const PolyRec& pr : g_hw3d.renderList) {
        const int polyMode = (int)((pr.attr >> 4) & 3u);
        const int polyAlpha = (int)((pr.attr >> 16) & 31u);
        const int texFmt = (int)((pr.texParam >> 26) & 7u);
        if (polyMode == 3) {
            hasShadow = true;
            hasXlu = true;
        } else if ((polyAlpha > 0 && polyAlpha < 31) || (texFmt == 1 || texFmt == 6)) {
            hasXlu = true;
        }
        if (hasShadow && hasXlu) break;
    }

    // 1. 清屏（严格按 CLEAR_COLOR bits 16..20 决定背景 Alpha：0 = 透明露出 2D 背景层！）
    const u16 clrRgb = Bgr555ToRgb565((u16)(g_hw3d.clearColor & 0x7FFFu));
    const u8  clrAlp = (u8)((g_hw3d.clearColor >> 16) & 31u);
    const u8  clrFog = (u8)((g_hw3d.clearColor >> 15) & 1u);
    const u8  clrPid = (u8)((g_hw3d.clearColor >> 24) & 63u);
    const float clrZ = g_hw3d.wBuffering ? 1e30f : ((float)g_hw3d.clearDepth / 32767.0f + 1e-4f);

    const bool useClrImg = (g_hw3d.disp3dCnt & 0x4000u) != 0;
    VramTexView tv;
    const bool builtTv = useClrImg || !g_hw3d.renderList.empty();
    if (builtTv) tv.Build(nds);

    u16* const dstCol = (sc == 1) ? g_hw3d.frameColor : g_hw3d.hiColor.data();
    u8*  const dstAlp = (sc == 1) ? g_hw3d.frameAlpha : g_hw3d.hiAlpha.data();
    if (hasShadow) std::memset(g_hw3d.hiStencil.data(), 0, total);
    if (hasXlu)    std::memset(g_hw3d.hiTransPid.data(), 0xFF, total);
    if (useClrImg && tv.texSlot[2] && tv.texSlot[3]) {
        const u32 ofsX = g_hw3d.clrImgOfs & 0xFFu;
        const u32 ofsY = (g_hw3d.clrImgOfs >> 8) & 0xFFu;
        for (int y = 0; y < rh; ++y) {
            const u32 sy = ((u32)(y / sc) + ofsY) & 0xFFu;
            const size_t row = (size_t)y * (size_t)rw;
            for (int x = 0; x < rw; ++x) {
                const u32 sx = ((u32)(x / sc) + ofsX) & 0xFFu;
                const u32 off = (sy * 256u + sx) * 2u;
                const u16 c16 = (u16)(tv.texSlot[2][off] | (tv.texSlot[2][off + 1] << 8));
                const u16 d16 = (u16)(tv.texSlot[3][off] | (tv.texSlot[3][off + 1] << 8));
                const u32 d15 = d16 & 0x7FFFu;
                const size_t i = row + (size_t)x;
                dstCol[i] = Bgr555ToRgb565((u16)(c16 & 0x7FFFu));
                dstAlp[i] = (c16 & 0x8000u) ? 31u : 0u;
                g_hw3d.hiDepth[i] = g_hw3d.wBuffering
                    ? ((d15 >= 0x7FFFu) ? 1e30f : ((float)d15 * 8.0f))
                    : ((float)d15 / 32767.0f + 1e-4f);
                g_hw3d.hiPolyId[i] = clrPid;
                g_hw3d.hiFogFlag[i] = (u8)((d16 >> 15) & 1u);
            }
        }
    } else {
        std::fill_n(dstCol, total, clrRgb);
        std::memset(dstAlp, clrAlp, total);
        std::fill_n(g_hw3d.hiDepth.data(), total, clrZ);
        std::memset(g_hw3d.hiPolyId.data(), clrPid, total);
        std::memset(g_hw3d.hiFogFlag.data(), clrFog, total);
    }

    if (!g_hw3d.renderList.empty()) {
        const float fScale = (float)sc;
        const int numPasses = hasXlu ? 2 : 1;

        // 2. 两趟光栅化：先不透明多边形，后半透明与阴影体积多边形
        for (int pass = 0; pass < numPasses; ++pass) {
            for (const PolyRec& pr : g_hw3d.renderList) {
                const int polyMode = (int)((pr.attr >> 4) & 3u);
                const int polyAlpha = (int)((pr.attr >> 16) & 31u);
                const int texFmt = (int)((pr.texParam >> 26) & 7u);
                const bool isXlu = (polyMode == 3) || (polyAlpha > 0 && polyAlpha < 31) || (texFmt == 1 || texFmt == 6);
                if ((pass == 0) == isXlu) continue;

                ClipVert clipped[12];
                const int n = ClipPolygon(pr.v, pr.vCount, clipped);
                if (n < 3) continue;

                const float vpW = (float)((int)pr.vpX2 - (int)pr.vpX1 + 1) * fScale;
                const float vpH = (float)((int)pr.vpY2 - (int)pr.vpY1 + 1) * fScale;
                const float vpX = (float)pr.vpX1 * fScale;
                const float vpTopY = (float)(191 - (int)pr.vpY2) * fScale;

                ScrVert sv[12];
                for (int i = 0; i < n; ++i) {
                    const float w = (clipped[i].w > 1e-4f) ? clipped[i].w : 1e-4f;
                    const float invW = 1.0f / w;
                    const float ndcX = clipped[i].x * invW;
                    const float ndcY = clipped[i].y * invW;
                    const float ndcZ = clipped[i].z * invW;
                    sv[i].sx = vpX + (ndcX + 1.0f) * 0.5f * vpW;
                    sv[i].sy = vpTopY + (1.0f - ndcY) * 0.5f * vpH;
                    sv[i].depth = (ndcZ + 1.0f) * 0.5f;
                    sv[i].invW = invW;
                    sv[i].uW = clipped[i].u * invW;
                    sv[i].vW = clipped[i].v * invW;
                    sv[i].r = clipped[i].r;
                    sv[i].g = clipped[i].g;
                    sv[i].b = clipped[i].b;
                    sv[i].rW = clipped[i].r * invW;
                    sv[i].gW = clipped[i].g * invW;
                    sv[i].bW = clipped[i].b * invW;
                }
                for (int i = 1; i + 1 < n; ++i) {
                    RasterTriangle(sv[0], sv[i], sv[i + 1], pr, tv, isXlu, sc, rw, rh);
                }
            }
        }
    }

    // 3. 硬件边缘描边与距离雾效后处理（完整支持 1x/2x/3x）
    if (g_hw3d.disp3dCnt & (1u << 5)) {
        ApplyEdgeMarking(dstCol, dstAlp, g_hw3d.hiDepth.data(), g_hw3d.hiPolyId.data(), rw, rh);
    }
    if (g_hw3d.disp3dCnt & (1u << 7)) {
        ApplyFog(dstCol, dstAlp, g_hw3d.hiDepth.data(), g_hw3d.hiFogFlag.data(), rw, rh);
    }

    // 4. 若处于 2x/3x 高清模式，同步 SSAA 降采样生成 256x192 基线缓冲
    if (sc > 1) {
        DownsampleHiTo1x(sc);
    }
    g_hw3d.hasFrame = true;
}

}  // namespace

void Reset() { g_hw3d.ResetAll(); }
bool HasFrame() { return g_hw3d.hasFrame; }
const u16* FrameColor() { return g_hw3d.frameColor; }
const u8*  FrameAlpha() { return g_hw3d.frameAlpha; }
u32 LastPolyCount() { return g_hw3d.lastPolyCount; }
u32 LastTriDrawn()  { return g_hw3d.lastTriDrawn; }
u32 SwapCount()     { return g_hw3d.swapCount; }
int LastRenderScale() { return g_hw3d.lastScale; }

bool HasHiResFrame(int& outW, int& outH, int& outScale)
{
    if (!g_hw3d.hasFrame || g_hw3d.lastScale <= 1 || g_hw3d.hiColor.empty()) {
        outW = outH = 0; outScale = 1;
        return false;
    }
    outW = g_hw3d.hiW;
    outH = g_hw3d.hiH;
    outScale = g_hw3d.lastScale;
    return true;
}

const u16* HiResColor() { return g_hw3d.hiColor.data(); }
const u8*  HiResAlpha() { return g_hw3d.hiAlpha.data(); }

void Record2dMask(const u16* bg0Under2d, const u8* finalTag, u16 masterBrightA)
{
    if (!bg0Under2d || !finalTag) return;
    std::memcpy(g_hw3d.savedUnder2d, bg0Under2d, sizeof(g_hw3d.savedUnder2d));
    std::memcpy(g_hw3d.savedTag, finalTag, sizeof(g_hw3d.savedTag));
    g_hw3d.savedMasterBrightA = masterBrightA;
    g_hw3d.has2dMask = true;
}

void BuildHiResComposite(const u16* base256x192, u16* outHiRes, int scale)
{
    if (!base256x192 || !outHiRes || scale < 2 || scale > 6) return;
    const int rw = kW * scale;
    const int hiSc = g_hw3d.lastScale;
    const bool useHi3d = g_hw3d.hasFrame && hiSc >= 2 && !g_hw3d.hiColor.empty();

    // 直接将完整的 base256x192 放大写入 outHiRes：
    // 消除 mixed2d/bgHi 中间缓冲与 884KB memcpy，且避免 2D UI 边缘混入黑色 savedUnder2d 产生暗边晕圈
    NdsUpscale2DHiRes(base256x192, kW, kH, scale, outHiRes);
    if (!useHi3d) return;

    const u16* hiC = g_hw3d.hiColor.data();
    const u8*  hiA = g_hw3d.hiAlpha.data();
    const int hiW = g_hw3d.hiW;
    const bool hasMask = g_hw3d.has2dMask;

    const int mbMode = (g_hw3d.savedMasterBrightA >> 14) & 3;
    int mbEv = g_hw3d.savedMasterBrightA & 0x1F;
    if (mbEv > 16) mbEv = 16;
    const bool doMb = (mbMode == 1 || mbMode == 2) && (mbEv > 0);

    auto applyMb = [&](u16 pix) -> u16 {
        int r = (pix >> 11) & 31, g = (pix >> 5) & 63, b = pix & 31;
        if (mbMode == 1) {
            r += (31 - r) * mbEv / 16;
            g += (63 - g) * mbEv / 16;
            b += (31 - b) * mbEv / 16;
        } else {
            r -= r * mbEv / 16;
            g -= g * mbEv / 16;
            b -= b * mbEv / 16;
        }
        return (u16)((r << 11) | (g << 5) | b);
    };

    int subMap[6];
    for (int s = 0; s < scale; ++s) subMap[s] = (s * hiSc) / scale;
    const bool sameScale = (scale == hiSc);

    for (int y = 0; y < kH; ++y) {
        const int rowIdx1 = y * kW;
        for (int x = 0; x < kW; ++x) {
            const int idx1 = rowIdx1 + x;
            if (hasMask && g_hw3d.savedTag[idx1] != 0u) continue;
            const u16 under2d = hasMask ? g_hw3d.savedUnder2d[idx1] : 0u;

            if (sameScale) {
                for (int sy = 0; sy < scale; ++sy) {
                    const size_t hiRow = (size_t)(y * scale + sy) * (size_t)rw + (size_t)(x * scale);
                    u16* dstRow = outHiRes + hiRow;
                    for (int sx = 0; sx < scale; ++sx) {
                        const u8 alp = hiA[hiRow + (size_t)sx];
                        u16 pix;
                        if (alp >= 31) {
                            pix = hiC[hiRow + (size_t)sx];
                        } else if (alp == 0) {
                            pix = hasMask ? under2d : dstRow[sx];
                        } else {
                            const u16 bg = hasMask ? under2d : dstRow[sx];
                            const u16 sc = hiC[hiRow + (size_t)sx];
                            const int sr = (sc >> 11) & 31, sg = (sc >> 5) & 63, sb = sc & 31;
                            const int dr = (bg >> 11) & 31, dg = (bg >> 5) & 63, db = bg & 31;
                            const int r5 = (sr * (alp + 1) + dr * (31 - alp)) >> 5;
                            const int g6 = (sg * (alp + 1) + dg * (31 - alp)) >> 5;
                            const int b5 = (sb * (alp + 1) + db * (31 - alp)) >> 5;
                            pix = (u16)((r5 << 11) | (g6 << 5) | b5);
                        }
                        if (doMb) pix = applyMb(pix);
                        dstRow[sx] = pix;
                    }
                }
            } else {
                for (int sy = 0; sy < scale; ++sy) {
                    const int hiY = y * hiSc + subMap[sy];
                    const size_t hiRow = (size_t)hiY * (size_t)hiW + (size_t)(x * hiSc);
                    u16* dstRow = outHiRes + (size_t)(y * scale + sy) * (size_t)rw + (size_t)(x * scale);
                    for (int sx = 0; sx < scale; ++sx) {
                        const size_t hiIdx = hiRow + (size_t)subMap[sx];
                        const u8 alp = hiA[hiIdx];
                        u16 pix;
                        if (alp >= 31) {
                            pix = hiC[hiIdx];
                        } else if (alp == 0) {
                            pix = hasMask ? under2d : dstRow[sx];
                        } else {
                            const u16 bg = hasMask ? under2d : dstRow[sx];
                            const u16 sc = hiC[hiIdx];
                            const int sr = (sc >> 11) & 31, sg = (sc >> 5) & 63, sb = sc & 31;
                            const int dr = (bg >> 11) & 31, dg = (bg >> 5) & 63, db = bg & 31;
                            const int r5 = (sr * (alp + 1) + dr * (31 - alp)) >> 5;
                            const int g6 = (sg * (alp + 1) + dg * (31 - alp)) >> 5;
                            const int b5 = (sb * (alp + 1) + db * (31 - alp)) >> 5;
                            pix = (u16)((r5 << 11) | (g6 << 5) | b5);
                        }
                        if (doMb) pix = applyMb(pix);
                        dstRow[sx] = pix;
                    }
                }
            }
        }
    }
}

void WriteRenderReg(u32 reg, u32 v, int size)
{
    if (reg == 0x060u) {  // DISP3DCNT (0x04000060)
        if (size == 1) g_hw3d.disp3dCnt = (u16)((g_hw3d.disp3dCnt & 0xFF00u) | (v & 0xFFu));
        else g_hw3d.disp3dCnt = (u16)(v & 0x4FFFu);
        return;
    }
    if (reg == 0x061u) {
        g_hw3d.disp3dCnt = (u16)((g_hw3d.disp3dCnt & 0x00FFu) | ((v & 0x4Fu) << 8));
        return;
    }
    if (reg >= 0x330u && reg < 0x340u) {  // EDGE_COLOR[0..7]
        const u32 idx = (reg - 0x330u) >> 1;
        if (size == 4 && idx + 1 < 8u) {
            g_hw3d.edgeColors[idx]     = (u16)(v & 0x7FFFu);
            g_hw3d.edgeColors[idx + 1] = (u16)((v >> 16) & 0x7FFFu);
        } else if (idx < 8u) {
            g_hw3d.edgeColors[idx] = (u16)(v & 0x7FFFu);
        }
        return;
    }
    if (reg == 0x340u) { g_hw3d.alphaTestRef = (u8)(v & 31u); return; }
    if (reg >= 0x350u && reg < 0x354u) {
        if (size == 4 && reg == 0x350u) {
            g_hw3d.clearColor = v;
        } else {
            const u32 sh = (reg - 0x350u) * 8u;
            const u32 msk = ((size == 2) ? 0xFFFFu : 0xFFu) << sh;
            g_hw3d.clearColor = (g_hw3d.clearColor & ~msk) | ((v << sh) & msk);
        }
        return;
    }
    if (reg == 0x354u) {
        g_hw3d.clearDepth = (u16)(v & 0x7FFFu);
        if (size == 4) g_hw3d.clrImgOfs = (u16)((v >> 16) & 0xFFFFu);
        return;
    }
    if (reg == 0x356u) { g_hw3d.clrImgOfs = (u16)(v & 0xFFFFu); return; }
    if (reg >= 0x358u && reg < 0x35Cu) {  // FOG_COLOR
        if (size == 4 && reg == 0x358u) {
            g_hw3d.fogColor = v;
        } else {
            const u32 sh = (reg - 0x358u) * 8u;
            const u32 msk = ((size == 2) ? 0xFFFFu : 0xFFu) << sh;
            g_hw3d.fogColor = (g_hw3d.fogColor & ~msk) | ((v << sh) & msk);
        }
        return;
    }
    if (reg == 0x35Cu) { g_hw3d.fogOffset = (u16)(v & 0x7FFFu); return; }
    if (reg >= 0x360u && reg < 0x380u) {  // FOG_TABLE[0..31]
        const u32 idx = reg - 0x360u;
        for (int b = 0; b < size && idx + (u32)b < 32u; ++b) {
            g_hw3d.fogTable[idx + (u32)b] = (u8)((v >> (b * 8)) & 0x7Fu);
        }
        return;
    }
    if (reg >= 0x380u && reg < 0x3C0u) {
        const u32 idx = (reg - 0x380u) >> 1;
        if (size == 4 && idx + 1 < 32u) {
            g_hw3d.toonTable[idx] = (u16)(v & 0x7FFFu);
            g_hw3d.toonTable[idx + 1] = (u16)((v >> 16) & 0x7FFFu);
        } else if (idx < 32u) {
            g_hw3d.toonTable[idx] = (u16)(v & 0x7FFFu);
        }
        return;
    }
}

u32 ReadRenderReg(u32 reg, int size)
{
    u32 out = 0;
    if (reg == 0x060u) out = g_hw3d.disp3dCnt;
    else if (reg == 0x061u) out = (u32)(g_hw3d.disp3dCnt >> 8);
    else if (reg == 0x340u) out = g_hw3d.alphaTestRef;
    else if (reg == 0x350u) out = g_hw3d.clearColor;
    else if (reg == 0x354u) out = g_hw3d.clearDepth;
    else if (reg == 0x356u) out = g_hw3d.clrImgOfs;
    else if (reg == 0x358u) out = g_hw3d.fogColor;
    else if (reg == 0x35Cu) out = g_hw3d.fogOffset;
    if (size == 1) return out & 0xFFu;
    if (size == 2) return out & 0xFFFFu;
    return out;
}

void WriteGe(u32 reg, u32 v, int size)
{
    (void)size;
    if (reg >= 0x400u && reg < 0x440u) {
        g_hw3d.PushFifoWord(v);
        return;
    }
    if (reg >= 0x440u && reg < 0x600u) {
        const u8 cmd = (u8)((reg - 0x400u) >> 2);
        g_hw3d.PushDirectPort(cmd, v);
        return;
    }
}

u32 ReadGe(u32 reg, int size, u32 gxStatIrqBits)
{
    u32 out = 0;
    if (reg == 0x600u) {
        // GXSTAT: bit1=BoxTestResult, bit8..12=posSp, bit13=projSp, bit25=<Half, bit26=Empty, bit30..31=IRQ
        out = (g_hw3d.boxTestPass ? 2u : 0u)
            | ((u32)(g_hw3d.posSp & 31) << 8)
            | ((u32)(g_hw3d.projSp & 1) << 13)
            | (1u << 25) | (1u << 26)
            | (gxStatIrqBits & 0xC0000000u);
    } else if (reg == 0x604u) {
        const u32 polys = std::min((u32)2048u, (u32)g_hw3d.buildList.size());
        const u32 verts = std::min((u32)6144u, polys * 3u);
        out = polys | (verts << 16);
    } else if (reg >= 0x620u && reg < 0x630u) {
        out = (u32)g_hw3d.posResult[(reg - 0x620u) >> 2];
    } else if (reg >= 0x630u && reg < 0x636u) {
        const u32 idx = (reg - 0x630u) >> 1;
        if (size == 4 && idx < 2u) {
            out = (u32)(u16)g_hw3d.vecResult[idx] | ((u32)(u16)g_hw3d.vecResult[idx + 1] << 16);
        } else if (idx < 3u) {
            out = (u32)(u16)g_hw3d.vecResult[idx];
        }
    } else if (reg >= 0x640u && reg < 0x680u) {
        g_hw3d.EnsureClipMtx();
        out = (u32)g_hw3d.clipMtx.m[(reg - 0x640u) >> 2];
    } else if (reg >= 0x680u && reg < 0x6A4u) {
        const u32 idx = (reg - 0x680u) >> 2;
        const u32 r = idx / 3u, c = idx % 3u;
        out = (u32)g_hw3d.vecMtx.m[r * 4u + c];
    }
    if (size == 1) return out & 0xFFu;
    if (size == 2) return out & 0xFFFFu;
    return out;
}

void OnVBlank(const NDS& nds)
{
    if (!g_hw3d.swapPending) return;
    g_hw3d.swapPending = false;
    RenderSubmittedFrame(nds);
}

}  // namespace nds3d
