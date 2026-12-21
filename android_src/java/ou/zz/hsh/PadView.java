package ou.zz.hsh;

import android.content.Context;
import android.content.SharedPreferences;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.GestureDetector;
import android.view.MotionEvent;
import android.view.ScaleGestureDetector;
import android.view.View;

// R1833: 独立顶层虚拟按键 + 触控 + 可视化布局编辑器 + 两点校准视图（从 YActivity.java 抽离，零块注释）
final class PadView extends View {

    interface Host {
        SharedPreferences prefs();
        String t(String cn);
        void toast(String m);
        int hwMask();
        void syncKeys();
        void vibrateKey();
        void onCalibDone();
        void onLayoutEditStateChanged(boolean editing);
        void nativeSetZoom(float z);
        void nativeSetPadScale(float s);
        void nativeSetTouchCalib(int ox, int oy, float sx, float sy);
        void nativeSetTouch(int x, int y, boolean down);
        void nativeSetScreenCustom(int idx, boolean en, float cx, float cy, float sc);
        void nativeGetScreenRects(int[] out);
        String nativeCoreName();
        void nativeSetTurbo(int m, int p);
        void nativeSetTurboEx(int m, int toggleMask, int hz);
        void onTriggerExtraHotkey(int action);
    }

    PadView(Context ctx, Host host) {
        super(ctx);
        this.host = host;
        this.prefs = host.prefs();
        // R1278: 自绘控件 TalkBack 默认读不到 —— 至少报出这是什么、怎么用
        setContentDescription(t("虚拟按键区：方向键、ABXY、L/R、Start/Select"));
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
        // R1274: 双指缩放 —— 只改呈现层缩放，不动模拟器
        this.scaleDet = new ScaleGestureDetector(ctx,
                new ScaleGestureDetector.SimpleOnScaleGestureListener() {
            @Override public boolean onScale(ScaleGestureDetector d) {
                zoom *= d.getScaleFactor();
                if (zoom < 0.5f) zoom = 0.5f;
                if (zoom > 3.0f) zoom = 3.0f;
                nativeSetZoom(zoom);
                return true;
            }
        });
        p.setStyle(Paint.Style.FILL);
        loadPadLayout();   // R1213: 位置/尺寸/透明度 + R1810 屏幕/扩展按键配置从 prefs 恢复
        loadCalib();        // R1222: 校准值
        refreshCoreProfile();   // R1819: 同步分机种手柄与连发配置
    }

    private final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Host host;
    private final SharedPreferences prefs;

    private static final int K_A = 1 << 0, K_B = 1 << 1, K_SELECT = 1 << 2, K_START = 1 << 3;
    private static final int K_RIGHT = 1 << 4, K_LEFT = 1 << 5, K_UP = 1 << 6, K_DOWN = 1 << 7;
    private static final int K_R = 1 << 8, K_L = 1 << 9, K_X = 1 << 10, K_Y = 1 << 11;

    private int mask = 0;
    private boolean touched = false;
    private long keyDownMs = 0L;
    private final Runnable delayedKeyRelease = new Runnable() {
        @Override public void run() { finishKeys(); }
    };
    private final Runnable delayedTouchRelease = new Runnable() {
        @Override public void run() { nativeSetTouch(0, 0, false); }
    };
    boolean showDot = true;
    private float lastX = -1, lastY = -1;

    // R1274: 双指缩放 + 单指滑动=方向
    private float zoom = 1.0f;
    private final ScaleGestureDetector scaleDet;
    private float swipeX = -1, swipeY = -1;   // 滑动起点
    private int swipeMask = 0;                // 当前滑动产生的方向键
    private GestureDetector gestureDet = null;   // R1274c: 双击重置缩放

    private float dpadCx, dpadCy, dpadR, btnR;
    private float sizeK = 1f;
    private float alphaK = 0.75f;

    private String t(String cn) { return host.t(cn); }
    private void vibrateKey() { host.vibrateKey(); }
    private void nativeSetZoom(float z) { host.nativeSetZoom(z); }
    private void nativeSetPadScale(float s) { host.nativeSetPadScale(s); }
    private void nativeSetTouchCalib(int ox, int oy, float sx, float sy) { host.nativeSetTouchCalib(ox, oy, sx, sy); }
    private void nativeSetTouch(int x, int y, boolean down) { host.nativeSetTouch(x, y, down); }
    private void nativeSetScreenCustom(int idx, boolean en, float cx, float cy, float sc) { host.nativeSetScreenCustom(idx, en, cx, cy, sc); }
    private void nativeGetScreenRects(int[] out) { host.nativeGetScreenRects(out); }
    private String nativeCoreName() { return host.nativeCoreName(); }
    private void nativeSetTurbo(int m, int p) { host.nativeSetTurbo(m, p); }

    void setSizeScale(float v) {
        sizeK = Math.max(0.6f, Math.min(1.6f, v));
        prefs.edit().putFloat("pad.size", sizeK).apply();
        nativeSetPadScale(sizeK);   // R1326: 通知 native 调整按键带高度
        invalidate();
    }

    void setAlphaScale(float v) {
        alphaK = Math.max(0.25f, Math.min(1.0f, v));
        prefs.edit().putFloat("pad.alpha", alphaK).apply();
    }

    int sizeLevel() {
        if (sizeK < 0.9f) return 0;
        return sizeK > 1.15f ? 2 : 1;
    }

    int alphaLevel() {
        if (alphaK < 0.6f) return 0;
        return alphaK > 0.9f ? 2 : 1;
    }

    private float ax, ay, bx, by, xx, xy, yx, yy;

    // ===== R1213 / R1810: 屏幕 + 全按键可视化自由拖拽布局编辑器（横竖屏独立持久化） =====
    // 归一化坐标（0..1，相对屏幕宽高）：换分辨率/横竖屏都不会错位
    private boolean padCustom = false;   // 是否用过自定义布局
    private boolean layoutEdit = false;  // 是否处于布局编辑态
    private long resetArmMs = 0L;        // R1893: 布局编辑「重置」防误触二步确认时间戳
    private int dragIdx = -1;            // 正在拖的实体：0..8=按键, 100/101=屏幕移动, 200..207=屏幕四角缩放
    private float[] padNx = new float[5];
    private float[] padNy = new float[5];
    private float pressX = 0, pressY = 0;
    // R1810: 横竖屏独立的屏幕位置/倍率 + 9 按键位置/独立倍率
    private final LayoutEditorHelper.ScreenOrientData scrLand = new LayoutEditorHelper.ScreenOrientData();
    private final LayoutEditorHelper.ScreenOrientData scrPort = new LayoutEditorHelper.ScreenOrientData();
    private final LayoutEditorHelper.PadExtData padLand = new LayoutEditorHelper.PadExtData();
    private final LayoutEditorHelper.PadExtData padPort = new LayoutEditorHelper.PadExtData();
    private final int[] nativeScrBuf = new int[10];
    private final RectF[] scrRects = new RectF[] { new RectF(), new RectF() };
    private final boolean[] scrVis = new boolean[] { false, false };
    // 当前选中目标：0=全局 1=屏幕(0上屏/1下屏) 2=按键(0..8)
    private int selectedKind = 0;
    private int selectedIdx = 0;
    private float dragOffX = 0f, dragOffY = 0f;
    private float cornerBaseDist = 1f, cornerBaseScale = 1f;
    private final RectF doneBtnRect = new RectF(), resetBtnRect = new RectF(), presetBtnRect = new RectF();
    private boolean showPresetBtn = false;
    private final float[] keyBaseW = new float[9];
    private final float[] keyBaseH = new float[9];
    // R1214: 设置滑轨（编辑态显示，带「推荐」刻度标记）
    private int sliderDrag = 0;          // 0=无 1=大小(屏幕或按键) 2=透明度
    // R1223: 供 Activity 合成（实体键 + 虚拟键不能互相覆盖）
    int maskNow() { return mask; }
    // R1224: 主题色（只作用于 UI 层，虚拟键仍是白色半透明）
    private int uiFg = 0xFFFFFFFF;          // 提示文字 / 靶标 / 滑轨钮
    private int uiBarBg = 0xCC000000;       // 提示条底色

