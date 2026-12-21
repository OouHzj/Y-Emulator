package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.File;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

// R1823: 从遗留 YActivity.java 抽离的高频核心卡片弹窗（游戏库 / 10 槽缩略图存档 / 选卡带 / 扫描结果 / 按键映射，零块注释）
final class LibrarySlotsUi {
    private LibrarySlotsUi() {}

    interface Translator {
        String tr(String cn);
    }

    interface LibraryActions {
        void onStartRom(String path, String display);
        void onRemove(String path, String display);
        void onReopen();
        String formatTime(String ms);
    }

    interface SlotActions {
        File slotFile(int idx);
        File slotThumb(int idx);
        String slotLabel(int idx);
        boolean hasUndo();
        String undoSummary();
        void onUndo(AlertDialog dlg);
        File autoFile();
        File autoThumb();
        String autoLabel();
        void onSaveAuto(AlertDialog dlg);
        void onLoadAuto(AlertDialog dlg);
        void onSave(int idx, AlertDialog dlg);
        void onLoad(int idx, AlertDialog dlg);
        boolean onDelete(int idx);
    }

    interface ChooserActions {
        void onPickFile();
        void onSafFolderScan();
        void onLegacyScan();
    }

    interface ScanActions {
        void onPickFile();
        void onStartRom(String path, String name);
    }

    interface KeymapActions {
        String bindLabel(int idx);
        void onPickBind(int idx);
    }

