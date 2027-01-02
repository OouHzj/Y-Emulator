// ============================================================================
// android_src/jni/gl_renderer.cpp —— R1805: Android OpenGL ES 2.0/3.0 原生 GPU 渲染实现
//   · 编译期特化每模式 GLSL Program（#define SHADER_MODE <m>，消除片元动态分支）
//   · 9-tap 3x3 xBR / ScaleFX-lite 斜边插值（区分斜边与 1px 正交文字笔画）
//   · 正交可叠加 uLcdColor（0=关 1=AGB-001 2=CGB-001，无幂函数快速多项式 gamma 近似）
//   · Ping-Pong 双缓冲纹理池 tex_[2][2]（消除移动端 GPU 管线停顿）
// ============================================================================
#include "gl_renderer.h"

#include <android/log.h>
#include <chrono>
#include <cstdio>

#define GL_LOGI(...) __android_log_print(ANDROID_LOG_INFO,  "YCoreGL", __VA_ARGS__)
#define GL_LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "YCoreGL", __VA_ARGS__)

namespace ygl {

namespace {

constexpr const char* kVertSrc = R"(
attribute vec2 aPos;
attribute vec2 aUv;
varying vec2 vUv;
void main() {
    gl_Position = vec4(aPos, 0.0, 1.0);
    vUv = aUv;
}
)";

// 纯平直角 GLSL ES 2.0 片元着色器模板（通过前置 #define SHADER_MODE <m> 编译期特化，100% 严禁桶形曲率）
//   0 = 锐利像素 (Nearest)
//   1 = 锐化双线性 (Sharp-Bilinear)
//   2 = 平铺扫描线 (Flat Scanlines)
//   3 = 掌机 LCD 点阵栅格
//   4 = 鲜艳色彩增强
//   6 = 9-tap 3x3 xBR / ScaleFX-lite 像素高清斜边插值（保 1px 字体锐利、平顺精灵斜边）
//   7 = GBA 硬件色彩还原校正（AGB-001 LCD 色彩空间，消除 OLED 刺眼过饱和）
//   uLcdColor: 0=关 1=AGB-001 GBA LCD 2=CGB-001 GBC LCD（可与任意着色器正交叠加，无幂函数）
//   uGbPal: 0=关 1=DMG 经典绿屏 2=Pocket 经典灰 3=复古琥珀 4=清透冰蓝（可与任意着色器叠加）
constexpr const char* kFragSrc = R"(
#ifndef SHADER_MODE
#define SHADER_MODE 0
#endif
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D uTex;
uniform int uGbPal;
uniform int uLcdColor;
uniform vec2 uTexSize;
uniform vec2 uDstSize;
varying vec2 vUv;

#if SHADER_MODE == 1 || SHADER_MODE == 2 || SHADER_MODE == 4 || SHADER_MODE == 7
vec2 sharpUv(vec2 uv) {
    vec2 texSz = max(uTexSize, vec2(1.0));
    vec2 texel = uv * texSz;
    vec2 texelFloor = floor(texel);
    vec2 s = max(floor(uDstSize / texSz), vec2(1.0));
    vec2 regionRange = 0.5 - 0.5 / s;
    vec2 distFromCenter = fract(texel) - 0.5;
    vec2 f = (distFromCenter - clamp(distFromCenter, -regionRange, regionRange)) * s + 0.5;
    return (texelFloor + f) / texSz;
}
#endif

#if SHADER_MODE == 6
float colDist(vec3 x, vec3 y) {
    vec3 d = x - y;
    float dy = abs(dot(d, vec3(0.299, 0.587, 0.114)));
    float du = abs(dot(d, vec3(-0.169, -0.331, 0.500)));
    float dv = abs(dot(d, vec3(0.500, -0.419, -0.081)));
    return dy + 0.35 * du + 0.35 * dv;
}

vec3 blendXbrCorner(vec3 baseCol, vec3 n1, vec3 n2,
                    float d_n1n2, float d_en1, float d_en2,
                    float d_ecn, float d_edg1, float d_edg2,
                    float d_opp1, float d_opp2,
                    float coordSum, float aa) {
    if (coordSum < 0.5 + aa && d_n1n2 < 0.12 && min(d_en1, d_en2) > 0.08 && min(d_edg1, d_edg2) < 0.14) {
        float eWt = d_edg1 + d_edg2 + 2.0 * d_n1n2;
        float cWt = d_opp1 + d_opp2 + 2.0 * d_ecn;
        if (eWt + 0.01 < cWt) {
            float w = 1.0 - smoothstep(0.5 - aa, 0.5 + aa, coordSum);
            return mix(baseCol, 0.5 * (n1 + n2), w);
        }
    }
    return baseCol;
}

vec3 xbrzLite(vec2 uv) {
    vec2 texSz = max(uTexSize, vec2(1.0));
    vec2 px = 1.0 / texSz;
    vec2 tc = uv * texSz;
    vec2 fp = fract(tc);
    vec2 base = (floor(tc) + 0.5) * px;

    // 9-tap 3x3 邻域（a b c / d e f / g h i）
    vec3 a = texture2D(uTex, base + vec2(-px.x, -px.y)).rgb;
    vec3 b = texture2D(uTex, base + vec2(  0.0, -px.y)).rgb;
    vec3 c = texture2D(uTex, base + vec2( px.x, -px.y)).rgb;
    vec3 d = texture2D(uTex, base + vec2(-px.x,   0.0)).rgb;
    vec3 e = texture2D(uTex, base).rgb;
    vec3 f = texture2D(uTex, base + vec2( px.x,   0.0)).rgb;
    vec3 g = texture2D(uTex, base + vec2(-px.x,  px.y)).rgb;
    vec3 h = texture2D(uTex, base + vec2(  0.0,  px.y)).rgb;
    vec3 i = texture2D(uTex, base + vec2( px.x,  px.y)).rgb;

    float d_eb = colDist(e, b);
    float d_ed = colDist(e, d);
    float d_ef = colDist(e, f);
    float d_eh = colDist(e, h);

    float d_ea = colDist(e, a);
    float d_ec = colDist(e, c);
    float d_eg = colDist(e, g);
    float d_ei = colDist(e, i);

    float d_bd = colDist(b, d);
    float d_bf = colDist(b, f);
    float d_hd = colDist(h, d);
    float d_hf = colDist(h, f);

    vec2 scale2 = uDstSize / texSz;
    float pxScale = max(min(scale2.x, scale2.y), 1.0);
    float aa = clamp(0.707 / pxScale, 0.06, 0.35);

    vec3 outc = e;
    outc = blendXbrCorner(outc, b, d, d_bd, d_eb, d_ed, d_ea, d_ec, d_eg, d_bf, d_hd,
                          fp.x + fp.y, aa);
    outc = blendXbrCorner(outc, b, f, d_bf, d_eb, d_ef, d_ec, d_ea, d_ei, d_bd, d_hf,
                          (1.0 - fp.x) + fp.y, aa);
    outc = blendXbrCorner(outc, h, d, d_hd, d_eh, d_ed, d_eg, d_ea, d_ei, d_hf, d_bd,
                          fp.x + (1.0 - fp.y), aa);
    outc = blendXbrCorner(outc, h, f, d_hf, d_eh, d_ef, d_ei, d_ec, d_eg, d_hd, d_bf,
                          (1.0 - fp.x) + (1.0 - fp.y), aa);
    return outc;
}
#endif

// 正交掌机 LCD 色彩还原（快速多项式 c*c / sqrt 混合近似 gamma，无幂函数调用）
vec3 applyLcdColor(vec3 c, int lcdMode) {
    vec3 cc = clamp(c, 0.0, 1.0);
    vec3 c2 = cc * cc;
    vec3 lin;
    vec3 m;
    if (lcdMode == 1) {
        // AGB-001 GBA LCD: gamma(~3.2 -> 2.2) + 硬件色域矩阵
        vec3 c3 = c2 * cc;
        lin = mix(c3, c2 * c2, 0.2);
        m = vec3(
            lin.r * 0.84 + lin.g * 0.14 + lin.b * 0.02,
            lin.r * 0.06 + lin.g * 0.80 + lin.b * 0.14,
            lin.r * 0.04 + lin.g * 0.10 + lin.b * 0.86
        );
    } else {
        // CGB-001 GBC LCD: gamma(~2.6 -> 2.2) + 硬件色域矩阵
        lin = c2 * mix(sqrt(cc), cc, 0.2);
        m = vec3(
            lin.r * 0.82 + lin.g * 0.14 + lin.b * 0.04,
            lin.r * 0.08 + lin.g * 0.78 + lin.b * 0.14,
            lin.r * 0.02 + lin.g * 0.20 + lin.b * 0.78
        );
    }
    vec3 cm = clamp(m, 0.0, 1.0);
    vec3 s = sqrt(cm);
    return mix(s, sqrt(s), 0.18);
}

vec3 applyGbPalette(vec3 c, int pal) {
    if (pal <= 0) return c;
    float lum = clamp(dot(c, vec3(0.299, 0.587, 0.114)), 0.0, 1.0);
    vec3 c0, c1, c2, c3;
    if (pal == 1) {
        c0 = vec3(0.059, 0.220, 0.059); c1 = vec3(0.188, 0.384, 0.188);
        c2 = vec3(0.545, 0.675, 0.059); c3 = vec3(0.608, 0.737, 0.059);
    } else if (pal == 2) {
        c0 = vec3(0.102, 0.118, 0.110); c1 = vec3(0.329, 0.365, 0.341);
        c2 = vec3(0.620, 0.659, 0.627); c3 = vec3(0.847, 0.882, 0.847);
    } else if (pal == 3) {
        c0 = vec3(0.140, 0.075, 0.020); c1 = vec3(0.450, 0.240, 0.055);
        c2 = vec3(0.790, 0.490, 0.125); c3 = vec3(0.985, 0.800, 0.350);
    } else {
        c0 = vec3(0.055, 0.125, 0.220); c1 = vec3(0.185, 0.365, 0.545);
        c2 = vec3(0.490, 0.715, 0.860); c3 = vec3(0.865, 0.955, 0.995);
    }
    if (lum < 0.333) return mix(c0, c1, lum * 3.0);
    if (lum < 0.666) return mix(c1, c2, (lum - 0.333) * 3.0);
    return mix(c2, c3, (lum - 0.666) * 3.0);
}

void main() {
#if SHADER_MODE == 0
    vec3 col = texture2D(uTex, vUv).rgb;
#elif SHADER_MODE == 1
    vec3 col = texture2D(uTex, sharpUv(vUv)).rgb;
#elif SHADER_MODE == 2
    vec3 c = texture2D(uTex, sharpUv(vUv)).rgb;
    float scan = 0.86 + 0.14 * cos(vUv.y * uTexSize.y * 6.2831853);
    vec3 col = clamp(c * scan, 0.0, 1.0);
#elif SHADER_MODE == 3
    vec3 c = texture2D(uTex, vUv).rgb;
    vec2 sub = fract(vUv * uTexSize);
    float gx = smoothstep(0.0, 0.10, sub.x) * smoothstep(0.0, 0.10, 1.0 - sub.x);
    float gy = smoothstep(0.0, 0.10, sub.y) * smoothstep(0.0, 0.10, 1.0 - sub.y);
    float grid = 0.86 + 0.14 * gx * gy;
    vec3 warm = vec3(c.r * 1.02, c.g * 1.01, c.b * 0.97);
    vec3 col = clamp(warm * grid, 0.0, 1.0);
#elif SHADER_MODE == 6
    vec3 col = xbrzLite(vUv);
#elif SHADER_MODE == 7
    vec3 col = applyLcdColor(texture2D(uTex, sharpUv(vUv)).rgb, 1);
#else
    vec3 c = texture2D(uTex, sharpUv(vUv)).rgb;
    float lum = dot(c, vec3(0.299, 0.587, 0.114));
    vec3 sat = clamp(mix(vec3(lum), c, 1.18), 0.0, 1.0);
    vec3 col = mix(sat, sqrt(sat), 0.12);
#endif
#if SHADER_MODE != 7
    if (uLcdColor > 0) {
        col = applyLcdColor(col, uLcdColor);
    }
#endif
    col = applyGbPalette(col, uGbPal);
    gl_FragColor = vec4(col, 1.0);
}
)";

