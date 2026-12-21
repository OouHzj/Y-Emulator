package ou.zz.hsh;

import android.content.Context;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

// R1820: 微机核心（DOS / MSX / ZX / C64）可折叠毛玻璃触屏小键盘模块（零块注释）
// 默认完全隐藏，仅微机核心或用户手动在抽屉打开时底部弹出，绝不遮挡 NDS/GBA/SFC 等主机默认界面。
final class MiniKeyboardOverlay {

    interface KeySink {
        void onAsciiKey(int code, boolean down);
    }

    private static final String[][] ROWS_LABEL = {
        { "ESC", "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "BS" },
        { "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "F1", "F2" },
        { "A", "S", "D", "F", "G", "H", "J", "K", "L", "ENT", "F3", "F4" },
        { "Z", "X", "C", "V", "B", "N", "M", "SPACE", "←", "↑", "↓", "→" }
    };

    private static final int[][] ROWS_CODE = {
        { 0x1B, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0x08 },
        { 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 0x91, 0x92 },
        { 'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', 0x0D, 0x93, 0x94 },
        { 'Z', 'X', 'C', 'V', 'B', 'N', 'M', ' ', 0x83, 0x81, 0x82, 0x84 }
    };

    private final LinearLayout panel;
    private final TextView togglePill;
    private boolean expanded = false;
    private boolean microCoreActive = false;

    MiniKeyboardOverlay(Context ctx, FrameLayout root, DisplayMetrics dm, final KeySink sink) {
        // 1) 右下角极简折叠键盘唤醒胶囊（仅微机核自动显现，不压肩键与 ABXY）
        togglePill = new TextView(ctx);
        togglePill.setText("KB");
        togglePill.setTextColor(0xFFF8FAFC);
        togglePill.setTextSize(11.5f);
        togglePill.setTypeface(Typeface.DEFAULT_BOLD);
        togglePill.setGravity(Gravity.CENTER);
        final int px = UiStyle.dp(dm, 10f);
        final int py = UiStyle.dp(dm, 5f);
        togglePill.setPadding(px, py, px, py);
        GradientDrawable pillBg = new GradientDrawable();
        pillBg.setColor(0xCC1E293B);
        pillBg.setCornerRadius(UiStyle.dp(dm, 14f));
        pillBg.setStroke(Math.max(1, UiStyle.dp(dm, 1f)), 0xAA38BDF8);
        togglePill.setBackground(pillBg);
        togglePill.setVisibility(View.GONE);
        togglePill.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                toggle();
            }
        });
        FrameLayout.LayoutParams tlp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        tlp.topMargin = UiStyle.dp(dm, 10f);
        root.addView(togglePill, tlp);

        // 2) 底部可折叠 4 行紧凑毛玻璃微机小键盘
        panel = new LinearLayout(ctx);
        panel.setOrientation(LinearLayout.VERTICAL);
        final int padH = UiStyle.dp(dm, 6f);
        final int padV = UiStyle.dp(dm, 6f);
        panel.setPadding(padH, padV, padH, padV);
        GradientDrawable panelBg = new GradientDrawable();
        panelBg.setColor(0xE00B1220);
        panelBg.setCornerRadius(UiStyle.dp(dm, 12f));
        panelBg.setStroke(Math.max(1, UiStyle.dp(dm, 1f)), 0x8838BDF8);
        panel.setBackground(panelBg);
        panel.setVisibility(View.GONE);

