package ou.zz.hsh;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Typeface;
import android.net.Uri;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import java.util.zip.ZipOutputStream;

// R1838: 整机一键备份与无损恢复模块（涵盖全部即时存档/自动槽/电池.sav/逐游戏配置/游戏库，零新权限、零块注释）
final class BackupRestoreHelper {

    static final int REQ_BACKUP_CREATE = 7101;
    static final int REQ_BACKUP_RESTORE = 7102;
    private static final int MAX_ZIP_ENTRIES = 512;
    private static final long MAX_ENTRY_BYTES = 64L * 1024L * 1024L;

    interface Host {
        Activity activity();
        File filesDir();
        String t(String cn);
        void toast(String m);
        ThemePaletteHelper.Colors themeColors();
        String nativeCoreName();
        boolean nativeFlushBattery();
        void onBackupRestored();
    }

    private final Host host;

    BackupRestoreHelper(Host host) {
        this.host = host;
    }

    private static int countDirFiles(File dir, boolean skipThumbPng) {
        if (dir == null || !dir.isDirectory()) return 0;
        File[] list = dir.listFiles();
        if (list == null) return 0;
        int n = 0;
        for (int i = 0; i < list.length; i++) {
            File f = list[i];
            if (f == null || !f.isFile() || f.length() <= 0) continue;
            String name = f.getName();
            if (name.endsWith(".tmp")) continue;
            if (skipThumbPng && name.endsWith(".png")) continue;
            n++;
        }
        return n;
    }

