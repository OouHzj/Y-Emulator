// ============================================================================
// midp.h —— ★ 第 152 轮：最小 MIDP 壳（J2ME 预研第 7 步）
//
//   目的：让"一个 MIDlet 能起来、能画出第一帧"成为可能。
//   MIDP 的库类（MIDlet/Display/Canvas/Graphics）**没有 class 文件**，
//   所以由这个壳实现 JvmHost，接管这些类的调用；画布是一块 RGB565 帧缓冲。
//
//   刻意不做：字体（drawString 暂不支持）、Image、Command/事件、Timer。
// ============================================================================
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "jvm.h"

// 屏幕：RGB565
struct MidpScreen {
    int w = 176, h = 208;
    std::vector<uint16_t> fb;

    MidpScreen() = default;
    MidpScreen(int width, int height) : w(width), h(height), fb((size_t)width * height, 0xFFFFu) {}
    void Clear(uint16_t c) { fb.assign((size_t)w * h, c); }
    bool In(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    void Put(int x, int y, uint16_t c)
    {
        if (In(x, y)) fb[(size_t)y * w + x] = c;
    }
    void Fill(int x, int y, int rw, int rh, uint16_t c);
    void Rect(int x, int y, int rw, int rh, uint16_t c);
    void Line(int x0, int y0, int x1, int y1, uint16_t c);
};

// MIDP 壳：实现 JvmHost，负责库类方法与帧缓冲
struct MidpApp : JvmHost {
    MidpScreen screen;
    std::string log;                 // 生命周期/事件流水（给闸门看的证据）

    int32_t displayRef = 0;
    int32_t canvasRef = 0;
    int32_t graphicsRef = 0;
    std::string canvasCls;

    int32_t color = 0;               // 当前画笔色（0xRRGGBB）
    bool dirty = true;
    int paintCalls = 0;
    int startAppCalls = 0;
    // ★ 第 456 轮：RMS（RecordStore）—— 最小实现：一个记录库 = 一串字节数组
    //   真机落到设备存储；本项目落到 `rms/<库名>.rms`（沙箱目录），并在内存里保留一份。
    std::map<std::string, std::vector<std::string>> rms;   // 库名 → 每条记录的字节
    int rmsOpens = 0;                                      // openRecordStore 次数（闸门用）
    std::map<int, std::string> storeNames;                 // 句柄 → 库名
    // ★ 第 456 轮：RMS 由 RmsStore（src/core/rms.*）承载，MIDP 只做句柄到库名的映射
    std::string RmsPath(const std::string& name) const;
    int32_t keyStates = 0;           // 上一帧的按键掩码（MIDP 键码位）
    int keyEvents = 0;               // 派发过多少次 keyPressed/keyReleased

    // ★ 第 154 轮：离屏图像（Image）与"这个 Graphics 画到哪"
    std::map<int32_t, MidpScreen> images;      // Image 句柄 → 像素
    std::map<int32_t, int32_t> gfxTarget;      // Graphics 句柄 → Image 句柄（0 = 屏幕）
    // ★ 第 155 轮：从 JAR 里取 PNG 资源
    const std::vector<uint8_t>* jar = nullptr;

    explicit MidpApp(int width = 176, int height = 208) : screen(width, height) {}

    int NativeCall(JvmHostCtx& ctx, const std::string& cls, const std::string& method,
                   const std::string& desc, const std::vector<int32_t>& locals,
                   int32_t& rv, std::string& err) override;
};

// 运行一个 MIDlet：打开 JAR（或目录），构造主类、调 startApp、按需 paint，最后可存 BMP
//   keysMask：每帧都按下的 MIDP 键码位（bit0=UP bit1=DOWN bit2=LEFT bit3=RIGHT bit4=FIRE）
//   返回 0 = 成功
int MidpRun(const std::string& jarOrDir, const std::string& mainClass, int frames,
            const std::string& shotPath, int32_t keysMask = 0);

// 把 MIDP 屏幕存成 32 位 BMP（BGRA，自顶向下）
bool MidpSaveBmp(const char* path, const MidpScreen& s);

// ★ 第 153 轮：5×7 点阵文本（`0x20`–`0x5A`；小写按大写画；其它字符画空心方框）
void MidpDrawText(MidpScreen& s, int x, int y, const std::string& text, uint16_t color, int scale = 1);
