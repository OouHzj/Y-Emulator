package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1840 / R1874: 进阶纯平画质与显示自由度面板（全面升级为可视化原地 SwitchTile + 分段直选芯片，零闪屏、零块注释）
final class DisplayOptionsHelper {

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        int effectiveShader();
        int effectiveAspectMode();
        int effectiveNds3dScale();
        boolean effectiveIntegerScale();
        int effectiveGbPalette();
        int effectiveFrameSkip();
        boolean lcdColorEnabled();
        int psxScale();
        int vbPalette();
        boolean smooth120Enabled();
        boolean startupIntroEnabled();
        int currentSpeedMilli();
        void onSelectShader(int mode);
        void onSelectAspectMode(int mode);
        void onSelectNds3dScale(int scale);
        void onSelectIntegerScale(boolean on);
        void onSelectGbPalette(int pal);
        void onSelectFrameSkip(int mode);
        void onSelectLcdColor(boolean on);
        void onSelectPsxScale(int scale);
        void onSelectVbPalette(int mode);
        void onSelectSmooth120(boolean on);
        void onSelectStartupIntro(boolean on);
        void onSelectFineSpeed(int milli);
    }

    private static final int[] FINE_SPEEDS = { 250, 500, 1000, 1500, 2000, 3000, 4000 };

    private final Host host;
    private AlertDialog dlg = null;

    DisplayOptionsHelper(Host host) {
        this.host = host;
    }

    static String aspectLabel(int mode) {
        switch (mode) {
            case 1: return "4:3";
            case 2: return "16:9";
            case 3: return "铺满视口";
            default: return "原始比例";
        }
    }

    static String gbPaletteLabel(int pal) {
        switch (pal) {
            case 1: return "DMG 原版绿屏";
            case 2: return "Pocket 经典灰";
            case 3: return "复古琥珀";
            case 4: return "清透冰蓝";
            default: return "关闭（原色）";
        }
    }

    static String frameSkipLabel(int mode) {
        switch (mode) {
            case 1: return "智能自动";
            case 2: return "固定跳 1 帧（省电）";
            case 3: return "固定跳 2 帧（极致省电）";
            default: return "关闭（满帧）";
        }
    }

    static String psxScaleLabel(int scale) {
        return scale >= 2 ? "高清 2× (640×480)" : "原生 1× (320×240)";
    }

    static String vbPaletteLabel(int mode) {
        switch (mode) {
            case 1: return "红青 3D 立体";
            case 2: return "护眼灰度";
            default: return "经典红黑";
        }
    }

    static String fineSpeedLabel(int milli) {
        if (milli == 0) return "∞";
        if (milli % 1000 == 0) return (milli / 1000) + "×";
        if (milli % 500 == 0) return String.format(java.util.Locale.US, "%.1f×", milli / 1000.0);
        return String.format(java.util.Locale.US, "%.2f×", milli / 1000.0);
    }

    void showSpeedPicker() {
        final Activity act = host.activity();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final int current = host.currentSpeedMilli();

        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = UiStyle.dp(dm, 14f);
        root.setPadding(pad, UiStyle.dp(dm, 10f), pad, UiStyle.dp(dm, 12f));
        root.setBackgroundColor(th.bg);

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(card, th.dark, th.accent, dm);

        TextView sub = new TextView(act);
        sub.setText(host.t("点选即可实时生效，无需重启游戏"));
        sub.setTextColor((th.fg & 0x00FFFFFF) | 0xA8000000);
        sub.setTextSize(12f);
        sub.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        card.addView(sub);

        final AlertDialog[] holder = new AlertDialog[1];
        final int cols = 4;
        for (int r = 0; r < FINE_SPEEDS.length; r += cols) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            if (r > 0) rlp.topMargin = UiStyle.dp(dm, 6f);
            for (int c = 0; c < cols; c++) {
                int idx = r + c;
                LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (c > 0) blp.leftMargin = UiStyle.dp(dm, 6f);
                if (idx < FINE_SPEEDS.length) {
                    final int milli = FINE_SPEEDS[idx];
                    Button b = new Button(act);
                    b.setText(fineSpeedLabel(milli));
                    UiStyle.styleSegmentPill(b, milli == current, th.dark, th.fg, th.accent, dm);
                    b.setOnClickListener(new View.OnClickListener() {
                        @Override public void onClick(View v) {
                            host.onSelectFineSpeed(milli);
                            if (holder[0] != null) holder[0].dismiss();
                        }
                    });
                    row.addView(b, blp);
                } else {
                    View spacer = new View(act);
                    row.addView(spacer, blp);
                }
            }
            card.addView(row, rlp);
        }
        root.addView(card);

        holder[0] = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("游戏倍速"))
                .setView(root)
                .setNegativeButton(host.t("关闭"), null)
                .show();
    }

    private interface ChipCallback {
        void onSelect(int idx);
    }

    private Button[] addChipGroup(LinearLayout root, Activity act, final ThemePaletteHelper.Colors th,
                                  final DisplayMetrics dm, String titleCn, String[] labels,
                                  int cols, int initialIdx, final ChipCallback cb) {
        TextView hdr = new TextView(act);
        hdr.setText(host.t(titleCn));
        hdr.setTextColor(th.accent);
        hdr.setTextSize(12f);
        hdr.setTypeface(Typeface.DEFAULT_BOLD);
        hdr.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 10f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f));
        root.addView(hdr);

        final Button[] btns = new Button[labels.length];
        for (int i = 0; i < labels.length; i++) {
            final int idx = i;
            Button b = new Button(act);
            b.setText(labels[i]);
            UiStyle.styleSegmentPill(b, i == initialIdx, th.dark, th.fg, th.accent, dm);
            b.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    for (int k = 0; k < btns.length; k++) {
                        UiStyle.styleSegmentPill(btns[k], k == idx, th.dark, th.fg, th.accent, dm);
                    }
                    if (cb != null) cb.onSelect(idx);
                }
            });
            btns[i] = b;
        }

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
            root.addView(row, rlp);
        }
        return btns;
    }

    private void setChipSelection(Button[] btns, int selIdx, ThemePaletteHelper.Colors th, DisplayMetrics dm) {
        if (btns == null) return;
        for (int k = 0; k < btns.length; k++) {
            UiStyle.styleSegmentPill(btns[k], k == selIdx, th.dark, th.fg, th.accent, dm);
        }
    }

    private interface ToggleCallback {
        void onChange(boolean next);
    }

    private UiStyle.SwitchTile makeSwitch(Activity act, final ThemePaletteHelper.Colors th,
                                          final DisplayMetrics dm, String titleCn,
                                          final String onSubCn, final String offSubCn,
                                          final boolean[] stVal, final ToggleCallback cb) {
        final UiStyle.SwitchTile st = UiStyle.makeSwitchTile(
                act, host.t(titleCn), host.t(onSubCn), host.t(offSubCn),
                stVal[0], th.dark, th.fg, th.accent, dm);
        st.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean nxt = !stVal[0];
                stVal[0] = nxt;
                UiStyle.updateSwitchTile(st, nxt, host.t(onSubCn), host.t(offSubCn),
                        th.dark, th.fg, th.accent, dm);
                if (cb != null) cb.onChange(nxt);
            }
        });
        return st;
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

        TextView note = new TextView(act);
        note.setText(host.t("全部着色器与比例选项均严格保持纯平直角矩形画面（无曲面畸变），并自动与当前游戏的独立配置联动。"));
        note.setTextColor(subFg);
        note.setTextSize(12f);
        note.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        root.addView(note);

        // 1. 顶部 4 项可视化原地拨动开关（2x2 对称网格）
        final boolean[] intState = { host.effectiveIntegerScale() };
        final UiStyle.SwitchTile swInt = makeSwitch(act, th, dm, "整数缩放", "已开启", "已关闭",
                intState, new ToggleCallback() {
            @Override public void onChange(boolean next) {
                host.onSelectIntegerScale(next);
                host.toast(host.t("整数像素缩放：") + host.t(next ? "开" : "关"));
            }
        });
        final boolean[] s120State = { host.smooth120Enabled() };
        final UiStyle.SwitchTile sw120 = makeSwitch(act, th, dm, "120Hz 顺滑", "高刷插帧", "原生帧率",
                s120State, new ToggleCallback() {
            @Override public void onChange(boolean next) {
                host.onSelectSmooth120(next);
                host.toast(next ? host.t("120Hz 顺滑已开启") : host.t("120Hz 顺滑已关闭"));
            }
        });
        LinearLayout swRow = new LinearLayout(act);
        swRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        l2.leftMargin = UiStyle.dp(dm, 6f);
        swRow.addView(swInt.root, l1);
        swRow.addView(sw120.root, l2);
        root.addView(swRow);

        final boolean[] lcdColorState = { host.lcdColorEnabled() };
        final UiStyle.SwitchTile swLcdColor = makeSwitch(act, th, dm, "GBA/GBC 液晶校色", "已开启", "已关闭",
                lcdColorState, new ToggleCallback() {
            @Override public void onChange(boolean next) {
                host.onSelectLcdColor(next);
                host.toast(next ? host.t("GBA/GBC 液晶校色已开启") : host.t("GBA/GBC 液晶校色已关闭"));
            }
        });
        final boolean[] introState = { host.startupIntroEnabled() };
        final UiStyle.SwitchTile swIntro = makeSwitch(act, th, dm, "启动开屏动画", "已开启", "已关闭",
                introState, new ToggleCallback() {
            @Override public void onChange(boolean next) {
                host.onSelectStartupIntro(next);
                host.toast(next ? host.t("已开启开屏动画") : host.t("已关闭开屏动画"));
            }
        });
        LinearLayout swRow2 = new LinearLayout(act);
        swRow2.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams r2lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        r2lp.topMargin = UiStyle.dp(dm, 6f);
        LinearLayout.LayoutParams l3 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        LinearLayout.LayoutParams l4 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        l4.leftMargin = UiStyle.dp(dm, 6f);
        swRow2.addView(swLcdColor.root, l3);
        swRow2.addView(swIntro.root, l4);
        root.addView(swRow2, r2lp);

        // 2. 游戏倍速 7 档直选芯片
        String[] speedLabels = new String[FINE_SPEEDS.length];
        int curSpeedIdx = 2;
        final int curSpd = host.currentSpeedMilli();
        for (int i = 0; i < FINE_SPEEDS.length; i++) {
            speedLabels[i] = fineSpeedLabel(FINE_SPEEDS[i]);
            if (FINE_SPEEDS[i] == curSpd) curSpeedIdx = i;
        }
        final Button[] speedBtns = addChipGroup(root, act, th, dm, "游戏倍速", speedLabels, 4, curSpeedIdx, new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectFineSpeed(FINE_SPEEDS[idx]);
                host.toast(host.t("游戏倍速") + " " + fineSpeedLabel(FINE_SPEEDS[idx]));
            }
        });

        // 3. 屏幕宽高比 4 档直选
        String[] aspectOpts = { host.t("原始"), "4:3", "16:9", host.t("铺满") };
        final Button[] aspectBtns = addChipGroup(root, act, th, dm, "屏幕宽高比", aspectOpts, 4, host.effectiveAspectMode(),
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectAspectMode(idx);
                host.toast(host.t("屏幕宽高比：") + host.t(aspectLabel(idx)));
            }
        });

        // 3b. NDS 全屏高清，使用与抽屉和专属工具相同的 6 档。
        final int curHdIdx = NdsToolsHelper.clampHdScale(host.effectiveNds3dScale()) - 1;
        final String[] hdOpts = NdsToolsHelper.hdChoices(host::t);
        final Button[] hdBtns = addChipGroup(root, act, th, dm, "NDS 全屏高清 (2D+3D)", hdOpts, 3, curHdIdx,
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectNds3dScale(idx + 1);
                host.toast(host.t("NDS 全屏高清：") + hdOpts[idx]);
            }
        });
        NdsToolsHelper.addHdHint(root, th, dm, host::t);

        // 3c. PS1 3D 渲染倍率（原生 1× / 高清 2×）
        String[] psxOpts = { host.t("原生 1× (320×240)"), host.t("高清 2× (640×480)") };
        final int curPsxIdx = (host.psxScale() >= 2) ? 1 : 0;
        final Button[] psxBtns = addChipGroup(root, act, th, dm, "PS1 3D 渲染倍率", psxOpts, 2, curPsxIdx,
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                int sc = (idx >= 1) ? 2 : 1;
                host.onSelectPsxScale(sc);
                host.toast(host.t("PS1 3D 渲染倍率：") + host.t(psxScaleLabel(sc)));
            }
        });

        // 4. 动态跳帧节能 4 档直选
        String[] skipOpts = { host.t("满帧"), host.t("智能"), host.t("跳1帧"), host.t("跳2帧") };
        final Button[] skipBtns = addChipGroup(root, act, th, dm, "动态跳帧 / 节能", skipOpts, 4, host.effectiveFrameSkip(),
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectFrameSkip(idx);
                host.toast(host.t("动态跳帧 / 节能：") + host.t(frameSkipLabel(idx)));
            }
        });

        // 5. GB 经典调色板 5 档直选
        String[] gbOpts = { host.t("原色"), host.t("绿屏"), host.t("经典灰"), host.t("琥珀"), host.t("冰蓝") };
        final Button[] gbBtns = addChipGroup(root, act, th, dm, "GB 经典调色板", gbOpts, 3, host.effectiveGbPalette(),
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectGbPalette(idx);
                host.toast(host.t("GB 经典调色板：") + host.t(gbPaletteLabel(idx)));
            }
        });

        // 5b. Virtual Boy 双目立体配色 3 档直选
        String[] vbOpts = { host.t("经典红黑"), host.t("红青 3D"), host.t("护眼灰度") };
        final Button[] vbBtns = addChipGroup(root, act, th, dm, "Virtual Boy 立体配色", vbOpts, 3, host.vbPalette(),
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectVbPalette(idx);
                host.toast(host.t("Virtual Boy 立体配色：") + host.t(vbPaletteLabel(idx)));
            }
        });

        // 6. 画质滤镜 8 选 1 双列芯片直选
        String[] shaderOpts = new String[8];
        for (int i = 0; i < 8; i++) shaderOpts[i] = host.t(I18nCatalog.shaderLabel(i));
        final Button[] shaderBtns = addChipGroup(root, act, th, dm, "画质滤镜（直选）", shaderOpts, 2, host.effectiveShader(),
                new ChipCallback() {
            @Override public void onSelect(int idx) {
                host.onSelectShader(idx);
                host.toast(host.t("画质滤镜：") + host.t(I18nCatalog.shaderLabel(idx)));
            }
        });

        // 7. R1898: 一键恢复默认画质（现代暗色二次确认 + 原位刷新全部芯片与开关，零弹窗重建跳顶）
        Button resetBtn = new Button(act);
        resetBtn.setText(host.t("恢复默认画质"));
        UiStyle.styleDrawerRow(resetBtn, th.dark, th.fg, th.accent, false, dm);
        resetBtn.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        rlp.topMargin = UiStyle.dp(dm, 12f);
        resetBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                UiStyle.themedDialog(act, th.dark)
                        .setTitle(host.t("确定恢复默认画质"))
                        .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                host.t("将把滤镜、画面比例、整数缩放、跳帧、NDS 高清倍率、GB 调色板与倍速恢复为默认值，不影响游戏存档。")))
                        .setPositiveButton(host.t("恢复默认"), new DialogInterface.OnClickListener() {
                            @Override public void onClick(DialogInterface d, int w) {
                                host.onSelectIntegerScale(false);
                                host.onSelectLcdColor(false);
                                host.onSelectPsxScale(1);
                                host.onSelectFineSpeed(1000);
                                host.onSelectAspectMode(0);
                                host.onSelectNds3dScale(1);
                                host.onSelectFrameSkip(0);
                                host.onSelectGbPalette(0);
                                host.onSelectVbPalette(0);
                                host.onSelectShader(0);
                                intState[0] = false;
                                UiStyle.updateSwitchTile(swInt, false, host.t("已开启"), host.t("已关闭"),
                                        th.dark, th.fg, th.accent, dm);
                                lcdColorState[0] = false;
                                UiStyle.updateSwitchTile(swLcdColor, false, host.t("已开启"), host.t("已关闭"),
                                        th.dark, th.fg, th.accent, dm);
                                setChipSelection(speedBtns, 2, th, dm);
                                setChipSelection(aspectBtns, 0, th, dm);
                                setChipSelection(hdBtns, 0, th, dm);
                                setChipSelection(psxBtns, 0, th, dm);
                                setChipSelection(skipBtns, 0, th, dm);
                                setChipSelection(gbBtns, 0, th, dm);
                                setChipSelection(vbBtns, 0, th, dm);
                                setChipSelection(shaderBtns, 0, th, dm);
                                host.toast(host.t("已恢复默认画质"));
                            }
                        })
                        .setNegativeButton(host.t("取消"), null)
                        .show();
            }
        });
        root.addView(resetBtn, rlp);

        ScrollView sc = new ScrollView(act);
        sc.addView(root);
        dlg = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("显示与画质进阶"))
                .setView(sc)
                .setNegativeButton(host.t("关闭"), null)
                .show();
    }
}