GLuint CompileShaderSources(GLenum type, const char* const* srcs, GLsizei count)
{
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, count, srcs, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = { 0 };
        glGetShaderInfoLog(sh, (GLsizei)sizeof(log) - 1, nullptr, log);
        GL_LOGE("GLSL 编译失败(type=0x%x): %s", (unsigned)type, log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

}  // namespace

bool GlRenderer::EnsureContext()
{
    if (dpy_ != EGL_NO_DISPLAY && ctx_ != EGL_NO_CONTEXT) return true;
    if (initFailed_) return false;

    dpy_ = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy_ == EGL_NO_DISPLAY) {
        GL_LOGE("eglGetDisplay 失败");
        initFailed_ = true;
        return false;
    }
    EGLint maj = 0, min = 0;
    if (!eglInitialize(dpy_, &maj, &min)) {
        GL_LOGE("eglInitialize 失败 (0x%x)", (unsigned)eglGetError());
        dpy_ = EGL_NO_DISPLAY;
        initFailed_ = true;
        return false;
    }

    const EGLint cfgAttribs[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
        EGL_RED_SIZE,        8,
        EGL_GREEN_SIZE,      8,
        EGL_BLUE_SIZE,       8,
        EGL_NONE
    };
    EGLint numCfg = 0;
    if (!eglChooseConfig(dpy_, cfgAttribs, &cfg_, 1, &numCfg) || numCfg < 1) {
        // 回退 565 配置以兼容老旧设备
        const EGLint fallbackAttribs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
            EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
            EGL_RED_SIZE,        5,
            EGL_GREEN_SIZE,      6,
            EGL_BLUE_SIZE,       5,
            EGL_NONE
        };
        if (!eglChooseConfig(dpy_, fallbackAttribs, &cfg_, 1, &numCfg) || numCfg < 1) {
            GL_LOGE("eglChooseConfig 失败");
            Shutdown();
            initFailed_ = true;
            return false;
        }
    }

    const EGLint ctxAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    ctx_ = eglCreateContext(dpy_, cfg_, EGL_NO_CONTEXT, ctxAttribs);
    if (ctx_ == EGL_NO_CONTEXT) {
        GL_LOGE("eglCreateContext 失败 (0x%x)", (unsigned)eglGetError());
        Shutdown();
        initFailed_ = true;
        return false;
    }
    GL_LOGI("EGL %d.%d 上下文就绪", (int)maj, (int)min);
    return true;
}

