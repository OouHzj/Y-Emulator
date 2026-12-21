// rewind.cpp —— 倒带环形缓冲（★ 第 137 轮）
#include "rewind.h"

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
    mBytes = 0;
    mDropCount = mDropBytes = 0;
}

bool RewindBuffer::Push(const std::vector<uint8_t>& snap)
{
    if (!mEnabled || snap.empty()) return false;
    // 单份就超过总预算 ⇒ 不存（否则会把整个环挤空，倒带永远没内容）
    if (snap.size() > mMaxBytes) { mDropBytes++; return false; }

    mRing.push_back(snap);
    mBytes += snap.size();

    // 淘汰：先按份数，再按字节
    while ((int)mRing.size() > mMaxSnapshots) {
        mBytes -= mRing.front().size();
        mRing.pop_front();
        mDropCount++;
    }
    while (mBytes > mMaxBytes && mRing.size() > 1) {
        mBytes -= mRing.front().size();
        mRing.pop_front();
        mDropBytes++;
    }
    return true;
}

const std::vector<uint8_t>* RewindBuffer::Pop()
{
    if (mRing.empty()) return nullptr;
    // ★ 不倒着弹：Pop 后对象仍留在环里（调用方立刻 LoadState 用），
    //   但为了"连续倒带"，取出后把它从环尾移除，下一次 Pop 得到更早的一份。
    static std::vector<uint8_t> out;
    out = std::move(mRing.back());
    mRing.pop_back();
    mBytes -= out.size();
    return &out;
}