    void setThemeColors(int fg, int barBg) {
        uiFg = fg;
        uiBarBg = barBg;
        invalidate();
    }

    private void finishKeys() {
        host.syncKeys();
    }

    // R1222: 两点校准（scale + offset）
    private int calibStep = 0;           // 0=关 1=等第一点 2=等第二点
    private float calSx = 1f, calSy = 1f;
    private float calOx = 0f, calOy = 0f;
    private float calA1x, calA1y;
    private final RectF sizeTrack = new RectF(), alphaTrack = new RectF();
    private static final float SIZE_MIN = 0.6f, SIZE_MAX = 1.6f;
    private static final float ALPHA_MIN = 0.25f, ALPHA_MAX = 1.0f;
    private long lastBlankUp = 0;

    void enterEditMode() {
        layoutEdit = true;
        resetArmMs = 0L;
        selectedKind = 0;
        selectedIdx = 0;
        dragIdx = -1;
        sliderDrag = 0;
        host.onLayoutEditStateChanged(true);
        invalidate();
    }

    void exitEditMode(boolean save) {
        if (save) {
            captureCustomLayout();
            savePadLayout();
            syncScreenLayoutToNative();
            host.toast(t("已保存布局"));
        }
        layoutEdit = false;
        resetArmMs = 0L;
        dragIdx = -1;
        sliderDrag = 0;
        host.onLayoutEditStateChanged(false);
        invalidate();
    }

    private final Runnable lpEnterEdit = new Runnable() {
        @Override public void run() {
            padCustom = padCustom;   // 保持已有自定义
            enterEditMode();
        }
    };
    private final Runnable lpSaveExit = new Runnable() {
        @Override public void run() {
            exitEditMode(true);
        }
    };
    private final RectF lRect = new RectF(), rRect = new RectF();
    private final RectF startRect = new RectF(), selectRect = new RectF();

    // R1819 / R1837 / R1844: 分机种虚拟手柄 2.0 + 逐游戏独立操控覆盖 + 高级操控与外观
    CorePadProfile profile = CorePadProfile.FULL_DEFAULT;
    private AdvancedControlsHelper advCtrl = null;
    private int stickMode = 0;            // 0=自动 1=始终十字键 2=始终摇杆
    private int turboMask = 0;            // 启用连发的按键掩码
    private int stickOverride = -1;       // R1837: -1=跟随全局
    private int turboOverride = -1;       // R1837: -1=跟随全局
    private int stickPointerId = -1;      // 当前按住左侧摇杆/十字键的指针 ID
    private float stickKnobNx = 0f, stickKnobNy = 0f;

    void attachAdvancedControls(AdvancedControlsHelper h) {
        advCtrl = h;
        refreshCoreProfile();
        invalidate();
    }

    String exportLayoutSnapshot() {
        captureCustomLayout();
        StringBuilder sb = new StringBuilder();
        sb.append("scr=").append(LayoutEditorHelper.encodeScreens(scrLand, scrPort)).append('\n');
        sb.append("pad=").append(LayoutEditorHelper.encodePadExt(padLand, padPort)).append('\n');
        sb.append(String.format(java.util.Locale.US, "size=%.4f\nalpha=%.4f\n", sizeK, alphaK));
        return sb.toString();
    }

    boolean applyLayoutSnapshot(String snap) {
        if (snap == null || snap.length() == 0) return false;
        String[] lines = snap.split("\n");
        boolean any = false;
        for (int i = 0; i < lines.length; i++) {
            String ln = lines[i].trim();
            if (ln.startsWith("scr=")) {
                LayoutEditorHelper.decodeScreens(ln.substring(4), scrLand, scrPort);
                any = true;
            } else if (ln.startsWith("pad=")) {
                LayoutEditorHelper.decodePadExt(ln.substring(4), padLand, padPort);
                padCustom = padLand.hasExtPos || padPort.hasExtPos;
                any = true;
            } else if (ln.startsWith("size=")) {
                try { sizeK = Math.max(SIZE_MIN, Math.min(SIZE_MAX, Float.parseFloat(ln.substring(5)))); any = true; }
                catch (Throwable ignored) { }
            } else if (ln.startsWith("alpha=")) {
                try { alphaK = Math.max(ALPHA_MIN, Math.min(ALPHA_MAX, Float.parseFloat(ln.substring(6)))); any = true; }
                catch (Throwable ignored) { }
            }
        }
        if (!any) return false;
        nativeSetPadScale(sizeK);
        syncScreenLayoutToNative();
        savePadLayout();
        invalidate();
        return true;
    }

    void setPerGamePadOverrides(int stickOv, int turboOv) {
        stickOverride = stickOv;
        turboOverride = turboOv;
        refreshCoreProfile();
    }

    void refreshCoreProfile() {
        final boolean adapt = prefs.getBoolean("pad.adaptCore", true);
        stickMode = (stickOverride >= 0) ? stickOverride : prefs.getInt("pad.stickMode", 0);
        final int tm = (turboOverride >= 0) ? turboOverride : prefs.getInt("pad.turboMode", 0);
        turboMask = CorePadProfile.turboMaskForMode(tm, K_A, K_B, K_X, K_Y);
        String cn = "";
        try { cn = nativeCoreName(); } catch (Throwable ignored) { }
        profile = CorePadProfile.forCore(cn, adapt);
        try {
            if (advCtrl != null) {
                int togMask = (advCtrl.turboToggleMode && advCtrl.turboToggleArmed)
                        ? (turboMask != 0 ? turboMask : K_A) : 0;
                host.nativeSetTurboEx(turboMask, togMask, advCtrl.turboHz);
            } else {
                nativeSetTurbo(turboMask, 3);
            }
        } catch (Throwable ignored) { }
        invalidate();
    }

    private boolean useStickNow() {
        if (stickMode == 2) return true;
        if (stickMode == 1) return false;
        return profile.suggestStick;
    }

    private boolean isLandscapeNow() {
        final int w = getWidth(), h = getHeight();
        if (w > 0 && h > 0) return w > h;
        final android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        return dm.widthPixels > dm.heightPixels;
    }

    private LayoutEditorHelper.ScreenOrientData curScreens() {
        return isLandscapeNow() ? scrLand : scrPort;
    }

    private LayoutEditorHelper.PadExtData curPadExt() {
        return isLandscapeNow() ? padLand : padPort;
    }

    void syncScreenLayoutToNative() {
        final LayoutEditorHelper.ScreenOrientData d = curScreens();
        for (int i = 0; i < 2; i++) {
            final LayoutEditorHelper.ScreenSlot s = d.slots[i];
            try {
                nativeSetScreenCustom(i, s.enabled, s.cx, s.cy, s.scale);
            } catch (Throwable ignored) { }
        }
    }

    // R1839: 四套双屏布局瞬切（0=默认对称原厂比例 1=左大右小 2=上大下小 3=单主屏；永不改动 NDS 默认键位）
    void applyDualScreenPreset(int preset) {
        final LayoutEditorHelper.ScreenOrientData d = curScreens();
        if (preset == 1) {
            LayoutEditorHelper.applyLeftBigRightSmallPreset(d);
        } else if (preset == 2) {
            LayoutEditorHelper.applyTopBigBottomSmallPreset(d);
        } else {
            d.reset();
        }
        syncScreenLayoutToNative();
        savePadLayout();
        invalidate();
    }

    private void refreshNativeScreenRects() {
        try {
            nativeGetScreenRects(nativeScrBuf);
            for (int i = 0; i < 2; i++) {
                final int off = i * 5;
                scrVis[i] = nativeScrBuf[off] != 0 && nativeScrBuf[off + 3] > 0 && nativeScrBuf[off + 4] > 0;
                if (scrVis[i]) {
                    scrRects[i].set(nativeScrBuf[off + 1], nativeScrBuf[off + 2],
                            nativeScrBuf[off + 1] + nativeScrBuf[off + 3],
                            nativeScrBuf[off + 2] + nativeScrBuf[off + 4]);
                } else {
                    scrRects[i].setEmpty();
                }
            }
        } catch (Throwable ignored) { }
    }

