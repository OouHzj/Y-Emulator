package ou.zz.hsh;

import android.app.Activity;
import android.graphics.Typeface;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1814: 从 YActivity 抽离的 UI 2.0 现代双主题弹窗卡片构建器，消除全部遗留白框/生硬弹窗样式
final class DialogsHelper {

    private DialogsHelper() {}

    static LinearLayout makeSurface(Activity act, boolean dark, int bg) {
        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, act.getResources().getDisplayMetrics());
        return box;
    }

    static ScrollView wrapScroll(Activity act, int bg, View content) {
        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(content);
        return sv;
    }

    static LinearLayout makeActionCard(Activity act, boolean dark, int fg, int accent,
                                       String badgeCore, String badgeOverride,
                                       String title, String subtitle,
                                       View.OnClickListener click) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        UiStyle.styleCard(card, dark, accent, dm);

        if (badgeCore != null && badgeCore.length() > 0) {
            TextView badge = UiStyle.makeCoreBadge(act, badgeCore, dm);
            if (badgeOverride != null && badgeOverride.length() > 0) {
                badge.setText(badgeOverride);
            }
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            blp.rightMargin = UiStyle.dp(dm, 10f);
            card.addView(badge, blp);
        }

        LinearLayout meta = new LinearLayout(act);
        meta.setOrientation(LinearLayout.VERTICAL);

        TextView titleTv = new TextView(act);
        titleTv.setText(title);
        titleTv.setTextColor(fg);
        titleTv.setTextSize(14.5f);
        titleTv.setTypeface(Typeface.DEFAULT_BOLD);
        titleTv.setSingleLine(true);
        titleTv.setEllipsize(TextUtils.TruncateAt.MIDDLE);
        meta.addView(titleTv);

        if (subtitle != null && subtitle.length() > 0) {
            TextView subTv = new TextView(act);
            subTv.setText(subtitle);
            subTv.setTextColor(subFg);
            subTv.setTextSize(11.5f);
            meta.addView(subTv);
        }

        card.addView(meta, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
        if (click != null) card.setOnClickListener(click);
        return card;
    }

    static LinearLayout makeKeyValueCard(Activity act, boolean dark, int fg, int accent,
                                         String leftLabel, String rightBadgeText,
                                         View.OnClickListener click) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        UiStyle.styleCard(card, dark, accent, dm);

        TextView left = new TextView(act);
        left.setText(leftLabel);
        left.setTextColor(fg);
        left.setTextSize(14.5f);
        left.setTypeface(Typeface.DEFAULT_BOLD);
        card.addView(left, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        TextView right = new TextView(act);
        right.setText(rightBadgeText);
        right.setTextColor(dark ? 0xFFF8FAFC : 0xFF0F172A);
        right.setTextSize(12f);
        right.setTypeface(Typeface.MONOSPACE, Typeface.BOLD);
        right.setBackground(UiStyle.rounded(dark ? 0x3338BDF8 : 0x1E2563EB,
                (accent & 0x00FFFFFF) | 0x88000000, 8f, 0.9f, dm));
        final int px = UiStyle.dp(dm, 9f), py = UiStyle.dp(dm, 4f);
        right.setPadding(px, py, px, py);
        card.addView(right);

        if (click != null) card.setOnClickListener(click);
        return card;
    }

    static ScrollView makeMessageBody(Activity act, boolean dark, int bg, int fg, int accent, String body) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        LinearLayout box = makeSurface(act, dark, bg);
        TextView tv = new TextView(act);
        tv.setText(body);
        tv.setTextColor(fg);
        tv.setTextSize(13.5f);
        tv.setLineSpacing(UiStyle.dp(dm, 3f), 1.0f);
        UiStyle.styleCard(tv, dark, accent, dm);
        box.addView(tv);
        return wrapScroll(act, bg, box);
    }
}
