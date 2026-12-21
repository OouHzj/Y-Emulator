package ou.zz.hsh;

import android.app.Activity;
import android.graphics.Typeface;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.util.Locale;

// R1824 / R1876: FPS 角标 / 左侧毛玻璃悬浮快捷栏 2.0（自由拖拽停靠 + 高频开关亮灯 + 按机种自动精简）/ 性能报告格式化（零块注释）
final class PerfOverlayHelper {
    private PerfOverlayHelper() {}

    interface QuickBarActions {
        void onSetOpen(boolean open);
        void onToggleDrawer();
        void onTogglePause();
        void onToggleMute();
        void onToggleSmooth120();
        void onQuickSave();
        void onTakeShot();
        void onQuickLoad();
        void onSelectSpeed();
        void onToggleFps();
        void onEnterLayoutEdit();
        void onShowRewind();
        void onToggleSwapScreens();
        void onPulseMic();
        void onToggleLid();
        void onCycleDualLayout();
        void onReturnHub();
        void onSaveBarY(int yPx);
    }

    static final class QuickBarRefs {
        FrameLayout wrap;
        TextView toggleBtn;
        HorizontalScrollView scroll;
        LinearLayout row;
        TextView pauseTv;
        TextView speedTv;
        TextView muteTv;
        TextView smooth120Tv;
        TextView fpsTv;
        TextView rewTv;
        TextView lidTv;
        View pauseCell;
        View speedCell;
        View muteCell;
        View smooth120Cell;
        View fpsCell;
        View rewCell;
        View lidCell;
        View[] ndsOnlyViews;
    }

