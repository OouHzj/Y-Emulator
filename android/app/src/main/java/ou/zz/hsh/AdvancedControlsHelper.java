package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.net.Uri;
import android.text.InputType;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Locale;

// R1844: 高级操控与外观中心（组合宏按键 / 可拖拽悬浮快捷钮 / 多套命名布局方案 / 5-30Hz 按住或开关连发 / 本地图片按键皮肤与纯平背景边框，零块注释）
final class AdvancedControlsHelper {

    static final int REQ_IMPORT_SKIN = 7301;
    static final int REQ_IMPORT_BEZEL = 7302;
    static final int MAX_EXTRA = 4;
    static final int MAX_LAYOUT_PRESETS = 6;

    static final int ACT_COMBO = 0;
    static final int ACT_QUICK_SAVE = 1;
    static final int ACT_QUICK_LOAD = 2;
    static final int ACT_FAST_FWD = 3;
    static final int ACT_REWIND = 4;
    static final int ACT_NDS_LID = 5;
    static final int ACT_NDS_MIC = 6;
    static final int ACT_SWAP_SCR = 7;
    static final int ACT_TURBO_TOG = 8;

    private static final int K_A = 1 << 0, K_B = 1 << 1, K_R = 1 << 8, K_L = 1 << 9, K_X = 1 << 10, K_Y = 1 << 11;
    private static final int[] HZ_TIERS = { 5, 8, 10, 15, 20, 30 };
    private static final float[] BEZEL_ALPHAS = { 0.35f, 0.60f, 0.85f, 1.00f };

    // 12 套预设选项：前 4 项为常用多键组合宏，后 8 项为悬浮快捷动作
    private static final int[] PRESET_ACT = {
            ACT_COMBO, ACT_COMBO, ACT_COMBO, ACT_COMBO,
            ACT_QUICK_SAVE, ACT_QUICK_LOAD, ACT_FAST_FWD, ACT_REWIND,
            ACT_NDS_LID, ACT_NDS_MIC, ACT_SWAP_SCR, ACT_TURBO_TOG
    };
    private static final int[] PRESET_MASK = {
            K_A | K_B, K_L | K_R, K_X | K_Y, K_L | K_R | K_A | K_B,
            0, 0, 0, 0, 0, 0, 0, 0
    };
    private static final String[] PRESET_LABEL = {
            "A+B", "L+R", "X+Y", "LRAB",
            "快存", "快读", "快进", "倒带",
            "合盖", "吹麦", "换屏", "连发锁"
    };

    static final class ExtraBtn {
        boolean enabled = false;
        int action = ACT_COMBO;
        int keyMask = K_A | K_B;
        String label = "A+B";
        float nx = 0.14f;
        float ny = 0.34f;
        float scale = 1.0f;
    }

    interface Host {
        Activity activity();
        File filesDir();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        String exportCurrentLayoutSnapshot();
        boolean applyLayoutSnapshot(String encoded);
        void onControlsVisualChanged();
        void onTurboConfigChanged();
        void onTriggerHotkey(int action);
    }

    private final Host host;
    private AlertDialog dlg = null;
    private int activeTab = 0;

    int turboHz = 10;
    boolean turboToggleMode = false;
    boolean turboToggleArmed = false;
    boolean btnSkinEnabled = false;
    boolean bezelEnabled = false;
    float bezelAlpha = 0.85f;
    final ExtraBtn[] extra = new ExtraBtn[MAX_EXTRA];

    private Bitmap btnSkinBmp = null;
    private Bitmap bezelBmp = null;
    private final Path bezelClipPath = new Path();
    private final Paint imgPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    private final RectF tmpDst = new RectF();

    AdvancedControlsHelper(Host host) {
        this.host = host;
        final float[] defX = { 0.14f, 0.86f, 0.14f, 0.86f };
        final float[] defY = { 0.34f, 0.34f, 0.48f, 0.48f };
        final int[] defPreset = { 0, 1, 4, 6 };
        for (int i = 0; i < MAX_EXTRA; i++) {
            ExtraBtn b = new ExtraBtn();
            b.enabled = false;
            b.action = PRESET_ACT[defPreset[i]];
            b.keyMask = PRESET_MASK[defPreset[i]];
            b.label = PRESET_LABEL[defPreset[i]];
            b.nx = defX[i];
            b.ny = defY[i];
            b.scale = 1.0f;
            extra[i] = b;
        }
        loadConfig();
        reloadBitmaps();
    }

    private File ctrlDir() {
        File d = new File(host.filesDir(), "controls");
        if (!d.exists()) d.mkdirs();
        return d;
    }

    private File layoutDir() {
        File d = new File(ctrlDir(), "layouts");
        if (!d.exists()) d.mkdirs();
        return d;
    }

    private File cfgFile() { return new File(ctrlDir(), "advanced.cfg"); }
    private File skinFile() { return new File(ctrlDir(), "skin_btn.png"); }
    private File bezelFile() { return new File(ctrlDir(), "bezel.png"); }

    boolean hasActiveBezel() {
        return bezelEnabled && bezelBmp != null && !bezelBmp.isRecycled();
    }

    Bitmap activeButtonSkin() {
        return (btnSkinEnabled && btnSkinBmp != null && !btnSkinBmp.isRecycled()) ? btnSkinBmp : null;
    }

    boolean hasAnyEnabledExtra() {
        for (int i = 0; i < MAX_EXTRA; i++) {
            if (extra[i].enabled) return true;
        }
        return false;
    }

    void toggleTurboArmed() {
        if (!turboToggleMode) {
            turboToggleMode = true;
            turboToggleArmed = true;
            saveConfig();
        } else {
            turboToggleArmed = !turboToggleArmed;
        }
        host.onTurboConfigChanged();
        host.toast(turboToggleArmed ? host.t("连发开关锁已启动（免按住持续连发）") : host.t("连发开关锁已停止"));
    }

