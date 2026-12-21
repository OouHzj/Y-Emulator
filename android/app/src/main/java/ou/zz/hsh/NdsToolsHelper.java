package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.os.Handler;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1839 / R1874: NDS 旗舰专属工具模块（高清倍率/双屏/RTC直选 + 合盖/吹麦原地可视化开关，零闪屏、零块注释）
final class NdsToolsHelper {

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        String currentCoreName();
        void nativeSetNdsLid(boolean closed);
        void nativeSetNdsMicBlow(boolean active);
        String ndsHdPack(String dir, String romId, int[] stats);
        void nativeSetNdsRtc(boolean useReal, long offsetSec);
        int effectiveNds3dScale();
        void onSelectNds3dScale(int scale);
        void applyDualScreenPreset(int preset);
        void onStateChanged();
    }

    private static final int[] RTC_OFFSET_HOURS = { 0, 1, 6, 12, 24, 168, -1, -6, -12 };

    // 文件读取和 ROM 指纹计算放在后台串行执行。复位、重载和关闭按点击顺序生效。
    private static final java.util.concurrent.Executor HD_IO = new java.util.concurrent.ThreadPoolExecutor(
            0, 1, 15L, java.util.concurrent.TimeUnit.SECONDS, new java.util.concurrent.LinkedBlockingQueue<>());
    private volatile int romSession;
    private final Host host;
    private final SharedPreferences prefs;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean lidClosed = false;
    private boolean micBlowOn = false;
    private int dualPreset = 0;
    private AlertDialog dlg = null;

    private final Runnable stopMicPulse = new Runnable() {
        @Override public void run() {
            micBlowOn = false;
            try { host.nativeSetNdsMicBlow(false); } catch (Throwable ignored) { }
            host.onStateChanged();
        }
    };

    NdsToolsHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    boolean isLidClosed() { return lidClosed; }
    boolean isMicBlowOn() { return micBlowOn; }
    int dualPreset() { return dualPreset; }

    void onRomStarted() {
        final int session = ++romSession;
        handler.removeCallbacks(stopMicPulse);
        lidClosed = false;
        micBlowOn = false;
        try { host.nativeSetNdsLid(false); } catch (Throwable ignored) { }
        try { host.nativeSetNdsMicBlow(false); } catch (Throwable ignored) { }
        applyRtcFromPrefs();
        host.onStateChanged();
        if ("nds".equalsIgnoreCase(host.currentCoreName()) && isHdAutoLoad()) {
            triggerAutoLoadHdPack(session);
        }
    }

    boolean isHdAutoLoad() {
        return prefs.getBoolean("nds.hdAutoLoad", false);
    }

    private void setHdAutoLoad(boolean on) {
        prefs.edit().putBoolean("nds.hdAutoLoad", on).apply();
    }

    // R1911: 开局后台静默尝试加载外置 2K 图集，绑定当前 romSession，不阻塞主线程。
    private void triggerAutoLoadHdPack(final int session) {
        HD_IO.execute(() -> {
            if (session != romSession) return;
            java.io.File files = host.activity().getExternalFilesDir(null);
            if (files == null) return;
            java.io.File hdRoot = new java.io.File(files, "nds-hd");
            if (!hdRoot.isDirectory()) return;
            final int[] stats = new int[11];
            String id = null;
            try {
                id = host.ndsHdPack(null, null, stats);
                if (session != romSession || id == null || id.isEmpty()) return;
                java.io.File romDir = new java.io.File(hdRoot, id);
                if (!romDir.isDirectory()) return;
                host.ndsHdPack(hdRoot.getAbsolutePath(), id, stats);
            } catch (RuntimeException | LinkageError ignored) {
                return;
            }
            if (session != romSession || stats[1] <= 0) return;
            final int loadedTiles = stats[1];
            handler.post(() -> {
                if (session != romSession) return;
                if (clampHdScale(host.effectiveNds3dScale()) <= 1) {
                    host.onSelectNds3dScale(AUTO_HD_SCALE);
                }
                host.onStateChanged();
                host.toast(host.t("已自动加载高清图块") + " (" + loadedTiles + ")");
            });
        });
    }

    void release() {
        romSession++;
        handler.removeCallbacks(stopMicPulse);
        lidClosed = false;
        micBlowOn = false;
        try { host.nativeSetNdsLid(false); } catch (Throwable ignored) { }
        try { host.nativeSetNdsMicBlow(false); } catch (Throwable ignored) { }
    }

    void applyRtcFromPrefs() {
        int hrs = prefs.getInt("nds.rtcOffsetHrs", 0);
        try { host.nativeSetNdsRtc(true, hrs * 3600L); } catch (Throwable ignored) { }
    }

    private void setRtcOffsetHours(int hrs) {
        prefs.edit().putInt("nds.rtcOffsetHrs", hrs).apply();
        applyRtcFromPrefs();
    }

    void toggleLid() {
        lidClosed = !lidClosed;
        try { host.nativeSetNdsLid(lidClosed); } catch (Throwable ignored) { }
        host.onStateChanged();
        host.toast(lidClosed ? host.t("NDS 已合盖（休眠 / 解谜触发）") : host.t("NDS 已开盖（唤醒）"));
    }

    void pulseMicBlow() {
        handler.removeCallbacks(stopMicPulse);
        micBlowOn = true;
        try { host.nativeSetNdsMicBlow(true); } catch (Throwable ignored) { }
        host.onStateChanged();
        host.toast(host.t("正在模拟吹气（1.5 秒）…"));
        handler.postDelayed(stopMicPulse, 1500);
    }

    void toggleMicBlow() {
        handler.removeCallbacks(stopMicPulse);
        micBlowOn = !micBlowOn;
        try { host.nativeSetNdsMicBlow(micBlowOn); } catch (Throwable ignored) { }
        host.onStateChanged();
        host.toast(micBlowOn ? host.t("持续模拟吹麦已开启") : host.t("模拟吹麦已关闭"));
    }

    void cycleDualLayout() {
        dualPreset = (dualPreset + 1) % 4;
        host.applyDualScreenPreset(dualPreset);
        host.onStateChanged();
        host.toast(host.t("双屏布局：") + presetLabel(dualPreset));
    }

    // R1901 / R1911: 兼容历史 nds.3dScale 键，数字代表双屏输出倍率，3D 光栅上限仍为 3×；加载图集时从 1× 自动升至 3× 流畅档。
    static final int MAX_HD_SCALE = 6;
    static final int AUTO_HD_SCALE = 3;
    private static final int NDS_TOTAL_NATIVE_PIXELS = 256 * 192 * 2;

    static int clampHdScale(int scale) {
        return Math.max(1, Math.min(MAX_HD_SCALE, scale));
    }

    static String[] hdChoices(LibrarySlotsUi.Translator tr) {
        return new String[] { tr.tr("1× 原生"), tr.tr("2× 高清"), tr.tr("3× 超清"),
                "4× 2D", "5× 2D", "6× 2D" };
    }

    static void addHdHint(LinearLayout parent, ThemePaletteHelper.Colors th, DisplayMetrics dm,
                          LibrarySlotsUi.Translator tr) {
        TextView hint = new TextView(parent.getContext());
        hint.setText(tr.tr("4× 至 6× 放大 2D 画面，3D 最高 3×。如有卡顿，请降低倍率。"));
        hint.setTextColor((th.fg & 0x00FFFFFF) | 0xC0000000);
        hint.setTextSize(11.5f);
        hint.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 2f), 0);
        parent.addView(hint);
    }

    private String nds3dScaleLabel(int s) {
        if (s == 2) return host.t("2× 高清 (512×384)");
        if (s == 3) return host.t("3× 超清 (768×576)");
        if (s >= 4) return s + "× 2D (" + (256 * s) + "×" + (192 * s) + ") · 3D ≤ 3×";
        return host.t("1× 原生 (256×192)");
    }

    private String presetLabel(int p) {
        switch (p) {
            case 1: return host.t("左大右小");
            case 2: return host.t("上大下小");
            case 3: return host.t("单主屏大视野");
            default: return host.t("默认对称");
        }
    }

    private String rtcShortLabel(int hrs) {
        if (hrs == 0) return host.t("实时 0h");
        if (hrs == 24) return "+1" + host.t("天");
        if (hrs == 168) return "+7" + host.t("天");
        return (hrs > 0 ? "+" : "") + hrs + "h";
    }

    private String rtcOffsetLabel(int hrs) {
        if (hrs == 0) return host.t("系统实时（0 偏移）");
        if (hrs == 24) return "+1 " + host.t("天");
        if (hrs == 168) return "+7 " + host.t("天");
        return (hrs > 0 ? "+" : "") + hrs + " " + host.t("小时");
    }

    private interface ChoiceCallback {
        void onSelect(int idx);
    }

    private Button[] addChoiceChips(LinearLayout root, Activity act, final ThemePaletteHelper.Colors th,
                                    final DisplayMetrics dm, String titleCn, String[] labels,
                                    int cols, int initialIdx, final ChoiceCallback cb) {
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

    private final class HdPackCard {
        final int session = romSession;
        final TextView status;
        final Button load, disable;
        final Runnable onAutoScaled;
        String romId;
        int nativeSession;
        int requestNumber;

        String timing(int[] stats) {
            if (stats[4] == 0) return host.t("请以原速 60 Hz 游玩后重新打开工具查看帧时。");
            String result = String.format(java.util.Locale.ROOT,
                    "\nP95 %.2f ms  ·  %d / 120\n%s %.2f ms  ·  %s %.2f ms\n%s %.2f MiB",
                    stats[5] / 1000.0, stats[4], host.t("模拟"), stats[6] / 1000.0,
                    host.t("显示"), stats[7] / 1000.0, host.t("进程峰值"), stats[10] / 1024.0);
            if (stats[9] > 0) result += String.format(java.util.Locale.ROOT,
                    "\n%s %.2f MiB  ·  P95 %.2f ms", host.t("GL 上传"), stats[9] / 1048576.0, stats[8] / 1000.0);
            if (stats[4] >= 30 && stats[5] > 16700 && host.effectiveNds3dScale() > 1)
                result += "\n" + host.t("超过 16.7 ms，建议降一档。");
            return result;
        }

        HdPackCard(LinearLayout root, Activity act, ThemePaletteHelper.Colors th, DisplayMetrics dm,
                   Runnable onAutoScaled) {
            this.onAutoScaled = onAutoScaled;
            status = new TextView(act);
            status.setTextIsSelectable(true);
            status.setTextSize(12f);
            status.setTextColor(th.fg);
            UiStyle.styleCard(status, th.dark, th.accent, dm);
            root.addView(status);
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            load = new Button(act);
            disable = new Button(act);
            load.setText(host.t("加载高清图块"));
            disable.setText(host.t("关闭图块"));
            UiStyle.styleDrawerRow(load, th.dark, th.fg, th.accent, false, dm);
            UiStyle.styleDrawerRow(disable, th.dark, th.fg, th.accent, false, dm);
            load.setGravity(Gravity.CENTER);
            disable.setGravity(Gravity.CENTER);
            row.addView(load, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            LinearLayout.LayoutParams second = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            second.leftMargin = UiStyle.dp(dm, 6f);
            row.addView(disable, second);
            root.addView(row);
            load.setOnClickListener(v -> request(1));
            disable.setOnClickListener(v -> request(-1));
        }

        void start() {
            status.post(() -> request(0));
        }

        void request(int op) {
            final int seq = ++requestNumber;
            final String id = romId;
            final int generation = nativeSession;
            status.setText(host.t("正在检查高清图块…"));
            load.setEnabled(false);
            disable.setEnabled(false);
            HD_IO.execute(() -> {
                if (session != romSession) return;
                final int[] stats = new int[11];
                stats[3] = generation;
                String result = null;
                try {
                    String dir = null;
                    if (op > 0) {
                        java.io.File files = host.activity().getExternalFilesDir(null);
                        if (files != null) dir = new java.io.File(files, "nds-hd").getAbsolutePath();
                    } else if (op < 0) {
                        dir = "";
                    }
                    // Reset can be pressed before the very first query finishes.
                    String selected = id;
                    if (op < 0 && selected == null) selected = host.ndsHdPack(null, null, stats);
                    if (session != romSession) return;
                    result = host.ndsHdPack(dir, selected, stats);
                    if (op > 0 && dir == null) stats[0] = -1;
                } catch (RuntimeException | LinkageError ignored) {
                    stats[0] = -1;
                }
                final String current = result;
                handler.post(() -> {
                    AlertDialog curDlg = dlg;
                    if (session != romSession || seq != requestNumber
                            || curDlg == null || !curDlg.isShowing()) return;
                    if (current == null || current.isEmpty()) {
                        status.setText(host.t("请在当前 NDS 游戏中重新打开工具。"));
                        return;
                    }
                    romId = current;
                    nativeSession = stats[3];
                    boolean active = stats[1] > 0;
                    if (op > 0 && active && clampHdScale(host.effectiveNds3dScale()) <= 1) {
                        host.onSelectNds3dScale(AUTO_HD_SCALE);
                        if (onAutoScaled != null) onAutoScaled.run();
                        host.toast(host.t("已自动升至 3× 流畅高清档"));
                    }
                    int hitPct = Math.min(100, Math.round(stats[2] * 100f / NDS_TOTAL_NATIVE_PIXELS));
                    String where = "Android/data/" + host.activity().getPackageName() + "/files/nds-hd/" + current + "/ (atlas.txt / tiles.txt)";
                    status.setText((stats[0] < 0 ? host.t("请检查图块清单与 PNG 文件。") + "\n" : "")
                            + host.t("高清图块仅本局生效，请选择 2× 以上倍率。") + "\n" + where
                            + "\n" + host.t("已加载图块数") + " " + stats[1]
                            + "  ·  " + host.t("最近一帧命中像素") + " " + hitPct + "% (" + stats[2] + ")\n" + timing(stats));
                    load.setText(active ? host.t("重载高清图块") : host.t("加载高清图块"));
                    load.setEnabled(true);
                    disable.setEnabled(active);
                });
            });
        }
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
        String curCore = host.currentCoreName();
        boolean isNds = "nds".equalsIgnoreCase(curCore);
        note.setText(isNds
                ? host.t("全部 NDS 硬件工具均为零权限纯软件模拟，不申请麦克风权限，默认对称布局与 NDS 默认键位随时一键复原。")
                : host.t("提示：当前活动核非 NDS，以下合盖/吹麦/时钟设定将在装载 NDS 卡带时生效。"));
        note.setTextColor(subFg);
        note.setTextSize(12f);
        note.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f));
        root.addView(note);

        // R1900: 顶部实时状态摘要卡片（高清倍率 / 双屏布局 / RTC 偏移原位联动刷新）
        final LinearLayout summaryCard = new LinearLayout(act);
        summaryCard.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(summaryCard, th.dark, th.accent, dm);
        final TextView summaryTv = new TextView(act);
        summaryTv.setTextColor(th.fg);
        summaryTv.setTextSize(12f);
        summaryCard.addView(summaryTv);
        LinearLayout.LayoutParams sclp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        sclp.bottomMargin = UiStyle.dp(dm, 8f);
        root.addView(summaryCard, sclp);

        final int[] curRtcHrsRef = { prefs.getInt("nds.rtcOffsetHrs", 0) };
        final Runnable syncSummary = new Runnable() {
            @Override public void run() {
                int sc = clampHdScale(host.effectiveNds3dScale());
                summaryTv.setText(nds3dScaleLabel(sc) + " · " + presetLabel(dualPreset)
                        + " · " + rtcShortLabel(curRtcHrsRef[0]));
            }
        };
        syncSummary.run();

        // 1. 合盖休眠 & 持续模拟吹麦 2 列可视化原地拨动开关
        final UiStyle.SwitchTile swLid = UiStyle.makeSwitchTile(
                act, host.t("合盖休眠"), host.t("已合盖"), host.t("已开盖"),
                lidClosed, th.dark, th.fg, th.accent, dm);
        swLid.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                toggleLid();
                UiStyle.updateSwitchTile(swLid, lidClosed, host.t("已合盖"), host.t("已开盖"),
                        th.dark, th.fg, th.accent, dm);
            }
        });

        final UiStyle.SwitchTile swMic = UiStyle.makeSwitchTile(
                act, host.t("持续吹麦"), host.t("已开启"), host.t("已关闭"),
                micBlowOn, th.dark, th.fg, th.accent, dm);
        swMic.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                toggleMicBlow();
                UiStyle.updateSwitchTile(swMic, micBlowOn, host.t("已开启"), host.t("已关闭"),
                        th.dark, th.fg, th.accent, dm);
            }
        });

        LinearLayout swRow = new LinearLayout(act);
        swRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        l2.leftMargin = UiStyle.dp(dm, 6f);
        swRow.addView(swLid.root, l1);
        swRow.addView(swMic.root, l2);
        root.addView(swRow);

        Button pulseBtn = new Button(act);
        pulseBtn.setText("🎤 " + host.t("模拟麦克风吹气（1.5 秒脉冲，零权限）"));
        UiStyle.styleDrawerRow(pulseBtn, th.dark, th.fg, th.accent, true, dm);
        pulseBtn.setGravity(Gravity.CENTER);
        pulseBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { pulseMicBlow(); }
        });
        root.addView(pulseBtn);

        // 2. NDS 全屏高清 6 档，分两行
        final int cur3dScale = clampHdScale(host.effectiveNds3dScale());
        String[] scaleOpts = hdChoices(host::t);
        final Button[] scaleBtns = addChoiceChips(root, act, th, dm, "NDS 全屏高清 (2D+3D)", scaleOpts, 3, cur3dScale - 1,
                new ChoiceCallback() {
            @Override public void onSelect(int idx) {
                int scVal = idx + 1;
                host.onSelectNds3dScale(scVal);
                syncSummary.run();
                host.toast(host.t("NDS 全屏高清：") + nds3dScaleLabel(scVal));
            }
        });
        addHdHint(root, th, dm, host::t);
        final HdPackCard pack = isNds ? new HdPackCard(root, act, th, dm, () -> {
            setChipSelection(scaleBtns, clampHdScale(host.effectiveNds3dScale()) - 1, th, dm);
            syncSummary.run();
        }) : null;
        final UiStyle.SwitchTile swAutoHd = UiStyle.makeSwitchTile(
                act, host.t("开局自动加载高清图块"), host.t("已开启"), host.t("已关闭"),
                isHdAutoLoad(), th.dark, th.fg, th.accent, dm);
        swAutoHd.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean next = !isHdAutoLoad();
                setHdAutoLoad(next);
                UiStyle.updateSwitchTile(swAutoHd, next, host.t("已开启"), host.t("已关闭"),
                        th.dark, th.fg, th.accent, dm);
                host.toast(next ? host.t("开局自动加载高清图块已开启") : host.t("开局自动加载高清图块已关闭"));
            }
        });
        LinearLayout.LayoutParams ahLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        ahLp.topMargin = UiStyle.dp(dm, 6f);
        root.addView(swAutoHd.root, ahLp);
        if (pack != null) {
            Button lower = new Button(act);
            lower.setText(host.t("降低一档高清倍率"));
            UiStyle.styleDrawerRow(lower, th.dark, th.fg, th.accent, false, dm);
            lower.setGravity(Gravity.CENTER);
            lower.setOnClickListener(v -> {
                int current = clampHdScale(host.effectiveNds3dScale());
                if (current <= 1) {
                    host.toast(host.t("当前已是原生倍率。"));
                    return;
                }
                scaleBtns[current - 2].performClick();
                pack.request(0);
            });
            root.addView(lower);
        }

        // 3. 双屏布局 4 档 2×2 直选
        String[] dualOpts = { host.t("默认对称"), host.t("左大右小"), host.t("上大下小"), host.t("单主屏大视野") };
        final Button[] dualBtns = addChoiceChips(root, act, th, dm, "双屏显示模式", dualOpts, 2, dualPreset,
                new ChoiceCallback() {
            @Override public void onSelect(int idx) {
                dualPreset = idx;
                host.applyDualScreenPreset(idx);
                host.onStateChanged();
                syncSummary.run();
                host.toast(host.t("双屏布局：") + presetLabel(idx));
            }
        });

        // 4. RTC 时钟偏移 9 档直选芯片
        int curRtcIdx = 0;
        String[] rtcOpts = new String[RTC_OFFSET_HOURS.length];
        for (int i = 0; i < RTC_OFFSET_HOURS.length; i++) {
            rtcOpts[i] = rtcShortLabel(RTC_OFFSET_HOURS[i]);
            if (RTC_OFFSET_HOURS[i] == curRtcHrsRef[0]) curRtcIdx = i;
        }
        final Button[] rtcBtns = addChoiceChips(root, act, th, dm, "RTC 时钟偏移", rtcOpts, 3, curRtcIdx,
                new ChoiceCallback() {
            @Override public void onSelect(int idx) {
                int hrs = RTC_OFFSET_HOURS[idx];
                curRtcHrsRef[0] = hrs;
                setRtcOffsetHours(hrs);
                syncSummary.run();
                host.toast(host.t("RTC 时钟偏移：") + rtcOffsetLabel(hrs));
            }
        });

        // 5. R1900: 恢复 NDS 工具默认（现代暗色二次确认 + 原位刷新全部开关、芯片与摘要，零弹窗重建跳顶）
        Button resetBtn = new Button(act);
        resetBtn.setText(host.t("恢复 NDS 工具默认"));
        UiStyle.styleDrawerRow(resetBtn, th.dark, th.fg, th.accent, false, dm);
        resetBtn.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        rlp.topMargin = UiStyle.dp(dm, 12f);
        resetBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                UiStyle.themedDialog(act, th.dark)
                        .setTitle(host.t("确定恢复 NDS 工具默认"))
                        .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                host.t("将把合盖、吹麦、NDS 全屏高清倍率、双屏布局与 RTC 时钟偏移全部恢复为默认状态。")))
                        .setPositiveButton(host.t("恢复默认"), new DialogInterface.OnClickListener() {
                            @Override public void onClick(DialogInterface d, int w) {
                                handler.removeCallbacks(stopMicPulse);
                                lidClosed = false;
                                micBlowOn = false;
                                try { host.nativeSetNdsLid(false); } catch (Throwable ignored) { }
                                try { host.nativeSetNdsMicBlow(false); } catch (Throwable ignored) { }
                                host.onSelectNds3dScale(1);
                                setHdAutoLoad(false);
                                if (pack != null) pack.request(-1);
                                dualPreset = 0;
                                host.applyDualScreenPreset(0);
                                curRtcHrsRef[0] = 0;
                                setRtcOffsetHours(0);
                                host.onStateChanged();
                                UiStyle.updateSwitchTile(swLid, false, host.t("已合盖"), host.t("已开盖"),
                                        th.dark, th.fg, th.accent, dm);
                                UiStyle.updateSwitchTile(swMic, false, host.t("已开启"), host.t("已关闭"),
                                        th.dark, th.fg, th.accent, dm);
                                UiStyle.updateSwitchTile(swAutoHd, false, host.t("已开启"), host.t("已关闭"),
                                        th.dark, th.fg, th.accent, dm);
                                setChipSelection(scaleBtns, 0, th, dm);
                                setChipSelection(dualBtns, 0, th, dm);
                                setChipSelection(rtcBtns, 0, th, dm);
                                syncSummary.run();
                                host.toast(host.t("已恢复 NDS 工具默认设置"));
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
                .setTitle(host.t("NDS 专属工具"))
                .setView(sc)
                .setNegativeButton(host.t("关闭"), null)
                .show();
        if (pack != null) pack.start();
    }
}
