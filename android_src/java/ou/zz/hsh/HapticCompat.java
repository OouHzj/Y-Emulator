package ou.zz.hsh;

import android.content.Context;
import android.os.Build;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;

// R1814: 零 deprecation 告警震动兼容层（API 31+ 使用 VibratorManager，API 26-30 使用 VibrationEffect，API 21-25 安全降级）
final class HapticCompat {

    private HapticCompat() {}

    static void vibrateTap(Context ctx, long ms) {
        if (ctx == null || ms <= 0L) return;
        try {
            Vibrator v = getVibrator(ctx);
            if (v == null || !v.hasVibrator()) return;
            if (Build.VERSION.SDK_INT >= 26) {
                v.vibrate(VibrationEffect.createOneShot(ms, VibrationEffect.DEFAULT_AMPLITUDE));
            } else {
                vibrateLegacy(v, ms);
            }
        } catch (Throwable ignored) {
        }
    }

    private static Vibrator getVibrator(Context ctx) {
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager vm = (VibratorManager) ctx.getSystemService(Context.VIBRATOR_MANAGER_SERVICE);
            return vm != null ? vm.getDefaultVibrator() : null;
        }
        return getLegacyVibrator(ctx);
    }

    @SuppressWarnings("deprecation")
    private static Vibrator getLegacyVibrator(Context ctx) {
        return (Vibrator) ctx.getSystemService(Context.VIBRATOR_SERVICE);
    }

    @SuppressWarnings("deprecation")
    private static void vibrateLegacy(Vibrator v, long ms) {
        v.vibrate(ms);
    }
}
