package ou.zz.hsh;

import android.app.Activity;
import android.content.Context;
import android.hardware.input.InputManager;
import android.os.Handler;
import android.os.Looper;
import android.view.InputDevice;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

// R1820: 蓝牙 / USB 外接手柄热插拔监听、品牌识别与死区调节模块（独立于 YActivity，零块注释）
// 零新增 Android 权限（使用系统标准 InputManager.InputDeviceListener）
final class GamepadManager {

    interface Host {
        void onGamepadStatusToast(String msg);
        void onApplyBrandPreset(int presetIdx);
        void onDeadzoneChanged(int percent);
    }

    static final class ControllerInfo {
        final int id;
        final String name;
        final String brand;
        final int recommendedPreset;

        ControllerInfo(int id, String name, String brand, int recommendedPreset) {
            this.id = id;
            this.name = name;
            this.brand = brand;
            this.recommendedPreset = recommendedPreset;
        }
    }

    private final Activity act;
    private final Host host;
    private final InputManager inputMgr;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private boolean registered = false;

    private final InputManager.InputDeviceListener listener = new InputManager.InputDeviceListener() {
        @Override
        public void onInputDeviceAdded(int deviceId) {
            ControllerInfo info = inspectDevice(deviceId);
            if (info != null && host != null) {
                host.onGamepadStatusToast("已连接手柄：" + info.name + "（" + info.brand + "）");
            }
        }

        @Override
        public void onInputDeviceRemoved(int deviceId) {
            if (host != null) {
                host.onGamepadStatusToast("外接手柄已断开（当前剩余 " + listConnected().size() + " 个）");
            }
        }

        @Override
        public void onInputDeviceChanged(int deviceId) {
            // 保持静默，避免蓝牙省电状态切换重复弹提示
        }
    };

    GamepadManager(Activity act, Host host) {
        this.act = act;
        this.host = host;
        InputManager im = null;
        try {
            im = (InputManager) act.getSystemService(Context.INPUT_SERVICE);
        } catch (Throwable ignored) { }
        this.inputMgr = im;
    }

    void startListening() {
        if (inputMgr == null || registered) return;
        try {
            inputMgr.registerInputDeviceListener(listener, mainHandler);
            registered = true;
        } catch (Throwable ignored) { }
    }

    void stopListening() {
        if (inputMgr == null || !registered) return;
        try {
            inputMgr.unregisterInputDeviceListener(listener);
        } catch (Throwable ignored) { }
        registered = false;
    }