bool GlRenderer::BuildModeProgram(int mode)
{
    if (mode < 0 || mode >= yandroid::SHADER_COUNT || mode == yandroid::SHADER_SOFTWARE) {
        return false;
    }
    if (progs_[mode] != 0) return true;
    if (progFailed_[mode]) return false;

    const char* vsSrcs[1] = { kVertSrc };
    GLuint vs = CompileShaderSources(GL_VERTEX_SHADER, vsSrcs, 1);

    char header[48];
    std::snprintf(header, sizeof(header), "#define SHADER_MODE %d\n", mode);
    const char* fsSrcs[2] = { header, kFragSrc };
    GLuint fs = CompileShaderSources(GL_FRAGMENT_SHADER, fsSrcs, 2);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        progFailed_[mode] = true;
        return false;
    }

    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512] = { 0 };
        glGetProgramInfoLog(p, (GLsizei)sizeof(log) - 1, nullptr, log);
        GL_LOGE("GLSL 链接失败(mode=%d): %s", mode, log);
        glDeleteProgram(p);
        progFailed_[mode] = true;
        return false;
    }

    progs_[mode] = p;
    aPos_[mode] = glGetAttribLocation(p, "aPos");
    aUv_[mode] = glGetAttribLocation(p, "aUv");
    uTex_[mode] = glGetUniformLocation(p, "uTex");
    uGbPal_[mode] = glGetUniformLocation(p, "uGbPal");
    uLcdColor_[mode] = glGetUniformLocation(p, "uLcdColor");
    uTexSize_[mode] = glGetUniformLocation(p, "uTexSize");
    uDstSize_[mode] = glGetUniformLocation(p, "uDstSize");
    GL_LOGI("特化着色器就绪: mode=%d (%s)", mode, yandroid::ShaderModeName(mode));
    return true;
}

