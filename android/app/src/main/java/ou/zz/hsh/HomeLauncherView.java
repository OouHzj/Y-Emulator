package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.text.Editable;
import android.text.InputType;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Set;

// R1847: Switch / Eden 风格独立全屏选游戏大厅与游戏库 2.0（横屏 Switch 大封面陈列 / 竖屏 Eden 双列封面流、自主横竖屏切换、离线封面与时长统计，零块注释）
final class HomeLauncherView extends FrameLayout {

    static final int REQ_IMPORT_COVER = 7401;

    static final class GameCard {
        final String path;
        final String coreId;
        final String title;
        final long lastPlayedMs;
        final int playCount;
        final boolean favorite;
        final String key;

        GameCard(String path, String coreId, String title, long lastPlayedMs,
                 int playCount, boolean favorite, String key) {
            this.path = path;
            this.coreId = coreId != null ? coreId : "";
            this.title = (title != null && title.length() > 0) ? title : path;
            this.lastPlayedMs = lastPlayedMs;
            this.playCount = playCount;
            this.favorite = favorite;
            this.key = key;
        }
    }

    interface Host {
        Activity activity();
        File filesDir();
        ThemePaletteHelper.Colors themeColors();
        String t(String cn);
        void toast(String m);
        int currentOrientationMode();        // 0=横屏 1=竖屏
        void onSwitchOrientation(int mode);  // 0=横屏 1=竖屏
        void onToggleTheme();
        void onPickFile();
        void onScanFolder();
        void onOpenBackup();
        void onOpenQuickSettings();
        boolean startupIntroEnabled();
        void onToggleStartupIntro();
        void onStartGame(String path, String title);
        List<GameCard> loadGameCards();
        boolean toggleFavorite(String path);
        void removeGame(String path, String title);
        int removeGamesBatch(List<String> paths);
        String lastRomPath();
        String gameKeyFor(String coreId, String path);
    }

    private final Host host;
    private final Map<String, Long> playSeconds = new HashMap<String, Long>();
    private final Map<String, Bitmap> coverCache = new HashMap<String, Bitmap>();
    private final Map<String, String> discBadgeCache = new HashMap<String, String>();
    private String activeTab = "all";       // all / fav / recent / core:<id>
    private String searchQuery = "";
    private int sortMode = 0;               // R1890: 0=最近优先 1=游玩时长 2=按名称 3=按平台
    private boolean landGridMode = false;   // 横屏默认 Switch 横向大封面陈列，可一键切网格
    private String pendingCoverKey = null;

    private LinearLayout contentHost = null;
    private ScrollView bodyScroll = null;
    private HorizontalScrollView activeRailScroll = null;
    private EditText searchBox = null;
    private Button clearSearchBtn = null;
    private TextView countTv = null;
    private Button orientBtn = null;
    private Button viewModeBtn = null;
    // R1849: 物理手柄在大厅内的焦点导航状态
    private final List<GameCard> shownCards = new ArrayList<GameCard>();
    private final List<View> cardViews = new ArrayList<View>();
    private final List<String> tabOrder = new ArrayList<String>();
    private int focusedIdx = 0;
    private int currentGridCols = 2;
    private boolean currentIsCarousel = false;

    HomeLauncherView(Activity act, Host host) {
        super(act);
        this.host = host;
        setClickable(true);
        setFocusable(true);
        loadPlaytimeMap();
        rebuildChrome();
    }

    private File coverDir() {
        File d = new File(host.filesDir(), "covers");
        if (!d.exists()) d.mkdirs();
        return d;
    }

    private File coverFile(String key) {
        return new File(coverDir(), sanitizeKey(key) + ".png");
    }

    private File customMarkerFile(String key) {
        return new File(coverDir(), sanitizeKey(key) + ".custom");
    }

    private File playtimeFile() {
        return new File(coverDir(), "playtime.cfg");
    }

