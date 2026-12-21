package ou.zz.hsh;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.DashPathEffect;
import android.graphics.RadialGradient;
import android.graphics.RectF;
import android.graphics.Shader;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.LinearInterpolator;

// R1857: 原生硬件加速矢量启动开屏动画（严格还原 Emulator Intro V2.svg 五阶段动效并约 2.5x 加速至 ~2.35s，点按可瞬跳，零块注释）
final class StartupIntroView extends View {

    private static final float TOTAL_SEC = 2.35f;
    private static final float SPEED_SCALE = 2.45f;

    private static final float[][] NODE_SPARKS = {
            {  40.67f,   0.00f, 3.62f },
            {  21.03f,  12.14f, 3.68f },
            {  20.34f,  35.22f, 3.66f },
            {   0.00f,  24.28f, 3.72f },
            { -20.33f,  35.22f, 3.70f },
            { -21.03f,  12.14f, 3.76f },
            { -40.67f,   0.00f, 3.74f },
            { -21.03f, -12.14f, 3.80f },
            { -20.34f, -35.22f, 3.78f },
            {   0.00f, -24.28f, 3.84f },
            {  20.34f, -35.22f, 3.82f },
            {  21.03f, -12.14f, 3.88f }
    };

    private static final String[] EMBLEM_PATHS = {
            "M 24.2000,-29.5917 L 24.2000,3.0022 L 17.8000,6.6973 L 17.8000,-27.2509 A 14.7156,14.7156 0 0 1 24.2000,-29.5917 Z",
            "M 24.2000,17.5514 L 24.2000,30.0000 A 24.2000,24.2000 0 0 1 -21.0950,41.8592 A 27.3000,27.3000 0 0 0 -14.7917,39.9017 A 17.8000,17.8000 0 0 0 17.8000,30.0000 L 17.8000,21.2465 L 24.2000,17.5514 Z",
            "M -24.2000,29.5917 L -24.2000,-3.0022 L -17.8000,-6.6973 L -17.8000,27.2509 A 14.7156,14.7156 0 0 1 -24.2000,29.5917 Z",
            "M -24.2000,-17.5514 L -24.2000,-30.0000 A 24.2000,24.2000 0 0 1 21.0950,-41.8592 A 27.3000,27.3000 0 0 0 14.7917,-39.9017 A 17.8000,17.8000 0 0 0 -17.8000,-30.0000 L -17.8000,-21.2465 L -24.2000,-17.5514 Z",
            "M 13.5272,35.7537 L -14.7000,19.4567 L -14.7000,12.0666 L 14.7000,29.0407 A 14.7156,14.7156 0 0 1 13.5272,35.7537 Z",
            "M -27.3000,12.1821 L -38.0808,5.9578 A 24.2000,24.2000 0 0 1 -25.7037,-39.1984 A 27.3000,27.3000 0 0 0 -27.1600,-32.7609 A 17.8000,17.8000 0 0 0 -34.8808,0.4153 L -27.3000,4.7920 L -27.3000,12.1821 Z",
            "M -13.5272,-35.7537 L 14.7000,-19.4567 L 14.7000,-12.0666 L -14.7000,-29.0407 A 14.7156,14.7156 0 0 1 -13.5272,-35.7537 Z",
            "M 27.3000,-12.1821 L 38.0808,-5.9578 A 24.2000,24.2000 0 0 1 25.7037,39.1984 A 27.3000,27.3000 0 0 0 27.1600,32.7609 A 17.8000,17.8000 0 0 0 34.8808,-0.4153 L 27.3000,-4.7920 L 27.3000,-12.1821 Z",
            "M -37.7272,-6.1619 L -9.5000,-22.4589 L -3.1000,-18.7639 L -32.5000,-1.7898 A 14.7156,14.7156 0 0 1 -37.7272,-6.1619 Z",
            "M 3.1000,-29.7335 L 13.8808,-35.9578 A 24.2000,24.2000 0 0 1 46.7987,-2.6608 A 27.3000,27.3000 0 0 0 41.9518,-7.1408 A 17.8000,17.8000 0 0 0 17.0808,-30.4153 L 9.5000,-26.0385 L 3.1000,-29.7335 Z",
            "M 37.7272,6.1619 L 9.5000,22.4589 L 3.1000,18.7639 L 32.5000,1.7898 A 14.7156,14.7156 0 0 1 37.7272,6.1619 Z",
            "M -3.1000,29.7335 L -13.8808,35.9578 A 24.2000,24.2000 0 0 1 -46.7987,2.6608 A 27.3000,27.3000 0 0 0 -41.9518,7.1408 A 17.8000,17.8000 0 0 0 -17.0808,30.4153 L -9.5000,26.0385 L -3.1000,29.7335 Z"
    };

