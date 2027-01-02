// ============================================================================
// android_src/jni/gl_renderer.h —— R1805: Android OpenGL ES 2.0/3.0 原生 GPU 渲染器
//
//   设计目标：
//     · 彻底替代 CPU ANativeWindow_lock + 整屏 memset + 行拷贝（从 ~2-5ms 降至 <0.5ms）；
//     · RGB565 原始帧缓冲直接 glTexSubImage2D(GL_RGB, GL_UNSIGNED_SHORT_5_6_5) 上传 GPU；
//     · Ping-Pong 双缓冲纹理池消除移动 GPU 管线等待；
//     · 按模式编译特化 GLSL ES 2.0 着色器（零片元动态分支），支持 9-tap xBR 与正交 LCD 校色；
//     · 仅在渲染线程持有 EGLContext，Surface 旋转/重建通过 generation 隔离并 ANativeWindow_acquire 防 UAF；
//     · 任何驱动异常或用户切换“软件回退”时无痛退回 ANativeWindow CPU 路径。
// ============================================================================
#pragma once
#include <android/native_window.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <cstdint>

#include "core/android_bridge.h"

namespace ygl {

class GlRenderer {
public:
    GlRenderer() = default;
    ~GlRenderer() { Shutdown(); }

    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    // 绑定/刷新 ANativeWindow（调用方需传入已 ANativeWindow_acquire 的句柄或 nullptr；
    // 本函数接管并负责最终 ANativeWindow_release）
    bool SyncSurface(ANativeWindow* acquiredWin, uint64_t gen, int& outW, int& outH);

    // 仅销毁 EGLSurface（保留 EGLContext/着色器以便旋转秒恢复或软件回退安全占用窗口）
    void DetachSurface();

    // 彻底释放 EGLDisplay / Context / Program / Textures（必须在渲染线程退出前调用）
    void Shutdown();

    bool IsReady() const { return ready_ && dpy_ != EGL_NO_DISPLAY && surf_ != EGL_NO_SURFACE; }
    uint64_t BoundGen() const { return boundGen_; }
    int SurfaceW() const { return surfW_; }
    int SurfaceH() const { return surfH_; }

    // lcdColorMode: 0=关, 1=AGB-001 GBA LCD, 2=CGB-001 GBC LCD（可与任意着色器正交叠加）
    bool Present(const uint16_t* s0, int w0, int h0,
                 const uint16_t* s1, int w1, int h1,
                 const yandroid::LayoutResult& lay,
                 int shaderMode,
                 int gbPalette,
                 int64_t& outUploadUs,
                 int64_t& outDrawUs,
                 int64_t& outSwapUs,
                 int lcdColorMode = 0);

private:
    bool EnsureContext();
    bool InitGl();
    void DestroyGl();
    bool BuildModeProgram(int mode);
    int  ResolveProgram(int mode);
    void EnsureTexture(int ring, int idx, const uint16_t* pixels, int w, int h, bool linear);
    void DrawQuad(int progIdx, int ring, int idx, const yandroid::ScreenRect& r,
                  int gbPalette, int lcdColorMode);

    EGLDisplay dpy_ = EGL_NO_DISPLAY;
    EGLConfig  cfg_ = nullptr;
    EGLContext ctx_ = EGL_NO_CONTEXT;
    EGLSurface surf_ = EGL_NO_SURFACE;
    ANativeWindow* boundWin_ = nullptr;
    uint64_t boundGen_ = 0;
    int surfW_ = 0;
    int surfH_ = 0;
    bool ready_ = false;
    bool initFailed_ = false;
    bool glInit_ = false;

    GLuint progs_[yandroid::SHADER_COUNT] = { 0 };
    bool   progFailed_[yandroid::SHADER_COUNT] = { false };
    GLint  aPos_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    GLint  aUv_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    GLint  uTex_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    GLint  uGbPal_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    GLint  uLcdColor_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    GLint  uTexSize_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };
    GLint  uDstSize_[yandroid::SHADER_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1 };

    // Ping-Pong 双缓冲纹理池 [ring 0..1][screen 0..1]，消除 glTexSubImage2D 管线停顿
    GLuint tex_[2][2] = { { 0, 0 }, { 0, 0 } };
    int texW_[2][2] = { { 0, 0 }, { 0, 0 } };
    int texH_[2][2] = { { 0, 0 }, { 0, 0 } };
    int texLinear_[2][2] = { { -1, -1 }, { -1, -1 } };
    int texRing_ = 0;
};

}  // namespace ygl
