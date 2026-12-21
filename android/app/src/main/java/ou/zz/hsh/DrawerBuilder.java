package ou.zz.hsh;

import android.app.Activity;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.os.Build;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewParent;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1835 / R1873: 游戏内控制中心 3.0（顶部高频仪表盘 + 4 分页 Tab + 12 项可视化即时开关 + 分段直选，零块注释）
final class DrawerBuilder {

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        void setStatus(String s);
        ScrollView drawerScroll();
        void onDrawerTitleCreated(TextView title);
        void onDrawerRecBtnCreated(Button recBtn);
        void onCloseDrawer();
        void onToggleDrawer();
        Button screenBtn();
        Button padBtn();
        Button libBtn();
        Button changeBtn();
        Button calBtn();
        Button themeBtn();
        Button langBtn();
        PadView padView();
        GamepadManager gamepadMgr();
        MiniKeyboardOverlay miniKbd();
        String currentCoreName();
        boolean isRecordingNow();
        boolean isPaused();
        void setPaused(boolean p);
        boolean isAudioMuted();
        void setAudioMuted(boolean muted);
        boolean isFpsShown();
        void toggleFpsOverlay();
        boolean isSmooth120Enabled();
        void setSmooth120Enabled(boolean on);
        boolean isIntegerScaleEnabled();
        void setIntegerScaleEnabled(boolean on);
        boolean isSwapScreensEnabled();
        boolean isQuickBarVisible();
        int getLayoutMode();
        void setLayoutMode(int mode);
        int effectiveShader();
        int effectiveAspectMode();
        int effectiveNds3dScale();
        int effectiveStickMode();
        int effectiveTurboMode();
        boolean isPerGameActive();
        void onSelectShader(int mode);
        void onSelectAspectMode(int mode);
        void onSelectNds3dScale(int scale);
        void onSelectLayoutMode(int mode);
        void onSelectStickMode(int mode);
        void onSelectTurboMode(int mode);
        int currentPalette();
        void onSelectPalette(int idx);
        void onSelectFineSpeed(int milli);
        void showPerGameConfig();
        void showNdsTools();
        void showDisplayOptions();
        void showAdvancedControls();
        void showMemSearch();
        void showCheatDb();
        void showBiosManager();
        int discCount();
        int discIndex();
        void showDiscSwapDialog();
        void nativeSetShader(int mode);
        void nativeSetZoom(float z);
        void enterLayoutEditMode();
        void toggleSwapScreens();
        void applyOrientation(int mode);
        void showSlots();
        void showRewindDialog();
        void showCheats();
        int currentSpeedMilli();
        void showSpeedPicker();
        void takeShot();
        void toggleRecording();
        int recQuality();
        void setRecQuality(int idx);
        void cycleRecQuality();
        void showRecordings();
        void showCheatTextDialog();
        void toggleQuickBar();
        void vibrateKey();
        void showAbout();
        void exportAllSaves();
        void showBackupRestore();
        void returnToHomeHub();
        void captureCurrentAsCover();
        String lastAutoSaveTime();
        void onAutoSaveConfigChanged();
        void showPerfPanel();
        void exportLogs();
        void cyclePadPreset();
        void cyclePalette();
        void resetAllSettings();
        void refillDrawer();
    }

    private static final float[] ALPHA_STEPS = { 0.45f, 0.75f, 1.0f };
    private static final int[] QUICK_SPEEDS = { 500, 1000, 1500, 2000, 3000, 4000 };
    private static final int TAB_COUNT = 4;

    private final Host host;
    private final SharedPreferences prefs;

    // 记忆当前停靠分页（0=开关 1=画面 2=操控 3=工具），重开菜单不丢位置
    private int activeTab = 0;
    private final Button[] tabBtns = new Button[TAB_COUNT];
    private final LinearLayout[] tabPages = new LinearLayout[TAB_COUNT];
    // 当前正在填充的分页容器（使 drawerHeader(box, ...) 与 addToBox(box, ...) 自动归入对应分页）
    private LinearLayout activeSection = null;
    // 可选 2 列目标行：若非 null，则下一次 addToBox(box, v) 自动以等宽列加入该双列行
    private LinearLayout activeGridRow = null;
    private boolean activeGridFirst = true;

    DrawerBuilder(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    String t(String cn) { return host.t(cn); }
    void toast(String m) { host.toast(m); }
    void showSlots() { host.showSlots(); }
    void showRewindDialog() { host.showRewindDialog(); }
    void showCheats() { host.showCheats(); }
    void takeShot() { host.takeShot(); }
    void applyOrientation(int mode) { host.applyOrientation(mode); }
    void cyclePalette() { host.cyclePalette(); }
    void vibrateKey() { host.vibrateKey(); }
    void refillDrawer() { host.refillDrawer(); }
    void showCheatTextDialog() { host.showCheatTextDialog(); }
    void showPerfPanel() { host.showPerfPanel(); }
    void exportLogs() { host.exportLogs(); }

    void fill(android.widget.LinearLayout box) { fillDrawer(box); }

    int getActiveTab() { return activeTab; }

    void selectTab(int idx) {
        if (idx < 0 || idx >= TAB_COUNT) idx = 0;
        final boolean changed = (idx != activeTab);
        activeTab = idx;
        applyTabVisibility();
        if (changed) {
            final ScrollView sv = host.drawerScroll();
            if (sv != null) sv.scrollTo(0, 0);
        }
    }

    private void applyTabVisibility() {
        final Activity act = host.activity();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final ThemePaletteHelper.Colors th = host.themeColors();
        for (int i = 0; i < TAB_COUNT; i++) {
            final boolean sel = (i == activeTab);
            if (tabBtns[i] != null) {
                UiStyle.styleTabPill(tabBtns[i], sel, th.dark, th.fg, th.accent, dm);
            }
            if (tabPages[i] != null) {
                tabPages[i].setVisibility(sel ? View.VISIBLE : View.GONE);
            }
        }
    }

    // R1229 / R1873: 分组小标题（自动归属当前分页容器）
    private TextView drawerHeader(android.widget.LinearLayout box, String cn) {
        TextView h = new TextView(host.activity());
        h.setText(t(cn));
        final ThemePaletteHelper.Colors th = host.themeColors();
        UiStyle.styleSectionHeader(h, th.accent, host.activity().getResources().getDisplayMetrics());
        LinearLayout target = (activeSection != null) ? activeSection : box;
        target.addView(h);
        return h;
    }

    // R1318f: 把控件从旧父容器摘下（幂等）—— 防 "child already has a parent"
    private void detachFromParent(View v) {
        if (v == null) return;
        ViewParent p = v.getParent();
        if (p instanceof ViewGroup) {
            ((ViewGroup) p).removeView(v);
        }
    }

    // R1318f / R1873: 把成员按钮挂载到当前分页或 2 列网格行中
    private void addToBox(android.widget.LinearLayout box, View v) {
        if (v == null || box == null) return;
        detachFromParent(v);
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = host.activity().getResources().getDisplayMetrics();
        if (activeGridRow != null) {
            if (v instanceof Button) {
                styleCompactGridButton((Button) v, false, th, dm);
            }
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (!activeGridFirst) lp.leftMargin = UiStyle.dp(dm, 6f);
            activeGridFirst = false;
            activeGridRow.addView(v, lp);
            return;
        }
        if (v instanceof Button) {
            UiStyle.styleDrawerRow((Button) v, th.dark, th.fg, th.accent, false, dm);
        }
        LinearLayout target = (activeSection != null) ? activeSection : box;
        target.addView(v);
    }

    private void styleCompactGridButton(Button b, boolean highlight,
                                        ThemePaletteHelper.Colors th, DisplayMetrics dm) {
        UiStyle.styleDrawerRow(b, th.dark, th.fg, th.accent, highlight, dm);
        b.setGravity(Gravity.CENTER);
        b.setTextSize(12.2f);
        b.setMinHeight(UiStyle.dp(dm, 40f));
        b.setMinimumHeight(UiStyle.dp(dm, 40f));
        final int px = UiStyle.dp(dm, 8f);
        final int py = UiStyle.dp(dm, 7f);
        b.setPadding(px, py, px, py);
    }

    private Button drawerBtn(String text, View.OnClickListener l) {
        Button b = new Button(host.activity());
        b.setText(text);
        final ThemePaletteHelper.Colors th = host.themeColors();
        UiStyle.styleDrawerRow(b, th.dark, th.fg, th.accent, false,
                host.activity().getResources().getDisplayMetrics());
        b.setOnClickListener(l);
        b.setSingleLine(false);   // R1278: 大字号下不截断
        return b;
    }

    private Button gridBtn(String text, boolean highlight, View.OnClickListener l) {
        Button b = drawerBtn(text, l);
        styleCompactGridButton(b, highlight, host.themeColors(),
                host.activity().getResources().getDisplayMetrics());
        return b;
    }

    private LinearLayout newHorizontalRow(LinearLayout parent, float topMarginDp, DisplayMetrics dm) {
        LinearLayout row = new LinearLayout(host.activity());
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = UiStyle.dp(dm, topMarginDp);
        parent.addView(row, lp);
        return row;
    }

    private void addTwoColRow(LinearLayout parent, View left, View right, DisplayMetrics dm) {
        LinearLayout row = newHorizontalRow(parent, 6f, dm);
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        row.addView(left, l1);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        l2.leftMargin = UiStyle.dp(dm, 6f);
        row.addView(right, l2);
    }

    private interface SegCallback {
        void onSelect(int index);
    }

    // R1873: 通用分段胶囊直选条（带小标题，点击原地切换选中态，不重刷滚回顶部）
    private Button[] addSegmentedRow(LinearLayout parent, String labelCn, String[] optLabels,
                                     final int initialIdx, final SegCallback cb,
                                     final ThemePaletteHelper.Colors th, final DisplayMetrics dm) {
        return addSegmentedRow(parent, labelCn, optLabels, initialIdx, cb, th, dm, optLabels.length);
    }

    private Button[] addSegmentedRow(LinearLayout parent, String labelCn, String[] optLabels,
                                     final int initialIdx, final SegCallback cb,
                                     final ThemePaletteHelper.Colors th, final DisplayMetrics dm, int columns) {
        final Activity act = host.activity();
        TextView lbl = new TextView(act);
        lbl.setText(t(labelCn));
        lbl.setTextColor((th.fg & 0x00FFFFFF) | 0xCC000000);
        lbl.setTextSize(11.5f);
        lbl.setTypeface(Typeface.DEFAULT_BOLD);
        lbl.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 9f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f));
        parent.addView(lbl);

        LinearLayout row = newHorizontalRow(parent, 0f, dm);
        final Button[] btns = new Button[optLabels.length];
        for (int i = 0; i < optLabels.length; i++) {
            if (i > 0 && i % columns == 0) row = newHorizontalRow(parent, 5f, dm);
            final int idx = i;
            Button b = new Button(act);
            b.setText(optLabels[i]);
            UiStyle.styleSegmentPill(b, i == initialIdx, th.dark, th.fg, th.accent, dm);
            b.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    for (int k = 0; k < btns.length; k++) {
                        UiStyle.styleSegmentPill(btns[k], k == idx, th.dark, th.fg, th.accent, dm);
                    }
                    if (cb != null) cb.onSelect(idx);
                }
            });
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (i % columns != 0) lp.leftMargin = UiStyle.dp(dm, 4f);
            row.addView(b, lp);
            btns[i] = b;
        }
        return btns;
    }

    // R1873: 画质滤镜 8 选 1 双列芯片网格（直选任意滤镜，告别连点 8 次循环）
    private void buildShaderGrid(LinearLayout parent, final ThemePaletteHelper.Colors th,
                                 final DisplayMetrics dm) {
        final Activity act = host.activity();
        TextView lbl = new TextView(act);
        lbl.setText(t("画质滤镜（直选）"));
        lbl.setTextColor((th.fg & 0x00FFFFFF) | 0xCC000000);
        lbl.setTextSize(11.5f);
        lbl.setTypeface(Typeface.DEFAULT_BOLD);
        lbl.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f));
        parent.addView(lbl);

        final int curShader = host.effectiveShader();
        final Button[] chips = new Button[8];
        for (int i = 0; i < 8; i++) {
            final int mode = i;
            Button b = new Button(act);
            b.setText(t(I18nCatalog.shaderLabel(i)));
            UiStyle.styleSegmentPill(b, i == curShader, th.dark, th.fg, th.accent, dm);
            b.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    host.onSelectShader(mode);
                    for (int k = 0; k < chips.length; k++) {
                        UiStyle.styleSegmentPill(chips[k], k == mode, th.dark, th.fg, th.accent, dm);
                    }
                    String nm = t(I18nCatalog.shaderLabel(mode));
                    host.setStatus(t("画质滤镜：") + nm);
                    toast(t("画质滤镜：") + nm);
                }
            });
            chips[i] = b;
        }
        for (int r = 0; r < 8; r += 2) {
            addTwoColRow(parent, chips[r], chips[r + 1], dm);
        }
    }

    private interface SwitchAction {
        boolean onToggle(boolean nextChecked);
    }

    private UiStyle.SwitchTile makeBoundSwitch(final String titleCn, final String onSubCn,
                                               final String offSubCn, boolean initial,
                                               final SwitchAction action,
                                               final ThemePaletteHelper.Colors th,
                                               final DisplayMetrics dm) {
        final boolean[] state = { initial };
        final UiStyle.SwitchTile st = UiStyle.makeSwitchTile(
                host.activity(), t(titleCn), t(onSubCn), t(offSubCn),
                initial, th.dark, th.fg, th.accent, dm);
        st.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean next = !state[0];
                if (action != null) next = action.onToggle(next);
                state[0] = next;
                UiStyle.updateSwitchTile(st, next, t(onSubCn), t(offSubCn),
                        th.dark, th.fg, th.accent, dm);
            }
        });
        return st;
    }

    private void fillDrawer(android.widget.LinearLayout box) {
        box.removeAllViews();
        activeSection = null;
        activeGridRow = null;
        activeGridFirst = true;

        final Activity act = host.activity();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final ScrollView drawerScroll = host.drawerScroll();
        if (drawerScroll != null) {
            UiStyle.styleDrawerContainer(drawerScroll, th.dark, th.bg, th.accent, dm);
            if (Build.VERSION.SDK_INT >= 21) drawerScroll.setClipToOutline(true);
            box.setBackgroundColor(0x00000000);
            final int p = UiStyle.dp(dm, 10f);
            box.setPadding(p, p, p, p);
        } else {
            UiStyle.styleDrawerContainer(box, th.dark, th.bg, th.accent, dm);
        }

        final Button screenBtn = host.screenBtn();
        final Button padBtn = host.padBtn();
        final Button libBtn = host.libBtn();
        final Button changeBtn = host.changeBtn();
        final Button calBtn = host.calBtn();
        final Button themeBtn = host.themeBtn();
        final Button langBtn = host.langBtn();
        final PadView pad = host.padView();

        // ==================== 1. 顶部精简标题栏（标题 + 实时机种/倍速徽章 + 返回大厅 + 关闭）====================
        final TextView stateBadge = new TextView(act);
        {
            LinearLayout hdr = new LinearLayout(act);
            hdr.setOrientation(LinearLayout.HORIZONTAL);
            hdr.setGravity(Gravity.CENTER_VERTICAL);

            LinearLayout titleWrap = new LinearLayout(act);
            titleWrap.setOrientation(LinearLayout.VERTICAL);
            final TextView title = new TextView(act);
            host.onDrawerTitleCreated(title);
            title.setText(t("控制中心"));
            title.setTextColor(th.fg);
            title.setTextSize(15.5f);
            title.setTypeface(Typeface.DEFAULT_BOLD);
            titleWrap.addView(title);

            final String coreRaw = host.currentCoreName();
            final String coreTag = (coreRaw != null && coreRaw.length() > 0)
                    ? coreRaw.toUpperCase(java.util.Locale.US) : "Y";
            final String spdLbl = DisplayOptionsHelper.fineSpeedLabel(host.currentSpeedMilli());
            stateBadge.setText(coreTag + " · " + (host.isPaused() ? t("已暂停") : spdLbl));
            stateBadge.setTextColor(th.accent);
            stateBadge.setTextSize(11f);
            stateBadge.setTypeface(Typeface.DEFAULT_BOLD);
            titleWrap.addView(stateBadge);

            hdr.addView(titleWrap, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            // 醒目红色紧凑「返回大厅」（点前弹窗确认，防误触）
            Button exitHubBtn = new Button(act);
            exitHubBtn.setText(t("返回大厅"));
            exitHubBtn.setTextColor(0xFFFFFFFF);
            exitHubBtn.setTextSize(11.8f);
            exitHubBtn.setTypeface(Typeface.DEFAULT_BOLD);
            exitHubBtn.setAllCaps(false);
            exitHubBtn.setSingleLine(true);
            exitHubBtn.setBackground(UiStyle.rounded(
                    th.dark ? 0xFFD92D20 : 0xFFDC2626,
                    th.dark ? 0xFFFCA5A5 : 0xFFB91C1C,
                    14f, 1.0f, dm));
            exitHubBtn.setMinHeight(UiStyle.dp(dm, 32f));
            exitHubBtn.setMinimumHeight(UiStyle.dp(dm, 32f));
            exitHubBtn.setMinWidth(UiStyle.dp(dm, 58f));
            exitHubBtn.setMinimumWidth(UiStyle.dp(dm, 58f));
            exitHubBtn.setPadding(UiStyle.dp(dm, 10f), UiStyle.dp(dm, 4f),
                    UiStyle.dp(dm, 10f), UiStyle.dp(dm, 4f));
            if (Build.VERSION.SDK_INT >= 21) exitHubBtn.setStateListAnimator(null);
            exitHubBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    host.onCloseDrawer();
                    host.returnToHomeHub();
                }
            });
            LinearLayout.LayoutParams elp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            elp.rightMargin = UiStyle.dp(dm, 6f);
            hdr.addView(exitHubBtn, elp);

            Button closeBtn = new Button(act);
            closeBtn.setText(t("关闭"));
            UiStyle.styleHudPill(closeBtn, th.dark, th.bg, th.fg, th.accent, dm);
            closeBtn.setMinHeight(UiStyle.dp(dm, 32f));
            closeBtn.setMinimumHeight(UiStyle.dp(dm, 32f));
            closeBtn.setTextSize(11.8f);
            closeBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onCloseDrawer(); }
            });
            hdr.addView(closeBtn);
            box.addView(hdr);
        }

        // ==================== 2. 顶部高频 4 格主磁贴（0 滑动直达：继续/暂停、倍速、存档槽、倒带）====================
        {
            LinearLayout qRow = newHorizontalRow(box, 8f, dm);
            final Button pauseTile = new Button(act);
            final boolean pNow = host.isPaused();
            pauseTile.setText(pNow ? ("▶\n" + t("继续")) : ("⏸\n" + t("暂停")));
            UiStyle.styleQuickTile(pauseTile, pNow, th.dark, th.fg, th.accent, dm);
            pauseTile.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    boolean nextP = !host.isPaused();
                    host.setPaused(nextP);
                    pauseTile.setText(nextP ? ("▶\n" + t("继续")) : ("⏸\n" + t("暂停")));
                    UiStyle.styleQuickTile(pauseTile, nextP, th.dark, th.fg, th.accent, dm);
                    final String cn = host.currentCoreName();
                    final String tag = (cn != null && cn.length() > 0) ? cn.toUpperCase(java.util.Locale.US) : "Y";
                    stateBadge.setText(tag + " · " + (nextP ? t("已暂停")
                            : DisplayOptionsHelper.fineSpeedLabel(host.currentSpeedMilli())));
                    host.setStatus(nextP ? t("已暂停（点「继续」恢复）") : t("继续"));
                }
            });

            final Button spdTile = new Button(act);
            final String spdText = DisplayOptionsHelper.fineSpeedLabel(host.currentSpeedMilli());
            spdTile.setText("⚡\n" + spdText);
            UiStyle.styleQuickTile(spdTile, host.currentSpeedMilli() != 1000, th.dark, th.fg, th.accent, dm);
            spdTile.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.showSpeedPicker(); }
            });

            final Button slotTile = new Button(act);
            slotTile.setText("💾\n" + t("存档槽"));
            UiStyle.styleQuickTile(slotTile, false, th.dark, th.fg, th.accent, dm);
            slotTile.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { showSlots(); }
            });

            final Button rwTile = drawerBtn(t("倒带"), new View.OnClickListener() {
                @Override public void onClick(View v) { showRewindDialog(); }
            });
            rwTile.setText("⏪\n" + t("倒带"));
            UiStyle.styleQuickTile(rwTile, false, th.dark, th.fg, th.accent, dm);

            Button[] qTiles = { pauseTile, spdTile, slotTile, rwTile };
            for (int i = 0; i < qTiles.length; i++) {
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (i > 0) lp.leftMargin = UiStyle.dp(dm, 5f);
                qRow.addView(qTiles[i], lp);
            }

            // R1886: 顶部 0 滑动 6 档快捷倍速直选条（0.5x..4x 一键直切，原位同步 stateBadge 与 spdTile）
            LinearLayout spdRow = newHorizontalRow(box, 6f, dm);
            final Button[] spdChips = new Button[QUICK_SPEEDS.length];
            final int initSpd = host.currentSpeedMilli();
            for (int i = 0; i < QUICK_SPEEDS.length; i++) {
                final int milli = QUICK_SPEEDS[i];
                final Button sb = new Button(act);
                sb.setText(DisplayOptionsHelper.fineSpeedLabel(milli));
                UiStyle.styleMicroChip(sb, milli == initSpd, th.dark, th.fg, th.accent, dm);
                sb.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        host.onSelectFineSpeed(milli);
                        final String lbl = DisplayOptionsHelper.fineSpeedLabel(milli);
                        spdTile.setText("⚡\n" + lbl);
                        UiStyle.styleQuickTile(spdTile, milli != 1000, th.dark, th.fg, th.accent, dm);
                        final String cn = host.currentCoreName();
                        final String tag = (cn != null && cn.length() > 0)
                                ? cn.toUpperCase(java.util.Locale.US) : "Y";
                        stateBadge.setText(tag + " · " + (host.isPaused() ? t("已暂停") : lbl));
                        for (int k = 0; k < spdChips.length; k++) {
                            UiStyle.styleMicroChip(spdChips[k], QUICK_SPEEDS[k] == milli,
                                    th.dark, th.fg, th.accent, dm);
                        }
                    }
                });
                spdChips[i] = sb;
                LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (i > 0) slp.leftMargin = UiStyle.dp(dm, 4f);
                spdRow.addView(sb, slp);
            }
        }

        // ==================== 3. 4 格微型快捷动作条（截图 / 录屏 / 静音 / 横竖屏）====================
        final Button muteChip = new Button(act);
        final UiStyle.SwitchTile[] muteTileRef = new UiStyle.SwitchTile[1];
        {
            LinearLayout mRow = newHorizontalRow(box, 6f, dm);
            Button dShot = new Button(act);
            dShot.setText("📷 " + t("截图"));
            UiStyle.styleMicroChip(dShot, false, th.dark, th.fg, th.accent, dm);
            dShot.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { takeShot(); }
            });

            final Button dRec = new Button(act);
            final boolean recNow = host.isRecordingNow();
            dRec.setText(recNow ? t("● 停止录屏") : ("⏺ " + t("录屏")));
            UiStyle.styleMicroChip(dRec, recNow, th.dark, th.fg, 0xFFEF4444, dm);
            dRec.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    host.toggleRecording();
                    boolean on = host.isRecordingNow();
                    dRec.setText(on ? t("● 停止录屏") : ("⏺ " + t("录屏")));
                    UiStyle.styleMicroChip(dRec, on, th.dark, th.fg, 0xFFEF4444, dm);
                }
            });
            host.onDrawerRecBtnCreated(dRec);

            final boolean mutedNow = host.isAudioMuted();
            muteChip.setText(mutedNow ? ("🔇 " + t("静音")) : ("🔊 " + t("有声")));
            UiStyle.styleMicroChip(muteChip, mutedNow, th.dark, th.fg, th.accent, dm);
            muteChip.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    boolean nextM = !host.isAudioMuted();
                    host.setAudioMuted(nextM);
                    muteChip.setText(nextM ? ("🔇 " + t("静音")) : ("🔊 " + t("有声")));
                    UiStyle.styleMicroChip(muteChip, nextM, th.dark, th.fg, th.accent, dm);
                    if (muteTileRef[0] != null) {
                        UiStyle.updateSwitchTile(muteTileRef[0], nextM, t("已静音"), t("正常发声"),
                                th.dark, th.fg, th.accent, dm);
                    }
                    toast(nextM ? t("已静音音频") : t("已恢复声音"));
                }
            });

            Button rotChip = new Button(act);
            rotChip.setText("🔄 " + t("横竖屏"));
            UiStyle.styleMicroChip(rotChip, false, th.dark, th.fg, th.accent, dm);
            rotChip.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    int nextO = (prefs.getInt("emu.orient", 0) + 1) % 2;
                    prefs.edit().putInt("emu.orient", nextO).apply();
                    applyOrientation(nextO);
                }
            });

            Button[] mChips = { dShot, dRec, muteChip, rotChip };
            for (int i = 0; i < mChips.length; i++) {
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (i > 0) lp.leftMargin = UiStyle.dp(dm, 5f);
                mRow.addView(mChips[i], lp);
            }
        }

        // 多碟游戏醒目换碟横幅（单碟完全隐藏，零视觉噪声）
        final int discCntNow = host.discCount();
        if (discCntNow > 1) {
            final int discCurNow = host.discIndex() + 1;
            Button discBtn = drawerBtn("💿 " + t("切换光盘（多碟热换碟）") + "  " + discCurNow + "/" + discCntNow,
                    new View.OnClickListener() {
                @Override public void onClick(View v) { host.showDiscSwapDialog(); }
            });
            UiStyle.styleDrawerRow(discBtn, th.dark, th.fg, th.accent, true, dm);
            box.addView(discBtn);
        }

        // ==================== 4. Segmented Tab 4 分页导航栏（开关 / 画面 / 操控 / 工具）====================
        {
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
            tblp.topMargin = UiStyle.dp(dm, 9f);
            tblp.bottomMargin = UiStyle.dp(dm, 4f);
            box.addView(tabBar, tblp);

            final String[] tabTitles = { t("开关"), t("画面"), t("操控"), t("工具") };
            for (int i = 0; i < TAB_COUNT; i++) {
                final int tabIdx = i;
                Button tb = new Button(act);
                tb.setText(tabTitles[i]);
                UiStyle.styleTabPill(tb, i == activeTab, th.dark, th.fg, th.accent, dm);
                tb.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) { selectTab(tabIdx); }
                });
                LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                tabBar.addView(tb, blp);
                tabBtns[i] = tb;

                LinearLayout page = new LinearLayout(act);
                page.setOrientation(LinearLayout.VERTICAL);
                page.setVisibility(i == activeTab ? View.VISIBLE : View.GONE);
                box.addView(page, new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
                tabPages[i] = page;
            }
        }

        // ==================== TAB 0：开关（12 项可视化拨动开关 2 列网格 + 定时自存分段直选）====================
        {
            LinearLayout p0 = tabPages[0];
            activeSection = p0;

            UiStyle.SwitchTile swMute = makeBoundSwitch("静音", "已静音", "正常发声",
                    host.isAudioMuted(), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    host.setAudioMuted(next);
                    muteChip.setText(next ? ("🔇 " + t("静音")) : ("🔊 " + t("有声")));
                    UiStyle.styleMicroChip(muteChip, next, th.dark, th.fg, th.accent, dm);
                    toast(next ? t("已静音音频") : t("已恢复声音"));
                    return next;
                }
            }, th, dm);
            muteTileRef[0] = swMute;

            UiStyle.SwitchTile swFps = makeBoundSwitch("显示 FPS", "已显示", "已隐藏",
                    host.isFpsShown(), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    host.toggleFpsOverlay();
                    boolean actual = host.isFpsShown();
                    toast(actual ? t("已显示 FPS 监测") : t("已隐藏 FPS 监测"));
                    return actual;
                }
            }, th, dm);
            addTwoColRow(p0, swMute.root, swFps.root, dm);

            UiStyle.SwitchTile sw120 = makeBoundSwitch("120Hz 顺滑", "高刷插帧", "原生帧率",
                    host.isSmooth120Enabled(), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    host.setSmooth120Enabled(next);
                    toast(next ? t("120Hz 顺滑已开启") : t("120Hz 顺滑已关闭"));
                    return next;
                }
            }, th, dm);

            UiStyle.SwitchTile swVib = makeBoundSwitch("按键震动", "已开启", "已关闭",
                    prefs.getBoolean("pad.vibrate", false), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    prefs.edit().putBoolean("pad.vibrate", next).apply();
                    toast(next ? t("震动已开启") : t("震动已关闭"));
                    if (next) vibrateKey();
                    return next;
                }
            }, th, dm);
            addTwoColRow(p0, sw120.root, swVib.root, dm);

            UiStyle.SwitchTile swDot = makeBoundSwitch("触摸点位", "已显示", "已隐藏",
                    pad != null && pad.showDot, new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    if (pad != null) {
                        pad.showDot = next;
                        pad.invalidate();
                    }
                    host.setStatus(t("触摸点位：") + t(next ? "开" : "关"));
                    return next;
                }
            }, th, dm);

            UiStyle.SwitchTile swQuick = makeBoundSwitch("底部快捷条", "已显示", "已隐藏",
                    host.isQuickBarVisible(), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    host.toggleQuickBar();
                    return host.isQuickBarVisible();
                }
            }, th, dm);
            addTwoColRow(p0, swDot.root, swQuick.root, dm);

            UiStyle.SwitchTile swAutoPause = makeBoundSwitch("切后台自存", "已开启", "已关闭",
                    prefs.getBoolean("save.autoPause", true), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    prefs.edit().putBoolean("save.autoPause", next).apply();
                    toast(next ? t("切后台自动存档已开启") : t("切后台自动存档已关闭"));
                    return next;
                }
            }, th, dm);

            UiStyle.SwitchTile swAutoRes = makeBoundSwitch("启动自动续档", "已开启", "已关闭",
                    prefs.getBoolean("save.autoResume", false), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    prefs.edit().putBoolean("save.autoResume", next).apply();
                    toast(next ? t("已开启：进入游戏自动读取上次自动存档") : t("进入游戏自动续档已关闭"));
                    return next;
                }
            }, th, dm);
            addTwoColRow(p0, swAutoPause.root, swAutoRes.root, dm);

            UiStyle.SwitchTile swAdapt = makeBoundSwitch("分机种按键", "自动适配", "始终全键",
                    prefs.getBoolean("pad.adaptCore", true), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    prefs.edit().putBoolean("pad.adaptCore", next).apply();
                    if (pad != null) pad.refreshCoreProfile();
                    toast(next ? t("分机种按键：已开启自动适配") : t("分机种按键：已切换始终全键"));
                    return next;
                }
            }, th, dm);

            UiStyle.SwitchTile swIntScale = makeBoundSwitch("整数缩放", "已开启", "已关闭",
                    host.isIntegerScaleEnabled(), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    host.setIntegerScaleEnabled(next);
                    toast(next ? t("整数像素缩放已开启") : t("整数像素缩放已关闭"));
                    return next;
                }
            }, th, dm);
            addTwoColRow(p0, swAdapt.root, swIntScale.root, dm);

            UiStyle.SwitchTile swSwap = makeBoundSwitch("交换上下屏", "已开启", "已关闭",
                    host.isSwapScreensEnabled(), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    host.toggleSwapScreens();
                    return host.isSwapScreensEnabled();
                }
            }, th, dm);

            UiStyle.SwitchTile swSwipe = makeBoundSwitch("单指滑动=方向", "已开启", "已关闭",
                    prefs.getBoolean("pad.swipeDir", false), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    prefs.edit().putBoolean("pad.swipeDir", next).apply();
                    toast(next ? t("滑动方向已开启（触摸屏将不可用）") : t("滑动方向已关闭"));
                    return next;
                }
            }, th, dm);
            addTwoColRow(p0, swSwap.root, swSwipe.root, dm);

            // 定时自动存档 5 档分段胶囊直选条
            final int[] autoMins = { 0, 1, 3, 5, 10 };
            final int curAuto = prefs.getInt("save.autoIntervalMin", 3);
            int curAutoIdx = 2;
            for (int i = 0; i < autoMins.length; i++) {
                if (autoMins[i] == curAuto) { curAutoIdx = i; break; }
            }
            final String lastTs = host.lastAutoSaveTime();
            final String autoHeader = (lastTs != null && lastTs.length() > 0)
                    ? (t("定时自动存档") + " (" + lastTs + ")") : "定时自动存档";
            final String[] autoLabels = { t("关"), t("1分"), t("3分"), t("5分"), t("10分") };
            addSegmentedRow(p0, autoHeader, autoLabels, curAutoIdx, new SegCallback() {
                @Override public void onSelect(int index) {
                    int mins = autoMins[index];
                    prefs.edit().putInt("save.autoIntervalMin", mins).apply();
                    host.onAutoSaveConfigChanged();
                    toast(mins <= 0 ? t("定时自动存档已关闭")
                            : (t("定时自动存档：每 ") + mins + t(" 分钟")));
                }
            }, th, dm);

            // 启动开屏动画宽幅开关行
            UiStyle.SwitchTile swIntro = makeBoundSwitch("启动开屏动画", "已开启", "已关闭",
                    prefs.getBoolean("ui.startupIntro", true), new SwitchAction() {
                @Override public boolean onToggle(boolean next) {
                    prefs.edit().putBoolean("ui.startupIntro", next).apply();
                    toast(next ? t("已开启开屏动画") : t("已关闭开屏动画"));
                    return next;
                }
            }, th, dm);
            LinearLayout.LayoutParams introLp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            introLp.topMargin = UiStyle.dp(dm, 8f);
            p0.addView(swIntro.root, introLp);
        }

        // ==================== TAB 1：画面（滤镜 8 选 1 芯片网格 + 布局分段 + 主题配色 + 进阶画质）====================
        {
            LinearLayout p1 = tabPages[1];
            activeSection = p1;
            drawerHeader(box, "画面与输入");

            // 画质滤镜 8 选 1 芯片网格
            buildShaderGrid(p1, th, dm);

            // 双屏画面显示模式 3 选 1
            final String[] layOpts = { t("上下"), t("仅上"), t("仅下") };
            addSegmentedRow(p1, "双屏显示模式", layOpts, host.getLayoutMode(), new SegCallback() {
                @Override public void onSelect(int index) {
                    host.onSelectLayoutMode(index);
                    host.setStatus(t("画面：") + layOpts[index]);
                }
            }, th, dm);

            // R1886: 画面比例 4 选 1 原位直选条（免进子弹窗）
            final String[] aspectOpts = { t("原比例"), "4:3", "16:9", t("铺满") };
            addSegmentedRow(p1, "画面比例", aspectOpts, host.effectiveAspectMode(), new SegCallback() {
                @Override public void onSelect(int index) {
                    host.onSelectAspectMode(index);
                    toast(t("画面比例：") + aspectOpts[index]);
                }
            }, th, dm);

            // R1901: 6 档分两行，两个按钮行共用同一选中状态。
            final int curHdIdx = NdsToolsHelper.clampHdScale(host.effectiveNds3dScale()) - 1;
            final String[] hdOpts = NdsToolsHelper.hdChoices(host::t);
            addSegmentedRow(p1, "NDS 全屏高清 (2D+3D)", hdOpts, curHdIdx, new SegCallback() {
                @Override public void onSelect(int index) {
                    int scVal = index + 1;
                    host.onSelectNds3dScale(scVal);
                    toast(t("NDS 全屏高清：") + hdOpts[index]);
                }
            }, th, dm, 3);
            NdsToolsHelper.addHdHint(p1, th, dm, host::t);

            // R1886: 外观配色 3 选 1 原位直选条（免循环猜测）
            final String[] palOpts = { t("中性"), t("暖色"), t("冷色") };
            addSegmentedRow(p1, "配色方案", palOpts, host.currentPalette(), new SegCallback() {
                @Override public void onSelect(int index) {
                    host.onSelectPalette(index);
                }
            }, th, dm);

            // 外观与系统 3 格紧凑行（复用 themeBtn / langBtn / screenBtn）
            drawerHeader(box, "外观与系统");
            activeGridRow = newHorizontalRow(p1, 4f, dm);
            activeGridFirst = true;
            addToBox(box, themeBtn);
            addToBox(box, langBtn);
            activeGridRow = newHorizontalRow(p1, 6f, dm);
            activeGridFirst = true;
            addToBox(box, screenBtn);
            addToBox(box, gridBtn(t("重置缩放"), false, new View.OnClickListener() {
                @Override public void onClick(View v) {
                    host.nativeSetZoom(1.0f);
                    toast(t("缩放已重置"));
                }
            }));
            activeGridRow = null;

            // R1898: 画面进阶与 NDS 工具升级双列并排，压缩 TAB 1 高度
            addTwoColRow(p1,
                    gridBtn(t("显示画质进阶"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showDisplayOptions(); }
                    }),
                    gridBtn(t("NDS 专属工具"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showNdsTools(); }
                    }), dm);
        }

        // ==================== TAB 2：操控（左侧操控/连发/透明度分段直选 + 布局外设 + 紧凑 1 行校准）====================
        {
            LinearLayout p2 = tabPages[2];
            activeSection = p2;

            final String[] stickOpts = { t("自动"), t("十字键"), t("摇杆") };
            addSegmentedRow(p2, "左侧操控模式", stickOpts, host.effectiveStickMode(), new SegCallback() {
                @Override public void onSelect(int index) {
                    host.onSelectStickMode(index);
                    toast(t("左侧操控：") + CorePadProfile.stickModeLabel(index));
                }
            }, th, dm);

            final String[] turboOpts = { t("关"), "A", "B", "A+B", t("全键") };
            addSegmentedRow(p2, "帧同步连发键", turboOpts, host.effectiveTurboMode(), new SegCallback() {
                @Override public void onSelect(int index) {
                    host.onSelectTurboMode(index);
                    toast(t("连发键：") + CorePadProfile.turboModeLabel(index));
                }
            }, th, dm);

            final String[] alphaOpts = { t("淡"), t("中"), t("深") };
            final int curAlpha = (pad != null) ? pad.alphaLevel() : 1;
            addSegmentedRow(p2, "按键透明度", alphaOpts, curAlpha, new SegCallback() {
                @Override public void onSelect(int index) {
                    if (pad == null) return;
                    pad.setAlphaScale(ALPHA_STEPS[index]);
                    pad.invalidate();
                    host.setStatus(t("透明度：") + alphaOpts[index]);
                }
            }, th, dm);

            drawerHeader(box, "布局与外设");
            addTwoColRow(p2,
                    gridBtn(t("布局编辑（屏幕 / 按键）"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.enterLayoutEditMode(); }
                    }),
                    gridBtn(t("高级操控与外观"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showAdvancedControls(); }
                    }), dm);

            activeGridRow = newHorizontalRow(p2, 6f, dm);
            activeGridFirst = true;
            addToBox(box, padBtn);
            addToBox(box, gridBtn(t("手柄预设：标准 / 互换"), false, new View.OnClickListener() {
                @Override public void onClick(View v) { host.cyclePadPreset(); }
            }));
            activeGridRow = null;

            final GamepadManager gm = host.gamepadMgr();
            final int padCntNow = (gm != null) ? gm.listConnected().size() : 0;
            addTwoColRow(p2,
                    gridBtn(t("外接手柄（") + padCntNow + "）", padCntNow > 0,
                            new View.OnClickListener() {
                        @Override public void onClick(View v) {
                            if (gm == null) return;
                            final ThemePaletteHelper.Colors c = host.themeColors();
                            gm.showControllersDialog(c.dark, c.bg, c.fg, c.accent, prefs.getInt("pad.deadzone", 35));
                        }
                    }),
                    gridBtn(t("微机小键盘"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) {
                            final MiniKeyboardOverlay mk = host.miniKbd();
                            if (mk != null) {
                                mk.toggle();
                                host.onToggleDrawer();
                            }
                        }
                    }), dm);

            // 触摸校准浓缩为精致 1 行 4 格微调栏 + 实时偏移像素读数 + 校准入口
            final TextView calHdr = drawerHeader(box, "触摸校准");
            final LinearLayout calRow = newHorizontalRow(p2, 4f, dm);
            final Button nudgeX = new Button(act);
            final Button nudgeY = new Button(act);
            final Button flipDir = new Button(act);
            final Button resetCal = new Button(act);
            final Runnable syncCalLabels = new Runnable() {
                @Override public void run() {
                    int s = prefs.getInt("cal.step", 1) > 0 ? 8 : -8;
                    String sign = s > 0 ? "+8" : "-8";
                    nudgeX.setText("X " + sign);
                    nudgeY.setText("Y " + sign);
                    flipDir.setText(t("方向 ±"));
                    resetCal.setText(t("复位"));
                    int ox = (pad != null) ? pad.calOffsetX() : 0;
                    int oy = (pad != null) ? pad.calOffsetY() : 0;
                    if (ox == 0 && oy == 0) {
                        calHdr.setText(t("触摸校准") + " · " + t("默认 (0,0)"));
                    } else {
                        String sx = (ox > 0 ? "+" : "") + ox;
                        String sy = (oy > 0 ? "+" : "") + oy;
                        calHdr.setText(t("触摸校准") + " · X " + sx + " / Y " + sy);
                    }
                }
            };
            syncCalLabels.run();
            UiStyle.styleMicroChip(nudgeX, false, th.dark, th.fg, th.accent, dm);
            UiStyle.styleMicroChip(nudgeY, false, th.dark, th.fg, th.accent, dm);
            UiStyle.styleMicroChip(flipDir, false, th.dark, th.fg, th.accent, dm);
            UiStyle.styleMicroChip(resetCal, false, th.dark, th.fg, th.accent, dm);
            nudgeX.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (pad != null) pad.nudgeOffset((prefs.getInt("cal.step", 1) > 0 ? 8 : -8), 0);
                    syncCalLabels.run();
                }
            });
            nudgeY.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (pad != null) pad.nudgeOffset(0, (prefs.getInt("cal.step", 1) > 0 ? 8 : -8));
                    syncCalLabels.run();
                }
            });
            flipDir.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    prefs.edit().putInt("cal.step", prefs.getInt("cal.step", 1) > 0 ? -1 : 1).apply();
                    syncCalLabels.run();
                    toast(t("微调方向已反转"));
                }
            });
            resetCal.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (pad != null) pad.resetCalib();
                    syncCalLabels.run();
                }
            });
            Button[] calChips = { nudgeX, nudgeY, flipDir, resetCal };
            for (int i = 0; i < calChips.length; i++) {
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (i > 0) lp.leftMargin = UiStyle.dp(dm, 4f);
                calRow.addView(calChips[i], lp);
            }
            addToBox(box, calBtn);
        }

        // ==================== TAB 3：工具（存档库 / 金手指 / BIOS / 录屏 / 诊断 / 说明）====================
        {
            LinearLayout p3 = tabPages[3];
            activeSection = p3;

            drawerHeader(box, "存档与库");
            activeGridRow = newHorizontalRow(p3, 4f, dm);
            activeGridFirst = true;
            addToBox(box, libBtn);
            addToBox(box, changeBtn);
            activeGridRow = null;

            addTwoColRow(p3,
                    gridBtn(t("设当前为封面"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.captureCurrentAsCover(); }
                    }),
                    gridBtn(t("本游戏配置") + " · " + (host.isPerGameActive() ? t("已开启") : t("全局")),
                            host.isPerGameActive(), new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showPerGameConfig(); }
                    }), dm);
            Button expSaveBtn = drawerBtn(t("导出存档（zip）"), new View.OnClickListener() {
                @Override public void onClick(View v) { host.exportAllSaves(); }
            });
            styleCompactGridButton(expSaveBtn, false, th, dm);
            addTwoColRow(p3,
                    gridBtn(t("整机备份恢复"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showBackupRestore(); }
                    }),
                    expSaveBtn, dm);

            drawerHeader(box, "工具");
            Button cheatCodeBtn = drawerBtn(t("金手指码"), new View.OnClickListener() {
                @Override public void onClick(View v) { showCheatTextDialog(); }
            });
            styleCompactGridButton(cheatCodeBtn, false, th, dm);
            addTwoColRow(p3,
                    gridBtn(t("金手指"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { showCheats(); }
                    }),
                    cheatCodeBtn, dm);
            addTwoColRow(p3,
                    gridBtn(t("实时内存搜索"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showMemSearch(); }
                    }),
                    gridBtn(t("离线金手指库"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showCheatDb(); }
                    }), dm);

            addTwoColRow(p3,
                    gridBtn(t("BIOS 固件管理"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showBiosManager(); }
                    }),
                    gridBtn(t("录屏文件"), false, new View.OnClickListener() {
                        @Override public void onClick(View v) { host.showRecordings(); }
                    }), dm);

            // R1894: 录屏质量由盲点循环升级为 3 档原位直选分段条（即时高亮当前档，零猜测）
            final String[] recQualOpts = { t("低 (省空间)"), t("中 (均衡)"), t("高 (清晰)") };
            addSegmentedRow(p3, "录屏质量", recQualOpts, host.recQuality(), new SegCallback() {
                @Override public void onSelect(int index) {
                    host.setRecQuality(index);
                }
            }, th, dm);

            Button perfBtn = drawerBtn(t("性能"), new View.OnClickListener() {
                @Override public void onClick(View v) { showPerfPanel(); }
            });
            styleCompactGridButton(perfBtn, false, th, dm);
            Button expLogBtn = drawerBtn(t("导出日志"), new View.OnClickListener() {
                @Override public void onClick(View v) { exportLogs(); }
            });
            styleCompactGridButton(expLogBtn, false, th, dm);
            addTwoColRow(p3, perfBtn, expLogBtn, dm);

            // 保留无障碍说明入口与关于（严格保持 drawerBtn(t("无障碍说明"), ...) 满足 check_a11y_plan）
            Button a11yBtn = drawerBtn(t("无障碍说明"), new View.OnClickListener() {
                @Override public void onClick(View v) {
                    final ThemePaletteHelper.Colors c = host.themeColors();
                    UiStyle.themedDialog(act, c.dark)
                            .setTitle(t("无障碍说明"))
                            .setView(DialogsHelper.makeMessageBody(act, c.dark, c.bg, c.fg, c.accent,
                                    t("画面下方的虚拟按键区是自绘控件，读屏软件无法逐键朗读。"
                                      + "使用读屏时请接外接键盘或手柄：方向键对应十字键，"
                                      + "Z/X/A/S 对应 ABXY，Q/W 对应 L/R，回车对应 Start，右 Shift 对应 Select。"
                                      + "其它按钮（抽屉、存档、性能等）均有文字标签，可正常朗读。")))
                            .setPositiveButton(t("知道了"), null)
                            .show();
                }
            });
            styleCompactGridButton(a11yBtn, false, th, dm);
            Button aboutBtn = drawerBtn(t("关于（版本 / 声明）"), new View.OnClickListener() {
                @Override public void onClick(View v) { host.showAbout(); }
            });
            aboutBtn.setText(t("关于"));
            styleCompactGridButton(aboutBtn, false, th, dm);
            addTwoColRow(p3, a11yBtn, aboutBtn, dm);

            // R1894: 危险操作「重置全部设置」升级现代暗色二次确认框，防一滑误清全机配置
            Button resetAllBtn = drawerBtn(t("重置全部设置"), new View.OnClickListener() {
                @Override public void onClick(View v) {
                    final ThemePaletteHelper.Colors c = host.themeColors();
                    UiStyle.themedDialog(act, c.dark)
                            .setTitle(t("确定重置全部设置"))
                            .setView(DialogsHelper.makeMessageBody(act, c.dark, c.bg, c.fg, c.accent,
                                    t("将清空全部画面、主题、虚拟按键布局、手柄映射与触摸校准设置并恢复出厂默认，不会删除您的游戏卡带与存档文件。")))
                            .setPositiveButton(t("确定重置"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    host.resetAllSettings();
                                }
                            })
                            .setNegativeButton(t("取消"), null)
                            .show();
                }
            });
            resetAllBtn.setTextColor(th.dark ? 0xFFFCA5A5 : 0xFFB91C1C);
            resetAllBtn.setGravity(Gravity.CENTER);
            p3.addView(resetAllBtn);
        }

        activeSection = null;
        activeGridRow = null;
        applyTabVisibility();
    }
}