    private final Path emblemPath;
    private final Path stadiumPath;
    private final Paint bgPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint gridPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint guidePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint guideDashPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint wirePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint glowPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint auraPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint sheenPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF topArcRect = new RectF(-21f, -51f, 21f, -9f);
    private final RectF botArcRect = new RectF(-21f, 9f, 21f, 51f);
    private final RectF compassRect = new RectF(-55f, -55f, 55f, 55f);

    private int cachedW = 0;
    private int cachedH = 0;
    private float elapsedSec = 0f;
    private boolean finished = false;
    private ValueAnimator animator = null;
    private Runnable onFinished = null;

    StartupIntroView(Context ctx, Runnable onFinished) {
        super(ctx);
        this.onFinished = onFinished;
        setClickable(true);
        setFocusable(true);
        emblemPath = buildEmblemPath();
        stadiumPath = buildStadiumPath();

        gridPaint.setStyle(Paint.Style.STROKE);
        gridPaint.setColor(0xFF168B7B);

        guidePaint.setStyle(Paint.Style.FILL);
        guidePaint.setColor(0xFF7CFFEE);

        guideDashPaint.setStyle(Paint.Style.STROKE);
        guideDashPaint.setColor(0xFF24DFC4);
        guideDashPaint.setStrokeWidth(0.65f);
        guideDashPaint.setPathEffect(new DashPathEffect(new float[] { 2.5f, 2.5f }, 0f));

        wirePaint.setStyle(Paint.Style.STROKE);
        wirePaint.setStrokeCap(Paint.Cap.ROUND);
        wirePaint.setStrokeJoin(Paint.Join.ROUND);
        wirePaint.setShader(new LinearGradient(-45f, -45f, 45f, 45f,
                new int[] { 0xFF7CFFEE, 0xFF24DFC4, 0xFF168B7B },
                new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));

        glowPaint.setStyle(Paint.Style.STROKE);
        glowPaint.setStrokeCap(Paint.Cap.ROUND);
        glowPaint.setStrokeJoin(Paint.Join.ROUND);
        glowPaint.setColor(0xFF24DFC4);

        fillPaint.setStyle(Paint.Style.FILL);

        auraPaint.setStyle(Paint.Style.FILL);
        auraPaint.setShader(new RadialGradient(0f, 0f, 76f,
                new int[] { 0x5722DFC4, 0x1F168B7B, 0x00168B7B },
                new float[] { 0f, 0.5f, 1f }, Shader.TileMode.CLAMP));

        sheenPaint.setStyle(Paint.Style.FILL);
        sheenPaint.setShader(new LinearGradient(-120f, -120f, 120f, 120f,
                new int[] { 0x00FFFFFF, 0x00A8FFF3, 0xD9E8FFFC, 0x00A8FFF3, 0x00FFFFFF },
                new float[] { 0f, 0.42f, 0.50f, 0.58f, 1f }, Shader.TileMode.CLAMP));
    }

