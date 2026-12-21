// ============================================================================
// replay.h —— ★ 第 139 轮：录像 / 确定性回放
//
//   为什么"录像"不是存像素：一帧 NDS 画面 256×192×2 屏×2 字节 ≈ 196KB，
//   60fps 就是 11MB/s —— 存五分钟 3GB，还谈不上"无损"（编码就有损）。
//
//   这一轮走**输入端录像**：录下"起始状态快照 + 每帧输入"，回放时把状态灌回去、
//   按帧喂同样的输入重跑一遍。因为 8 个核都是确定性的（R129–R130 的即时存档已经证明了
//   "读档后重跑 20 帧画面逐位一致"），所以这条路径是**真正无损**的：
//   回放出来与当时逐像素相同，而文件大小只有 每帧 8 字节（输入）+ 一份状态。
//
//   文件格式（小端，定长头 + 变长段）：
//     0   'H','M','R','P'        魔数
//      4  u16 version = 1
//      6  u8  core[8]             核 id（"nds"/"gba"/…，\0 填充）
//     14  u32 stateSize
//     18  u32 frameCount
//     22  u32 coreRate           录制时核的采样率（回放时校验，不同则拒绝）
//     26  u32 stateHash          状态快照的 FNV-1a（快速判"是不是同一个档"）
//     30  u32 screenW, screenH, screens
//     42  u8  state[stateSize]
//      每帧 8 字节：u16 keymask / u8 touching / u8 保留 / u16 touchX / u16 touchY
// ============================================================================
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct ReplayInput {
    uint16_t keymask = 0;
    uint16_t keymask2 = 0;   // ★ 第 144 轮：玩家 2（录像格式因此升到 v2，每帧 10 字节）
    uint8_t  touching = 0;
    uint16_t touchX = 0, touchY = 0;
};

struct ReplayHeader {
    char     core[8] = {};
    uint32_t stateSize = 0;
    uint32_t frameCount = 0;
    uint32_t coreRate = 0;
    uint32_t stateHash = 0;
    uint32_t screenW = 0, screenH = 0, screens = 0;
};

class ReplayRecorder {
public:
    // 开始录制：必须给一份**起始状态**（回放的起点）
    bool Start(const std::string& coreId, uint32_t coreRate, int w, int h, int screens,
               const std::vector<uint8_t>& initialState);
    bool Push(const ReplayInput& in);          // 每帧一次
    bool Save(const char* path);               // 写盘（可重复调用，覆盖）
    bool Recording() const { return mActive; }
    uint32_t Frames() const { return (uint32_t)mInputs.size(); }
    void Stop() { mActive = false; }

private:
    ReplayHeader mHdr;
    std::vector<uint8_t> mState;
    std::vector<ReplayInput> mInputs;
    bool mActive = false;
};

class ReplayPlayer {
public:
    bool Load(const char* path);               // 校验魔数/版本/长度，坏了返回 false
    const ReplayHeader& Header() const { return mHdr; }
    const std::vector<uint8_t>& State() const { return mState; }
    const std::vector<ReplayInput>& Inputs() const { return mInputs; }
    bool Valid() const { return mOk; }

private:
    ReplayHeader mHdr;
    std::vector<uint8_t> mState;
    std::vector<ReplayInput> mInputs;
    bool mOk = false;
};

// FNV-1a（状态摘要/快速比对用；与工程里其它哈希同算法）
uint32_t ReplayHash32(const void* data, size_t n);
