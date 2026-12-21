package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.graphics.Typeface;
import android.net.Uri;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.Locale;

// R1864: 多机种 BIOS / 固件管理模块（支持 PS1 / Saturn / GBA / NDS 零权限 SAF 导入、CRC32 校验与移除，零块注释）
final class BiosManagerHelper {

    static final int REQ_BIOS_IMPORT = 1094;

    interface Host {
        Activity activity();
        File filesDir();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        String[] nativeBiosStatusRows();
        String nativeBiosImport(String srcPath);
        boolean nativeBiosRemove(String slotId);
    }

    private static final String[] FILTER_CORES = { "", "psx", "ss", "gba", "nds" };
    private static final String[] FILTER_LABELS = { "全部", "PS1", "SS", "GBA", "NDS" };

    private final Host host;
    private AlertDialog dlg = null;
    private int activeFilter = 0;
    private boolean onlyInstalled = false;

    BiosManagerHelper(Host host) {
        this.host = host;
    }

    void launchImportPicker() {
        try {
            Intent it = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            it.addCategory(Intent.CATEGORY_OPENABLE);
            it.setType("*" + "/" + "*");
            host.activity().startActivityForResult(it, REQ_BIOS_IMPORT);
        } catch (Throwable e) {
            host.toast(host.t("无法打开文件选择器：") + e.getMessage());
        }
    }

