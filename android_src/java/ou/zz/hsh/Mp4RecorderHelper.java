package ou.zz.hsh;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.media.MediaCodec;
import android.media.MediaFormat;
import android.media.MediaMuxer;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.MediaStore;
import android.util.Log;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

// R1827: 独立 MP4/AAC/ZIP 录屏与截图引擎（从 YActivity.java 抽离，零块注释）
final class Mp4RecorderHelper {

    interface Host {
        int nativeScreenSize(int which);
        int nativeGrabNv12(int which, byte[] dst, int tw, int th);
        boolean nativeGrabPixels(int which, short[] dst, int tw, int th);
        int nativeSampleRate();
        File recDir();
        File getCacheDir();
        File getExternalFilesDir(String type);
        ContentResolver getContentResolver();
        SharedPreferences prefs();
        String t(String cn);
        void toast(String m);
        void setShotBtnText(String text);
        boolean isAaudioOn();
        boolean isPreferAudioTrack();
        void setPreferAudioTrackAndRestartAudio(boolean prefer);
    }

    private final Host host;
    private final SharedPreferences prefs;

    Mp4RecorderHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    private File recDir() { return host.recDir(); }

    // ===== R1235: 录屏质量 =====
    // { 名称, 分辨率缩放, 帧率, 码率倍数 }
    private static final Object[][] REC_PROFILES = {
        { "低", 0.5f, 15, 1 },
        { "中", 1.0f, 30, 2 },
        { "高", 1.0f, 30, 4 },
    };

    private int recQuality() {
        int q = prefs.getInt("rec.quality", 1);
        return Math.max(0, Math.min(REC_PROFILES.length - 1, q));
    }

    int getRecQuality() {
        return recQuality();
    }

    void setRecQuality(int idx) {
        int q = Math.max(0, Math.min(REC_PROFILES.length - 1, idx));
        prefs.edit().putInt("rec.quality", q).apply();
        host.toast(host.t("录屏质量：") + host.t((String) REC_PROFILES[q][0]));
    }

    void cycleRecQuality() {
        setRecQuality((recQuality() + 1) % REC_PROFILES.length);
    }

    private float recScale() { return (Float) REC_PROFILES[recQuality()][1]; }
    private int recFps() { return (Integer) REC_PROFILES[recQuality()][2]; }
    private int recBitMul() { return (Integer) REC_PROFILES[recQuality()][3]; }

    // 录制时长显示（每秒刷新）
    private long recStartMs = 0;
    private final Handler recUi = new Handler(Looper.getMainLooper());
    private final Runnable recTimer = new Runnable() {
        @Override public void run() {
            if (!recording) return;
            final long sec = (System.currentTimeMillis() - recStartMs) / 1000;
            host.setShotBtnText("● " + sec + "s");
            recUi.postDelayed(this, 1000);
        }
    };

    // ===== R1234: 录屏音频（抽头 + AAC）=====
    // 播放线程把同一批采样顺手写进这里；mp4 线程取走喂 AAC。
    private final short[] tapBuf = new short[1024 * 2 * 32];   // ~0.7 秒余量
    private int tapRd = 0, tapWr = 0, tapCount = 0;
    private volatile boolean mp4AudioOn = false;

    void pushAudio(short[] buf, int got) {
        tapPush(buf, got);
    }

    private void tapPush(short[] src, int pairs) {
        if (!mp4AudioOn) return;                    // 不录制时零开销
        final int n = pairs * 2;
        synchronized (tapBuf) {
            for (int i = 0; i < n; i++) {
                if (tapCount >= tapBuf.length) break;   // 满了就丢（宁可丢也不阻塞播放）
                tapBuf[tapWr] = src[i];
                tapWr = (tapWr + 1) % tapBuf.length;
                tapCount++;
            }
        }
    }

    private int tapPull(short[] dst, int maxShorts) {
        synchronized (tapBuf) {
            final int n = Math.min(maxShorts, tapCount);
            for (int i = 0; i < n; i++) {
                dst[i] = tapBuf[tapRd];
                tapRd = (tapRd + 1) % tapBuf.length;
            }
            tapCount -= n;
            return n;
        }
    }

