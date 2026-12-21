package ou.zz.hsh;

import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.graphics.Typeface;

// R1810: 可视化自由布局编辑器绘图与序列化模块（独立于 YActivity，零块注释）
// 支持：
//   1. 横屏/竖屏独立的屏幕自定义矩形（中心归一化坐标 + 相对「推荐大小」倍率 0.35..2.00）
//   2. 全部 9 个虚拟按键实体独立位置与大小倍率（D-Pad / A / B / X / Y / L / R / SEL / START）
//   3. 选中屏幕四角蓝白圆形拖拽手柄 + 带清晰「推荐」刻度标记的大小/透明度拖动条
//   4. 屏幕中央「完成」「重置」「左大右小」现代胶囊按钮与清透水滴花瓣十字键绘制
final class LayoutEditorHelper {

    static final float SCR_SCALE_MIN = 0.35f;
    static final float SCR_SCALE_MAX = 2.00f;
    static final float SCR_SCALE_REC = 1.00f;

    static final float KEY_SCALE_MIN = 0.60f;
    static final float KEY_SCALE_MAX = 1.60f;
    static final float KEY_SCALE_REC = 1.00f;

    static final float ALPHA_REC = 0.75f;

    // 单个屏幕槽位自定义数据（0=上屏/主屏, 1=下屏）
    static final class ScreenSlot {
        boolean enabled = false;
        float cx = 0.5f;
        float cy = 0.5f;
        float scale = 1.0f;

        void reset() {
            enabled = false;
            cx = 0.5f;
            cy = 0.5f;
            scale = 1.0f;
        }
    }

    // 单方向（横屏或竖屏）的完整自定义屏幕集合
    static final class ScreenOrientData {
        final ScreenSlot[] slots = new ScreenSlot[] { new ScreenSlot(), new ScreenSlot() };
        void reset() {
            slots[0].reset();
            slots[1].reset();
        }
    }

    // 扩展按键自定义数据（横竖屏独立保存，含 L/R/SEL/START 坐标及 9 个实体各自独立倍率）
    // 索引：0=Dpad 1=A 2=B 3=X 4=Y 5=L 6=R 7=SELECT 8=START
    static final class PadExtData {
        boolean hasExtPos = false;
        final float[] nx = new float[9];
        final float[] ny = new float[9];
        final float[] scale = new float[9];

        PadExtData() {
            reset();
        }

        void reset() {
            hasExtPos = false;
            for (int i = 0; i < 9; i++) {
                nx[i] = 0f;
                ny[i] = 0f;
                scale[i] = 1.0f;
            }
        }
    }

    private LayoutEditorHelper() { }

    static float clamp(float v, float lo, float hi) {
        return Math.max(lo, Math.min(hi, v));
    }

    static float snapToRecommended(float norm, float recNorm) {
        if (Math.abs(norm - recNorm) < 0.025f) return recNorm;
        return norm;
    }

    static String encodeScreens(ScreenOrientData land, ScreenOrientData port) {
        StringBuilder sb = new StringBuilder();
        appendOrientScreens(sb, land);
        sb.append('|');
        appendOrientScreens(sb, port);
        return sb.toString();
    }

    private static void appendOrientScreens(StringBuilder sb, ScreenOrientData d) {
        for (int i = 0; i < 2; i++) {
            if (i > 0) sb.append(';');
            ScreenSlot s = d.slots[i];
            sb.append(s.enabled ? '1' : '0').append(',')
              .append(String.format(java.util.Locale.US, "%.4f,%.4f,%.3f", s.cx, s.cy, s.scale));
        }
    }

    static void decodeScreens(String raw, ScreenOrientData land, ScreenOrientData port) {
        land.reset();
        port.reset();
        if (raw == null || raw.length() == 0) return;
        String[] halves = raw.split("\\|", -1);
        if (halves.length >= 1) parseOrientScreens(halves[0], land);
        if (halves.length >= 2) parseOrientScreens(halves[1], port);
    }

    private static void parseOrientScreens(String part, ScreenOrientData d) {
        if (part == null || part.length() == 0) return;
        String[] ss = part.split(";", -1);
        for (int i = 0; i < Math.min(2, ss.length); i++) {
            String[] fs = ss[i].split(",", -1);
            if (fs.length < 4) continue;
            try {
                d.slots[i].enabled = "1".equals(fs[0]);
                d.slots[i].cx = clamp(Float.parseFloat(fs[1]), 0.04f, 0.96f);
                d.slots[i].cy = clamp(Float.parseFloat(fs[2]), 0.04f, 0.96f);
                d.slots[i].scale = clamp(Float.parseFloat(fs[3]), SCR_SCALE_MIN, SCR_SCALE_MAX);
            } catch (Throwable ignored) { }
        }
    }

