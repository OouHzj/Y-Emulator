package ou.zz.hsh;

import android.app.AlertDialog;
import android.content.Context;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.os.Build;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

// R1807/R1808: Android UI 2.0 统一视觉样式工具类（零 AndroidX 依赖，纯 GradientDrawable 现代磨砂掌机风）
// 彻底替代旧版 2012 系统灰底矩形按钮与原始列表弹窗，提供暗/浅双主题高对比度胶囊 HUD、
// 圆角磨砂抽屉、核心彩色徽章、缩略图存档卡片与统一弹窗容器样式。
final class UiStyle {

    private UiStyle() { }

    static int dp(DisplayMetrics dm, float v) {
        return Math.max(1, Math.round(v * (dm != null ? dm.density : 2f)));
    }

    static GradientDrawable rounded(int fillColor, int strokeColor, float radiusDp,
                                    float strokeDp, DisplayMetrics dm) {
        GradientDrawable gd = new GradientDrawable();
        gd.setShape(GradientDrawable.RECTANGLE);
        gd.setColor(fillColor);
        gd.setCornerRadius(radiusDp * (dm != null ? dm.density : 2f));
        if (strokeDp > 0f && (strokeColor >>> 24) != 0) {
            gd.setStroke(dp(dm, strokeDp), strokeColor);
        }
        return gd;
    }

    static int accentForPalette(int paletteIdx, boolean dark) {
        switch (paletteIdx) {
            case 1:  return dark ? 0xFFF59E0B : 0xFFB45309;   // 暖琥珀
            case 2:  return dark ? 0xFF38BDF8 : 0xFF0369A1;   // 冷靛蓝
            default: return dark ? 0xFF2DD4BF : 0xFF0F766E;   // 中性翡翠青
        }
    }

    // 顶栏半透明磨砂胶囊 HUD 按钮（☰ / 存档 / 换游戏）
    static void styleHudPill(Button b, boolean dark, int bg, int fg, int accent, DisplayMetrics dm) {
        if (b == null) return;
        final int fill = dark ? ((bg & 0x00FFFFFF) | 0xC8000000) : 0xD8F8FAFC;
        final int stroke = dark ? ((accent & 0x00FFFFFF) | 0x66000000) : 0x440F172A;
        b.setBackground(rounded(fill, stroke, 18f, 1.0f, dm));
        b.setTextColor(dark ? fg : 0xFF0F172A);
        b.setTextSize(13f);
        b.setAllCaps(false);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setMinWidth(dp(dm, 40f));
        b.setMinimumWidth(dp(dm, 40f));
        b.setMinHeight(dp(dm, 34f));
        b.setMinimumHeight(dp(dm, 34f));
        final int px = dp(dm, 13f);
        final int py = dp(dm, 6f);
        b.setPadding(px, py, px, py);
        if (android.os.Build.VERSION.SDK_INT >= 21) {
            b.setElevation(dp(dm, 4f));
            b.setStateListAnimator(null);
        }
    }

    // 顶栏居中精简状态胶囊（绝不与菜单/肩键重叠）
    static void styleStatusBadge(TextView tv, boolean dark, int bg, int fg, DisplayMetrics dm) {
        if (tv == null) return;
        final int fill = dark ? ((bg & 0x00FFFFFF) | 0xB8000000) : 0xD4F8FAFC;
        final int stroke = dark ? 0x33FFFFFF : 0x260F172A;
        tv.setBackground(rounded(fill, stroke, 14f, 0.8f, dm));
        tv.setTextColor(dark ? fg : 0xFF0F172A);
        tv.setTextSize(12f);
        tv.setSingleLine(true);
        tv.setEllipsize(android.text.TextUtils.TruncateAt.MIDDLE);
        tv.setMaxWidth(dm != null ? (int) (dm.widthPixels * 0.42f) : 420);
        final int px = dp(dm, 12f);
        final int py = dp(dm, 5f);
        tv.setPadding(px, py, px, py);
    }