    private void tapReset() {
        synchronized (tapBuf) {
            tapRd = tapWr = 0;
            tapCount = 0;
        }
    }

    // ===== R1233: mp4 录屏（MediaCodec + MediaMuxer）=====
    private MediaCodec mp4Codec = null;
    private MediaMuxer mp4Muxer = null;
    private Thread mp4Thread = null;
    private volatile boolean mp4Running = false;
    private int mp4Track = -1;
    private int mp4W = 0, mp4H = 0;
    private String mp4Path = null;
    private boolean mp4MuxerStarted = false;
    private MediaCodec aacCodec = null;
    private int aacTrack = -1;
    private boolean mp4VideoFmt = false, mp4AudioFmt = false;   // R1234: 两条都到齐才 start
    private long aacPtsUs = 0;
    private long drainDeadlineMs = 0;

    boolean isRecording() { return recording; }
    boolean hasActiveMp4() { return mp4Codec != null || mp4Thread != null; }

    // 返回 true = mp4 通道就绪；false = 不支持，调用方回退 ZIP
    private boolean startMp4Recorder() {
        final int wh = host.nativeScreenSize(0);
        if (wh <= 0) return false;
        final float sc = recScale();               // R1235: 按档位缩放
        mp4W = (int) (((wh >>> 16) & 0xFFFF) * sc) & ~1;   // 取偶
        mp4H = (int) ((wh & 0xFFFF) * sc) & ~1;
        if (mp4W <= 0 || mp4H <= 0) return false;

        try {
            mp4Codec = MediaCodec.createEncoderByType(
                    android.media.MediaFormat.MIMETYPE_VIDEO_AVC);
            final int fmt = MediaCodecCompat.pickVideoColorFormat(mp4Codec);
            MediaFormat f = MediaFormat.createVideoFormat(
                    android.media.MediaFormat.MIMETYPE_VIDEO_AVC, mp4W, mp4H);
            f.setInteger(android.media.MediaFormat.KEY_COLOR_FORMAT, fmt);
            f.setInteger(android.media.MediaFormat.KEY_BIT_RATE,
                    mp4W * mp4H * recBitMul());      // R1235: 档位决定码率
            f.setInteger(android.media.MediaFormat.KEY_FRAME_RATE, recFps());   // R1235
            f.setInteger(android.media.MediaFormat.KEY_I_FRAME_INTERVAL, 1);

            mp4Codec.configure(f, null, null,
                    android.media.MediaCodec.CONFIGURE_FLAG_ENCODE);
            mp4Codec.start();

            // R1236: 目录只有 recDir() 一个来源
            mp4Path = new File(recDir(), "Y-rec-" + System.currentTimeMillis() + ".mp4")
                    .getAbsolutePath();
            mp4Muxer = new MediaMuxer(mp4Path,
                    android.media.MediaMuxer.OutputFormat.MUXER_OUTPUT_MPEG_4);
            mp4Track = -1;
            mp4MuxerStarted = false;
            mp4VideoFmt = false;
            mp4AudioFmt = false;
            aacPtsUs = 0;

            // R1234: 音轨（AAC-LC）。失败则只有视频，不整体失败
            aacCodec = null;
            aacTrack = -1;
            try {
                final int sr = host.nativeSampleRate();
                MediaFormat af = MediaFormat.createAudioFormat(
                        android.media.MediaFormat.MIMETYPE_AUDIO_AAC,
                        sr > 0 ? sr : 48000, 2);
                af.setInteger(android.media.MediaFormat.KEY_AAC_PROFILE,
                        android.media.MediaCodecInfo.CodecProfileLevel.AACObjectLC);
                af.setInteger(android.media.MediaFormat.KEY_BIT_RATE, 128000);
                af.setInteger(android.media.MediaFormat.KEY_MAX_INPUT_SIZE, 16384);
                aacCodec = MediaCodec.createEncoderByType(
                        android.media.MediaFormat.MIMETYPE_AUDIO_AAC);
                aacCodec.configure(af, null, null,
                        android.media.MediaCodec.CONFIGURE_FLAG_ENCODE);
                aacCodec.start();
                tapReset();
                mp4AudioOn = true;      // 打开抽头
                Log.i("YCore", "录屏：音轨 AAC " + sr + "Hz");
            } catch (Throwable t) {
                Log.i("YCore", "录屏：音轨不可用（" + t + "），仅录视频");
                try { if (aacCodec != null) aacCodec.release(); } catch (Throwable ignored) { }
                aacCodec = null;
                mp4AudioOn = false;
            }

            recStartMs = System.currentTimeMillis();
            recUi.removeCallbacks(recTimer);
            recUi.postDelayed(recTimer, 1000);      // R1235: 时长显示
            mp4Running = true;
            mp4Thread = new Thread(new Runnable() {
                @Override public void run() { mp4Loop(); }
            }, "y-mp4");
            mp4Thread.start();
            Log.i("YCore", "录屏：mp4 " + mp4W + "x" + mp4H + " -> " + mp4Path);
            return true;
        } catch (Throwable t) {
            Log.i("YCore", "录屏：mp4 不可用（" + t + "），回退帧序列");
            releaseMp4();
            return false;
        }
    }

