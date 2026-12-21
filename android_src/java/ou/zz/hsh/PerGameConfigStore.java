package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Typeface;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;

// R1837: 逐游戏独立配置（Per-Game Overrides）文件存储与 UI 2.0 覆盖面板（零块注释、零新权限）
final class PerGameConfigStore {

    static final class Profile {
        boolean enabled = false;
        int shader = -1;
        int speedMilli = -1;
        int layoutMode = -1;
        int swapScreens = -1;
        int stickMode = -1;
        int turboMode = -1;
        int turboHz = -1;
        int audioVolPct = -1;
        int aspectMode = -1;
        int integerScale = -1;
        int frameSkip = -1;
        int nds3dScale = -1;
        int gbPalette = -1;
        int autoSaveOnPause = -1;

        void reset() {
            enabled = false;
            shader = -1;
            speedMilli = -1;
            layoutMode = -1;
            swapScreens = -1;
            stickMode = -1;
            turboMode = -1;
            turboHz = -1;
            audioVolPct = -1;
            aspectMode = -1;
            integerScale = -1;
            frameSkip = -1;
            nds3dScale = -1;
            gbPalette = -1;
            autoSaveOnPause = -1;
        }
    }

    interface Host {
        Activity activity();
        File filesDir();
        String t(String cn);
        void toast(String m);
        ThemePaletteHelper.Colors themeColors();
        String currentRomPath();
        String currentRomDisplay();
        String currentCoreName();
        String nativeGameConfigKey(String romPath);
        int globalShader();
        int globalSpeedMilli();
        int globalLayoutMode();
        boolean globalSwapScreens();
        int globalStickMode();
        int globalTurboMode();
        int globalAudioVolPct();
        boolean globalAutoSaveOnPause();
        int globalAspectMode();
        boolean globalIntegerScale();
        int globalGbPalette();
        int globalFrameSkip();
        int globalNds3dScale();
        void onEffectiveSettingsChanged();
    }

    private static final int[] SPEED_OPTS = { -1, 500, 1000, 1500, 2000, 3000, 4000, 0 };
    private static final int[] VOL_OPTS = { -1, 0, 25, 50, 75, 100 };

    private final Host host;
    private final Profile cur = new Profile();
    private String curKey = "";
    private String curDisplay = "";
    private String curCore = "";
    private int activeTab = 0;
    private AlertDialog dlg = null;

    PerGameConfigStore(Host host) {
        this.host = host;
    }

    File configDir() {
        return new File(host.filesDir(), "configs");
    }

    Profile current() {
        return cur;
    }

    boolean hasGame() {
        return curKey != null && curKey.length() > 0;
    }

    boolean isActive() {
        return hasGame() && cur.enabled;
    }

    String currentKey() {
        return curKey;
    }

    // R1837: 切换卡带装载过渡期间清空活动会话，防止初始化恢复全局设置时误改上一款游戏的 .cfg
    void clearActiveSession() {
        cur.reset();
        curKey = "";
        curDisplay = "";
        curCore = "";
    }

    static int clampInt(int v, int lo, int hi) {
        if (v < lo) return lo;
        if (v > hi) return hi;
        return v;
    }

    static int resolveInt(int globalVal, boolean active, int overrideVal, int lo, int hi) {
        int v = (active && overrideVal >= 0) ? overrideVal : globalVal;
        return clampInt(v, lo, hi);
    }

    int effectiveShader() {
        return resolveInt(host.globalShader(), isActive(), cur.shader, 0, 7);
    }

    int effectiveSpeedMilli() {
        if (isActive() && cur.speedMilli >= 0) {
            return (cur.speedMilli == 0) ? 0 : clampInt(cur.speedMilli, 250, 8000);
        }
        int g = host.globalSpeedMilli();
        return (g == 0) ? 0 : clampInt(g, 250, 8000);
    }

    int effectiveLayoutMode() {
        return resolveInt(host.globalLayoutMode(), isActive(), cur.layoutMode, 0, 2);
    }

    boolean effectiveSwapScreens() {
        int g = host.globalSwapScreens() ? 1 : 0;
        return resolveInt(g, isActive(), cur.swapScreens, 0, 1) != 0;
    }

    int effectiveStickMode() {
        return resolveInt(host.globalStickMode(), isActive(), cur.stickMode, 0, 2);
    }