int GlRenderer::ResolveProgram(int mode)
{
    if (mode >= 0 && mode < yandroid::SHADER_COUNT && mode != yandroid::SHADER_SOFTWARE) {
        if (progs_[mode] != 0 || BuildModeProgram(mode)) {
            return mode;
        }
    }
    if (progs_[yandroid::SHADER_NEAREST] != 0 || BuildModeProgram(yandroid::SHADER_NEAREST)) {
        return yandroid::SHADER_NEAREST;
    }
    return -1;
}

bool GlRenderer::InitGl()
{
    if (glInit_) return true;

    for (int r = 0; r < 2; ++r) {
        glGenTextures(2, tex_[r]);
        for (int s = 0; s < 2; ++s) {
            glBindTexture(GL_TEXTURE_2D, tex_[r][s]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            texW_[r][s] = texH_[r][s] = 0;
            texLinear_[r][s] = -1;
        }
    }
    texRing_ = 0;

    if (!BuildModeProgram(yandroid::SHADER_NEAREST)) {
        DestroyGl();
        return false;
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    glInit_ = true;
    GL_LOGI("OpenGL ES 特化多模式渲染管线与 Ping-Pong 纹理池就绪 (%s)",
            (const char*)glGetString(GL_RENDERER));
    return true;
}

void GlRenderer::DestroyGl()
{
    const bool hasCurrent = (dpy_ != EGL_NO_DISPLAY && ctx_ != EGL_NO_CONTEXT &&
                             eglGetCurrentContext() == ctx_);
    for (int r = 0; r < 2; ++r) {
        if (hasCurrent && (tex_[r][0] || tex_[r][1])) {
            glDeleteTextures(2, tex_[r]);
        }
        tex_[r][0] = tex_[r][1] = 0;
        texW_[r][0] = texW_[r][1] = 0;
        texH_[r][0] = texH_[r][1] = 0;
        texLinear_[r][0] = texLinear_[r][1] = -1;
    }
    for (int m = 0; m < yandroid::SHADER_COUNT; ++m) {
        if (hasCurrent && progs_[m]) {
            glDeleteProgram(progs_[m]);
        }
        progs_[m] = 0;
        progFailed_[m] = false;
        aPos_[m] = aUv_[m] = uTex_[m] = uGbPal_[m] = uLcdColor_[m] = uTexSize_[m] = uDstSize_[m] = -1;
    }
    texRing_ = 0;
    glInit_ = false;
}

void GlRenderer::DetachSurface()
{
    if (dpy_ != EGL_NO_DISPLAY) {
        eglMakeCurrent(dpy_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surf_ != EGL_NO_SURFACE) {
            eglDestroySurface(dpy_, surf_);
            surf_ = EGL_NO_SURFACE;
        }
    }
    if (boundWin_) {
        ANativeWindow_release(boundWin_);
        boundWin_ = nullptr;
    }
    surfW_ = surfH_ = 0;
    ready_ = false;
}

void GlRenderer::Shutdown()
{
    if (dpy_ != EGL_NO_DISPLAY && ctx_ != EGL_NO_CONTEXT) {
        if (surf_ != EGL_NO_SURFACE && eglMakeCurrent(dpy_, surf_, surf_, ctx_)) {
            DestroyGl();
        }
    }
    DestroyGl();
    DetachSurface();
    if (dpy_ != EGL_NO_DISPLAY) {
        if (ctx_ != EGL_NO_CONTEXT) {
            eglDestroyContext(dpy_, ctx_);
            ctx_ = EGL_NO_CONTEXT;
        }
        eglTerminate(dpy_);
        dpy_ = EGL_NO_DISPLAY;
    }
    cfg_ = nullptr;
    boundGen_ = 0;
    ready_ = false;
}

bool GlRenderer::SyncSurface(ANativeWindow* acquiredWin, uint64_t gen, int& outW, int& outH)
{
    outW = surfW_;
    outH = surfH_;

    if (!acquiredWin) {
        DetachSurface();
        boundGen_ = gen;
        return false;
    }

    if (ready_ && boundGen_ == gen && surf_ != EGL_NO_SURFACE) {
        // 已有有效 Surface：释放调用方临时 acquire 的多余引用，直接复用
        ANativeWindow_release(acquiredWin);
        EGLint w = 0, h = 0;
        if (eglQuerySurface(dpy_, surf_, EGL_WIDTH, &w) &&
            eglQuerySurface(dpy_, surf_, EGL_HEIGHT, &h) && w > 0 && h > 0) {
            surfW_ = (int)w;
            surfH_ = (int)h;
            outW = surfW_;
            outH = surfH_;
            return true;
        }
        return false;
    }

    // Surface 发生变化（首次创建/旋转/分屏）：先卸载旧 EGLSurface，再接管新句柄
    DetachSurface();
    boundWin_ = acquiredWin;
    boundGen_ = gen;

    if (!EnsureContext()) {
        DetachSurface();
        return false;
    }

    EGLint fmt = 0;
    if (eglGetConfigAttrib(dpy_, cfg_, EGL_NATIVE_VISUAL_ID, &fmt) && fmt != 0) {
        ANativeWindow_setBuffersGeometry(boundWin_, 0, 0, fmt);
    }

    surf_ = eglCreateWindowSurface(dpy_, cfg_, boundWin_, nullptr);
    if (surf_ == EGL_NO_SURFACE) {
        GL_LOGE("eglCreateWindowSurface 失败 (0x%x)", (unsigned)eglGetError());
        DetachSurface();
        return false;
    }
    if (!eglMakeCurrent(dpy_, surf_, surf_, ctx_)) {
        GL_LOGE("eglMakeCurrent 失败 (0x%x)", (unsigned)eglGetError());
        DetachSurface();
        return false;
    }
    // 禁用强制 vsync 阻塞，交由 FramePacer 精确控制 60Hz 与 2x/4x 倍速节拍
    eglSwapInterval(dpy_, 0);

    if (!InitGl()) {
        Shutdown();
        initFailed_ = true;
        return false;
    }

    EGLint w = 0, h = 0;
    eglQuerySurface(dpy_, surf_, EGL_WIDTH, &w);
    eglQuerySurface(dpy_, surf_, EGL_HEIGHT, &h);
    surfW_ = (w > 0) ? (int)w : ANativeWindow_getWidth(boundWin_);
    surfH_ = (h > 0) ? (int)h : ANativeWindow_getHeight(boundWin_);
    if (surfW_ <= 0 || surfH_ <= 0) {
        DetachSurface();
        return false;
    }

    ready_ = true;
    outW = surfW_;
    outH = surfH_;
    GL_LOGI("EGLSurface 已绑定 %dx%d (gen=%llu)", surfW_, surfH_, (unsigned long long)gen);
    return true;
}

void GlRenderer::EnsureTexture(int ring, int idx, const uint16_t* pixels, int w, int h, bool linear)
{
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_[ring][idx]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);

    const int wantLin = linear ? 1 : 0;
    if (texLinear_[ring][idx] != wantLin) {
        const GLint flt = linear ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, flt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flt);
        texLinear_[ring][idx] = wantLin;
    }

    if (texW_[ring][idx] != w || texH_[ring][idx] != h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
        texW_[ring][idx] = w;
        texH_[ring][idx] = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
    }
}