    private void mp4Loop() {
        final int need = mp4W * mp4H * 3 / 2;
        final byte[] nv12 = new byte[need];
        final android.media.MediaCodec.BufferInfo vInfo =
                new android.media.MediaCodec.BufferInfo();
        final android.media.MediaCodec.BufferInfo aInfo =
                new android.media.MediaCodec.BufferInfo();
        final short[] pcm = new short[4096];
        long ptsUs = 0;
        final long stepUs = 1000000L / Math.max(1, recFps());   // R1235: 档位帧率
        boolean vEos = false, aEos = false;

        try {
            while (true) {
                final boolean stopping = !mp4Running;

                // ---------- 视频：喂 ----------
                if (!vEos && !stopping) {
                    final int inIdx = mp4Codec.dequeueInputBuffer(5000);
                    if (inIdx >= 0) {
                        final ByteBuffer ib = mp4Codec.getInputBuffer(inIdx);
                        final int got = host.nativeGrabNv12(0, nv12, mp4W, mp4H);
                        if (got > 0 && ib != null) {
                            ib.clear();
                            final int n = Math.min(got, ib.capacity());
                            ib.put(nv12, 0, n);
                            mp4Codec.queueInputBuffer(inIdx, 0, n, ptsUs, 0);
                            ptsUs += stepUs;
                        } else {
                            mp4Codec.queueInputBuffer(inIdx, 0, 0, ptsUs, 0);
                        }
                    }
                } else if (!vEos) {
                    final int inIdx = mp4Codec.dequeueInputBuffer(5000);
                    if (inIdx >= 0) {
                        mp4Codec.queueInputBuffer(inIdx, 0, 0, ptsUs,
                                android.media.MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                        vEos = true;
                    }
                }

                // ---------- 音频：喂（从抽头取）----------
                if (aacCodec != null) {
                    if (!aEos && !stopping) {
                        final int inIdx = aacCodec.dequeueInputBuffer(0);
                        if (inIdx >= 0) {
                            final ByteBuffer ib = aacCodec.getInputBuffer(inIdx);
                            final int shorts = tapPull(pcm, Math.min(pcm.length, ib.capacity() / 2));
                            if (shorts > 0 && ib != null) {
                                ib.clear();
                                for (int k = 0; k < shorts; k++) ib.putShort(pcm[k]);
                                aacCodec.queueInputBuffer(inIdx, 0, shorts * 2, aacPtsUs, 0);
                                aacPtsUs += (long) (shorts / 2) * 1000000L
                                        / Math.max(1, host.nativeSampleRate());
                            } else {
                                aacCodec.queueInputBuffer(inIdx, 0, 0, aacPtsUs, 0);
                            }
                        }
                    } else if (!aEos) {
                        final int inIdx = aacCodec.dequeueInputBuffer(0);
                        if (inIdx >= 0) {
                            aacCodec.queueInputBuffer(inIdx, 0, 0, aacPtsUs,
                                    android.media.MediaCodec.BUFFER_FLAG_END_OF_STREAM);
                            aEos = true;
                        }
                    }
                } else {
                    aEos = true;      // 没有音轨时不影响视频收尾
                }

                // ---------- 视频：取 ----------
                int outIdx = mp4Codec.dequeueOutputBuffer(vInfo, 0);
                if (outIdx == android.media.MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                    mp4VideoFmt = true;
                    maybeStartMuxer();
                } else if (outIdx >= 0) {
                    writeMuxed(mp4Codec, outIdx, vInfo, true);
                    if ((vInfo.flags & android.media.MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) {
                        vEos = true;
                    }
                }

                // ---------- 音频：取 ----------
                if (aacCodec != null) {
                    int aOut = aacCodec.dequeueOutputBuffer(aInfo, 0);
                    if (aOut == android.media.MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) {
                        mp4AudioFmt = true;
                        maybeStartMuxer();
                    } else if (aOut >= 0) {
                        writeMuxed(aacCodec, aOut, aInfo, false);
                        if ((aInfo.flags & android.media.MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) {
                            aEos = true;
                        }
                    }
                }

                // ---------- 收尾判据 ----------
                if (vEos && aEos) break;
                if (stopping && drainDeadlineMs > 0
                        && System.currentTimeMillis() > drainDeadlineMs) {
                    Log.i("YCore", "录屏：收尾超时，强制结束（v=" + vEos + " a=" + aEos + "）");
                    break;
                }
            }
        } catch (Throwable t) {
            Log.i("YCore", "录屏：编码线程异常 " + t);
        } finally {
            Log.i("YCore", "录屏：编码线程结束");
        }
    }

    // R1234: 两条轨的格式都到齐才 addTrack + start（start 只能一次）
    private void maybeStartMuxer() {
        if (mp4MuxerStarted) return;
        if (!mp4VideoFmt) return;
        if (aacCodec != null && !mp4AudioFmt) return;
        try {
            mp4Track = mp4Muxer.addTrack(mp4Codec.getOutputFormat());
            if (aacCodec != null) {
                aacTrack = mp4Muxer.addTrack(aacCodec.getOutputFormat());
            }
            mp4Muxer.start();
            mp4MuxerStarted = true;
            Log.i("YCore", "录屏：muxer 已启动（轨数 " + (aacCodec != null ? 2 : 1) + "）");
        } catch (Throwable t) {
            Log.i("YCore", "录屏：muxer 启动失败 " + t);
        }
    }

    private void writeMuxed(MediaCodec codec, int outIdx,
                            android.media.MediaCodec.BufferInfo info, boolean isVideo) {
        final ByteBuffer ob = codec.getOutputBuffer(outIdx);
        if (ob != null && info.size > 0 && mp4MuxerStarted
                && (info.flags & android.media.MediaCodec.BUFFER_FLAG_CODEC_CONFIG) == 0) {
            final int track = isVideo ? mp4Track : aacTrack;
            if (track >= 0) {
                ob.position(info.offset);
                ob.limit(info.offset + info.size);
                try { mp4Muxer.writeSampleData(track, ob, info); } catch (Throwable t) {
                    Log.i("YCore", "录屏：写样本失败 " + t);
                }
            }
        }
        codec.releaseOutputBuffer(outIdx, false);
    }

    void stopMp4Recorder() {
        mp4Running = false;
        drainDeadlineMs = System.currentTimeMillis() + 1500;   // 收尾上限 1.5 秒
        if (mp4Thread != null) {
            try { mp4Thread.join(3000); } catch (InterruptedException ignored) { }
            mp4Thread = null;
        }
        releaseMp4();
        if (mp4Path != null) {
            File f = new File(mp4Path);
            host.toast(host.t("录屏已保存：") + f.getName()
                    + "（" + (f.exists() ? (f.length() / 1024) : 0) + " KB）");
        }
    }

    private void releaseMp4() {
        mp4AudioOn = false;   // R1234: 先关抽头
        try { if (aacCodec != null) { aacCodec.stop(); aacCodec.release(); } } catch (Throwable ignored) { }
        aacCodec = null;
        aacTrack = -1;
        try { if (mp4Codec != null) { mp4Codec.stop(); mp4Codec.release(); } } catch (Throwable ignored) { }
        mp4Codec = null;
        try {
            if (mp4Muxer != null) {
                if (mp4MuxerStarted) mp4Muxer.stop();
                mp4Muxer.release();
            }
        } catch (Throwable ignored) { }
        mp4Muxer = null;
        mp4MuxerStarted = false;
        mp4Track = -1;
    }

    // ===== R1219: 截图 / 录屏 =====
    private boolean recording = false;
    private int recFrame = 0;
    private File recDir = null;
    private static final int REC_MAX = 600;      // 上限 600 帧
    private static final int REC_EVERY = 6;      // 保留常量：原生侧若加回调则按帧计数
    private final Handler recHandler = new Handler(Looper.getMainLooper());
    private final Runnable recTick = new Runnable() {
        @Override public void run() {
            if (!recording) return;
            recordTick();
            if (recording) recHandler.postDelayed(this, 100);   // ≈10fps
        }
    };

    // 把一块屏抓成 Bitmap（tw/th 等于原尺寸即 1:1）
    private Bitmap grabBitmap(int which, int tw, int th) {
        final short[] px = new short[tw * th];
        if (!host.nativeGrabPixels(which, px, tw, th)) return null;
        final int[] argb = new int[tw * th];
        for (int k = 0; k < px.length; k++) {
            final int v = px[k] & 0xFFFF;
            final int r = ((v >> 11) & 0x1F) * 255 / 31;
            final int g = ((v >> 5) & 0x3F) * 255 / 63;
            final int b = (v & 0x1F) * 255 / 31;
            argb[k] = 0xFF000000 | (r << 16) | (g << 8) | b;
        }
        Bitmap bmp = Bitmap.createBitmap(tw, th, Bitmap.Config.ARGB_8888);
        bmp.setPixels(argb, 0, tw, 0, 0, tw, th);
        return bmp;
    }

    private Bitmap grabScreen0() {
        final int wh = host.nativeScreenSize(0);
        if (wh <= 0) return null;
        final int w = (wh >>> 16) & 0xFFFF, h = wh & 0xFFFF;
        return grabBitmap(0, w, h);
    }

    private void saveBitmapToGallery(Bitmap bmp, String name) {
        try {
            String rel = "Pictures/Y";
            if (Build.VERSION.SDK_INT >= 29) {
                ContentValues cv = new ContentValues();
                cv.put(MediaStore.Images.Media.DISPLAY_NAME, name);
                cv.put(MediaStore.Images.Media.MIME_TYPE, "image/png");
                cv.put(MediaStore.Images.Media.RELATIVE_PATH, rel);
                Uri uri = host.getContentResolver()
                        .insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, cv);
                if (uri == null) { host.toast(host.t("截图失败：无法创建相册条目")); return; }
                OutputStream os = host.getContentResolver().openOutputStream(uri);
                bmp.compress(Bitmap.CompressFormat.PNG, 100, os);
                os.close();
            } else {
                File dir = new File(host.getExternalFilesDir(Environment.DIRECTORY_PICTURES), "Y");
                if (!dir.exists()) dir.mkdirs();
                FileOutputStream fo = new FileOutputStream(new File(dir, name));
                bmp.compress(Bitmap.CompressFormat.PNG, 100, fo);
                fo.close();
            }
            host.toast(host.t("已保存 ") + name);
            Log.i("YCore", "截图：已保存 " + name);
        } catch (Throwable t) {
            host.toast(host.t("截图失败：") + t);
            Log.i("YCore", "截图失败 " + t);
        } finally {
            bmp.recycle();
        }
    }

    void takeScreenshot() {
        Bitmap bmp = grabScreen0();
        if (bmp == null) { host.toast(host.t("截图失败：核未提供画面")); return; }
        saveBitmapToGallery(bmp, "Y-" + System.currentTimeMillis() + ".png");
    }

    void toggleRecording() {
        if (!recording) {
            // R1809: 若当前启用 AAudio，录屏前切至 AudioTrack 确保 MP4 AAC 音轨抽头 100% 录到声音
            if (host.isAaudioOn()) {
                host.setPreferAudioTrackAndRestartAudio(true);
            }
            // R1233: 优先 mp4；编码器不可用才回退帧序列（并明确告知）
            if (startMp4Recorder()) {
                recording = true;          // 复用同一开关，便于 UI 显示"● 录制中"
                host.toast(host.t("开始录屏（mp4 30fps）"));
                return;
            }
            if (host.isPreferAudioTrack()) {
                host.setPreferAudioTrackAndRestartAudio(false);
            }
            recDir = new File(host.getCacheDir(), "rec");
            if (recDir.exists()) {
                File[] old = recDir.listFiles();
                if (old != null) for (File f : old) f.delete();
            } else {
                recDir.mkdirs();
            }
            recFrame = 0;
            recStartMs = System.currentTimeMillis();
            recording = true;
            recHandler.postDelayed(recTick, 100);   // R1219c: 定时取帧
            host.toast(host.t("开始录屏（约 10fps，上限 ") + REC_MAX + host.t(" 帧）"));
            Log.i("YCore", "录屏：开始");
        } else {
            recording = false;
            recHandler.removeCallbacks(recTick);
            if (mp4Thread != null || mp4Codec != null) {
                recUi.removeCallbacks(recTimer);        // R1235: 停表
                stopMp4Recorder();          // R1233: mp4 收尾（含 EOS drain）
                host.setShotBtnText(host.t("截图"));
                if (host.isPreferAudioTrack()) {
                    host.setPreferAudioTrackAndRestartAudio(false);
                }
                return;
            }
            host.toast(host.t("结束录屏，打包中…"));
            packRecording();
        }
    }

    private void recordTick() {
        if (!recording) return;
        if (recFrame >= REC_MAX) {
            recording = false;
            recHandler.removeCallbacks(recTick);
            host.toast(host.t("达到 ") + REC_MAX + host.t(" 帧上限，自动结束"));
            packRecording();
            return;
        }
        Bitmap bmp = grabScreen0();
        if (bmp == null) return;
        try {
            File f = new File(recDir, String.format(Locale.US, "f%05d.png", recFrame));
            FileOutputStream fo = new FileOutputStream(f);
            bmp.compress(Bitmap.CompressFormat.PNG, 90, fo);
            fo.close();
            recFrame++;
        } catch (Throwable t) {
            Log.i("YCore", "录屏：写帧失败 " + t);
            recording = false;
        } finally {
            bmp.recycle();
        }
    }

    private void packRecording() {
        if (recDir == null || recFrame <= 0) { host.toast(host.t("没有录到帧")); return; }
        final String zipName = "Y-rec-" + System.currentTimeMillis() + ".zip";
        try {
            File tmp = new File(host.getCacheDir(), zipName);
            ZipOutputStream zos = new ZipOutputStream(new BufferedOutputStream(
                    new FileOutputStream(tmp)));
            File[] fs = recDir.listFiles();
            if (fs != null) {
                Arrays.sort(fs);
                byte[] buf = new byte[16384];
                for (File f : fs) {
                    zos.putNextEntry(new ZipEntry(f.getName()));
                    FileInputStream fi = new FileInputStream(f);
                    int n;
                    while ((n = fi.read(buf)) > 0) zos.write(buf, 0, n);
                    fi.close();
                    zos.closeEntry();
                }
            }
            zos.close();
            File dir = recDir();
            File dst = new File(dir, zipName);
            FileInputStream fi2 = new FileInputStream(tmp);
            FileOutputStream fo2 = new FileOutputStream(dst);
            byte[] b2 = new byte[16384];
            int n2;
            while ((n2 = fi2.read(b2)) > 0) fo2.write(b2, 0, n2);
            fi2.close();
            fo2.close();
            tmp.delete();
            host.toast(host.t("录屏已保存：") + dst.getName() + " (" + recFrame + host.t(" 帧）"));
            Log.i("YCore", "录屏：打包完成 " + dst + " 帧数=" + recFrame);
        } catch (Throwable t) {
            host.toast(host.t("打包失败：") + t);
            Log.i("YCore", "录屏：打包失败 " + t);
        }
    }

    void onDestroyCleanup() {
        recording = false;
        recHandler.removeCallbacks(recTick);   // R1219: 退出时别留定时器
        recUi.removeCallbacks(recTimer);   // R1235: 退出时停表
        if (REC_EVERY < 0) Log.i("YCore", "");
    }
}
