package ou.zz.hsh;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;

import java.util.Locale;

// R1825: 从遗留 YActivity.java::PadView 抽离的虚拟手柄几何排布与画布绘制引擎（零块注释）
final class PadCanvasRenderer {
    private PadCanvasRenderer() {}

    static final class Geometry {
        float dpadCx, dpadCy, dpadR;
        float ax, ay, bx, by, xx, xy, yx, yy, btnR;
        final float[] keyBaseW = new float[9];
        final float[] keyBaseH = new float[9];
    }

    static void computeDefaultGeometry(int w, int h, float sizeK,
                                       LayoutEditorHelper.PadExtData ext,
                                       Geometry g,
                                       RectF lRect, RectF rRect,
                                       RectF selectRect, RectF startRect) {
        computeDefaultGeometry(w, h, sizeK, 0f, ext, g, lRect, rRect, selectRect, startRect);
    }

    // R1849: 平板 / 展开态折叠屏（短边 >= 600dp）自动限制按键最大物理半径并收窄握持带释放中央画面；
    //        普通手机（< 600dp）严格维持 100% 原公式与 NDS 默认键位零改动。
    static void computeDefaultGeometry(int w, int h, float sizeK, float density,
                                       LayoutEditorHelper.PadExtData ext,
                                       Geometry g,
                                       RectF lRect, RectF rRect,
                                       RectF selectRect, RectF startRect) {
        final boolean isLandscape = (w > h);
        final float minDim = Math.min(w, h);
        final boolean isLarge = (density > 0.5f) && ((minDim / density) >= 600f);
        final float ar = (h > 0) ? ((float) w / (float) h) : 1f;
        final boolean isSquareFold = isLarge && (ar >= 0.80f && ar <= 1.35f);
        final float dpadCap = isLarge ? (76f * density * sizeK) : Float.MAX_VALUE;
        final float btnCap = isLarge ? (33f * density * sizeK) : Float.MAX_VALUE;
        final float bottomSafe = h * (isLandscape ? 0.042f : 0.055f);

        if (isLandscape) {
            final float sideW = w * (isLarge ? (0.118f + 0.012f * sizeK) : (0.140f + 0.015f * sizeK));
            float dR = Math.min(minDim * 0.125f * sizeK, sideW * 0.44f);
            if (dR > dpadCap) dR = dpadCap;
            final float dRMin = minDim * (isLarge ? 0.055f : 0.080f);
            if (dR < dRMin) dR = dRMin;
            g.dpadR = dR * ext.scale[0];
            g.dpadCx = Math.max(g.dpadR + w * 0.018f, sideW * 0.50f);
            g.dpadCy = h * 0.62f;

            float bR = Math.min(minDim * 0.056f * sizeK, sideW * 0.165f);
            if (bR > btnCap) bR = btnCap;
            final float bRMin = minDim * (isLarge ? 0.028f : 0.038f);
            if (bR < bRMin) bR = bRMin;
            g.btnR = bR;
            final float gap = g.btnR * 2.15f;
            final float cx = Math.min(w - gap - g.btnR - w * 0.016f, w - sideW * 0.50f);
            final float cy = h * 0.62f;
            g.ax = cx + gap; g.ay = cy;
            g.bx = cx;       g.by = cy + gap;
            g.xx = cx;       g.xy = cy - gap;
            g.yx = cx - gap; g.yy = cy;

            final float lw = Math.min(sideW * 0.72f, minDim * (isLarge ? 0.12f : 0.16f));
            final float lh = Math.min(minDim * 0.064f, isLarge ? 38f * density : Float.MAX_VALUE);
            final float lTop = h * 0.14f;
            g.keyBaseW[5] = lw; g.keyBaseH[5] = lh;
            g.keyBaseW[6] = lw; g.keyBaseH[6] = lh;
            lRect.set(g.dpadCx - lw * 0.5f * ext.scale[5], lTop,
                    g.dpadCx + lw * 0.5f * ext.scale[5], lTop + lh * ext.scale[5]);
            rRect.set(cx - lw * 0.5f * ext.scale[6], lTop,
                    cx + lw * 0.5f * ext.scale[6], lTop + lh * ext.scale[6]);

            final float sw = Math.min(w * 0.060f, isLarge ? 72f * density : Float.MAX_VALUE);
            final float sh = Math.min(minDim * 0.042f, isLarge ? 26f * density : Float.MAX_VALUE);
            final float ssY = h - bottomSafe - sh;
            g.keyBaseW[7] = sw; g.keyBaseH[7] = sh;
            g.keyBaseW[8] = sw; g.keyBaseH[8] = sh;
            final float sw7 = sw * ext.scale[7], sh7 = sh * ext.scale[7];
            final float sw8 = sw * ext.scale[8], sh8 = sh * ext.scale[8];
            selectRect.set(w * 0.5f - sw7 - 12f, ssY, w * 0.5f - 12f, ssY + sh7);
            startRect.set(w * 0.5f + 12f, ssY, w * 0.5f + 12f + sw8, ssY + sh8);
        } else {
            final float padBand = isLarge
                    ? (isSquareFold ? (0.20f + 0.07f * sizeK) : (0.22f + 0.08f * sizeK))
                    : (0.26f + 0.12f * sizeK);
            final float bandTop = h * (1.0f - padBand);
            final float bandH = h - bandTop;
            final float availH = bandH - bottomSafe;
            float dR = minDim * 0.135f * sizeK;
            final float dRMax = availH * 0.42f;
            if (dR > dRMax) dR = dRMax;
            if (dR > dpadCap) dR = dpadCap;
            final float dRMin = minDim * (isLarge ? 0.055f : 0.085f);
            if (dR < dRMin) dR = dRMin;
            g.dpadR = dR * ext.scale[0];
            g.dpadCx = g.dpadR + w * 0.045f;
            g.dpadCy = bandTop + availH * 0.54f;

            float bR = minDim * 0.062f * sizeK;
            final float bRMax = availH / 6.2f;
            if (bR > bRMax) bR = bRMax;
            if (bR > btnCap) bR = btnCap;
            final float bRMin = minDim * (isLarge ? 0.028f : 0.042f);
            if (bR < bRMin) bR = bRMin;
            g.btnR = bR;
            final float gap = g.btnR * 2.25f;
            final float cx = w - gap - g.btnR - w * 0.045f;
            final float cy = bandTop + availH * 0.54f;
            g.ax = cx + gap; g.ay = cy;
            g.bx = cx;       g.by = cy + gap;
            g.xx = cx;       g.xy = cy - gap;
            g.yx = cx - gap; g.yy = cy;

            final float lw = Math.min(w * 0.20f, isLarge ? 120f * density : Float.MAX_VALUE);
            final float lh = Math.min(minDim * 0.064f, isLarge ? 38f * density : Float.MAX_VALUE);
            final float lTop = bandTop + 6f;
            final float lSide = w * 0.045f;
            g.keyBaseW[5] = lw; g.keyBaseH[5] = lh;
            g.keyBaseW[6] = lw; g.keyBaseH[6] = lh;
            lRect.set(lSide, lTop, lSide + lw * ext.scale[5], lTop + lh * ext.scale[5]);
            rRect.set(w - lSide - lw * ext.scale[6], lTop, w - lSide, lTop + lh * ext.scale[6]);

            final float sw = Math.min(w * 0.14f, isLarge ? 86f * density : Float.MAX_VALUE);
            final float sh = Math.min(minDim * 0.044f, isLarge ? 26f * density : Float.MAX_VALUE);
            final float ssY = h - bottomSafe - sh;
            g.keyBaseW[7] = sw; g.keyBaseH[7] = sh;
            g.keyBaseW[8] = sw; g.keyBaseH[8] = sh;
            final float sw7 = sw * ext.scale[7], sh7 = sh * ext.scale[7];
            final float sw8 = sw * ext.scale[8], sh8 = sh * ext.scale[8];
            selectRect.set(w * 0.5f - sw7 - 12f, ssY, w * 0.5f - 12f, ssY + sh7);
            startRect.set(w * 0.5f + 12f, ssY, w * 0.5f + 12f + sw8, ssY + sh8);
        }
    }

