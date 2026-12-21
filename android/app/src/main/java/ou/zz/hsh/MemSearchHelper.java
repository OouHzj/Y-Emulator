package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.graphics.Typeface;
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

import java.util.Locale;

// R1842: 跨 16 核游戏内实时内存搜索器与每帧冻结锁面板（8/16/32位、十进制与0x十六进制、未知初值与多轮比较，零块注释）
final class MemSearchHelper {

    interface Host {
        Activity activity();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        String currentCoreName();
        int nativeMemAccessible();
        void nativeMemSearchReset();
        int nativeMemSearchRun(int width, int op, long targetVal);
        String[] nativeMemSearchResults(int maxCount);
        boolean nativeMemPoke(int addr, int width, long val);
        boolean nativeMemFreezeSet(int addr, int width, long val, boolean enabled, String label);
        boolean nativeMemFreezeRemove(int addr);
        String[] nativeMemFreezeList();
    }

    private final Host host;
    private AlertDialog dlg = null;
    private int widthBytes = 2;       // 默认 16 位（最常用金币/血量/经验）
    private String lastInput = "";
    private int lastCount = -1;
    private int activeTab = 0;        // R1889: 0=搜索结果 1=已锁定（原位分段免长滑）

    MemSearchHelper(Host host) {
        this.host = host;
    }

    void onRomSwitched() {
        lastCount = -1;
        lastInput = "";
        activeTab = 0;
        try { if (dlg != null) { dlg.dismiss(); dlg = null; } } catch (Throwable ignored) { }
    }