    static TextView createFpsBadge(Activity act, FrameLayout root, DisplayMetrics dm, boolean visible) {
        TextView badge = new TextView(act);
        badge.setText("FPS: 60.0");
        badge.setTextColor(0xCCE2E8F0);
        badge.setTextSize(11f);
        badge.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        badge.setBackground(UiStyle.rounded(0x660F172A, 0x33FFFFFF, 8f, 0.7f, dm));
        final int px = UiStyle.dp(dm, 7f), py = UiStyle.dp(dm, 3f);
        badge.setPadding(px, py, px, py);
        badge.setVisibility(visible ? View.VISIBLE : View.GONE);
        FrameLayout.LayoutParams lp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.LEFT | Gravity.TOP);
        // R1811: 严格置于左上角 (64dp, 14dp)，彻底避开右上角 R 肩键，零重叠
        lp.leftMargin = UiStyle.dp(dm, 64f);
        lp.topMargin = UiStyle.dp(dm, 14f);
        root.addView(badge, lp);
        return badge;
    }

    private static LinearLayout makeQuickCell(Activity act, LinearLayout row, DisplayMetrics dm,
                                              String icon, String label, View.OnClickListener l) {
        LinearLayout cell = new LinearLayout(act);
        cell.setOrientation(LinearLayout.VERTICAL);
        cell.setGravity(Gravity.CENTER);
        final int px = UiStyle.dp(dm, 9f), py = UiStyle.dp(dm, 5f);
        cell.setPadding(px, py, px, py);
        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        final int mh = UiStyle.dp(dm, 2f);
        clp.leftMargin = mh;
        clp.rightMargin = mh;

        TextView ic = new TextView(act);
        ic.setText(icon);
        ic.setTextColor(0xFFF8FAFC);
        ic.setTextSize(14.5f);
        ic.setGravity(Gravity.CENTER);
        cell.addView(ic);

        TextView lb = new TextView(act);
        lb.setText(label);
        lb.setTextColor(0xFFE2E8F0);
        lb.setTextSize(10.2f);
        lb.setGravity(Gravity.CENTER);
        lb.setSingleLine(true);
        cell.addView(lb);

        cell.setOnClickListener(l);
        cell.setTag(lb);
        row.addView(cell, clp);
        return cell;
    }

    private static TextView cellLabel(LinearLayout cell) {
        return (TextView) cell.getTag();
    }

    // R1876: 高频开关激活态视觉亮灯（青绿/强调色微光胶囊，关闭态低调透明）
    static void styleQuickItemState(View cell, TextView label, boolean active,
                                    int accent, DisplayMetrics dm) {
        if (cell == null) return;
        if (active) {
            int fill = (accent & 0x00FFFFFF) | 0x42000000;
            int stroke = (accent & 0x00FFFFFF) | 0xCC000000;
            cell.setBackground(UiStyle.rounded(fill, stroke, 9f, 1.0f, dm));
            if (label != null) {
                label.setTextColor(0xFFFFFFFF);
                label.setTypeface(Typeface.DEFAULT_BOLD);
            }
        } else {
            cell.setBackground(null);
            if (label != null) {
                label.setTextColor(0xFFDCE6F2);
                label.setTypeface(Typeface.DEFAULT);
            }
        }
    }

    // R1876: 非 NDS 机种自动隐藏交换上下屏/切双屏/吹麦/合盖 4 项，精简悬浮工具栏
    static void setNdsItemsVisible(QuickBarRefs refs, boolean isNds) {
        if (refs == null || refs.ndsOnlyViews == null) return;
        final int vis = isNds ? View.VISIBLE : View.GONE;
        for (int i = 0; i < refs.ndsOnlyViews.length; i++) {
            if (refs.ndsOnlyViews[i] != null) refs.ndsOnlyViews[i].setVisibility(vis);
        }
    }

    private static int clampBarY(int y, DisplayMetrics dm) {
        int minY = UiStyle.dp(dm, 24f);
        int maxY = Math.max(minY, dm.heightPixels - UiStyle.dp(dm, 72f));
        if (y < minY) return minY;
        if (y > maxY) return maxY;
        return y;
    }

    static QuickBarRefs createFloatQuickBar(Activity act, FrameLayout root, final DisplayMetrics dm,
                                            int savedY, final LibrarySlotsUi.Translator tr,
                                            final QuickBarActions a) {
        final QuickBarRefs r = new QuickBarRefs();
        r.wrap = new FrameLayout(act);
        final int initY = (savedY >= 0) ? clampBarY(savedY, dm) : UiStyle.dp(dm, 104f);
        final FrameLayout.LayoutParams wlp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.LEFT | Gravity.TOP);
        wlp.leftMargin = UiStyle.dp(dm, 8f);
        wlp.topMargin = initY;

        // 收起态：极低调半透明左边缘展开柄（短按展开，上下拖拽自由调整停靠高度）
        r.toggleBtn = new TextView(act);
        r.toggleBtn.setText("›");
        r.toggleBtn.setContentDescription(tr.tr("拖动可调整高度"));
        r.toggleBtn.setTextColor(0xC8F8FAFC);
        r.toggleBtn.setTextSize(18f);
        r.toggleBtn.setTypeface(Typeface.DEFAULT_BOLD);
        r.toggleBtn.setGravity(Gravity.CENTER);
        r.toggleBtn.setBackground(UiStyle.rounded(0x66101826, 0x44CBD5E1, 14f, 0.9f, dm));
        r.toggleBtn.setMinimumWidth(UiStyle.dp(dm, 28f));
        r.toggleBtn.setMinimumHeight(UiStyle.dp(dm, 40f));

        final float dragSlop = UiStyle.dp(dm, 10f);
        final float[] downRawY = { 0f };
        final int[] startTop = { initY };
        final boolean[] dragging = { false };
        r.toggleBtn.setOnTouchListener(new View.OnTouchListener() {
            @Override public boolean onTouch(View v, MotionEvent ev) {
                int actCode = ev.getActionMasked();
                if (actCode == MotionEvent.ACTION_DOWN) {
                    downRawY[0] = ev.getRawY();
                    startTop[0] = wlp.topMargin;
                    dragging[0] = false;
                    return true;
                }
                if (actCode == MotionEvent.ACTION_MOVE) {
                    float dy = ev.getRawY() - downRawY[0];
                    if (!dragging[0] && Math.abs(dy) >= dragSlop) {
                        dragging[0] = true;
                    }
                    if (dragging[0]) {
                        wlp.topMargin = clampBarY(startTop[0] + (int) dy, dm);
                        r.wrap.setLayoutParams(wlp);
                    }
                    return true;
                }
                if (actCode == MotionEvent.ACTION_UP || actCode == MotionEvent.ACTION_CANCEL) {
                    if (dragging[0]) {
                        a.onSaveBarY(wlp.topMargin);
                    } else if (actCode == MotionEvent.ACTION_UP) {
                        a.onSetOpen(true);
                    }
                    dragging[0] = false;
                    return true;
                }
                return false;
            }
        });
        r.wrap.addView(r.toggleBtn);

        // 展开态：半透明深黑毛玻璃横向工具条（高亮开关状态 + 零菜单高频直控）
        r.scroll = new HorizontalScrollView(act);
        r.scroll.setHorizontalScrollBarEnabled(false);
        r.scroll.setBackground(UiStyle.rounded(0xDE0B1220, 0x4D94A3B8, 12f, 1.0f, dm));
        r.scroll.setVisibility(View.GONE);
        r.row = new LinearLayout(act);
        r.row.setOrientation(LinearLayout.HORIZONTAL);
        r.row.setGravity(Gravity.CENTER_VERTICAL);
        final int padH = UiStyle.dp(dm, 4f);
        r.row.setPadding(padH, UiStyle.dp(dm, 3f), padH, UiStyle.dp(dm, 3f));
        r.scroll.addView(r.row);

        makeQuickCell(act, r.row, dm, "‹", tr.tr("收起"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onSetOpen(false); }
        });
        makeQuickCell(act, r.row, dm, "☰", tr.tr("菜单"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onToggleDrawer(); }
        });

        LinearLayout pauseC = makeQuickCell(act, r.row, dm, "⏸", tr.tr("暂停"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onTogglePause(); }
        });
        r.pauseCell = pauseC;
        r.pauseTv = cellLabel(pauseC);

        LinearLayout spdC = makeQuickCell(act, r.row, dm, "»", "1×", new View.OnClickListener() {
            @Override public void onClick(View v) { a.onSelectSpeed(); }
        });
        r.speedCell = spdC;
        r.speedTv = cellLabel(spdC);

        LinearLayout muteC = makeQuickCell(act, r.row, dm, "🔊", tr.tr("有声"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onToggleMute(); }
        });
        r.muteCell = muteC;
        r.muteTv = cellLabel(muteC);

        LinearLayout s120C = makeQuickCell(act, r.row, dm, "⚡", "120Hz", new View.OnClickListener() {
            @Override public void onClick(View v) { a.onToggleSmooth120(); }
        });
        r.smooth120Cell = s120C;
        r.smooth120Tv = cellLabel(s120C);

        makeQuickCell(act, r.row, dm, "⬇", tr.tr("快存"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onQuickSave(); }
        });
        makeQuickCell(act, r.row, dm, "⬆", tr.tr("快读"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onQuickLoad(); }
        });
        makeQuickCell(act, r.row, dm, "⬚", tr.tr("截图"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onTakeShot(); }
        });

        LinearLayout fpsC = makeQuickCell(act, r.row, dm, "FPS", "FPS", new View.OnClickListener() {
            @Override public void onClick(View v) { a.onToggleFps(); }
        });
        r.fpsCell = fpsC;
        r.fpsTv = cellLabel(fpsC);

        LinearLayout rewC = makeQuickCell(act, r.row, dm, "«", tr.tr("倒带"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onShowRewind(); }
        });
        r.rewCell = rewC;
        r.rewTv = cellLabel(rewC);

        makeQuickCell(act, r.row, dm, "⊞", tr.tr("布局"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onEnterLayoutEdit(); }
        });

        // NDS 专属 4 项（非 NDS 机种自动隐藏）
        LinearLayout swapC = makeQuickCell(act, r.row, dm, "⇅", tr.tr("换屏"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onToggleSwapScreens(); }
        });
        LinearLayout dualC = makeQuickCell(act, r.row, dm, "⧉", tr.tr("切屏"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onCycleDualLayout(); }
        });
        LinearLayout micC = makeQuickCell(act, r.row, dm, "≈", tr.tr("吹麦"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onPulseMic(); }
        });
        LinearLayout lidC = makeQuickCell(act, r.row, dm, "◫", tr.tr("合盖"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onToggleLid(); }
        });
        r.lidCell = lidC;
        r.lidTv = cellLabel(lidC);
        r.ndsOnlyViews = new View[]{ swapC, dualC, micC, lidC };

        makeQuickCell(act, r.row, dm, "⌂", tr.tr("大厅"), new View.OnClickListener() {
            @Override public void onClick(View v) { a.onReturnHub(); }
        });

        r.wrap.addView(r.scroll, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        root.addView(r.wrap, wlp);
        return r;
    }

    static String formatPerfReport(long[] v, int shaderMode, boolean gpuOn,
                                   int[] ai, int sampleRate, LibrarySlotsUi.Translator tr) {
        final long frames = v[0];
        final long elapsedUs = (v.length >= 7) ? v[6] : 1_000_000L;
        final double elapsedSec = (elapsedUs >= 50_000L) ? (elapsedUs / 1_000_000.0) : 1.0;
        final double simTotalMs = v[1] / 1000.0;
        final double blitTotalMs = v[2] / 1000.0;
        final double simPerSecMs = simTotalMs / elapsedSec;
        final double blitPerSecMs = blitTotalMs / elapsedSec;
        final double simAvgMs = frames > 0 ? simTotalMs / frames : 0.0;
        final double blitAvgMs = frames > 0 ? blitTotalMs / frames : 0.0;
        final double frameAvgMs = simAvgMs + blitAvgMs;
        final double budgetPct = frameAvgMs / 16.683 * 100.0;
        final double maxMs = v[5] / 1000.0;
        final long late = v[4];
        final double fps = frames / elapsedSec;
        StringBuilder sb = new StringBuilder();
        sb.append(tr.tr("渲染后端 ")).append(gpuOn ? "OpenGL ES GPU" : tr.tr("CPU 软件"))
          .append(" (").append(tr.tr(I18nCatalog.shaderLabel(shaderMode))).append(")\n");
        if (ai != null && ai.length >= 5 && ai[0] != 0) {
            sb.append("音频后端 AAudio ")
              .append(ai[3] != 0 ? "低延迟" : "标准")
              .append(String.format(Locale.US, " (%d Hz · 突发%d · 欠载%d)\n", ai[1], ai[2], ai[4]));
        } else {
            sb.append("音频后端 AudioTrack (").append(sampleRate > 0 ? sampleRate : 0).append(" Hz)\n");
        }
        sb.append(tr.tr("帧数 ")).append(frames).append("  ")
          .append(tr.tr("FPS ")).append(String.format(Locale.US, "%.1f", fps))
          .append(String.format(Locale.US, " (%.2fs)", elapsedSec)).append('\n');
        sb.append(tr.tr("模拟 ")).append(String.format(Locale.US, "%.2f ms/帧", simAvgMs))
          .append(String.format(Locale.US, "  (%.0f ms/s)", simPerSecMs)).append('\n');
        sb.append(tr.tr("呈现 ")).append(String.format(Locale.US, "%.2f ms/帧", blitAvgMs))
          .append(String.format(Locale.US, "  (%.0f ms/s)", blitPerSecMs)).append('\n');
        sb.append(String.format(Locale.US, "单帧合计 %.2f ms  (60fps 预算 %.0f%%)", frameAvgMs, budgetPct)).append('\n');
        sb.append(tr.tr("单拍最大 ")).append(String.format(Locale.US, "%.1f ms", maxMs)).append('\n');
        sb.append(tr.tr("迟到拍 ")).append(late).append(tr.tr("（掉帧）")).append('\n');
        sb.append("----\n");
        if (maxMs > 16.7) sb.append(tr.tr("提示：单拍超 16.7ms，可能感到卡顿")).append('\n');
        if (late > 6) sb.append(tr.tr("提示：掉帧偏多，试试降低倍速")).append('\n');
        return sb.toString();
    }
}