void GlRenderer::DrawQuad(int progIdx, int ring, int idx, const yandroid::ScreenRect& r,
                          int gbPalette, int lcdColorMode)
{
    const yandroid::QuadNdc q = yandroid::ComputeQuadNdc(r, surfW_, surfH_);
    if (!q.valid) return;

    const GLint aPos = aPos_[progIdx];
    const GLint aUv = aUv_[progIdx];
    if (aPos < 0 || aUv < 0) return;

    // 4 顶点三角带：左下 / 右下 / 左上 / 右上（v=1 为图像底边，v=0 为顶边）
    const GLfloat verts[16] = {
        q.x0, q.y0, 0.0f, 1.0f,
        q.x1, q.y0, 1.0f, 1.0f,
        q.x0, q.y1, 0.0f, 0.0f,
        q.x1, q.y1, 1.0f, 0.0f,
    };

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_[ring][idx]);
    if (uTex_[progIdx] >= 0) glUniform1i(uTex_[progIdx], 0);
    if (uGbPal_[progIdx] >= 0) glUniform1i(uGbPal_[progIdx], yandroid::ClampGbPaletteMode(gbPalette));
    if (uLcdColor_[progIdx] >= 0) glUniform1i(uLcdColor_[progIdx], (lcdColorMode == 1 || lcdColorMode == 2) ? lcdColorMode : 0);
    if (uTexSize_[progIdx] >= 0) glUniform2f(uTexSize_[progIdx], (GLfloat)r.srcW, (GLfloat)r.srcH);
    if (uDstSize_[progIdx] >= 0) glUniform2f(uDstSize_[progIdx], (GLfloat)r.w, (GLfloat)r.h);

    glEnableVertexAttribArray((GLuint)aPos);
    glEnableVertexAttribArray((GLuint)aUv);
    glVertexAttribPointer((GLuint)aPos, 2, GL_FLOAT, GL_FALSE, 4 * (GLsizei)sizeof(GLfloat), verts);
    glVertexAttribPointer((GLuint)aUv,  2, GL_FLOAT, GL_FALSE, 4 * (GLsizei)sizeof(GLfloat), verts + 2);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray((GLuint)aPos);
    glDisableVertexAttribArray((GLuint)aUv);
}

