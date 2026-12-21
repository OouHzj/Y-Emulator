package ou.zz.hsh;

import android.content.SharedPreferences;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.os.Build;
import android.util.Log;

// R1828: 独立 Android 音频会话管理（API 27+ 优先 AAudio 48kHz DSP，低版本/录屏无缝回落 AudioTrack，零块注释）
final class AudioSessionHelper {

    interface Host {
        SharedPreferences prefs();
        int nativeSampleRate();
        int nativePopAudio(short[] buf);
        boolean nativeAudioStart(float vol, boolean muted);
        void nativeAudioStop();
        void nativeAudioSetGain(float vol, boolean muted);
        void onAudioSamples(short[] buf, int pairs);
    }

    private final Host host;
    private final SharedPreferences prefs;

    private AudioTrack audioTrack = null;
    private Thread audioThread = null;
    private volatile boolean audioRun = false;
    private boolean audioOK = false;
    private boolean aaudioOn = false;        // R1809: AAudio 低延迟原生音频活跃标志
    private boolean preferAudioTrack = false; // R1809: MP4 录屏期间临时回落 AudioTrack 以保持 AAC 旁路抽头
    private float audioVol = 0.8f;
    private boolean audioMuted = false;
    private int perGameVolPct = -1;       // R1837: 逐游戏独立音量覆盖（-1=跟随全局，0..100=覆盖）
    private long audioPairs = 0;          // 已播样本对（诊断）

    AudioSessionHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    boolean isAaudioOn() { return aaudioOn; }
    boolean isPreferAudioTrack() { return preferAudioTrack; }
    long getAudioPairs() { return audioPairs; }

    void setPreferAudioTrackAndRestart(boolean prefer) {
        preferAudioTrack = prefer;
        stopAudio();
        startAudio();
    }

    void startAudio() {
        if (audioOK || audioRun || aaudioOn) return;
        audioVol = prefs.getFloat("audio.vol", 0.8f);
        audioMuted = prefs.getBoolean("audio.muted", false);
        final int rate = host.nativeSampleRate();
        if (rate <= 0) {
            Log.i("YCore", "音频：核未提供采样率，跳过");
            return;
        }
        if (!preferAudioTrack && Build.VERSION.SDK_INT >= 27) {
            try {
                if (host.nativeAudioStart(audioVol, audioMuted)) {
                    aaudioOn = true;
                    audioOK = true;
                    Log.i("YCore", "音频：已启用 AAudio 原生低延迟后端（核=" + rate + "Hz -> 48000Hz DSP）");
                    return;
                }
            } catch (Throwable t) {
                Log.i("YCore", "音频：AAudio 尝试异常 " + t + "，回退 AudioTrack");
            }
        }
        try {
            final int minBuf = AudioTrack.getMinBufferSize(rate,
                    AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT);
            if (minBuf <= 0) {
                Log.i("YCore", "音频：设备不支持，静音降级");
                return;
            }
            audioTrack = new AudioTrack.Builder()
                    .setAudioAttributes(new AudioAttributes.Builder()
                            .setUsage(AudioAttributes.USAGE_GAME)
                            .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                            .build())
                    .setAudioFormat(new AudioFormat.Builder()
                            .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                            .setSampleRate(rate)
                            .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO)
                            .build())
                    .setBufferSizeInBytes(minBuf * 2)
                    .setTransferMode(AudioTrack.MODE_STREAM)
                    .build();
            if (audioTrack.getState() != AudioTrack.STATE_INITIALIZED) {
                Log.i("YCore", "音频：AudioTrack 初始化失败，静音降级");
                audioTrack.release();
                audioTrack = null;
                return;
            }
            applyAudioVolume();
            audioTrack.play();
            audioOK = true;
            audioRun = true;
            audioThread = new Thread(new Runnable() {
                @Override public void run() {
                    final short[] buf = new short[1024 * 2];   // 1024 对
                    while (audioRun) {
                        final int got = host.nativePopAudio(buf);
                        if (got <= 0) {
                            try { Thread.sleep(4); } catch (InterruptedException ie) { break; }
                            continue;
                        }
                        audioTrack.write(buf, 0, got * 2);      // 阻塞写天然限速
                        audioPairs += got;
                        host.onAudioSamples(buf, got);   // R1234: 旁路抽头（不改变播放路径）
                    }
                }
            }, "y-audio");
            audioThread.start();
            Log.i("YCore", "音频：开始 " + rate + "Hz，缓冲 " + (minBuf * 2) + " 字节");
        } catch (Throwable t) {
            Log.i("YCore", "音频：异常 " + t + "，静音降级");
            audioOK = false;
        }
    }

    void stopAudio() {
        if (aaudioOn) {
            try { host.nativeAudioStop(); } catch (Throwable ignored) { }
            aaudioOn = false;
        }
        audioRun = false;
        if (audioThread != null) {
            try { audioThread.join(500); } catch (InterruptedException ignored) { }
            audioThread = null;
        }
        if (audioTrack != null) {
            try { audioTrack.pause(); audioTrack.flush(); } catch (Throwable ignored) { }
            audioTrack.release();
            audioTrack = null;
        }
        audioOK = false;
    }

    void applyAudioVolume() {
        final float effVol = (perGameVolPct >= 0)
                ? Math.max(0f, Math.min(1f, perGameVolPct / 100f))
                : Math.max(0f, Math.min(1f, audioVol));
        final boolean effMuted = audioMuted || (perGameVolPct == 0);
        final float v = effMuted ? 0f : effVol;
        if (aaudioOn) {
            try { host.nativeAudioSetGain(effVol, effMuted); } catch (Throwable ignored) { }
        }
        if (audioTrack == null) return;
        try { audioTrack.setVolume(v); } catch (Throwable ignored) { }
    }

    // R1837: 逐游戏独立音量实时生效（不污染全局 audio.vol 偏好）
    void applyPerGameVolumeOverride(int volPct) {
        perGameVolPct = (volPct < 0) ? -1 : Math.max(0, Math.min(100, volPct));
        applyAudioVolume();
    }

    void setAudioVolume(float v) {
        audioVol = Math.max(0f, Math.min(1f, v));
        applyAudioVolume();
        SharedPreferences.Editor ed = prefs.edit();
        ed.putFloat("audio.vol", audioVol);
        ed.apply();
    }

    void setAudioMuted(boolean m) {
        audioMuted = m;
        applyAudioVolume();
        SharedPreferences.Editor ed = prefs.edit();
        ed.putBoolean("audio.muted", m);
        ed.apply();
    }
}