    int effectiveTurboMode() {
        return resolveInt(host.globalTurboMode(), isActive(), cur.turboMode, 0, 4);
    }

    int effectiveAudioVolPctOverride() {
        if (!isActive() || cur.audioVolPct < 0) return -1;
        return clampInt(cur.audioVolPct, 0, 100);
    }

    boolean effectiveAutoSaveOnPause() {
        int g = host.globalAutoSaveOnPause() ? 1 : 0;
        return resolveInt(g, isActive(), cur.autoSaveOnPause, 0, 1) != 0;
    }

    int effectiveAspectMode() {
        return resolveInt(host.globalAspectMode(), isActive(), cur.aspectMode, 0, 3);
    }

    boolean effectiveIntegerScale() {
        int g = host.globalIntegerScale() ? 1 : 0;
        return resolveInt(g, isActive(), cur.integerScale, 0, 1) != 0;
    }

    int effectiveGbPalette() {
        return resolveInt(host.globalGbPalette(), isActive(), cur.gbPalette, 0, 4);
    }

    int effectiveFrameSkip() {
        return resolveInt(host.globalFrameSkip(), isActive(), cur.frameSkip, 0, 3);
    }

    int effectiveNds3dScale() {
        return resolveInt(host.globalNds3dScale(), isActive(), cur.nds3dScale, 1, NdsToolsHelper.MAX_HD_SCALE);
    }

    void loadForRom(String romPath, String display, String coreName) {
        cur.reset();
        curDisplay = (display != null) ? display : "";
        curCore = (coreName != null) ? coreName : "";
        curKey = "";
        if (romPath == null || romPath.length() == 0) return;
        String key = "";
        try { key = host.nativeGameConfigKey(romPath); } catch (Throwable ignored) { }
        if (key == null || key.length() == 0) {
            key = fallbackKey(curCore, romPath);
        }
        curKey = key;
        File f = fileForKey(curKey);
        if (f != null && f.isFile()) {
            loadProfileFromFile(f, cur);
        }
    }

    private static String fallbackKey(String core, String path) {
        String c = (core == null || core.isEmpty()) ? "rom" : core.toLowerCase(java.util.Locale.US);
        long h = 1469598103934665603L;
        String s = c + "|" + path.replace('\\', '/');
        byte[] bytes = s.getBytes(StandardCharsets.UTF_8);
        for (byte b : bytes) {
            h ^= (b & 0xFFL);
            h *= 1099511628211L;
        }
        return c + "_" + String.format(java.util.Locale.US, "%016x", h);
    }

    private File fileForKey(String key) {
        if (key == null || key.length() == 0) return null;
        if (key.contains("..") || key.contains("/") || key.contains("\\")) return null;
        return new File(configDir(), key + ".cfg");
    }

    boolean saveCurrent() {
        if (!hasGame()) return false;
        File dir = configDir();
        if (!dir.exists() && !dir.mkdirs()) return false;
        File dst = fileForKey(curKey);
        if (dst == null) return false;
        File tmp = new File(dir, curKey + ".cfg.tmp");
        String body = serializeProfile(cur);
        FileOutputStream fos = null;
        try {
            fos = new FileOutputStream(tmp);
            fos.write(body.getBytes(StandardCharsets.UTF_8));
            fos.flush();
            fos.close();
            fos = null;
            if (dst.exists() && !dst.delete()) {
                Log.w("YCore", "pergame: old cfg delete failed");
            }
            if (!tmp.renameTo(dst)) {
                return false;
            }
            return true;
        } catch (Throwable e) {
            Log.w("YCore", "pergame save failed: " + e);
            return false;
        } finally {
            if (fos != null) {
                try { fos.close(); } catch (Throwable ignored) { }
            }
            if (tmp.exists() && !dst.equals(tmp)) {
                try { tmp.delete(); } catch (Throwable ignored) { }
            }
        }
    }

    boolean deleteCurrent() {
        if (!hasGame()) return false;
        cur.reset();
        File f = fileForKey(curKey);
        if (f != null && f.exists()) {
            f.delete();
        }
        return true;
    }