bool GlRenderer::Present(const uint16_t* s0, int w0, int h0,
                         const uint16_t* s1, int w1, int h1,
                         const yandroid::LayoutResult& lay,
                         int shaderMode,
                         int gbPalette,
                         int64_t& outUploadUs,
                         int64_t& outDrawUs,
                         int64_t& outSwapUs,
                         int lcdColorMode)
{
    outUploadUs = outDrawUs = outSwapUs = 0;
    if (!IsReady() || surfW_ <= 0 || surfH_ <= 0) return false;

    const int mode = yandroid::ClampShaderMode(shaderMode);
    if (mode == yandroid::SHADER_SOFTWARE) return false;
    const int progIdx = ResolveProgram(mode);
    if (progIdx < 0) return false;

    const bool linear = yandroid::ShaderUsesLinearFilter(progIdx);
    const int ring = texRing_;

    const auto t0 = std::chrono::steady_clock::now();
    if (lay.geom[0].visible && s0 && w0 > 0 && h0 > 0) {
        EnsureTexture(ring, 0, s0, w0, h0, linear);
    }
    if (lay.geom[1].visible && s1 && w1 > 0 && h1 > 0) {
        EnsureTexture(ring, 1, s1, w1, h1, linear);
    }
    const auto t1 = std::chrono::steady_clock::now();

    glViewport(0, 0, surfW_, surfH_);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(progs_[progIdx]);

    if (lay.geom[0].visible && s0 && w0 > 0 && h0 > 0) {
        DrawQuad(progIdx, ring, 0, lay.geom[0], gbPalette, lcdColorMode);
    }
    if (lay.geom[1].visible && s1 && w1 > 0 && h1 > 0) {
        DrawQuad(progIdx, ring, 1, lay.geom[1], gbPalette, lcdColorMode);
    }
    const auto t2 = std::chrono::steady_clock::now();

    const EGLBoolean swapped = eglSwapBuffers(dpy_, surf_);
    texRing_ ^= 1;
    const auto t3 = std::chrono::steady_clock::now();

    outUploadUs = std::chrono::duration_cast<std::chrono::microseconds>(t1 - t0).count();
    outDrawUs   = std::chrono::duration_cast<std::chrono::microseconds>(t2 - t1).count();
    outSwapUs   = std::chrono::duration_cast<std::chrono::microseconds>(t3 - t2).count();

    if (!swapped) {
        const EGLint err = eglGetError();
        GL_LOGE("eglSwapBuffers 失败 (0x%x)", (unsigned)err);
        if (err == EGL_CONTEXT_LOST) Shutdown();
        else DetachSurface();
        return false;
    }
    return true;
}

}  // namespace ygl