    private final PadCanvasRenderer.Geometry padGeom = new PadCanvasRenderer.Geometry();

    private void reflow() {
        final int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        final boolean isLandscape = (w > h);
        final LayoutEditorHelper.PadExtData ext = curPadExt();

        final float dens = getResources().getDisplayMetrics().density;
        PadCanvasRenderer.computeDefaultGeometry(w, h, sizeK, dens, ext, padGeom,
                lRect, rRect, selectRect, startRect);
        dpadCx = padGeom.dpadCx; dpadCy = padGeom.dpadCy; dpadR = padGeom.dpadR;
        ax = padGeom.ax; ay = padGeom.ay; bx = padGeom.bx; by = padGeom.by;
        xx = padGeom.xx; xy = padGeom.xy; yx = padGeom.yx; yy = padGeom.yy;
        btnR = padGeom.btnR;
        System.arraycopy(padGeom.keyBaseW, 0, keyBaseW, 0, 9);
        System.arraycopy(padGeom.keyBaseH, 0, keyBaseH, 0, 9);
        applyCustomLayout(w, h);   // R1213 + R1810

        // R1214 / R1810: 底部带「推荐」刻度的两条现代拖动条 + 正中「完成 / 重置 / 左大右小」操作胶囊
        final float panelBottom = h - 12f * dens;
        final float rowH = 34f * dens;
        final float sx0 = Math.max(w * 0.24f, 118f * dens);
        final float sx1 = Math.min(w * 0.80f, w - 92f * dens);
        sizeTrack.set(sx0, panelBottom - rowH * 2f - 4f * dens, sx1, panelBottom - rowH - 4f * dens);
        alphaTrack.set(sx0, panelBottom - rowH, sx1, panelBottom);

        // 中央「完成 / 重置」绿色胶囊（呼应用户参考图 1）
        final float bw = 96f * dens, bh = 38f * dens, bgap = 14f * dens;
        final float midX = w * 0.50f;
        final float midY = isLandscape ? h * 0.46f : h * 0.44f;
        doneBtnRect.set(midX - bw - bgap * 0.5f, midY - bh * 0.5f, midX - bgap * 0.5f, midY + bh * 0.5f);
        resetBtnRect.set(midX + bgap * 0.5f, midY - bh * 0.5f, midX + bw + bgap * 0.5f, midY + bh * 0.5f);
        showPresetBtn = isLandscape && scrVis[0] && scrVis[1];
        final float pw = 136f * dens, ph = 32f * dens;
        presetBtnRect.set(midX - pw * 0.5f, midY + bh * 0.5f + 10f * dens,
                midX + pw * 0.5f, midY + bh * 0.5f + 10f * dens + ph);
    }

    // R1214 / R1810: 现代带「推荐」刻度的拖动条
    private void drawSlider(Canvas c, RectF t, String label, float f, String value) {
        final float dens = getResources().getDisplayMetrics().density;
        final float recNorm;
        if (t == sizeTrack) {
            if (selectedKind == 1) {
                recNorm = (LayoutEditorHelper.SCR_SCALE_REC - LayoutEditorHelper.SCR_SCALE_MIN)
                        / (LayoutEditorHelper.SCR_SCALE_MAX - LayoutEditorHelper.SCR_SCALE_MIN);
            } else {
                recNorm = (LayoutEditorHelper.KEY_SCALE_REC - SIZE_MIN) / (SIZE_MAX - SIZE_MIN);
            }
        } else {
            recNorm = (LayoutEditorHelper.ALPHA_REC - ALPHA_MIN) / (ALPHA_MAX - ALPHA_MIN);
        }
        LayoutEditorHelper.drawMarkedSlider(c, t, label, f, recNorm, value, 0xFFF8FAFC, dens);
    }

    private int hitSlider(float y) {
        final float padY = 12f * getResources().getDisplayMetrics().density;
        if (y >= sizeTrack.top - padY && y <= sizeTrack.bottom + padY) return 1;
        if (selectedKind != 1 && y >= alphaTrack.top - padY && y <= alphaTrack.bottom + padY) return 2;
        return 0;
    }

    private void applySlider(int which, float x) {
        final RectF t = (which == 1) ? sizeTrack : alphaTrack;
        float f = (x - t.left) / Math.max(1f, (t.right - t.left));
        f = Math.max(0f, Math.min(1f, f));
        if (which == 1) {
            if (selectedKind == 1 && selectedIdx >= 0 && selectedIdx < 2) {
                // 调整当前选中屏幕的大小（含推荐值 100% 轻微磁吸）
                final float recNorm = (LayoutEditorHelper.SCR_SCALE_REC - LayoutEditorHelper.SCR_SCALE_MIN)
                        / (LayoutEditorHelper.SCR_SCALE_MAX - LayoutEditorHelper.SCR_SCALE_MIN);
                f = LayoutEditorHelper.snapToRecommended(f, recNorm);
                final LayoutEditorHelper.ScreenSlot s = curScreens().slots[selectedIdx];
                ensureScreenSlotInit(selectedIdx);
                s.scale = LayoutEditorHelper.SCR_SCALE_MIN
                        + (LayoutEditorHelper.SCR_SCALE_MAX - LayoutEditorHelper.SCR_SCALE_MIN) * f;
                syncScreenLayoutToNative();
            } else if (selectedKind == 2 && selectedIdx >= 0 && selectedIdx < 9) {
                // 调整当前选中按键的独立大小（含推荐值 1.00x 轻微磁吸）
                final float recNorm = (LayoutEditorHelper.KEY_SCALE_REC - SIZE_MIN) / (SIZE_MAX - SIZE_MIN);
                f = LayoutEditorHelper.snapToRecommended(f, recNorm);
                final LayoutEditorHelper.PadExtData ext = curPadExt();
                ext.scale[selectedIdx] = SIZE_MIN + (SIZE_MAX - SIZE_MIN) * f;
            } else if (selectedKind == 3 && selectedIdx >= 0 && selectedIdx < AdvancedControlsHelper.MAX_EXTRA && advCtrl != null) {
                final float recNorm = (LayoutEditorHelper.KEY_SCALE_REC - SIZE_MIN) / (SIZE_MAX - SIZE_MIN);
                f = LayoutEditorHelper.snapToRecommended(f, recNorm);
                advCtrl.extra[selectedIdx].scale = SIZE_MIN + (SIZE_MAX - SIZE_MIN) * f;
            } else {
                final float recNorm = (LayoutEditorHelper.KEY_SCALE_REC - SIZE_MIN) / (SIZE_MAX - SIZE_MIN);
                f = LayoutEditorHelper.snapToRecommended(f, recNorm);
                sizeK = SIZE_MIN + (SIZE_MAX - SIZE_MIN) * f;
                nativeSetPadScale(sizeK);
            }
        } else {
            final float recNorm = (LayoutEditorHelper.ALPHA_REC - ALPHA_MIN) / (ALPHA_MAX - ALPHA_MIN);
            f = LayoutEditorHelper.snapToRecommended(f, recNorm);
            alphaK = ALPHA_MIN + (ALPHA_MAX - ALPHA_MIN) * f;
        }
        invalidate();
    }

    private void ensureScreenSlotInit(int idx) {
        final LayoutEditorHelper.ScreenSlot s = curScreens().slots[idx];
        if (!s.enabled) {
            final int w = Math.max(1, getWidth()), h = Math.max(1, getHeight());
            if (scrVis[idx] && !scrRects[idx].isEmpty()) {
                s.cx = LayoutEditorHelper.clamp(scrRects[idx].centerX() / w, 0.05f, 0.95f);
                s.cy = LayoutEditorHelper.clamp(scrRects[idx].centerY() / h, 0.05f, 0.95f);
            }
            s.scale = 1.0f;
            s.enabled = true;
        }
    }

    private boolean validNorm(float nx, float ny) {
        return nx >= 0.03f && nx <= 0.97f && ny >= 0.03f && ny <= 0.97f;
    }

