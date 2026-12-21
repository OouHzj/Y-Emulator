// ============================================================================
// android_src/jni/gl_renderer.cpp —— R1805: Android OpenGL ES 2.0/3.0 原生 GPU 渲染实现
// ============================================================================
#include "gl_renderer.h"

#include <android/log.h>
#include <chrono>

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

// 统一纯平直角 GLSL ES 2.0 片元着色器（单 Program 零卡顿热切换，100% 严禁桶形曲率）
//   0 = 锐利像素 (Nearest)
//   1 = 锐化双线性 (Sharp-Bilinear)
//   2 = 平铺扫描线 (Flat Scanlines)
//   3 = 掌机 LCD 点阵栅格
//   4 = 鲜艳色彩增强
//   6 = xBRZ-lite 像素边缘平滑（纯平直角）
//   7 = GBA 硬件色彩还原校正（对标 mGBA/higan LCD 色彩空间，消除 OLED 刺眼过饱和）
//   uGbPal: 0=关 1=DMG 经典绿屏 2=Pocket 经典灰 3=复古琥珀 4=清透冰蓝（可与任意着色器叠加）
constexpr const char* kFragSrc = R"(
precision mediump float;
uniform sampler2D uTex;
uniform int uMode;
uniform int uGbPal;
uniform vec2 uTexSize;
uniform vec2 uDstSize;
varying vec2 vUv;

vec2 sharpUv(vec2 uv) {
    vec2 texel = uv * uTexSize;
    vec2 texelFloor = floor(texel);
    vec2 s = max(floor(uDstSize / max(uTexSize, vec2(1.0))), vec2(1.0));
    vec2 regionRange = 0.5 - 0.5 / s;
    vec2 distFromCenter = fract(texel) - 0.5;
    vec2 f = (distFromCenter - clamp(distFromCenter, -regionRange, regionRange)) * s + 0.5;
    return (texelFloor + f) / uTexSize;
}

float colDist(vec3 a, vec3 b) {
    vec3 d = abs(a - b);
    return d.r * 0.299 + d.g * 0.587 + d.b * 0.114;
}

vec3 xbrzLite(vec2 uv) {
    vec2 px = 1.0 / max(uTexSize, vec2(1.0));
    vec2 f = fract(uv * uTexSize);
    vec2 base = (floor(uv * uTexSize) + 0.5) * px;
    vec3 e = texture2D(uTex, base).rgb;
    vec3 n = texture2D(uTex, base + vec2(0.0, -px.y)).rgb;
    vec3 s = texture2D(uTex, base + vec2(0.0,  px.y)).rgb;
    vec3 w = texture2D(uTex, base + vec2(-px.x, 0.0)).rgb;
    vec3 ea = texture2D(uTex, base + vec2( px.x, 0.0)).rgb;
    vec3 outc = e;
    const float thr = 0.08;
    // 依据邻域连通边缘平滑四角斜阶（经典 xBR/Scale2x 混合，零几何变形）
    if (colDist(n, w) < thr && colDist(n, ea) > thr && colDist(w, s) > thr) {
        float k = clamp(1.0 - (f.x + f.y) * 1.35, 0.0, 0.75);
        outc = mix(outc, 0.5 * (n + w), k);
    }
    if (colDist(n, ea) < thr && colDist(n, w) > thr && colDist(ea, s) > thr) {
        float k = clamp(1.0 - ((1.0 - f.x) + f.y) * 1.35, 0.0, 0.75);
        outc = mix(outc, 0.5 * (n + ea), k);
    }
    if (colDist(s, w) < thr && colDist(s, ea) > thr && colDist(w, n) > thr) {
        float k = clamp(1.0 - (f.x + (1.0 - f.y)) * 1.35, 0.0, 0.75);
        outc = mix(outc, 0.5 * (s + w), k);
    }
    if (colDist(s, ea) < thr && colDist(s, w) > thr && colDist(ea, n) > thr) {
        float k = clamp(1.0 - ((1.0 - f.x) + (1.0 - f.y)) * 1.35, 0.0, 0.75);
        outc = mix(outc, 0.5 * (s + ea), k);
    }
    return outc;
}