    void resetRuntimeOnRomSwitch() {
        turboToggleArmed = false;
        host.onTurboConfigChanged();
    }

    private static float clamp(float v, float lo, float hi) {
        if (Float.isNaN(v) || Float.isInfinite(v)) return lo;
        return Math.max(lo, Math.min(hi, v));
    }

    void saveConfig() {
        StringBuilder sb = new StringBuilder();
        sb.append("turbo_hz=").append(turboHz).append('\n');
        sb.append("turbo_toggle=").append(turboToggleMode ? 1 : 0).append('\n');
        sb.append("skin_on=").append(btnSkinEnabled ? 1 : 0).append('\n');
        sb.append("bezel_on=").append(bezelEnabled ? 1 : 0).append('\n');
        sb.append(String.format(Locale.US, "bezel_alpha=%.3f\n", bezelAlpha));
        for (int i = 0; i < MAX_EXTRA; i++) {
            ExtraBtn b = extra[i];
            String safeLbl = (b.label != null ? b.label : "M").replace(",", "").replace("\n", "").replace("|", "");
            if (safeLbl.length() > 12) safeLbl = safeLbl.substring(0, 12);
            sb.append(String.format(Locale.US, "btn%d=%d,%d,%d,%.4f,%.4f,%.3f,%s\n",
                    i, b.enabled ? 1 : 0, b.action, b.keyMask & 0x0FFF,
                    clamp(b.nx, 0.05f, 0.95f), clamp(b.ny, 0.05f, 0.95f),
                    clamp(b.scale, 0.6f, 1.6f), safeLbl));
        }
        writeUtf8Atomic(cfgFile(), sb.toString());
    }

