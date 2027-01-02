package ou.zz.hsh;

import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;
import java.util.Locale;

// R1819: 分机种虚拟手柄 2.0 规格、8 向拇指滑动/摇杆解算与连发角标绘制模块（零块注释）
// 与 C++ android_bridge.cpp PadSpecForCore / StickToDpadMask 口径严格一致；
// 保持 NDS 全部默认按键位置 100% 不变，不引入任何控件重叠。
final class CorePadProfile {

    final boolean showX;
    final boolean showY;
    final boolean showL;
    final boolean showR;
    final boolean showSelect;
    final boolean showStart;
    final boolean suggestStick;
    final boolean isMicroComputer;
    final String labelA;
    final String labelB;
    final String labelX;
    final String labelY;
    final String labelL;
    final String labelR;
    final String labelSelect;
    final String labelStart;

    CorePadProfile(boolean showX, boolean showY, boolean showL, boolean showR,
                   boolean showSelect, boolean showStart, boolean suggestStick,
                   boolean isMicroComputer,
                   String labelA, String labelB, String labelX, String labelY,
                   String labelL, String labelR, String labelSelect, String labelStart) {
        this.showX = showX;
        this.showY = showY;
        this.showL = showL;
        this.showR = showR;
        this.showSelect = showSelect;
        this.showStart = showStart;
        this.suggestStick = suggestStick;
        this.isMicroComputer = isMicroComputer;
        this.labelA = labelA;
        this.labelB = labelB;
        this.labelX = labelX;
        this.labelY = labelY;
        this.labelL = labelL;
        this.labelR = labelR;
        this.labelSelect = labelSelect;
        this.labelStart = labelStart;
    }

    static final CorePadProfile FULL_DEFAULT = new CorePadProfile(
            true, true, true, true, true, true, false, false,
            "A", "B", "X", "Y", "L", "R", "SELECT", "START");

    static CorePadProfile forCore(String coreName, boolean adaptCore) {
        if (!adaptCore || coreName == null || coreName.length() == 0) {
            return FULL_DEFAULT;
        }
        final String id = coreName.trim().toLowerCase(Locale.US);
        if ("nds".equals(id)) {
            return FULL_DEFAULT;
        }
        if ("gba".equals(id)) {
            return new CorePadProfile(false, false, true, true, true, true, false, false,
                    "A", "B", "X", "Y", "L", "R", "SELECT", "START");
        }
        if ("gb".equals(id) || "gbc".equals(id) || "nes".equals(id)) {
            return new CorePadProfile(false, false, false, false, true, true, false, false,
                    "A", "B", "X", "Y", "L", "R", "SELECT", "START");
        }
        if ("pce".equals(id)) {
            return new CorePadProfile(false, false, false, false, true, true, false, false,
                    "I", "II", "X", "Y", "L", "R", "SEL", "RUN");
        }
        if ("sms".equals(id) || "gg".equals(id)) {
            return new CorePadProfile(false, false, false, false, false, true, false, false,
                    "1", "2", "X", "Y", "L", "R", "SELECT", "START");
        }
        if ("psx".equals(id) || "ps1".equals(id)) {
            return new CorePadProfile(true, true, true, true, true, true, true, false,
                    "O", "X", "T", "S", "L1", "R1", "SELECT", "START");
        }
        if ("n64".equals(id)) {
            return new CorePadProfile(true, true, true, true, false, true, true, false,
                    "A", "B", "C+", "C-", "Z", "R", "SELECT", "START");
        }
        if ("md".equals(id)) {
            return new CorePadProfile(true, true, true, true, false, true, false, false,
                    "B", "A", "C", "X", "Y", "Z", "SELECT", "START");
        }
        if ("cps1".equals(id) || "cps2".equals(id)) {
            return new CorePadProfile(true, true, true, true, true, true, false, false,
                    "LP", "LK", "HP", "HK", "MP", "MK", "COIN", "START");
        }
        if ("neogeo".equals(id)) {
            return new CorePadProfile(true, true, false, false, true, true, false, false,
                    "A", "B", "C", "D", "L", "R", "COIN", "START");
        }
        if ("wsc".equals(id)) {
            return new CorePadProfile(true, true, false, false, false, true, false, false,
                    "A", "B", "Y1", "Y2", "L", "R", "SELECT", "START");
        }
        if ("ngp".equals(id)) {
            return new CorePadProfile(false, false, false, false, false, true, false, false,
                    "A", "B", "X", "Y", "L", "R", "SELECT", "OPT");
        }
        if ("vb".equals(id)) {
            return new CorePadProfile(true, true, true, true, true, true, false, false,
                    "A", "B", "RU", "RR", "L", "R", "SELECT", "START");
        }
        if ("psp".equals(id)) {
            return new CorePadProfile(true, true, true, true, true, true, true, false,
                    "X", "O", "T", "S", "L", "R", "SELECT", "START");
        }
        if ("dos".equals(id) || "msx".equals(id) || "zx".equals(id) || "c64".equals(id)) {
            return new CorePadProfile(false, false, false, false, false, true, false, true,
                    "SPC", "ENT", "X", "Y", "L", "R", "SELECT", "START");
        }
        if ("j2me".equals(id)) {
            return new CorePadProfile(true, true, false, false, true, true, false, false,
                    "OK", "CLR", "LS", "RS", "L", "R", "SELECT", "START");
        }
        return FULL_DEFAULT;
    }