    private void applyCustomLayout(int w, int h) {
        final LayoutEditorHelper.PadExtData ext = curPadExt();
        final float defCx = dpadCx, defCy = dpadCy;
        if (ext.hasExtPos) {
            if (validNorm(ext.nx[0], ext.ny[0])) { dpadCx = ext.nx[0] * w; dpadCy = ext.ny[0] * h; }
            if (validNorm(ext.nx[1], ext.ny[1])) { ax = ext.nx[1] * w; ay = ext.ny[1] * h; }
            if (validNorm(ext.nx[2], ext.ny[2])) { bx = ext.nx[2] * w; by = ext.ny[2] * h; }
            if (validNorm(ext.nx[3], ext.ny[3])) { xx = ext.nx[3] * w; xy = ext.ny[3] * h; }
            if (validNorm(ext.nx[4], ext.ny[4])) { yx = ext.nx[4] * w; yy = ext.ny[4] * h; }
            if (validNorm(ext.nx[5], ext.ny[5])) {
                final float hw = keyBaseW[5] * 0.5f * ext.scale[5], hh = keyBaseH[5] * 0.5f * ext.scale[5];
                lRect.set(ext.nx[5] * w - hw, ext.ny[5] * h - hh, ext.nx[5] * w + hw, ext.ny[5] * h + hh);
            }
            if (validNorm(ext.nx[6], ext.ny[6])) {
                final float hw = keyBaseW[6] * 0.5f * ext.scale[6], hh = keyBaseH[6] * 0.5f * ext.scale[6];
                rRect.set(ext.nx[6] * w - hw, ext.ny[6] * h - hh, ext.nx[6] * w + hw, ext.ny[6] * h + hh);
            }
            if (validNorm(ext.nx[7], ext.ny[7])) {
                final float hw = keyBaseW[7] * 0.5f * ext.scale[7], hh = keyBaseH[7] * 0.5f * ext.scale[7];
                selectRect.set(ext.nx[7] * w - hw, ext.ny[7] * h - hh, ext.nx[7] * w + hw, ext.ny[7] * h + hh);
            }
            if (validNorm(ext.nx[8], ext.ny[8])) {
                final float hw = keyBaseW[8] * 0.5f * ext.scale[8], hh = keyBaseH[8] * 0.5f * ext.scale[8];
                startRect.set(ext.nx[8] * w - hw, ext.ny[8] * h - hh, ext.nx[8] * w + hw, ext.ny[8] * h + hh);
            }
        } else if (padCustom) {
            if (validNorm(padNx[0], padNy[0])) { dpadCx = padNx[0] * w; dpadCy = padNy[0] * h; }
            if (validNorm(padNx[1], padNy[1])) { ax = padNx[1] * w; ay = padNy[1] * h; }
            if (validNorm(padNx[2], padNy[2])) { bx = padNx[2] * w; by = padNy[2] * h; }
            if (validNorm(padNx[3], padNy[3])) { xx = padNx[3] * w; xy = padNy[3] * h; }
            if (validNorm(padNx[4], padNy[4])) { yx = padNx[4] * w; yy = padNy[4] * h; }
        }
        lastDpadDx = dpadCx - defCx;
        lastDpadDy = dpadCy - defCy;
    }
    private float lastDpadDx = 0, lastDpadDy = 0;

    // R1213 / R1810: 把当前按键几何写回归一化坐标（同步双写 padNx[0..4] + 当前方向 padExt[0..8]）
    private void captureCustomLayout() {
        final int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;
        padNx[0] = dpadCx / w; padNy[0] = dpadCy / h;
        padNx[1] = ax / w;     padNy[1] = ay / h;
        padNx[2] = bx / w;     padNy[2] = by / h;
        padNx[3] = xx / w;     padNy[3] = xy / h;
        padNx[4] = yx / w;     padNy[4] = yy / h;
        final LayoutEditorHelper.PadExtData ext = curPadExt();
        ext.nx[0] = padNx[0]; ext.ny[0] = padNy[0];
        ext.nx[1] = padNx[1]; ext.ny[1] = padNy[1];
        ext.nx[2] = padNx[2]; ext.ny[2] = padNy[2];
        ext.nx[3] = padNx[3]; ext.ny[3] = padNy[3];
        ext.nx[4] = padNx[4]; ext.ny[4] = padNy[4];
        ext.nx[5] = lRect.centerX() / w;      ext.ny[5] = lRect.centerY() / h;
        ext.nx[6] = rRect.centerX() / w;      ext.ny[6] = rRect.centerY() / h;
        ext.nx[7] = selectRect.centerX() / w; ext.ny[7] = selectRect.centerY() / h;
        ext.nx[8] = startRect.centerX() / w;  ext.ny[8] = startRect.centerY() / h;
    }

    void loadPadLayout() {
        padCustom = prefs.getBoolean("pad.custom", false);
        sizeK = prefs.getFloat("pad.size", 1f);
        alphaK = prefs.getFloat("pad.alpha", 0.75f);
        for (int i = 0; i < 5; i++) {
            padNx[i] = prefs.getFloat("pad.nx" + i, 0f);
            padNy[i] = prefs.getFloat("pad.ny" + i, 0f);
        }
        LayoutEditorHelper.decodeScreens(prefs.getString("layout.screens", ""), scrLand, scrPort);
        LayoutEditorHelper.decodePadExt(prefs.getString("layout.padExt", ""), padLand, padPort);
    }

    private void savePadLayout() {
        SharedPreferences.Editor ed = prefs.edit();
        ed.putBoolean("pad.custom", padCustom);
        ed.putFloat("pad.size", sizeK);
        ed.putFloat("pad.alpha", alphaK);
        for (int i = 0; i < 5; i++) {
            ed.putFloat("pad.nx" + i, padNx[i]);
            ed.putFloat("pad.ny" + i, padNy[i]);
        }
        ed.putString("layout.screens", LayoutEditorHelper.encodeScreens(scrLand, scrPort));
        ed.putString("layout.padExt", LayoutEditorHelper.encodePadExt(padLand, padPort));
        ed.apply();
    }

    private void resetPadLayout() {
        padCustom = false;
        sizeK = 1f;
        alphaK = 0.75f;
        curScreens().reset();
        curPadExt().reset();
        syncScreenLayoutToNative();
        nativeSetPadScale(sizeK);
        SharedPreferences.Editor ed = prefs.edit();
        ed.remove("pad.custom");
        ed.remove("pad.size");
        ed.remove("pad.alpha");
        for (int i = 0; i < 5; i++) {
            ed.remove("pad.nx" + i);
            ed.remove("pad.ny" + i);
        }
        ed.putString("layout.screens", LayoutEditorHelper.encodeScreens(scrLand, scrPort));
        ed.putString("layout.padExt", LayoutEditorHelper.encodePadExt(padLand, padPort));
        ed.apply();
        selectedKind = 0;
        host.toast(t("已恢复默认布局"));
        exitEditMode(false);
    }

    // ===== R1222: 两点校准 =====
    void startCalib() {
        calibStep = 1;
        invalidate();
    }

    // 输入变换：实际触点 -> 模拟器坐标
    private float tx(float x) { return x * calSx + calOx; }
    private float ty(float y) { return y * calSy + calOy; }

    // 期望坐标（靶标位置）
    private float expectX(int which) { return which == 1 ? getWidth() * 0.15f : getWidth() * 0.85f; }
    private float expectY(int which) { return which == 1 ? getHeight() * 0.15f : getHeight() * 0.85f; }

