// ============================================================================
// netplay.h —— 确定性回滚联机骨架（Rollback Netplay · 零外部依赖）
//
// 依托 Y-Emulator 21 核亚毫秒级确定性即时存档（SaveState / LoadState）：
//   1. 每帧以“本地输入 + 远端预测输入（上一帧延续）”推进并记录环形快照；
//   2. 当远端输入包延迟到达且与预测分歧时，立即回滚到分歧帧并高速重演至当前帧；
//   3. 提供带魔数与 CRC32 校验的紧凑 24 字节局域网输入帧数据包编解码。
// ============================================================================
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ynet {

struct InputPacket {
    uint32_t frame     = 0;
    uint32_t keys      = 0;
    uint32_t stateHash = 0; // 可选帧校验摘要（便于检测不同步）
    uint16_t playerIdx = 0; // 0=P1, 1=P2
    uint16_t flags     = 0;
};

// 紧凑 24 字节小端网络包：magic("YNP1") + frame + keys + stateHash + playerIdx + flags + crc32
bool EncodePacket(const InputPacket& pkt, uint8_t out24[24]);
bool DecodePacket(const uint8_t in24[24], InputPacket& outPkt);

struct NetplayStats {
    uint32_t currentFrame    = 0;
    uint32_t confirmedFrame  = 0;
    uint32_t rollbackCount   = 0;
    uint32_t resimFrames     = 0;
    uint32_t predictionHits  = 0;
    uint32_t predictionMiss  = 0;
};

class RollbackSession {
public:
    using SaveFn = std::function<bool(std::string& outState)>;
    using LoadFn = std::function<bool(const std::string& inState)>;
    using StepFn = std::function<void(uint32_t p1Keys, uint32_t p2Keys)>;

    void Configure(int localPlayer, int inputDelayFrames, int maxRollbackFrames,
                   SaveFn saveFn, LoadFn loadFn, StepFn stepFn);
    void Reset();

    // 记录本地当前帧输入（施加 inputDelay 后生效），并返回应发送给远端的 InputPacket
    InputPacket SubmitLocalInput(uint32_t localKeys);

    // 接收远端输入包；若比当前已执行帧滞后且与预测不同，立刻执行确定性回滚并高速重演
    bool OnRemoteInput(const InputPacket& remotePkt);

    // 推进一帧：保存快照并用当前确认/预测输入步进核心
    bool AdvanceFrame();

    const NetplayStats& Stats() const { return stats_; }
    uint32_t CurrentFrame() const { return stats_.currentFrame; }

private:
    struct FrameSlot {
        bool        valid      = false;
        uint32_t    frame      = 0;
        uint32_t    localKeys  = 0;
        uint32_t    remoteKeys = 0;
        bool        remoteConfirmed = false;
        std::string preState;  // 执行该帧之前的完整确定性快照
    };

    FrameSlot& SlotAt(uint32_t frame) { return ring_[frame % ring_.size()]; }
    uint32_t   GetLocalInputFor(uint32_t frame) const;
    uint32_t   GetRemoteInputFor(uint32_t frame, bool& outConfirmed) const;

    int localPlayer_ = 0;
    int inputDelay_  = 2;
    int maxRollback_ = 8;
    SaveFn saveFn_;
    LoadFn loadFn_;
    StepFn stepFn_;

    std::vector<FrameSlot> ring_;
    std::vector<std::pair<uint32_t, uint32_t>> localQueue_;
    std::vector<std::pair<uint32_t, uint32_t>> remoteQueue_;
    uint32_t lastLocalKeys_  = 0;
    uint32_t lastRemoteKeys_ = 0;
    NetplayStats stats_;
};

}  // namespace ynet
