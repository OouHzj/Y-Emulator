// ============================================================================
// rewind.h —— ★ 第 137 轮：倒带（环形快照）
//
//   为什么单独一层：倒带的正确性全在**环形缓冲的淘汰与顺序**上，而它又直接吃内存。
//   做成纯容器（不碰核、不碰 UI）才能：
//     · 用小假数据逐条断言"满了怎么淘汰""回退顺序对不对""字节预算怎么算"
//     · 把"默认关闭 + 可配上限"作为**类型的一等公民**，避免哪次忘了关就吃掉几百 MB
//
//   容量口径：默认 **关闭**；打开后受两道闸门限制——
//     · maxSnapshots：最多存几份
//     · maxBytes    ：总字节上限（超了就淘汰最旧的）
//   单个快照的大小因核而异（NDS 约 5MB、GBA 675KB、GB 148KB），所以两道闸门都要有：
//   只按份数限制会让 NDS 一份就顶掉别的核几十份。
//
//   ★ 采样策略：不是每帧都存（那会 5MB×60/s）。由调用方按 `Stride` 每 N 帧存一份，
//     倒带一次就回退 N 帧 —— 这是"内存换精度"的显式取舍，写在这里而不是藏在调用点。
// ============================================================================
#pragma once
#include <cstdint>
#include <deque>
#include <vector>

class RewindBuffer {
public:
    // ---- 配置 ----
    void Configure(bool enabled, int maxSnapshots, size_t maxBytes, int stride);
    bool Enabled() const { return mEnabled; }
    void SetEnabled(bool on) { mEnabled = on; if (!on) Clear(); }
    int  Stride() const { return mStride; }
    int  Capacity() const { return mMaxSnapshots; }
    size_t MaxBytes() const { return mMaxBytes; }
    void Clear();

    // ---- 存取 ----
    bool Push(const std::vector<uint8_t>& snap);       // 满了自动淘汰最旧；超字节预算也淘汰
    bool CanRewind() const { return !mRing.empty(); }
    int  Count() const { return (int)mRing.size(); }
    size_t Bytes() const { return mBytes; }
    // 取出**最近一份**（消费掉，便于"连续倒带"）；空则返回 nullptr
    const std::vector<uint8_t>* Pop();

    // ---- 诊断（日志/考卷用）----
    int  DroppedByCount() const { return mDropCount; }
    int  DroppedByBytes() const { return mDropBytes; }

private:
    std::deque<std::vector<uint8_t>> mRing;
    size_t mBytes = 0;
    bool   mEnabled = false;
    int    mMaxSnapshots = 16;
    size_t mMaxBytes = 128u * 1024 * 1024;   // 128 MB
    int    mStride = 30;                     // 每 30 帧存一份
    int    mDropCount = 0, mDropBytes = 0;
};