    static String encodePadExt(PadExtData land, PadExtData port) {
        StringBuilder sb = new StringBuilder();
        appendPadExt(sb, land);
        sb.append('|');
        appendPadExt(sb, port);
        return sb.toString();
    }

    private static void appendPadExt(StringBuilder sb, PadExtData d) {
        sb.append(d.hasExtPos ? '1' : '0');
        for (int i = 0; i < 9; i++) {
            sb.append(';')
              .append(String.format(java.util.Locale.US, "%.4f,%.4f,%.3f",
                      d.nx[i], d.ny[i], d.scale[i]));
        }
    }

    static void decodePadExt(String raw, PadExtData land, PadExtData port) {
        land.reset();
        port.reset();
        if (raw == null || raw.length() == 0) return;
        String[] halves = raw.split("\\|", -1);
        if (halves.length >= 1) parsePadExt(halves[0], land);
        if (halves.length >= 2) parsePadExt(halves[1], port);
    }

    private static void parsePadExt(String part, PadExtData d) {
        if (part == null || part.length() == 0) return;
        String[] items = part.split(";", -1);
        if (items.length < 2) return;
        d.hasExtPos = "1".equals(items[0]);
        for (int i = 0; i < 9 && (i + 1) < items.length; i++) {
            String[] fs = items[i + 1].split(",", -1);
            if (fs.length < 3) continue;
            try {
                d.nx[i] = clamp(Float.parseFloat(fs[0]), 0f, 1f);
                d.ny[i] = clamp(Float.parseFloat(fs[1]), 0f, 1f);
                d.scale[i] = clamp(Float.parseFloat(fs[2]), KEY_SCALE_MIN, KEY_SCALE_MAX);
            } catch (Throwable ignored) { }
        }
    }

    // 套用用户参考图同款「左大屏 + 右上小屏」横屏双屏黄金布局
    static void applyLeftBigRightSmallPreset(ScreenOrientData land) {
        land.slots[0].enabled = true;
        land.slots[0].cx = 0.31f;
        land.slots[0].cy = 0.50f;
        land.slots[0].scale = 1.48f;

        land.slots[1].enabled = true;
        land.slots[1].cx = 0.80f;
        land.slots[1].cy = 0.27f;
        land.slots[1].scale = 0.78f;
    }

    // R1839: 套用「上大下小」主副屏焦点布局（100% 平角直角矩形，默认对称比例随时一键还原）
    static void applyTopBigBottomSmallPreset(ScreenOrientData d) {
        d.slots[0].enabled = true;
        d.slots[0].cx = 0.50f;
        d.slots[0].cy = 0.30f;
        d.slots[0].scale = 1.24f;

        d.slots[1].enabled = true;
        d.slots[1].cx = 0.50f;
        d.slots[1].cy = 0.72f;
        d.slots[1].scale = 0.76f;
    }

    // 绘制编辑态中某个屏幕的高亮选框、参考图同款四角蓝白圆形拖拽手柄与比例标签
    static void drawScreenFrame(Canvas c, RectF rc, String title, boolean selected,
                                float scaleVal, float density) {
        if (rc == null || rc.width() < 20f || rc.height() < 20f) return;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);

        // 选中时加一层极轻半透明高亮遮罩，未选中用虚线框提示可点选
        if (selected) {
            p.setStyle(Paint.Style.FILL);
            p.setColor(0x2238BDF8);
            c.drawRect(rc, p);

            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(Math.max(3f, 2.2f * density));
            p.setColor(0xEE38BDF8);
            c.drawRect(rc, p);

            // 四角半透明蓝白大圆柄（与参考图 1 一致，按住任意角即可自由缩放屏幕）
            final float hr = 13f * density;
            final float[] hx = { rc.left, rc.right, rc.left, rc.right };
            final float[] hy = { rc.top, rc.top, rc.bottom, rc.bottom };
            for (int k = 0; k < 4; k++) {
                p.setStyle(Paint.Style.FILL);
                p.setColor(0x883B82F6);
                c.drawCircle(hx[k], hy[k], hr, p);
                p.setColor(0xEEFFFFFF);
                c.drawCircle(hx[k], hy[k], hr * 0.42f, p);
                p.setStyle(Paint.Style.STROKE);
                p.setStrokeWidth(1.6f * density);
                p.setColor(0xCCDBEAFE);
                c.drawCircle(hx[k], hy[k], hr, p);
            }
        } else {
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(Math.max(2f, 1.5f * density));
            p.setColor(0xAA94A3B8);
            p.setPathEffect(new DashPathEffect(new float[] { 10f * density, 6f * density }, 0f));
            c.drawRect(rc, p);
            p.setPathEffect(null);
        }