    // 侧滑抽屉磨砂圆角卡片容器
    static void styleDrawerContainer(View container, boolean dark, int bg, int accent, DisplayMetrics dm) {
        if (container == null) return;
        final int fill = dark ? ((bg & 0x00FFFFFF) | 0xEE000000) : ((bg & 0x00FFFFFF) | 0xF2000000);
        final int stroke = dark ? ((accent & 0x00FFFFFF) | 0x55000000) : 0x330F172A;
        container.setBackground(rounded(fill, stroke, 18f, 1.0f, dm));
        final int pad = dp(dm, 12f);
        container.setPadding(pad, pad, pad, pad);
        if (android.os.Build.VERSION.SDK_INT >= 21) {
            container.setElevation(dp(dm, 10f));
        }
    }

    // 抽屉内现代圆角列表行按钮（统一外观，双主题清晰可读）
    static void styleDrawerRow(Button b, boolean dark, int fg, int accent,
                               boolean highlight, DisplayMetrics dm) {
        if (b == null) return;
        final int fill = highlight
                ? ((accent & 0x00FFFFFF) | (dark ? 0x38000000 : 0x24000000))
                : (dark ? 0x1EFFFFFF : 0x100F172A);
        final int stroke = highlight
                ? ((accent & 0x00FFFFFF) | 0x99000000)
                : (dark ? 0x22FFFFFF : 0x1A0F172A);
        b.setBackground(rounded(fill, stroke, 11f, 0.9f, dm));
        b.setTextColor(fg);
        b.setTextSize(13f);
        b.setAllCaps(false);
        b.setSingleLine(false);
        b.setGravity(Gravity.LEFT | Gravity.CENTER_VERTICAL);
        b.setMinHeight(dp(dm, 38f));
        b.setMinimumHeight(dp(dm, 38f));
        final int px = dp(dm, 12f);
        final int py = dp(dm, 7f);
        b.setPadding(px, py, px, py);
        if (android.os.Build.VERSION.SDK_INT >= 21) {
            b.setStateListAnimator(null);
        }
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(dm, 5f);
        b.setLayoutParams(lp);
    }

    // 抽屉分组小标题（高对比度强调色 + 顶部留白）
    static void styleSectionHeader(TextView h, int accent, DisplayMetrics dm) {
        if (h == null) return;
        h.setTextColor(accent);
        h.setTextSize(12f);
        h.setTypeface(Typeface.DEFAULT_BOLD);
        h.setPadding(dp(dm, 4f), dp(dm, 12f), dp(dm, 4f), dp(dm, 3f));
    }

    // R1808: 弹窗内统一底板（游戏库 / 存档槽 / 金手指 / 性能剖析）
    static void styleDialogSurface(View root, boolean dark, int bg, DisplayMetrics dm) {
        if (root == null) return;
        root.setBackgroundColor(bg);
        final int p = dp(dm, 14f);
        root.setPadding(p, dp(dm, 10f), p, dp(dm, 12f));
    }

    // R1808: 现代圆角条目卡片（存档槽行 / 游戏库卡片）
    static void styleCard(View card, boolean dark, int accent, DisplayMetrics dm) {
        if (card == null) return;
        final int fill = dark ? 0x1CFFFFFF : 0x0E0F172A;
        final int stroke = dark ? 0x29FFFFFF : 0x1E0F172A;
        card.setBackground(rounded(fill, stroke, 13f, 0.9f, dm));
        final int px = dp(dm, 10f);
        final int py = dp(dm, 9f);
        card.setPadding(px, py, px, py);
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.topMargin = dp(dm, 8f);
        card.setLayoutParams(lp);
    }