    private void calibTap(float x, float y) {
        if (calibStep == 1) {
            calA1x = x; calA1y = y;
            calibStep = 2;
            padCalibHint("点第二点（右下靶心）");
            invalidate();
            return;
        }
        // 第二点：解 scale / offset
        final float e1x = expectX(1), e1y = expectY(1);
        final float e2x = expectX(2), e2y = expectY(2);
        final float dxA = x - calA1x, dyA = y - calA1y;
        final float dxE = e2x - e1x, dyE = e2y - e1y;
        final float minSpanX = Math.max(20f, getWidth() * 0.25f);
        final float minSpanY = Math.max(20f, getHeight() * 0.25f);
        if (dxA < minSpanX || dyA < minSpanY) {
            padCalibHint("请按顺序点左上 → 右下靶心重试");
            calibStep = 1;
            invalidate();
            return;
        }
        calSx = dxE / dxA;
        calSy = dyE / dyA;
        // 夹在合理范围，防止误触导致画面完全对不上
        if (calSx < 0.2f) calSx = 0.2f;
        if (calSx > 5f) calSx = 5f;
        if (calSy < 0.2f) calSy = 0.2f;
        if (calSy > 5f) calSy = 5f;
        calOx = e1x - calA1x * calSx;
        calOy = e1y - calA1y * calSy;
        // R1851: 现代电容屏手指定点误差在正常范围内时自动归零为 1:1 恒等映射，避免虚拟按键命中区偏移
        if (Math.abs(calSx - 1f) < 0.15f && Math.abs(calSy - 1f) < 0.15f
                && Math.abs(calOx) < getWidth() * 0.08f && Math.abs(calOy) < getHeight() * 0.08f) {
            calSx = 1f; calSy = 1f; calOx = 0f; calOy = 0f;
        }
        calibStep = 0;
        saveCalib();
        padCalibHint("校准完成：scale " + String.format(java.util.Locale.US, "%.2f/%.2f", calSx, calSy));
        invalidate();
    }

    private void saveCalib() {
        prefs.edit()
             .putFloat("cal.sx", calSx).putFloat("cal.sy", calSy)
             .putFloat("cal.ox", calOx).putFloat("cal.oy", calOy)
             .apply();
        nativeSetTouchCalib((int) calOx, (int) calOy, calSx, calSy);
        host.onCalibDone();
    }

    void loadCalib() {
        calSx = prefs.getFloat("cal.sx", 1f);
        calSy = prefs.getFloat("cal.sy", 1f);
        calOx = prefs.getFloat("cal.ox", 0f);
        calOy = prefs.getFloat("cal.oy", 0f);
        // R1851: 自动修复旧版引导误触残留的极端漂移校准值，避免所有虚拟按键失灵
        if (calSx < 0.5f || calSx > 2.0f || calSy < 0.5f || calSy > 2.0f) {
            calSx = 1f; calSy = 1f; calOx = 0f; calOy = 0f;
            prefs.edit()
                 .putFloat("cal.sx", 1f).putFloat("cal.sy", 1f)
                 .putFloat("cal.ox", 0f).putFloat("cal.oy", 0f)
                 .apply();
        }
        nativeSetTouchCalib((int) calOx, (int) calOy, calSx, calSy);
    }

    int calOffsetX() { return Math.round(calOx); }
    int calOffsetY() { return Math.round(calOy); }

    // R1231: 抽屉里的 X± / Y± 真正下发到校准并落盘（此前是空操作）
    void nudgeOffset(float dx, float dy) {
        calOx += dx;
        calOy += dy;
        saveCalib();
        padCalibHint("校准：X" + (int) calOx + " Y" + (int) calOy);
        invalidate();
    }

    void resetCalib() {
        calSx = 1f; calSy = 1f; calOx = 0f; calOy = 0f;
        calibStep = 0;
        saveCalib();
        padCalibHint("已恢复默认校准");
        invalidate();
    }

    private void padCalibHint(String m) {
        host.toast(m);
    }

    // R1213 / R1810: 命中测试（编辑态用）—— 覆盖全部 9 个按键 + 双屏四角缩放柄 + 双屏主体
    // 返回码：0..8=按键, 100/101=屏幕0/1移动, 200..203=屏幕0四角, 204..207=屏幕1四角, -1=空白
    private int hitEntity(float x, float y) {
        final float dens = getResources().getDisplayMetrics().density;
        final LayoutEditorHelper.PadExtData ext = curPadExt();

        // 1) 若当前已选中某屏幕，优先检测其四个蓝白缩放圆柄（防止误拖成移动）
        if (selectedKind == 1 && selectedIdx >= 0 && selectedIdx < 2 && scrVis[selectedIdx]) {
            final RectF sr = scrRects[selectedIdx];
            final float hr = 24f * dens;
            final float[] hx = { sr.left, sr.right, sr.left, sr.right };
            final float[] hy = { sr.top, sr.top, sr.bottom, sr.bottom };
            for (int c = 0; c < 4; c++) {
                if (dist(x, y, hx[c], hy[c]) <= hr) {
                    return 200 + selectedIdx * 4 + c;
                }
            }
        }

        // 2) 检测当前机种可见的虚拟按键（十字键 / A / B / X / Y / L / R / SEL / START）
        if (dist(x, y, dpadCx, dpadCy) <= dpadR * 1.15f) return 0;
        final float[] bxA = { ax, bx, xx, yx };
        final float[] byA = { ay, by, xy, yy };
        final boolean[] bVis = { true, true, profile.showX, profile.showY };
        for (int i = 0; i < 4; i++) {
            if (!bVis[i]) continue;
            if (dist(x, y, bxA[i], byA[i]) <= btnR * ext.scale[i + 1] * 1.25f) return i + 1;
        }
        final float padHit = 10f * dens;
        final RectF[] pills = { lRect, rRect, selectRect, startRect };
        final boolean[] pVis = { profile.showL, profile.showR, profile.showSelect, profile.showStart };
        for (int i = 0; i < 4; i++) {
            if (!pVis[i]) continue;
            if (x >= pills[i].left - padHit && x <= pills[i].right + padHit
                    && y >= pills[i].top - padHit && y <= pills[i].bottom + padHit) {
                return 5 + i;
            }
        }

        // 2b) 检测可拖拽的自定义组合宏 / 悬浮快捷钮（300..303）
        if (advCtrl != null) {
            int ei = advCtrl.hitExtraAnyIndex(x, y, getWidth(), getHeight(), btnR);
            if (ei >= 0) return 300 + ei;
        }

        // 3) 检测双屏主体（若双屏重叠，优先命中较小或上层的屏幕）
        int hitScr = -1;
        float bestArea = Float.MAX_VALUE;
        for (int i = 0; i < 2; i++) {
            if (scrVis[i] && scrRects[i].contains(x, y)) {
                final float area = scrRects[i].width() * scrRects[i].height();
                if (area < bestArea) {
                    bestArea = area;
                    hitScr = i;
                }
            }
        }
        if (hitScr >= 0) return 100 + hitScr;
        return -1;
    }

    private void moveEntity(int idx, float x, float y) {
        final int w = getWidth(), h = getHeight();
        if (w <= 0 || h <= 0) return;

        // 屏幕四角拖拽实时缩放
        if (idx >= 200 && idx < 208) {
            final int sIdx = (idx - 200) / 4;
            if (sIdx < 0 || sIdx >= 2 || !scrVis[sIdx]) return;
            ensureScreenSlotInit(sIdx);
            final LayoutEditorHelper.ScreenSlot s = curScreens().slots[sIdx];
            final float curD = Math.max(16f, dist(x, y, s.cx * w, s.cy * h));
            final float ratio = curD / Math.max(16f, cornerBaseDist);
            s.scale = LayoutEditorHelper.clamp(cornerBaseScale * ratio,
                    LayoutEditorHelper.SCR_SCALE_MIN, LayoutEditorHelper.SCR_SCALE_MAX);
            syncScreenLayoutToNative();
            invalidate();
            return;
        }

        // 屏幕主体自由拖动位置
        if (idx == 100 || idx == 101) {
            final int sIdx = idx - 100;
            ensureScreenSlotInit(sIdx);
            final LayoutEditorHelper.ScreenSlot s = curScreens().slots[sIdx];
            final float nx = Math.max(0.02f, Math.min(0.98f, (x + dragOffX) / w));
            final float ny = Math.max(0.02f, Math.min(0.98f, (y + dragOffY) / h));
            s.cx = nx;
            s.cy = ny;
            syncScreenLayoutToNative();
            invalidate();
            return;
        }

        // 300..303: R1844 自定义组合宏与悬浮快捷钮自由拖动
        if (idx >= 300 && idx < 300 + AdvancedControlsHelper.MAX_EXTRA && advCtrl != null) {
            final int ei = idx - 300;
            advCtrl.extra[ei].nx = Math.max(0.05f, Math.min(0.95f, x / w));
            advCtrl.extra[ei].ny = Math.max(0.05f, Math.min(0.95f, y / h));
            invalidate();
            return;
        }

        // 全部 9 个虚拟按键自由拖动位置（保留 padNx[0..4] 兼容）
        if (idx >= 0 && idx < 9) {
            final LayoutEditorHelper.PadExtData ext = curPadExt();
            if (!ext.hasExtPos) {
                captureCustomLayout();
                ext.hasExtPos = true;
            }
            float nx = Math.max(0.02f, Math.min(0.98f, x / w));
            float ny = Math.max(0.02f, Math.min(0.98f, y / h));
            ext.nx[idx] = nx;
            ext.ny[idx] = ny;
            if (idx < 5) {
                padNx[idx] = nx;
                padNy[idx] = ny;
            }
            padCustom = true;
            invalidate();
        }
    }

