// replay.cpp —— 录像/确定性回放实现（★ 第 139 轮）
#include "replay.h"

#include <cstring>

static const uint8_t kMagic[4] = { 'H', 'M', 'R', 'P' };
static const uint16_t kVersion = 2;      // ★ 第 144 轮：加入玩家 2 输入（每帧 10 字节）
static const size_t kHeaderBytes = 42;
static const size_t kFrameBytes = 10;     // keymask(2) + keymask2(2) + touching(1) + 保留(1) + touchX(2) + touchY(2)

uint32_t ReplayHash32(const void* data, size_t n)
{
    const uint8_t* p = (const uint8_t*)data;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

static void PutU16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void PutU32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint16_t GetU16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t GetU32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

// ---------------------------------------------------------------- 录制
bool ReplayRecorder::Start(const std::string& coreId, uint32_t coreRate, int w, int h, int screens,
                           const std::vector<uint8_t>& initialState)
{
    if (initialState.empty()) return false;      // 没有起点就无法回放
    mHdr = ReplayHeader();
    snprintf(mHdr.core, sizeof(mHdr.core), "%s", coreId.c_str());
    mHdr.stateSize = (uint32_t)initialState.size();
    mHdr.coreRate = coreRate;
    mHdr.stateHash = ReplayHash32(initialState.data(), initialState.size());
    mHdr.screenW = (uint32_t)w; mHdr.screenH = (uint32_t)h; mHdr.screens = (uint32_t)screens;
    mHdr.frameCount = 0;
    mState = initialState;
    mInputs.clear();
    mActive = true;
    return true;
}

bool ReplayRecorder::Push(const ReplayInput& in)
{
    if (!mActive) return false;
    mInputs.push_back(in);
    mHdr.frameCount = (uint32_t)mInputs.size();
    return true;
}

bool ReplayRecorder::Save(const char* path)
{
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    uint8_t h[kHeaderBytes] = {0};
    memcpy(h, kMagic, 4);
    PutU16(h + 4, kVersion);
    memcpy(h + 6, mHdr.core, 8);
    PutU32(h + 14, mHdr.stateSize);
    PutU32(h + 18, mHdr.frameCount);
    PutU32(h + 22, mHdr.coreRate);
    PutU32(h + 26, mHdr.stateHash);
    PutU32(h + 30, mHdr.screenW);
    PutU32(h + 34, mHdr.screenH);
    PutU32(h + 38, mHdr.screens);
    bool ok = fwrite(h, 1, kHeaderBytes, f) == kHeaderBytes;
    if (ok && !mState.empty()) ok = fwrite(mState.data(), 1, mState.size(), f) == mState.size();
    if (ok) {
        for (const auto& in : mInputs) {
            uint8_t b[kFrameBytes] = {0};
            PutU16(b + 0, in.keymask);
            PutU16(b + 2, in.keymask2);
            b[4] = in.touching;
            b[5] = 0;
            PutU16(b + 6, in.touchX);
            PutU16(b + 8, in.touchY);
            if (fwrite(b, 1, kFrameBytes, f) != kFrameBytes) { ok = false; break; }
        }
    }
    fclose(f);
    return ok;
}

// ---------------------------------------------------------------- 回放
bool ReplayPlayer::Load(const char* path)
{
    mOk = false;
    mState.clear();
    mInputs.clear();
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint8_t h[kHeaderBytes] = {0};
    if (fread(h, 1, kHeaderBytes, f) != kHeaderBytes) { fclose(f); return false; }
    if (memcmp(h, kMagic, 4) != 0) { fclose(f); return false; }
    if (GetU16(h + 4) != kVersion) { fclose(f); return false; }
    memcpy(mHdr.core, h + 6, 8);
    mHdr.stateSize = GetU32(h + 14);
    mHdr.frameCount = GetU32(h + 18);
    mHdr.coreRate = GetU32(h + 22);
    mHdr.stateHash = GetU32(h + 26);
    mHdr.screenW = GetU32(h + 30);
    mHdr.screenH = GetU32(h + 34);
    mHdr.screens = GetU32(h + 38);
    if (mHdr.stateSize == 0 || mHdr.stateSize > (64u << 20)) { fclose(f); return false; }

    mState.resize(mHdr.stateSize);
    if (fread(mState.data(), 1, mHdr.stateSize, f) != mHdr.stateSize) { fclose(f); return false; }
    // 状态摘要不符 ⇒ 文件被截断/篡改（或者不是同一份档）
    if (ReplayHash32(mState.data(), mState.size()) != mHdr.stateHash) { fclose(f); return false; }

    mInputs.resize(mHdr.frameCount);
    for (uint32_t i = 0; i < mHdr.frameCount; i++) {
        uint8_t b[kFrameBytes] = {0};
        if (fread(b, 1, kFrameBytes, f) != kFrameBytes) { fclose(f); return false; }   // 截断
        mInputs[i].keymask = GetU16(b + 0);
        mInputs[i].keymask2 = GetU16(b + 2);
        mInputs[i].touching = b[4];
        mInputs[i].touchX = GetU16(b + 6);
        mInputs[i].touchY = GetU16(b + 8);
    }
    fclose(f);
    mOk = true;
    return true;
}
