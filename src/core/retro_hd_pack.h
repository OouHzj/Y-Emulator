// ============================================================================
// retro_hd_pack.h —— 通用跨平台非侵入式外置高清贴图替换引擎（GBA / SFC / PS1 等）
//
// 设计原则：
//   1. 严格非侵入：永不修改原 ROM、VRAM、主机状态或即时存档（零存档字段新增）。
//   2. 默认零开销：未加载贴图包时快速返回 false，帧缓冲与哈希 100% 保持原样。
//   3. 内容指纹匹配：基于 8×8 RGB565 图块 64-bit FNV-1a 指纹（自动兼容水平/垂直镜像），
//      按 coreId 隔离管理，支持单文件打包格式 pack.yhdp（'YHDP' v1）及散图目录。
// ============================================================================
#pragma once

#include "../common.h"
#include <string>
#include <vector>

namespace retrohd {

// 64-bit FNV-1a 计算 8×8 RGB565 图块内容指纹（可选 H/V 翻转）
u64 HashTile8x8(const u16* tile64, bool flipH = false, bool flipV = false);

// 加载单个打包高清图集（.yhdp，魔数 'YHDP' v1）；失败或畸形文件安全返回 -1
int LoadPackFile(const std::string& coreId, const std::string& yhdpPath);

// 从内存注册单块 8×8 对应的高清图块（RGBA8888，尺寸 = (8*scale) × (8*scale)，用于热加载与回归测试）
bool RegisterTileRgba(const std::string& coreId, u64 tileHash, int scale,
                      const u8* rgba, size_t rgbaBytes);

// 清空当前所有外置高清贴图包（切换核心/卸载游戏时自动调用）
void ClearAll();

// 查询状态
bool IsActiveFor(const char* coreId);
int  PackTileCount(const char* coreId);
int  PackScale(const char* coreId);
int  LastMatchedTiles();

// 图块抓取导出模式（供社区创作者导出唯一 8×8 图块清单与原始图块数据）
void EnableDump(const std::string& coreId, bool enable);
int  GetDumpedTileCount();
bool WriteDumpCatalog(const std::string& outDir);

// 将源 RGB565 帧按 8×8 网格执行非侵入式高清贴图替换输出至 (w*scale)×(h*scale) 目标缓冲。
// 若 coreId 未加载贴图包，立即返回 false（零分配、零修改 dst）。
// 返回 true 时表示已写入完整高清帧，*outMatched 可选返回本帧命中的 HD 图块数。
bool ApplyTiledFrame(const char* coreId, const u16* baseFb, int w, int h,
                     int scale, u16* dstHd, int* outMatched = nullptr);

}  // namespace retrohd