    private static String sanitizeKey(String raw) {
        if (raw == null || raw.length() == 0) return "game";
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < raw.length() && sb.length() < 56; i++) {
            char c = raw.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                    || (c >= '0' && c <= '9') || c == '_' || c == '-') {
                sb.append(c);
            }
        }
        return sb.length() > 0 ? sb.toString() : "game";
    }

    private void loadPlaytimeMap() {
        playSeconds.clear();
        File f = playtimeFile();
        if (!f.exists()) return;
        BufferedReader br = null;
        try {
            br = new BufferedReader(new InputStreamReader(new FileInputStream(f), StandardCharsets.UTF_8));
            String ln;
            while ((ln = br.readLine()) != null) {
                int eq = ln.indexOf('=');
                if (eq <= 0) continue;
                String k = ln.substring(0, eq).trim();
                try {
                    long sec = Long.parseLong(ln.substring(eq + 1).trim());
                    if (sec > 0L) playSeconds.put(k, Long.valueOf(sec));
                } catch (Throwable ignored) { }
            }
        } catch (Throwable ignored) {
        } finally {
            try { if (br != null) br.close(); } catch (Throwable ignored) { }
        }
    }

    void recordPlaySeconds(String key, long deltaSec) {
        if (key == null || key.length() == 0 || deltaSec <= 0L) return;
        String sk = sanitizeKey(key);
        Long prev = playSeconds.get(sk);
        long total = (prev != null ? prev.longValue() : 0L) + deltaSec;
        playSeconds.put(sk, Long.valueOf(total));
        StringBuilder sb = new StringBuilder();
        for (Map.Entry<String, Long> e : playSeconds.entrySet()) {
            sb.append(e.getKey()).append('=').append(e.getValue().longValue()).append('\n');
        }
        File dst = playtimeFile();
        File tmp = new File(coverDir(), "playtime.cfg.tmp");
        FileOutputStream fos = null;
        try {
            fos = new FileOutputStream(tmp);
            fos.write(sb.toString().getBytes(StandardCharsets.UTF_8));
            fos.flush();
            fos.close();
            fos = null;
            if (dst.exists()) dst.delete();
            tmp.renameTo(dst);
        } catch (Throwable ignored) {
            try { tmp.delete(); } catch (Throwable ig2) { }
        } finally {
            try { if (fos != null) fos.close(); } catch (Throwable ignored) { }
        }
    }

    // R1893: 抽样检测过场纯黑帧，避免黑屏自动截图覆盖精美大厅游戏封面
    static boolean isMostlyBlackBitmap(Bitmap bmp) {
        if (bmp == null || bmp.isRecycled()) return true;
        final int w = bmp.getWidth(), h = bmp.getHeight();
        if (w <= 0 || h <= 0) return true;
        int lit = 0;
        for (int gy = 0; gy < 8; gy++) {
            final int py = Math.min(h - 1, (gy * 2 + 1) * h / 16);
            for (int gx = 0; gx < 8; gx++) {
                final int px = Math.min(w - 1, (gx * 2 + 1) * w / 16);
                final int c = bmp.getPixel(px, py);
                final int lum = ((c >> 16) & 0xFF) + ((c >> 8) & 0xFF) + (c & 0xFF);
                if (lum > 48) {
                    lit++;
                    if (lit >= 4) return false;
                }
            }
        }
        return true;
    }

    void saveCapturedCover(String key, Bitmap bmp, boolean overwriteCustom) {
        if (key == null || key.length() == 0 || bmp == null) return;
        if (!overwriteCustom && isMostlyBlackBitmap(bmp)) return;
        String sk = sanitizeKey(key);
        if (!overwriteCustom && customMarkerFile(sk).exists()) return;
        File dst = coverFile(sk);
        File tmp = new File(coverDir(), sk + ".png.tmp");
        FileOutputStream fos = null;
        try {
            fos = new FileOutputStream(tmp);
            bmp.compress(Bitmap.CompressFormat.PNG, 92, fos);
            fos.flush();
            fos.close();
            fos = null;
            if (dst.exists()) dst.delete();
            if (tmp.renameTo(dst)) {
                coverCache.remove(sk);
                if (overwriteCustom) {
                    try { new FileOutputStream(customMarkerFile(sk)).close(); } catch (Throwable ignored) { }
                }
            }
        } catch (Throwable ignored) {
            try { tmp.delete(); } catch (Throwable ig2) { }
        } finally {
            try { if (fos != null) fos.close(); } catch (Throwable ignored) { }
        }
    }

    void handleCoverImportUri(final Uri uri) {
        final String key = pendingCoverKey;
        pendingCoverKey = null;
        if (uri == null || key == null || key.length() == 0) return;
        host.toast(host.t("正在设置游戏封面…"));
        new Thread(new Runnable() {
            @Override public void run() {
                String err = null;
                try {
                    BitmapFactory.Options bo = new BitmapFactory.Options();
                    bo.inJustDecodeBounds = true;
                    InputStream i1 = host.activity().getContentResolver().openInputStream(uri);
                    if (i1 == null) err = "open failed";
                    else {
                        try { BitmapFactory.decodeStream(i1, null, bo); } finally { i1.close(); }
                    }
                    if (err == null && bo.outWidth > 0 && bo.outHeight > 0) {
                        int sample = 1;
                        while ((bo.outWidth / sample) > 1024 || (bo.outHeight / sample) > 1024) sample *= 2;
                        BitmapFactory.Options op = new BitmapFactory.Options();
                        op.inSampleSize = sample;
                        InputStream i2 = host.activity().getContentResolver().openInputStream(uri);
                        Bitmap raw = null;
                        if (i2 != null) {
                            try { raw = BitmapFactory.decodeStream(i2, null, op); } finally { i2.close(); }
                        }
                        if (raw != null) {
                            int w = raw.getWidth(), h = raw.getHeight();
                            Bitmap fin = raw;
                            if (w > 512 || h > 512) {
                                float sc = Math.min(512f / w, 512f / h);
                                fin = Bitmap.createScaledBitmap(raw, Math.max(1, Math.round(w * sc)),
                                        Math.max(1, Math.round(h * sc)), true);
                            }
                            saveCapturedCover(key, fin, true);
                            if (fin != raw) fin.recycle();
                            raw.recycle();
                        } else {
                            err = "decode failed";
                        }
                    }
                } catch (Throwable e) {
                    err = String.valueOf(e.getMessage());
                }
                final String finalErr = err;
                host.activity().runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (finalErr != null) {
                            host.toast(host.t("封面导入失败：") + finalErr);
                        } else {
                            host.toast(host.t("已更新游戏封面"));
                            refresh();
                        }
                    }
                });
            }
        }, "y-cover-import").start();
    }

    private void launchCoverPicker(String key) {
        pendingCoverKey = key;
        try {
            Intent it = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            it.addCategory(Intent.CATEGORY_OPENABLE);
            it.setType("image/" + "*");
            host.activity().startActivityForResult(it, REQ_IMPORT_COVER);
        } catch (Throwable e) {
            pendingCoverKey = null;
            host.toast(host.t("无法打开图片选择器：") + e.getMessage());
        }
    }

    boolean handleBackPressed() {
        if (searchQuery.length() > 0) {
            searchQuery = "";
            if (searchBox != null) searchBox.setText("");
            refreshContent();
            return true;
        }
        if (!"all".equals(activeTab)) {
            activeTab = "all";
            refreshContent();
            return true;
        }
        return false;
    }

    // R1849: 物理蓝牙/USB 手柄在 Switch / Eden 选游戏大厅内全向导航（十字键/左摇杆移动焦点、A/确认启动、L/R 切分类、X 收藏、Y 管理）
    boolean onHubKeyDown(int keyCode) {
        if (keyCode == KeyEvent.KEYCODE_BUTTON_L1 || keyCode == KeyEvent.KEYCODE_BUTTON_R1) {
            if (tabOrder.size() > 1) {
                int idx = tabOrder.indexOf(activeTab);
                if (idx < 0) idx = 0;
                int step = (keyCode == KeyEvent.KEYCODE_BUTTON_R1) ? 1 : -1;
                activeTab = tabOrder.get((idx + step + tabOrder.size()) % tabOrder.size());
                focusedIdx = 0;
                refreshContent();
            }
            return true;
        }
        if (shownCards.isEmpty()) return false;
        if (focusedIdx < 0 || focusedIdx >= shownCards.size()) focusedIdx = 0;

        if (keyCode == KeyEvent.KEYCODE_BUTTON_A || keyCode == KeyEvent.KEYCODE_ENTER
                || keyCode == KeyEvent.KEYCODE_DPAD_CENTER) {
            GameCard c = shownCards.get(focusedIdx);
            host.onStartGame(c.path, c.title);
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_BUTTON_X) {
            GameCard c = shownCards.get(focusedIdx);
            host.toggleFavorite(c.path);
            refreshContent();
            return true;
        }
        if (keyCode == KeyEvent.KEYCODE_BUTTON_Y || keyCode == KeyEvent.KEYCODE_BUTTON_START) {
            GameCard c = shownCards.get(focusedIdx);
            showCardOptionsDialog(host.activity(), c);
            return true;
        }

        int dir = -1;
        if (keyCode == KeyEvent.KEYCODE_DPAD_LEFT) dir = 0;
        else if (keyCode == KeyEvent.KEYCODE_DPAD_RIGHT) dir = 1;
        else if (keyCode == KeyEvent.KEYCODE_DPAD_UP) dir = 2;
        else if (keyCode == KeyEvent.KEYCODE_DPAD_DOWN) dir = 3;
        if (dir < 0) return false;

        int next = moveFocusIndex(focusedIdx, shownCards.size(), currentGridCols, dir, currentIsCarousel);
        if (next != focusedIdx && next >= 0 && next < shownCards.size()) {
            focusedIdx = next;
            updateCardFocusVisuals();
            scrollFocusedCardIntoView();
        }
        return true;
    }

    private static int moveFocusIndex(int cur, int count, int cols, int dir, boolean carousel) {
        if (count <= 0) return -1;
        if (cur < 0) return 0;
        if (cur >= count) cur = count - 1;
        if (cols < 1) cols = 1;
        if (carousel) {
            if (dir == 0) return cur > 0 ? cur - 1 : 0;
            if (dir == 1) return (cur + 1 < count) ? cur + 1 : count - 1;
            return cur;
        }
        if (dir == 0) return cur > 0 ? cur - 1 : 0;
        if (dir == 1) return (cur + 1 < count) ? cur + 1 : count - 1;
        if (dir == 2) return cur >= cols ? cur - cols : cur;
        if (dir == 3) {
            if (cur + cols < count) return cur + cols;
            if ((cur / cols) < ((count - 1) / cols)) return count - 1;
        }
        return cur;
    }

    private void updateCardFocusVisuals() {
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = host.activity().getResources().getDisplayMetrics();
        final boolean dark = th.dark;
        final String lastPath = host.lastRomPath();
        for (int i = 0; i < cardViews.size() && i < shownCards.size(); i++) {
            View v = cardViews.get(i);
            GameCard card = shownCards.get(i);
            boolean focused = (i == focusedIdx);
            boolean isLast = (lastPath != null && lastPath.equals(card.path));
            GradientDrawable cardBg = new GradientDrawable();
            cardBg.setColor(dark ? 0xFF17202D : 0xFFFFFFFF);
            cardBg.setCornerRadius(UiStyle.dp(dm, 14f));
            if (focused) {
                cardBg.setStroke(UiStyle.dp(dm, 3.0f), th.accent);
            } else if (isLast) {
                cardBg.setStroke(UiStyle.dp(dm, 1.8f), (th.accent & 0x00FFFFFF) | 0x99000000);
            } else {
                cardBg.setStroke(UiStyle.dp(dm, 1.0f), dark ? 0x2A94A3B8 : 0x220F172A);
            }
            v.setBackground(cardBg);
        }
    }

    private void scrollFocusedCardIntoView() {
        if (focusedIdx < 0 || focusedIdx >= cardViews.size()) return;
        final View target = cardViews.get(focusedIdx);
        target.post(new Runnable() {
            @Override public void run() {
                if (currentIsCarousel && activeRailScroll != null) {
                    int cx = target.getLeft() - Math.max(0, (activeRailScroll.getWidth() - target.getWidth()) / 2);
                    activeRailScroll.smoothScrollTo(Math.max(0, cx), 0);
                } else if (bodyScroll != null) {
                    int y = target.getTop();
                    View p = (target.getParent() instanceof View) ? (View) target.getParent() : null;
                    while (p != null && p != bodyScroll) {
                        y += p.getTop();
                        p = (p.getParent() instanceof View) ? (View) p.getParent() : null;
                    }
                    int cy = y - Math.max(0, (bodyScroll.getHeight() - target.getHeight()) / 3);
                    bodyScroll.smoothScrollTo(0, Math.max(0, cy));
                }
            }
        });
    }

    private static boolean isHmdsTestEntry(GameCard card) {
        if (card == null) return false;
        String t = card.title != null ? card.title.trim().toLowerCase(Locale.US) : "";
        if (t.startsWith("hmds")) return true;
        String p = card.path != null ? card.path : "";
        int s1 = p.lastIndexOf('/');
        int s2 = p.lastIndexOf('\\');
        int cut = Math.max(s1, s2);
        String base = (cut >= 0 && cut + 1 < p.length()) ? p.substring(cut + 1) : p;
        return base.toLowerCase(Locale.US).startsWith("hmds");
    }

    // R1849 / R1885: 现代大厅整理卡片弹窗（原位 SwitchTile 开屏动画开关 + 3 张整理卡片，零纯文字列表）
    private void showCleanupDialog() {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final List<GameCard> all = host.loadGameCards();
        final List<String> hmdsPaths = new ArrayList<String>();
        final List<String> deadPaths = new ArrayList<String>();
        final List<String> allPaths = new ArrayList<String>();
        for (int i = 0; i < all.size(); i++) {
            GameCard c = all.get(i);
            allPaths.add(c.path);
            if (isHmdsTestEntry(c)) hmdsPaths.add(c.path);
            if (c.path == null || c.path.length() == 0 || !new File(c.path).exists()) {
                deadPaths.add(c.path);
            }
        }
        final LinearLayout box = DialogsHelper.makeSurface(act, th.dark, th.bg);
        final AlertDialog[] holder = new AlertDialog[1];

        final UiStyle.SwitchTile introTile = UiStyle.makeSwitchTile(
                act, host.t("启动开屏动画"),
                host.t("冷启动时展示欢迎开屏"),
                host.t("已关闭，冷启动直达游戏大厅"),
                host.startupIntroEnabled(), th.dark, th.fg, th.accent, dm);
        introTile.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                host.onToggleStartupIntro();
                UiStyle.updateSwitchTile(introTile, host.startupIntroEnabled(),
                        host.t("冷启动时展示欢迎开屏"),
                        host.t("已关闭，冷启动直达游戏大厅"),
                        th.dark, th.fg, th.accent, dm);
            }
        });
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tlp.bottomMargin = UiStyle.dp(dm, 10f);
        box.addView(introTile.root, tlp);

        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "nds",
                String.valueOf(hmdsPaths.size()),
                host.t("清理 hmds 开头测试条目"),
                host.t("仅移除自动测试生成的临时条目，不影响你的游戏"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        if (hmdsPaths.isEmpty()) {
                            host.toast(host.t("未发现 hmds 开头的条目"));
                            return;
                        }
                        int n = host.removeGamesBatch(hmdsPaths);
                        host.toast(host.t("已清理测试条目：") + n);
                        refreshContent();
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "gba",
                String.valueOf(deadPaths.size()),
                host.t("清理已失效 / 不存在条目"),
                host.t("移除本机已删除或移动路径的失效卡片"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        if (deadPaths.isEmpty()) {
                            host.toast(host.t("没有发现已失效的游戏条目"));
                            return;
                        }
                        int n = host.removeGamesBatch(deadPaths);
                        host.toast(host.t("已清理失效条目：") + n);
                        refreshContent();
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "psx",
                String.valueOf(allPaths.size()),
                host.t("清空游戏库列表（不删本机文件）"),
                host.t("仅重置大厅记录，手机里的卡带与存档均完好保留"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        if (allPaths.isEmpty()) {
                            host.toast(host.t("游戏库已经是空的"));
                            return;
                        }
                        UiStyle.themedDialog(act, th.dark)
                                .setTitle(host.t("清空游戏库列表"))
                                .setView(DialogsHelper.makeMessageBody(act, th.dark, th.bg, th.fg, th.accent,
                                        host.t("确定清空大厅内的全部条目吗？仅清除列表记录，不会删除手机里的卡带文件与存档。")))
                                .setPositiveButton(host.t("确定清空"), new DialogInterface.OnClickListener() {
                                    @Override public void onClick(DialogInterface d2, int w2) {
                                        int n = host.removeGamesBatch(allPaths);
                                        host.toast(host.t("已清空游戏库条目：") + n);
                                        refreshContent();
                                    }
                                })
                                .setNegativeButton(host.t("取消"), null)
                                .show();
                    }
                }));

        holder[0] = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("整理游戏大厅"))
                .setView(DialogsHelper.wrapScroll(act, th.bg, box))
                .setNegativeButton(host.t("关闭"), null)
                .create();
        holder[0].show();
    }

    void onOrientationOrThemeChanged() {
        rebuildChrome();
        refreshContent();
    }

    void refresh() {
        rebuildChrome();
        refreshContent();
    }

    private boolean isLandscapeLayout() {
        DisplayMetrics dm = getResources().getDisplayMetrics();
        int w = getWidth() > 0 ? getWidth() : dm.widthPixels;
        int h = getHeight() > 0 ? getHeight() : dm.heightPixels;
        return w > h;
    }

    private void rebuildChrome() {
        removeAllViews();
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final boolean dark = th.dark;
        final boolean land = isLandscapeLayout();
        final int pageBg = dark ? 0xFF10151D : 0xFFEEF2F7;
        final int barBg = dark ? 0xFF171E2A : 0xFFFFFFFF;
        final int fg = dark ? 0xFFF1F5F9 : 0xFF0F172A;
        final int subFg = dark ? 0xFF94A3B8 : 0xFF475569;

        setBackgroundColor(pageBg);

        LinearLayout shell = new LinearLayout(act);
        shell.setOrientation(LinearLayout.VERTICAL);

        // ---- 顶部 Switch / Eden 风格状态与工具栏 ----
        LinearLayout topBar = new LinearLayout(act);
        topBar.setOrientation(LinearLayout.HORIZONTAL);
        topBar.setGravity(Gravity.CENTER_VERTICAL);
        topBar.setBackgroundColor(barBg);
        int hPad = UiStyle.dp(dm, land ? 16f : 12f);
        int vPad = UiStyle.dp(dm, land ? 8f : 10f);
        topBar.setPadding(hPad, vPad, hPad, vPad);

        // R1857: 标题栏左侧升级为精确矢量青绿六环交织徽标（Logo Teal Optimized）
        View brand = StartupIntroView.createBrandBadgeView(
                act, dark ? 0xFF0B1920 : 0xFFE6F6F3, 0xFF168B7B, UiStyle.dp(dm, 10f));
        int bSz = UiStyle.dp(dm, 34f);
        topBar.addView(brand, new LinearLayout.LayoutParams(bSz, bSz));

        LinearLayout titleCol = new LinearLayout(act);
        titleCol.setOrientation(LinearLayout.VERTICAL);
        titleCol.setPadding(UiStyle.dp(dm, 10f), 0, UiStyle.dp(dm, 8f), 0);
        TextView appTitle = new TextView(act);
        appTitle.setText(host.t("游戏大厅"));
        appTitle.setTextColor(fg);
        appTitle.setTextSize(land ? 15f : 16f);
        appTitle.setTypeface(Typeface.DEFAULT_BOLD);
        titleCol.addView(appTitle);

        countTv = new TextView(act);
        countTv.setTextColor(subFg);
        countTv.setTextSize(11f);
        titleCol.addView(countTv);
        topBar.addView(titleCol, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        HorizontalScrollView actScroll = new HorizontalScrollView(act);
        actScroll.setHorizontalScrollBarEnabled(false);
        actScroll.setOverScrollMode(OVER_SCROLL_NEVER);
        LinearLayout actBar = new LinearLayout(act);
        actBar.setOrientation(LinearLayout.HORIZONTAL);
        actBar.setGravity(Gravity.CENTER_VERTICAL);
        actScroll.addView(actBar, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        // 自主选择横屏 / 竖屏按钮（顶部最醒目高亮胶囊）
        final int curOrient = host.currentOrientationMode();
        orientBtn = makeBarPill(act,
                curOrient == 1 ? host.t("⇄ 切横屏") : host.t("⇄ 切竖屏"),
                true, dark, fg, th.accent, dm);
        orientBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                host.onSwitchOrientation(host.currentOrientationMode() == 1 ? 0 : 1);
            }
        });
        actBar.addView(orientBtn);

        if (land) {
            viewModeBtn = makeBarPill(act,
                    landGridMode ? host.t("横滑") : host.t("网格"),
                    false, dark, fg, th.accent, dm);
            viewModeBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    landGridMode = !landGridMode;
                    rebuildChrome();
                    refreshContent();
                }
            });
            addBarGap(actBar, viewModeBtn, dm);
        }

        Button impBtn = makeBarPill(act, host.t("+ 导入"), false, dark, fg, th.accent, dm);
        impBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { host.onPickFile(); }
        });
        addBarGap(actBar, impBtn, dm);

        Button scanBtn = makeBarPill(act, host.t("扫目录"), false, dark, fg, th.accent, dm);
        scanBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { host.onScanFolder(); }
        });
        addBarGap(actBar, scanBtn, dm);

        if (land) {
            Button qsBtn = makeBarPill(act, host.t("快捷设置"), false, dark, fg, th.accent, dm);
            qsBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onOpenQuickSettings(); }
            });
            addBarGap(actBar, qsBtn, dm);

            Button thBtn = makeBarPill(act, host.t(dark ? "浅色" : "深色"), false, dark, fg, th.accent, dm);
            thBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onToggleTheme(); }
            });
            addBarGap(actBar, thBtn, dm);

            Button bkBtn = makeBarPill(act, host.t("备份"), false, dark, fg, th.accent, dm);
            bkBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onOpenBackup(); }
            });
            addBarGap(actBar, bkBtn, dm);

            Button clBtn = makeBarPill(act, host.t("整理"), false, dark, fg, th.accent, dm);
            clBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { showCleanupDialog(); }
            });
            addBarGap(actBar, clBtn, dm);
        }

        topBar.addView(actScroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        shell.addView(topBar, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        // 竖屏第二行：搜索框 + 深浅主题 + 备份
        LinearLayout searchStrip = new LinearLayout(act);
        searchStrip.setOrientation(LinearLayout.HORIZONTAL);
        searchStrip.setGravity(Gravity.CENTER_VERTICAL);
        searchStrip.setPadding(hPad, UiStyle.dp(dm, 6f), hPad, UiStyle.dp(dm, 4f));

        searchBox = new EditText(act);
        searchBox.setHint(host.t("搜索游戏名或机种（NDS / GBA / PS1…）"));
        searchBox.setText(searchQuery);
        searchBox.setSingleLine(true);
        searchBox.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        searchBox.setTextColor(fg);
        searchBox.setHintTextColor(subFg);
        searchBox.setTextSize(13f);
        searchBox.setPadding(UiStyle.dp(dm, 12f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 12f), UiStyle.dp(dm, 6f));
        GradientDrawable sbBg = new GradientDrawable();
        sbBg.setColor(dark ? 0xFF1A2332 : 0xFFFFFFFF);
        sbBg.setCornerRadius(UiStyle.dp(dm, 18f));
        sbBg.setStroke(UiStyle.dp(dm, 1f), dark ? 0x3394A3B8 : 0x330F172A);
        searchBox.setBackground(sbBg);
        searchBox.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s, int a, int b, int c) { }
            @Override public void onTextChanged(CharSequence s, int a, int b, int c) { }
            @Override public void afterTextChanged(Editable s) {
                String q = s != null ? s.toString().trim() : "";
                if (clearSearchBtn != null) {
                    clearSearchBtn.setVisibility(q.length() > 0 ? View.VISIBLE : View.GONE);
                }
                if (!q.equals(searchQuery)) {
                    searchQuery = q;
                    refreshContent();
                }
            }
        });
        searchStrip.addView(searchBox, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        // R1890: 搜索框一键清除快捷按钮（有输入自动显现，清空即原位恢复全列表）
        clearSearchBtn = makeBarPill(act, "✕", false, dark, fg, th.accent, dm);
        clearSearchBtn.setVisibility(searchQuery.length() > 0 ? View.VISIBLE : View.GONE);
        clearSearchBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                searchQuery = "";
                if (searchBox != null) searchBox.setText("");
                clearSearchBtn.setVisibility(View.GONE);
                refreshContent();
            }
        });
        addBarGap(searchStrip, clearSearchBtn, dm);

        if (!land) {
            Button qsBtn = makeBarPill(act, host.t("快捷设置"), false, dark, fg, th.accent, dm);
            qsBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onOpenQuickSettings(); }
            });
            addBarGap(searchStrip, qsBtn, dm);

            Button thBtn = makeBarPill(act, host.t(dark ? "浅色" : "深色"), false, dark, fg, th.accent, dm);
            thBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onToggleTheme(); }
            });
            addBarGap(searchStrip, thBtn, dm);

            Button bkBtn = makeBarPill(act, host.t("备份"), false, dark, fg, th.accent, dm);
            bkBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { host.onOpenBackup(); }
            });
            addBarGap(searchStrip, bkBtn, dm);

            Button clBtn = makeBarPill(act, host.t("整理"), false, dark, fg, th.accent, dm);
            clBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { showCleanupDialog(); }
            });
            addBarGap(searchStrip, clBtn, dm);
        }
        shell.addView(searchStrip, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        contentHost = new LinearLayout(act);
        contentHost.setOrientation(LinearLayout.VERTICAL);
        bodyScroll = new ScrollView(act);
        bodyScroll.setFillViewport(true);
        bodyScroll.addView(contentHost, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        shell.addView(bodyScroll, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, 0, 1f));

        addView(shell, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
    }

    private void addBarGap(LinearLayout bar, View v, DisplayMetrics dm) {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.leftMargin = UiStyle.dp(dm, 6f);
        bar.addView(v, lp);
    }

    private Button makeBarPill(Activity act, String label, boolean primary,
                               boolean dark, int fg, int accent, DisplayMetrics dm) {
        Button b = new Button(act);
        b.setText(label);
        UiStyle.styleCompactPill(b, primary, true, dark, fg, accent, dm);
        b.setMinimumHeight(UiStyle.dp(dm, 32f));
        b.setMinHeight(UiStyle.dp(dm, 32f));
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        int hp = UiStyle.dp(dm, 10f);
        int vp = UiStyle.dp(dm, 4f);
        b.setPadding(hp, vp, hp, vp);
        return b;
    }

    private void refreshContent() {
        if (contentHost == null) return;
        contentHost.removeAllViews();

        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final boolean dark = th.dark;
        final boolean land = isLandscapeLayout();
        final int fg = dark ? 0xFFF1F5F9 : 0xFF0F172A;
        final int subFg = dark ? 0xFF94A3B8 : 0xFF475569;
        final int hPad = UiStyle.dp(dm, land ? 16f : 12f);

        final List<GameCard> all = host.loadGameCards();
        if (countTv != null) {
            countTv.setText(all.size() + host.t(" 款游戏 · 18+ 机种就绪"));
        }

        // ---- 筛选胶囊条（全部 / ★ 收藏 / 最近 + 动态机种芯片）----
        Set<String> presentCores = new LinkedHashSet<String>();
        for (int i = 0; i < all.size(); i++) {
            String cid = all.get(i).coreId.toLowerCase(Locale.US);
            if (cid.length() > 0) presentCores.add(cid);
        }
        tabOrder.clear();
        tabOrder.add("all");
        tabOrder.add("fav");
        tabOrder.add("recent");
        HorizontalScrollView chipScroll = new HorizontalScrollView(act);
        chipScroll.setHorizontalScrollBarEnabled(false);
        LinearLayout chipRow = new LinearLayout(act);
        chipRow.setOrientation(LinearLayout.HORIZONTAL);
        chipRow.setPadding(hPad, UiStyle.dp(dm, 4f), hPad, UiStyle.dp(dm, 8f));
        addFilterChip(chipRow, act, "all", host.t("全部"), dark, fg, th.accent, dm);
        addFilterChip(chipRow, act, "fav", "★ " + host.t("收藏"), dark, fg, th.accent, dm);
        addFilterChip(chipRow, act, "recent", host.t("最近游玩"), dark, fg, th.accent, dm);
        for (String cid : presentCores) {
            tabOrder.add("core:" + cid);
            addFilterChip(chipRow, act, "core:" + cid, badgeForCore(cid), dark, fg, accentForCore(cid), dm);
        }
        chipScroll.addView(chipRow);
        contentHost.addView(chipScroll);

        // ---- R1890: 原位 4 档排序直选条（最近优先 / 游玩时长 / 按名称 / 按平台，一触即排零弹窗）----
        if (all.size() > 1) {
            HorizontalScrollView sortScroll = new HorizontalScrollView(act);
            sortScroll.setHorizontalScrollBarEnabled(false);
            LinearLayout sortRow = new LinearLayout(act);
            sortRow.setOrientation(LinearLayout.HORIZONTAL);
            sortRow.setGravity(Gravity.CENTER_VERTICAL);
            sortRow.setPadding(hPad, 0, hPad, UiStyle.dp(dm, 6f));
            TextView sortLbl = new TextView(act);
            sortLbl.setText(host.t("排序："));
            sortLbl.setTextColor(subFg);
            sortLbl.setTextSize(11.5f);
            sortLbl.setPadding(0, 0, UiStyle.dp(dm, 4f), 0);
            sortRow.addView(sortLbl);
            addSortChip(sortRow, act, 0, host.t("最近优先"), dark, fg, th.accent, dm);
            addSortChip(sortRow, act, 1, host.t("游玩时长"), dark, fg, th.accent, dm);
            addSortChip(sortRow, act, 2, host.t("按名称"), dark, fg, th.accent, dm);
            addSortChip(sortRow, act, 3, host.t("按平台"), dark, fg, th.accent, dm);
            sortScroll.addView(sortRow);
            contentHost.addView(sortScroll);
        }

        // ---- 过滤结果 ----
        List<GameCard> shown = new ArrayList<GameCard>();
        String qLow = searchQuery.toLowerCase(Locale.US);
        for (int i = 0; i < all.size(); i++) {
            GameCard c = all.get(i);
            if ("fav".equals(activeTab) && !c.favorite) continue;
            if ("recent".equals(activeTab) && c.lastPlayedMs <= 0L) continue;
            if (activeTab.startsWith("core:")) {
                String want = activeTab.substring(5);
                if (!c.coreId.equalsIgnoreCase(want)) continue;
            }
            if (qLow.length() > 0) {
                boolean matchTitle = c.title.toLowerCase(Locale.US).contains(qLow);
                boolean matchCore = c.coreId.toLowerCase(Locale.US).contains(qLow)
                        || badgeForCore(c.coreId).toLowerCase(Locale.US).contains(qLow);
                if (!matchTitle && !matchCore) continue;
            }
            shown.add(c);
        }
        sortShownCards(shown);
        shownCards.clear();
        shownCards.addAll(shown);
        cardViews.clear();
        activeRailScroll = null;
        if (focusedIdx >= shown.size()) focusedIdx = Math.max(0, shown.size() - 1);

        // ---- 空态：精致 Switch / Eden 欢迎引导卡 ----
        if (all.isEmpty()) {
            addEmptyWelcomeCard(act, dark, fg, subFg, th.accent, dm, hPad);
            return;
        }
        if (shown.isEmpty()) {
            TextView none = new TextView(act);
            none.setText(host.t("当前筛选条件下暂无游戏，可切换分类或清空搜索词。"));
            none.setTextColor(subFg);
            none.setTextSize(14f);
            none.setGravity(Gravity.CENTER);
            none.setPadding(hPad, UiStyle.dp(dm, 48f), hPad, UiStyle.dp(dm, 48f));
            contentHost.addView(none);
            return;
        }

        // ---- 竖屏且未筛选时顶部展示 Eden 风格「继续上次游戏」主推卡 ----
        String lastPath = host.lastRomPath();
        if (!land && "all".equals(activeTab) && searchQuery.length() == 0 && lastPath != null && lastPath.length() > 0) {
            for (int i = 0; i < shown.size(); i++) {
                if (lastPath.equals(shown.get(i).path)) {
                    addContinueHeroCard(act, shown.get(i), dark, fg, subFg, th.accent, dm, hPad);
                    break;
                }
            }
        }

        // ---- 横屏默认：Switch Home 经典大封面横向瀑布陈列 ----
        if (land && !landGridMode) {
            currentIsCarousel = true;
            currentGridCols = 1;
            HorizontalScrollView railScroll = new HorizontalScrollView(act);
            activeRailScroll = railScroll;
            railScroll.setHorizontalScrollBarEnabled(false);
            LinearLayout rail = new LinearLayout(act);
            rail.setOrientation(LinearLayout.HORIZONTAL);
            rail.setGravity(Gravity.CENTER_VERTICAL);
            rail.setPadding(hPad, UiStyle.dp(dm, 6f), hPad, UiStyle.dp(dm, 12f));
            int tileW = UiStyle.dp(dm, 166f);
            int tileH = UiStyle.dp(dm, 148f);
            for (int i = 0; i < shown.size(); i++) {
                GameCard card = shown.get(i);
                boolean highlight = (i == focusedIdx) || (lastPath != null && lastPath.equals(card.path));
                View tile = buildGameTile(act, card, i, tileW, tileH, highlight, dark, fg, subFg, th.accent, dm);
                cardViews.add(tile);
                LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                        tileW, ViewGroup.LayoutParams.WRAP_CONTENT);
                if (i > 0) lp.leftMargin = UiStyle.dp(dm, 14f);
                rail.addView(tile, lp);
            }
            railScroll.addView(rail);
            contentHost.addView(railScroll);
            updateCardFocusVisuals();

            TextView tip = new TextView(act);
            tip.setText(host.t("点击封面或手柄十字键+A 启动 · 长按管理 · L/R 切分类 · 顶栏可整理条目或切换横竖屏"));
            tip.setTextColor(subFg);
            tip.setTextSize(11.5f);
            tip.setGravity(Gravity.CENTER);
            tip.setPadding(hPad, UiStyle.dp(dm, 4f), hPad, UiStyle.dp(dm, 12f));
            contentHost.addView(tip);
            return;
        }

        // ---- 竖屏 Eden 双列流 / 横屏多列网格 ----
        int cols = computeGridColumns(dm, land);
        currentIsCarousel = false;
        currentGridCols = cols;
        int gap = UiStyle.dp(dm, 10f);
        int availW = Math.max(UiStyle.dp(dm, 300f),
                (getWidth() > 0 ? getWidth() : dm.widthPixels) - hPad * 2 - gap * (cols - 1));
        int cellW = availW / cols;
        int coverH = Math.round(cellW * 0.72f);

        LinearLayout gridBox = new LinearLayout(act);
        gridBox.setOrientation(LinearLayout.VERTICAL);
        gridBox.setPadding(hPad, UiStyle.dp(dm, 4f), hPad, UiStyle.dp(dm, 20f));

        for (int i = 0; i < shown.size(); i += cols) {
            LinearLayout row = new LinearLayout(act);
            row.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            rlp.bottomMargin = gap;
            for (int c = 0; c < cols; c++) {
                int idx = i + c;
                LinearLayout.LayoutParams clp = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                if (c > 0) clp.leftMargin = gap;
                if (idx < shown.size()) {
                    GameCard card = shown.get(idx);
                    boolean hl = (idx == focusedIdx) || (lastPath != null && lastPath.equals(card.path));
                    View tile = buildGameTile(act, card, idx, cellW, coverH, hl, dark, fg, subFg, th.accent, dm);
                    cardViews.add(tile);
                    row.addView(tile, clp);
                } else {
                    row.addView(new View(act), clp);
                }
            }
            gridBox.addView(row, rlp);
        }
        contentHost.addView(gridBox);
        updateCardFocusVisuals();
    }

    private int computeGridColumns(DisplayMetrics dm, boolean land) {
        int w = getWidth() > 0 ? getWidth() : dm.widthPixels;
        float wDp = w / Math.max(1f, dm.density);
        if (land) return wDp >= 840f ? 4 : 3;
        return wDp >= 600f ? 3 : 2;
    }

    private void addFilterChip(LinearLayout row, Activity act, final String tag, String label,
                               boolean dark, int fg, int accent, DisplayMetrics dm) {
        Button b = new Button(act);
        b.setText(label);
        boolean active = tag.equals(activeTab);
        UiStyle.styleCompactPill(b, active, true, dark, fg, accent, dm);
        b.setMinimumHeight(UiStyle.dp(dm, 30f));
        b.setMinHeight(UiStyle.dp(dm, 30f));
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        int hp = UiStyle.dp(dm, 12f);
        b.setPadding(hp, UiStyle.dp(dm, 3f), hp, UiStyle.dp(dm, 3f));
        b.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                activeTab = tag;
                refreshContent();
            }
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        if (row.getChildCount() > 0) lp.leftMargin = UiStyle.dp(dm, 6f);
        row.addView(b, lp);
    }

    private void addSortChip(LinearLayout row, Activity act, final int mode, String label,
                             boolean dark, int fg, int accent, DisplayMetrics dm) {
        Button b = new Button(act);
        b.setText(label);
        UiStyle.styleCompactPill(b, sortMode == mode, true, dark, fg, accent, dm);
        b.setMinimumHeight(UiStyle.dp(dm, 26f));
        b.setMinHeight(UiStyle.dp(dm, 26f));
        b.setMinimumWidth(0);
        b.setMinWidth(0);
        b.setTextSize(11.5f);
        int hp = UiStyle.dp(dm, 10f);
        b.setPadding(hp, UiStyle.dp(dm, 2f), hp, UiStyle.dp(dm, 2f));
        b.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (sortMode != mode) {
                    sortMode = mode;
                    focusedIdx = 0;
                    refreshContent();
                }
            }
        });
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        if (row.getChildCount() > 1) lp.leftMargin = UiStyle.dp(dm, 5f);
        row.addView(b, lp);
    }

    private void sortShownCards(List<GameCard> list) {
        if (list == null || list.size() <= 1 || sortMode == 0) return;
        Collections.sort(list, new Comparator<GameCard>() {
            @Override public int compare(GameCard a, GameCard b) {
                if (sortMode == 1) {
                    Long saObj = playSeconds.get(a.key);
                    Long sbObj = playSeconds.get(b.key);
                    long sa = saObj != null ? saObj.longValue() : 0L;
                    long sb = sbObj != null ? sbObj.longValue() : 0L;
                    if (sa != sb) return (sb > sa) ? 1 : -1;
                    if (a.lastPlayedMs != b.lastPlayedMs) return (b.lastPlayedMs > a.lastPlayedMs) ? 1 : -1;
                    return a.title.compareToIgnoreCase(b.title);
                }
                if (sortMode == 2) {
                    return a.title.compareToIgnoreCase(b.title);
                }
                int cCmp = badgeForCore(a.coreId).compareToIgnoreCase(badgeForCore(b.coreId));
                if (cCmp != 0) return cCmp;
                return a.title.compareToIgnoreCase(b.title);
            }
        });
    }

    private void addEmptyWelcomeCard(Activity act, boolean dark, int fg, int subFg,
                                     int accent, DisplayMetrics dm, int hPad) {
        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER_HORIZONTAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(dark ? 0xFF17202E : 0xFFFFFFFF);
        bg.setCornerRadius(UiStyle.dp(dm, 18f));
        bg.setStroke(UiStyle.dp(dm, 1.5f), (accent & 0x00FFFFFF) | 0x55000000);
        box.setBackground(bg);
        int p = UiStyle.dp(dm, 22f);
        box.setPadding(p, p, p, p);

        TextView t1 = new TextView(act);
        t1.setText(host.t("欢迎来到 Y 游戏大厅"));
        t1.setTextColor(fg);
        t1.setTextSize(19f);
        t1.setTypeface(Typeface.DEFAULT_BOLD);
        box.addView(t1);

        TextView t2 = new TextView(act);
        t2.setText(host.t("支持 NDS / GBA / GB / NES / SNES / MD / PS1 / N64 / PCE / WSC / Saturn / 街机 / 微机等 18+ 机种与 .zip 自动识别。你可以先在右上角切换喜欢的横/竖屏，导入游戏后点封面即可直达对应模拟器。"));
        t2.setTextColor(subFg);
        t2.setTextSize(13f);
        t2.setGravity(Gravity.CENTER);
        t2.setPadding(0, UiStyle.dp(dm, 8f), 0, UiStyle.dp(dm, 16f));
        box.addView(t2);

        LinearLayout btnRow = new LinearLayout(act);
        btnRow.setOrientation(LinearLayout.HORIZONTAL);
        Button b1 = new Button(act);
        b1.setText(host.t("选择卡带文件导入"));
        UiStyle.styleCompactPill(b1, true, true, dark, fg, accent, dm);
        b1.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { host.onPickFile(); }
        });
        btnRow.addView(b1);

        Button b2 = new Button(act);
        b2.setText(host.t("扫描游戏文件夹"));
        UiStyle.styleCompactPill(b2, false, true, dark, fg, accent, dm);
        b2.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { host.onScanFolder(); }
        });
        LinearLayout.LayoutParams b2lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        b2lp.leftMargin = UiStyle.dp(dm, 10f);
        btnRow.addView(b2, b2lp);
        box.addView(btnRow);

        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        lp.setMargins(hPad, UiStyle.dp(dm, 16f), hPad, UiStyle.dp(dm, 16f));
        contentHost.addView(box, lp);
    }

    private void addContinueHeroCard(Activity act, final GameCard card, boolean dark,
                                     int fg, int subFg, int accent, DisplayMetrics dm, int hPad) {
        LinearLayout hero = new LinearLayout(act);
        hero.setOrientation(LinearLayout.HORIZONTAL);
        hero.setGravity(Gravity.CENTER_VERTICAL);
        GradientDrawable bg = new GradientDrawable();
        bg.setColor(dark ? 0xFF172231 : 0xFFFFFFFF);
        bg.setCornerRadius(UiStyle.dp(dm, 16f));
        bg.setStroke(UiStyle.dp(dm, 2f), accent);
        hero.setBackground(bg);
        int p = UiStyle.dp(dm, 10f);
        hero.setPadding(p, p, p, p);
        hero.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { host.onStartGame(card.path, card.title); }
        });

        int imgSz = UiStyle.dp(dm, 68f);
        ImageView iv = new ImageView(act);
        iv.setScaleType(ImageView.ScaleType.CENTER_CROP);
        iv.setImageBitmap(getOrCreateCoverBitmap(card, imgSz, imgSz));
        hero.addView(iv, new LinearLayout.LayoutParams(imgSz, imgSz));

        LinearLayout info = new LinearLayout(act);
        info.setOrientation(LinearLayout.VERTICAL);
        info.setPadding(UiStyle.dp(dm, 12f), 0, UiStyle.dp(dm, 8f), 0);
        TextView tag = new TextView(act);
        tag.setText(host.t("继续上次游玩") + " · " + badgeForCore(card.coreId));
        tag.setTextColor(accent);
        tag.setTextSize(11.5f);
        tag.setTypeface(Typeface.DEFAULT_BOLD);
        info.addView(tag);

        TextView name = new TextView(act);
        name.setText(card.title);
        name.setTextColor(fg);
        name.setTextSize(15f);
        name.setTypeface(Typeface.DEFAULT_BOLD);
        name.setMaxLines(1);
        name.setEllipsize(TextUtils.TruncateAt.END);
        info.addView(name);

        TextView sub = new TextView(act);
        sub.setText(formatDurationLabel(card.key, card.playCount));
        sub.setTextColor(subFg);
        sub.setTextSize(11.5f);
        info.addView(sub);
        hero.addView(info, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        Button go = new Button(act);
        go.setText("▶ " + host.t("继续"));
        UiStyle.styleCompactPill(go, true, true, dark, fg, accent, dm);
        go.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { host.onStartGame(card.path, card.title); }
        });
        hero.addView(go);

        LinearLayout.LayoutParams hlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        hlp.setMargins(hPad, UiStyle.dp(dm, 2f), hPad, UiStyle.dp(dm, 10f));
        contentHost.addView(hero, hlp);
    }

    private View buildGameTile(final Activity act, final GameCard card, final int tileIndex, int widthPx, int coverH,
                               boolean highlight, boolean dark, int fg, int subFg,
                               int accent, DisplayMetrics dm) {
        LinearLayout tile = new LinearLayout(act);
        tile.setOrientation(LinearLayout.VERTICAL);
        GradientDrawable cardBg = new GradientDrawable();
        cardBg.setColor(dark ? 0xFF17202D : 0xFFFFFFFF);
        cardBg.setCornerRadius(UiStyle.dp(dm, 14f));
        cardBg.setStroke(UiStyle.dp(dm, highlight ? 2.2f : 1.0f),
                highlight ? accent : (dark ? 0x2A94A3B8 : 0x220F172A));
        tile.setBackground(cardBg);
        int pad = UiStyle.dp(dm, 6f);
        tile.setPadding(pad, pad, pad, UiStyle.dp(dm, 8f));
        tile.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                focusedIdx = tileIndex;
                host.onStartGame(card.path, card.title);
            }
        });
        tile.setOnLongClickListener(new View.OnLongClickListener() {
            @Override public boolean onLongClick(View v) {
                showCardOptionsDialog(act, card);
                return true;
            }
        });

        // 封面容器 + 机种徽章 + 收藏星标
        FrameLayout artWrap = new FrameLayout(act);
        ImageView coverIv = new ImageView(act);
        coverIv.setScaleType(ImageView.ScaleType.CENTER_CROP);
        coverIv.setImageBitmap(getOrCreateCoverBitmap(card, Math.max(160, widthPx), Math.max(120, coverH)));
        artWrap.addView(coverIv, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, coverH));

        TextView badge = new TextView(act);
        badge.setText(badgeForCore(card.coreId));
        badge.setTextColor(0xFFFFFFFF);
        badge.setTextSize(10f);
        badge.setTypeface(Typeface.DEFAULT_BOLD);
        GradientDrawable bdgBg = new GradientDrawable();
        bdgBg.setColor((accentForCore(card.coreId) & 0x00FFFFFF) | 0xDD000000);
        bdgBg.setCornerRadius(UiStyle.dp(dm, 6f));
        badge.setBackground(bdgBg);
        badge.setPadding(UiStyle.dp(dm, 6f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 2f));
        FrameLayout.LayoutParams blp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.LEFT | Gravity.TOP);
        blp.setMargins(UiStyle.dp(dm, 6f), UiStyle.dp(dm, 6f), 0, 0);
        artWrap.addView(badge, blp);

        // R1874: 多碟 .m3u (N DISC) 与压缩光盘 (.chd / .cso) 左下角精致磨砂标识徽章
        final String discTag = discBadgeForPath(card.path);
        if (discTag != null && discTag.length() > 0) {
            TextView dBadge = new TextView(act);
            dBadge.setText(discTag);
            dBadge.setTextColor(0xFFFFFFFF);
            dBadge.setTextSize(9.5f);
            dBadge.setTypeface(Typeface.DEFAULT_BOLD);
            GradientDrawable dbBg = new GradientDrawable();
            final boolean isMulti = discTag.contains("DISC");
            dbBg.setColor(isMulti ? 0xDD0F766E : 0xDD4338CA);
            dbBg.setCornerRadius(UiStyle.dp(dm, 6f));
            dBadge.setBackground(dbBg);
            dBadge.setPadding(UiStyle.dp(dm, 6f), UiStyle.dp(dm, 2f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 2f));
            FrameLayout.LayoutParams dlp = new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                    Gravity.LEFT | Gravity.BOTTOM);
            dlp.setMargins(UiStyle.dp(dm, 6f), 0, 0, UiStyle.dp(dm, 6f));
            artWrap.addView(dBadge, dlp);
        }

        TextView star = new TextView(act);
        star.setText(card.favorite ? "★" : "☆");
        star.setTextColor(card.favorite ? 0xFFFBBF24 : 0xCCFFFFFF);
        star.setTextSize(15f);
        GradientDrawable stBg = new GradientDrawable();
        stBg.setColor(0x880B1220);
        stBg.setCornerRadius(UiStyle.dp(dm, 12f));
        star.setBackground(stBg);
        star.setPadding(UiStyle.dp(dm, 6f), UiStyle.dp(dm, 1f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 2f));
        star.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                host.toggleFavorite(card.path);
                refreshContent();
            }
        });
        FrameLayout.LayoutParams slp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT, Gravity.RIGHT | Gravity.TOP);
        slp.setMargins(0, UiStyle.dp(dm, 5f), UiStyle.dp(dm, 5f), 0);
        artWrap.addView(star, slp);

        tile.addView(artWrap, new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, coverH));

        TextView nameTv = new TextView(act);
        nameTv.setText(card.title);
        nameTv.setTextColor(fg);
        nameTv.setTextSize(13f);
        nameTv.setTypeface(Typeface.DEFAULT_BOLD);
        nameTv.setMaxLines(2);
        nameTv.setEllipsize(TextUtils.TruncateAt.END);
        nameTv.setPadding(UiStyle.dp(dm, 3f), UiStyle.dp(dm, 6f), UiStyle.dp(dm, 3f), UiStyle.dp(dm, 2f));
        tile.addView(nameTv);

        TextView metaTv = new TextView(act);
        metaTv.setText(formatDurationLabel(card.key, card.playCount));
        metaTv.setTextColor(subFg);
        metaTv.setTextSize(11f);
        metaTv.setMaxLines(1);
        metaTv.setEllipsize(TextUtils.TruncateAt.END);
        metaTv.setPadding(UiStyle.dp(dm, 3f), 0, UiStyle.dp(dm, 3f), 0);
        tile.addView(metaTv);

        return tile;
    }

    private String discBadgeForPath(String path) {
        if (path == null || path.length() == 0) return "";
        String cached = discBadgeCache.get(path);
        if (cached != null) return cached;
        final String low = path.toLowerCase(Locale.US);
        String out = "";
        if (low.endsWith(".m3u")) {
            int cnt = 0;
            File f = new File(path);
            if (f.isFile() && f.length() > 0L && f.length() <= 131072L) {
                try (BufferedReader br = new BufferedReader(new InputStreamReader(
                        new FileInputStream(f), StandardCharsets.UTF_8))) {
                    String ln;
                    while ((ln = br.readLine()) != null) {
                        String s = ln.replace("\uFEFF", "").trim();
                        if (s.length() == 0 || s.startsWith("#")) continue;
                        cnt++;
                    }
                } catch (Throwable ignored) { }
            }
            out = (cnt > 1) ? (cnt + " DISC") : "M3U";
        } else if (low.endsWith(".chd")) {
            out = "CHD";
        } else if (low.endsWith(".cso")) {
            out = "CSO";
        }
        discBadgeCache.put(path, out);
        return out;
    }

    // R1885: 长按封面现代操作面板（原位 SwitchTile 收藏开关 + 4 张封面管理卡片，零纯文字列表）
    private void showCardOptionsDialog(Activity act, final GameCard card) {
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final LinearLayout box = DialogsHelper.makeSurface(act, th.dark, th.bg);
        final AlertDialog[] holder = new AlertDialog[1];
        final boolean[] favRef = { card.favorite };

        final UiStyle.SwitchTile favTile = UiStyle.makeSwitchTile(
                act, host.t("收藏游戏"),
                host.t("已置顶至「收藏」分类"),
                host.t("点击加入收藏，随时快速直达"),
                favRef[0], th.dark, th.fg, th.accent, dm);
        favTile.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                favRef[0] = !favRef[0];
                host.toggleFavorite(card.path);
                UiStyle.updateSwitchTile(favTile, favRef[0],
                        host.t("已置顶至「收藏」分类"),
                        host.t("点击加入收藏，随时快速直达"),
                        th.dark, th.fg, th.accent, dm);
                refreshContent();
            }
        });
        LinearLayout.LayoutParams flp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        flp.bottomMargin = UiStyle.dp(dm, 10f);
        box.addView(favTile.root, flp);

        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent,
                card.coreId.length() > 0 ? card.coreId : "nds", "PLAY",
                host.t("启动游戏"), host.t("立即加载并进入模拟器"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        host.onStartGame(card.path, card.title);
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "gba", "IMG",
                host.t("从相册自选封面图"), host.t("为这张游戏卡更换自定义高清封面"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        launchCoverPicker(card.key);
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "sfc", "RST",
                host.t("恢复默认封面"), host.t("清除自定义图并恢复游戏自动截图封面"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        String sk = sanitizeKey(card.key);
                        if (coverFile(sk).exists()) coverFile(sk).delete();
                        if (customMarkerFile(sk).exists()) customMarkerFile(sk).delete();
                        coverCache.remove(sk);
                        host.toast(host.t("已恢复默认封面"));
                        refreshContent();
                    }
                }));
        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "psx", "DEL",
                host.t("移出游戏库"), host.t("仅从大厅列表移除，不删除手机中的卡带文件"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        host.removeGame(card.path, card.title);
                        refreshContent();
                    }
                }));

        holder[0] = UiStyle.themedDialog(act, th.dark)
                .setTitle(card.title)
                .setView(DialogsHelper.wrapScroll(act, th.bg, box))
                .setNegativeButton(host.t("关闭"), null)
                .create();
        holder[0].show();
    }

    private String formatDurationLabel(String key, int playCount) {
        Long secObj = playSeconds.get(sanitizeKey(key));
        long sec = secObj != null ? secObj.longValue() : 0L;
        if (sec > 0L) {
            if (sec < 60L) return host.t("已玩 < 1 分钟");
            if (sec < 3600L) return host.t("已玩 ") + (sec / 60L) + host.t(" 分钟");
            return String.format(Locale.US, "%s%.1f %s", host.t("已玩 "), sec / 3600.0, host.t("小时"));
        }
        if (playCount > 0) return host.t("游玩 ") + playCount + host.t(" 次");
        return host.t("点击启动");
    }

    private Bitmap getOrCreateCoverBitmap(GameCard card, int w, int h) {
        String sk = sanitizeKey(card.key);
        Bitmap cached = coverCache.get(sk);
        if (cached != null && !cached.isRecycled()) return cached;

        File f = coverFile(sk);
        if (f.exists() && f.length() > 0L) {
            try {
                Bitmap b = BitmapFactory.decodeFile(f.getAbsolutePath());
                if (b != null) {
                    if (!customMarkerFile(sk).exists() && isMostlyBlackBitmap(b)) {
                        try { b.recycle(); } catch (Throwable ignored) { }
                        try { f.delete(); } catch (Throwable ignored) { }
                    } else {
                        coverCache.put(sk, b);
                        return b;
                    }
                }
            } catch (Throwable ignored) { }
        }
        Bitmap gen = generateFallbackArt(card, Math.min(320, Math.max(180, w)), Math.min(260, Math.max(140, h)));
        coverCache.put(sk, gen);
        return gen;
    }

    private static Bitmap generateFallbackArt(GameCard card, int w, int h) {
        Bitmap bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas cv = new Canvas(bmp);
        int[] cols = gradientForCore(card.coreId);
        Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setShader(new LinearGradient(0f, 0f, w, h, cols[0], cols[1], Shader.TileMode.CLAMP));
        cv.drawRoundRect(new RectF(0f, 0f, w, h), 18f, 18f, p);
        p.setShader(null);

        // 柔和几何光晕装饰（类似 Switch / Eden 精致卡片质感）
        p.setColor(0x18FFFFFF);
        cv.drawCircle(w * 0.85f, h * 0.22f, Math.min(w, h) * 0.42f, p);
        p.setColor(0x12000000);
        cv.drawCircle(w * 0.15f, h * 0.88f, Math.min(w, h) * 0.36f, p);

        // 居中大首字 + 机种水印
        String mono = card.title.length() > 0 ? card.title.substring(0, 1).toUpperCase(Locale.US) : "Y";
        p.setColor(0xE8FFFFFF);
        p.setTextAlign(Paint.Align.CENTER);
        p.setTypeface(Typeface.DEFAULT_BOLD);
        p.setTextSize(Math.min(w, h) * 0.36f);
        cv.drawText(mono, w * 0.5f, h * 0.56f, p);

        p.setColor(0x88FFFFFF);
        p.setTextSize(Math.min(w, h) * 0.11f);
        cv.drawText(badgeForCore(card.coreId), w * 0.5f, h * 0.80f, p);
        return bmp;
    }

    private static String badgeForCore(String coreId) {
        String id = coreId != null ? coreId.toLowerCase(Locale.US) : "";
        if ("nds".equals(id)) return "NDS";
        if ("gba".equals(id)) return "GBA";
        if ("gb".equals(id)) return "GB/GBC";
        if ("nes".equals(id)) return "NES";
        if ("sfc".equals(id)) return "SNES";
        if ("md".equals(id)) return "MD";
        if ("psx".equals(id)) return "PS1";
        if ("n64".equals(id)) return "N64";
        if ("pce".equals(id)) return "PCE";
        if ("wsc".equals(id)) return "WSC";
        if ("ngp".equals(id)) return "NGPC";
        if ("vb".equals(id)) return "VB";
        if ("psp".equals(id)) return "PSP";
        if ("ss".equals(id)) return "SATURN";
        if ("sms".equals(id)) return "SMS";
        if ("cps1".equals(id)) return "CPS1";
        if ("cps2".equals(id)) return "CPS2";
        if ("neogeo".equals(id)) return "NEOGEO";
        if ("dos".equals(id)) return "DOS";
        if ("msx".equals(id)) return "MSX";
        if ("zx".equals(id)) return "ZX";
        if ("c64".equals(id)) return "C64";
        if ("j2me".equals(id)) return "JAVA";
        return "ROM";
    }

    private static int accentForCore(String coreId) {
        String id = coreId != null ? coreId.toLowerCase(Locale.US) : "";
        if ("nds".equals(id)) return 0xFF0284C7;
        if ("gba".equals(id)) return 0xFF7C3AED;
        if ("gb".equals(id)) return 0xFF16A34A;
        if ("nes".equals(id)) return 0xFFDC2626;
        if ("sfc".equals(id)) return 0xFF4F46E5;
        if ("md".equals(id)) return 0xFF2563EB;
        if ("psx".equals(id)) return 0xFF3B82F6;
        if ("n64".equals(id)) return 0xFFD97706;
        if ("pce".equals(id)) return 0xFFEA580C;
        if ("cps1".equals(id) || "cps2".equals(id) || "neogeo".equals(id)) return 0xFFF59E0B;
        return 0xFF0EA5E9;
    }

    private static int[] gradientForCore(String coreId) {
        String id = coreId != null ? coreId.toLowerCase(Locale.US) : "";
        if ("nds".equals(id)) return new int[] { 0xFF0E2A47, 0xFF1D4E89 };
        if ("gba".equals(id)) return new int[] { 0xFF2B1B54, 0xFF5B379F };
        if ("gb".equals(id))  return new int[] { 0xFF1B3A2A, 0xFF2E6B4E };
        if ("nes".equals(id)) return new int[] { 0xFF4A151B, 0xFF8B2635 };
        if ("sfc".equals(id)) return new int[] { 0xFF252452, 0xFF46428C };
        if ("md".equals(id))  return new int[] { 0xFF102542, 0xFF1E4D8C };
        if ("psx".equals(id)) return new int[] { 0xFF1B263B, 0xFF415A77 };
        if ("n64".equals(id)) return new int[] { 0xFF183A2F, 0xFF2D6A4F };
        if ("pce".equals(id)) return new int[] { 0xFF4A2018, 0xFF8A3B28 };
        if ("cps1".equals(id) || "neogeo".equals(id)) return new int[] { 0xFF451A03, 0xFF92400E };
        if ("cps2".equals(id)) return new int[] { 0xFF0C4A6E, 0xFF0369A1 };
        return new int[] { 0xFF1E293B, 0xFF334155 };
    }
}