    void handleImportUri(final Uri uri) {
        if (uri == null) return;
        host.toast(host.t("正在校验并导入 BIOS / 固件…"));
        new Thread(new Runnable() {
            @Override public void run() {
                String disp = SafRomScanner.resolveDisplayName(host.activity(), uri);
                if (disp == null || disp.length() == 0) disp = "bios.bin";
                String safe = sanitizeName(disp);
                File tmpDir = new File(host.filesDir(), "bios_import_tmp");
                if (!tmpDir.exists()) tmpDir.mkdirs();
                final File tmp = new File(tmpDir, safe);
                String copyErr = null;
                InputStream in = null;
                FileOutputStream out = null;
                try {
                    in = host.activity().getContentResolver().openInputStream(uri);
                    if (in == null) {
                        copyErr = "cannot open stream";
                    } else {
                        out = new FileOutputStream(tmp);
                        byte[] buf = new byte[16384];
                        int n;
                        long total = 0L;
                        while ((n = in.read(buf)) > 0) {
                            total += n;
                            if (total > 2L * 1024L * 1024L) {
                                copyErr = "file > 2MB";
                                break;
                            }
                            out.write(buf, 0, n);
                        }
                        out.flush();
                    }
                } catch (Throwable e) {
                    copyErr = String.valueOf(e.getMessage());
                } finally {
                    try { if (out != null) out.close(); } catch (Throwable ignored) { }
                    try { if (in != null) in.close(); } catch (Throwable ignored) { }
                }

                if (copyErr != null) {
                    try { tmp.delete(); } catch (Throwable ignored) { }
                    final String errFinal = copyErr;
                    host.activity().runOnUiThread(new Runnable() {
                        @Override public void run() {
                            host.toast(host.t("BIOS 导入失败：") + errFinal);
                        }
                    });
                    return;
                }

                String nativeRes = "";
                try {
                    nativeRes = host.nativeBiosImport(tmp.getAbsolutePath());
                } catch (Throwable e) {
                    nativeRes = "ERR|" + e.getMessage();
                } finally {
                    try { tmp.delete(); } catch (Throwable ignored) { }
                }

                final String resFinal = nativeRes != null ? nativeRes : "ERR|unknown";
                host.activity().runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (resFinal.startsWith("OK|")) {
                            host.toast(host.t("BIOS 导入成功：") + resFinal.substring(3));
                            showDialog();
                        } else {
                            String msg = resFinal.startsWith("ERR|") ? resFinal.substring(4) : resFinal;
                            host.toast(host.t("BIOS 校验未通过：") + msg);
                        }
                    }
                });
            }
        }).start();
    }

    void showDialog() {
        dismissIfShowing();
        final Activity act = host.activity();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final ThemePaletteHelper.Colors th = host.themeColors();

        ScrollView sc = new ScrollView(act);
        sc.setBackgroundColor(th.bg);

        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        final int pad = UiStyle.dp(dm, 14f);
        root.setPadding(pad, pad, pad, pad);

        final int mutedCol = th.dark ? 0xFFA6B4CC : 0xFF475569;

        TextView intro = new TextView(act);
        intro.setText(host.t("所有机种默认内置 HLE 固件，开箱即玩；导入原厂 BIOS 可进一步增强 PS1 / Saturn / GBA / NDS 商业镜像与 .chd 光盘兼容性。"));
        intro.setTextColor(mutedCol);
        intro.setTextSize(12.5f);
        intro.setPadding(0, 0, 0, UiStyle.dp(dm, 10f));
        root.addView(intro);

        Button importBtn = new Button(act);
        importBtn.setText(host.t("从手机选择并自动识别导入 BIOS 文件"));
        importBtn.setTextColor(0xFFFFFFFF);
        importBtn.setTextSize(13.5f);
        importBtn.setTypeface(Typeface.DEFAULT_BOLD);
        importBtn.setAllCaps(false);
        importBtn.setSingleLine(false);
        importBtn.setBackground(UiStyle.rounded(th.accent, th.accent, 10f, 1f, dm));
        importBtn.setPadding(UiStyle.dp(dm, 14f), UiStyle.dp(dm, 10f),
                UiStyle.dp(dm, 14f), UiStyle.dp(dm, 10f));
        importBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                launchImportPicker();
            }
        });
        LinearLayout.LayoutParams ilp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        ilp.bottomMargin = UiStyle.dp(dm, 10f);
        root.addView(importBtn, ilp);

        // R1888: 按机种直筛芯片条（全部 / PS1 / SS / GBA / NDS）+ 原位 SwitchTile「仅看已安装」
        LinearLayout filterRow = new LinearLayout(act);
        filterRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        flp.bottomMargin = UiStyle.dp(dm, 8f);
        final Button[] filterBtns = new Button[FILTER_CORES.length];

        final LinearLayout listBox = new LinearLayout(act);
        listBox.setOrientation(LinearLayout.VERTICAL);

        final TextView foot = new TextView(act);
        foot.setTextColor(mutedCol);
        foot.setTextSize(12f);
        foot.setPadding(0, UiStyle.dp(dm, 6f), 0, 0);

        final Runnable[] refreshList = new Runnable[1];
        refreshList[0] = new Runnable() {
            @Override public void run() {
                String[] rows = null;
                try {
                    rows = host.nativeBiosStatusRows();
                } catch (Throwable ignored) { }

                listBox.removeAllViews();
                int totalSlots = 0;
                int installedCount = 0;
                int shownCount = 0;
                final String wantCore = FILTER_CORES[activeFilter];
                if (rows != null) {
                    for (int i = 0; i < rows.length; i++) {
                        String r = rows[i];
                        if (r == null || r.length() == 0) continue;
                        String[] parts = r.split("\\|", -1);
                        if (parts.length < 8) continue;
                        totalSlots++;
                        final String slotId = parts[0];
                        final String coreId = parts[1];
                        final String fileName = parts[2];
                        final boolean present = "1".equals(parts[3]);
                        final String sizeStr = parts[4];
                        final String crcHex = parts[5];
                        final String region = parts[6];
                        final String labelCn = parts[7];
                        if (present) installedCount++;
                        if (wantCore.length() > 0 && !wantCore.equalsIgnoreCase(coreId)) continue;
                        if (onlyInstalled && !present) continue;
                        shownCount++;
                        listBox.addView(buildSlotCard(act, dm, th, mutedCol, slotId, coreId, fileName,
                                present, sizeStr, crcHex, region, labelCn, refreshList[0]));
                    }
                }
                if (shownCount == 0) {
                    TextView emptyTv = new TextView(act);
                    emptyTv.setText(host.t("当前筛选下暂无对应固件槽位"));
                    emptyTv.setTextColor(mutedCol);
                    emptyTv.setTextSize(12.5f);
                    emptyTv.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 10f),
                            UiStyle.dp(dm, 4f), UiStyle.dp(dm, 10f));
                    listBox.addView(emptyTv);
                }
                foot.setText(String.format(Locale.US, "%s %d / %d",
                        host.t("已安装固件槽位："), installedCount, totalSlots));
            }
        };

        for (int i = 0; i < FILTER_CORES.length; i++) {
            final int idx = i;
            Button fb = new Button(act);
            fb.setText(i == 0 ? host.t(FILTER_LABELS[i]) : FILTER_LABELS[i]);
            UiStyle.styleSegmentPill(fb, i == activeFilter, th.dark, th.fg, th.accent, dm);
            fb.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    activeFilter = idx;
                    for (int k = 0; k < filterBtns.length; k++) {
                        UiStyle.styleSegmentPill(filterBtns[k], k == activeFilter, th.dark, th.fg, th.accent, dm);
                    }
                    refreshList[0].run();
                }
            });
            filterBtns[i] = fb;
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (i > 0) blp.leftMargin = UiStyle.dp(dm, 4f);
            filterRow.addView(fb, blp);
        }
        root.addView(filterRow, flp);

        final UiStyle.SwitchTile onlySw = UiStyle.makeSwitchTile(
                act, host.t("仅看已安装"),
                host.t("只看本机已导入固件"), host.t("显示全部固件槽位"),
                onlyInstalled, th.dark, th.fg, th.accent, dm);
        onlySw.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                onlyInstalled = !onlyInstalled;
                UiStyle.updateSwitchTile(onlySw, onlyInstalled,
                        host.t("只看本机已导入固件"), host.t("显示全部固件槽位"),
                        th.dark, th.fg, th.accent, dm);
                refreshList[0].run();
            }
        });
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        slp.bottomMargin = UiStyle.dp(dm, 10f);
        root.addView(onlySw.root, slp);

        root.addView(listBox);
        root.addView(foot);
        refreshList[0].run();

        sc.addView(root);

        dlg = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("BIOS / 固件管理"))
                .setView(sc)
                .setPositiveButton(host.t("关闭"), null)
                .show();
    }

    private View buildSlotCard(final Activity act, final DisplayMetrics dm,
                               final ThemePaletteHelper.Colors th, final int mutedCol,
                               final String slotId, final String coreId, final String fileName,
                               final boolean present, final String sizeStr,
                               final String crcHex, final String region, final String labelCn,
                               final Runnable onRemoved) {
        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.VERTICAL);
        final int cp = UiStyle.dp(dm, 11f);
        card.setPadding(cp, cp, cp, cp);
        final int bgCol = th.dark ? 0xFF1F2633 : 0xFFF3F6FB;
        final int bdCol = present
                ? (th.dark ? 0xFF22C55E : 0xFF16A34A)
                : (th.dark ? 0xFF334155 : 0xFFCBD5E1);
        card.setBackground(UiStyle.rounded(bgCol, bdCol, 10f, 1.2f, dm));

        LinearLayout top = new LinearLayout(act);
        top.setOrientation(LinearLayout.HORIZONTAL);
        top.setGravity(Gravity.CENTER_VERTICAL);

        TextView title = new TextView(act);
        title.setText(coreId.toUpperCase(Locale.US) + " · " + host.t(labelCn));
        title.setTextColor(th.fg);
        title.setTextSize(13.5f);
        title.setTypeface(Typeface.DEFAULT_BOLD);
        top.addView(title, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView badge = new TextView(act);
        badge.setText(present ? host.t("已安装") : host.t("HLE 内置"));
        badge.setTextSize(11f);
        badge.setTypeface(Typeface.DEFAULT_BOLD);
        badge.setTextColor(present ? 0xFFFFFFFF : mutedCol);
        badge.setPadding(UiStyle.dp(dm, 7f), UiStyle.dp(dm, 2f),
                UiStyle.dp(dm, 7f), UiStyle.dp(dm, 2f));
        badge.setBackground(UiStyle.rounded(
                present ? (th.dark ? 0xFF15803D : 0xFF16A34A)
                        : (th.dark ? 0xFF334155 : 0xFFE2E8F0),
                0x00000000, 8f, 0f, dm));
        top.addView(badge);
        card.addView(top);

        TextView meta = new TextView(act);
        if (present) {
            meta.setText(fileName + " · " + formatBytes(sizeStr)
                    + " · CRC32 " + crcHex
                    + (region.length() > 0 ? (" · " + region) : ""));
        } else {
            meta.setText(host.t("目标文件名：") + fileName + "  (" + host.t("点击上方导入自动识别") + ")");
        }
        meta.setTextColor(mutedCol);
        meta.setTextSize(11.5f);
        meta.setPadding(0, UiStyle.dp(dm, 4f), 0, 0);
        card.addView(meta);

        if (present) {
            LinearLayout actions = new LinearLayout(act);
            actions.setOrientation(LinearLayout.HORIZONTAL);
            actions.setGravity(Gravity.END);
            actions.setPadding(0, UiStyle.dp(dm, 6f), 0, 0);

            Button rmBtn = new Button(act);
            rmBtn.setText(host.t("移除固件"));
            rmBtn.setTextSize(11.5f);
            rmBtn.setAllCaps(false);
            rmBtn.setTextColor(th.dark ? 0xFFFCA5A5 : 0xFFB91C1C);
            rmBtn.setBackground(UiStyle.rounded(
                    th.dark ? 0xFF3B1D24 : 0xFFFEE2E2,
                    th.dark ? 0xFF991B1B : 0xFFFCA5A5, 8f, 1f, dm));
            rmBtn.setPadding(UiStyle.dp(dm, 10f), UiStyle.dp(dm, 4f),
                    UiStyle.dp(dm, 10f), UiStyle.dp(dm, 4f));
            rmBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    confirmRemove(slotId, fileName, onRemoved);
                }
            });
            actions.addView(rmBtn);
            card.addView(actions);
        }

        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        clp.bottomMargin = UiStyle.dp(dm, 8f);
        card.setLayoutParams(clp);
        return card;
    }

    private void confirmRemove(final String slotId, final String fileName, final Runnable onRemoved) {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("移除固件"))
                .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                        host.t("确定移除已导入的 ") + fileName + host.t(" 吗？移除后将自动回退到内置 HLE 固件。")))
                .setPositiveButton(host.t("确定移除"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) {
                        boolean ok = false;
                        try { ok = host.nativeBiosRemove(slotId); } catch (Throwable ignored) { }
                        if (ok) {
                            host.toast(host.t("已移除固件：") + fileName);
                        } else {
                            host.toast(host.t("移除固件失败"));
                        }
                        if (onRemoved != null) onRemoved.run();
                    }
                })
                .setNegativeButton(host.t("取消"), null)
                .show();
    }

    private void dismissIfShowing() {
        try {
            if (dlg != null && dlg.isShowing()) dlg.dismiss();
        } catch (Throwable ignored) { }
        dlg = null;
    }

    private static String sanitizeName(String raw) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < raw.length(); i++) {
            char c = raw.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                    || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
                sb.append(c);
            } else {
                sb.append('_');
            }
        }
        String s = sb.toString();
        if (s.length() == 0 || s.startsWith(".")) s = "bios_" + s;
        return s;
    }

    private static String formatBytes(String sizeStr) {
        long sz = 0L;
        try { sz = Long.parseLong(sizeStr); } catch (Throwable ignored) { }
        if (sz >= 1024L * 1024L) {
            return String.format(Locale.US, "%.1f MB", sz / (1024.0 * 1024.0));
        }
        if (sz >= 1024L) {
            return String.format(Locale.US, "%d KB", sz / 1024L);
        }
        return sz + " B";
    }
}