    static void drawCalibTargets(Canvas c, int calibStep, int uiFg,
                                 float ex1, float ey1, float ex2, float ey2) {
        // R1222: 校准靶标（当前该点的那一个用实心，另一个淡显）
        Paint cp = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float[] xs = { ex1, ex2 };
        final float[] ys = { ey1, ey2 };
        for (int i = 0; i < 2; i++) {
            final boolean active = (i + 1 == calibStep);
            cp.setColor(active ? 0xFFFFFF00 : 0x66FFFFFF);
            cp.setStyle(Paint.Style.STROKE);
            cp.setStrokeWidth(active ? 5 : 2);
            c.drawCircle(xs[i], ys[i], 40, cp);
            c.drawLine(xs[i] - 60, ys[i], xs[i] + 60, ys[i], cp);
            c.drawLine(xs[i], ys[i] - 60, xs[i], ys[i] + 60, cp);
        }
        cp.setStyle(Paint.Style.FILL);
        cp.setColor(uiFg);
        cp.setTextSize(22);
        c.drawText(calibStep == 1 ? "点左上靶心" : "点右下靶心", 12, 30, cp);
    }

    static void drawActionButtons(Canvas c, Paint p, CorePadProfile profile,
                                  float[] bxArr, float[] byArr, float btnR,
                                  float[] scales, int[] keys, int activeMask, int turboMask,
                                  boolean layoutEdit, int selectedKind, int selectedIdx,
                                  int baseFillAlpha, int rimAlpha, int txtAlpha, float strokeW,
                                  android.graphics.Bitmap btnSkin) {
        final String[] bLbl = { profile.labelA, profile.labelB, profile.labelX, profile.labelY };
        final boolean[] bShow = { true, true, profile.showX, profile.showY };
        final int[] bRing = { 0x34D399, 0xF87171, 0x60A5FA, 0xFBBF24 };
        Paint skinPaint = null;
        RectF skinDst = null;
        if (btnSkin != null && !btnSkin.isRecycled()) {
            skinPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
            skinDst = new RectF();
        }
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        for (int bi = 0; bi < 4; bi++) {
            if (!bShow[bi]) continue;
            final float r = btnR * scales[bi + 1];
            final boolean pressed = (activeMask & keys[bi]) != 0;
            final boolean sel = layoutEdit && selectedKind == 2 && selectedIdx == (bi + 1);
            if (skinPaint != null) {
                skinPaint.setAlpha(Math.min(245, pressed ? baseFillAlpha + 95 : baseFillAlpha + 45));
                skinDst.set(bxArr[bi] - r, byArr[bi] - r, bxArr[bi] + r, byArr[bi] + r);
                c.drawBitmap(btnSkin, null, skinDst, skinPaint);
            } else {
                p.setStyle(Paint.Style.FILL);
                p.setColor(pressed
                        ? ((Math.min(235, baseFillAlpha + 80) << 24) | bRing[bi])
                        : ((Math.max(32, (int) (baseFillAlpha * 0.68f)) << 24) | 0x161D29));
                c.drawCircle(bxArr[bi], byArr[bi], r, p);
            }
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(sel ? strokeW * 1.8f : (pressed ? strokeW * 1.55f : strokeW * 1.05f));
            p.setColor(sel ? 0xEE38BDF8 : ((rimAlpha << 24) | bRing[bi]));
            c.drawCircle(bxArr[bi], byArr[bi], r - strokeW * 0.5f, p);
            p.setStyle(Paint.Style.FILL);
            p.setColor(pressed ? 0xFF090D14 : ((txtAlpha << 24) | 0xF8FAFC));
            final float lblScale = bLbl[bi].length() > 2 ? 0.58f : (bLbl[bi].length() > 1 ? 0.72f : 0.86f);
            p.setTextSize(r * lblScale);
            c.drawText(bLbl[bi], bxArr[bi], byArr[bi] + r * 0.30f, p);
            if ((turboMask & keys[bi]) != 0) {
                CorePadProfile.drawTurboBadge(c, bxArr[bi], byArr[bi], r, txtAlpha);
            }
        }
    }