    private static Long parseUnsignedInput(String raw) {
        if (raw == null) return null;
        String s = raw.trim();
        if (s.length() == 0) return null;
        try {
            if (s.startsWith("0x") || s.startsWith("0X")) {
                if (s.length() <= 2) return null;
                long v = Long.parseLong(s.substring(2), 16);
                return (v >= 0L && v <= 0xFFFFFFFFL) ? Long.valueOf(v) : null;
            }
            long v = Long.parseLong(s, 10);
            return (v >= 0L && v <= 0xFFFFFFFFL) ? Long.valueOf(v) : null;
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static long maskForWidth(long v, int w) {
        if (w == 1) return v & 0xFFL;
        if (w == 2) return v & 0xFFFFL;
        return v & 0xFFFFFFFFL;
    }

    private static int parseHexAddr(String s) {
        try {
            return (int) (Long.parseLong(s.trim(), 16) & 0xFFFFFFFFL);
        } catch (Throwable ignored) {
            return 0;
        }
    }

    private static long parseUnsignedDec(String s) {
        try {
            return Long.parseLong(s.trim(), 10) & 0xFFFFFFFFL;
        } catch (Throwable ignored) {
            return 0L;
        }
    }

    private static int parseIntSafe(String s, int def) {
        try {
            return Integer.parseInt(s.trim());
        } catch (Throwable ignored) {
            return def;
        }
    }

    void showDialog() {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;

        try { if (dlg != null) dlg.dismiss(); } catch (Throwable ignored) { }

        if (host.nativeMemAccessible() == 0) {
            host.toast(host.t("当前未装载游戏或该核心不支持内存搜索"));
            return;
        }

        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(root, th.dark, th.bg, dm);

        String coreRaw = host.currentCoreName();
        final String coreNow = (coreRaw == null || coreRaw.length() == 0) ? "core" : coreRaw;
        final TextView info = new TextView(act);
        info.setTextColor(th.accent);
        info.setTextSize(13f);
        info.setTypeface(Typeface.DEFAULT_BOLD);
        info.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f));
        root.addView(info);

        // 位宽切换行：8 / 16 / 32 位（原位切换、零闪屏）
        LinearLayout wRow = new LinearLayout(act);
        wRow.setOrientation(LinearLayout.HORIZONTAL);
        wRow.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
        final int[] widths = { 1, 2, 4 };
        final Button[] widthBtns = new Button[widths.length];
        for (int i = 0; i < widths.length; i++) {
            final int w = widths[i];
            Button wb = new Button(act);
            wb.setText((w * 8) + host.t(" 位"));
            UiStyle.styleCompactPill(wb, widthBytes == w, true, th.dark, th.fg, th.accent, dm);
            widthBtns[i] = wb;
            LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            lp.setMargins(i > 0 ? UiStyle.dp(dm, 6f) : 0, 0, 0, 0);
            wRow.addView(wb, lp);
        }
        root.addView(wRow);

        // 数值输入框（原位常驻，搜索/筛选绝不丢输入内容与光标）
        final EditText input = new EditText(act);
        input.setHint(host.t("输入目标数值（十进制，或 0x 十六进制）"));
        input.setText(lastInput);
        input.setSingleLine(true);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        input.setTextColor(th.fg);
        input.setHintTextColor(subFg);
        input.setTextSize(14f);
        input.setPadding(UiStyle.dp(dm, 10f), UiStyle.dp(dm, 8f), UiStyle.dp(dm, 10f), UiStyle.dp(dm, 8f));
        UiStyle.styleCard(input, th.dark, th.accent, dm);
        LinearLayout.LayoutParams inLp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        inLp.setMargins(0, 0, 0, UiStyle.dp(dm, 8f));
        root.addView(input, inLp);

        // 搜索主按钮行：精确搜索 / 未知初值 / 重置
        LinearLayout actRow1 = new LinearLayout(act);
        actRow1.setOrientation(LinearLayout.HORIZONTAL);
        actRow1.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
        root.addView(actRow1);

        // 相对筛选按钮行：变大 / 变小 / 未变 / 变化
        LinearLayout actRow2 = new LinearLayout(act);
        actRow2.setOrientation(LinearLayout.HORIZONTAL);
        actRow2.setPadding(0, 0, 0, UiStyle.dp(dm, 8f));
        root.addView(actRow2);

        // R1889: 2 分页 Segmented Tab（搜索结果 / 已锁定），免去长滑动即可直达冻结锁列表
        LinearLayout tabBar = new LinearLayout(act);
        tabBar.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams tblp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tblp.bottomMargin = UiStyle.dp(dm, 8f);
        final Button[] tabBtns = new Button[2];
        for (int i = 0; i < 2; i++) {
            Button tb = new Button(act);
            tabBtns[i] = tb;
            LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (i > 0) tlp.leftMargin = UiStyle.dp(dm, 6f);
            tabBar.addView(tb, tlp);
        }
        root.addView(tabBar, tblp);

        final LinearLayout tabBody = new LinearLayout(act);
        tabBody.setOrientation(LinearLayout.VERTICAL);
        root.addView(tabBody);

        final Runnable[] refreshPanel = new Runnable[1];
        refreshPanel[0] = new Runnable() {
            @Override public void run() {
                String cntText = (lastCount < 0)
                        ? host.t("未开始搜索")
                        : (host.t("当前候选：") + lastCount);
                info.setText(host.t("核心：") + coreNow.toUpperCase(Locale.US)
                        + "  ·  " + (widthBytes * 8) + host.t(" 位")
                        + "  ·  " + cntText);
                for (int i = 0; i < widths.length; i++) {
                    UiStyle.styleCompactPill(widthBtns[i], widthBytes == widths[i], true,
                            th.dark, th.fg, th.accent, dm);
                }

                String[] hits = null;
                try { hits = host.nativeMemSearchResults(30); } catch (Throwable ignored) { }
                String[] freezes = null;
                try { freezes = host.nativeMemFreezeList(); } catch (Throwable ignored) { }
                final int hitCnt = (hits == null) ? 0 : hits.length;
                final int frzCnt = (freezes == null) ? 0 : freezes.length;

                tabBtns[0].setText(host.t("搜索结果") + " (" + hitCnt + ")");
                tabBtns[1].setText(host.t("已锁定") + " (" + frzCnt + ")");
                UiStyle.styleTabPill(tabBtns[0], activeTab == 0, th.dark, th.fg, th.accent, dm);
                UiStyle.styleTabPill(tabBtns[1], activeTab == 1, th.dark, th.fg, th.accent, dm);

                tabBody.removeAllViews();
                if (activeTab == 0) {
                    if (hits == null || hits.length == 0) {
                        TextView empty = new TextView(act);
                        empty.setText(host.t("暂无候选地址：先点「精确搜索」或「未知初值」，切回游戏改变数值后再二次筛选。"));
                        empty.setTextColor(subFg);
                        empty.setTextSize(12.5f);
                        empty.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 8f));
                        tabBody.addView(empty);
                    } else {
                        for (int i = 0; i < hits.length; i++) {
                            addHitCard(tabBody, act, th, dm, subFg, input, hits[i], refreshPanel[0]);
                        }
                    }
                } else {
                    if (freezes == null || freezes.length == 0) {
                        TextView emptyF = new TextView(act);
                        emptyF.setText(host.t("尚未添加冻结地址。点击结果右侧「锁定」即可每帧保持数值不变。"));
                        emptyF.setTextColor(subFg);
                        emptyF.setTextSize(12.5f);
                        emptyF.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 6f));
                        tabBody.addView(emptyF);
                    } else {
                        for (int i = 0; i < freezes.length; i++) {
                            addFreezeCard(tabBody, act, th, dm, subFg, freezes[i], refreshPanel[0]);
                        }
                        Button clearBtn = new Button(act);
                        clearBtn.setText(host.t("清空全部锁定"));
                        UiStyle.styleDrawerRow(clearBtn, th.dark, th.fg, th.accent, false, dm);
                        clearBtn.setOnClickListener(new View.OnClickListener() {
                            @Override public void onClick(View v) {
                                UiStyle.themedDialog(act, th.dark)
                                        .setTitle(host.t("确定清空全部冻结锁"))
                                        .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                                host.t("将解除全部 ") + frzCnt + host.t(" 个每帧写回冻结地址，游戏数值将恢复自由变化。")))
                                        .setPositiveButton(host.t("清空全部锁定"), new DialogInterface.OnClickListener() {
                                            @Override public void onClick(DialogInterface d, int w) {
                                                String[] cur = null;
                                                try { cur = host.nativeMemFreezeList(); } catch (Throwable ignored) { }
                                                if (cur != null) {
                                                    for (int j = 0; j < cur.length; j++) {
                                                        String[] parts = cur[j].split("\\|", -1);
                                                        if (parts.length >= 1) {
                                                            host.nativeMemFreezeRemove(parseHexAddr(parts[0]));
                                                        }
                                                    }
                                                }
                                                host.toast(host.t("已清空全部冻结锁"));
                                                refreshPanel[0].run();
                                            }
                                        })
                                        .setNegativeButton(host.t("取消"), null)
                                        .show();
                            }
                        });
                        tabBody.addView(clearBtn);
                    }
                }
            }
        };

        for (int i = 0; i < widths.length; i++) {
            final int w = widths[i];
            widthBtns[i].setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (widthBytes != w) {
                        widthBytes = w;
                        host.nativeMemSearchReset();
                        lastCount = -1;
                        refreshPanel[0].run();
                    }
                }
            });
        }

        for (int i = 0; i < 2; i++) {
            final int tabIdx = i;
            tabBtns[i].setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (activeTab != tabIdx) {
                        activeTab = tabIdx;
                        refreshPanel[0].run();
                    }
                }
            });
        }

        addActionPill(actRow1, act, th, dm, host.t("精确搜索"), true, 0, new View.OnClickListener() {
            @Override public void onClick(View v) {
                lastInput = input.getText().toString().trim();
                Long parsed = parseUnsignedInput(lastInput);
                if (parsed == null) {
                    host.toast(host.t("请输入有效的非负整数或 0x 十六进制数"));
                    return;
                }
                int n = host.nativeMemSearchRun(widthBytes, 0, maskForWidth(parsed.longValue(), widthBytes));
                if (n < 0) {
                    host.toast(host.t("当前核心暂不支持内存搜索"));
                    return;
                }
                lastCount = n;
                activeTab = 0;
                host.toast(host.t("找到候选地址：") + n);
                refreshPanel[0].run();
            }
        });
        addActionPill(actRow1, act, th, dm, host.t("未知初值"), false, UiStyle.dp(dm, 6f), new View.OnClickListener() {
            @Override public void onClick(View v) {
                lastInput = input.getText().toString().trim();
                int n = host.nativeMemSearchRun(widthBytes, -1, 0L);
                if (n < 0) {
                    host.toast(host.t("当前核心暂不支持内存搜索"));
                    return;
                }
                lastCount = n;
                activeTab = 0;
                host.toast(host.t("已拍摄内存基线快照，返回游戏变化后再筛选"));
                refreshPanel[0].run();
            }
        });
        addActionPill(actRow1, act, th, dm, host.t("重置"), false, UiStyle.dp(dm, 6f), new View.OnClickListener() {
            @Override public void onClick(View v) {
                lastInput = input.getText().toString().trim();
                host.nativeMemSearchReset();
                lastCount = -1;
                activeTab = 0;
                host.toast(host.t("已重置搜索状态"));
                refreshPanel[0].run();
            }
        });

        final String[] cmpLabels = { host.t("变大 >"), host.t("变小 <"), host.t("未变 ="), host.t("变化 ≠") };
        final int[] cmpOps = { 1, 2, 3, 4 };
        for (int i = 0; i < cmpOps.length; i++) {
            final int op = cmpOps[i];
            addActionPill(actRow2, act, th, dm, cmpLabels[i], false, i > 0 ? UiStyle.dp(dm, 5f) : 0,
                    new View.OnClickListener() {
                @Override public void onClick(View v) {
                    lastInput = input.getText().toString().trim();
                    int n = host.nativeMemSearchRun(widthBytes, op, 0L);
                    if (n < 0) {
                        host.toast(host.t("当前核心暂不支持内存搜索"));
                        return;
                    }
                    lastCount = n;
                    activeTab = 0;
                    host.toast(host.t("筛选后剩余候选：") + n);
                    refreshPanel[0].run();
                }
            });
        }

        refreshPanel[0].run();

        ScrollView sv = new ScrollView(act);
        sv.addView(root);

        AlertDialog.Builder b = UiStyle.themedDialog(act, th.dark);
        b.setTitle(host.t("实时内存搜索器"));
        b.setView(sv);
        b.setPositiveButton(host.t("关闭"), null);
        dlg = b.create();
        dlg.show();
    }

    private void addActionPill(LinearLayout row, Activity act, ThemePaletteHelper.Colors th,
                               DisplayMetrics dm, String label, boolean primary,
                               int leftMarginPx, View.OnClickListener l) {
        Button b = new Button(act);
        b.setText(label);
        UiStyle.styleCompactPill(b, primary, true, th.dark, th.fg, th.accent, dm);
        b.setOnClickListener(l);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        lp.setMargins(leftMarginPx, 0, 0, 0);
        row.addView(b, lp);
    }

    private void addHitCard(LinearLayout root, final Activity act, final ThemePaletteHelper.Colors th,
                            final DisplayMetrics dm, int subFg, final EditText inputBox, String row,
                            final Runnable onChanged) {
        if (row == null) return;
        String[] parts = row.split("\\|", -1);
        if (parts.length < 4) return;
        final String addrHex = parts[0];
        final int addr = parseHexAddr(addrHex);
        final long curVal = parseUnsignedDec(parts[1]);
        final long prevVal = parseUnsignedDec(parts[2]);
        final int w = parseIntSafe(parts[3], widthBytes);

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        UiStyle.styleCard(card, th.dark, th.accent, dm);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        clp.setMargins(0, UiStyle.dp(dm, 3f), 0, UiStyle.dp(dm, 3f));

        LinearLayout infoCol = new LinearLayout(act);
        infoCol.setOrientation(LinearLayout.VERTICAL);
        TextView addrTv = new TextView(act);
        addrTv.setText("0x" + addrHex + "  (" + (w * 8) + "b)");
        addrTv.setTextColor(th.fg);
        addrTv.setTextSize(13f);
        addrTv.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        infoCol.addView(addrTv);

        TextView valTv = new TextView(act);
        valTv.setText(host.t("现值 ") + curVal + " (0x" + Long.toHexString(curVal).toUpperCase(Locale.US)
                + ")  ·  " + host.t("旧值 ") + prevVal);
        valTv.setTextColor(subFg);
        valTv.setTextSize(11.5f);
        infoCol.addView(valTv);
        card.addView(infoCol, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button pokeBtn = new Button(act);
        pokeBtn.setText(host.t("修改"));
        UiStyle.styleCompactPill(pokeBtn, false, true, th.dark, th.fg, th.accent, dm);
        pokeBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                lastInput = inputBox.getText().toString().trim();
                promptWriteOrFreeze(act, addr, addrHex, w, curVal, false, onChanged);
            }
        });
        card.addView(pokeBtn);

        Button lockBtn = new Button(act);
        lockBtn.setText(host.t("锁定"));
        UiStyle.styleCompactPill(lockBtn, true, true, th.dark, th.fg, th.accent, dm);
        lockBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                lastInput = inputBox.getText().toString().trim();
                promptWriteOrFreeze(act, addr, addrHex, w, curVal, true, onChanged);
            }
        });
        LinearLayout.LayoutParams llp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        llp.setMargins(UiStyle.dp(dm, 4f), 0, 0, 0);
        card.addView(lockBtn, llp);

        root.addView(card, clp);
    }

    private void addFreezeCard(LinearLayout root, Activity act, final ThemePaletteHelper.Colors th,
                               final DisplayMetrics dm, final int subFg, String row,
                               final Runnable onChanged) {
        if (row == null) return;
        String[] parts = row.split("\\|", -1);
        if (parts.length < 4) return;
        final String addrHex = parts[0];
        final int addr = parseHexAddr(addrHex);
        final int w = parseIntSafe(parts[1], 2);
        final long val = parseUnsignedDec(parts[2]);
        final boolean[] onRef = { "1".equals(parts[3]) };
        final String label = (parts.length >= 5) ? parts[4] : "";

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        UiStyle.styleCard(card, th.dark, th.accent, dm);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        clp.setMargins(0, UiStyle.dp(dm, 3f), 0, UiStyle.dp(dm, 3f));

        LinearLayout infoCol = new LinearLayout(act);
        infoCol.setOrientation(LinearLayout.VERTICAL);
        final TextView topTv = new TextView(act);
        String title = "0x" + addrHex + " = " + val + " (" + (w * 8) + "b)";
        topTv.setText(title);
        topTv.setTextColor(onRef[0] ? th.accent : subFg);
        topTv.setTextSize(13f);
        topTv.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        infoCol.addView(topTv);

        if (label.length() > 0) {
            TextView lblTv = new TextView(act);
            lblTv.setText(label);
            lblTv.setTextColor(subFg);
            lblTv.setTextSize(11.5f);
            infoCol.addView(lblTv);
        }
        card.addView(infoCol, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        final Button togBtn = new Button(act);
        togBtn.setText(host.t(onRef[0] ? "已锁" : "暂停"));
        UiStyle.styleCompactPill(togBtn, onRef[0], true, th.dark, th.fg, th.accent, dm);
        togBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                final boolean next = !onRef[0];
                onRef[0] = next;
                host.nativeMemFreezeSet(addr, w, val, next, label);
                topTv.setTextColor(next ? th.accent : subFg);
                togBtn.setText(host.t(next ? "已锁" : "暂停"));
                UiStyle.styleCompactPill(togBtn, next, true, th.dark, th.fg, th.accent, dm);
            }
        });
        card.addView(togBtn);

        Button delBtn = new Button(act);
        delBtn.setText(host.t("删除"));
        UiStyle.styleCompactPill(delBtn, false, true, th.dark, th.fg, th.accent, dm);
        delBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                host.nativeMemFreezeRemove(addr);
                host.toast(host.t("已解除锁定：") + "0x" + addrHex);
                if (onChanged != null) onChanged.run();
            }
        });
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        dlp.setMargins(UiStyle.dp(dm, 4f), 0, 0, 0);
        card.addView(delBtn, dlp);

        root.addView(card, clp);
    }

    private void promptWriteOrFreeze(Activity act, final int addr, final String addrHex,
                                     final int w, long curVal, final boolean doFreeze,
                                     final Runnable onDone) {
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;

        LinearLayout wrap = new LinearLayout(act);
        wrap.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(wrap, th.dark, th.bg, dm);

        final EditText et = new EditText(act);
        et.setSingleLine(true);
        et.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        et.setText(String.valueOf(curVal));
        et.setSelection(et.getText().length());
        et.setTextColor(th.fg);
        et.setHintTextColor(subFg);
        et.setTextSize(14f);
        et.setPadding(UiStyle.dp(dm, 10f), UiStyle.dp(dm, 8f), UiStyle.dp(dm, 10f), UiStyle.dp(dm, 8f));
        UiStyle.styleCard(et, th.dark, th.accent, dm);
        wrap.addView(et);

        AlertDialog.Builder b = UiStyle.themedDialog(act, th.dark);
        b.setTitle((doFreeze ? host.t("锁定地址 ") : host.t("修改地址 ")) + "0x" + addrHex + " (" + (w * 8) + "b)");
        b.setView(wrap);
        b.setPositiveButton(host.t(doFreeze ? "确认锁定" : "立即写入"), new DialogInterface.OnClickListener() {
            @Override public void onClick(DialogInterface d, int which) {
                Long parsed = parseUnsignedInput(et.getText().toString());
                if (parsed == null) {
                    host.toast(host.t("请输入有效的非负整数或 0x 十六进制数"));
                    return;
                }
                long mv = maskForWidth(parsed.longValue(), w);
                if (doFreeze) {
                    boolean ok = host.nativeMemFreezeSet(addr, w, mv, true, "0x" + addrHex);
                    host.toast(ok ? (host.t("已锁定 0x") + addrHex + " = " + mv)
                                  : host.t("冻结表已满或写入失败"));
                } else {
                    boolean ok = host.nativeMemPoke(addr, w, mv);
                    host.toast(ok ? (host.t("已写入 0x") + addrHex + " = " + mv)
                                  : host.t("写入失败"));
                }
                if (onDone != null) onDone.run();
            }
        });
        b.setNegativeButton(host.t("取消"), null);
        b.show();
    }
}