vec3 gbaColorCorrect(vec3 c) {
    // 对标 mGBA/higan AGB-001 LCD 色彩矩阵：先做高 gamma 还原，再做色域混合与 2.2 展示校正
    vec3 lin = pow(clamp(c, 0.0, 1.0), vec3(3.2));
    vec3 m = vec3(
        lin.r * 0.84 + lin.g * 0.14 + lin.b * 0.02,
        lin.r * 0.06 + lin.g * 0.76 + lin.b * 0.18,
        lin.r * 0.04 + lin.g * 0.16 + lin.b * 0.80
    );
    return pow(clamp(m, 0.0, 1.0), vec3(1.0 / 2.2));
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
    vec3 col;
    if (uMode == 0) {
        col = texture2D(uTex, vUv).rgb;
    } else if (uMode == 1) {
        col = texture2D(uTex, sharpUv(vUv)).rgb;
    } else if (uMode == 2) {
        vec3 c = texture2D(uTex, sharpUv(vUv)).rgb;
        float scan = 0.86 + 0.14 * cos(vUv.y * uTexSize.y * 6.2831853);
        col = clamp(c * scan, 0.0, 1.0);
    } else if (uMode == 3) {
        vec3 c = texture2D(uTex, vUv).rgb;
        vec2 sub = fract(vUv * uTexSize);
        float gx = smoothstep(0.0, 0.10, sub.x) * smoothstep(0.0, 0.10, 1.0 - sub.x);
        float gy = smoothstep(0.0, 0.10, sub.y) * smoothstep(0.0, 0.10, 1.0 - sub.y);
        float grid = 0.86 + 0.14 * gx * gy;
        vec3 warm = vec3(c.r * 1.02, c.g * 1.01, c.b * 0.97);
        col = clamp(warm * grid, 0.0, 1.0);
    } else if (uMode == 6) {
        col = xbrzLite(vUv);
    } else if (uMode == 7) {
        col = gbaColorCorrect(texture2D(uTex, sharpUv(vUv)).rgb);
    } else {
        vec3 c = texture2D(uTex, sharpUv(vUv)).rgb;
        float lum = dot(c, vec3(0.299, 0.587, 0.114));
        vec3 sat = mix(vec3(lum), c, 1.18);
        col = pow(clamp(sat, 0.0, 1.0), vec3(0.94));
    }
    col = applyGbPalette(col, uGbPal);
    gl_FragColor = vec4(col, 1.0);
}
)";

GLuint CompileShader(GLenum type, const char* src)
{
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, nullptr);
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

bool GlRenderer::BuildProgram()
{
    if (prog_ != 0) return true;
    GLuint vs = CompileShader(GL_VERTEX_SHADER, kVertSrc);
    GLuint fs = CompileShader(GL_FRAGMENT_SHADER, kFragSrc);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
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
        GL_LOGE("GLSL 链接失败: %s", log);
        glDeleteProgram(p);
        return false;
    }
    prog_ = p;
    aPos_ = glGetAttribLocation(prog_, "aPos");
    aUv_ = glGetAttribLocation(prog_, "aUv");
    uTex_ = glGetUniformLocation(prog_, "uTex");
    uMode_ = glGetUniformLocation(prog_, "uMode");
    uGbPal_ = glGetUniformLocation(prog_, "uGbPal");
    uTexSize_ = glGetUniformLocation(prog_, "uTexSize");
    uDstSize_ = glGetUniformLocation(prog_, "uDstSize");

    glGenTextures(2, tex_);
    for (int i = 0; i < 2; ++i) {
        glBindTexture(GL_TEXTURE_2D, tex_[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        texW_[i] = texH_[i] = 0;
        texLinear_[i] = -1;
    }
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE);
    GL_LOGI("OpenGL ES 5 模式着色器程序就绪 (%s)", (const char*)glGetString(GL_RENDERER));
    return true;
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
            if (tex_[0] || tex_[1]) {
                glDeleteTextures(2, tex_);
                tex_[0] = tex_[1] = 0;
            }
            if (prog_) {
                glDeleteProgram(prog_);
                prog_ = 0;
            }
        }
    }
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
    prog_ = 0;
    tex_[0] = tex_[1] = 0;
    texW_[0] = texW_[1] = texH_[0] = texH_[1] = 0;
    texLinear_[0] = texLinear_[1] = -1;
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

    if (!BuildProgram()) {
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

void GlRenderer::EnsureTexture(int idx, const uint16_t* pixels, int w, int h, bool linear)
{
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_[idx]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);

    const int wantLin = linear ? 1 : 0;
    if (texLinear_[idx] != wantLin) {
        const GLint flt = linear ? GL_LINEAR : GL_NEAREST;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, flt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flt);
        texLinear_[idx] = wantLin;
    }

    if (texW_[idx] != w || texH_[idx] != h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, w, h, 0, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
        texW_[idx] = w;
        texH_[idx] = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, pixels);
    }
}