    static void drawSelectStartPills(Canvas c, Paint p, CorePadProfile profile,
                                     RectF selectRect, RectF startRect,
                                     int keySelect, int keyStart, int activeMask,
                                     boolean layoutEdit, int selectedKind, int selectedIdx,
                                     int baseFillAlpha, int rimAlpha, int txtAlpha, float strokeW) {
        final RectF[] ssPills = { selectRect, startRect };
        final String[] ssLbl = { profile.labelSelect, profile.labelStart };
        final boolean[] ssShow = { profile.showSelect, profile.showStart };
        final int[] ssKey = { keySelect, keyStart };
        for (int si = 0; si < 2; si++) {
            if (!ssShow[si]) continue;
            final RectF rc = ssPills[si];
            final boolean pressed = (activeMask & ssKey[si]) != 0;
            final boolean sel = layoutEdit && selectedKind == 2 && selectedIdx == (7 + si);
            final float pr = rc.height() * 0.28f;
            p.setStyle(Paint.Style.FILL);
            p.setColor(pressed
                    ? ((Math.min(230, baseFillAlpha + 75) << 24) | 0x34D399)
                    : ((Math.max(32, (int) (baseFillAlpha * 0.68f)) << 24) | 0x161D29));
            c.drawRoundRect(rc, pr, pr, p);
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(sel ? strokeW * 1.6f : strokeW * 0.85f);
            p.setColor(sel ? 0xEE38BDF8 : ((rimAlpha << 24) | 0x94A3B8));
            c.drawRoundRect(rc, pr, pr, p);
            p.setStyle(Paint.Style.FILL);
            p.setColor(pressed ? 0xFF090D14 : ((txtAlpha << 24) | 0xF1F5F9));
            p.setTextSize(Math.min(rc.height(), 40f) * 0.44f);
            c.drawText(ssLbl[si], rc.centerX(), rc.centerY() + rc.height() * 0.16f, p);
        }
    }

