package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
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

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.Locale;

// R1843: 离线金手指库管理器（usrcheat.dat / RetroArch .cht / AR 文本 SAF 导入、游戏 4 字码自动匹配、检索勾选与持久化，零块注释）
final class CheatDbHelper {

    static final int REQ_CHEAT_DB_IMPORT = 7201;

    interface Host {
        Activity activity();
        File filesDir();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        String currentGameConfigKey();
        String nativeRomGameCode();
        String nativeCheatDbLoad(String path, String cfgPath);
        String nativeCheatDbStatus();
        String[] nativeCheatDbSearchGames(String query, int maxCount);
        boolean nativeCheatDbSelectGame(int idx, String cfgPath);
        String[] nativeCheatDbItems(String filter, int maxCount);
        boolean nativeCheatDbSetEnabled(int idx, boolean on, String cfgPath);
        void nativeCheatDbClearEnabled(String cfgPath);
    }

    private final Host host;
    private AlertDialog dlg = null;
    private String itemFilter = "";
    private String gameQuery = "";
    private boolean onlyEnabled = false;

    CheatDbHelper(Host host) {
        this.host = host;
    }

    private File cheatDir() {
        File d = new File(host.filesDir(), "cheats");
        if (!d.exists()) d.mkdirs();
        return d;
    }

    private File savedUsrCheatFile() {
        return new File(cheatDir(), "usrcheat.dat");
    }

    private String currentCfgPath() {
        String k = host.currentGameConfigKey();
        if (k == null || k.length() == 0) return "";
        return new File(cheatDir(), "cfg_" + k + ".txt").getAbsolutePath();
    }

    // 装载 ROM 后自动载入已导入的离线 usrcheat.dat 并按 4 字游戏码自动匹配与恢复勾选
    void autoMatchOnRomStart() {
        itemFilter = "";
        gameQuery = "";
        onlyEnabled = false;
        File dat = savedUsrCheatFile();
        if (dat.exists() && dat.length() > 16L) {
            try {
                host.nativeCheatDbLoad(dat.getAbsolutePath(), currentCfgPath());
            } catch (Throwable ignored) { }
        }
    }

    void launchImportPicker() {
        try {
            Intent it = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            it.addCategory(Intent.CATEGORY_OPENABLE);
            it.setType("*" + "/" + "*");
            host.activity().startActivityForResult(it, REQ_CHEAT_DB_IMPORT);
        } catch (Throwable e) {
            host.toast(host.t("无法打开文件选择器：") + e.getMessage());
        }
    }