    // R1808: 卡片内紧凑胶囊动作按钮（如存档槽「存 / 读」）
    static void styleCompactPill(Button b, boolean primary, boolean enabled,
                                 boolean dark, int fg, int accent, DisplayMetrics dm) {
        if (b == null) return;
        final int fill;
        final int stroke;
        final int textCol;
        if (!enabled) {
            fill = dark ? 0x0EFFFFFF : 0x0A0F172A;
            stroke = dark ? 0x18FFFFFF : 0x120F172A;
            textCol = (fg & 0x00FFFFFF) | 0x55000000;
        } else if (primary) {
            fill = (accent & 0x00FFFFFF) | (dark ? 0x42000000 : 0x24000000);
            stroke = (accent & 0x00FFFFFF) | 0xB0000000;
            textCol = dark ? 0xFFFFFFFF : accent;
        } else {
            fill = dark ? 0x22FFFFFF : 0x140F172A;
            stroke = dark ? 0x38FFFFFF : 0x2A0F172A;
            textCol = fg;
        }
        b.setBackground(rounded(fill, stroke, 14f, 1.0f, dm));
        b.setTextColor(textCol);
        b.setTextSize(12.5f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setAllCaps(false);
        b.setMinWidth(dp(dm, 44f));
        b.setMinimumWidth(dp(dm, 44f));
        b.setMinHeight(dp(dm, 34f));
        b.setMinimumHeight(dp(dm, 34f));
        final int px = dp(dm, 12f);
        final int py = dp(dm, 5f);
        b.setPadding(px, py, px, py);
        if (android.os.Build.VERSION.SDK_INT >= 21) {
            b.setStateListAnimator(null);
        }
    }

    // R1808: 18+ 机种独立辨识色（游戏库核心彩色徽章）
    static int coreBadgeColor(String coreId) {
        if (coreId == null) return 0xFF64748B;
        final String k = coreId.toLowerCase(java.util.Locale.US);
        if ("nds".equals(k))    return 0xFF0284C7;
        if ("gba".equals(k))    return 0xFF4F46E5;
        if ("gb".equals(k))     return 0xFF65A30D;
        if ("nes".equals(k))    return 0xFFDC2626;
        if ("sfc".equals(k))    return 0xFF7C3AED;
        if ("md".equals(k))     return 0xFF0891B2;
        if ("psx".equals(k))    return 0xFF2563EB;
        if ("n64".equals(k))    return 0xFF059669;
        if ("ss".equals(k))     return 0xFF0EA5E9;
        if ("pce".equals(k))    return 0xFFEA580C;
        if ("wsc".equals(k))    return 0xFFD97706;
        if ("ngp".equals(k))    return 0xFF0891B2;
        if ("vb".equals(k))     return 0xFFB91C1C;
        if ("psp".equals(k))    return 0xFF3730A3;
        if ("cps1".equals(k) || "cps2".equals(k)) return 0xFFDB2777;
        if ("neogeo".equals(k)) return 0xFFCA8A04;
        if ("sms".equals(k))    return 0xFF1D4ED8;
        if ("msx".equals(k))    return 0xFF0D9488;
        if ("zx".equals(k))     return 0xFF9333EA;
        if ("dos".equals(k))    return 0xFF475569;
        if ("c64".equals(k))    return 0xFF3B82F6;
        if ("java".equals(k))   return 0xFFB45309;
        if ("zip".equals(k))    return 0xFF8B5CF6;
        if ("7z".equals(k))     return 0xFF7C3AED;
        return 0xFF64748B;
    }

    // R1808: 返回与暗/浅双主题一致的原生 AlertDialog.Builder（消灭暗色模式下白框黑芯割裂感）
    static AlertDialog.Builder themedDialog(Context ctx, boolean dark) {
        if (Build.VERSION.SDK_INT >= 21) {
            return new AlertDialog.Builder(ctx, dark
                    ? android.R.style.Theme_DeviceDefault_Dialog_Alert
                    : android.R.style.Theme_DeviceDefault_Light_Dialog_Alert);
        }
        return new AlertDialog.Builder(ctx);
    }

    // R1808: 由 ROM 文件名后缀推算彩色机种徽章标签（供选卡带与扫描结果使用）
    static String extToCoreLabel(String name) {
        if (name == null) return "ROM";
        final String s = name.toLowerCase(java.util.Locale.US);
        if (s.endsWith(".zip")) return "zip";
        if (s.endsWith(".7z")) return "7z";
        if (s.endsWith(".cso")) return "psx";
        if (s.endsWith(".nds")) return "nds";
        if (s.endsWith(".gba")) return "gba";
        if (s.endsWith(".gb") || s.endsWith(".gbc")) return "gb";
        if (s.endsWith(".nes") || s.endsWith(".fds")) return "nes";
        if (s.endsWith(".sfc") || s.endsWith(".smc")) return "sfc";
        if (s.endsWith(".md") || s.endsWith(".gen") || s.endsWith(".smd")) return "md";
        if (s.endsWith(".z64") || s.endsWith(".n64") || s.endsWith(".v64")) return "n64";
        if (s.endsWith(".psx") || s.endsWith(".cue") || s.endsWith(".chd")
                || s.endsWith(".pbp") || s.endsWith(".iso") || s.endsWith(".m3u")) return "psx";
        if (s.endsWith(".pce")) return "pce";
        if (s.endsWith(".ws") || s.endsWith(".wsc")) return "wsc";
        if (s.endsWith(".ngp") || s.endsWith(".ngc")) return "ngp";
        if (s.endsWith(".vb") || s.endsWith(".vboy")) return "vb";
        if (s.endsWith(".elf") || s.endsWith(".prx") || s.endsWith(".psp")) return "psp";
        if (s.endsWith(".sms") || s.endsWith(".gg")) return "sms";
        if (s.endsWith(".msx") || s.endsWith(".rom") || s.endsWith(".mx1") || s.endsWith(".mx2")) return "msx";
        if (s.endsWith(".tap") || s.endsWith(".tzx") || s.endsWith(".sna") || s.endsWith(".z80")) return "zx";
        if (s.endsWith(".com") || s.endsWith(".exe") || s.endsWith(".img")) return "dos";
        if (s.endsWith(".prg") || s.endsWith(".d64") || s.endsWith(".crt")) return "c64";
        if (s.endsWith(".jar") || s.endsWith(".jad")) return "java";
        return "rom";
    }

    // R1808: 生成游戏库核心彩色标签徽章（NDS / GBA / SFC / MSX 等）
    static TextView makeCoreBadge(Context ctx, String coreId, DisplayMetrics dm) {
        TextView badge = new TextView(ctx);
        final String label = (coreId == null || coreId.length() == 0)
                ? "ROM" : coreId.toUpperCase(java.util.Locale.US);
        badge.setText(label);
        badge.setTextColor(0xFFFFFFFF);
        badge.setTextSize(10.5f);
        badge.setTypeface(Typeface.DEFAULT_BOLD);
        badge.setGravity(Gravity.CENTER);
        badge.setBackground(rounded(coreBadgeColor(coreId), 0x33FFFFFF, 8f, 0.8f, dm));
        final int px = dp(dm, 8f);
        final int py = dp(dm, 4f);
        badge.setPadding(px, py, px, py);
        badge.setMinWidth(dp(dm, 46f));
        return badge;
    }

    // R1873: 控制中心 3.0 —— 现代可视化胶囊拨动开关磁贴（原地刷新，不重建整页）
    static final class SwitchTile {
        LinearLayout root;
        TextView titleTv;
        TextView subTv;
        FrameLayout track;
        View thumb;
    }

    static SwitchTile makeSwitchTile(Context ctx, String title, String onSub, String offSub,
                                     boolean checked, boolean dark, int fg, int accent,
                                     DisplayMetrics dm) {
        SwitchTile st = new SwitchTile();
        LinearLayout card = new LinearLayout(ctx);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setClickable(true);
        card.setFocusable(true);
        card.setMinimumHeight(dp(dm, 50f));
        final int px = dp(dm, 10f);
        final int py = dp(dm, 8f);
        card.setPadding(px, py, px, py);

        LinearLayout textCol = new LinearLayout(ctx);
        textCol.setOrientation(LinearLayout.VERTICAL);
        TextView tvTitle = new TextView(ctx);
        tvTitle.setText(title);
        tvTitle.setTextSize(12.2f);
        tvTitle.setTypeface(Typeface.DEFAULT_BOLD);
        tvTitle.setSingleLine(false);
        tvTitle.setMaxLines(2);
        textCol.addView(tvTitle);

        TextView tvSub = new TextView(ctx);
        tvSub.setTextSize(10.5f);
        tvSub.setSingleLine(true);
        tvSub.setEllipsize(android.text.TextUtils.TruncateAt.END);
        LinearLayout.LayoutParams slp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        slp.topMargin = dp(dm, 2f);
        textCol.addView(tvSub, slp);

        LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        clp.rightMargin = dp(dm, 6f);
        card.addView(textCol, clp);

        final int trackW = dp(dm, 36f);
        final int trackH = dp(dm, 20f);
        final int thumbSz = dp(dm, 14f);
        FrameLayout track = new FrameLayout(ctx);
        final int tp = dp(dm, 3f);
        track.setPadding(tp, tp, tp, tp);
        View thumb = new View(ctx);
        FrameLayout.LayoutParams tlp = new FrameLayout.LayoutParams(thumbSz, thumbSz,
                (checked ? Gravity.RIGHT : Gravity.LEFT) | Gravity.CENTER_VERTICAL);
        track.addView(thumb, tlp);
        card.addView(track, new LinearLayout.LayoutParams(trackW, trackH));

        st.root = card;
        st.titleTv = tvTitle;
        st.subTv = tvSub;
        st.track = track;
        st.thumb = thumb;
        updateSwitchTile(st, checked, onSub, offSub, dark, fg, accent, dm);
        return st;
    }

    static void updateSwitchTile(SwitchTile st, boolean checked, String onSub, String offSub,
                                 boolean dark, int fg, int accent, DisplayMetrics dm) {
        if (st == null || st.root == null) return;
        final int cardFill = checked
                ? ((accent & 0x00FFFFFF) | (dark ? 0x2A000000 : 0x1A000000))
                : (dark ? 0x16FFFFFF : 0x0B0F172A);
        final int cardStroke = checked
                ? ((accent & 0x00FFFFFF) | (dark ? 0x99000000 : 0x88000000))
                : (dark ? 0x20FFFFFF : 0x180F172A);
        st.root.setBackground(rounded(cardFill, cardStroke, 12f, checked ? 1.1f : 0.85f, dm));
        st.titleTv.setTextColor(fg);
        st.subTv.setText(checked ? onSub : offSub);
        st.subTv.setTextColor(checked ? accent : ((fg & 0x00FFFFFF) | 0x99000000));
        final int trackFill = checked ? accent : (dark ? 0x44FFFFFF : 0x330F172A);
        final int trackStroke = checked ? accent : (dark ? 0x33FFFFFF : 0x220F172A);
        st.track.setBackground(rounded(trackFill, trackStroke, 10f, 0.7f, dm));
        final int thumbColor = checked ? 0xFFFFFFFF : (dark ? 0xFFE2E8F0 : 0xFFFFFFFF);
        st.thumb.setBackground(rounded(thumbColor, 0x22000000, 8f, 0.5f, dm));
        ViewGroup.LayoutParams raw = st.thumb.getLayoutParams();
        if (raw instanceof FrameLayout.LayoutParams) {
            FrameLayout.LayoutParams tlp = (FrameLayout.LayoutParams) raw;
            tlp.gravity = (checked ? Gravity.RIGHT : Gravity.LEFT) | Gravity.CENTER_VERTICAL;
            st.thumb.setLayoutParams(tlp);
        }
        st.root.setContentDescription(st.titleTv.getText() + " " + (checked ? onSub : offSub));
    }

    // R1873: 顶部 4 格高频主动作磁贴（继续/暂停、倍速、存档槽、倒带）
    static void styleQuickTile(Button b, boolean active, boolean dark, int fg, int accent,
                               DisplayMetrics dm) {
        if (b == null) return;
        final int fill = active
                ? ((accent & 0x00FFFFFF) | (dark ? 0x48000000 : 0x2A000000))
                : (dark ? 0x20FFFFFF : 0x100F172A);
        final int stroke = active
                ? ((accent & 0x00FFFFFF) | 0xCC000000)
                : (dark ? 0x2AFFFFFF : 0x1E0F172A);
        b.setBackground(rounded(fill, stroke, 12f, active ? 1.2f : 0.9f, dm));
        b.setTextColor(active ? (dark ? 0xFFFFFFFF : accent) : fg);
        b.setTextSize(11.8f);
        b.setTypeface(Typeface.DEFAULT_BOLD);
        b.setAllCaps(false);
        b.setSingleLine(false);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(dp(dm, 46f));
        b.setMinimumHeight(dp(dm, 46f));
        final int px = dp(dm, 4f);
        final int py = dp(dm, 6f);
        b.setPadding(px, py, px, py);
        if (Build.VERSION.SDK_INT >= 21) {
            b.setStateListAnimator(null);
        }
    }

    // R1873: 紧凑微胶囊按钮（4 格微型动作条 / 1 行触摸校准微调）
    static void styleMicroChip(Button b, boolean active, boolean dark, int fg, int accent,
                               DisplayMetrics dm) {
        if (b == null) return;
        final int fill = active
                ? ((accent & 0x00FFFFFF) | (dark ? 0x42000000 : 0x26000000))
                : (dark ? 0x1AFFFFFF : 0x0D0F172A);
        final int stroke = active
                ? ((accent & 0x00FFFFFF) | 0xB8000000)
                : (dark ? 0x26FFFFFF : 0x1B0F172A);
        b.setBackground(rounded(fill, stroke, 10f, 0.9f, dm));
        b.setTextColor(active ? (dark ? 0xFFFFFFFF : accent) : fg);
        b.setTextSize(11.3f);
        b.setTypeface(active ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        b.setAllCaps(false);
        b.setSingleLine(false);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(dp(dm, 34f));
        b.setMinimumHeight(dp(dm, 34f));
        final int px = dp(dm, 4f);
        final int py = dp(dm, 5f);
        b.setPadding(px, py, px, py);
        if (Build.VERSION.SDK_INT >= 21) {
            b.setStateListAnimator(null);
        }
    }

    // R1873: 分页 Segmented Tab 按钮
    static void styleTabPill(Button b, boolean selected, boolean dark, int fg, int accent,
                             DisplayMetrics dm) {
        if (b == null) return;
        final int fill = selected ? accent : 0x00000000;
        final int stroke = selected ? accent : 0x00000000;
        b.setBackground(rounded(fill, stroke, 10f, 0f, dm));
        b.setTextColor(selected ? (dark ? 0xFF061018 : 0xFFFFFFFF) : ((fg & 0x00FFFFFF) | 0xCC000000));
        b.setTextSize(12.2f);
        b.setTypeface(selected ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        b.setAllCaps(false);
        b.setSingleLine(true);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(dp(dm, 34f));
        b.setMinimumHeight(dp(dm, 34f));
        final int px = dp(dm, 4f);
        final int py = dp(dm, 5f);
        b.setPadding(px, py, px, py);
        if (Build.VERSION.SDK_INT >= 21) {
            b.setStateListAnimator(null);
        }
    }

    // R1873: 分段直选胶囊与滤镜芯片（当前选中高亮描边）
    static void styleSegmentPill(Button b, boolean selected, boolean dark, int fg, int accent,
                                 DisplayMetrics dm) {
        if (b == null) return;
        final int fill = selected
                ? ((accent & 0x00FFFFFF) | (dark ? 0x46000000 : 0x26000000))
                : (dark ? 0x16FFFFFF : 0x0B0F172A);
        final int stroke = selected
                ? ((accent & 0x00FFFFFF) | 0xCC000000)
                : (dark ? 0x20FFFFFF : 0x160F172A);
        b.setBackground(rounded(fill, stroke, 10f, selected ? 1.15f : 0.8f, dm));
        b.setTextColor(selected ? (dark ? 0xFFFFFFFF : accent) : fg);
        b.setTextSize(11.5f);
        b.setTypeface(selected ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
        b.setAllCaps(false);
        b.setSingleLine(false);
        b.setGravity(Gravity.CENTER);
        b.setMinHeight(dp(dm, 34f));
        b.setMinimumHeight(dp(dm, 34f));
        final int px = dp(dm, 6f);
        final int py = dp(dm, 6f);
        b.setPadding(px, py, px, py);
        if (Build.VERSION.SDK_INT >= 21) {
            b.setStateListAnimator(null);
        }
    }
}