    static void drawEditBannerAndPanel(Canvas c, Paint p, int viewW, float dens,
                                       int uiBarBg, int uiFg,
                                       RectF doneBtnRect, RectF resetBtnRect, boolean resetArmed,
                                       boolean showPresetBtn, RectF presetBtnRect,
                                       RectF sizeTrack, RectF alphaTrack, int selectedKind) {
        Paint ep = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float barH = 34f * dens;
        p.setStyle(Paint.Style.FILL);
        p.setColor(uiBarBg);
        c.drawRect(0, 0, viewW, barH, p);
        ep.setColor(uiFg);
        ep.setTextSize(12.5f * dens);
        ep.setTypeface(Typeface.DEFAULT_BOLD);
        ep.setTextAlign(Paint.Align.CENTER);
        c.drawText("布局编辑：点击选中屏幕或按键 · 拖动移动 · 拖动下方滑条调大小（标有推荐值）",
                viewW * 0.5f, barH * 0.66f, ep);

        LayoutEditorHelper.drawActionPill(c, doneBtnRect, "完成", 0xEE4ADE80, 0xFF06281A, dens);
        LayoutEditorHelper.drawActionPill(c, resetBtnRect, resetArmed ? "再点重置" : "重置",
                resetArmed ? 0xEEFB923C : 0xEE34D399, 0xFF06281A, dens);
        if (showPresetBtn) {
            LayoutEditorHelper.drawActionPill(c, presetBtnRect, "套用：左大右小", 0xCC1E293B, 0xFFF8FAFC, dens);
        }

        final float padTop = sizeTrack.top - 24f * dens;
        final float padBot = (selectedKind == 1 ? sizeTrack.bottom : alphaTrack.bottom) + 10f * dens;
        ep.setColor(0xCC0B1220);
        c.drawRoundRect(new RectF(16f * dens, padTop, viewW - 16f * dens, padBot),
                14f * dens, 14f * dens, ep);
        ep.setStyle(Paint.Style.STROKE);
        ep.setStrokeWidth(1.0f * dens);
        ep.setColor(0x4438BDF8);
        c.drawRoundRect(new RectF(16f * dens, padTop, viewW - 16f * dens, padBot),
                14f * dens, 14f * dens, ep);
    }

    static String formatPercent(float v) {
        return String.format(Locale.US, "%d%%", Math.round(v * 100f));
    }

    static String formatScaleX(float v) {
        return String.format(Locale.US, "%.2fx", v);
    }
}