    // 复用高精度矢量徽章路径（也供游戏大厅左上角 Brand 图标复用）
    static Path buildEmblemPath() {
        Path p = new Path();
        p.setFillType(Path.FillType.WINDING);
        for (int i = 0; i < EMBLEM_PATHS.length; i++) {
            appendSvgPath(p, EMBLEM_PATHS[i]);
        }
        return p;
    }

    // 生成一个用于大厅标题栏或设置页的矢量新 Logo 徽标视图
    static View createBrandBadgeView(Context ctx, final int bgColor, final int fgColor, final float cornerPx) {
        final Path logoPath = buildEmblemPath();
        return new View(ctx) {
            private final Paint pBg = new Paint(Paint.ANTI_ALIAS_FLAG);
            private final Paint pFg = new Paint(Paint.ANTI_ALIAS_FLAG);
            private final RectF rf = new RectF();
            @Override protected void onDraw(Canvas c) {
                int w = getWidth();
                int h = getHeight();
                if (w <= 0 || h <= 0) return;
                pBg.setColor(bgColor);
                pBg.setStyle(Paint.Style.FILL);
                rf.set(0f, 0f, w, h);
                c.drawRoundRect(rf, cornerPx, cornerPx, pBg);
                c.save();
                c.translate(w * 0.5f, h * 0.5f);
                float sc = Math.min(w, h) * 0.78f / 110f;
                c.scale(sc, sc);
                pFg.setColor(fgColor);
                pFg.setStyle(Paint.Style.FILL);
                c.drawPath(logoPath, pFg);
                c.restore();
            }
        };
    }

    private static Path buildStadiumPath() {
        Path p = new Path();
        p.moveTo(21f, -30f);
        p.lineTo(21f, 30f);
        p.arcTo(new RectF(-21f, 9f, 21f, 51f), 0f, 180f, false);
        p.lineTo(-21f, -30f);
        p.arcTo(new RectF(-21f, -51f, 21f, -9f), 180f, 180f, false);
        p.close();
        return p;
    }

    private static void appendSvgPath(Path dst, String d) {
        String[] parts = d.trim().split("\\s+");
        int i = 0;
        float cx = 0f, cy = 0f;
        while (i < parts.length) {
            String tok = parts[i++];
            if ("M".equals(tok)) {
                String[] xy = parts[i++].split(",");
                cx = Float.parseFloat(xy[0]);
                cy = Float.parseFloat(xy[1]);
                dst.moveTo(cx, cy);
            } else if ("L".equals(tok)) {
                String[] xy = parts[i++].split(",");
                cx = Float.parseFloat(xy[0]);
                cy = Float.parseFloat(xy[1]);
                dst.lineTo(cx, cy);
            } else if ("A".equals(tok)) {
                String[] rxy = parts[i++].split(",");
                float rx = Float.parseFloat(rxy[0]);
                float ry = Float.parseFloat(rxy[1]);
                float rot = Float.parseFloat(parts[i++]);
                int la = Integer.parseInt(parts[i++]);
                int sw = Integer.parseInt(parts[i++]);
                String[] exy = parts[i++].split(",");
                float ex = Float.parseFloat(exy[0]);
                float ey = Float.parseFloat(exy[1]);
                appendSvgArc(dst, cx, cy, rx, ry, rot, la != 0, sw != 0, ex, ey);
                cx = ex;
                cy = ey;
            } else if ("Z".equals(tok)) {
                dst.close();
            }
        }
    }

