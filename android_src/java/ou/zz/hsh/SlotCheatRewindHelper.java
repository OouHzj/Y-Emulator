package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ContentValues;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Date;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

// R1832: 独立 10 槽存档/缩略图、金手指、倒带与录屏文件管理模块（从 YActivity.java 抽离，零块注释）
final class SlotCheatRewindHelper {

    static final int SLOT_COUNT = 10;
    private static final int THUMB_W = 160, THUMB_H = 120;

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        boolean themeIsDark();
        int[] currentPalette();
        int paletteIdx();
        String t(String cn);
        void toast(String m);
        File recDir();
        Uri recUri(File f);
        int nativeSaveSize();
        int nativeSaveState(byte[] buf);
        boolean nativeLoadState(byte[] buf);
        boolean nativeGrabThumb(short[] dst, int tw, int th);
        int nativeCheatCount();
        String nativeCheatName(int idx);
        String nativeCheatDesc(int idx);
        boolean nativeCheatEnabled(int idx);
        void nativeSetCheat(int idx, boolean on);
        int nativeMemAccessible();
        int nativeCheatText(String codes);
        void nativeRewindConfig(boolean on, int snaps, int maxBytes, int stride);
        boolean nativeRewindPop();
        void onDialogsUpdated(AlertDialog slots, AlertDialog cheats, AlertDialog recs);
    }

    private final Host host;
    private final SharedPreferences prefs;
    private boolean rewindOn = false;
    private AlertDialog dlgSlots = null;
    private AlertDialog dlgCheats = null;
    private AlertDialog dlgRecs = null;
    // R1838: 读档前防误触撤销快照（上限 32 MB，换游戏自动清空）
    private static final int MAX_UNDO_BYTES = 32 * 1024 * 1024;
    private byte[] undoStateBuf = null;
    private String undoTag = "";
    private long undoStampMs = 0L;
    // R1849: 当前游戏指纹键（按游戏隔离专属自动存档槽，杜绝换游戏互相覆盖）
    private String curGameKey = "";

    SlotCheatRewindHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    boolean isRewindOn() { return rewindOn; }
    private String t(String cn) { return host.t(cn); }
    private void toast(String m) { host.toast(m); }
    private File recDir() { return host.recDir(); }
    private Uri recUri(File f) { return host.recUri(f); }
    private int nativeSaveSize() { return host.nativeSaveSize(); }
    private int nativeSaveState(byte[] b) { return host.nativeSaveState(b); }
    private boolean nativeLoadState(byte[] b) { return host.nativeLoadState(b); }
    private boolean nativeGrabThumb(short[] d, int w, int h) { return host.nativeGrabThumb(d, w, h); }
    private int nativeCheatCount() { return host.nativeCheatCount(); }
    private String nativeCheatName(int i) { return host.nativeCheatName(i); }
    private String nativeCheatDesc(int i) { return host.nativeCheatDesc(i); }
    private boolean nativeCheatEnabled(int i) { return host.nativeCheatEnabled(i); }
    private void nativeSetCheat(int i, boolean on) { host.nativeSetCheat(i, on); }
    private void nativeRewindConfig(boolean on, int s, int mb, int st) { host.nativeRewindConfig(on, s, mb, st); }
    private boolean nativeRewindPop() { return host.nativeRewindPop(); }

    // ===== R1261 / R1265: 倒带（环形快照 + 双向持久化）=====
    void triggerRestoreRewind() { restoreRewindFromPrefs(); }

    private void restoreRewindFromPrefs() {
        final boolean on = prefs.getBoolean("rewind.on", false);
        final int snaps = prefs.getInt("rewind.snaps", 8);
        final int bytes = prefs.getInt("rewind.bytes", 16 * 1024 * 1024);
        final int stride = prefs.getInt("rewind.stride", 60);
        rewindOn = on;
        if (on) {
            nativeRewindConfig(true, snaps, bytes, stride);
            Log.i("YCore", "倒带已按偏好恢复（snaps=" + snaps + " stride=" + stride + "）");
        } else {
            nativeRewindConfig(false, snaps, bytes, stride);
        }
    }

    private void saveRewindPrefs(boolean on) {
        prefs.edit()
                .putBoolean("rewind.on", on)
                .putInt("rewind.snaps", 8)
                .putInt("rewind.bytes", 16 * 1024 * 1024)
                .putInt("rewind.stride", 60)
                .apply();
    }

    void triggerShowRewindDialog() { showRewindDialog(); }

    private void showRewindDialog() {
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();

        LinearLayout box = DialogsHelper.makeSurface(act, dark, bg);

        final UiStyle.SwitchTile rewTile = UiStyle.makeSwitchTile(
                act, t("实时倒带开关"),
                t("已开启（每 60 帧存 1 份，最多 8 份）"),
                t("已关闭（零额外内存开销）"),
                rewindOn, dark, fg, accent, dm);
        LinearLayout.LayoutParams tlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        tlp.bottomMargin = UiStyle.dp(dm, 10f);
        box.addView(rewTile.root, tlp);

        LinearLayout actRow = new LinearLayout(act);
        actRow.setOrientation(LinearLayout.HORIZONTAL);
        final Button stepBtn = new Button(act);
        stepBtn.setText(t("回退一步"));
        final Button clrBtn = new Button(act);
        clrBtn.setText(t("清空快照"));

        final Runnable syncUi = new Runnable() {
            @Override public void run() {
                UiStyle.updateSwitchTile(rewTile, rewindOn,
                        t("已开启（每 60 帧存 1 份，最多 8 份）"),
                        t("已关闭（零额外内存开销）"),
                        dark, fg, accent, dm);
                UiStyle.styleCompactPill(stepBtn, rewindOn, true, dark, fg, accent, dm);
                UiStyle.styleCompactPill(clrBtn, false, true, dark, fg, accent, dm);
            }
        };
        syncUi.run();

        rewTile.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                rewindOn = !rewindOn;
                if (rewindOn) {
                    nativeRewindConfig(true, 8, 16 * 1024 * 1024, 60);
                    toast(t("倒带已开启"));
                } else {
                    nativeRewindConfig(false, 0, 0, 1);
                    toast(t("倒带已关闭"));
                }
                saveRewindPrefs(rewindOn);   // R1265: 重启后仍然记得
                syncUi.run();
            }
        });

        stepBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (!rewindOn) { toast(t("倒带未开启")); return; }
                if (nativeRewindPop()) toast(t("已回退"));
                else toast(t("没有可回退的快照"));
            }
        });
        clrBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                nativeRewindConfig(rewindOn, 8, 16 * 1024 * 1024, 60);
                toast(t("快照已清空"));
            }
        });

        LinearLayout.LayoutParams b1 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        LinearLayout.LayoutParams b2 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        b2.leftMargin = UiStyle.dp(dm, 8f);
        actRow.addView(stepBtn, b1);
        actRow.addView(clrBtn, b2);
        box.addView(actRow);

        TextView tip = new TextView(act);
        tip.setText(t("开启后游戏每约 1 秒自动保留环形快照，可在控制中心或悬浮快捷栏随时一键时光倒流。"));
        tip.setTextColor((fg & 0x00FFFFFF) | 0xA8000000);
        tip.setTextSize(12f);
        tip.setPadding(UiStyle.dp(dm, 2f), UiStyle.dp(dm, 10f), UiStyle.dp(dm, 2f), 0);
        box.addView(tip);

        UiStyle.themedDialog(act, dark)
                .setTitle(t("倒带"))
                .setView(box)
                .setNegativeButton(t("关闭"), null)
                .show();
    }

    // ===== R1258: 金手指自由文本码 =====
    void triggerShowCheatTextDialog() { showCheatTextDialog(); }

    private void showCheatTextDialog() {
        if (host.nativeMemAccessible() == 0) {
            toast(t("当前核心不支持内存写入（该核尚未实现 MemAccessible）"));
            return;
        }
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();

        final EditText ed = new EditText(act);
        ed.setHint(t("例：0010:63;C000:99（多条用 ; 分隔）"));
        ed.setText(prefs.getString("cheat.last", ""));   // R1265: 预填上次的码
        ed.setTextSize(14.5f);
        ed.setTextColor(fg);
        ed.setHintTextColor((fg & 0x00FFFFFF) | 0x80000000);
        ed.setSingleLine(false);
        ed.setMinLines(2);
        UiStyle.styleCard(ed, dark, accent, dm);
        LinearLayout box = DialogsHelper.makeSurface(act, dark, bg);
        box.addView(ed);

        UiStyle.themedDialog(act, dark)
                .setTitle(t("金手指码"))
                .setView(box)
                .setPositiveButton(t("写入"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) {
                        final String txt = ed.getText().toString();
                        if (txt.trim().length() == 0) { toast(t("码为空")); return; }
                        final int n = host.nativeCheatText(txt);
                        if (n > 0) prefs.edit().putString("cheat.last", txt).apply();   // R1265
                        if (n > 0) {
                            toast(t("已写入 ") + n + t(" 条"));
                        } else if (n == 0) {
                            toast(t("没有可执行的码（检查格式）"));
                        } else {
                            toast(t("该核不支持内存写入"));
                        }
                    }
                })
                .setNegativeButton(t("关闭"), null)
                .show();
    }

    // ===== R1236 / R1237: 录屏文件管理与播放/分享 =====
    private File[] recFiles() {
        File[] fs = recDir().listFiles();
        if (fs == null) return new File[0];
        final List<File> out = new ArrayList<File>();
        for (File f : fs) {
            final String n = f.getName();
            if (n.endsWith(".mp4") || n.endsWith(".zip")) out.add(f);
        }
        Collections.sort(out, new Comparator<File>() {
            @Override public int compare(File a, File b) {
                return Long.compare(b.lastModified(), a.lastModified());   // 时间倒序
            }
        });
        return out.toArray(new File[0]);
    }

    private void playRecording(File f) {
        try {
            Intent it = new Intent(Intent.ACTION_VIEW);
            it.setDataAndType(recUri(f), "video/mp4");
            it.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            host.activity().startActivity(it);
        } catch (Throwable t) {
            toast(t("找不到播放器：") + t);
        }
    }

    private void shareRecording(File f) {
        try {
            Intent it = new Intent(Intent.ACTION_SEND);
            it.setType(f.getName().endsWith(".mp4") ? "video/mp4" : "application/zip");
            it.putExtra(Intent.EXTRA_STREAM, recUri(f));
            it.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            host.activity().startActivity(Intent.createChooser(it, t("分享录屏")));
        } catch (Throwable t) {
            toast(t("分享失败：") + t);
        }
    }

    // R1236: 导出到系统相册（API>=29 无需权限）
    private void exportToGallery(File f) {
        if (Build.VERSION.SDK_INT < 29) {
            toast(t("导出需要在 Android 10 以上；当前请用文件管理器打开"));
            return;
        }
        try {
            Activity act = host.activity();
            ContentValues cv = new ContentValues();
            cv.put(MediaStore.Video.Media.DISPLAY_NAME, f.getName());
            cv.put(MediaStore.Video.Media.MIME_TYPE, "video/mp4");
            cv.put(MediaStore.Video.Media.RELATIVE_PATH, "Movies/Y");
            Uri uri = act.getContentResolver()
                    .insert(MediaStore.Video.Media.EXTERNAL_CONTENT_URI, cv);
            if (uri == null) { toast(t("导出失败：无法创建相册条目")); return; }
            OutputStream os = act.getContentResolver().openOutputStream(uri);
            FileInputStream fi = new FileInputStream(f);
            byte[] buf = new byte[65536];
            int n;
            while ((n = fi.read(buf)) > 0) os.write(buf, 0, n);
            fi.close();
            os.close();
            toast(t("已导出到相册：Movies/Y"));
        } catch (Throwable t) {
            toast(t("导出失败：") + t);
        }
    }

    void triggerShowRecordings() { showRecordings(); }

    private void showRecordings() {
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        dlgRecs = CaptureUiHelper.showRecordingsDialog(host.activity(), recFiles(), dark, bg, fg, accent, tr,
                new CaptureUiHelper.RecordingsActions() {
                    @Override public void onPlay(File f) { playRecording(f); }
                    @Override public void onZipInfo() { toast(t("ZIP 是帧序列，可用外部工具转成视频")); }
                    @Override public void onShare(File f) { shareRecording(f); }
                    @Override public void onExport(File f) { exportToGallery(f); }
                    @Override public void onDeleted(File f) {
                        toast(t("已删除：") + f.getName());
                    }
                    @Override public void onDeleteFailed() { toast(t("删除失败")); }
                    @Override public void onClearAll() {
                        int n = 0;
                        for (File f : recFiles()) if (f.delete()) n++;
                        toast(t("已删除 ") + n + t(" 个文件"));
                    }
                });
        host.onDialogsUpdated(dlgSlots, dlgCheats, dlgRecs);
    }

    // ===== R1217: 金手指（按名称持久化 + 装载后回放）=====
    private Set<String> cheatOnSet() {
        String raw = prefs.getString("cheat.on", "");
        Set<String> set = new LinkedHashSet<String>();
        if (raw != null && raw.length() > 0) {
            for (String s : raw.split("\n")) {
                if (s.length() > 0) set.add(s);
            }
        }
        return set;
    }

    private void cheatSaveSet(Set<String> set) {
        StringBuilder sb = new StringBuilder();
        for (String s : set) {
            if (sb.length() > 0) sb.append('\n');
            sb.append(s);
        }
        prefs.edit().putString("cheat.on", sb.toString()).apply();
    }

    void triggerApplyCheatsByName() { applyCheatsByName(); }

    private void applyCheatsByName() {
        final int n = nativeCheatCount();
        if (n <= 0) return;
        Set<String> want = cheatOnSet();
        int applied = 0;
        for (int i = 0; i < n; i++) {
            final String nm = nativeCheatName(i);
            final boolean on = want.contains(nm);
            nativeSetCheat(i, on);
            if (on) applied++;
        }
        Log.i("YCore", "金手指：回放 " + applied + "/" + n + " 条");
    }

    void triggerShowCheats() { showCheats(); }

    private void showCheats() {
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        dlgCheats = CheatsUiHelper.showCheatsDialog(host.activity(), dark, bg, fg, accent, tr,
                new CheatsUiHelper.CheatProvider() {
                    @Override public int count() { return nativeCheatCount(); }
                    @Override public String name(int idx) { return nativeCheatName(idx); }
                    @Override public String desc(int idx) { return nativeCheatDesc(idx); }
                    @Override public boolean enabled(int idx) { return nativeCheatEnabled(idx); }
                    @Override public void onToggle(int idx, String nm, boolean on) {
                        nativeSetCheat(idx, on);
                        Set<String> set = cheatOnSet();
                        if (on) set.add(nm); else set.remove(nm);
                        cheatSaveSet(set);
                        Log.i("YCore", "金手指：" + nm + (on ? " 开" : " 关"));
                    }
                });
        host.onDialogsUpdated(dlgSlots, dlgCheats, dlgRecs);
    }

    // ===== R1216: 存档槽（10 槽 + 真实缩略图）=====
    File saveDir() {
        File d = new File(host.activity().getFilesDir(), "saves");
        if (!d.exists()) d.mkdirs();
        return d;
    }

    void setCurrentGameKey(String rawKey) {
        if (rawKey == null || rawKey.length() == 0) {
            curGameKey = "";
            return;
        }
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < rawKey.length() && sb.length() < 56; i++) {
            char c = rawKey.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                    || (c >= '0' && c <= '9') || c == '_' || c == '-') {
                sb.append(c);
            }
        }
        curGameKey = sb.toString();
    }

    private String autoSlotBasename() {
        return curGameKey.length() > 0 ? ("slot_auto_" + curGameKey) : "slot_auto";
    }

    File slotFile(int i) { return new File(saveDir(), "slot" + i + ".sav"); }
    File slotThumb(int i) { return new File(saveDir(), "slot" + i + ".png"); }
    File autoSlotFile() { return new File(saveDir(), autoSlotBasename() + ".sav"); }
    File autoSlotThumb() { return new File(saveDir(), autoSlotBasename() + ".png"); }

    boolean hasAutoSlot() {
        File f = autoSlotFile();
        return f != null && f.exists() && f.length() > 0L;
    }

    String lastAutoSaveTimeText() {
        File f = autoSlotFile();
        if (f == null || !f.exists() || f.length() <= 0L) return "";
        return new SimpleDateFormat("HH:mm", Locale.US).format(new Date(f.lastModified()));
    }

    void clearUndoSnapshot() {
        undoStateBuf = null;
        undoTag = "";
        undoStampMs = 0L;
    }

    boolean hasUndoSnapshot() {
        return undoStateBuf != null && undoStateBuf.length > 0;
    }

    private String undoSummary() {
        if (!hasUndoSnapshot()) return "";
        String ts = new SimpleDateFormat("HH:mm:ss", Locale.US).format(new Date(undoStampMs));
        return undoTag + " · " + ts;
    }

    private void captureUndoSnapshot(String tag) {
        try {
            final int need = nativeSaveSize();
            if (need <= 0 || need > MAX_UNDO_BYTES) return;
            byte[] snap = new byte[need];
            final int got = nativeSaveState(snap);
            if (got <= 0) return;
            if (got < need) {
                byte[] trimmed = new byte[got];
                System.arraycopy(snap, 0, trimmed, 0, got);
                snap = trimmed;
            }
            undoStateBuf = snap;
            undoTag = (tag != null) ? tag : "";
            undoStampMs = System.currentTimeMillis();
        } catch (Throwable e) {
            Log.i("YCore", "撤销快照捕获跳过：" + e);
        }
    }

    boolean triggerUndoLastLoad() {
        if (!hasUndoSnapshot()) return false;
        byte[] target = undoStateBuf;
        // 允许连续点「撤销」实现撤销/重做往返
        byte[] beforeUndo = null;
        try {
            final int need = nativeSaveSize();
            if (need > 0 && need <= MAX_UNDO_BYTES) {
                byte[] curBuf = new byte[need];
                int got = nativeSaveState(curBuf);
                if (got > 0) {
                    beforeUndo = new byte[got];
                    System.arraycopy(curBuf, 0, beforeUndo, 0, got);
                }
            }
        } catch (Throwable ignored) { }
        final boolean ok = nativeLoadState(target);
        if (ok) {
            undoStateBuf = beforeUndo;
            undoTag = t("上次撤销前");
            undoStampMs = System.currentTimeMillis();
            Log.i("YCore", "读档撤销成功（" + target.length + " 字节）");
        }
        return ok;
    }

    private String fileSlotLabel(File f) {
        if (f == null || !f.exists() || f.length() <= 0) return t("（空）");
        String ts = new SimpleDateFormat("MM-dd HH:mm", Locale.US)
                .format(new Date(f.lastModified()));
        return ts + "  " + (f.length() / 1024) + " KB";
    }

    private String slotLabel(int i) {
        return fileSlotLabel(slotFile(i));
    }

    boolean triggerSaveToSlot(int i) { return saveToSlot(i); }
    boolean triggerLoadFromSlot(int i) { return loadFromSlot(i); }
    boolean triggerSaveAutoSlot() { return saveToFile(autoSlotFile(), autoSlotThumb(), "auto"); }
    boolean triggerLoadAutoSlot() { return loadFromFile(autoSlotFile(), t("读取自动槽前")); }

    private boolean saveToFile(File dst, File thumbDst, String label) {
        final int need = nativeSaveSize();
        if (need <= 0) return false;
        byte[] autoBuf = new byte[need];
        final int got = nativeSaveState(autoBuf);
        if (got <= 0) return false;
        if (!BackupRestoreHelper.atomicWriteBytes(dst, autoBuf, got)) {
            Log.i("YCore", "存档：" + label + " 原子写盘失败");
            return false;
        }
        saveThumbToFile(thumbDst);
        Log.i("YCore", "存档：" + label + " 写入 " + got + " 字节");
        return true;
    }

    private boolean loadFromFile(File src, String undoLabel) {
        if (src == null || !src.exists() || src.length() <= 0) return false;
        try {
            byte[] buf = new byte[(int) src.length()];
            FileInputStream fi = new FileInputStream(src);
            int off = 0;
            while (off < buf.length) {
                int n = fi.read(buf, off, buf.length - off);
                if (n <= 0) break;
                off += n;
            }
            fi.close();
            captureUndoSnapshot(undoLabel);
            final boolean ok = nativeLoadState(buf);
            Log.i("YCore", "读档：" + src.getName() + " " + (ok ? "成功" : "被拒") + "（" + off + " 字节）");
            return ok;
        } catch (Throwable e) {
            Log.i("YCore", "读档失败：" + e);
            return false;
        }
    }

    // 存到第 i 槽：先问大小、再分配、再原子写盘、最后原子写缩略图
    private boolean saveToSlot(int i) {
        final int need = nativeSaveSize();
        if (need <= 0) {
            Log.i("YCore", "存档：核未提供 SaveState");
            return false;
        }
        byte[] buf = new byte[need];
        final int got = nativeSaveState(buf);
        if (got <= 0) {
            Log.i("YCore", "存档：SaveState 失败");
            return false;
        }
        if (!BackupRestoreHelper.atomicWriteBytes(slotFile(i), buf, got)) {
            Log.i("YCore", "存档：槽 " + i + " 原子写盘失败");
            return false;
        }
        saveThumb(i);
        Log.i("YCore", "存档：槽 " + i + " 写入 " + got + " 字节");
        return true;
    }

    private boolean loadFromSlot(int i) {
        File f = slotFile(i);
        if (!f.exists() || f.length() <= 0) return false;
        try {
            byte[] buf = new byte[(int) f.length()];
            FileInputStream fi = new FileInputStream(f);
            int off = 0;
            while (off < buf.length) {
                int n = fi.read(buf, off, buf.length - off);
                if (n <= 0) break;
                off += n;
            }
            fi.close();
            captureUndoSnapshot(t("读槽 ") + (i + 1) + t(" 前"));
            final boolean ok = nativeLoadState(buf);
            Log.i("YCore", "读档：槽 " + i + " " + (ok ? "成功" : "被拒") + "（" + off + " 字节）");
            return ok;
        } catch (Throwable t) {
            Log.i("YCore", "读档：失败 " + t);
            return false;
        }
    }

    private void saveThumb(int i) {
        saveThumbToFile(slotThumb(i));
    }

    private void saveThumbToFile(File dst) {
        final short[] px = new short[THUMB_W * THUMB_H];
        if (!nativeGrabThumb(px, THUMB_W, THUMB_H)) return;
        Bitmap bmp = Bitmap.createBitmap(THUMB_W, THUMB_H, Bitmap.Config.ARGB_8888);
        int[] argb = new int[THUMB_W * THUMB_H];
        for (int k = 0; k < px.length; k++) {
            final int v = px[k] & 0xFFFF;
            final int r = ((v >> 11) & 0x1F) * 255 / 31;
            final int g = ((v >> 5) & 0x3F) * 255 / 63;
            final int b = (v & 0x1F) * 255 / 31;
            argb[k] = 0xFF000000 | (r << 16) | (g << 8) | b;
        }
        bmp.setPixels(argb, 0, THUMB_W, 0, 0, THUMB_W, THUMB_H);
        File tmp = new File(dst.getParentFile(), dst.getName() + ".tmp." + System.nanoTime());
        FileOutputStream fo = null;
        try {
            fo = new FileOutputStream(tmp);
            bmp.compress(Bitmap.CompressFormat.PNG, 90, fo);
            fo.flush();
            try { fo.getFD().sync(); } catch (Throwable ignored) { }
            fo.close();
            fo = null;
            if (!BackupRestoreHelper.atomicReplace(tmp, dst)) {
                try { tmp.delete(); } catch (Throwable ignored) { }
            }
        } catch (Throwable ignored) {
            try { tmp.delete(); } catch (Throwable ignored2) { }
        } finally {
            if (fo != null) {
                try { fo.close(); } catch (Throwable ignored) { }
            }
            bmp.recycle();
        }
    }

    private boolean deleteSlot(int i) {
        final File sf = slotFile(i);
        final File tf = slotThumb(i);
        boolean ok = true;
        if (sf.exists()) ok = sf.delete();
        if (tf.exists()) tf.delete();
        Log.i("YCore", "存档：清空槽 " + (i + 1) + (ok ? " 成功" : " 失败"));
        return ok;
    }

    void triggerShowSlots() { showSlots(); }

    private void showSlots() {
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        dlgSlots = LibrarySlotsUi.showSlots(host.activity(), prefs, dark, bg, fg, accent, SLOT_COUNT, tr,
                new LibrarySlotsUi.SlotActions() {
                    @Override public File slotFile(int idx) { return SlotCheatRewindHelper.this.slotFile(idx); }
                    @Override public File slotThumb(int idx) { return SlotCheatRewindHelper.this.slotThumb(idx); }
                    @Override public String slotLabel(int idx) { return SlotCheatRewindHelper.this.slotLabel(idx); }
                    @Override public boolean hasUndo() { return hasUndoSnapshot(); }
                    @Override public String undoSummary() { return SlotCheatRewindHelper.this.undoSummary(); }
                    @Override public void onUndo(AlertDialog dlg) {
                        if (triggerUndoLastLoad()) {
                            toast(t("已撤销上次读档"));
                            if (dlg != null) dlg.dismiss();
                        } else {
                            toast(t("没有可撤销的读档记录"));
                        }
                    }
                    @Override public File autoFile() { return autoSlotFile(); }
                    @Override public File autoThumb() { return autoSlotThumb(); }
                    @Override public String autoLabel() { return fileSlotLabel(autoSlotFile()); }
                    @Override public void onSaveAuto(AlertDialog dlg) {
                        if (triggerSaveAutoSlot()) {
                            toast(t("已更新自动存档槽"));
                            if (dlg != null) dlg.dismiss();
                        } else {
                            toast(t("存档失败"));
                        }
                    }
                    @Override public void onLoadAuto(AlertDialog dlg) {
                        if (triggerLoadAutoSlot()) {
                            toast(t("已读取自动存档"));
                            if (dlg != null) dlg.dismiss();
                        } else {
                            toast(t("自动存档槽为空"));
                        }
                    }
                    @Override public void onSave(int idx, AlertDialog dlg) {
                        if (saveToSlot(idx)) {
                            toast(t("已存档：槽 ") + (idx + 1));
                            if (dlg != null) dlg.dismiss();
                        } else {
                            toast(t("存档失败"));
                        }
                    }
                    @Override public void onLoad(int idx, AlertDialog dlg) {
                        if (loadFromSlot(idx)) {
                            toast(t("已读档：槽 ") + (idx + 1));
                            if (dlg != null) dlg.dismiss();
                        } else {
                            toast(t("槽 ") + (idx + 1) + t(" 没有存档"));
                        }
                    }
                    @Override public boolean onDelete(int idx) {
                        final boolean ok = deleteSlot(idx);
                        toast(ok ? (t("已清空槽 ") + (idx + 1)) : t("清空存档槽失败"));
                        return ok;
                    }
                });
        host.onDialogsUpdated(dlgSlots, dlgCheats, dlgRecs);
    }
}