        // 顶部小标题条 + 收起键
        LinearLayout topBar = new LinearLayout(ctx);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        TextView ttl = new TextView(ctx);
        ttl.setText("微机小键盘 (DOS / MSX / ZX / C64)");
        ttl.setTextColor(0xFF94A3B8);
        ttl.setTextSize(11f);
        ttl.setLayoutParams(new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        topBar.addView(ttl);

        TextView closeTv = new TextView(ctx);
        closeTv.setText("收起 ✕");
        closeTv.setTextColor(0xFF38BDF8);
        closeTv.setTextSize(11.5f);
        closeTv.setTypeface(Typeface.DEFAULT_BOLD);
        closeTv.setPadding(UiStyle.dp(dm, 8f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 4f), UiStyle.dp(dm, 4f));
        closeTv.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                setExpanded(false);
            }
        });
        topBar.addView(closeTv);
        panel.addView(topBar);

        final int keyH = UiStyle.dp(dm, 32f);
        final int gap = UiStyle.dp(dm, 3f);
        for (int r = 0; r < ROWS_LABEL.length; r++) {
            LinearLayout row = new LinearLayout(ctx);
            row.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            rlp.topMargin = gap;
            row.setLayoutParams(rlp);

            for (int c = 0; c < ROWS_LABEL[r].length; c++) {
                final String lbl = ROWS_LABEL[r][c];
                final int code = ROWS_CODE[r][c];
                final float weight = "SPACE".equals(lbl) ? 2.2f : (lbl.length() >= 3 ? 1.35f : 1.0f);
                final TextView key = new TextView(ctx);
                key.setText(lbl);
                key.setTextColor(0xFFF8FAFC);
                key.setTextSize(lbl.length() >= 3 ? 9.5f : 11.5f);
                key.setTypeface(Typeface.DEFAULT_BOLD);
                key.setGravity(Gravity.CENTER);
                key.setBackground(makeKeyBg(dm, false));

                LinearLayout.LayoutParams klp = new LinearLayout.LayoutParams(0, keyH, weight);
                if (c > 0) klp.leftMargin = gap;
                key.setLayoutParams(klp);

                key.setOnTouchListener(new View.OnTouchListener() {
                    @Override
                    public boolean onTouch(View v, MotionEvent ev) {
                        final int act = ev.getActionMasked();
                        if (act == MotionEvent.ACTION_DOWN) {
                            key.setBackground(makeKeyBg(dm, true));
                            key.setTextColor(0xFF090D14);
                            if (sink != null) sink.onAsciiKey(code, true);
                            return true;
                        }
                        if (act == MotionEvent.ACTION_UP || act == MotionEvent.ACTION_CANCEL) {
                            key.setBackground(makeKeyBg(dm, false));
                            key.setTextColor(0xFFF8FAFC);
                            if (sink != null) sink.onAsciiKey(code, false);
                            return true;
                        }
                        return true;
                    }
                });
                row.addView(key);
            }
            panel.addView(row);
        }

        FrameLayout.LayoutParams plp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        plp.leftMargin = UiStyle.dp(dm, 8f);
        plp.rightMargin = UiStyle.dp(dm, 8f);
        plp.bottomMargin = UiStyle.dp(dm, 6f);
        root.addView(panel, plp);
    }

    private static GradientDrawable makeKeyBg(DisplayMetrics dm, boolean pressed) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(pressed ? 0xEE38BDF8 : 0xCC1E293B);
        d.setCornerRadius(UiStyle.dp(dm, 6f));
        d.setStroke(Math.max(1, UiStyle.dp(dm, 1f)), pressed ? Color.WHITE : 0x6694A3B8);
        return d;
    }

    void onCoreChanged(boolean isMicroComputer) {
        microCoreActive = isMicroComputer;
        if (!microCoreActive) {
            expanded = false;
            panel.setVisibility(View.GONE);
            togglePill.setVisibility(View.GONE);
        } else {
            togglePill.setVisibility(View.VISIBLE);
        }
    }

    void setExpanded(boolean show) {
        expanded = show;
        panel.setVisibility(expanded ? View.VISIBLE : View.GONE);
        togglePill.setVisibility((microCoreActive || expanded) ? View.VISIBLE : View.GONE);
        togglePill.setText(expanded ? "KB✕" : "KB");
    }

    void toggle() {
        setExpanded(!expanded);
    }

    boolean isExpanded() {
        return expanded;
    }
}
