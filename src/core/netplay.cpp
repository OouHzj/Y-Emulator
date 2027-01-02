// ============================================================================
// netplay.cpp —— 确定性回滚联机骨架实现
// ============================================================================
#include "netplay.h"
#include <algorithm>
#include <cstring>

namespace ynet {
namespace {

constexpr uint32_t kNetMagic = 0x31504E59u; // "YNP1"

uint32_t Crc32(const uint8_t* data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return ~crc;
}

inline void Put32(uint8_t* p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

inline uint32_t Get32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

inline void Put16(uint8_t* p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

inline uint16_t Get16(const uint8_t* p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

}  // namespace

bool EncodePacket(const InputPacket& pkt, uint8_t out24[24])
{
    if (!out24) return false;
    Put32(out24 + 0,  kNetMagic);
    Put32(out24 + 4,  pkt.frame);
    Put32(out24 + 8,  pkt.keys);
    Put32(out24 + 12, pkt.stateHash);
    Put16(out24 + 16, pkt.playerIdx);
    Put16(out24 + 18, pkt.flags);
    Put32(out24 + 20, Crc32(out24, 20));
    return true;
}

bool DecodePacket(const uint8_t in24[24], InputPacket& outPkt)
{
    if (!in24) return false;
    if (Get32(in24 + 0) != kNetMagic) return false;
    if (Get32(in24 + 20) != Crc32(in24, 20)) return false;
    outPkt.frame     = Get32(in24 + 4);
    outPkt.keys      = Get32(in24 + 8);
    outPkt.stateHash = Get32(in24 + 12);
    outPkt.playerIdx = Get16(in24 + 16);
    outPkt.flags     = Get16(in24 + 18);
    return true;
}

void RollbackSession::Configure(int localPlayer, int inputDelayFrames, int maxRollbackFrames,
                                SaveFn saveFn, LoadFn loadFn, StepFn stepFn)
{
    localPlayer_ = (localPlayer == 1) ? 1 : 0;
    inputDelay_  = std::clamp(inputDelayFrames, 0, 8);
    maxRollback_ = std::clamp(maxRollbackFrames, 1, 32);
    saveFn_ = std::move(saveFn);
    loadFn_ = std::move(loadFn);
    stepFn_ = std::move(stepFn);
    Reset();
}

void RollbackSession::Reset()
{
    ring_.assign((size_t)(maxRollback_ + 4), FrameSlot{});
    localQueue_.clear();
    remoteQueue_.clear();
    lastLocalKeys_ = 0;
    lastRemoteKeys_ = 0;
    stats_ = NetplayStats{};
}

uint32_t RollbackSession::GetLocalInputFor(uint32_t frame) const
{
    for (auto it = localQueue_.rbegin(); it != localQueue_.rend(); ++it) {
        if (it->first == frame) return it->second;
    }
    return lastLocalKeys_;
}

uint32_t RollbackSession::GetRemoteInputFor(uint32_t frame, bool& outConfirmed) const
{
    for (auto it = remoteQueue_.rbegin(); it != remoteQueue_.rend(); ++it) {
        if (it->first == frame) {
            outConfirmed = true;
            return it->second;
        }
    }
    outConfirmed = false;
    return lastRemoteKeys_;
}

InputPacket RollbackSession::SubmitLocalInput(uint32_t localKeys)
{
    const uint32_t targetFrame = stats_.currentFrame + (uint32_t)inputDelay_;
    lastLocalKeys_ = localKeys;
    localQueue_.push_back({ targetFrame, localKeys });
    if (localQueue_.size() > 64u) localQueue_.erase(localQueue_.begin());

    InputPacket pkt;
    pkt.frame     = targetFrame;
    pkt.keys      = localKeys;
    pkt.playerIdx = (uint16_t)localPlayer_;
    return pkt;
}

bool RollbackSession::OnRemoteInput(const InputPacket& remotePkt)
{
    remoteQueue_.push_back({ remotePkt.frame, remotePkt.keys });
    if (remoteQueue_.size() > 64u) remoteQueue_.erase(remoteQueue_.begin());
    lastRemoteKeys_ = remotePkt.keys;
    if (remotePkt.frame > stats_.confirmedFrame) stats_.confirmedFrame = remotePkt.frame;

    // 尚未执行到该帧：直接排队等待 AdvanceFrame 使用即可
    if (remotePkt.frame >= stats_.currentFrame) return true;
    // 超过回滚窗口则放弃回滚
    if (stats_.currentFrame - remotePkt.frame > (uint32_t)maxRollback_) return false;

    FrameSlot& target = SlotAt(remotePkt.frame);
    if (!target.valid || target.frame != remotePkt.frame) return false;

    if (target.remoteKeys == remotePkt.keys) {
        target.remoteConfirmed = true;
        stats_.predictionHits++;
        return true;
    }

    // 预测失误：加载分歧帧之前的确定性快照，修正远端输入后高速重演至 currentFrame
    stats_.predictionMiss++;
    if (!loadFn_ || !saveFn_ || !stepFn_ || !loadFn_(target.preState)) return false;

    stats_.rollbackCount++;
    for (uint32_t f = remotePkt.frame; f < stats_.currentFrame; ++f) {
        FrameSlot& sl = SlotAt(f);
        sl.valid = true;
        sl.frame = f;
        saveFn_(sl.preState);
        bool conf = false;
        const uint32_t lk = GetLocalInputFor(f);
        const uint32_t rk = GetRemoteInputFor(f, conf);
        sl.localKeys = lk;
        sl.remoteKeys = rk;
        sl.remoteConfirmed = conf;
        const uint32_t p1 = (localPlayer_ == 0) ? lk : rk;
        const uint32_t p2 = (localPlayer_ == 0) ? rk : lk;
        stepFn_(p1, p2);
        stats_.resimFrames++;
    }
    return true;
}

bool RollbackSession::AdvanceFrame()
{
    if (!saveFn_ || !stepFn_) return false;
    const uint32_t f = stats_.currentFrame;
    FrameSlot& sl = SlotAt(f);
    sl.valid = true;
    sl.frame = f;
    if (!saveFn_(sl.preState)) return false;

    bool conf = false;
    const uint32_t lk = GetLocalInputFor(f);
    const uint32_t rk = GetRemoteInputFor(f, conf);
    sl.localKeys = lk;
    sl.remoteKeys = rk;
    sl.remoteConfirmed = conf;

    const uint32_t p1 = (localPlayer_ == 0) ? lk : rk;
    const uint32_t p2 = (localPlayer_ == 0) ? rk : lk;
    stepFn_(p1, p2);
    stats_.currentFrame++;
    return true;
}

}  // namespace ynet
