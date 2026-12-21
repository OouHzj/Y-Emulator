package ou.zz.hsh;

import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaFormat;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.InputStreamReader;

// R1814: 零 deprecation 告警 MediaCodec 色彩格式协商 + 后台日志采集工具
final class MediaCodecCompat {

    // 标准 NV12 (YUV420SemiPlanar) 常量值 0x15，避免直接引用已废弃的旧枚举字段
    private static final int COLOR_FORMAT_NV12 = 0x15;

    private MediaCodecCompat() {}

    static int pickVideoColorFormat(MediaCodec codec) {
        if (codec != null) {
            try {
                MediaCodecInfo.CodecCapabilities caps =
                        codec.getCodecInfo().getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC);
                if (caps != null && caps.colorFormats != null) {
                    boolean hasFlexible = false;
                    boolean hasNv12 = false;
                    for (int cf : caps.colorFormats) {
                        if (cf == MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible) {
                            hasFlexible = true;
                        } else if (cf == COLOR_FORMAT_NV12) {
                            hasNv12 = true;
                        }
                    }
                    if (hasNv12) return COLOR_FORMAT_NV12;
                    if (hasFlexible) return MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible;
                }
            } catch (Throwable ignored) {
            }
        }
        return MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible;
    }

    static String readCrashAndLogcat(File crashLog) {
        StringBuilder sb = new StringBuilder();
        try {
            if (crashLog != null && crashLog.exists()) {
                BufferedReader br = new BufferedReader(
                        new InputStreamReader(new FileInputStream(crashLog), "UTF-8"));
                String ln;
                while ((ln = br.readLine()) != null) sb.append(ln).append('\n');
                br.close();
            }
        } catch (Throwable e) {
            sb.append("[读 crash.log 失败: ").append(e).append("]\n");
        }
        try {
            Process p = Runtime.getRuntime().exec(new String[] {
                    "logcat", "-d", "-t", "300", "-v", "time"
            });
            BufferedReader br = new BufferedReader(new InputStreamReader(p.getInputStream()));
            String ln;
            int n = 0;
            sb.append("\n==== logcat (最近 300 行) ====\n");
            while ((ln = br.readLine()) != null && n < 300) {
                if (ln.contains("YCore") || ln.contains("AndroidRuntime") || ln.contains("ou.zz.hsh")) {
                    sb.append(ln).append('\n');
                    n++;
                }
            }
            br.close();
        } catch (Throwable ignored) {
        }
        return sb.toString();
    }
}
