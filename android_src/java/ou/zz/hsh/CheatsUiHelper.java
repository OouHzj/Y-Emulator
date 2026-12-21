package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1824 / R1882: 内置金手指现代 SwitchTile 原位开关卡片与崩溃提示弹窗模块（全双语、零原生复选框、零块注释）
final class CheatsUiHelper {
    private CheatsUiHelper() {}

    interface CheatProvider {
        int count();
        String name(int idx);
        String desc(int idx);
        boolean enabled(int idx);
        void onToggle(int idx, String name, boolean on);
    }

    interface CrashActions {
        void onExportLogs();
        void onClearRecord();
    }

    static AlertDialog showCheatsDialog(final Activity act, final boolean dark,
            final int bg, final int fg, final int accent,
            final LibrarySlotsUi.Translator tr, final CheatProvider provider) {
        final int n = provider.count();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;

        final LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        if (n <= 0) {
            TextView head = new TextView(act);
            head.setTextColor(subFg);
            head.setTextSize(13f);
            head.setText(tr.tr("这个核没有提供金手指列表，可从抽屉「金手指码」直接输入自由文本码。"));
            box.addView(head);
        } else {
            final boolean[] states = new boolean[n];
            final String[] names = new String[n];
            final String[] descs = new String[n];
            final UiStyle.SwitchTile[] tiles = new UiStyle.SwitchTile[n];
            final int[] onCnt = { 0 };
            for (int i = 0; i < n; i++) {
                states[i] = provider.enabled(i);
                names[i] = provider.name(i);
                descs[i] = provider.desc(i);
                if (states[i]) onCnt[0]++;
            }

            LinearLayout topRow = new LinearLayout(act);
            topRow.setOrientation(LinearLayout.HORIZONTAL);
            topRow.setGravity(Gravity.CENTER_VERTICAL);
            topRow.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));

            final TextView head = new TextView(act);
            head.setTextColor(subFg);
            head.setTextSize(12.5f);
            topRow.addView(head, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            final Button offAllBtn = new Button(act);
            offAllBtn.setText(tr.tr("全部关闭"));
            UiStyle.styleCompactPill(offAllBtn, false, true, dark, fg, accent, dm);
            LinearLayout.LayoutParams olp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            olp.leftMargin = UiStyle.dp(dm, 8f);
            topRow.addView(offAllBtn, olp);
            box.addView(topRow);

            final boolean[] onlyOnRef = { false };
            final String filtOnSub = tr.tr("仅显示当前生效中的内置金手指");
            final String filtOffSub = tr.tr("显示当前游戏全部内置金手指");
            final UiStyle.SwitchTile filtTile = UiStyle.makeSwitchTile(
                    act, tr.tr("仅看已开启"), filtOnSub, filtOffSub, false, dark, fg, accent, dm);
            LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            flp.bottomMargin = UiStyle.dp(dm, 6f);
            box.addView(filtTile.root, flp);

            final TextView emptyTip = new TextView(act);
            emptyTip.setText(tr.tr("当前没有已开启的内置金手指"));
            emptyTip.setTextColor(subFg);
            emptyTip.setTextSize(12.5f);
            emptyTip.setPadding(UiStyle.dp(dm, 4f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 6f));
            emptyTip.setVisibility(View.GONE);
            box.addView(emptyTip);

            final Runnable syncHead = new Runnable() {
                @Override public void run() {
                    final boolean onlyOn = onlyOnRef[0];
                    head.setText(tr.tr("已开启 ") + onCnt[0] + " / " + n + tr.tr(" 条（自动按名称记忆）"));
                    offAllBtn.setVisibility(onCnt[0] > 0 ? View.VISIBLE : View.GONE);
                    int shown = 0;
                    for (int i = 0; i < n; i++) {
                        if (tiles[i] != null) {
                            final boolean vis = !onlyOn || states[i];
                            tiles[i].root.setVisibility(vis ? View.VISIBLE : View.GONE);
                            if (vis) shown++;
                        }
                    }
                    emptyTip.setVisibility((onlyOn && shown == 0) ? View.VISIBLE : View.GONE);
                    UiStyle.updateSwitchTile(filtTile, onlyOn, filtOnSub, filtOffSub, dark, fg, accent, dm);
                }
            };

            for (int i = 0; i < n; i++) {
                final int idx = i;
                final String nm = names[i];
                final String ds = descs[i];
                final String onSub = (ds != null && ds.length() > 0) ? (tr.tr("已开启 · ") + ds) : tr.tr("已开启");
                final String offSub = (ds != null && ds.length() > 0) ? ds : tr.tr("未开启");
                final UiStyle.SwitchTile st = UiStyle.makeSwitchTile(
                        act, nm, onSub, offSub, states[i], dark, fg, accent, dm);
                tiles[i] = st;
                st.root.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        final boolean next = !states[idx];
                        states[idx] = next;
                        onCnt[0] = Math.max(0, onCnt[0] + (next ? 1 : -1));
                        provider.onToggle(idx, nm, next);
                        UiStyle.updateSwitchTile(st, next, onSub, offSub, dark, fg, accent, dm);
                        syncHead.run();
                    }
                });
                LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
                tlp.topMargin = UiStyle.dp(dm, 6f);
                box.addView(st.root, tlp);
            }

            filtTile.root.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    onlyOnRef[0] = !onlyOnRef[0];
                    syncHead.run();
                }
            });
            syncHead.run();

            offAllBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    UiStyle.themedDialog(act, dark)
                            .setTitle(tr.tr("确定关闭全部内置金手指"))
                            .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                                    tr.tr("确定一次性关闭当前已开启的 ") + onCnt[0] + tr.tr(" 条内置金手指吗？")))
                            .setPositiveButton(tr.tr("全部关闭"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    for (int i = 0; i < n; i++) {
                                        if (states[i]) {
                                            states[i] = false;
                                            provider.onToggle(i, names[i], false);
                                            final String ds = descs[i];
                                            final String onSub = (ds != null && ds.length() > 0) ? (tr.tr("已开启 · ") + ds) : tr.tr("已开启");
                                            final String offSub = (ds != null && ds.length() > 0) ? ds : tr.tr("未开启");
                                            UiStyle.updateSwitchTile(tiles[i], false, onSub, offSub, dark, fg, accent, dm);
                                        }
                                    }
                                    onCnt[0] = 0;
                                    syncHead.run();
                                }
                            })
                            .setNegativeButton(tr.tr("取消"), null)
                            .show();
                }
            });
        }
        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(box);
        AlertDialog dlg = UiStyle.themedDialog(act, dark)
                .setTitle(tr.tr("金手指"))
                .setView(sv)
                .setNegativeButton(tr.tr("关闭"), null)
                .create();
        dlg.show();
        return dlg;
    }

    static void showCrashPrompt(Activity act, boolean dark, int bg, int fg, int accent,
                                LibrarySlotsUi.Translator tr, final CrashActions actions) {
        UiStyle.themedDialog(act, dark)
                .setTitle(tr.tr("上次异常退出"))
                .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                        tr.tr("检测到上次运行崩溃。可以导出日志帮助定位问题。")))
                .setPositiveButton(tr.tr("导出日志"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) { actions.onExportLogs(); }
                })
                .setNegativeButton(tr.tr("关闭"), null)
                .setNeutralButton(tr.tr("清除记录"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) { actions.onClearRecord(); }
                })
                .show();
    }
}