    void handleImportUri(final Uri uri) {
        if (uri == null) return;
        host.toast(host.t("正在导入离线金手指库…"));
        new Thread(new Runnable() {
            @Override public void run() {
                String disp = SafRomScanner.resolveDisplayName(host.activity(), uri);
                if (disp == null || disp.length() == 0) disp = "imported.cht";
                String lower = disp.toLowerCase(Locale.US);
                boolean isUsrDat = lower.endsWith(".dat");
                String safeBase = isUsrDat ? "usrcheat.dat" : sanitizeName(disp);
                File dst = new File(cheatDir(), safeBase);
                File tmp = new File(cheatDir(), safeBase + ".tmp");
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
                            if (total > 64L * 1024L * 1024L) {
                                copyErr = "file > 64MB";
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
                            host.toast(host.t("金手指库导入失败：") + errFinal);
                        }
                    });
                    return;
                }
                if (dst.exists()) dst.delete();
                if (!tmp.renameTo(dst)) {
                    try { tmp.delete(); } catch (Throwable ignored) { }
                    host.activity().runOnUiThread(new Runnable() {
                        @Override public void run() {
                            host.toast(host.t("金手指库写入失败"));
                        }
                    });
                    return;
                }

                final String res = host.nativeCheatDbLoad(dst.getAbsolutePath(), currentCfgPath());
                host.activity().runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (res != null && res.startsWith("OK|")) {
                            host.toast(host.t("已载入离线金手指：") + res.substring(3));
                            showDialog();
                        } else {
                            String msg = (res != null && res.startsWith("ERR|")) ? res.substring(4) : String.valueOf(res);
                            host.toast(host.t("无法解析金手指文件：") + msg);
                        }
                    }
                });
            }
        }, "y-cheatdb-import").start();
    }

    private static String sanitizeName(String raw) {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < raw.length() && sb.length() < 48; i++) {
            char c = raw.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                    || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
                sb.append(c);
            } else {
                sb.append('_');
            }
        }
        String s = sb.toString();
        if (s.length() == 0 || s.startsWith(".")) s = "cheats.cht";
        return s;
    }

    private static int parseIntSafe(String s, int def) {
        try { return Integer.parseInt(s.trim()); } catch (Throwable ignored) { return def; }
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

        final TextView head = new TextView(act);
        head.setTextColor(th.accent);
        head.setTextSize(13f);
        head.setTypeface(Typeface.DEFAULT_BOLD);
        head.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f));
        root.addView(head);

        final TextView matchedTv = new TextView(act);
        matchedTv.setTextColor(subFg);
        matchedTv.setTextSize(12.5f);
        matchedTv.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        root.addView(matchedTv);

        // 操作栏：导入 / 切换游戏 / 全关（动态显隐、原位刷新不重弹）
        LinearLayout topRow = new LinearLayout(act);
        topRow.setOrientation(LinearLayout.HORIZONTAL);
        topRow.setPadding(0, 0, 0, UiStyle.dp(dm, 8f));

        Button impBtn = new Button(act);
        impBtn.setText(host.t("导入 .dat / .cht"));
        UiStyle.styleCompactPill(impBtn, true, true, th.dark, th.fg, th.accent, dm);
        impBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                try { if (dlg != null) dlg.dismiss(); } catch (Throwable ignored) { }
                launchImportPicker();
            }
        });
        topRow.addView(impBtn, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1.15f));

        final Button pickBtn = new Button(act);
        pickBtn.setText(host.t("切换游戏"));
        UiStyle.styleCompactPill(pickBtn, false, true, th.dark, th.fg, th.accent, dm);
        LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        plp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
        topRow.addView(pickBtn, plp);

        final Button offBtn = new Button(act);
        offBtn.setText(host.t("全部关闭"));
        UiStyle.styleCompactPill(offBtn, false, true, th.dark, th.fg, th.accent, dm);
        LinearLayout.LayoutParams olp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 0.9f);
        olp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
        topRow.addView(offBtn, olp);
        root.addView(topRow);

        // R1889: 原位「仅看已启用」开关 + 筛选搜索栏，切条件原位局部刷新不闪屏不跳顶
        final UiStyle.SwitchTile onlySw = UiStyle.makeSwitchTile(
                act, host.t("仅看已启用"),
                host.t("只显示当前已开启的金手指"), host.t("显示当前游戏全部金手指"),
                onlyEnabled, th.dark, th.fg, th.accent, dm);
        LinearLayout.LayoutParams swLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        swLp.bottomMargin = UiStyle.dp(dm, 8f);
        root.addView(onlySw.root, swLp);

        final LinearLayout fRow = new LinearLayout(act);
        fRow.setOrientation(LinearLayout.HORIZONTAL);
        fRow.setGravity(Gravity.CENTER_VERTICAL);
        fRow.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
        final EditText fEdit = new EditText(act);
        fEdit.setHint(host.t("按名称筛选金手指…"));
        fEdit.setText(itemFilter);
        fEdit.setSingleLine(true);
        fEdit.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        fEdit.setTextColor(th.fg);
        fEdit.setHintTextColor(subFg);
        fEdit.setTextSize(13.5f);
        fEdit.setPadding(UiStyle.dp(dm, 8f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 8f), UiStyle.dp(dm, 6f));
        UiStyle.styleCard(fEdit, th.dark, th.accent, dm);
        fRow.addView(fEdit, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button goBtn = new Button(act);
        goBtn.setText(host.t("筛选"));
        UiStyle.styleCompactPill(goBtn, false, true, th.dark, th.fg, th.accent, dm);
        LinearLayout.LayoutParams glp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        glp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
        fRow.addView(goBtn, glp);
        root.addView(fRow);

        final LinearLayout listBox = new LinearLayout(act);
        listBox.setOrientation(LinearLayout.VERTICAL);
        root.addView(listBox);

        final int[] stateRef = { 0, 0, 0 }; // [totalGames, itemCount, enabledCount]
        final String[] dispRef = { "", "" }; // [romDisp, dbDisp]

        final Runnable refreshHead = new Runnable() {
            @Override public void run() {
                head.setText(host.t("ROM 游戏码：") + dispRef[0]
                        + "  ·  " + host.t("库：") + dispRef[1]
                        + "  ·  " + host.t("已启 ") + stateRef[2] + "/" + stateRef[1]);
                pickBtn.setVisibility(stateRef[0] > 1 ? View.VISIBLE : View.GONE);
                offBtn.setVisibility((stateRef[1] > 0 && stateRef[2] > 0) ? View.VISIBLE : View.GONE);
                onlySw.root.setVisibility(stateRef[1] > 0 ? View.VISIBLE : View.GONE);
                fRow.setVisibility(stateRef[1] > 0 ? View.VISIBLE : View.GONE);
            }
        };

        final Runnable[] refreshList = new Runnable[1];
        refreshList[0] = new Runnable() {
            @Override public void run() {
                listBox.removeAllViews();
                String[] rows = null;
                if (stateRef[1] > 0) {
                    try { rows = host.nativeCheatDbItems(itemFilter, 80); } catch (Throwable ignored) { }
                }
                int shown = 0;
                if (rows != null) {
                    for (int i = 0; i < rows.length; i++) {
                        String row = rows[i];
                        if (onlyEnabled && row != null) {
                            String[] ps = row.split("\\|", -1);
                            if (ps.length >= 2 && !"1".equals(ps[1])) continue;
                        }
                        addCheatCard(listBox, act, th, dm, subFg, row, stateRef, refreshHead, refreshList[0]);
                        shown++;
                    }
                }
                if (shown == 0) {
                    TextView empty = new TextView(act);
                    if (stateRef[0] > 0 && stateRef[1] == 0) {
                        empty.setText(host.t("未按游戏码自动匹配到当前 ROM，请点击上方「切换游戏」手动搜索并选择。"));
                    } else if (stateRef[1] > 0 && onlyEnabled && stateRef[2] == 0) {
                        empty.setText(host.t("当前游戏尚未开启任何金手指，关闭上方「仅看已启用」即可浏览全部条目。"));
                    } else if (stateRef[1] > 0) {
                        empty.setText(host.t("当前筛选关键词无匹配金手指，请清空后重试。"));
                    } else {
                        empty.setText(host.t("尚未加载金手指库。点击「导入 .dat / .cht」即可从本机导入。"));
                    }
                    empty.setTextColor(subFg);
                    empty.setTextSize(12.5f);
                    empty.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 8f));
                    listBox.addView(empty);
                }
            }
        };

        final Runnable refreshAll = new Runnable() {
            @Override public void run() {
                String stRaw = "";
                try { stRaw = host.nativeCheatDbStatus(); } catch (Throwable ignored) { }
                String[] st = (stRaw != null) ? stRaw.split("\\|", -1) : new String[0];
                String kind = st.length > 0 ? st[0] : "";
                String romCode = st.length > 1 ? st[1] : "";
                String gameCode = st.length > 2 ? st[2] : "";
                String gameName = st.length > 3 ? st[3] : "";
                stateRef[0] = st.length > 4 ? parseIntSafe(st[4], 0) : 0;
                stateRef[1] = st.length > 5 ? parseIntSafe(st[5], 0) : 0;
                stateRef[2] = st.length > 6 ? parseIntSafe(st[6], 0) : 0;
                dispRef[0] = (romCode.length() > 0) ? romCode : host.t("未检出");
                dispRef[1] = (kind.length() > 0)
                        ? (kind.toUpperCase(Locale.US) + " (" + stateRef[0] + host.t(" 款)"))
                        : host.t("未导入");
                if (gameName.length() > 0 || gameCode.length() > 0) {
                    matchedTv.setText(host.t("当前匹配：")
                            + (gameCode.length() > 0 ? ("[" + gameCode + "] ") : "") + gameName);
                } else {
                    matchedTv.setText(host.t("支持零权限导入 R4 usrcheat.dat、RetroArch .cht 与 Action Replay 文本码；NDS/GBA 将按 4 字游戏码自动匹配并每帧生效。"));
                }
                fEdit.setText(itemFilter);
                refreshHead.run();
                refreshList[0].run();
            }
        };

        pickBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { showGamePickerDialog(refreshAll); }
        });
        offBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                UiStyle.themedDialog(act, th.dark)
                        .setTitle(host.t("确定关闭全部金手指"))
                        .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                host.t("将一键关闭当前游戏已启用的 ") + stateRef[2] + host.t(" 条离线金手指，可随时再次开启。")))
                        .setPositiveButton(host.t("全部关闭"), new DialogInterface.OnClickListener() {
                            @Override public void onClick(DialogInterface d, int w) {
                                host.nativeCheatDbClearEnabled(currentCfgPath());
                                host.toast(host.t("已关闭全部离线金手指"));
                                refreshAll.run();
                            }
                        })
                        .setNegativeButton(host.t("取消"), null)
                        .show();
            }
        });
        onlySw.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                onlyEnabled = !onlyEnabled;
                UiStyle.updateSwitchTile(onlySw, onlyEnabled,
                        host.t("只显示当前已开启的金手指"), host.t("显示当前游戏全部金手指"),
                        th.dark, th.fg, th.accent, dm);
                refreshList[0].run();
            }
        });
        goBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                itemFilter = fEdit.getText().toString().trim();
                refreshList[0].run();
            }
        });

        refreshAll.run();

        ScrollView sv = new ScrollView(act);
        sv.addView(root);

        AlertDialog.Builder b = UiStyle.themedDialog(act, th.dark);
        b.setTitle(host.t("离线金手指库"));
        b.setView(sv);
        b.setPositiveButton(host.t("关闭"), null);
        dlg = b.create();
        dlg.show();
    }

    private void addCheatCard(LinearLayout root, Activity act, final ThemePaletteHelper.Colors th,
                              final DisplayMetrics dm, int subFg, String row,
                              final int[] enabledRef, final Runnable refreshHead, final Runnable refreshList) {
        if (row == null) return;
        String[] parts = row.split("\\|", -1);
        if (parts.length < 3) return;
        final int idx = parseIntSafe(parts[0], -1);
        if (idx < 0) return;
        final boolean[] onRef = { "1".equals(parts[1]) };
        final String name = parts[2];
        final String desc = (parts.length >= 4) ? parts[3] : "";

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        UiStyle.styleCard(card, th.dark, th.accent, dm);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        clp.setMargins(0, UiStyle.dp(dm, 3f), 0, UiStyle.dp(dm, 3f));

        LinearLayout col = new LinearLayout(act);
        col.setOrientation(LinearLayout.VERTICAL);
        final TextView nm = new TextView(act);
        nm.setText(name);
        nm.setTextColor(onRef[0] ? th.accent : th.fg);
        nm.setTextSize(13.5f);
        nm.setTypeface(Typeface.DEFAULT_BOLD);
        col.addView(nm);
        if (desc.length() > 0) {
            TextView ds = new TextView(act);
            ds.setText(desc);
            ds.setTextColor(subFg);
            ds.setTextSize(11.5f);
            col.addView(ds);
        }
        card.addView(col, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        final Button tog = new Button(act);
        tog.setText(host.t(onRef[0] ? "开" : "关"));
        UiStyle.styleCompactPill(tog, onRef[0], true, th.dark, th.fg, th.accent, dm);
        tog.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                final boolean next = !onRef[0];
                onRef[0] = next;
                host.nativeCheatDbSetEnabled(idx, next, currentCfgPath());
                enabledRef[2] = Math.max(0, enabledRef[2] + (next ? 1 : -1));
                nm.setTextColor(next ? th.accent : th.fg);
                tog.setText(host.t(next ? "开" : "关"));
                UiStyle.styleCompactPill(tog, next, true, th.dark, th.fg, th.accent, dm);
                refreshHead.run();
                if (onlyEnabled && !next && refreshList != null) refreshList.run();
            }
        });
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tlp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
        card.addView(tog, tlp);

        root.addView(card, clp);
    }

    private void showGamePickerDialog(final Runnable onPicked) {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;

        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(root, th.dark, th.bg, dm);

        LinearLayout sRow = new LinearLayout(act);
        sRow.setOrientation(LinearLayout.HORIZONTAL);
        sRow.setGravity(Gravity.CENTER_VERTICAL);
        sRow.setPadding(0, 0, 0, UiStyle.dp(dm, 8f));
        final EditText qEdit = new EditText(act);
        qEdit.setHint(host.t("输入 4 字游戏码或游戏名搜索…"));
        qEdit.setText(gameQuery);
        qEdit.setSingleLine(true);
        qEdit.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        qEdit.setTextColor(th.fg);
        qEdit.setHintTextColor(subFg);
        qEdit.setTextSize(13.5f);
        qEdit.setPadding(UiStyle.dp(dm, 8f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 8f), UiStyle.dp(dm, 6f));
        UiStyle.styleCard(qEdit, th.dark, th.accent, dm);
        sRow.addView(qEdit, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button sBtn = new Button(act);
        sBtn.setText(host.t("搜索"));
        UiStyle.styleCompactPill(sBtn, true, true, th.dark, th.fg, th.accent, dm);
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        slp.setMargins(UiStyle.dp(dm, 6f), 0, 0, 0);
        sRow.addView(sBtn, slp);
        root.addView(sRow);

        final LinearLayout gameListBox = new LinearLayout(act);
        gameListBox.setOrientation(LinearLayout.VERTICAL);
        root.addView(gameListBox);

        ScrollView sv = new ScrollView(act);
        sv.addView(root);
        AlertDialog.Builder b = UiStyle.themedDialog(act, th.dark);
        b.setTitle(host.t("选择数据库游戏"));
        b.setView(sv);
        b.setPositiveButton(host.t("返回"), null);
        final AlertDialog pickDlg = b.create();

        final Runnable refreshGames = new Runnable() {
            @Override public void run() {
                gameListBox.removeAllViews();
                String[] games = null;
                try { games = host.nativeCheatDbSearchGames(gameQuery, 40); } catch (Throwable ignored) { }
                if (games == null || games.length == 0) {
                    TextView none = new TextView(act);
                    none.setText(host.t("未找到匹配的游戏条目，请尝试缩短关键词或输入 4 字游戏码。"));
                    none.setTextColor(subFg);
                    none.setTextSize(12.5f);
                    gameListBox.addView(none);
                } else {
                    for (int i = 0; i < games.length; i++) {
                        String[] parts = games[i].split("\\|", -1);
                        if (parts.length < 3) continue;
                        final int gIdx = parseIntSafe(parts[0], -1);
                        if (gIdx < 0) continue;
                        final String gCode = parts[1];
                        final String gTitle = parts[2];
                        Button gb = new Button(act);
                        gb.setText("[" + gCode + "] " + gTitle);
                        UiStyle.styleDrawerRow(gb, th.dark, th.fg, th.accent, false, dm);
                        gb.setOnClickListener(new View.OnClickListener() {
                            @Override public void onClick(View v) {
                                itemFilter = "";
                                host.nativeCheatDbSelectGame(gIdx, currentCfgPath());
                                host.toast(host.t("已切换游戏：") + "[" + gCode + "] " + gTitle);
                                try { pickDlg.dismiss(); } catch (Throwable ignored) { }
                                if (onPicked != null) onPicked.run();
                            }
                        });
                        gameListBox.addView(gb);
                    }
                }
            }
        };
        sBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                gameQuery = qEdit.getText().toString().trim();
                refreshGames.run();
            }
        });
        refreshGames.run();
        pickDlg.show();
    }
}