    int countEnabledProfiles() {
        File dir = configDir();
        if (!dir.isDirectory()) return 0;
        File[] files = dir.listFiles();
        if (files == null) return 0;
        int n = 0;
        Profile tmp = new Profile();
        for (File f : files) {
            if (f != null && f.isFile() && f.getName().endsWith(".cfg")) {
                tmp.reset();
                if (loadProfileFromFile(f, tmp) && tmp.enabled) n++;
            }
        }
        return n;
    }

    static String serializeProfile(Profile p) {
        StringBuilder sb = new StringBuilder(256);
        sb.append("version=1\n");
        sb.append("enabled=").append(p.enabled ? 1 : 0).append('\n');
        sb.append("shader=").append(p.shader < 0 ? -1 : clampInt(p.shader, 0, 7)).append('\n');
        sb.append("speedMilli=").append(p.speedMilli < 0 ? -1 : (p.speedMilli == 0 ? 0 : clampInt(p.speedMilli, 250, 8000))).append('\n');
        sb.append("layoutMode=").append(p.layoutMode < 0 ? -1 : clampInt(p.layoutMode, 0, 2)).append('\n');
        sb.append("swapScreens=").append(p.swapScreens < 0 ? -1 : clampInt(p.swapScreens, 0, 1)).append('\n');
        sb.append("stickMode=").append(p.stickMode < 0 ? -1 : clampInt(p.stickMode, 0, 2)).append('\n');
        sb.append("turboMode=").append(p.turboMode < 0 ? -1 : clampInt(p.turboMode, 0, 4)).append('\n');
        sb.append("turboHz=").append(p.turboHz < 0 ? -1 : clampInt(p.turboHz, 5, 30)).append('\n');
        sb.append("audioVolPct=").append(p.audioVolPct < 0 ? -1 : clampInt(p.audioVolPct, 0, 100)).append('\n');
        sb.append("aspectMode=").append(p.aspectMode < 0 ? -1 : clampInt(p.aspectMode, 0, 3)).append('\n');
        sb.append("integerScale=").append(p.integerScale < 0 ? -1 : clampInt(p.integerScale, 0, 1)).append('\n');
        sb.append("frameSkip=").append(p.frameSkip < 0 ? -1 : clampInt(p.frameSkip, 0, 3)).append('\n');
        sb.append("nds3dScale=").append(p.nds3dScale < 0 ? -1 : NdsToolsHelper.clampHdScale(p.nds3dScale)).append('\n');
        sb.append("gbPalette=").append(p.gbPalette < 0 ? -1 : clampInt(p.gbPalette, 0, 4)).append('\n');
        sb.append("autoSaveOnPause=").append(p.autoSaveOnPause < 0 ? -1 : clampInt(p.autoSaveOnPause, 0, 1)).append('\n');
        return sb.toString();
    }