void GlRenderer::DrawQuad(int idx, const yandroid::ScreenRect& r, int shaderMode, int gbPalette)
{
    const yandroid::QuadNdc q = yandroid::ComputeQuadNdc(r, surfW_, surfH_);
    if (!q.valid) return;

    // 4 顶点三角带：左下 / 右下 / 左上 / 右上（v=1 为图像底边，v=0 为顶边）
    const GLfloat verts[16] = {
        q.x0, q.y0, 0.0f, 1.0f,
        q.x1, q.y0, 1.0f, 1.0f,
        q.x0, q.y1, 0.0f, 0.0f,
        q.x1, q.y1, 1.0f, 0.0f,
    };

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex_[idx]);
    glUniform1i(uTex_, 0);
    glUniform1i(uMode_, shaderMode);
    if (uGbPal_ >= 0) glUniform1i(uGbPal_, yandroid::ClampGbPaletteMode(gbPalette));
    glUniform2f(uTexSize_, (GLfloat)r.srcW, (GLfloat)r.srcH);
    glUniform2f(uDstSize_, (GLfloat)r.w, (GLfloat)r.h);

    glEnableVertexAttribArray((GLuint)aPos_);
    glEnableVertexAttribArray((GLuint)aUv_);
    glVertexAttribPointer((GLuint)aPos_, 2, GL_FLOAT, GL_FALSE, 4 * (GLsizei)sizeof(GLfloat), verts);
    glVertexAttribPointer((GLuint)aUv_,  2, GL_FLOAT, GL_FALSE, 4 * (GLsizei)sizeof(GLfloat), verts + 2);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray((GLuint)aPos_);
    glDisableVertexAttribArray((GLuint)aUv_);
}

bool GlRenderer::Present(const uint16_t* s0, int w0, int h0,
                         const uint16_t* s1, int w1, int h1,
                         const yandroid::LayoutResult& lay,
                         int shaderMode,
                         int gbPalette,
                         int64_t& outUploadUs,
                         int64_t& outDrawUs,
                         int64_t& outSwapUs)
{
    outUploadUs = outDrawUs = outSwapUs = 0;
    if (!IsReady() || surfW_ <= 0 || surfH_ <= 0) return false;

    const int mode = yandroid::ClampShaderMode(shaderMode);
    if (mode == yandroid::SHADER_SOFTWARE) return false;
    const bool linear = yandroid::ShaderUsesLinearFilter(mode);

    const auto t0 = std::chrono::steady_clock::now();
    if (lay.geom[0].visible && s0 && w0 > 0 && h0 > 0) {
        EnsureTexture(0, s0, w0, h0, linear);
    }
    if (lay.geom[1].visible && s1 && w1 > 0 && h1 > 0) {
        EnsureTexture(1, s1, w1, h1, linear);
    }
    const auto t1 = std::chrono::steady_clock::now();

    glViewport(0, 0, surfW_, surfH_);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog_);

    if (lay.geom[0].visible && s0 && w0 > 0 && h0 > 0) {
        DrawQuad(0, lay.geom[0], mode, gbPalette);
    }
    if (lay.geom[1].visible && s1 && w1 > 0 && h1 > 0) {
        DrawQuad(1, lay.geom[1], mode, gbPalette);
    }
    const auto t2 = std::chrono::steady_clock::now();

    const EGLBoolean swapped = eglSwapBuffers(dpy_, surf_);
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