        // 中心胶囊标签：清晰提示这是哪块屏幕、当前百分比及是否正处「推荐」值
        final boolean isRec = Math.abs(scaleVal - SCR_SCALE_REC) < 0.025f;
        final String badge = title + " " + Math.round(scaleVal * 100f) + "%"
                + (isRec ? " (推荐)" : (selected ? " · 拖动移动" : " · 点击选中"));
        p.setStyle(Paint.Style.FILL);
        p.setTextSize(12f * density);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        p.setTextAlign(Paint.Align.CENTER);
        final float tw = p.measureText(badge);
        final float pw = tw + 18f * density;
        final float ph = 24f * density;
        final float cx = rc.centerX();
        final float cy = rc.top + Math.min(rc.height() * 0.5f, 24f * density);
        RectF pill = new RectF(cx - pw * 0.5f, cy - ph * 0.5f, cx + pw * 0.5f, cy + ph * 0.5f);
        p.setColor(selected ? 0xCC0F172A : 0x990F172A);
        c.drawRoundRect(pill, ph * 0.5f, ph * 0.5f, p);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(1.1f * density);
        p.setColor(selected ? 0xDD38BDF8 : 0x66CBD5E1);
        c.drawRoundRect(pill, ph * 0.5f, ph * 0.5f, p);
        p.setStyle(Paint.Style.FILL);
        p.setColor(selected ? 0xFFFFFFFF : 0xFFE2E8F0);
        c.drawText(badge, cx, cy + 4.2f * density, p);
    }

    // 绘制带清晰「推荐」刻度标记的现代拖动滑条（屏幕大小 / 按键大小 / 透明度共用）
    static void drawMarkedSlider(Canvas c, RectF t, String label, float norm, float recNorm,
                                 String valueText, int fgColor, float density) {
        Paint sp = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float cy = t.centerY();
        final float trackH = 4.5f * density;
        final float clamped = clamp(norm, 0f, 1f);
        final float recC = clamp(recNorm, 0f, 1f);
        final float kx = t.left + (t.right - t.left) * clamped;
        final float rx = t.left + (t.right - t.left) * recC;
        final boolean atRec = Math.abs(clamped - recC) < 0.025f;

        // 轨道底槽
        sp.setStyle(Paint.Style.FILL);
        sp.setColor(0x88334155);
        c.drawRoundRect(new RectF(t.left, cy - trackH * 0.5f, t.right, cy + trackH * 0.5f),
                trackH, trackH, sp);

        // 已填充进度段
        sp.setColor(atRec ? 0xFF34D399 : 0xFF38BDF8);
        c.drawRoundRect(new RectF(t.left, cy - trackH * 0.5f, kx, cy + trackH * 0.5f),
                trackH, trackH, sp);

        // 清晰「推荐」刻度竖线 + 菱形小标 + 「推荐」文字（用户明确要求标出推荐值！）
        final int recCol = atRec ? 0xFF34D399 : 0xFFFBBF24;
        sp.setColor(recCol);
        sp.setStrokeWidth(2.2f * density);
        c.drawLine(rx, cy - 8f * density, rx, cy + 8f * density, sp);
        sp.setTextSize(9.5f * density);
        sp.setTypeface(Typeface.DEFAULT_BOLD);
        sp.setTextAlign(Paint.Align.CENTER);
        c.drawText("▼推荐", rx, cy - 10f * density, sp);

        // 滑块圆钮
        final float knobR = 9.5f * density;
        sp.setStyle(Paint.Style.FILL);
        sp.setColor(0xFFFFFFFF);
        c.drawCircle(kx, cy, knobR, sp);
        sp.setStyle(Paint.Style.STROKE);
        sp.setStrokeWidth(2.2f * density);
        sp.setColor(atRec ? 0xFF10B981 : 0xFF0284C7);
        c.drawCircle(kx, cy, knobR, sp);

        // 左侧标题与右侧数值
        sp.setStyle(Paint.Style.FILL);
        sp.setColor(fgColor);
        sp.setTextSize(11.5f * density);
        sp.setTypeface(Typeface.DEFAULT_BOLD);
        sp.setTextAlign(Paint.Align.RIGHT);
        c.drawText(label, t.left - 10f * density, cy + 4f * density, sp);
        sp.setTextAlign(Paint.Align.LEFT);
        sp.setColor(atRec ? 0xFF34D399 : fgColor);
        c.drawText(valueText, t.right + 10f * density, cy + 4f * density, sp);
    }

    // 绘制编辑态中央悬浮胶囊按钮（参考图 1 绿底「完成」「重置」+ 双屏预设「左大右小」）
    static void drawActionPill(Canvas c, RectF rc, String text, int fillColor,
                               int textColor, float density) {
        if (rc == null || rc.isEmpty()) return;
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float rad = 10f * density;
        p.setStyle(Paint.Style.FILL);
        p.setColor(fillColor);
        c.drawRoundRect(rc, rad, rad, p);
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(1.2f * density);
        p.setColor(0x55FFFFFF);
        c.drawRoundRect(rc, rad, rad, p);
        p.setStyle(Paint.Style.FILL);
        p.setColor(textColor);
        p.setTextSize(13.5f * density);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        p.setTextAlign(Paint.Align.CENTER);
        c.drawText(text, rc.centerX(), rc.centerY() + 5f * density, p);
    }

    // 绘制参考图同款「四瓣分离通透水滴十字键」（既高级精致又极少遮挡游戏画面）
    static void drawPetalDpad(Canvas c, float cx, float cy, float r,
                              int activeMask, int kUp, int kDown, int kLeft, int kRight,
                              int fillAlpha, int rimAlpha, boolean selected, float strokeW) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float gap = r * 0.14f;
        final float tip = r * 0.96f;
        final float halfW = r * 0.34f;
        final float neckW = r * 0.18f;
        final float mid = r * 0.56f;

        final int[] keys = { kUp, kDown, kLeft, kRight };
        final float[] angs = { -90f, 90f, 180f, 0f };

        for (int i = 0; i < 4; i++) {
            final boolean pressed = (activeMask & keys[i]) != 0;
            c.save();
            c.translate(cx, cy);
            c.rotate(angs[i]);
            Path path = new Path();
            path.moveTo(gap, 0f);
            path.lineTo(mid, -halfW);
            path.quadTo(tip, -halfW, tip, -neckW);
            path.lineTo(tip, neckW);
            path.quadTo(tip, halfW, mid, halfW);
            path.close();

            p.setStyle(Paint.Style.FILL);
            p.setColor(pressed
                    ? ((Math.min(230, fillAlpha + 85) << 24) | 0x34D399)
                    : ((Math.max(36, (int) (fillAlpha * 0.72f)) << 24) | 0x1E293B));
            c.drawPath(path, p);

            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(selected ? strokeW * 1.6f : strokeW * 1.05f);
            p.setColor(selected ? 0xEE38BDF8
                    : (pressed ? 0xEE6EE7B7 : ((rimAlpha << 24) | 0xCBD5E1)));
            c.drawPath(path, p);
            c.restore();
        }

        if (selected) {
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(strokeW * 1.2f);
            p.setColor(0xAA38BDF8);
            c.drawCircle(cx, cy, r * 1.08f, p);
        }
    }

    // 绘制参考图同款优雅弧面肩键 L / R
    static void drawShoulderKey(Canvas c, RectF rc, String label, boolean isLeft,
                                boolean pressed, boolean selected,
                                int fillAlpha, int rimAlpha, int txtAlpha, float strokeW) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float rBig = rc.height() * 0.72f;
        final float rSmall = rc.height() * 0.24f;
        final float[] radii = isLeft
                ? new float[] { rBig, rBig, rSmall, rSmall, rSmall, rSmall, rSmall, rSmall }
                : new float[] { rSmall, rSmall, rBig, rBig, rSmall, rSmall, rSmall, rSmall };
        Path path = new Path();
        path.addRoundRect(rc, radii, Path.Direction.CW);

        p.setStyle(Paint.Style.FILL);
        p.setColor(pressed
                ? ((Math.min(230, fillAlpha + 80) << 24) | 0x34D399)
                : ((Math.max(34, (int) (fillAlpha * 0.68f)) << 24) | 0x1E293B));
        c.drawPath(path, p);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(selected ? strokeW * 1.65f : strokeW * 1.0f);
        p.setColor(selected ? 0xEE38BDF8 : ((rimAlpha << 24) | 0xCBD5E1));
        c.drawPath(path, p);

        p.setStyle(Paint.Style.FILL);
        p.setColor(pressed ? 0xFF090D14 : ((txtAlpha << 24) | 0xF8FAFC));
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        p.setTextSize(Math.min(rc.height(), 46f) * 0.52f);
        c.drawText(label, rc.centerX(), rc.centerY() + rc.height() * 0.18f, p);
    }
}