    void showMenuDialog() {
        final Activity act = host.activity();
        final ThemePaletteHelper.Colors th = host.themeColors();
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xB4000000;

        LinearLayout box = DialogsHelper.makeSurface(act, th.dark, th.bg);

        File filesDir = host.filesDir();
        final int savesCnt = countDirFiles(new File(filesDir, "saves"), true);
        final int sramCnt = countDirFiles(new File(filesDir, "sram"), false);
        final int cfgCnt = countDirFiles(new File(filesDir, "configs"), false);

        LinearLayout statCard = new LinearLayout(act);
        statCard.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(statCard, th.dark, th.accent, dm);

        TextView statTitle = new TextView(act);
        statTitle.setText(host.t("本机可备份数据：") + savesCnt + " " + host.t("个存档")
                + "  ·  " + sramCnt + " .sav  ·  " + cfgCnt + " " + host.t("份配置"));
        statTitle.setTextColor(th.accent);
        statTitle.setTextSize(13.5f);
        statTitle.setTypeface(Typeface.DEFAULT_BOLD);
        statCard.addView(statTitle);

        TextView desc = new TextView(act);
        desc.setText(host.t("打包或恢复全部即时存档、自动槽、8 核电池 .sav、逐游戏独立配置与游戏库，换机迁移零门槛且无需存储权限。"));
        desc.setTextColor(subFg);
        desc.setTextSize(12f);
        desc.setPadding(0, UiStyle.dp(dm, 4f), 0, 0);
        statCard.addView(desc);
        box.addView(statCard);

        final android.app.AlertDialog[] holder = new android.app.AlertDialog[1];

        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "zip", "OUT",
                host.t("导出完整备份"),
                host.t("保存为 ZIP 到本机 / 网盘，换机迁移零门槛"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        launchCreateBackup();
                    }
                }));

        box.addView(DialogsHelper.makeActionCard(act, th.dark, th.fg, th.accent, "nds", "IN",
                host.t("从备份 ZIP 恢复"),
                host.t("校验并无损还原存档、电池 .sav 与逐游戏配置"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        launchPickBackup();
                    }
                }));

        holder[0] = UiStyle.themedDialog(act, th.dark)
                .setTitle(host.t("整机备份 / 恢复（ZIP）"))
                .setView(DialogsHelper.wrapScroll(act, th.bg, box))
                .setNegativeButton(host.t("关闭"), null)
                .show();
    }

    private void launchCreateBackup() {
        try {
            String ts = new SimpleDateFormat("yyyyMMdd-HHmm", Locale.US).format(new Date());
            Intent it = new Intent(Intent.ACTION_CREATE_DOCUMENT);
            it.addCategory(Intent.CATEGORY_OPENABLE);
            it.setType("application/zip");
            it.putExtra(Intent.EXTRA_TITLE, "Y-backup-" + ts + ".zip");
            host.activity().startActivityForResult(it, REQ_BACKUP_CREATE);
        } catch (Throwable e) {
            host.toast(host.t("无法打开保存窗口：") + e);
        }
    }

    private void launchPickBackup() {
        try {
            Intent it = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            it.addCategory(Intent.CATEGORY_OPENABLE);
            it.setType("application/zip");
            host.activity().startActivityForResult(it, REQ_BACKUP_RESTORE);
        } catch (Throwable e) {
            host.toast(host.t("无法打开文件选择器：") + e);
        }
    }

    void handleExportUri(final Uri dstUri) {
        if (dstUri == null) return;
        host.toast(host.t("正在打包整机备份…"));
        new Thread(new Runnable() {
            @Override public void run() {
                final int[] counts = new int[4]; // 0=saves, 1=battery, 2=configs, 3=meta
                boolean ok = false;
                String errMsg = "";
                try {
                    try { host.nativeFlushBattery(); } catch (Throwable ignored) { }
                    OutputStream os = host.activity().getContentResolver().openOutputStream(dstUri);
                    if (os == null) {
                        errMsg = "openOutputStream=null";
                    } else {
                        ZipOutputStream zos = new ZipOutputStream(new BufferedOutputStream(os));
                        StringBuilder man = new StringBuilder();
                        man.append("Y full backup v1\n");
                        man.append("core=").append(host.nativeCoreName()).append('\n');
                        man.append("time=").append(new Date().toString()).append("\n\n");

                        File filesDir = host.filesDir();
                        counts[0] = addDirEntries(zos, new File(filesDir, "saves"), "saves/", man, true);
                        counts[1] = addDirEntries(zos, new File(filesDir, "sram"), "battery/", man, false);
                        counts[2] = addDirEntries(zos, new File(filesDir, "configs"), "configs/", man, false);

                        File libFile = new File(filesDir, "library.json");
                        if (libFile.isFile() && libFile.length() > 0) {
                            writeFileToZip(zos, libFile, "library.json");
                            man.append("library.json  ").append(libFile.length()).append(" bytes\n");
                            counts[3] = 1;
                        }

                        int total = counts[0] + counts[1] + counts[2] + counts[3];
                        man.append("\ntotal=").append(total).append('\n');
                        zos.putNextEntry(new ZipEntry("manifest.txt"));
                        zos.write(man.toString().getBytes(StandardCharsets.UTF_8));
                        zos.closeEntry();
                        zos.finish();
                        zos.close();
                        ok = true;
                        Log.i("YCore", "整机备份完成：saves=" + counts[0] + " batt=" + counts[1] + " cfg=" + counts[2]);
                    }
                } catch (Throwable e) {
                    errMsg = String.valueOf(e);
                    Log.e("YCore", "整机备份失败", e);
                }
                final boolean fOk = ok;
                final String fErr = errMsg;
                host.activity().runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (fOk) {
                            host.toast(host.t("备份完成：存档 ") + counts[0]
                                    + " / .sav " + counts[1]
                                    + " / " + host.t("配置 ") + counts[2]);
                        } else {
                            host.toast(host.t("备份失败：") + fErr);
                        }
                    }
                });
            }
        }, "y-backup-exp").start();
    }

    void handleRestoreUri(final Uri srcUri) {
        if (srcUri == null) return;
        host.toast(host.t("正在校验并恢复备份…"));
        new Thread(new Runnable() {
            @Override public void run() {
                final int[] counts = new int[4]; // 0=saves, 1=battery, 2=configs, 3=skipped
                boolean ok = false;
                String errMsg = "";
                try {
                    InputStream is = host.activity().getContentResolver().openInputStream(srcUri);
                    if (is == null) {
                        errMsg = "openInputStream=null";
                    } else {
                        ZipInputStream zis = new ZipInputStream(new BufferedInputStream(is));
                        File filesDir = host.filesDir();
                        ZipEntry ze;
                        int entryCount = 0;
                        byte[] buf = new byte[16384];
                        while ((ze = zis.getNextEntry()) != null) {
                            if (++entryCount > MAX_ZIP_ENTRIES) break;
                            if (ze.isDirectory()) {
                                zis.closeEntry();
                                continue;
                            }
                            String safeRel = resolveSafeRestoreRelPath(ze.getName());
                            if (safeRel == null) {
                                counts[3]++;
                                zis.closeEntry();
                                continue;
                            }
                            if (safeRel.isEmpty()) {
                                zis.closeEntry();
                                continue;
                            }
                            File dst = new File(filesDir, safeRel);
                            File parent = dst.getParentFile();
                            if (parent != null && !parent.exists()) parent.mkdirs();
                            File tmp = new File(parent != null ? parent : filesDir,
                                    dst.getName() + ".tmp." + System.nanoTime());
                            FileOutputStream fos = new FileOutputStream(tmp);
                            long written = 0;
                            boolean over = false;
                            int n;
                            try {
                                while ((n = zis.read(buf)) > 0) {
                                    written += n;
                                    if (written > MAX_ENTRY_BYTES) {
                                        over = true;
                                        break;
                                    }
                                    fos.write(buf, 0, n);
                                }
                                fos.flush();
                                try { fos.getFD().sync(); } catch (Throwable ignored) { }
                            } finally {
                                fos.close();
                            }
                            zis.closeEntry();
                            if (over || written == 0) {
                                tmp.delete();
                                counts[3]++;
                                continue;
                            }
                            if (!atomicReplace(tmp, dst)) {
                                tmp.delete();
                                counts[3]++;
                                continue;
                            }
                            if (safeRel.startsWith("saves/")) counts[0]++;
                            else if (safeRel.startsWith("sram/")) counts[1]++;
                            else if (safeRel.startsWith("configs/")) counts[2]++;
                        }
                        zis.close();
                        ok = true;
                        Log.i("YCore", "整机恢复完成：saves=" + counts[0] + " batt=" + counts[1]
                                + " cfg=" + counts[2] + " skip=" + counts[3]);
                    }
                } catch (Throwable e) {
                    errMsg = String.valueOf(e);
                    Log.e("YCore", "整机恢复失败", e);
                }
                final boolean fOk = ok;
                final String fErr = errMsg;
                host.activity().runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (fOk) {
                            host.onBackupRestored();
                            host.toast(host.t("恢复完成：存档 ") + counts[0]
                                    + " / .sav " + counts[1]
                                    + " / " + host.t("配置 ") + counts[2]);
                        } else {
                            host.toast(host.t("恢复失败：") + fErr);
                        }
                    }
                });
            }
        }, "y-backup-imp").start();
    }

    // 与 C++ yandroid::ValidateBackupZipEntry 100% 同构的白名单安全路径映射
    static String resolveSafeRestoreRelPath(String rawName) {
        if (rawName == null || rawName.isEmpty() || rawName.length() > 160) return null;
        if (rawName.indexOf(':') >= 0) return null;
        String norm = rawName.replace('\\', '/');
        if (norm.startsWith("/") || norm.endsWith("/") || norm.contains("..") || norm.contains("//")) {
            return null;
        }
        int slash = norm.indexOf('/');
        if (slash < 0) {
            if (isValidSlotName(norm)) return "saves/" + norm;
            if ("library.json".equals(norm)) return "library.json";
            if ("manifest.txt".equals(norm)) return "";
            return null;
        }
        if (norm.indexOf('/', slash + 1) >= 0) return null;
        String dir = norm.substring(0, slash);
        String base = norm.substring(slash + 1);
        if (!isSafeSingleSegment(base)) return null;
        String low = base.toLowerCase(Locale.US);
        if ("saves".equals(dir) && isValidSlotName(base)) return "saves/" + base;
        if ("battery".equals(dir) && isValidBatteryName(base)) return "sram/" + base;
        if ("configs".equals(dir) && low.endsWith(".cfg")) return "configs/" + base;
        return null;
    }

    static boolean isValidBatteryName(String name) {
        if (!isSafeSingleSegment(name)) return false;
        String low = name.toLowerCase(Locale.US);
        return low.endsWith(".sav") || low.endsWith(".srm") || low.endsWith(".mcr");
    }

    private static boolean isSafeSingleSegment(String seg) {
        if (seg == null || seg.isEmpty() || seg.length() > 96) return false;
        if (".".equals(seg) || "..".equals(seg) || seg.contains("..")) return false;
        for (int i = 0; i < seg.length(); i++) {
            char c = seg.charAt(i);
            if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == ':'
                    || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
                return false;
            }
        }
        return true;
    }

    static boolean isValidSlotName(String name) {
        if (!isSafeSingleSegment(name)) return false;
        if ("slot_auto.sav".equals(name) || "slot_auto.png".equals(name)) return true;
        if (name.length() == 9 && name.startsWith("slot")) {
            char d = name.charAt(4);
            if (d >= '0' && d <= '9') {
                String low = name.toLowerCase(Locale.US);
                return low.endsWith(".sav") || low.endsWith(".png");
            }
        }
        // 逐游戏独立自动槽：slot_auto_<gameKey>.sav / .png（与 C++ IsValidSlotFilename 100% 同构）
        if (name.startsWith("slot_auto_") && name.length() > 14) {
            String low = name.toLowerCase(Locale.US);
            if (low.endsWith(".sav") || low.endsWith(".png")) {
                int keyLen = name.length() - 14;
                if (keyLen >= 1 && keyLen <= 56) {
                    for (int i = 0; i < keyLen; i++) {
                        char c = name.charAt(10 + i);
                        boolean ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                                || (c >= '0' && c <= '9') || c == '_' || c == '-';
                        if (!ok) return false;
                    }
                    return true;
                }
            }
        }
        return false;
    }

    // 同目录原子替换：在 POSIX/Android 上直接 rename 覆盖，绝不先删除已有有效存档；
    // 若底层文件系统不支持覆盖 rename，则先将旧档移至 .bak，替换失败时自动回滚恢复旧档。
    static boolean atomicReplace(File tmp, File dst) {
        if (tmp == null || dst == null || !tmp.isFile()) return false;
        if (tmp.renameTo(dst)) return true;
        if (!dst.exists()) return false;
        File bak = new File(dst.getParentFile(), dst.getName() + ".bak." + System.nanoTime());
        if (!dst.renameTo(bak)) return false;
        if (tmp.renameTo(dst)) {
            try { bak.delete(); } catch (Throwable ignored) { }
            return true;
        }
        try { bak.renameTo(dst); } catch (Throwable ignored) { }
        return false;
    }

    static boolean atomicWriteBytes(File dst, byte[] data, int len) {
        if (dst == null || data == null || len < 0 || len > data.length) return false;
        File parent = dst.getParentFile();
        if (parent != null && !parent.exists() && !parent.mkdirs()) return false;
        File tmp = new File(parent != null ? parent : dst.getParentFile(),
                dst.getName() + ".tmp." + System.nanoTime());
        FileOutputStream fos = null;
        try {
            fos = new FileOutputStream(tmp);
            if (len > 0) fos.write(data, 0, len);
            fos.flush();
            try { fos.getFD().sync(); } catch (Throwable ignored) { }
            fos.close();
            fos = null;
            if (!atomicReplace(tmp, dst)) {
                try { tmp.delete(); } catch (Throwable ignored) { }
                return false;
            }
            return true;
        } catch (Throwable e) {
            Log.w("YCore", "原子写入失败: " + dst.getName() + " " + e);
            return false;
        } finally {
            if (fos != null) {
                try { fos.close(); } catch (Throwable ignored) { }
            }
            if (tmp.exists() && !tmp.equals(dst)) {
                try { tmp.delete(); } catch (Throwable ignored) { }
            }
        }
    }

    private static int addDirEntries(ZipOutputStream zos, File dir, String prefix,
                                     StringBuilder man, boolean onlyValidSlots) throws Exception {
        if (dir == null || !dir.isDirectory()) return 0;
        File[] files = dir.listFiles();
        if (files == null) return 0;
        int n = 0;
        for (File f : files) {
            if (f == null || !f.isFile() || f.length() <= 0) continue;
            String nm = f.getName();
            String low = nm.toLowerCase(Locale.US);
            if (onlyValidSlots) {
                if (!isValidSlotName(nm)) continue;
            } else if ("battery/".equals(prefix)) {
                if (!isValidBatteryName(nm)) continue;
            } else if ("configs/".equals(prefix)) {
                if (!low.endsWith(".cfg")) continue;
            }
            writeFileToZip(zos, f, prefix + nm);
            man.append(prefix).append(nm).append("  ").append(f.length()).append(" bytes\n");
            n++;
        }
        return n;
    }

    private static void writeFileToZip(ZipOutputStream zos, File src, String entryName) throws Exception {
        zos.putNextEntry(new ZipEntry(entryName));
        FileInputStream fi = new FileInputStream(src);
        try {
            byte[] buf = new byte[16384];
            int got;
            while ((got = fi.read(buf)) > 0) zos.write(buf, 0, got);
        } finally {
            fi.close();
        }
        zos.closeEntry();
    }
}