    static boolean isGamepadDevice(InputDevice dev) {
        if (dev == null) return false;
        final int src = dev.getSources();
        final boolean hasPad = (src & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD;
        final boolean hasJoy = (src & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
        return hasPad || hasJoy;
    }

    static String detectBrandName(String rawName) {
        if (rawName == null) return "通用手柄";
        final String s = rawName.toLowerCase(Locale.US);
        if (s.contains("8bitdo") || s.contains("sn30") || s.contains("sf30") || s.contains("pro 2")) {
            return "8BitDo";
        }
        if (s.contains("nintendo") || s.contains("joy-con") || s.contains("pro controller") || s.contains("switch")) {
            return "Switch";
        }
        if (s.contains("xbox") || s.contains("x-box") || s.contains("microsoft") || s.contains("xinput")) {
            return "Xbox";
        }
        if (s.contains("dualsense") || s.contains("dualshock") || s.contains("playstation")
                || s.contains("sony") || s.contains("wireless controller")) {
            return "PlayStation";
        }
        return "通用手柄";
    }

    static int recommendedPreset(String brand) {
        return "Switch".equals(brand) ? 1 : 0;
    }

    static float deadzoneFromPercent(int pct) {
        final int clamped = Math.max(15, Math.min(60, pct));
        return clamped / 100.0f;
    }

    private ControllerInfo inspectDevice(int deviceId) {
        try {
            final InputDevice dev = InputDevice.getDevice(deviceId);
            if (!isGamepadDevice(dev)) return null;
            final String nm = dev.getName() != null ? dev.getName() : ("Controller #" + deviceId);
            final String br = detectBrandName(nm);
            return new ControllerInfo(deviceId, nm, br, recommendedPreset(br));
        } catch (Throwable ignored) {
            return null;
        }
    }

    List<ControllerInfo> listConnected() {
        List<ControllerInfo> out = new ArrayList<>();
        try {
            final int[] ids = InputDevice.getDeviceIds();
            if (ids == null) return out;
            for (int id : ids) {
                ControllerInfo ci = inspectDevice(id);
                if (ci != null) out.add(ci);
            }
        } catch (Throwable ignored) { }
        return out;
    }

    void showControllersDialog(final boolean dark, final int bg, final int fg, final int accent,
                               final int currentDeadzonePct) {
        final android.util.DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int lang = act.getSharedPreferences("y", android.content.Context.MODE_PRIVATE).getInt("ui.lang", 0);
        final List<ControllerInfo> list = listConnected();

        ScrollView sv = new ScrollView(act);
        LinearLayout root = new LinearLayout(act);
        root.setOrientation(LinearLayout.VERTICAL);
        final int pad = UiStyle.dp(dm, 16f);
        root.setPadding(pad, pad, pad, pad);
        UiStyle.styleDialogSurface(root, dark, bg, dm);

        TextView summary = new TextView(act);
        summary.setText(list.isEmpty()
                ? I18nCatalog.translate(lang, "当前未检测到蓝牙 / USB 外接手柄。\n配对或插入 Xbox / Switch / PlayStation / 8BitDo 手柄后将自动识别并热插拔生效。")
                : I18nCatalog.translate(lang, "已连接 ") + list.size() + I18nCatalog.translate(lang, " 个外接手柄（支持即插即用，与虚拟按键自动叠加）："));
        summary.setTextColor(fg);
        summary.setTextSize(13.5f);
        summary.setPadding(0, 0, 0, UiStyle.dp(dm, 10f));
        root.addView(summary);

        for (final ControllerInfo ci : list) {
            LinearLayout card = new LinearLayout(act);
            card.setOrientation(LinearLayout.VERTICAL);
            UiStyle.styleCard(card, dark, accent, dm);

            TextView nameTv = new TextView(act);
            nameTv.setText(ci.name);
            nameTv.setTextColor(fg);
            nameTv.setTextSize(14f);
            nameTv.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
            card.addView(nameTv);

            TextView metaTv = new TextView(act);
            final String rec = ci.recommendedPreset == 1
                    ? I18nCatalog.translate(lang, "建议布局：互换 AB/XY（任天堂风格）")
                    : I18nCatalog.translate(lang, "建议布局：标准 Xbox/PS");
            metaTv.setText(I18nCatalog.translate(lang, "识别品牌：") + ci.brand
                    + " · " + I18nCatalog.translate(lang, "设备 #") + ci.id + "\n" + rec);
            metaTv.setTextColor((fg & 0x00FFFFFF) | 0xBB000000);
            metaTv.setTextSize(12f);
            metaTv.setPadding(0, UiStyle.dp(dm, 3f), 0, UiStyle.dp(dm, 6f));
            card.addView(metaTv);

            android.widget.Button applyBtn = new android.widget.Button(act);
            applyBtn.setText(I18nCatalog.translate(lang, "一键套用 ") + ci.brand + I18nCatalog.translate(lang, " 推荐键位"));
            UiStyle.styleCompactPill(applyBtn, true, true, dark, fg, accent, dm);
            applyBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (host != null) host.onApplyBrandPreset(ci.recommendedPreset);
                }
            });
            card.addView(applyBtn);
            root.addView(card);
        }

        // R1880: 摇杆死区原位直选芯片（点击即时刷新高亮态与当前百分比，全双语）
        LinearLayout dzCard = new LinearLayout(act);
        dzCard.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(dzCard, dark, accent, dm);
        final TextView dzTv = new TextView(act);
        dzTv.setText(I18nCatalog.translate(lang, "外接手柄摇杆死区：当前 ") + currentDeadzonePct + "%"
                + I18nCatalog.translate(lang, "（防止旧手柄轻微漂移）"));
        dzTv.setTextColor(fg);
        dzTv.setTextSize(13f);
        dzTv.setPadding(0, 0, 0, UiStyle.dp(dm, 6f));
        dzCard.addView(dzTv);

        LinearLayout dzRow = new LinearLayout(act);
        dzRow.setOrientation(LinearLayout.HORIZONTAL);
        final int[] presets = { 20, 30, 40, 50 };
        final android.widget.Button[] dzBtns = new android.widget.Button[presets.length];
        for (int i = 0; i < presets.length; i++) {
            final int pct = presets[i];
            final android.widget.Button b = new android.widget.Button(act);
            b.setText(pct + "%");
            UiStyle.styleSegmentPill(b, pct == currentDeadzonePct, dark, fg, accent, dm);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
            if (i > 0) blp.leftMargin = UiStyle.dp(dm, 5f);
            b.setLayoutParams(blp);
            b.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (host != null) host.onDeadzoneChanged(pct);
                    dzTv.setText(I18nCatalog.translate(lang, "外接手柄摇杆死区：当前 ") + pct + "%"
                            + I18nCatalog.translate(lang, "（防止旧手柄轻微漂移）"));
                    for (int k = 0; k < presets.length; k++) {
                        UiStyle.styleSegmentPill(dzBtns[k], presets[k] == pct, dark, fg, accent, dm);
                    }
                }
            });
            dzBtns[i] = b;
            dzRow.addView(b);
        }
        dzCard.addView(dzRow);
        root.addView(dzCard);

        sv.addView(root);
        UiStyle.themedDialog(act, dark)
                .setTitle(I18nCatalog.translate(lang, "外接蓝牙 / USB 手柄"))
                .setView(sv)
                .setPositiveButton(I18nCatalog.translate(lang, "关闭"), null)
                .show();
    }
}