    static AlertDialog showLibrary(final Activity act, final SharedPreferences prefs,
            final boolean dark, final int bg, final int fg, final int accent,
            final List<String[]> all, final String curCore, final int libMax,
            final Translator tr, final LibraryActions actions) {
        final boolean[] onlyCurRef = { prefs.getBoolean("lib.onlyCur", false) };
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        final AlertDialog[] holder = new AlertDialog[1];

        final LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        final TextView head = new TextView(act);
        head.setTextSize(13f);
        head.setTextColor(subFg);
        head.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f));
        box.addView(head);

        // R1882: 告别老旧原生复选框，升级 UiStyle.SwitchTile 原位过滤（零弹窗销毁重建零闪烁，全双语）
        final String coreDisp = (curCore == null || curCore.length() == 0)
                ? tr.tr("未装载") : curCore.toUpperCase(Locale.US);
        final String onSub = tr.tr("仅显示 ") + coreDisp;
        final String offSub = tr.tr("显示全部机种");
        final UiStyle.SwitchTile filtTile = UiStyle.makeSwitchTile(
                act, tr.tr("只看当前核"), onSub, offSub, onlyCurRef[0], dark, fg, accent, dm);
        LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        flp.bottomMargin = UiStyle.dp(dm, 4f);
        box.addView(filtTile.root, flp);

        final List<View> cardViews = new ArrayList<View>();
        final List<String> cardCores = new ArrayList<String>();

        for (String[] f : all) {
            final String p = f[0];
            final String coreId = f[1];
            final String disp = f[2];
            LinearLayout card = new LinearLayout(act);
            card.setOrientation(LinearLayout.HORIZONTAL);
            card.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(card, dark, accent, dm);

            TextView badge = UiStyle.makeCoreBadge(act, coreId, dm);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            blp.rightMargin = UiStyle.dp(dm, 10f);
            card.addView(badge, blp);

            LinearLayout meta = new LinearLayout(act);
            meta.setOrientation(LinearLayout.VERTICAL);
            TextView titleTv = new TextView(act);
            titleTv.setText(disp);
            titleTv.setTextColor(fg);
            titleTv.setTextSize(14.5f);
            titleTv.setTypeface(Typeface.DEFAULT_BOLD);
            titleTv.setSingleLine(true);
            titleTv.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            meta.addView(titleTv);

            TextView timeTv = new TextView(act);
            timeTv.setText(actions.formatTime(f[3]));
            timeTv.setTextColor(subFg);
            timeTv.setTextSize(11.5f);
            meta.addView(timeTv);
            card.addView(meta, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            card.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (holder[0] != null) holder[0].dismiss();
                    actions.onStartRom(p, disp);
                }
            });
            card.setOnLongClickListener(new View.OnLongClickListener() {
                @Override public boolean onLongClick(View v) {
                    if (holder[0] != null) holder[0].dismiss();
                    actions.onRemove(p, disp);
                    return true;
                }
            });
            cardViews.add(card);
            cardCores.add(coreId);
            box.addView(card);
        }

        final Runnable applyFilter = new Runnable() {
            @Override public void run() {
                final boolean only = onlyCurRef[0];
                int shown = 0;
                for (int i = 0; i < cardViews.size(); i++) {
                    final boolean vis = !only || curCore == null || curCore.length() == 0
                            || curCore.equals(cardCores.get(i));
                    cardViews.get(i).setVisibility(vis ? View.VISIBLE : View.GONE);
                    if (vis) shown++;
                }
                head.setText(shown == 0
                        ? tr.tr("库是空的。用「换游戏」选一个 ROM（支持 .zip 直读），装载后自动记入。")
                        : tr.tr("点击卡片直接游玩，长按移除（共 ") + shown + tr.tr(" 项，上限 ") + libMax + "）");
                UiStyle.updateSwitchTile(filtTile, only, onSub, offSub, dark, fg, accent, dm);
            }
        };
        applyFilter.run();

        filtTile.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                onlyCurRef[0] = !onlyCurRef[0];
                prefs.edit().putBoolean("lib.onlyCur", onlyCurRef[0]).apply();
                applyFilter.run();
            }
        });

        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(box);
        holder[0] = UiStyle.themedDialog(act, dark)
                .setTitle(tr.tr("游戏库"))
                .setView(sv)
                .setNegativeButton(tr.tr("关闭"), null)
                .create();
        holder[0].show();
        return holder[0];
    }

    static AlertDialog showSlots(final Activity act, final SharedPreferences prefs,
            final boolean dark, final int bg, final int fg, final int accent,
            final int slotCount, final Translator tr, final SlotActions actions) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        final AlertDialog[] holder = new AlertDialog[1];
        final boolean[] onlyUsedRef = { prefs != null && prefs.getBoolean("slots.onlyUsed", false) };

        final LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        final TextView head = new TextView(act);
        head.setTextSize(13f);
        head.setTextColor(subFg);
        head.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f));
        box.addView(head);

        // R1884: 顶部原位「只看已存槽位」开关，告别 10 槽空列表一直滑（零重建零跳顶）
        final String filtOnSub = tr.tr("仅显示已保存槽位，快速找档");
        final String filtOffSub = tr.tr("显示全部 ") + slotCount + tr.tr(" 个槽位");
        final UiStyle.SwitchTile usedFilterTile = UiStyle.makeSwitchTile(
                act, tr.tr("只看已存槽位"), filtOnSub, filtOffSub,
                onlyUsedRef[0], dark, fg, accent, dm);
        LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        flp.bottomMargin = UiStyle.dp(dm, 6f);
        box.addView(usedFilterTile.root, flp);

        final boolean[] slotHas = new boolean[slotCount];

        // R1899: 顶部「一键存入空槽」主按钮，自动寻找首个空槽一键快存，免翻 10 槽找空位
        Button quickEmptyBtn = new Button(act);
        quickEmptyBtn.setText(tr.tr("一键存入空槽"));
        UiStyle.styleDrawerRow(quickEmptyBtn, dark, fg, accent, true, dm);
        quickEmptyBtn.setGravity(Gravity.CENTER);
        quickEmptyBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                for (int k = 0; k < slotCount; k++) {
                    if (!slotHas[k]) {
                        actions.onSave(k, holder[0]);
                        return;
                    }
                }
                Toast.makeText(act, tr.tr("全部槽位已满，请先清空或覆盖已有槽位"), Toast.LENGTH_SHORT).show();
            }
        });
        LinearLayout.LayoutParams qlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        qlp.bottomMargin = UiStyle.dp(dm, 8f);
        box.addView(quickEmptyBtn, qlp);

        final TextView emptyTip = new TextView(act);
        emptyTip.setText(tr.tr("当前没有已存手动槽位，关闭上方「只看已存槽位」即可挑空槽保存。"));
        emptyTip.setTextColor(subFg);
        emptyTip.setTextSize(12.5f);
        emptyTip.setPadding(UiStyle.dp(dm, 6f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 10f));
        emptyTip.setVisibility(View.GONE);
        box.addView(emptyTip);

        final int twPx = UiStyle.dp(dm, 72f);
        final int thPx = UiStyle.dp(dm, 54f);

        // R1838: 防误触读档撤销横幅（仅在存在读档前快照时显示）
        if (actions.hasUndo()) {
            LinearLayout uRow = new LinearLayout(act);
            uRow.setOrientation(LinearLayout.HORIZONTAL);
            uRow.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(uRow, dark, accent, dm);

            LinearLayout uInfo = new LinearLayout(act);
            uInfo.setOrientation(LinearLayout.VERTICAL);
            TextView uTitle = new TextView(act);
            uTitle.setText(tr.tr("防误触：撤销上次读档"));
            uTitle.setTextColor(accent);
            uTitle.setTextSize(13.5f);
            uTitle.setTypeface(Typeface.DEFAULT_BOLD);
            uInfo.addView(uTitle);

            TextView uSub = new TextView(act);
            uSub.setText(actions.undoSummary());
            uSub.setTextColor(subFg);
            uSub.setTextSize(11.5f);
            uInfo.addView(uSub);
            uRow.addView(uInfo, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            Button undoB = new Button(act);
            undoB.setText(tr.tr("撤销"));
            UiStyle.styleCompactPill(undoB, true, true, dark, fg, accent, dm);
            undoB.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { actions.onUndo(holder[0]); }
            });
            uRow.addView(undoB);
            box.addView(uRow);
        }

        // R1838: 切后台专用自动存档槽（独立于 10 个手动槽，永不覆盖玩家手动进度）
        {
            final File af = actions.autoFile();
            final boolean hasAuto = af != null && af.exists() && af.length() > 0;
            LinearLayout aRow = new LinearLayout(act);
            aRow.setOrientation(LinearLayout.HORIZONTAL);
            aRow.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(aRow, dark, accent, dm);

            ImageView aThumb = new ImageView(act);
            aThumb.setScaleType(ImageView.ScaleType.CENTER_CROP);
            aThumb.setBackground(UiStyle.rounded(dark ? 0x33000000 : 0x18000000,
                    dark ? 0x30FFFFFF : 0x220F172A, 8f, 0.8f, dm));
            File atf = actions.autoThumb();
            if (hasAuto && atf != null && atf.exists() && atf.length() > 0) {
                try {
                    Bitmap bm = BitmapFactory.decodeFile(atf.getAbsolutePath());
                    if (bm != null) aThumb.setImageBitmap(bm);
                } catch (Throwable ignored) { }
            }
            LinearLayout.LayoutParams atlp = new LinearLayout.LayoutParams(twPx, thPx);
            atlp.rightMargin = UiStyle.dp(dm, 10f);
            aRow.addView(aThumb, atlp);

            LinearLayout aInfo = new LinearLayout(act);
            aInfo.setOrientation(LinearLayout.VERTICAL);
            TextView aLbl = new TextView(act);
            aLbl.setText(tr.tr("自动存档槽"));
            aLbl.setTextColor(accent);
            aLbl.setTextSize(14f);
            aLbl.setTypeface(Typeface.DEFAULT_BOLD);
            aInfo.addView(aLbl);

            TextView aMeta = new TextView(act);
            aMeta.setText(actions.autoLabel());
            aMeta.setTextColor(subFg);
            aMeta.setTextSize(11.5f);
            aInfo.addView(aMeta);
            aRow.addView(aInfo, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            Button aSave = new Button(act);
            aSave.setText(tr.tr("存"));
            UiStyle.styleCompactPill(aSave, true, true, dark, fg, accent, dm);
            aSave.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { actions.onSaveAuto(holder[0]); }
            });
            LinearLayout.LayoutParams aslp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            aslp.rightMargin = UiStyle.dp(dm, 6f);
            aRow.addView(aSave, aslp);

            Button aLoad = new Button(act);
            aLoad.setText(tr.tr("读"));
            UiStyle.styleCompactPill(aLoad, false, hasAuto, dark, fg, accent, dm);
            aLoad.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { actions.onLoadAuto(holder[0]); }
            });
            aRow.addView(aLoad);
            box.addView(aRow);
        }

        final LinearLayout[] rowViews = new LinearLayout[slotCount];
        final ImageView[] thumbViews = new ImageView[slotCount];
        final TextView[] metaViews = new TextView[slotCount];
        final Button[] loadBtns = new Button[slotCount];
        final Button[] delBtns = new Button[slotCount];

        final Runnable refreshFilterAndHeader = new Runnable() {
            @Override public void run() {
                final boolean onlyUsed = onlyUsedRef[0];
                int usedCount = 0;
                for (int i = 0; i < slotCount; i++) {
                    if (slotHas[i]) usedCount++;
                    final boolean vis = !onlyUsed || slotHas[i];
                    if (rowViews[i] != null) rowViews[i].setVisibility(vis ? View.VISIBLE : View.GONE);
                }
                head.setText(tr.tr("已存 ") + usedCount + " / " + slotCount
                        + tr.tr(" 槽 · 存 / 读 / 删（长按卡片快存）"));
                emptyTip.setVisibility((onlyUsed && usedCount == 0) ? View.VISIBLE : View.GONE);
                UiStyle.updateSwitchTile(usedFilterTile, onlyUsed, filtOnSub, filtOffSub,
                        dark, fg, accent, dm);
            }
        };

        for (int i = 0; i < slotCount; i++) {
            final int idx = i;
            final File sf = actions.slotFile(i);
            final boolean hasSave = sf.exists() && sf.length() > 0;
            slotHas[i] = hasSave;

            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            row.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(row, dark, accent, dm);
            rowViews[i] = row;

            ImageView thumbView = new ImageView(act);
            thumbView.setScaleType(ImageView.ScaleType.CENTER_CROP);
            thumbView.setBackground(UiStyle.rounded(dark ? 0x33000000 : 0x18000000,
                    dark ? 0x30FFFFFF : 0x220F172A, 8f, 0.8f, dm));
            File tf = actions.slotThumb(i);
            if (hasSave && tf.exists() && tf.length() > 0) {
                try {
                    Bitmap bm = BitmapFactory.decodeFile(tf.getAbsolutePath());
                    if (bm != null) thumbView.setImageBitmap(bm);
                } catch (Throwable ignored) { }
            }
            thumbViews[i] = thumbView;
            LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(twPx, thPx);
            tlp.rightMargin = UiStyle.dp(dm, 10f);
            row.addView(thumbView, tlp);

            LinearLayout info = new LinearLayout(act);
            info.setOrientation(LinearLayout.VERTICAL);
            TextView lbl = new TextView(act);
            lbl.setText(tr.tr("槽 ") + (i + 1));
            lbl.setTextColor(fg);
            lbl.setTextSize(14.5f);
            lbl.setTypeface(Typeface.DEFAULT_BOLD);
            info.addView(lbl);

            TextView meta = new TextView(act);
            meta.setText(actions.slotLabel(i));
            meta.setTextColor(subFg);
            meta.setTextSize(11.5f);
            metaViews[i] = meta;
            info.addView(meta);
            row.addView(info, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            Button saveB = new Button(act);
            saveB.setText(tr.tr("存"));
            UiStyle.styleCompactPill(saveB, true, true, dark, fg, accent, dm);
            saveB.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (!slotHas[idx]) {
                        actions.onSave(idx, holder[0]);
                        return;
                    }
                    // R1899: 已有存档的槽位防误覆盖现代暗色二次确认
                    UiStyle.themedDialog(act, dark)
                            .setTitle(tr.tr("覆盖槽 ") + (idx + 1))
                            .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                                    tr.tr("槽 ") + (idx + 1) + tr.tr(" 已有存档（") + actions.slotLabel(idx)
                                            + tr.tr("），确定覆盖原有进度吗？")))
                            .setPositiveButton(tr.tr("确认覆盖"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    actions.onSave(idx, holder[0]);
                                }
                            })
                            .setNegativeButton(tr.tr("取消"), null)
                            .show();
                }
            });
            LinearLayout.LayoutParams sblp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            sblp.rightMargin = UiStyle.dp(dm, 5f);
            row.addView(saveB, sblp);

            Button loadB = new Button(act);
            loadB.setText(tr.tr("读"));
            UiStyle.styleCompactPill(loadB, false, hasSave, dark, fg, accent, dm);
            loadB.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { actions.onLoad(idx, holder[0]); }
            });
            loadBtns[i] = loadB;
            LinearLayout.LayoutParams lblp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            lblp.rightMargin = UiStyle.dp(dm, 5f);
            row.addView(loadB, lblp);

            // R1884: 安全单槽清空按钮（带 themedDialog 二次确认并原位刷新卡片，零弹窗重建零跳顶）
            Button delB = new Button(act);
            delB.setText(tr.tr("删"));
            UiStyle.styleCompactPill(delB, false, hasSave, dark, fg, accent, dm);
            delB.setVisibility(hasSave ? View.VISIBLE : View.GONE);
            delB.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (!slotHas[idx]) return;
                    UiStyle.themedDialog(act, dark)
                            .setTitle(tr.tr("清空槽 ") + (idx + 1))
                            .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                                    tr.tr("确定清空槽 ") + (idx + 1) + tr.tr(" 的存档与缩略图吗？此操作无法恢复。")))
                            .setPositiveButton(tr.tr("确定清空"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    if (actions.onDelete(idx)) {
                                        slotHas[idx] = false;
                                        thumbViews[idx].setImageDrawable(null);
                                        metaViews[idx].setText(actions.slotLabel(idx));
                                        UiStyle.styleCompactPill(loadBtns[idx], false, false, dark, fg, accent, dm);
                                        delBtns[idx].setVisibility(View.GONE);
                                        refreshFilterAndHeader.run();
                                    }
                                }
                            })
                            .setNegativeButton(tr.tr("取消"), null)
                            .show();
                }
            });
            delBtns[i] = delB;
            row.addView(delB);

            row.setOnLongClickListener(new View.OnLongClickListener() {
                @Override public boolean onLongClick(View v) {
                    actions.onSave(idx, holder[0]);
                    return true;
                }
            });
            box.addView(row);
        }

        usedFilterTile.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                onlyUsedRef[0] = !onlyUsedRef[0];
                if (prefs != null) prefs.edit().putBoolean("slots.onlyUsed", onlyUsedRef[0]).apply();
                refreshFilterAndHeader.run();
            }
        });
        refreshFilterAndHeader.run();

        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(box);
        holder[0] = UiStyle.themedDialog(act, dark)
                .setTitle(tr.tr("存档槽"))
                .setView(sv)
                .setNegativeButton(tr.tr("关闭"), null)
                .create();
        holder[0].show();
        return holder[0];
    }

    static ScrollView buildKeymapContent(final Activity act, final boolean dark,
            final int bg, final int fg, final int accent, final String[] bindNames,
            final Translator tr, final KeymapActions actions) {
        return buildKeymapContent(act, dark, bg, fg, accent, bindNames, tr, actions, null, null);
    }

    static ScrollView buildKeymapContent(final Activity act, final boolean dark,
            final int bg, final int fg, final int accent, final String[] bindNames,
            final Translator tr, final KeymapActions actions,
            final View headerView, final TextView[] outValueViews) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        final LinearLayout box = DialogsHelper.makeSurface(act, dark, bg);

        if (headerView != null) {
            box.addView(headerView);
        }

        TextView head = new TextView(act);
        head.setText(tr.tr("点击任意键位即可重新绑定，支持 2 档预设一键切换"));
        head.setTextSize(12.5f);
        head.setTextColor(subFg);
        head.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        box.addView(head);

        final int gap = UiStyle.dp(dm, 8f);
        for (int i = 0; i < bindNames.length; i += 2) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            rlp.bottomMargin = UiStyle.dp(dm, 2f);
            for (int col = 0; col < 2; col++) {
                final int idx = i + col;
                LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                        0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (col == 0) clp.rightMargin = gap / 2;
                else clp.leftMargin = gap / 2;
                if (idx >= bindNames.length) {
                    row.addView(new View(act), clp);
                    continue;
                }
                LinearLayout card = new LinearLayout(act);
                card.setOrientation(LinearLayout.VERTICAL);
                UiStyle.styleCard(card, dark, accent, dm);
                final int cpx = UiStyle.dp(dm, 10f), cpy = UiStyle.dp(dm, 8f);
                card.setPadding(cpx, cpy, cpx, cpy);

                TextView nameTv = new TextView(act);
                nameTv.setText(tr.tr(bindNames[idx]));
                nameTv.setTextColor(fg);
                nameTv.setTextSize(13.5f);
                nameTv.setTypeface(Typeface.DEFAULT_BOLD);
                nameTv.setSingleLine(true);
                card.addView(nameTv);

                TextView valTv = new TextView(act);
                valTv.setText(actions.bindLabel(idx));
                valTv.setTextColor(dark ? 0xFFF8FAFC : 0xFF0F172A);
                valTv.setTextSize(11.5f);
                valTv.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
                valTv.setSingleLine(true);
                valTv.setEllipsize(TextUtils.TruncateAt.MIDDLE);
                valTv.setBackground(UiStyle.rounded(dark ? 0x3338BDF8 : 0x1E2563EB,
                        (accent & 0x00FFFFFF) | 0x88000000, 7f, 0.9f, dm));
                final int vpx = UiStyle.dp(dm, 7f), vpy = UiStyle.dp(dm, 3f);
                valTv.setPadding(vpx, vpy, vpx, vpy);
                LinearLayout.LayoutParams vlp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                vlp.topMargin = UiStyle.dp(dm, 5f);
                card.addView(valTv, vlp);

                if (outValueViews != null && idx < outValueViews.length) {
                    outValueViews[idx] = valTv;
                }
                card.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) { actions.onPickBind(idx); }
                });
                row.addView(card, clp);
            }
            box.addView(row, rlp);
        }
        return DialogsHelper.wrapScroll(act, bg, box);
    }

    static void showChooserDialog(final Activity act, final boolean dark,
            final int bg, final int fg, final int accent, final String extText,
            final Translator tr, final ChooserActions actions) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        LinearLayout box = DialogsHelper.makeSurface(act, dark, bg);

        TextView intro = new TextView(act);
        intro.setText(tr.tr("支持 18+ 复古机种与 .zip 压缩包直读"));
        intro.setTextColor(subFg);
        intro.setTextSize(12.5f);
        intro.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f));
        box.addView(intro);

        final AlertDialog[] holder = new AlertDialog[1];
        box.addView(DialogsHelper.makeActionCard(act, dark, fg, accent, "zip", null,
                tr.tr("选择文件导入（推荐）"), tr.tr("通过系统文件选择器直接挑一个 ROM 或 .zip 立即开玩"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        actions.onPickFile();
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, dark, fg, accent, "gba", "DIR",
                tr.tr("扫描 ROM 文件夹（免全盘权限 · 推荐）"),
                tr.tr("通过 Android 系统文件夹授权一次记住 ROM 目录，随时扫出全部卡带与 .zip"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        actions.onSafFolderScan();
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, dark, fg, accent, "nds", "SCAN",
                tr.tr("扫描本机卡带"), tr.tr("自动检索本机存储中的 ROM（Android 10 及以下直扫 / 旧路径兼容）"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        actions.onLegacyScan();
                    }
                }));

        TextView extsTv = new TextView(act);
        extsTv.setText(tr.tr("支持格式：") + extText);
        extsTv.setTextColor(subFg);
        extsTv.setTextSize(11f);
        extsTv.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 10f), UiStyle.dp(dm, 2f), 0);
        box.addView(extsTv);

        holder[0] = UiStyle.themedDialog(act, dark)
                .setTitle(tr.tr("Y · 选择卡带"))
                .setView(DialogsHelper.wrapScroll(act, bg, box))
                .setNegativeButton(tr.tr("关闭"), null)
                .create();
        holder[0].show();
    }

    static void showScanResults(final Activity act, final boolean dark,
            final int bg, final int fg, final int accent, final List<File> found,
            final String extText, final Translator tr, final ScanActions actions) {
        if (found.isEmpty()) {
            UiStyle.themedDialog(act, dark)
                    .setTitle(tr.tr("没找到卡带"))
                    .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                            tr.tr("存储里没有找到支持的 ROM。\n\n· 点「选择文件」手动导入（推荐，不受权限限制）\n· 或把 ROM 放到 内部存储/Y/ 后重新扫描\n\n支持格式：")
                                    + extText))
                    .setPositiveButton(tr.tr("选择文件"), new DialogInterface.OnClickListener() {
                        @Override public void onClick(DialogInterface d, int w) { actions.onPickFile(); }
                    })
                    .setNegativeButton(tr.tr("关闭"), null)
                    .show();
            return;
        }
        if (found.size() == 1) {
            actions.onStartRom(found.get(0).getAbsolutePath(), found.get(0).getName());
            return;
        }
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        final AlertDialog[] holder = new AlertDialog[1];
        for (int i = 0; i < found.size(); i++) {
            final File f = found.get(i);
            LinearLayout card = new LinearLayout(act);
            card.setOrientation(LinearLayout.HORIZONTAL);
            card.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(card, dark, accent, dm);

            TextView badge = UiStyle.makeCoreBadge(act, UiStyle.extToCoreLabel(f.getName()), dm);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            blp.rightMargin = UiStyle.dp(dm, 10f);
            card.addView(badge, blp);

            LinearLayout meta = new LinearLayout(act);
            meta.setOrientation(LinearLayout.VERTICAL);
            TextView titleTv = new TextView(act);
            titleTv.setText(f.getName());
            titleTv.setTextColor(fg);
            titleTv.setTextSize(14f);
            titleTv.setTypeface(Typeface.DEFAULT_BOLD);
            titleTv.setSingleLine(true);
            titleTv.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            meta.addView(titleTv);

            long kb = Math.max(1L, (f.length() + 1023L) / 1024L);
            String sz = kb >= 1024L ? String.format(Locale.US, "%.1f MB", kb / 1024.0) : (kb + " KB");
            String parent = f.getParentFile() != null ? f.getParentFile().getName() : "";
            TextView subTv = new TextView(act);
            subTv.setText((parent.length() > 0 ? parent + "  ·  " : "") + sz);
            subTv.setTextColor(subFg);
            subTv.setTextSize(11.5f);
            meta.addView(subTv);

            card.addView(meta, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            card.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (holder[0] != null) holder[0].dismiss();
                    actions.onStartRom(f.getAbsolutePath(), f.getName());
                }
            });
            box.addView(card);
        }
        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(box);
        holder[0] = UiStyle.themedDialog(act, dark)
                .setTitle(String.format(tr.tr("找到 %d 个卡带"), found.size()))
                .setView(sv)
                .setNegativeButton(tr.tr("关闭"), null)
                .create();
        holder[0].show();
    }
}