    // 8 向方向解算（与 C++ StickToDpadMask 完全同口径，支持斜向与防互斥冲突）
    static int resolve8WayMask(float dx, float dy, float radius, float deadzone,
                               int kUp, int kDown, int kLeft, int kRight) {
        if (radius <= 1f) return 0;
        final float nx = dx / radius;
        final float ny = dy / radius;
        final float mag2 = nx * nx + ny * ny;
        final float dz = Math.max(0.05f, Math.min(0.85f, deadzone));
        if (mag2 < dz * dz) return 0;

        final float mag = (float) Math.sqrt(mag2);
        final float ux = nx / mag;
        final float uy = ny / mag;
        final float axisThresh = 0.3826834f;
        int m = 0;
        if (ux > axisThresh) m |= kRight;
        else if (ux < -axisThresh) m |= kLeft;
        if (uy > axisThresh) m |= kDown;
        else if (uy < -axisThresh) m |= kUp;
        return m;
    }

    // 连发档位 -> 掩码映射（0=关 1=A 2=B 3=A+B 4=ABXY全连发）
    static int turboMaskForMode(int mode, int kA, int kB, int kX, int kY) {
        switch (mode) {
            case 1: return kA;
            case 2: return kB;
            case 3: return kA | kB;
            case 4: return kA | kB | kX | kY;
            default: return 0;
        }
    }

    static String turboModeLabel(int mode) {
        switch (mode) {
            case 1: return "A 连发 (10Hz)";
            case 2: return "B 连发 (10Hz)";
            case 3: return "A+B 连发 (10Hz)";
            case 4: return "全动作连发 (10Hz)";
            default: return "关闭";
        }
    }

    static String stickModeLabel(int mode) {
        switch (mode) {
            case 1: return "始终十字键";
            case 2: return "始终虚拟摇杆";
            default: return "自动 (N64/PS1 摇杆)";
        }
    }

    // 原位替换左侧十字键槽位的现代磨砂虚拟摇杆（零额外占地，绝不压屏或压 L 键）
    static void drawVirtualStick(Canvas c, float cx, float cy, float radius,
                                 float knobNx, float knobNy, boolean active,
                                 int baseFillAlpha, int rimAlpha, boolean selected, float strokeW) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);

        // 1) 外圈磨砂底座
        p.setStyle(Paint.Style.FILL);
        p.setColor((Math.max(28, (int) (baseFillAlpha * 0.52f)) << 24) | 0x111827);
        c.drawCircle(cx, cy, radius, p);

        // 2) 外圈光环描边与 4 向微刻度点
        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(selected ? strokeW * 1.9f : (active ? strokeW * 1.45f : strokeW * 1.05f));
        p.setColor(selected ? 0xEE38BDF8 : ((rimAlpha << 24) | (active ? 0x38BDF8 : 0x94A3B8)));
        c.drawCircle(cx, cy, radius - strokeW * 0.5f, p);

        p.setStyle(Paint.Style.FILL);
        p.setColor((Math.max(50, (int) (rimAlpha * 0.65f)) << 24) | 0xCBD5E1);
        final float dotDist = radius * 0.78f;
        final float dotR = Math.max(2.2f, radius * 0.045f);
        c.drawCircle(cx, cy - dotDist, dotR, p);
        c.drawCircle(cx, cy + dotDist, dotR, p);
        c.drawCircle(cx - dotDist, cy, dotR, p);
        c.drawCircle(cx + dotDist, cy, dotR, p);

        // 3) 浮动摇杆头（限制最大位移在 0.58 * radius 内）
        final float travel = radius * 0.58f;
        final float kx = cx + Math.max(-1f, Math.min(1f, knobNx)) * travel;
        final float ky = cy + Math.max(-1f, Math.min(1f, knobNy)) * travel;
        final float knobR = radius * 0.42f;

        p.setStyle(Paint.Style.FILL);
        p.setColor(active
                ? ((Math.min(235, baseFillAlpha + 80) << 24) | 0x38BDF8)
                : ((Math.max(48, (int) (baseFillAlpha * 0.85f)) << 24) | 0x263244));
        c.drawCircle(kx, ky, knobR, p);

        p.setStyle(Paint.Style.STROKE);
        p.setStrokeWidth(strokeW * 1.2f);
        p.setColor(active ? 0xEEFFFFFF : ((rimAlpha << 24) | 0xE2E8F0));
        c.drawCircle(kx, ky, knobR - strokeW * 0.5f, p);

        // 中心小高光点
        p.setStyle(Paint.Style.FILL);
        p.setColor(active ? 0xDD0B1220 : ((Math.min(220, rimAlpha) << 24) | 0x94A3B8));
        c.drawCircle(kx, ky, knobR * 0.24f, p);
    }

    // 在启用连发的动作键内缘顶角绘一枚精致琥珀色 T 徽标（位于键内不越界零重叠）
    static void drawTurboBadge(Canvas c, float cx, float cy, float btnR, int txtAlpha) {
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        final float br = Math.max(7f, btnR * 0.26f);
        final float bx = cx + btnR * 0.58f;
        final float by = cy - btnR * 0.58f;
        p.setStyle(Paint.Style.FILL);
        p.setColor((Math.min(240, txtAlpha) << 24) | 0xF59E0B);
        c.drawCircle(bx, by, br, p);
        p.setColor(0xFF090D14);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        p.setTextAlign(Paint.Align.CENTER);
        p.setTextSize(br * 1.35f);
        c.drawText("T", bx, by + br * 0.46f, p);
    }
}