    private void loadConfig() {
        File f = cfgFile();
        if (!f.exists()) return;
        BufferedReader br = null;
        try {
            br = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8));
            String line;
            while ((line = br.readLine()) != null) {
                line = line.trim();
                if (line.length() == 0 || line.startsWith("#")) continue;
                int eq = line.indexOf('=');
                if (eq <= 0) continue;
                String k = line.substring(0, eq).trim();
                String v = line.substring(eq + 1).trim();
                if ("turbo_hz".equals(k)) {
                    turboHz = Math.max(5, Math.min(30, parseIntSafe(v, 10)));
                } else if ("turbo_toggle".equals(k)) {
                    turboToggleMode = parseIntSafe(v, 0) != 0;
                } else if ("skin_on".equals(k)) {
                    btnSkinEnabled = parseIntSafe(v, 0) != 0;
                } else if ("bezel_on".equals(k)) {
                    bezelEnabled = parseIntSafe(v, 0) != 0;
                } else if ("bezel_alpha".equals(k)) {
                    bezelAlpha = clamp(parseFloatSafe(v, 0.85f), 0.15f, 1.0f);
                } else if (k.length() == 4 && k.startsWith("btn")) {
                    int idx = k.charAt(3) - '0';
                    if (idx >= 0 && idx < MAX_EXTRA) {
                        String[] fs = v.split(",", -1);
                        if (fs.length >= 6) {
                            ExtraBtn b = extra[idx];
                            b.enabled = parseIntSafe(fs[0], 0) != 0;
                            int act = parseIntSafe(fs[1], 0);
                            b.action = (act >= 0 && act <= ACT_TURBO_TOG) ? act : ACT_COMBO;
                            b.keyMask = parseIntSafe(fs[2], 0) & 0x0FFF;
                            b.nx = clamp(parseFloatSafe(fs[3], b.nx), 0.05f, 0.95f);
                            b.ny = clamp(parseFloatSafe(fs[4], b.ny), 0.05f, 0.95f);
                            b.scale = clamp(parseFloatSafe(fs[5], 1.0f), 0.6f, 1.6f);
                            if (fs.length >= 7 && fs[6].length() > 0) b.label = fs[6];
                        }
                    }
                }
            }
        } catch (Throwable ignored) {
        } finally {
            try { if (br != null) br.close(); } catch (Throwable ignored) { }
        }
    }

    private void reloadBitmaps() {
        try {
            if (btnSkinBmp != null) { btnSkinBmp.recycle(); btnSkinBmp = null; }
            File sf = skinFile();
            if (sf.exists() && sf.length() > 0L) {
                Bitmap raw = BitmapFactory.decodeFile(sf.getAbsolutePath());
                if (raw != null) {
                    btnSkinBmp = cropCircleBitmap(raw, 192);
                    if (btnSkinBmp != raw) raw.recycle();
                }
            }
        } catch (Throwable ignored) { btnSkinBmp = null; }
        try {
            if (bezelBmp != null) { bezelBmp.recycle(); bezelBmp = null; }
            File bf = bezelFile();
            if (bf.exists() && bf.length() > 0L) {
                bezelBmp = BitmapFactory.decodeFile(bf.getAbsolutePath());
            }
        } catch (Throwable ignored) { bezelBmp = null; }
    }

    private static Bitmap cropCircleBitmap(Bitmap src, int size) {
        int side = Math.min(src.getWidth(), src.getHeight());
        int sx = (src.getWidth() - side) / 2;
        int sy = (src.getHeight() - side) / 2;
        Bitmap out = Bitmap.createBitmap(size, size, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(out);
        Paint mp = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        cv.drawCircle(size * 0.5f, size * 0.5f, size * 0.5f, mp);
        mp.setXfermode(new PorterDuffXfermode(PorterDuff.Mode.SRC_IN));
        cv.drawBitmap(src, new Rect(sx, sy, sx + side, sy + side), new Rect(0, 0, size, size), mp);
        return out;
    }

    // 严格只在游戏纯平直角屏幕之外绘制背景边框（EVEN_ODD 挖空屏幕矩形，绝不遮挡画面像素且绝无曲面畸变）
    void drawBezelOutsideScreens(Canvas c, int viewW, int viewH, RectF[] scrRects, boolean[] scrVis) {
        if (!hasActiveBezel() || viewW <= 0 || viewH <= 0) return;
        bezelClipPath.reset();
        bezelClipPath.setFillType(Path.FillType.EVEN_ODD);
        bezelClipPath.addRect(0f, 0f, viewW, viewH, Path.Direction.CW);
        for (int i = 0; i < 2; i++) {
            if (scrVis[i] && scrRects[i].width() > 2f && scrRects[i].height() > 2f) {
                bezelClipPath.addRect(scrRects[i], Path.Direction.CCW);
            }
        }
        c.save();
        c.clipPath(bezelClipPath);
        imgPaint.setAlpha(Math.max(38, Math.min(255, Math.round(bezelAlpha * 255f))));
        tmpDst.set(0f, 0f, viewW, viewH);
        c.drawBitmap(bezelBmp, null, tmpDst, imgPaint);
        c.restore();
    }

    // 绘制 4 个可自定义组合宏 / 悬浮快捷虚拟键
    void drawExtraButtons(Canvas c, Paint p, int viewW, int viewH, float baseR,
                          int activeMask, boolean layoutEdit, int selectedKind, int selectedIdx,
                          int baseFillAlpha, int rimAlpha, int txtAlpha, float strokeW) {
        if (viewW <= 0 || viewH <= 0) return;
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        final Bitmap skin = activeButtonSkin();
        for (int i = 0; i < MAX_EXTRA; i++) {
            ExtraBtn b = extra[i];
            if (!b.enabled) continue;
            final float cx = b.nx * viewW;
            final float cy = b.ny * viewH;
            final float r = baseR * 0.88f * b.scale;
            final boolean isCombo = (b.action == ACT_COMBO);
            final boolean pressed = isCombo
                    ? (b.keyMask != 0 && (activeMask & b.keyMask) == b.keyMask)
                    : (b.action == ACT_TURBO_TOG && turboToggleArmed);
            final boolean sel = layoutEdit && selectedKind == 3 && selectedIdx == i;
            final int accentHex = isCombo ? 0x38BDF8 : 0xF59E0B;

            if (skin != null) {
                imgPaint.setAlpha(Math.min(240, pressed ? baseFillAlpha + 90 : baseFillAlpha + 40));
                tmpDst.set(cx - r, cy - r, cx + r, cy + r);
                c.drawBitmap(skin, null, tmpDst, imgPaint);
            } else {
                p.setStyle(Paint.Style.FILL);
                p.setColor(pressed
                        ? ((Math.min(235, baseFillAlpha + 85) << 24) | accentHex)
                        : ((Math.max(40, (int) (baseFillAlpha * 0.72f)) << 24) | 0x161D29));
                c.drawCircle(cx, cy, r, p);
            }
            p.setStyle(Paint.Style.STROKE);
            p.setStrokeWidth(sel ? strokeW * 1.85f : (pressed ? strokeW * 1.5f : strokeW * 1.05f));
            p.setColor(sel ? 0xEE38BDF8 : ((rimAlpha << 24) | accentHex));
            c.drawCircle(cx, cy, r - strokeW * 0.5f, p);

            p.setStyle(Paint.Style.FILL);
            p.setColor(pressed ? 0xFF090D14 : ((txtAlpha << 24) | 0xF8FAFC));
            String lbl = (b.label != null && b.label.length() > 0) ? b.label : "M";
            if (!isCombo) lbl = host.t(lbl);
            float scaleF = lbl.length() > 3 ? 0.44f : (lbl.length() > 2 ? 0.54f : 0.68f);
            p.setTextSize(r * scaleF);
            c.drawText(lbl, cx, cy + r * 0.24f, p);
        }
    }

    int hitExtraComboMask(float x, float y, int viewW, int viewH, float baseR) {
        if (viewW <= 0 || viewH <= 0) return 0;
        for (int i = 0; i < MAX_EXTRA; i++) {
            ExtraBtn b = extra[i];
            if (!b.enabled || b.action != ACT_COMBO || b.keyMask == 0) continue;
            float cx = b.nx * viewW, cy = b.ny * viewH;
            float r = baseR * 0.88f * b.scale * 1.25f;
            float dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy <= r * r) return b.keyMask;
        }
        return 0;
    }

    int hitExtraHotkeyIndex(float x, float y, int viewW, int viewH, float baseR) {
        if (viewW <= 0 || viewH <= 0) return -1;
        for (int i = 0; i < MAX_EXTRA; i++) {
            ExtraBtn b = extra[i];
            if (!b.enabled || b.action == ACT_COMBO) continue;
            float cx = b.nx * viewW, cy = b.ny * viewH;
            float r = baseR * 0.88f * b.scale * 1.25f;
            float dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy <= r * r) return i;
        }
        return -1;
    }

    int hitExtraAnyIndex(float x, float y, int viewW, int viewH, float baseR) {
        if (viewW <= 0 || viewH <= 0) return -1;
        for (int i = 0; i < MAX_EXTRA; i++) {
            ExtraBtn b = extra[i];
            if (!b.enabled) continue;
            float cx = b.nx * viewW, cy = b.ny * viewH;
            float r = baseR * 0.88f * b.scale * 1.25f;
            float dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy <= r * r) return i;
        }
        return -1;
    }

    void launchImagePicker(int reqCode) {
        try {
            Intent it = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            it.addCategory(Intent.CATEGORY_OPENABLE);
            it.setType("image/" + "*");
            host.activity().startActivityForResult(it, reqCode);
        } catch (Throwable e) {
            host.toast(host.t("无法打开图片选择器：") + e.getMessage());
        }
    }

    void handleImageImportUri(final int reqCode, final Uri uri) {
        if (uri == null) return;
        final boolean isSkin = (reqCode == REQ_IMPORT_SKIN);
        host.toast(host.t(isSkin ? "正在导入按键皮肤…" : "正在导入纯平背景边框…"));
        new Thread(new Runnable() {
            @Override public void run() {
                String err = null;
                try {
                    final int maxSide = isSkin ? 256 : 1920;
                    Bitmap bmp = decodeScaledUri(uri, maxSide);
                    if (bmp == null) {
                        err = "decode failed";
                    } else {
                        File dst = isSkin ? skinFile() : bezelFile();
                        File tmp = new File(dst.getParentFile(), dst.getName() + ".tmp");
                        FileOutputStream fos = new FileOutputStream(tmp);
                        try {
                            bmp.compress(Bitmap.CompressFormat.PNG, 95, fos);
                            fos.flush();
                        } finally {
                            fos.close();
                        }
                        bmp.recycle();
                        if (dst.exists()) dst.delete();
                        if (!tmp.renameTo(dst)) {
                            tmp.delete();
                            err = "rename failed";
                        }
                    }
                } catch (Throwable e) {
                    err = String.valueOf(e.getMessage());
                }
                final String finalErr = err;
                host.activity().runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (finalErr != null) {
                            host.toast(host.t("图片导入失败：") + finalErr);
                            return;
                        }
                        if (isSkin) btnSkinEnabled = true;
                        else bezelEnabled = true;
                        saveConfig();
                        reloadBitmaps();
                        host.onControlsVisualChanged();
                        host.toast(host.t(isSkin ? "已应用本地按键皮肤" : "已应用纯平背景边框"));
                        showDialog();
                    }
                });
            }
        }, "y-ctrl-img").start();
    }

    private Bitmap decodeScaledUri(Uri uri, int maxSide) throws Exception {
        BitmapFactory.Options bo = new BitmapFactory.Options();
        bo.inJustDecodeBounds = true;
        InputStream in1 = host.activity().getContentResolver().openInputStream(uri);
        if (in1 == null) return null;
        try { BitmapFactory.decodeStream(in1, null, bo); } finally { in1.close(); }
        if (bo.outWidth <= 0 || bo.outHeight <= 0) return null;
        int sample = 1;
        while ((bo.outWidth / sample) > maxSide * 2 || (bo.outHeight / sample) > maxSide * 2) {
            sample *= 2;
        }
        BitmapFactory.Options opt = new BitmapFactory.Options();
        opt.inSampleSize = sample;
        InputStream in2 = host.activity().getContentResolver().openInputStream(uri);
        if (in2 == null) return null;
        Bitmap raw;
        try { raw = BitmapFactory.decodeStream(in2, null, opt); } finally { in2.close(); }
        if (raw == null) return null;
        int w = raw.getWidth(), h = raw.getHeight();
        if (w <= maxSide && h <= maxSide) return raw;
        float sc = Math.min((float) maxSide / w, (float) maxSide / h);
        Bitmap scaled = Bitmap.createScaledBitmap(raw, Math.max(1, Math.round(w * sc)),
                Math.max(1, Math.round(h * sc)), true);
        if (scaled != raw) raw.recycle();
        return scaled;
    }

    private static String sanitizePresetFileName(String raw) {
        if (raw == null) return "preset";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < raw.length() && sb.length() < 24; i++) {
            char c = raw.charAt(i);
            if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*'
                    || c == '?' || c == '"' || c == '<' || c == '>' || c == '|' || c == '.') {
                continue;
            }
            sb.append(c);
        }
        String s = sb.toString().trim();
        return s.length() > 0 ? s : "preset";
    }

    private List<File> listLayoutFiles() {
        List<File> out = new ArrayList<File>();
        File[] fs = layoutDir().listFiles();
        if (fs != null) {
            Arrays.sort(fs);
            for (File f : fs) {
                if (f.isFile() && f.getName().endsWith(".lay")) out.add(f);
            }
        }
        return out;
    }

    private int findPresetIdx(ExtraBtn b) {
        for (int i = 0; i < PRESET_ACT.length; i++) {
            if (PRESET_ACT[i] == b.action && (b.action != ACT_COMBO || PRESET_MASK[i] == b.keyMask)) {
                return i;
            }
        }
        return 0;
    }

    void showDialog() {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;

        try { if (dlg != null) dlg.dismiss(); } catch (Throwable ignored) { }

        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(root, th.dark, th.bg, dm);

        // R1887: 顶部 3 分页 Segmented Tab（连发与宏 / 布局方案 / 皮肤边框），告别 4 板块超长滑动
        LinearLayout tabBar = new LinearLayout(act);
        tabBar.setOrientation(LinearLayout.HORIZONTAL);
        tabBar.setBackground(UiStyle.rounded(
                th.dark ? 0x24000000 : 0x120F172A,
                th.dark ? 0x26FFFFFF : 0x1C0F172A,
                12f, 0.9f, dm));
        final int tp = UiStyle.dp(dm, 3f);
        tabBar.setPadding(tp, tp, tp, tp);
        LinearLayout.LayoutParams tblp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tblp.bottomMargin = UiStyle.dp(dm, 8f);
        root.addView(tabBar, tblp);

        final String[] tabTitles = { host.t("连发与宏"), host.t("布局方案"), host.t("皮肤边框") };
        final Button[] tabBtns = new Button[3];
        final LinearLayout[] pages = new LinearLayout[3];
        final Runnable updateTabs = new Runnable() {
            @Override public void run() {
                for (int i = 0; i < 3; i++) {
                    if (tabBtns[i] != null) {
                        UiStyle.styleTabPill(tabBtns[i], i == activeTab, th.dark, th.fg, th.accent, dm);
                    }
                    if (pages[i] != null) {
                        pages[i].setVisibility(i == activeTab ? View.VISIBLE : View.GONE);
                    }
                }
            }
        };
        for (int i = 0; i < 3; i++) {
            final int tabIdx = i;
            Button tb = new Button(act);
            tb.setText(tabTitles[i]);
            UiStyle.styleTabPill(tb, i == activeTab, th.dark, th.fg, th.accent, dm);
            tb.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    activeTab = tabIdx;
                    updateTabs.run();
                }
            });
            tabBar.addView(tb, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            tabBtns[i] = tb;

            LinearLayout pg = new LinearLayout(act);
            pg.setOrientation(LinearLayout.VERTICAL);
            pg.setVisibility(i == activeTab ? View.VISIBLE : View.GONE);
            root.addView(pg, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
            pages[i] = pg;
        }

        // ==================== TAB 0：连发与宏（5-30Hz + 双开关 + 4 槽位 12 格速选）====================
        final LinearLayout p0 = pages[0];
        {
            TextView h1 = new TextView(act);
            h1.setText(host.t("连发频率与触发模式（5–30 Hz）"));
            UiStyle.styleSectionHeader(h1, th.accent, dm);
            p0.addView(h1);

            LinearLayout hzRow = new LinearLayout(act);
            hzRow.setOrientation(LinearLayout.HORIZONTAL);
            hzRow.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
            final Button[] hzBtns = new Button[HZ_TIERS.length];
            for (int i = 0; i < HZ_TIERS.length; i++) {
                final int hzVal = HZ_TIERS[i];
                final Button hb = new Button(act);
                hb.setText(hzVal + "Hz");
                UiStyle.styleSegmentPill(hb, turboHz == hzVal, th.dark, th.fg, th.accent, dm);
                hb.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        turboHz = hzVal;
                        saveConfig();
                        host.onTurboConfigChanged();
                        for (int k = 0; k < HZ_TIERS.length; k++) {
                            UiStyle.styleSegmentPill(hzBtns[k], turboHz == HZ_TIERS[k], th.dark, th.fg, th.accent, dm);
                        }
                        host.toast(host.t("连发频率：") + turboHz + " Hz");
                    }
                });
                hzBtns[i] = hb;
                LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                hlp.setMargins(i > 0 ? UiStyle.dp(dm, 4f) : 0, 0, 0, 0);
                hzRow.addView(hb, hlp);
            }
            p0.addView(hzRow);

            final UiStyle.SwitchTile modeTile = UiStyle.makeSwitchTile(
                    act, host.t("免按手连发模式"), host.t("开关免按"), host.t("按住触发"),
                    turboToggleMode, th.dark, th.fg, th.accent, dm);
            final UiStyle.SwitchTile armTile = UiStyle.makeSwitchTile(
                    act, host.t("连发运行锁"), host.t("运行中"), host.t("待机"),
                    turboToggleArmed, th.dark, th.fg, th.accent, dm);
            modeTile.root.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    turboToggleMode = !turboToggleMode;
                    if (!turboToggleMode) turboToggleArmed = false;
                    saveConfig();
                    host.onTurboConfigChanged();
                    UiStyle.updateSwitchTile(modeTile, turboToggleMode, host.t("开关免按"), host.t("按住触发"),
                            th.dark, th.fg, th.accent, dm);
                    UiStyle.updateSwitchTile(armTile, turboToggleArmed, host.t("运行中"), host.t("待机"),
                            th.dark, th.fg, th.accent, dm);
                    armTile.root.setVisibility(turboToggleMode ? View.VISIBLE : View.GONE);
                }
            });
            LinearLayout.LayoutParams mtLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            mtLp.setMargins(0, 0, 0, UiStyle.dp(dm, 6f));
            p0.addView(modeTile.root, mtLp);

            armTile.root.setVisibility(turboToggleMode ? View.VISIBLE : View.GONE);
            armTile.root.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    toggleTurboArmed();
                    UiStyle.updateSwitchTile(armTile, turboToggleArmed, host.t("运行中"), host.t("待机"),
                            th.dark, th.fg, th.accent, dm);
                }
            });
            LinearLayout.LayoutParams atLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            atLp.setMargins(0, 0, 0, UiStyle.dp(dm, 6f));
            p0.addView(armTile.root, atLp);

            TextView h3 = new TextView(act);
            h3.setText(host.t("组合宏与悬浮快捷虚拟键（布局编辑可拖）"));
            UiStyle.styleSectionHeader(h3, th.accent, dm);
            p0.addView(h3);

            for (int i = 0; i < MAX_EXTRA; i++) {
                final int slot = i;
                final ExtraBtn b = extra[i];
                LinearLayout card = new LinearLayout(act);
                card.setOrientation(LinearLayout.HORIZONTAL);
                card.setGravity(Gravity.CENTER_VERTICAL);
                UiStyle.styleCard(card, th.dark, th.accent, dm);
                LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                clp.setMargins(0, UiStyle.dp(dm, 3f), 0, UiStyle.dp(dm, 3f));

                final TextView tv = new TextView(act);
                tv.setTextSize(13f);
                tv.setTypeface(Typeface.DEFAULT_BOLD);
                card.addView(tv, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

                final Button onBtn = new Button(act);
                refreshExtraCard(tv, onBtn, b, th, dm, subFg, slot);

                Button pickBtn = new Button(act);
                pickBtn.setText(host.t("选功能"));
                UiStyle.styleCompactPill(pickBtn, false, true, th.dark, th.fg, th.accent, dm);
                pickBtn.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        showPresetPicker(act, slot, b, new Runnable() {
                            @Override public void run() {
                                refreshExtraCard(tv, onBtn, b, th, dm, subFg, slot);
                            }
                        });
                    }
                });
                card.addView(pickBtn);

                onBtn.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        b.enabled = !b.enabled;
                        saveConfig();
                        host.onControlsVisualChanged();
                        refreshExtraCard(tv, onBtn, b, th, dm, subFg, slot);
                    }
                });
                LinearLayout.LayoutParams olp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                olp.setMargins(UiStyle.dp(dm, 4f), 0, 0, 0);
                card.addView(onBtn, olp);
                p0.addView(card, clp);
            }
        }

        // ==================== TAB 1：多套触控布局方案（原位动态列表 + 二次确认安全删）====================
        final LinearLayout p1 = pages[1];
        {
            TextView h2 = new TextView(act);
            h2.setText(host.t("多套触控布局方案（最多 6 套）"));
            UiStyle.styleSectionHeader(h2, th.accent, dm);
            p1.addView(h2);

            final Button saveLayBtn = new Button(act);
            final LinearLayout layoutListBox = new LinearLayout(act);
            layoutListBox.setOrientation(LinearLayout.VERTICAL);

            final Runnable[] refreshLayouts = new Runnable[1];
            refreshLayouts[0] = new Runnable() {
                @Override public void run() {
                    final List<File> layFiles = listLayoutFiles();
                    saveLayBtn.setText(host.t("将当前布局另存为方案") + " (" + layFiles.size() + "/" + MAX_LAYOUT_PRESETS + ")");
                    UiStyle.styleDrawerRow(saveLayBtn, th.dark, th.fg, th.accent, true, dm);
                    layoutListBox.removeAllViews();
                    if (layFiles.isEmpty()) {
                        TextView emptyTv = new TextView(act);
                        emptyTv.setText(host.t("暂无保存的布局方案，调整好虚拟按键后可一键另存，随时在竖屏/横屏方案间切换。"));
                        emptyTv.setTextColor(subFg);
                        emptyTv.setTextSize(12.5f);
                        emptyTv.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 8f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f));
                        layoutListBox.addView(emptyTv);
                        return;
                    }
                    for (int i = 0; i < layFiles.size(); i++) {
                        final File lf = layFiles.get(i);
                        final String nm = lf.getName().substring(0, lf.getName().length() - 4);
                        LinearLayout card = new LinearLayout(act);
                        card.setOrientation(LinearLayout.HORIZONTAL);
                        card.setGravity(Gravity.CENTER_VERTICAL);
                        UiStyle.styleCard(card, th.dark, th.accent, dm);
                        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                        clp.setMargins(0, UiStyle.dp(dm, 4f), 0, UiStyle.dp(dm, 3f));

                        TextView tv = new TextView(act);
                        tv.setText(nm);
                        tv.setTextColor(th.fg);
                        tv.setTextSize(13.5f);
                        tv.setTypeface(Typeface.DEFAULT_BOLD);
                        card.addView(tv, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

                        Button useBtn = new Button(act);
                        useBtn.setText(host.t("套用"));
                        UiStyle.styleCompactPill(useBtn, true, true, th.dark, th.fg, th.accent, dm);
                        useBtn.setOnClickListener(new View.OnClickListener() {
                            @Override public void onClick(View v) {
                                String data = readUtf8(lf);
                                if (data != null && host.applyLayoutSnapshot(data)) {
                                    host.toast(host.t("已套用布局方案：") + nm);
                                } else {
                                    host.toast(host.t("套用布局方案失败"));
                                }
                            }
                        });
                        card.addView(useBtn);

                        Button delBtn = new Button(act);
                        delBtn.setText(host.t("删除"));
                        UiStyle.styleCompactPill(delBtn, false, true, th.dark, th.fg, th.accent, dm);
                        delBtn.setOnClickListener(new View.OnClickListener() {
                            @Override public void onClick(View v) {
                                UiStyle.themedDialog(act, th.dark)
                                        .setTitle(host.t("确定删除布局方案"))
                                        .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                                host.t("确定删除 ") + nm + host.t(" 吗？此操作无法恢复。")))
                                        .setPositiveButton(host.t("删除"), new DialogInterface.OnClickListener() {
                                            @Override public void onClick(DialogInterface d, int w) {
                                                lf.delete();
                                                host.toast(host.t("已删除布局方案：") + nm);
                                                refreshLayouts[0].run();
                                            }
                                        })
                                        .setNegativeButton(host.t("取消"), null)
                                        .show();
                            }
                        });
                        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(
                                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                        dlp.setMargins(UiStyle.dp(dm, 4f), 0, 0, 0);
                        card.addView(delBtn, dlp);
                        layoutListBox.addView(card, clp);
                    }
                }
            };

            saveLayBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (listLayoutFiles().size() >= MAX_LAYOUT_PRESETS) {
                        host.toast(host.t("布局方案已达上限（6 套），请先删除旧方案"));
                        return;
                    }
                    promptSaveLayoutPreset(act, refreshLayouts[0]);
                }
            });
            p1.addView(saveLayBtn);
            p1.addView(layoutListBox);
            refreshLayouts[0].run();
        }

        // ==================== TAB 2：皮肤与边框（现代双状态卡片 + 二次确认原位刷新）====================
        final LinearLayout p2 = pages[2];
        {
            TextView note = new TextView(act);
            note.setText(host.t("全部高级操控与皮肤边框默认静默零侵入，NDS 默认对称屏幕与默认键位不变；背景边框严格仅绘于纯平屏幕矩形外。"));
            note.setTextColor(subFg);
            note.setTextSize(12f);
            note.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
            p2.addView(note);

            TextView h4 = new TextView(act);
            h4.setText(host.t("本地按键皮肤与纯平背景边框"));
            UiStyle.styleSectionHeader(h4, th.accent, dm);
            p2.addView(h4);

            final Button impSk = new Button(act);
            final Button clrSk = new Button(act);
            final Button impBz = new Button(act);
            final Button clrBz = new Button(act);
            final LinearLayout bezelAlphaWrap = new LinearLayout(act);
            bezelAlphaWrap.setOrientation(LinearLayout.VERTICAL);

            final Runnable syncSkinBezel = new Runnable() {
                @Override public void run() {
                    impSk.setText(btnSkinEnabled ? host.t("按键皮肤（已启用 · 更换）") : host.t("导入按键皮肤图片"));
                    UiStyle.styleCompactPill(impSk, btnSkinEnabled, true, th.dark, th.fg, th.accent, dm);
                    clrSk.setVisibility(btnSkinEnabled ? View.VISIBLE : View.GONE);

                    impBz.setText(bezelEnabled ? host.t("纯平边框（已启用 · 更换）") : host.t("导入纯平边框图片"));
                    UiStyle.styleCompactPill(impBz, bezelEnabled, true, th.dark, th.fg, th.accent, dm);
                    clrBz.setVisibility(bezelEnabled ? View.VISIBLE : View.GONE);
                    bezelAlphaWrap.setVisibility(bezelEnabled ? View.VISIBLE : View.GONE);
                }
            };

            LinearLayout skRow = new LinearLayout(act);
            skRow.setOrientation(LinearLayout.HORIZONTAL);
            skRow.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
            impSk.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    try { if (dlg != null) dlg.dismiss(); } catch (Throwable ignored) { }
                    launchImagePicker(REQ_IMPORT_SKIN);
                }
            });
            skRow.addView(impSk, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.3f));

            clrSk.setText(host.t("清除皮肤"));
            UiStyle.styleCompactPill(clrSk, false, true, th.dark, th.fg, th.accent, dm);
            clrSk.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    UiStyle.themedDialog(act, th.dark)
                            .setTitle(host.t("确定清除按键皮肤"))
                            .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                    host.t("清除后将恢复默认现代纯平虚拟按键外观。")))
                            .setPositiveButton(host.t("清除皮肤"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    btnSkinEnabled = false;
                                    if (skinFile().exists()) skinFile().delete();
                                    saveConfig();
                                    reloadBitmaps();
                                    host.onControlsVisualChanged();
                                    host.toast(host.t("已恢复默认按键外观"));
                                    syncSkinBezel.run();
                                }
                            })
                            .setNegativeButton(host.t("取消"), null)
                            .show();
                }
            });
            LinearLayout.LayoutParams cslp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 0.8f);
            cslp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
            skRow.addView(clrSk, cslp);
            p2.addView(skRow);

            LinearLayout bzRow = new LinearLayout(act);
            bzRow.setOrientation(LinearLayout.HORIZONTAL);
            bzRow.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
            impBz.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    try { if (dlg != null) dlg.dismiss(); } catch (Throwable ignored) { }
                    launchImagePicker(REQ_IMPORT_BEZEL);
                }
            });
            bzRow.addView(impBz, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.3f));

            clrBz.setText(host.t("清除边框"));
            UiStyle.styleCompactPill(clrBz, false, true, th.dark, th.fg, th.accent, dm);
            clrBz.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    UiStyle.themedDialog(act, th.dark)
                            .setTitle(host.t("确定清除背景边框"))
                            .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                    host.t("清除后将恢复默认纯黑护眼背景。")))
                            .setPositiveButton(host.t("清除边框"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    bezelEnabled = false;
                                    if (bezelFile().exists()) bezelFile().delete();
                                    saveConfig();
                                    reloadBitmaps();
                                    host.onControlsVisualChanged();
                                    host.toast(host.t("已清除背景边框"));
                                    syncSkinBezel.run();
                                }
                            })
                            .setNegativeButton(host.t("取消"), null)
                            .show();
                }
            });
            LinearLayout.LayoutParams cblp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 0.8f);
            cblp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
            bzRow.addView(clrBz, cblp);
            p2.addView(bzRow);

            TextView baLbl = new TextView(act);
            baLbl.setText(host.t("边框透明度"));
            baLbl.setTextColor(subFg);
            baLbl.setTextSize(12f);
            baLbl.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 4f));
            bezelAlphaWrap.addView(baLbl);

            LinearLayout baRow = new LinearLayout(act);
            baRow.setOrientation(LinearLayout.HORIZONTAL);
            baRow.setPadding(0, 0, 0, UiStyle.dp(dm, 4f));
            final Button[] baBtns = new Button[BEZEL_ALPHAS.length];
            for (int i = 0; i < BEZEL_ALPHAS.length; i++) {
                final float av = BEZEL_ALPHAS[i];
                final Button bb = new Button(act);
                bb.setText(Math.round(av * 100f) + "%");
                UiStyle.styleSegmentPill(bb, Math.abs(bezelAlpha - av) < 0.06f, th.dark, th.fg, th.accent, dm);
                bb.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        bezelAlpha = av;
                        saveConfig();
                        host.onControlsVisualChanged();
                        for (int k = 0; k < BEZEL_ALPHAS.length; k++) {
                            UiStyle.styleSegmentPill(baBtns[k], Math.abs(bezelAlpha - BEZEL_ALPHAS[k]) < 0.06f,
                                    th.dark, th.fg, th.accent, dm);
                        }
                    }
                });
                baBtns[i] = bb;
                LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                blp.setMargins(i > 0 ? UiStyle.dp(dm, 5f) : 0, 0, 0, 0);
                baRow.addView(bb, blp);
            }
            bezelAlphaWrap.addView(baRow);
            p2.addView(bezelAlphaWrap);
            syncSkinBezel.run();
        }

        ScrollView sv = new ScrollView(act);
        sv.addView(root);
        AlertDialog.Builder b = UiStyle.themedDialog(act, th.dark);
        b.setTitle(host.t("高级操控与外观"));
        b.setView(sv);
        b.setPositiveButton(host.t("关闭"), null);
        dlg = b.create();
        dlg.show();
    }

    // R1887: 12 格组合宏与悬浮快捷功能芯片速选面板（彻底替代盲点 12 次循环）
    private void showPresetPicker(Activity act, int slot, final ExtraBtn target, final Runnable onDone) {
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int curIdx = findPresetIdx(target);

        LinearLayout wrap = new LinearLayout(act);
        wrap.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(wrap, th.dark, th.bg, dm);

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(card, th.dark, th.accent, dm);

        TextView sub = new TextView(act);
        sub.setText(host.t("点选即可为槽位 #") + (slot + 1) + host.t(" 指定组合宏或悬浮快捷动作"));
        sub.setTextColor((th.fg & 0x00FFFFFF) | 0xB0000000);
        sub.setTextSize(12f);
        sub.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        card.addView(sub);

        final AlertDialog[] holder = new AlertDialog[1];
        final int cols = 3;
        for (int r = 0; r < PRESET_ACT.length; r += cols) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            if (r > 0) rlp.topMargin = UiStyle.dp(dm, 6f);
            for (int c = 0; c < cols; c++) {
                final int idx = r + c;
                LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (c > 0) blp.leftMargin = UiStyle.dp(dm, 6f);
                if (idx < PRESET_ACT.length) {
                    Button pb = new Button(act);
                    String lbl = (PRESET_ACT[idx] == ACT_COMBO) ? PRESET_LABEL[idx] : host.t(PRESET_LABEL[idx]);
                    pb.setText(lbl);
                    UiStyle.styleSegmentPill(pb, idx == curIdx, th.dark, th.fg, th.accent, dm);
                    pb.setOnClickListener(new View.OnClickListener() {
                        @Override public void onClick(View v) {
                            target.action = PRESET_ACT[idx];
                            target.keyMask = PRESET_MASK[idx];
                            target.label = PRESET_LABEL[idx];
                            target.enabled = true;
                            saveConfig();
                            host.onControlsVisualChanged();
                            if (onDone != null) onDone.run();
                            if (holder[0] != null) holder[0].dismiss();
                        }
                    });
                    row.addView(pb, blp);
                } else {
                    row.addView(new View(act), blp);
                }
            }
            card.addView(row, rlp);
        }
        wrap.addView(card);

        holder[0] = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("选择预设功能"))
                .setView(wrap)
                .setNegativeButton(host.t("取消"), null)
                .show();
    }

    private void refreshExtraCard(TextView tv, Button onBtn, ExtraBtn b,
                                  ThemePaletteHelper.Colors th, DisplayMetrics dm,
                                  int subFg, int slot) {
        String kindTag = (b.action == ACT_COMBO) ? host.t("组合宏 ") : host.t("快捷钮 ");
        String dispLbl = (b.action == ACT_COMBO) ? b.label : host.t(b.label);
        tv.setText("#" + (slot + 1) + "  " + kindTag + "[" + dispLbl + "]");
        tv.setTextColor(b.enabled ? th.accent : subFg);
        onBtn.setText(host.t(b.enabled ? "已显" : "隐藏"));
        UiStyle.styleCompactPill(onBtn, b.enabled, true, th.dark, th.fg, th.accent, dm);
    }

    private void promptSaveLayoutPreset(Activity act, final Runnable onSaved) {
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;

        LinearLayout wrap = new LinearLayout(act);
        wrap.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(wrap, th.dark, th.bg, dm);

        final EditText et = new EditText(act);
        et.setSingleLine(true);
        et.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        et.setHint(host.t("输入方案名称（如：单手竖屏 / 动作横屏）"));
        et.setTextColor(th.fg);
        et.setHintTextColor(subFg);
        et.setTextSize(14f);
        et.setPadding(UiStyle.dp(dm, 10f), UiStyle.dp(dm, 8f), UiStyle.dp(dm, 10f), UiStyle.dp(dm, 8f));
        UiStyle.styleCard(et, th.dark, th.accent, dm);
        wrap.addView(et);

        AlertDialog.Builder b = UiStyle.themedDialog(act, th.dark);
        b.setTitle(host.t("保存布局方案"));
        b.setView(wrap);
        b.setPositiveButton(host.t("保存"), new DialogInterface.OnClickListener() {
            @Override public void onClick(DialogInterface d, int w) {
                String safe = sanitizePresetFileName(et.getText().toString());
                String snap = host.exportCurrentLayoutSnapshot();
                if (snap == null || snap.length() == 0) {
                    host.toast(host.t("保存布局方案失败"));
                    return;
                }
                File dst = new File(layoutDir(), safe + ".lay");
                if (writeUtf8Atomic(dst, snap)) {
                    host.toast(host.t("已保存布局方案：") + safe);
                    if (onSaved != null) onSaved.run();
                } else {
                    host.toast(host.t("保存布局方案失败"));
                }
            }
        });
        b.setNegativeButton(host.t("取消"), null);
        b.show();
    }

    private static boolean writeUtf8Atomic(File dst, String content) {
        File tmp = new File(dst.getParentFile(), dst.getName() + ".tmp");
        FileOutputStream fos = null;
        try {
            fos = new FileOutputStream(tmp);
            fos.write(content.getBytes(StandardCharsets.UTF_8));
            fos.flush();
            fos.close();
            fos = null;
            if (dst.exists()) dst.delete();
            return tmp.renameTo(dst);
        } catch (Throwable ignored) {
            try { tmp.delete(); } catch (Throwable ig2) { }
            return false;
        } finally {
            try { if (fos != null) fos.close(); } catch (Throwable ignored) { }
        }
    }

    private static String readUtf8(File f) {
        if (f == null || !f.exists()) return null;
        BufferedReader br = null;
        try {
            br = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8));
            StringBuilder sb = new StringBuilder();
            String ln;
            while ((ln = br.readLine()) != null) {
                if (sb.length() > 0) sb.append('\n');
                sb.append(ln);
            }
            return sb.toString();
        } catch (Throwable ignored) {
            return null;
        } finally {
            try { if (br != null) br.close(); } catch (Throwable ignored) { }
        }
    }

    private static int parseIntSafe(String s, int def) {
        try { return Integer.parseInt(s.trim()); } catch (Throwable ignored) { return def; }
    }

    private static float parseFloatSafe(String s, float def) {
        try { return Float.parseFloat(s.trim()); } catch (Throwable ignored) { return def; }
    }
}
