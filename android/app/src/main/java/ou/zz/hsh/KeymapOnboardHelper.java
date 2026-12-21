package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

// R1832: 独立外设键位映射、手柄预设与首启动 3 步引导模块（从 YActivity.java 抽离，零块注释）
final class KeymapOnboardHelper {

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        boolean themeIsDark();
        int[] currentPalette();
        int paletteIdx();
        String t(String cn);
        void toast(String m);
        void onRequestShowChooser();
        void onRequestStartCalib();
        void onSetAwaitingFirstKey(boolean on);
        int getOnboardStep();
        void setOnboardStep(int step);
        void onKeymapDialogUpdated(AlertDialog dlg);
    }

    private static final int K_A = 1 << 0, K_B = 1 << 1, K_SELECT = 1 << 2, K_START = 1 << 3;
    private static final int K_RIGHT = 1 << 4, K_LEFT = 1 << 5, K_UP = 1 << 6, K_DOWN = 1 << 7;
    private static final int K_R = 1 << 8, K_L = 1 << 9, K_X = 1 << 10, K_Y = 1 << 11;

    // ===== R1230: 键位映射（数据驱动，可重绑）=====
    static final String[] BIND_NAMES = {
        "上", "下", "左", "右", "A", "B", "X", "Y", "L", "R", "开始", "选择"
    };
    private static final int[] BIND_MASKS = {
        K_UP, K_DOWN, K_LEFT, K_RIGHT, K_A, K_B, K_X, K_Y, K_L, K_R, K_START, K_SELECT
    };
    private static final int[] BIND_DEFAULT = {
        KeyEvent.KEYCODE_DPAD_UP,
        KeyEvent.KEYCODE_DPAD_DOWN,
        KeyEvent.KEYCODE_DPAD_LEFT,
        KeyEvent.KEYCODE_DPAD_RIGHT,
        KeyEvent.KEYCODE_BUTTON_A,
        KeyEvent.KEYCODE_BUTTON_B,
        KeyEvent.KEYCODE_BUTTON_X,
        KeyEvent.KEYCODE_BUTTON_Y,
        KeyEvent.KEYCODE_BUTTON_L1,
        KeyEvent.KEYCODE_BUTTON_R1,
        KeyEvent.KEYCODE_BUTTON_START,
        KeyEvent.KEYCODE_BUTTON_SELECT
    };

    // ===== R1241: 手柄映射预设 =====
    private static final int[][] PAD_PRESETS = {
        BIND_DEFAULT.clone(),                                  // 0 标准
        new int[] {                                            // 1 互换（A<->B、X<->Y）
            KeyEvent.KEYCODE_DPAD_UP,
            KeyEvent.KEYCODE_DPAD_DOWN,
            KeyEvent.KEYCODE_DPAD_LEFT,
            KeyEvent.KEYCODE_DPAD_RIGHT,
            KeyEvent.KEYCODE_BUTTON_B,   // A <- 原 B
            KeyEvent.KEYCODE_BUTTON_A,   // B <- 原 A
            KeyEvent.KEYCODE_BUTTON_Y,   // X <- 原 Y
            KeyEvent.KEYCODE_BUTTON_X,   // Y <- 原 X
            KeyEvent.KEYCODE_BUTTON_L1,
            KeyEvent.KEYCODE_BUTTON_R1,
            KeyEvent.KEYCODE_BUTTON_START,
            KeyEvent.KEYCODE_BUTTON_SELECT
        },
    };
    private static final String[] PAD_PRESET_NAMES = { "标准", "互换 AB/XY" };

    private final Host host;
    private final SharedPreferences prefs;
    private final int[] bind = new int[BIND_NAMES.length];
    int awaitingBind = -1;          // 正在等待按键的槽（-1 = 无）
    private AlertDialog dlgKeymap = null;
    private Runnable keymapRefresh = null;

    // ===== R1227: 首启动引导 =====
    private AlertDialog dlgOnboard = null;
    private TextView onboardBody = null;
    private Button onboardNextBtn = null;

    KeymapOnboardHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    private String t(String cn) { return host.t(cn); }
    private void toast(String m) { host.toast(m); }

    private int padPreset() {
        int p = prefs.getInt("pad.preset", 0);
        return Math.max(0, Math.min(PAD_PRESETS.length - 1, p));
    }

    void triggerApplyPadPreset(int p) { applyPadPreset(p); }

    // 预设 = 批量写入 bind[] + 逐条持久化。不引入第二真相来源。
    private void applyPadPreset(int p) {
        final int idx = Math.max(0, Math.min(PAD_PRESETS.length - 1, p));
        final int[] row = PAD_PRESETS[idx];
        if (row.length != bind.length) {
            toast(t("预设表长度不对，已忽略"));
            return;
        }
        SharedPreferences.Editor ed = prefs.edit();
        for (int i = 0; i < bind.length; i++) {
            bind[i] = row[i];
            ed.putInt("bind." + i, row[i]);        // 与手动改键同一条持久化路径
        }
        ed.putInt("pad.preset", idx).apply();
        toast(t("手柄预设：") + t(PAD_PRESET_NAMES[idx]));
        if (keymapRefresh != null) keymapRefresh.run();
    }

    void triggerCyclePadPreset() {
        applyPadPreset((padPreset() + 1) % PAD_PRESETS.length);
    }

    void loadBinds() {
        for (int i = 0; i < bind.length; i++) {
            bind[i] = prefs.getInt("bind." + i, BIND_DEFAULT[i]);
        }
    }

    void saveBind(int i, int code) {
        bind[i] = code;
        prefs.edit().putInt("bind." + i, code).apply();
        Log.i("YCore", "键位：" + BIND_NAMES[i] + " -> " + KeyEvent.keyCodeToString(code));
    }

    private void resetBinds() {
        for (int i = 0; i < bind.length; i++) {
            bind[i] = BIND_DEFAULT[i];
            prefs.edit().putInt("bind." + i, BIND_DEFAULT[i]).apply();
        }
    }

    // R1230: 遍历查表（原来的 switch 已删除）
    int lookupKeyMask(int code) { return keyToMask(code); }

    private int keyToMask(int code) {
        for (int i = 0; i < bind.length; i++) {
            if (bind[i] == code) return BIND_MASKS[i];
        }
        return 0;
    }

    String bindLabel(int i) {
        return KeyEvent.keyCodeToString(bind[i]).replace("KEYCODE_", "");
    }

    void showKeymap() {
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };

        // R1891: 顶部内置 2 档手柄预设原位直选芯片栏，点击即时原位刷新 12 键卡片（零弹窗重建跳顶）
        LinearLayout presetCard = new LinearLayout(act);
        presetCard.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(presetCard, dark, accent, dm);

        TextView presetTitle = new TextView(act);
        presetTitle.setText(t("手柄预设："));
        presetTitle.setTextColor(subFg);
        presetTitle.setTextSize(12f);
        presetTitle.setTypeface(Typeface.DEFAULT_BOLD);
        presetCard.addView(presetTitle);

        LinearLayout segRow = new LinearLayout(act);
        segRow.setOrientation(LinearLayout.HORIZONTAL);
        segRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams srlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        srlp.topMargin = UiStyle.dp(dm, 6f);
        final Button[] presetBtns = new Button[PAD_PRESET_NAMES.length];
        for (int i = 0; i < PAD_PRESET_NAMES.length; i++) {
            final int pidx = i;
            Button pb = new Button(act);
            pb.setText(t(PAD_PRESET_NAMES[i]));
            pb.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    applyPadPreset(pidx);
                }
            });
            LinearLayout.LayoutParams pblp = new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            if (i > 0) pblp.leftMargin = UiStyle.dp(dm, 8f);
            segRow.addView(pb, pblp);
            presetBtns[i] = pb;
        }
        presetCard.addView(segRow, srlp);

        final TextView[] valueViews = new TextView[BIND_NAMES.length];
        keymapRefresh = new Runnable() {
            @Override public void run() {
                final int curPreset = padPreset();
                for (int i = 0; i < presetBtns.length; i++) {
                    UiStyle.styleSegmentPill(presetBtns[i], i == curPreset, dark, fg, accent, dm);
                }
                for (int i = 0; i < valueViews.length; i++) {
                    if (valueViews[i] != null) valueViews[i].setText(bindLabel(i));
                }
            }
        };

        ScrollView sv = LibrarySlotsUi.buildKeymapContent(
                act, dark, bg, fg, accent, BIND_NAMES, tr, new LibrarySlotsUi.KeymapActions() {
                    @Override public String bindLabel(int idx) { return KeymapOnboardHelper.this.bindLabel(idx); }
                    @Override public void onPickBind(int idx) {
                        awaitingBind = idx;
                        toast(t("请按下要绑定的键：") + t(BIND_NAMES[idx]));
                        if (dlgKeymap != null) { dlgKeymap.dismiss(); dlgKeymap = null; }
                    }
                }, presetCard, valueViews);
        keymapRefresh.run();

        dlgKeymap = UiStyle.themedDialog(act, dark)
                .setTitle(t("按键映射"))
                .setView(sv)
                .setPositiveButton(t("恢复默认"), null)
                .setNegativeButton(t("关闭"), null)
                .create();
        dlgKeymap.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override public void onDismiss(DialogInterface d) {
                dlgKeymap = null;
                keymapRefresh = null;
            }
        });
        dlgKeymap.show();
        Button resetBtn = dlgKeymap.getButton(DialogInterface.BUTTON_POSITIVE);
        if (resetBtn != null) {
            resetBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    UiStyle.themedDialog(act, dark)
                            .setTitle(t("确定恢复默认键位"))
                            .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                                    t("将全部 12 个外设按键恢复为默认手柄映射吗？")))
                            .setPositiveButton(t("恢复默认"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    resetBinds();
                                    prefs.edit().putInt("pad.preset", 0).apply();
                                    if (keymapRefresh != null) keymapRefresh.run();
                                    toast(t("已恢复默认键位"));
                                }
                            })
                            .setNegativeButton(t("取消"), null)
                            .show();
                }
            });
        }
        host.onKeymapDialogUpdated(dlgKeymap);
    }

    void triggerMaybeShowOnboard() { maybeShowOnboard(); }

    private void maybeShowOnboard() {
        if (prefs.getBoolean("onboard.done", false)) return;
        host.setOnboardStep(0);
        showOnboardStep();
    }

    void triggerFinishOnboard(boolean skipped) { finishOnboard(skipped); }

    private void finishOnboard(boolean skipped) {
        prefs.edit().putBoolean("onboard.done", true).apply();
        if (dlgOnboard != null) { dlgOnboard.dismiss(); dlgOnboard = null; }
        Log.i("YCore", "引导：" + (skipped ? "已跳过" : "已完成"));
    }

    void triggerShowOnboardStep() { showOnboardStep(); }

    private void showOnboardStep() {
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();

        final LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        onboardBody = new TextView(act);
        onboardBody.setTextSize(15f);
        onboardBody.setTextColor(fg);
        onboardBody.setLineSpacing(UiStyle.dp(dm, 3f), 1.0f);
        UiStyle.styleCard(onboardBody, dark, accent, dm);
        box.addView(onboardBody);

        onboardNextBtn = new Button(act);
        UiStyle.styleDrawerRow(onboardNextBtn, dark, fg, accent, true, dm);
        onboardNextBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                // R1227b: 每一步都先关框再执行 —— 模态框会挡住它要教的交互
                final boolean hadDlg = (dlgOnboard != null);
                if (hadDlg) { dlgOnboard.dismiss(); dlgOnboard = null; }
                final int step = host.getOnboardStep();
                if (step == 0) {
                    host.onRequestShowChooser();          // 选完卡带由 startRom 接第 1 步
                } else if (step == 1) {
                    host.onRequestStartCalib();           // 校准完由 onCalibDone 接第 2 步
                } else {
                    host.onSetAwaitingFirstKey(true);     // 第 2 步：等待第一次按键
                    toast(t("现在按一下任意虚拟键"));
                }
            }
        });
        box.addView(onboardNextBtn);

        dlgOnboard = UiStyle.themedDialog(act, dark)
                .setTitle(t("首次使用"))
                .setView(box)
                .setNegativeButton(t("跳过"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) {
                        finishOnboard(true);   // R1227: 跳过也要记「已完成」
                    }
                })
                .setCancelable(false)
                .create();
        dlgOnboard.setOnDismissListener(new DialogInterface.OnDismissListener() {
            @Override public void onDismiss(DialogInterface d) { dlgOnboard = null; }
        });
        dlgOnboard.show();
        refreshOnboardText();
    }

    void refreshOnboardText() {
        if (onboardBody == null || onboardNextBtn == null) return;
        final int step = host.getOnboardStep();
        if (step == 0) {
            onboardBody.setText(t("第 1 步：选一个卡带。点下面的按钮挑选 ROM，装载后会自动记进游戏库。"));
            onboardNextBtn.setText(t("选择卡带"));
        } else if (step == 1) {
            onboardBody.setText(t("第 2 步：校准触摸。依次点左上与右下两个靶心，画面与手指就对齐了。"));
            onboardNextBtn.setText(t("开始校准"));
        } else {
            onboardBody.setText(t("第 3 步：试按。屏幕上按一下任意虚拟键，能亮就说明输入通了。"));
            onboardNextBtn.setText(t("完成"));
        }
    }
}
