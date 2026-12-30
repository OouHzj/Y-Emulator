// rewind.cpp —— 倒带环形缓冲（★ 第 137 轮）
#include "rewind.h"
#include <utility>

void RewindBuffer::Configure(bool enabled, int maxSnapshots, size_t maxBytes, int stride)
{
    mEnabled = enabled;
    mMaxSnapshots = (maxSnapshots < 1) ? 1 : maxSnapshots;
    mMaxBytes = (maxBytes < 4096) ? 4096 : maxBytes;     // 给个下限，别配成 0 后什么都不存
    mStride = (stride < 1) ? 1 : stride;
    Clear();
}

void RewindBuffer::Clear()
{
    mRing.clear();
    std::vector<uint8_t>().swap(mPopped);
    mTick = 0;
    mBytes = 0;
    mDropCount = mDropBytes = 0;
}

bool RewindBuffer::Push(std::vector<uint8_t> snap)
{
    if (!mEnabled || snap.empty()) return false;
    // 单份就超过总预算 ⇒ 不存（否则会把整个环挤空，倒带永远没内容）
    if (snap.size() > mMaxBytes) { mDropBytes++; return false; }

    std::vector<uint8_t>().swap(mPopped);
    const auto size = snap.size();
    mRing.push_back(std::move(snap));

    // 淘汰：先按份数，再按字节
    while (mRing.size() > static_cast<size_t>(mMaxSnapshots)) {
        mBytes -= mRing.front().size();
        mRing.pop_front();
        mDropCount++;
    }
    while (mBytes > mMaxBytes - size) {
        mBytes -= mRing.front().size();
        mRing.pop_front();
        mDropBytes++;
    }
    mBytes += size;
    return true;
}

const std::vector<uint8_t>* RewindBuffer::Pop()
{
    if (mRing.empty()) return nullptr;
    mPopped = std::move(mRing.back());
    mRing.pop_back();
    mBytes -= mPopped.size();
    mTick = 0;
    return &mPopped;
}