    private String selectedTargetLabel() {
        if (selectedKind == 1) {
            return (selectedIdx == 0 ? "上屏" : "下屏") + "大小";
        }
        if (selectedKind == 2) {
            final String[] names = { "方向键", "A 键", "B 键", "X 键", "Y 键", "L 键", "R 键", "SEL", "START" };
            if (selectedIdx >= 0 && selectedIdx < names.length) return names[selectedIdx] + "大小";
        }
        if (selectedKind == 3) {
            return "自定义钮 #" + (selectedIdx + 1) + "大小";
        }
        return "按键大小";
    }

    @Override
    protected void onDraw(Canvas c) {
        if (layoutEdit || (advCtrl != null && advCtrl.hasActiveBezel())) refreshNativeScreenRects();
        reflow();
        if (advCtrl != null && advCtrl.hasActiveBezel()) {
            advCtrl.drawBezelOutsideScreens(c, getWidth(), getHeight(), scrRects, scrVis);
        }
        if (calibStep != 0) {
            PadCanvasRenderer.drawCalibTargets(c, calibStep, uiFg,
                    expectX(1), expectY(1), expectX(2), expectY(2));
        }

        final float dens = getResources().getDisplayMetrics().density;
        final LayoutEditorHelper.PadExtData ext = curPadExt();

        if (layoutEdit) {
            final LayoutEditorHelper.ScreenOrientData sd = curScreens();
            for (int i = 0; i < 2; i++) {
                if (!scrVis[i]) continue;
                final String sn = (i == 0) ? (scrVis[1] ? "上屏" : "主屏") : "下屏";
                final boolean sel = (selectedKind == 1 && selectedIdx == i);
                LayoutEditorHelper.drawScreenFrame(c, scrRects[i], sn, sel, sd.slots[i].scale, dens);
            }
        }

        final int baseFillAlpha = Math.max(40, Math.min(210, (int) (136 * alphaK)));
        final int rimAlpha = Math.max(70, Math.min(240, (int) (178 * alphaK)));
        final int txtAlpha = Math.max(120, Math.min(255, (int) (235 * alphaK)));
        final int activeMask = mask | host.hwMask();
        final float strokeW = Math.max(2f, btnR * 0.052f);

        // 1) 左侧操控区：四瓣清透水滴十字键 或 原位磨砂虚拟摇杆
        final boolean dpadSel = layoutEdit && selectedKind == 2 && selectedIdx == 0;
        if (useStickNow()) {
            CorePadProfile.drawVirtualStick(c, dpadCx, dpadCy, dpadR,
                    stickKnobNx, stickKnobNy, stickPointerId >= 0,
                    baseFillAlpha, rimAlpha, dpadSel, strokeW);
        } else {
            LayoutEditorHelper.drawPetalDpad(c, dpadCx, dpadCy, dpadR, activeMask,
                    K_UP, K_DOWN, K_LEFT, K_RIGHT, baseFillAlpha, rimAlpha, dpadSel, strokeW);
        }

        // 2) 分机种动作键（ABXY，可选本地自定义按键皮肤贴图）
        PadCanvasRenderer.drawActionButtons(c, p, profile,
                new float[] { ax, bx, xx, yx }, new float[] { ay, by, xy, yy },
                btnR, ext.scale, new int[] { K_A, K_B, K_X, K_Y },
                activeMask, turboMask, layoutEdit, selectedKind, selectedIdx,
                baseFillAlpha, rimAlpha, txtAlpha, strokeW,
                advCtrl != null ? advCtrl.activeButtonSkin() : null);

        // 3) 弧面 L / R 肩键 + SELECT / START 胶囊
        if (profile.showL) {
            LayoutEditorHelper.drawShoulderKey(c, lRect, profile.labelL, true,
                    (activeMask & K_L) != 0, layoutEdit && selectedKind == 2 && selectedIdx == 5,
                    baseFillAlpha, rimAlpha, txtAlpha, strokeW);
        }
        if (profile.showR) {
            LayoutEditorHelper.drawShoulderKey(c, rRect, profile.labelR, false,
                    (activeMask & K_R) != 0, layoutEdit && selectedKind == 2 && selectedIdx == 6,
                    baseFillAlpha, rimAlpha, txtAlpha, strokeW);
        }
        PadCanvasRenderer.drawSelectStartPills(c, p, profile, selectRect, startRect,
                K_SELECT, K_START, activeMask, layoutEdit, selectedKind, selectedIdx,
                baseFillAlpha, rimAlpha, txtAlpha, strokeW);
        if (advCtrl != null) {
            advCtrl.drawExtraButtons(c, p, getWidth(), getHeight(), btnR, activeMask,
                    layoutEdit, selectedKind, selectedIdx, baseFillAlpha, rimAlpha, txtAlpha, strokeW);
        }

        // 4) 编辑态顶层浮控 UI
        if (layoutEdit) {
            final boolean resetArmed = resetArmMs > 0L && (System.currentTimeMillis() - resetArmMs) < 3200L;
            if (!resetArmed && resetArmMs > 0L) resetArmMs = 0L;
            PadCanvasRenderer.drawEditBannerAndPanel(c, p, getWidth(), dens, uiBarBg, uiFg,
                    doneBtnRect, resetBtnRect, resetArmed, showPresetBtn, presetBtnRect,
                    sizeTrack, alphaTrack, selectedKind);
            if (selectedKind == 1 && selectedIdx >= 0 && selectedIdx < 2) {
                final float sc = curScreens().slots[selectedIdx].scale;
                final float norm = (sc - LayoutEditorHelper.SCR_SCALE_MIN)
                        / (LayoutEditorHelper.SCR_SCALE_MAX - LayoutEditorHelper.SCR_SCALE_MIN);
                drawSlider(c, sizeTrack, selectedTargetLabel(), norm, PadCanvasRenderer.formatPercent(sc));
            } else {
                final float curS = (selectedKind == 2 && selectedIdx >= 0 && selectedIdx < 9)
                        ? ext.scale[selectedIdx]
                        : ((selectedKind == 3 && selectedIdx >= 0 && selectedIdx < AdvancedControlsHelper.MAX_EXTRA && advCtrl != null)
                            ? advCtrl.extra[selectedIdx].scale : sizeK);
                drawSlider(c, sizeTrack, selectedTargetLabel(),
                        (curS - SIZE_MIN) / (SIZE_MAX - SIZE_MIN), PadCanvasRenderer.formatScaleX(curS));
                drawSlider(c, alphaTrack, "透明度",
                        (alphaK - ALPHA_MIN) / (ALPHA_MAX - ALPHA_MIN), PadCanvasRenderer.formatPercent(alphaK));
            }
        }

        if (showDot && lastX > 0) {
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(3f);
            p.setColor(0xCC38BDF8);
            c.drawCircle(lastX, lastY, 22f, p);
            p.setStyle(Paint.Style.FILL);
        }
    }

    private float dist(float x1, float y1, float x2, float y2) {
        float dx = x1 - x2, dy = y1 - y2;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }

    private boolean isInDpadZone(float x, float y) {
        return dist(x, y, dpadCx, dpadCy) <= dpadR * 1.18f;
    }