    private static void appendSvgArc(Path dst, double x1, double y1, double rx, double ry,
                                     double phiDeg, boolean largeArc, boolean sweep,
                                     double x2, double y2) {
        if (Math.abs(x1 - x2) < 1e-6 && Math.abs(y1 - y2) < 1e-6) return;
        rx = Math.abs(rx);
        ry = Math.abs(ry);
        double phi = Math.toRadians(phiDeg % 360.0);
        double cp = Math.cos(phi);
        double sp = Math.sin(phi);
        double dx2 = (x1 - x2) * 0.5;
        double dy2 = (y1 - y2) * 0.5;
        double x1p = cp * dx2 + sp * dy2;
        double y1p = -sp * dx2 + cp * dy2;
        double rx2 = rx * rx;
        double ry2 = ry * ry;
        double x1p2 = x1p * x1p;
        double y1p2 = y1p * y1p;
        double lam = x1p2 / rx2 + y1p2 / ry2;
        if (lam > 1.0) {
            double s = Math.sqrt(lam);
            rx *= s;
            ry *= s;
            rx2 = rx * rx;
            ry2 = ry * ry;
        }
        double num = Math.max(0.0, rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2);
        double den = rx2 * y1p2 + ry2 * x1p2;
        double coef = den > 1e-12 ? Math.sqrt(num / den) : 0.0;
        if (largeArc == sweep) coef = -coef;
        double cxp = coef * (rx * y1p / ry);
        double cyp = coef * (-ry * x1p / rx);
        double cx = cp * cxp - sp * cyp + (x1 + x2) * 0.5;
        double cy = sp * cxp + cp * cyp + (y1 + y2) * 0.5;

        double ux = (x1p - cxp) / rx;
        double uy = (y1p - cyp) / ry;
        double vx = (-x1p - cxp) / rx;
        double vy = (-y1p - cyp) / ry;
        double t1 = vecAngle(1.0, 0.0, ux, uy);
        double dt = vecAngle(ux, uy, vx, vy);
        if (!sweep && dt > 0.0) dt -= 2.0 * Math.PI;
        else if (sweep && dt < 0.0) dt += 2.0 * Math.PI;

        final int segs = 22;
        for (int k = 1; k <= segs; k++) {
            double a = t1 + dt * (k / (double) segs);
            double ca = Math.cos(a);
            double sa = Math.sin(a);
            double px = cp * (rx * ca) - sp * (ry * sa) + cx;
            double py = sp * (rx * ca) + cp * (ry * sa) + cy;
            dst.lineTo((float) px, (float) py);
        }
    }

    private static double vecAngle(double ux, double uy, double vx, double vy) {
        double dot = ux * vx + uy * vy;
        double nrm = Math.hypot(ux, uy) * Math.hypot(vx, vy);
        double c = Math.max(-1.0, Math.min(1.0, nrm > 1e-12 ? dot / nrm : 1.0));
        double a = Math.acos(c);
        return (ux * vy - uy * vx) < 0.0 ? -a : a;
    }

