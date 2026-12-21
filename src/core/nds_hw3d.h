// nds_hw3d.h —— R1859/R1862: 自研 NDS 真机硬件 3D 几何引擎与透视纹理光栅化管线
//   独立于 struct NDS（零新增存档字段，save-field-probe 零变动），
//   完整实现 GBATEK GXFIFO 打包命令流、4 套 4.12 矩阵栈、CLIPMTX/BOX_TEST 回读、
//   VRAM 纹理/色板全部 7 种格式（含 Format 5 4x4 压缩纹理）、1x/2x/3x 真高分增量光栅化、
//   硬件雾效（FOG_COLOR/OFFSET/TABLE）与边缘描边（EDGE_COLOR + PolyID）。
#pragma once

#include "common.h"

class NDS;

namespace nds3d {

void Reset();
bool HasFrame();

// 写 0x04000060..0x04000061 及 0x04000330..0x040003BF（DISP3DCNT / EDGE_COLOR / ALPHA_TEST / CLEAR / FOG / TOON）
void WriteRenderReg(u32 reg, u32 v, int size);
u32  ReadRenderReg(u32 reg, int size);

// 写 0x04000400..0x040006FF（GXFIFO 打包口 + 0x440..0x5FC 直接命令口 + GXSTAT）
void WriteGe(u32 reg, u32 v, int size);
// 读 0x04000600..0x040006FF（GXSTAT / RAM_COUNT / POS_RESULT / VEC_RESULT / CLIPMTX_RESULT / VECMTX_RESULT）
u32  ReadGe(u32 reg, int size, u32 gxStatIrqBits);

// VBlank（line 192）触发：按当前 NdsGet3DScale() (1x/2x/3x) 光栅化并生成 SSAA 256x192 与高清缓冲
void OnVBlank(const NDS& nds);

// 获取已渲染的 1x (256x192) 3D 像素（RGB565 颜色 + 5-bit Alpha 0..31；2x/3x 时为 SSAA 降采样）
const u16* FrameColor();
const u8*  FrameAlpha();

// R1862: 2x (512x384) / 3x (768x576) 真高清 3D 输出与 2D 顶层遮挡保护合成
bool       HasHiResFrame(int& outW, int& outH, int& outScale);
const u16* HiResColor();
const u8*  HiResAlpha();
void       Record2dMask(const u16* bg0Under2d, const u8* finalTag, u16 masterBrightA);
void       BuildHiResComposite(const u16* base256x192, u16* outHiRes, int scale);

// 统计诊断（多边形数 / 顶点数 / 提交次数 / 当前渲染倍率）
u32 LastPolyCount();
u32 LastTriDrawn();
u32 SwapCount();
int LastRenderScale();

}  // namespace nds3d