    private int hitNonDpad(float x, float y) {
        final LayoutEditorHelper.PadExtData ext = curPadExt();
        // R1851: ABXY 最近中心裁决，大号缩放按键相邻时不互相抢占
        int bestK = 0;
        float bestD = Float.MAX_VALUE;
        float dA = dist(x, y, ax, ay);
        if (dA < btnR * ext.scale[1] * 1.3f && dA < bestD) { bestD = dA; bestK = K_A; }
        float dB = dist(x, y, bx, by);
        if (dB < btnR * ext.scale[2] * 1.3f && dB < bestD) { bestD = dB; bestK = K_B; }
        if (profile.showX) {
            float dX = dist(x, y, xx, xy);
            if (dX < btnR * ext.scale[3] * 1.3f && dX < bestD) { bestD = dX; bestK = K_X; }
        }
        if (profile.showY) {
            float dY = dist(x, y, yx, yy);
            if (dY < btnR * ext.scale[4] * 1.3f && dY < bestD) { bestD = dY; bestK = K_Y; }
        }
        if (bestK != 0) return bestK;
        // R1851: L/R/START/SELECT 增加 10dp 容错热区，避免窄胶囊难以按中
        final float padHit = 10f * getResources().getDisplayMetrics().density;
        if (profile.showL && x >= lRect.left - padHit && x <= lRect.right + padHit
                && y >= lRect.top - padHit && y <= lRect.bottom + padHit) return K_L;
        if (profile.showR && x >= rRect.left - padHit && x <= rRect.right + padHit
                && y >= rRect.top - padHit && y <= rRect.bottom + padHit) return K_R;
        if (profile.showStart && x >= startRect.left - padHit && x <= startRect.right + padHit
                && y >= startRect.top - padHit && y <= startRect.bottom + padHit) return K_START;
        if (profile.showSelect && x >= selectRect.left - padHit && x <= selectRect.right + padHit
                && y >= selectRect.top - padHit && y <= selectRect.bottom + padHit) return K_SELECT;
        if (advCtrl != null) {
            int cm = advCtrl.hitExtraComboMask(x, y, getWidth(), getHeight(), btnR);
            if (cm != 0) return cm;
        }
        return 0;
    }

    private int hit(float x, float y) {
        reflow();
        if (isInDpadZone(x, y)) {
            return CorePadProfile.resolve8WayMask(x - dpadCx, y - dpadCy, dpadR,
                    useStickNow() ? 0.22f : 0.24f, K_UP, K_DOWN, K_LEFT, K_RIGHT);
        }
        return hitNonDpad(x, y);
    }

    // R1819: 真正多点触控重算（左手搓 8 向十字键/摇杆 + 右手同时按 A/B/X/Y/L/R，彻底修复旧版双指误拦截）
    private boolean hasAnyControlPointer(MotionEvent e, int ignoreIdx) {
        reflow();
        final int cnt = e.getPointerCount();
        for (int i = 0; i < cnt; i++) {
            if (i == ignoreIdx) continue;
            final int pid = e.getPointerId(i);
            final float cx = tx(e.getX(i)), cy = ty(e.getY(i));
            if (pid == stickPointerId || isInDpadZone(cx, cy) || hitNonDpad(cx, cy) != 0
                    || (advCtrl != null && advCtrl.hitExtraHotkeyIndex(cx, cy, getWidth(), getHeight(), btnR) >= 0)) {
                return true;
            }
        }
        return false;
    }

    private int recomputeMultiTouch(MotionEvent e, int ignoreIdx, float[] outTouchPt) {
        reflow();
        int newMask = 0;
        boolean stickSeen = false;
        boolean touchSeen = false;
        final int cnt = e.getPointerCount();
        final float dz = useStickNow() ? 0.22f : 0.24f;
        for (int i = 0; i < cnt; i++) {
            if (i == ignoreIdx) continue;
            final int pid = e.getPointerId(i);
            final float rawX = e.getX(i), rawY = e.getY(i);
            final float cx = tx(rawX), cy = ty(rawY);
            if (pid == stickPointerId || (stickPointerId < 0 && isInDpadZone(cx, cy))) {
                stickPointerId = pid;
                stickSeen = true;
                final float dx = cx - dpadCx, dy = cy - dpadCy;
                final float rSafe = Math.max(1f, dpadR);
                float nx = dx / rSafe, ny = dy / rSafe;
                final float mag = (float) Math.sqrt(nx * nx + ny * ny);
                if (mag > 1f) { nx /= mag; ny /= mag; }
                stickKnobNx = nx;
                stickKnobNy = ny;
                newMask |= CorePadProfile.resolve8WayMask(dx, dy, rSafe, dz,
                        K_UP, K_DOWN, K_LEFT, K_RIGHT);
            } else {
                final int k = hitNonDpad(cx, cy);
                if (k != 0) {
                    newMask |= k;
                } else if (!touchSeen && outTouchPt != null) {
                    touchSeen = true;
                    outTouchPt[0] = rawX;
                    outTouchPt[1] = rawY;
                }
            }
        }
        if (!stickSeen) {
            stickPointerId = -1;
            stickKnobNx = 0f;
            stickKnobNy = 0f;
        }
        return newMask;
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        final int action = e.getActionMasked();
        // ===== R1222: 校准态优先于一切 =====
        if (calibStep != 0) {
            if (action == MotionEvent.ACTION_DOWN) {
                calibTap(e.getX(), e.getY());
            }
            return true;
        }

        // ===== R1213: 布局编辑态 =====
        if (layoutEdit) {
            if (action == MotionEvent.ACTION_DOWN) {
                final float ex = e.getX(), ey = e.getY();
                // 1) 中央「完成」「重置」「左大右小」操作胶囊最优先
                if (doneBtnRect.contains(ex, ey)) {
                    resetArmMs = 0L;
                    exitEditMode(true);
                    return true;
                }
                if (resetBtnRect.contains(ex, ey)) {
                    final long nowMs = System.currentTimeMillis();
                    if (resetArmMs > 0L && (nowMs - resetArmMs) < 3200L) {
                        resetArmMs = 0L;
                        resetPadLayout();
                    } else {
                        resetArmMs = nowMs;
                        host.toast(t("再次点击「重置」以恢复全部默认布局"));
                        invalidate();
                    }
                    return true;
                }
                if (resetArmMs > 0L) {
                    resetArmMs = 0L;
                    invalidate();
                }
                if (showPresetBtn && presetBtnRect.contains(ex, ey)) {
                    LayoutEditorHelper.applyLeftBigRightSmallPreset(curScreens());
                    syncScreenLayoutToNative();
                    savePadLayout();
                    selectedKind = 1;
                    selectedIdx = 0;
                    host.toast(t("已套用左大右小布局"));
                    invalidate();
                    return true;
                }
                // 2) R1214: 滑轨优先于实体命中
                final int sl = hitSlider(ey);
                if (sl != 0) {
                    sliderDrag = sl;
                    applySlider(sl, ex);
                    return true;
                }
                // 3) 命中屏幕四角 / 按键 / 屏幕主体并自动高亮选中
                final int ent = hitEntity(ex, ey);
                if (ent >= 0) {
                    dragIdx = ent;
                    if (ent >= 200 && ent < 208) {
                        final int sIdx = (ent - 200) / 4;
                        selectedKind = 1;
                        selectedIdx = sIdx;
                        ensureScreenSlotInit(sIdx);
                        final LayoutEditorHelper.ScreenSlot s = curScreens().slots[sIdx];
                        cornerBaseDist = Math.max(16f, dist(ex, ey, s.cx * getWidth(), s.cy * getHeight()));
                        cornerBaseScale = s.scale;
                    } else if (ent == 100 || ent == 101) {
                        final int sIdx = ent - 100;
                        selectedKind = 1;
                        selectedIdx = sIdx;
                        ensureScreenSlotInit(sIdx);
                        final LayoutEditorHelper.ScreenSlot s = curScreens().slots[sIdx];
                        dragOffX = s.cx * getWidth() - ex;
                        dragOffY = s.cy * getHeight() - ey;
                    } else if (ent >= 300 && ent < 300 + AdvancedControlsHelper.MAX_EXTRA) {
                        selectedKind = 3;
                        selectedIdx = ent - 300;
                    } else {
                        selectedKind = 2;
                        selectedIdx = ent;
                    }
                    invalidate();
                    return true;
                }
                // 4) 点击空白处取消单项选中，长按=保存退出，双击=恢复默认
                selectedKind = 0;
                pressX = ex; pressY = ey;
                postDelayed(lpSaveExit, 600);
                if (System.currentTimeMillis() - lastBlankUp < 320) {
                    removeCallbacks(lpSaveExit);
                    resetPadLayout();
                }
                invalidate();
                return true;
            }
            if (action == MotionEvent.ACTION_MOVE) {
                if (sliderDrag != 0) {
                    applySlider(sliderDrag, e.getX());
                    return true;
                }
                if (dragIdx >= 0) {
                    moveEntity(dragIdx, e.getX(), e.getY());
                    return true;
                }
            }
            if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
                removeCallbacks(lpSaveExit);
                if (sliderDrag != 0) {
                    savePadLayout();
                    if (selectedKind == 3 && advCtrl != null) advCtrl.saveConfig();
                    sliderDrag = 0;
                } else if (dragIdx >= 0) {
                    if (dragIdx >= 300 && advCtrl != null) {
                        advCtrl.saveConfig();
                    } else {
                        captureCustomLayout();
                        savePadLayout();
                    }
                    dragIdx = -1;
                } else {
                    lastBlankUp = System.currentTimeMillis();
                }
                invalidate();
                return true;
            }
            return true;
        }

