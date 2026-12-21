package ou.zz.hsh;

import android.app.Activity;
import android.content.SharedPreferences;
import android.content.res.Configuration;
import android.os.Build;
import android.util.DisplayMetrics;
import android.util.Log;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1835: 独立双主题与 3 套 WCAG AA 对比度配色管理模块（从 YActivity.java 抽离，零块注释）
final class ThemePaletteHelper {

    static final class Colors {
        final boolean dark;
        final int bg;
        final int fg;
        final int accent;

        Colors(boolean dark, int bg, int fg, int accent) {
            this.dark = dark;
            this.bg = bg;
            this.fg = fg;
            this.accent = accent;
        }
    }

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        String t(String cn);
        void toast(String m);
        TextView statusView();
        Button menuBtn();
        Button saveBtn();
        Button changeBtn();
        Button themeBtn();
        ScrollView drawerScroll();
        LinearLayout drawerBox();
        TextView drawerTitle();
        PadView padView();
        void onRefillDrawer();
    }

    // ===== R1242: 配色（3 套 × 深浅两态）=====
    // 每行：深底、深字、浅底、浅字。对比度必须 >=4.5:1（闸门逐组计算）。
    private static final int[][] PALETTES = {
        { 0xFF121212, 0xFFECECEC, 0xFFF5F5F5, 0xFF1A1A1A },   // 0 中性
        { 0xFF1A1305, 0xFFF5E6C8, 0xFFFFF6E5, 0xFF2A2010 },   // 1 暖（琥珀）
        { 0xFF0A1220, 0xFFDCE6F5, 0xFFEEF2FA, 0xFF121A28 },   // 2 冷（靛蓝）
    };
    private static final String[] PALETTE_NAMES = { "中性", "暖", "冷" };

    // 0=跟随系统 1=浅色 2=深色
    private static final int THEME_AUTO = 0, THEME_LIGHT = 1, THEME_DARK = 2;

    private final Host host;
    private final SharedPreferences prefs;

    ThemePaletteHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    private String t(String cn) { return host.t(cn); }

    int currentPaletteIdx() { return paletteIdx(); }

    private int paletteIdx() {
        int p = prefs.getInt("ui.palette", 0);
        return Math.max(0, Math.min(PALETTES.length - 1, p));
    }

    int[] currentPalette() { return PALETTES[paletteIdx()]; }

    boolean themeIsDark() {
        final int mode = prefs.getInt("ui.theme", THEME_AUTO);
        if (mode == THEME_LIGHT) return false;
        if (mode == THEME_DARK) return true;
        // 跟随系统
        return (host.activity().getResources().getConfiguration().uiMode
                & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
    }

    Colors colors() {
        final boolean dark = themeIsDark();
        final int idx = paletteIdx();
        final int[] pal = PALETTES[idx];
        return new Colors(dark, dark ? pal[0] : pal[2], dark ? pal[1] : pal[3],
                UiStyle.accentForPalette(idx, dark));
    }

    String themeLabel() {
        final int m = prefs.getInt("ui.theme", 0);
        if (m == 0) return t("主题·自动");
        return t(themeIsDark() ? "主题·深" : "主题·浅");
    }

    void triggerCyclePalette() { cyclePalette(); }

    void triggerSelectPalette(int idx) {
        int p = Math.max(0, Math.min(PALETTES.length - 1, idx));
        prefs.edit().putInt("ui.palette", p).apply();
        applyTheme();
        host.onRefillDrawer();
        host.toast(t("配色：") + t(PALETTE_NAMES[p]));
    }

    private void cyclePalette() {
        int p = (paletteIdx() + 1) % PALETTES.length;
        prefs.edit().putInt("ui.palette", p).apply();   // R1231: 只留一个真相来源
        applyTheme();
        host.onRefillDrawer();
        host.toast(t("配色：") + t(PALETTE_NAMES[p]));
    }

    void triggerApplyTheme() { applyTheme(); }

    private void applyTheme() {
        final boolean dark = themeIsDark();
        final int[] pal = PALETTES[paletteIdx()];          // R1242: 配色由表决定
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(paletteIdx(), dark);
        final DisplayMetrics dm = host.activity().getResources().getDisplayMetrics();
        // R1318d / R1807: 全部 HUD 胶囊、状态条与抽屉统一跟随主题与配色表
        final TextView status = host.statusView();
        if (status != null) {
            UiStyle.styleStatusBadge(status, dark, bg, fg, dm);
        }
        UiStyle.styleHudPill(host.menuBtn(), dark, bg, fg, accent, dm);
        UiStyle.styleHudPill(host.saveBtn(), dark, bg, fg, accent, dm);
        UiStyle.styleHudPill(host.changeBtn(), dark, bg, fg, accent, dm);
        final ScrollView drawerScroll = host.drawerScroll();
        final LinearLayout drawer = host.drawerBox();
        final TextView drawerTitle = host.drawerTitle();
        if (drawerScroll != null) {
            UiStyle.styleDrawerContainer(drawerScroll, dark, bg, accent, dm);
            if (Build.VERSION.SDK_INT >= 21) drawerScroll.setClipToOutline(true);
            if (drawer != null) drawer.setBackgroundColor(0x00000000);
            if (drawerTitle != null) drawerTitle.setTextColor(fg);
        } else if (drawer != null) {
            UiStyle.styleDrawerContainer(drawer, dark, bg, accent, dm);
            if (drawerTitle != null) drawerTitle.setTextColor(fg);
        }
        final Button themeBtn = host.themeBtn();
        if (themeBtn != null) themeBtn.setText(
                prefs.getInt("ui.theme", THEME_AUTO) == THEME_AUTO ? "主题·自动"
                        : (dark ? "主题·深" : "主题·浅"));
        // R1242: 虚拟键底色由主题底色派生（同一 RGB + 0xCC 透明度）
        final PadView pad = host.padView();
        if (pad != null) pad.setThemeColors(fg, (bg & 0x00FFFFFF) | 0xCC000000);
        Log.i("YCore", "主题 -> " + (dark ? "深" : "浅") + "（不重载 ROM）");
    }

    void triggerCycleTheme() { cycleTheme(); }

    private void cycleTheme() {
        int m = prefs.getInt("ui.theme", THEME_AUTO);
        m = (m + 1) % 3;
        prefs.edit().putInt("ui.theme", m).apply();
        applyTheme();
        host.onRefillDrawer();   // R1807: 切换主题同步刷新抽屉全部行样式与文字对比度
    }
}