    void start() {
        stop();
        elapsedSec = 0f;
        finished = false;
        setAlpha(1f);
        animator = ValueAnimator.ofFloat(0f, TOTAL_SEC);
        animator.setDuration((long) (TOTAL_SEC * 1000f));
        animator.setInterpolator(new LinearInterpolator());
        animator.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override public void onAnimationUpdate(ValueAnimator va) {
                elapsedSec = (Float) va.getAnimatedValue();
                if (elapsedSec > TOTAL_SEC - 0.28f) {
                    float f = (TOTAL_SEC - elapsedSec) / 0.28f;
                    setAlpha(clamp01(f));
                }
                invalidate();
            }
        });
        animator.addListener(new AnimatorListenerAdapter() {
            @Override public void onAnimationEnd(Animator a) {
                finishNow();
            }
        });
        animator.start();
    }

    void stop() {
        if (animator != null) {
            animator.cancel();
            animator = null;
        }
    }

    private void finishNow() {
        if (finished) return;
        finished = true;
        stop();
        ViewGroup p = (getParent() instanceof ViewGroup) ? (ViewGroup) getParent() : null;
        if (p != null) p.removeView(this);
        Runnable cb = onFinished;
        onFinished = null;
        if (cb != null) cb.run();
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (e.getActionMasked() == MotionEvent.ACTION_DOWN) {
            stop();
            animate().alpha(0f).setDuration(120L).withEndAction(new Runnable() {
                @Override public void run() {
                    finishNow();
                }
            }).start();
            return true;
        }
        return true;
    }

    private static float clamp01(float v) {
        return v < 0f ? 0f : (v > 1f ? 1f : v);
    }

    private static float seg(float t, float a, float b) {
        if (b <= a) return t >= a ? 1f : 0f;
        return clamp01((t - a) / (b - a));
    }

    private static float easeOutCubic(float u) {
        float k = 1f - clamp01(u);
        return 1f - k * k * k;
    }

    private static float easeInOutCubic(float u) {
        u = clamp01(u);
        return u < 0.5f ? 4f * u * u * u : 1f - (float) Math.pow(-2f * u + 2f, 3) * 0.5f;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        final int w = getWidth();
        final int h = getHeight();
        if (w <= 0 || h <= 0) return;

        if (w != cachedW || h != cachedH) {
            cachedW = w;
            cachedH = h;
            float r = Math.max(w, h) * 0.65f;
            bgPaint.setShader(new RadialGradient(w * 0.5f, h * 0.5f, r,
                    new int[] { 0xFF0E2028, 0xFF081117, 0xFF05090D },
                    new float[] { 0f, 0.55f, 1f }, Shader.TileMode.CLAMP));
        }

        final float st = elapsedSec * SPEED_SCALE;
        canvas.drawRect(0f, 0f, w, h, bgPaint);

        // 1) 背景蓝图细网格
        float gridAlpha;
        if (st < 0.60f) gridAlpha = 0.11f * seg(st, 0f, 0.60f);
        else if (st < 4.30f) gridAlpha = 0.11f - 0.02f * seg(st, 0.60f, 4.30f);
        else gridAlpha = 0.09f - 0.06f * seg(st, 4.30f, 5.40f);
        if (gridAlpha > 0.005f) {
            gridPaint.setAlpha((int) (gridAlpha * 255f));
            gridPaint.setStrokeWidth(Math.max(1f, Math.min(w, h) * 0.0014f));
            float step = Math.max(28f, Math.min(w, h) / 12.5f);
            for (float gx = step; gx < w; gx += step) canvas.drawLine(gx, 0f, gx, h, gridPaint);
            for (float gy = step; gy < h; gy += step) canvas.drawLine(0f, gy, w, gy, gridPaint);
        }

        final float scale = Math.min(w, h) * 0.39f / 55f;
        canvas.save();
        canvas.translate(w * 0.5f, h * 0.5f);
        canvas.scale(scale, scale);

        // 2) 环境青色光晕与扩散光环
        if (st >= 3.70f) {
            float auraA = seg(st, 3.70f, 4.55f);
            auraPaint.setAlpha((int) (auraA * 255f));
            canvas.drawCircle(0f, 0f, 76f, auraPaint);
        }
        if (st >= 3.90f && st <= 5.10f) {
            float hu = easeOutCubic(seg(st, 3.90f, 5.00f));
            float ha = hu < 0.25f ? (hu / 0.25f) * 0.5f : (1f - (hu - 0.25f) / 0.75f) * 0.5f;
            glowPaint.setColor(0xFF2CF0D4);
            glowPaint.setStrokeWidth(0.95f);
            glowPaint.setAlpha((int) (clamp01(ha) * 255f));
            canvas.drawCircle(0f, 0f, 55f * (0.75f + 0.80f * hu), glowPaint);
        }

        // 3) 蓝图辅助线与圆规外环
        if (st >= 0.85f && st <= 4.45f) {
            float bu = seg(st, 0.85f, 4.45f);
            float ba = bu < 0.18f ? (bu / 0.18f) * 0.42f
                    : (bu < 0.72f ? 0.42f - 0.10f * ((bu - 0.18f) / 0.54f)
                    : 0.32f * (1f - (bu - 0.72f) / 0.28f));
            int aInt = (int) (clamp01(ba) * 255f);
            guideDashPaint.setAlpha(aInt);
            canvas.drawLine(0f, -58f, 0f, 58f, guideDashPaint);
            canvas.drawLine(-26f, 0f, 26f, 0f, guideDashPaint);
            canvas.drawCircle(0f, -30f, 21f, guideDashPaint);
            canvas.drawCircle(0f, 30f, 21f, guideDashPaint);
            guidePaint.setAlpha(aInt);
            canvas.drawCircle(0f, -30f, 1.4f, guidePaint);
            canvas.drawCircle(0f, 30f, 1.4f, guidePaint);
        }
        if (st >= 2.45f && st <= 4.65f) {
            float cu = easeOutCubic(seg(st, 2.45f, 3.90f));
            float ca = st < 2.90f ? seg(st, 2.45f, 2.90f) * 0.38f
                    : (st < 3.90f ? 0.38f - 0.10f * seg(st, 2.90f, 3.90f)
                    : 0.28f * (1f - seg(st, 3.90f, 4.65f)));
            guideDashPaint.setAlpha((int) (clamp01(ca) * 255f));
            canvas.drawArc(compassRect, -90f, 360f * cu, false, guideDashPaint);
        }

        // 4) 阶段一：中心能量竖线 + 原点闪光
        if (st >= 0.05f && st <= 1.20f) {
            float gu = easeOutCubic(seg(st, 0.10f, 0.86f));
            float ga = st < 0.22f ? seg(st, 0.10f, 0.22f)
                    : (st < 1.00f ? 1f : 1f - seg(st, 1.00f, 1.15f));
            float halfLen = 30f * gu;
            if (halfLen > 0.2f && ga > 0.01f) {
                glowPaint.setColor(0xFF7CFFEE);
                glowPaint.setStrokeWidth(6.2f);
                glowPaint.setAlpha((int) (ga * 75f));
                canvas.drawLine(0f, -halfLen, 0f, halfLen, glowPaint);
                glowPaint.setStrokeWidth(2.6f);
                glowPaint.setAlpha((int) (ga * 255f));
                canvas.drawLine(0f, -halfLen, 0f, halfLen, glowPaint);
            }
            float su = seg(st, 0.05f, 1.00f);
            float sa = su < 0.20f ? (su / 0.20f) : (1f - (su - 0.20f) / 0.80f);
            float sr = su < 0.20f ? (0.6f + 3.8f * (su / 0.20f)) : (4.4f - 4.0f * ((su - 0.20f) / 0.80f));
            if (sa > 0.01f) {
                fillPaint.setColor(0xFFE8FFFC);
                fillPaint.setAlpha((int) (clamp01(sa) * 255f));
                canvas.drawCircle(0f, 0f, sr, fillPaint);
            }
        }

        // 5) 阶段二/三：双轨平移分裂 + 上下半圆弧闭合
        if (st >= 0.95f && st <= 2.78f) {
            float dx = 21f * easeOutCubic(seg(st, 0.95f, 1.73f));
            float wa = st > 2.52f ? (1f - seg(st, 2.52f, 2.77f)) : 1f;
            int wInt = (int) (clamp01(wa) * 255f);
            glowPaint.setColor(0xFF24DFC4);
            glowPaint.setStrokeWidth(5.8f);
            glowPaint.setAlpha((int) (clamp01(wa) * 70f));
            canvas.drawLine(-dx, -30f, -dx, 30f, glowPaint);
            canvas.drawLine(dx, -30f, dx, 30f, glowPaint);
            wirePaint.setStrokeWidth(2.6f);
            wirePaint.setAlpha(wInt);
            canvas.drawLine(-dx, -30f, -dx, 30f, wirePaint);
            canvas.drawLine(dx, -30f, dx, 30f, wirePaint);

            if (st >= 1.72f) {
                float au = easeInOutCubic(seg(st, 1.72f, 2.50f));
                float sweep = 180f * au;
                glowPaint.setAlpha((int) (clamp01(wa) * 70f));
                canvas.drawArc(topArcRect, 180f, sweep, false, glowPaint);
                canvas.drawArc(botArcRect, 0f, sweep, false, glowPaint);
                wirePaint.setAlpha(wInt);
                canvas.drawArc(topArcRect, 180f, sweep, false, wirePaint);
                canvas.drawArc(botArcRect, 0f, sweep, false, wirePaint);
            }
        }

        // 6) 阶段四：三胶囊 ±60° 扇形展开 + 12 交点脉冲闪光
        if (st >= 2.50f && st <= 4.46f) {
            float fan = easeOutCubic(seg(st, 2.58f, 3.63f));
            float ang = 60f * fan;
            float morph = seg(st, 3.80f, 4.45f);
            float sa = morph <= 0f ? 1f : (morph < 0.45f ? 1f - 0.15f * (morph / 0.45f)
                    : 0.85f * (1f - (morph - 0.45f) / 0.55f));
            float sw = 2.6f + 3.8f * morph;
            float[] rots = { 0f, ang, -ang };
            for (int k = 0; k < 3; k++) {
                float appear = (k == 0) ? seg(st, 2.50f, 2.60f) : seg(st, 2.55f, 2.73f);
                float a = clamp01(sa * appear);
                if (a <= 0.01f) continue;
                canvas.save();
                canvas.rotate(rots[k]);
                glowPaint.setColor(0xFF24DFC4);
                glowPaint.setStrokeWidth(sw + 3.4f);
                glowPaint.setAlpha((int) (a * 62f));
                canvas.drawPath(stadiumPath, glowPaint);
                wirePaint.setStrokeWidth(sw);
                wirePaint.setAlpha((int) (a * 255f));
                canvas.drawPath(stadiumPath, wirePaint);
                canvas.restore();
            }
        }
        for (int i = 0; i < NODE_SPARKS.length; i++) {
            float ns = NODE_SPARKS[i][2];
            if (st >= ns && st <= ns + 0.55f) {
                float nu = (st - ns) / 0.55f;
                float na = nu < 0.35f ? (nu / 0.35f) : (1f - (nu - 0.35f) / 0.65f);
                float nr = nu < 0.35f ? (0.4f + 2.1f * (nu / 0.35f)) : (2.5f - 2.3f * ((nu - 0.35f) / 0.65f));
                fillPaint.setColor(0xFFA6FFF2);
                fillPaint.setAlpha((int) (clamp01(na) * 255f));
                canvas.drawCircle(NODE_SPARKS[i][0], NODE_SPARKS[i][1], nr, fillPaint);
            }
        }

        // 7) 阶段五：精确 12 路径青绿实体徽章 + 柔光 + 裁切金属高光斜扫
        if (st >= 3.85f) {
            float eu = easeOutCubic(seg(st, 3.85f, 4.53f));
            float sc = 0.992f + 0.008f * eu;
            canvas.save();
            canvas.scale(sc, sc);

            // 外层青色柔光（两层轻量半透描边模拟 feGaussianBlur，保持 100% GPU 硬件加速）
            glowPaint.setColor(0xFF1FC7AD);
            glowPaint.setStrokeWidth(4.2f);
            glowPaint.setAlpha((int) (eu * 58f));
            canvas.drawPath(emblemPath, glowPaint);

            fillPaint.setColor(0xFF168B7B);
            fillPaint.setAlpha((int) (eu * 255f));
            canvas.drawPath(emblemPath, fillPaint);

            if (st >= 4.08f && st <= 5.10f) {
                float shU = easeInOutCubic(seg(st, 4.08f, 5.03f));
                float shift = -150f + 300f * shU;
                canvas.save();
                canvas.clipPath(emblemPath);
                canvas.translate(shift, shift);
                sheenPaint.setAlpha((int) (eu * 235f));
                canvas.drawRect(-120f, -120f, 120f, 120f, sheenPaint);
                canvas.restore();
            }
            canvas.restore();
        }

        canvas.restore();
    }
}