        // R1819 修复遗留 R1274 多点触控截断缺陷：仅当双指全落在空白/画面区（未按任何按键/摇杆）时才交由双指缩放，
        // 彻底打通「左手移动 + 右手同时按 A/B/X/Y/L/R」真多点同时操控！
        final boolean anyCtrl = hasAnyControlPointer(e, -1);
        if (!anyCtrl) {
            scaleDet.onTouchEvent(e);
            if (e.getPointerCount() >= 2) {
                removeCallbacks(lpEnterEdit);
                return true;
            }
            // R1274c: 空白/画面区双击 = 重置缩放
            if (gestureDet == null) {
                gestureDet = new GestureDetector(getContext(),
                        new GestureDetector.SimpleOnGestureListener() {
                    @Override public boolean onDoubleTap(MotionEvent ev) {
                        zoom = 1.0f;
                        nativeSetZoom(1.0f);
                        invalidate();
                        return true;
                    }
                });
            }
            gestureDet.onTouchEvent(e);
        }

        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            final int idx = (action == MotionEvent.ACTION_POINTER_DOWN) ? e.getActionIndex() : 0;
            final float x = e.getX(idx), y = e.getY(idx);
            final int k = hit(tx(x), ty(y));   // R1222: 命中用校准后坐标
            if (k != 0) {
                removeCallbacks(lpEnterEdit);
                removeCallbacks(delayedKeyRelease);
                keyDownMs = android.os.SystemClock.uptimeMillis();
                final int prevMask = mask;
                mask |= k;
                mask = recomputeMultiTouch(e, -1, null) | k;
                if ((mask & ~prevMask) != 0) vibrateKey();
                finishKeys();
                invalidate();
            } else if (isInDpadZone(tx(x), ty(y))) {
                removeCallbacks(lpEnterEdit);
                removeCallbacks(delayedKeyRelease);
                keyDownMs = android.os.SystemClock.uptimeMillis();
                mask = recomputeMultiTouch(e, -1, null);
                finishKeys();
                invalidate();
            } else if (advCtrl != null && advCtrl.hitExtraHotkeyIndex(tx(x), ty(y), getWidth(), getHeight(), btnR) >= 0) {
                removeCallbacks(lpEnterEdit);
                int hi = advCtrl.hitExtraHotkeyIndex(tx(x), ty(y), getWidth(), getHeight(), btnR);
                host.onTriggerExtraHotkey(advCtrl.extra[hi].action);
                invalidate();
            } else {
                // R1274: 开了「滑动=方向」就不发触摸坐标（否则两者互相干扰）
                if (prefs.getBoolean("pad.swipeDir", false)) {
                    swipeX = x; swipeY = y; swipeMask = 0;
                    return true;
                }
                removeCallbacks(delayedTouchRelease);
                nativeSetTouch((int) tx(x), (int) ty(y), true);   // R1222
                touched = true;
                lastX = x;
                lastY = y;
                if (showDot) invalidate();
                // R1213: 空白处单指长按 600ms → 进入布局编辑
                if (e.getPointerCount() == 1) {
                    pressX = x; pressY = y;
                    postDelayed(lpEnterEdit, 600);
                }
            }
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE && swipeX >= 0) {
            // R1274: 滑动 → 方向键（阈值 28dp，按位移主轴判定）
            final float dx = e.getX(0) - swipeX, dy = e.getY(0) - swipeY;
            final float th = 28 * getResources().getDisplayMetrics().density;
            int nm = 0;
            if (Math.abs(dx) > th || Math.abs(dy) > th) {
                if (Math.abs(dx) > Math.abs(dy)) {
                    nm = (dx > 0) ? K_RIGHT : K_LEFT;
                } else {
                    nm = (dy > 0) ? K_DOWN : K_UP;
                }
            }
            if (nm != swipeMask) {
                mask &= ~swipeMask;
                mask |= nm;
                swipeMask = nm;
                finishKeys();
                invalidate();
            }
            return true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) {
            if (swipeX >= 0) {
                // R1274: 抬手清掉滑动产生的方向
                mask &= ~swipeMask;
                swipeMask = 0;
                swipeX = swipeY = -1;
                finishKeys();
                invalidate();
            }
            stickPointerId = -1;
            stickKnobNx = 0f;
            stickKnobNy = 0f;
            // R1851: 修复旧版不可取消的 90ms 释放拖尾吞连点/误杀下一次触摸问题：
            // 仅保证从按下起至少保持 2 帧(36ms)，正常点按抬手即刻释放并生成清晰边沿
            removeCallbacks(lpEnterEdit);
            removeCallbacks(delayedKeyRelease);
            removeCallbacks(delayedTouchRelease);
            final int keep = mask;
            mask = 0;
            final long heldMs = android.os.SystemClock.uptimeMillis() - keyDownMs;
            final long holdRem = (keep != 0 && heldMs < 36L) ? (36L - heldMs) : 0L;
            if (holdRem > 0L) {
                postDelayed(delayedKeyRelease, holdRem);
            } else {
                finishKeys();   // R1223: 释放后仍要与实体键合成
            }
            if (touched) {
                postDelayed(delayedTouchRelease, 36L);
            } else {
                nativeSetTouch(0, 0, false);
            }
            touched = false;
            invalidate();
            return true;
        }
        if (action == MotionEvent.ACTION_POINTER_UP) {
            removeCallbacks(delayedKeyRelease);
            final int upIdx = e.getActionIndex();
            final float[] tpt = { -1f, -1f };
            mask = recomputeMultiTouch(e, upIdx, tpt);
            if (tpt[0] < 0f && touched) {
                removeCallbacks(delayedTouchRelease);
                touched = false;
                nativeSetTouch(0, 0, false);
            }
            finishKeys();   // R1223: 并集
            invalidate();
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            final float[] tpt = { -1f, -1f };
            final int prevMask = mask;
            mask = recomputeMultiTouch(e, -1, tpt);
            if (mask != prevMask) {
                removeCallbacks(delayedKeyRelease);
                finishKeys();
            }
            if (tpt[0] >= 0f) {
                removeCallbacks(delayedTouchRelease);
                if (Math.abs(tpt[0] - pressX) > 18f || Math.abs(tpt[1] - pressY) > 18f) {
                    removeCallbacks(lpEnterEdit);
                }
                nativeSetTouch((int) tx(tpt[0]), (int) ty(tpt[1]), true);
                touched = true;
                lastX = tpt[0];
                lastY = tpt[1];
            }
            invalidate();
            return true;
        }
        return true;
    }
}