    static boolean loadProfileFromFile(File f, Profile out) {
        out.reset();
        BufferedReader br = null;
        boolean any = false;
        try {
            br = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8));
            String line;
            while ((line = br.readLine()) != null) {
                line = line.trim();
                if (line.isEmpty() || line.startsWith("#")) continue;
                int eq = line.indexOf('=');
                if (eq <= 0) continue;
                String k = line.substring(0, eq).trim();
                String vs = line.substring(eq + 1).trim();
                int v;
                try { v = Integer.parseInt(vs); } catch (Throwable ignored) { continue; }
                if ("version".equals(k)) { any = true; }
                else if ("enabled".equals(k)) { out.enabled = (v != 0); any = true; }
                else if ("shader".equals(k)) { out.shader = (v < 0) ? -1 : clampInt(v, 0, 7); any = true; }
                else if ("speedMilli".equals(k)) { out.speedMilli = (v < 0) ? -1 : (v == 0 ? 0 : clampInt(v, 250, 8000)); any = true; }
                else if ("layoutMode".equals(k)) { out.layoutMode = (v < 0) ? -1 : clampInt(v, 0, 2); any = true; }
                else if ("swapScreens".equals(k)) { out.swapScreens = (v < 0) ? -1 : clampInt(v, 0, 1); any = true; }
                else if ("stickMode".equals(k)) { out.stickMode = (v < 0) ? -1 : clampInt(v, 0, 2); any = true; }
                else if ("turboMode".equals(k)) { out.turboMode = (v < 0) ? -1 : clampInt(v, 0, 4); any = true; }
                else if ("turboHz".equals(k)) { out.turboHz = (v < 0) ? -1 : clampInt(v, 5, 30); any = true; }
                else if ("audioVolPct".equals(k)) { out.audioVolPct = (v < 0) ? -1 : clampInt(v, 0, 100); any = true; }
                else if ("aspectMode".equals(k)) { out.aspectMode = (v < 0) ? -1 : clampInt(v, 0, 3); any = true; }
                else if ("integerScale".equals(k)) { out.integerScale = (v < 0) ? -1 : clampInt(v, 0, 1); any = true; }
                else if ("frameSkip".equals(k)) { out.frameSkip = (v < 0) ? -1 : clampInt(v, 0, 3); any = true; }
                else if ("nds3dScale".equals(k)) { out.nds3dScale = (v < 0) ? -1 : NdsToolsHelper.clampHdScale(v); any = true; }
                else if ("gbPalette".equals(k)) { out.gbPalette = (v < 0) ? -1 : clampInt(v, 0, 4); any = true; }
                else if ("autoSaveOnPause".equals(k)) { out.autoSaveOnPause = (v < 0) ? -1 : clampInt(v, 0, 1); any = true; }
            }
        } catch (Throwable e) {
            Log.w("YCore", "pergame load failed: " + e);
            return false;
        } finally {
            if (br != null) {
                try { br.close(); } catch (Throwable ignored) { }
            }
        }
        return any;
    }

    // 当开启本游戏独立配置时，抽屉/快捷操作自动写入当前游戏档而不覆盖全局
    boolean interceptShader(int nextShader) {
        if (!isActive()) return false;
        cur.shader = clampInt(nextShader, 0, 7);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptAspectMode(int mode) {
        if (!isActive()) return false;
        cur.aspectMode = clampInt(mode, 0, 3);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptIntegerScale(boolean on) {
        if (!isActive()) return false;
        cur.integerScale = on ? 1 : 0;
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptGbPalette(int pal) {
        if (!isActive()) return false;
        cur.gbPalette = clampInt(pal, 0, 4);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptFrameSkip(int mode) {
        if (!isActive()) return false;
        cur.frameSkip = clampInt(mode, 0, 3);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptNds3dScale(int scale) {
        if (!isActive()) return false;
        cur.nds3dScale = NdsToolsHelper.clampHdScale(scale);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptSpeed(int nextMilli) {
        if (!isActive()) return false;
        cur.speedMilli = (nextMilli == 0) ? 0 : clampInt(nextMilli, 250, 8000);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptLayoutMode(int nextMode) {
        if (!isActive()) return false;
        cur.layoutMode = clampInt(nextMode, 0, 2);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptSwapScreens(boolean swap) {
        if (!isActive()) return false;
        cur.swapScreens = swap ? 1 : 0;
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptStickMode(int mode) {
        if (!isActive()) return false;
        cur.stickMode = clampInt(mode, 0, 2);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    boolean interceptTurboMode(int mode) {
        if (!isActive()) return false;
        cur.turboMode = clampInt(mode, 0, 4);
        saveCurrent();
        host.onEffectiveSettingsChanged();
        return true;
    }

    private interface IntGetter {
        int get();
    }

    private interface IntSetter {
        void set(int value);
    }

    private void addSectionLabel(LinearLayout parent, Activity act, int fg, DisplayMetrics dm,
                                 String titleCn, boolean first) {
        TextView tv = new TextView(act);
        tv.setText(host.t(titleCn));
        tv.setTextColor((fg & 0x00FFFFFF) | 0xD8000000);
        tv.setTextSize(12f);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        tv.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, first ? 2f : 10f),
                0, UiStyle.dp(dm, 5f));
        parent.addView(tv);
    }

    private void addChipGroup(LinearLayout parent, Activity act, final ThemePaletteHelper.Colors th,
                              final DisplayMetrics dm, String titleCn, boolean first,
                              final String[] labels, final int[] values, int cols,
                              final IntGetter getter, final IntSetter setter,
                              java.util.List<Runnable> refreshers) {
        addSectionLabel(parent, act, th.fg, dm, titleCn, first);
        final Button[] btns = new Button[labels.length];
        final Runnable update = new Runnable() {
            @Override public void run() {
                int vNow = getter.get();
                for (int i = 0; i < btns.length; i++) {
                    UiStyle.styleSegmentPill(btns[i], values[i] == vNow,
                            th.dark, th.fg, th.accent, dm);
                }
            }
        };
        for (int i = 0; i < labels.length; i++) {
            final int val = values[i];
            Button b = new Button(act);
            b.setText(labels[i]);
            b.setSingleLine(true);
            b.setEllipsize(android.text.TextUtils.TruncateAt.END);
            b.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    setter.set(val);
                    saveCurrent();
                    host.onEffectiveSettingsChanged();
                    update.run();
                }
            });
            btns[i] = b;
        }
        update.run();
        refreshers.add(update);
        for (int start = 0; start < btns.length; start += cols) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            rlp.topMargin = UiStyle.dp(dm, start == 0 ? 0f : 5f);
            for (int c = 0; c < cols; c++) {
                int pos = start + c;
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (c > 0) lp.leftMargin = UiStyle.dp(dm, 5f);
                if (pos < btns.length) {
                    row.addView(btns[pos], lp);
                } else {
                    row.addView(new View(act), lp);
                }
            }
            parent.addView(row, rlp);
        }
    }

    private void addTriStateRow(LinearLayout parent, Activity act, final ThemePaletteHelper.Colors th,
                                final DisplayMetrics dm, String titleCn,
                                final IntGetter getter, final IntSetter setter,
                                java.util.List<Runnable> refreshers) {
        LinearLayout row = new LinearLayout(act);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        rlp.topMargin = UiStyle.dp(dm, 8f);

        TextView tv = new TextView(act);
        tv.setText(host.t(titleCn));
        tv.setTextColor(th.fg);
        tv.setTextSize(12.5f);
        tv.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.15f);
        row.addView(tv, tlp);

        final int[] vals = { -1, 1, 0 };
        final String[] lbls = { host.t("全局"), host.t("开"), host.t("关") };
        final Button[] btns = new Button[3];
        final Runnable update = new Runnable() {
            @Override public void run() {
                int vNow = getter.get();
                for (int i = 0; i < 3; i++) {
                    UiStyle.styleSegmentPill(btns[i], vals[i] == vNow,
                            th.dark, th.fg, th.accent, dm);
                }
            }
        };
        for (int i = 0; i < 3; i++) {
            final int val = vals[i];
            Button b = new Button(act);
            b.setText(lbls[i]);
            b.setSingleLine(true);
            b.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    setter.set(val);
                    saveCurrent();
                    host.onEffectiveSettingsChanged();
                    update.run();
                }
            });
            btns[i] = b;
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 0.65f);
            blp.leftMargin = UiStyle.dp(dm, 4f);
            row.addView(b, blp);
        }
        update.run();
        refreshers.add(update);
        parent.addView(row, rlp);
    }

    void showDialog() {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();

        if (!hasGame()) {
            String romNow = host.currentRomPath();
            if (romNow != null && romNow.length() > 0) {
                loadForRom(romNow, host.currentRomDisplay(), host.currentCoreName());
            }
        }
        if (!hasGame()) {
            host.toast(host.t("请先装载一个卡带"));
            return;
        }

        try { if (dlg != null) dlg.dismiss(); } catch (Throwable ignored) { }

        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(root, th.dark, th.bg, dm);

        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;
        LinearLayout headCard = new LinearLayout(act);
        headCard.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(headCard, th.dark, th.accent, dm);
        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hlp.bottomMargin = UiStyle.dp(dm, 8f);

        LinearLayout titleRow = new LinearLayout(act);
        titleRow.setOrientation(LinearLayout.HORIZONTAL);
        titleRow.setGravity(Gravity.CENTER_VERTICAL);
        String badgeLbl = (curCore != null && !curCore.isEmpty())
                ? curCore.toUpperCase(java.util.Locale.US) : "ROM";
        titleRow.addView(UiStyle.makeCoreBadge(act, badgeLbl, dm));

        TextView nameTv = new TextView(act);
        nameTv.setText(curDisplay.isEmpty() ? curKey : curDisplay);
        nameTv.setTextColor(th.fg);
        nameTv.setTextSize(14f);
        nameTv.setTypeface(Typeface.DEFAULT_BOLD);
        LinearLayout.LayoutParams nlp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        nlp.leftMargin = UiStyle.dp(dm, 8f);
        titleRow.addView(nameTv, nlp);
        headCard.addView(titleRow);

        final TextView subTv = new TextView(act);
        subTv.setTextSize(12f);
        subTv.setPadding(0, UiStyle.dp(dm, 6f), 0, 0);
        headCard.addView(subTv);
        root.addView(headCard, hlp);

        // 顶部可视化原地总开关（点击原地亮灭，绝不关闭重建对话框）
        final UiStyle.SwitchTile masterSwitch = UiStyle.makeSwitchTile(
                act, host.t("开启本游戏独立配置"),
                host.t("独立配置生效中"), host.t("当前跟随全局配置"),
                cur.enabled, th.dark, th.fg, th.accent, dm);
        LinearLayout.LayoutParams mslp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        mslp.bottomMargin = UiStyle.dp(dm, 8f);
        root.addView(masterSwitch.root, mslp);

        // 提示区（关闭独立配置时展示）
        final TextView tipTv = new TextView(act);
        tipTv.setText(host.t("开启后，可单独为当前游戏定制画质滤镜、倍速、双屏布局、操控与音量，切换其他游戏时自动恢复全局设置。"));
        tipTv.setTextColor(subFg);
        tipTv.setTextSize(12.5f);
        tipTv.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f));
        root.addView(tipTv);

        // 开启态内容容器（含 2 分页 Tab + 原地芯片矩阵 + 底部快捷操作条）
        final LinearLayout overrideWrap = new LinearLayout(act);
        overrideWrap.setOrientation(LinearLayout.VERTICAL);

        final java.util.List<Runnable> refreshers = new java.util.ArrayList<Runnable>();

        // 2 分页 Segmented Tab（画面 / 操控与音效）
        LinearLayout tabBar = new LinearLayout(act);
        tabBar.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams tblp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tblp.bottomMargin = UiStyle.dp(dm, 8f);
        final Button tabVideo = new Button(act);
        tabVideo.setText(host.t("画面"));
        final Button tabCtrl = new Button(act);
        tabCtrl.setText(host.t("操控与音效"));
        LinearLayout.LayoutParams t1 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        LinearLayout.LayoutParams t2 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        t2.leftMargin = UiStyle.dp(dm, 6f);
        tabBar.addView(tabVideo, t1);
        tabBar.addView(tabCtrl, t2);
        overrideWrap.addView(tabBar, tblp);

        final LinearLayout pageVideo = new LinearLayout(act);
        pageVideo.setOrientation(LinearLayout.VERTICAL);
        final LinearLayout pageCtrl = new LinearLayout(act);
        pageCtrl.setOrientation(LinearLayout.VERTICAL);

        final Runnable updateTabs = new Runnable() {
            @Override public void run() {
                UiStyle.styleSegmentPill(tabVideo, activeTab == 0, th.dark, th.fg, th.accent, dm);
                UiStyle.styleSegmentPill(tabCtrl, activeTab == 1, th.dark, th.fg, th.accent, dm);
                pageVideo.setVisibility(activeTab == 0 ? View.VISIBLE : View.GONE);
                pageCtrl.setVisibility(activeTab == 1 ? View.VISIBLE : View.GONE);
            }
        };
        tabVideo.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                activeTab = 0;
                updateTabs.run();
            }
        });
        tabCtrl.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                activeTab = 1;
                updateTabs.run();
            }
        });
        updateTabs.run();

        // ---- 分页 0：画面与显示覆盖 ----
        String[] shaderLabels = new String[9];
        int[] shaderVals = new int[9];
        shaderLabels[0] = host.t("全局");
        shaderVals[0] = -1;
        for (int i = 0; i < 8; i++) {
            shaderLabels[i + 1] = host.t(I18nCatalog.shaderLabel(i));
            shaderVals[i + 1] = i;
        }
        addChipGroup(pageVideo, act, th, dm, "画质滤镜", true, shaderLabels, shaderVals, 3,
                new IntGetter() { @Override public int get() { return cur.shader; } },
                new IntSetter() { @Override public void set(int v) { cur.shader = v; } },
                refreshers);

        String[] aspectLabels = { host.t("全局"), host.t("原始"), "4:3", "16:9", host.t("铺满") };
        int[] aspectVals = { -1, 0, 1, 2, 3 };
        addChipGroup(pageVideo, act, th, dm, "屏幕宽高比", false, aspectLabels, aspectVals, 5,
                new IntGetter() { @Override public int get() { return cur.aspectMode; } },
                new IntSetter() { @Override public void set(int v) { cur.aspectMode = v; } },
                refreshers);

        String[] skipLabels = { host.t("全局"), host.t("满帧"), host.t("智能"), host.t("跳1帧"), host.t("跳2帧") };
        int[] skipVals = { -1, 0, 1, 2, 3 };
        addChipGroup(pageVideo, act, th, dm, "动态跳帧", false, skipLabels, skipVals, 5,
                new IntGetter() { @Override public int get() { return cur.frameSkip; } },
                new IntSetter() { @Override public void set(int v) { cur.frameSkip = v; } },
                refreshers);

        String[] nds3dLabels = { host.t("全局"), "1×", "2×", "3×", "4× 2D", "5× 2D", "6× 2D" };
        int[] nds3dVals = { -1, 1, 2, 3, 4, 5, 6 };
        addChipGroup(pageVideo, act, th, dm, "NDS 全屏高清 (2D+3D)", false, nds3dLabels, nds3dVals, 4,
                new IntGetter() { @Override public int get() { return cur.nds3dScale; } },
                new IntSetter() { @Override public void set(int v) { cur.nds3dScale = v; } },
                refreshers);
        NdsToolsHelper.addHdHint(pageVideo, th, dm, host::t);

        String[] layLabels = { host.t("全局"), host.t("上下"), host.t("仅上"), host.t("仅下") };
        int[] layVals = { -1, 0, 1, 2 };
        addChipGroup(pageVideo, act, th, dm, "双屏模式", false, layLabels, layVals, 4,
                new IntGetter() { @Override public int get() { return cur.layoutMode; } },
                new IntSetter() { @Override public void set(int v) { cur.layoutMode = v; } },
                refreshers);

        String[] gbLabels = { host.t("全局"), host.t("原色"), host.t("绿屏"), host.t("经典灰"), host.t("琥珀"), host.t("冰蓝") };
        int[] gbVals = { -1, 0, 1, 2, 3, 4 };
        addChipGroup(pageVideo, act, th, dm, "GB 经典调色板", false, gbLabels, gbVals, 3,
                new IntGetter() { @Override public int get() { return cur.gbPalette; } },
                new IntSetter() { @Override public void set(int v) { cur.gbPalette = v; } },
                refreshers);

        addTriStateRow(pageVideo, act, th, dm, "整数像素缩放",
                new IntGetter() { @Override public int get() { return cur.integerScale; } },
                new IntSetter() { @Override public void set(int v) { cur.integerScale = v; } },
                refreshers);
        addTriStateRow(pageVideo, act, th, dm, "交换上下屏",
                new IntGetter() { @Override public int get() { return cur.swapScreens; } },
                new IntSetter() { @Override public void set(int v) { cur.swapScreens = v; } },
                refreshers);

        // ---- 分页 1：操控、倍速与音效覆盖 ----
        String[] speedLabels = { host.t("全局"), "0.5×", "1×", "1.5×", "2×", "3×", "4×", host.t("不限") };
        addChipGroup(pageCtrl, act, th, dm, "游戏倍速", true, speedLabels, SPEED_OPTS, 4,
                new IntGetter() { @Override public int get() { return cur.speedMilli; } },
                new IntSetter() { @Override public void set(int v) { cur.speedMilli = v; } },
                refreshers);

        String[] volLabels = { host.t("全局"), "0%", "25%", "50%", "75%", "100%" };
        addChipGroup(pageCtrl, act, th, dm, "独立音量", false, volLabels, VOL_OPTS, 3,
                new IntGetter() { @Override public int get() { return cur.audioVolPct; } },
                new IntSetter() { @Override public void set(int v) { cur.audioVolPct = v; } },
                refreshers);

        String[] stickLabels = { host.t("全局"), host.t("十字"), host.t("摇杆"), host.t("滑动") };
        int[] stickVals = { -1, 0, 1, 2 };
        addChipGroup(pageCtrl, act, th, dm, "左侧操控", false, stickLabels, stickVals, 4,
                new IntGetter() { @Override public int get() { return cur.stickMode; } },
                new IntSetter() { @Override public void set(int v) { cur.stickMode = v; } },
                refreshers);

        String[] turboLabels = { host.t("全局"), host.t("关"), "A", "B", "A+B" };
        int[] turboVals = { -1, 0, 1, 2, 3 };
        addChipGroup(pageCtrl, act, th, dm, "连发键", false, turboLabels, turboVals, 5,
                new IntGetter() { @Override public int get() { return cur.turboMode; } },
                new IntSetter() { @Override public void set(int v) { cur.turboMode = v; } },
                refreshers);

        addTriStateRow(pageCtrl, act, th, dm, "切后台自动存档",
                new IntGetter() { @Override public int get() { return cur.autoSaveOnPause; } },
                new IntSetter() { @Override public void set(int v) { cur.autoSaveOnPause = v; } },
                refreshers);

        overrideWrap.addView(pageVideo);
        overrideWrap.addView(pageCtrl);

        // 底部 2 格快捷操作条（复制全局 / 清除独立配置），点击原地刷新全部芯片
        LinearLayout actionRow = new LinearLayout(act);
        actionRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams arlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        arlp.topMargin = UiStyle.dp(dm, 12f);

        final Runnable refreshAll = new Runnable() {
            @Override public void run() {
                int savedTotal = countEnabledProfiles();
                String stateTxt = cur.enabled ? host.t("独立配置生效中") : host.t("当前跟随全局配置");
                subTv.setText(stateTxt + " · " + host.t("已独立配置游戏数：") + savedTotal);
                subTv.setTextColor(cur.enabled ? th.accent : subFg);
                UiStyle.updateSwitchTile(masterSwitch, cur.enabled,
                        host.t("独立配置生效中"), host.t("当前跟随全局配置"),
                        th.dark, th.fg, th.accent, dm);
                tipTv.setVisibility(cur.enabled ? View.GONE : View.VISIBLE);
                overrideWrap.setVisibility(cur.enabled ? View.VISIBLE : View.GONE);
                for (Runnable r : refreshers) r.run();
            }
        };

        masterSwitch.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                cur.enabled = !cur.enabled;
                saveCurrent();
                host.onEffectiveSettingsChanged();
                host.toast(cur.enabled ? host.t("已开启本游戏独立配置") : host.t("已切回全局配置"));
                refreshAll.run();
            }
        });

        Button copyBtn = new Button(act);
        copyBtn.setText(host.t("复制当前全局"));
        UiStyle.styleCompactPill(copyBtn, false, true, th.dark, th.fg, th.accent, dm);
        copyBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                cur.shader = host.globalShader();
                cur.speedMilli = host.globalSpeedMilli();
                cur.layoutMode = host.globalLayoutMode();
                cur.swapScreens = host.globalSwapScreens() ? 1 : 0;
                cur.stickMode = host.globalStickMode();
                cur.turboMode = host.globalTurboMode();
                cur.audioVolPct = host.globalAudioVolPct();
                cur.aspectMode = host.globalAspectMode();
                cur.integerScale = host.globalIntegerScale() ? 1 : 0;
                cur.gbPalette = host.globalGbPalette();
                cur.frameSkip = host.globalFrameSkip();
                cur.nds3dScale = host.globalNds3dScale();
                cur.autoSaveOnPause = host.globalAutoSaveOnPause() ? 1 : 0;
                saveCurrent();
                host.onEffectiveSettingsChanged();
                host.toast(host.t("已复制全局设定到本游戏"));
                refreshAll.run();
            }
        });
        actionRow.addView(copyBtn, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button delBtn = new Button(act);
        delBtn.setText(host.t("清除本游戏独立配置"));
        UiStyle.styleCompactPill(delBtn, false, true, th.dark, th.fg, th.accent, dm);
        delBtn.setTextColor(0xFFFF6E7A);
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        dlp.leftMargin = UiStyle.dp(dm, 6f);
        delBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                deleteCurrent();
                host.onEffectiveSettingsChanged();
                host.toast(host.t("已清除本游戏独立配置"));
                refreshAll.run();
            }
        });
        actionRow.addView(delBtn, dlp);
        overrideWrap.addView(actionRow, arlp);

        root.addView(overrideWrap);
        refreshAll.run();

        ScrollView sc = new ScrollView(act);
        sc.addView(root);
        dlg = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("本游戏独立配置"))
                .setView(sc)
                .setNegativeButton(host.t("关闭"), null)
                .show();
    }
}
