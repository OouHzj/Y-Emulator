package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.SharedPreferences;
import android.graphics.Typeface;
import android.net.Uri;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.BufferedOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.OutputStreamWriter;
import java.io.PrintWriter;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

// R1828: 独立内测声明、存档 ZIP 批量导出、自检与崩溃日志诊断模块（从 YActivity.java 抽离，零块注释）
final class DiagnosticsSaveHelper {

    interface Host {
        Activity activity();
        SharedPreferences prefs();
        boolean themeIsDark();
        int[] currentPalette();
        int paletteIdx();
        String t(String cn);
        void toast(String m);
        File saveDir();
        File slotFile(int i);
        File slotThumb(int i);
        int slotCount();
        File recDir();
        Uri recUri(File f);
        String nativeCoreName();
        boolean nativeFlushBattery();
        int nativeSelfCheck(String[] reportOut);
    }

    private final Host host;
    private final SharedPreferences prefs;

    DiagnosticsSaveHelper(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    private File recDir() { return host.recDir(); }
    private Uri recUri(File f) { return host.recUri(f); }
    private File slotThumb(int i) { return host.slotThumb(i); }
    private String nativeCoreName() { return host.nativeCoreName(); }
    private String t(String cn) { return host.t(cn); }
    private void toast(String m) { host.toast(m); }

    // ===== R1279: 内测说明与免责声明（R250）=====
    private String disclaimerText() {
        return t("这是自研多核模拟器的安卓内测版。"
               + "\n\n【不附带游戏】本应用不包含任何游戏 ROM。你需要自备自己合法持有的卡带转储文件。"
               + "\n\n【不联网】安装包不含 INTERNET 权限，无法访问网络（可用任意权限查看器核对）。"
               + "\n\n【不收集数据】没有统计/广告/上报组件。崩溃日志只写在本机应用私有目录，"
               + "只有你主动点「导出日志」时才会离开设备。"
               + "\n\n【内测版】功能与稳定性仍在打磨。遇到问题请用抽屉里的「导出日志」把日志发回。"
               + "\n\n版本：") + versionLabel();
    }

    private String versionLabel() {
        try {
            Activity act = host.activity();
            return act.getPackageManager().getPackageInfo(act.getPackageName(), 0).versionName;
        } catch (Throwable e) {
            return "?";
        }
    }

    void triggerDisclaimerOnce() { showDisclaimerOnce(); }

    // 首次启动：必须先同意
    private void showDisclaimerOnce() {
        if (prefs.getBoolean("disclaimer.done", false)) return;
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        UiStyle.themedDialog(act, dark)
                .setTitle(t("内测说明"))
                .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent, disclaimerText()))
                .setCancelable(false)
                .setPositiveButton(t("我已知悉"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) {
                        prefs.edit().putBoolean("disclaimer.done", true).apply();
                    }
                })
                .setNegativeButton(t("退出"), new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface d, int w) {
                        act.finish();
                    }
                })
                .show();
    }

    // R1892: 抽屉「关于」升级为现代「关于与本机诊断中心」（版本/核数/隐私状态徽章 + 3 项一键诊断/导出动作卡片 + 完整内测说明）
    void showAbout() {
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xB0000000;

        LinearLayout box = DialogsHelper.makeSurface(act, dark, bg);

        LinearLayout heroCard = new LinearLayout(act);
        heroCard.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(heroCard, dark, accent, dm);

        String coreRaw = nativeCoreName();
        String coreTag = (coreRaw != null && coreRaw.length() > 0) ? coreRaw.toUpperCase(Locale.US) : "READY";

        TextView heroTitle = new TextView(act);
        heroTitle.setText("Y  v" + versionLabel() + "  ·  " + coreTag);
        heroTitle.setTextColor(accent);
        heroTitle.setTextSize(15.5f);
        heroTitle.setTypeface(Typeface.DEFAULT_BOLD);
        heroCard.addView(heroTitle);

        LinearLayout badgeRow = new LinearLayout(act);
        badgeRow.setOrientation(LinearLayout.HORIZONTAL);
        badgeRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams brlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        brlp.topMargin = UiStyle.dp(dm, 8f);
        final String[] pills = new String[] { t("18 核引擎"), t("零联网权限"), t("零广告上报") };
        for (int i = 0; i < pills.length; i++) {
            TextView pv = new TextView(act);
            pv.setText(pills[i]);
            pv.setTextColor(dark ? 0xFFA7F3D0 : 0xFF065F46);
            pv.setTextSize(11f);
            pv.setTypeface(Typeface.DEFAULT_BOLD);
            pv.setBackground(UiStyle.rounded(dark ? 0x2E10B981 : 0x2010B981,
                    dark ? 0x6610B981 : 0x55059669, 999f, 0.8f, dm));
            final int px = UiStyle.dp(dm, 8f), py = UiStyle.dp(dm, 3f);
            pv.setPadding(px, py, px, py);
            LinearLayout.LayoutParams plp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            if (i > 0) plp.leftMargin = UiStyle.dp(dm, 6f);
            badgeRow.addView(pv, plp);
        }
        heroCard.addView(badgeRow, brlp);
        box.addView(heroCard);

        final AlertDialog[] holder = new AlertDialog[1];

        box.addView(DialogsHelper.makeActionCard(act, dark, fg, accent, "nds", "CHK",
                t("立刻运行内核自检"),
                t("现场校验内置核心、音频与渲染自检并弹出报告"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        runManualSelfCheck();
                    }
                }));

        box.addView(DialogsHelper.makeActionCard(act, dark, fg, accent, "gba", "LOG",
                t("一键导出诊断日志"),
                t("收集崩溃与运行日志并通过系统分享发出"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        exportLogs();
                    }
                }));

        box.addView(DialogsHelper.makeActionCard(act, dark, fg, accent, "zip", "SAV",
                t("一键导出全部存档"),
                t("打包当前存档槽、自动槽、电池 .sav 与独立配置"),
                new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (holder[0] != null) holder[0].dismiss();
                        exportAllSaves();
                    }
                }));

        TextView discTv = new TextView(act);
        discTv.setText(disclaimerText());
        discTv.setTextColor(subFg);
        discTv.setTextSize(12.5f);
        discTv.setLineSpacing(UiStyle.dp(dm, 3f), 1.0f);
        UiStyle.styleCard(discTv, dark, accent, dm);
        LinearLayout.LayoutParams dlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        dlp.topMargin = UiStyle.dp(dm, 8f);
        box.addView(discTv, dlp);

        holder[0] = UiStyle.themedDialog(act, dark)
                .setTitle(t("关于与本机诊断"))
                .setView(DialogsHelper.wrapScroll(act, bg, box))
                .setPositiveButton(t("知道了"), null)
                .show();
    }

    // R1892: 随时手动触发后台内核自检并展示现代暗色结果报告卡片
    private void runManualSelfCheck() {
        toast(t("正在运行内核自检…"));
        new Thread(new Runnable() {
            @Override public void run() {
                final String[] out = new String[1];
                int badTmp = -1;
                String errTmp = "";
                try {
                    badTmp = host.nativeSelfCheck(out);
                } catch (Throwable e) {
                    errTmp = String.valueOf(e);
                }
                final int bad = badTmp;
                final String err = errTmp;
                final String rep = (out[0] != null && out[0].trim().length() > 0) ? out[0].trim() : "";
                final Activity act = host.activity();
                act.runOnUiThread(new Runnable() {
                    @Override public void run() {
                        final boolean dark = host.themeIsDark();
                        final int[] pal = host.currentPalette();
                        final int bg = dark ? pal[0] : pal[2];
                        final int fg = dark ? pal[1] : pal[3];
                        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
                        final String summary;
                        if (bad < 0) {
                            summary = t("自检无法执行") + "\n\n" + err;
                        } else if (bad == 0) {
                            summary = t("全部内核自检通过（0 项失败）") + (rep.length() > 0 ? ("\n\n" + rep) : "");
                        } else {
                            summary = t("有 ") + bad + t(" 项检查未通过，可能影响运行。可以导出日志反馈。")
                                    + (rep.length() > 0 ? ("\n\n" + rep) : "");
                        }
                        UiStyle.themedDialog(act, dark)
                                .setTitle(t("内核自检报告"))
                                .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent, summary))
                                .setPositiveButton(t("导出日志"), new DialogInterface.OnClickListener() {
                                    @Override public void onClick(DialogInterface d, int w) { exportLogs(); }
                                })
                                .setNegativeButton(t("关闭"), null)
                                .show();
                    }
                });
            }
        }, "y-selfcheck-manual").start();
    }

    // ===== R1277: 存档批量导出（zip，R230）=====
    // 把所有非空存档槽 + 缩略图 + manifest 打成 zip；返回文件或 null
    private java.io.File buildSaveZip() {
        try {
            final java.io.File dir = host.saveDir();
            if (dir == null) return null;
            java.io.File out = new java.io.File(recDir(), "saves-" +
                    new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US)
                            .format(new Date()) + ".zip");
            ZipOutputStream zos =
                    new ZipOutputStream(new BufferedOutputStream(
                            new FileOutputStream(out)));
            int n = 0;
            StringBuilder man = new StringBuilder();
            man.append("Y saves export\n");
            man.append("core=").append(nativeCoreName()).append("\n");
            man.append("time=").append(new Date().toString()).append("\n\n");
            final int slotCount = host.slotCount();
            for (int i = 0; i < slotCount; i++) {
                java.io.File f = host.slotFile(i);
                if (!f.exists() || f.length() <= 0) continue;
                // 存档本体
                zos.putNextEntry(new ZipEntry("slot" + i + ".sav"));
                FileInputStream fi = new FileInputStream(f);
                byte[] buf = new byte[8192];
                int got;
                while ((got = fi.read(buf)) > 0) zos.write(buf, 0, got);
                fi.close();
                zos.closeEntry();
                // 缩略图（有就带）
                java.io.File th = slotThumb(i);
                if (th.exists() && th.length() > 0) {
                    zos.putNextEntry(new ZipEntry("slot" + i + ".png"));
                    FileInputStream ti = new FileInputStream(th);
                    while ((got = ti.read(buf)) > 0) zos.write(buf, 0, got);
                    ti.close();
                    zos.closeEntry();
                }
                man.append("slot").append(i).append(".sav  ")
                   .append(f.length()).append(" bytes  ")
                   .append(new Date(f.lastModified()).toString()).append("\n");
                n++;
            }
            // 同步备份私有目录 sram 下的全部电池存档（.sav/.srm/.mcr，换机不丢游戏内进度）
            try { host.nativeFlushBattery(); } catch (Throwable ignored) { }
            java.io.File sramDir = new java.io.File(host.activity().getFilesDir(), "sram");
            java.io.File[] sramFiles = sramDir.isDirectory() ? sramDir.listFiles() : null;
            if (sramFiles != null) {
                byte[] sbuf = new byte[8192];
                for (java.io.File sf : sramFiles) {
                    if (sf == null || !sf.isFile() || sf.length() <= 0
                            || !BackupRestoreHelper.isValidBatteryName(sf.getName())) continue;
                    zos.putNextEntry(new ZipEntry("battery/" + sf.getName()));
                    FileInputStream sfi = new FileInputStream(sf);
                    int sgot;
                    while ((sgot = sfi.read(sbuf)) > 0) zos.write(sbuf, 0, sgot);
                    sfi.close();
                    zos.closeEntry();
                    man.append("battery/").append(sf.getName()).append("  ")
                       .append(sf.length()).append(" bytes\n");
                    n++;
                }
            }
            // 与 BackupRestoreHelper 共用同一套槽位白名单，同步备份旧版自动槽与全部逐游戏独立自动槽（含缩略图）
            java.io.File[] saveFiles = dir.isDirectory() ? dir.listFiles() : null;
            if (saveFiles != null) {
                byte[] abuf = new byte[8192];
                for (java.io.File af : saveFiles) {
                    if (af == null || !af.isFile() || af.length() <= 0) continue;
                    String anm = af.getName();
                    if (!anm.startsWith("slot_auto")) continue;
                    if (!BackupRestoreHelper.isValidSlotName(anm)) continue;
                    zos.putNextEntry(new ZipEntry("saves/" + anm));
                    FileInputStream afi = new FileInputStream(af);
                    int agot;
                    while ((agot = afi.read(abuf)) > 0) zos.write(abuf, 0, agot);
                    afi.close();
                    zos.closeEntry();
                    man.append("saves/").append(anm).append("  ").append(af.length()).append(" bytes\n");
                    n++;
                }
            }
            java.io.File cfgDir = new java.io.File(host.activity().getFilesDir(), "configs");
            java.io.File[] cfgFiles = cfgDir.isDirectory() ? cfgDir.listFiles() : null;
            if (cfgFiles != null) {
                byte[] cbuf = new byte[8192];
                for (java.io.File cf : cfgFiles) {
                    if (cf == null || !cf.isFile() || cf.length() <= 0 || !cf.getName().endsWith(".cfg")) continue;
                    zos.putNextEntry(new ZipEntry("configs/" + cf.getName()));
                    FileInputStream cfi = new FileInputStream(cf);
                    int cgot;
                    while ((cgot = cfi.read(cbuf)) > 0) zos.write(cbuf, 0, cgot);
                    cfi.close();
                    zos.closeEntry();
                    man.append("configs/").append(cf.getName()).append("  ")
                       .append(cf.length()).append(" bytes\n");
                    n++;
                }
            }
            // manifest 最后写（此时 n 已知）
            man.append("\ntotal=").append(n).append("\n");
            zos.putNextEntry(new ZipEntry("manifest.txt"));
            zos.write(man.toString().getBytes("UTF-8"));
            zos.closeEntry();
            zos.close();
            if (n == 0) {
                out.delete();          // 一条存档都没有：不留空 zip 骗人
                return null;
            }
            Log.i("YCore", "存档导出：" + n + " 槽 -> " + out.getName());
            return out;
        } catch (Throwable e) {
            Log.e("YCore", "存档导出失败", e);
            return null;
        }
    }

    void triggerExportAllSaves() { exportAllSaves(); }

    private void exportAllSaves() {
        toast(t("正在打包存档…"));
        new Thread(new Runnable() {
            @Override public void run() {
                final java.io.File f = buildSaveZip();
                final Activity act = host.activity();
                act.runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (f == null) { toast(t("没有可导出的存档")); return; }
                        try {
                            Intent it = new Intent(Intent.ACTION_SEND);
                            it.setType("application/zip");
                            it.putExtra(Intent.EXTRA_STREAM, recUri(f));
                            it.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                            act.startActivity(Intent.createChooser(it, t("导出存档")));
                        } catch (Throwable e) {
                            toast(t("导出失败: ") + e);
                        }
                    }
                });
            }
        }).start();
    }

    // ===== R1271: 安装包自检（首次启动跑一次）=====
    void runSelfCheckOnce() {
        if (prefs.getBoolean("selfcheck.done", false)) return;
        new Thread(new Runnable() {
            @Override public void run() {
                final String[] out = new String[1];
                final int bad;
                final Activity act = host.activity();
                try {
                    bad = host.nativeSelfCheck(out);
                } catch (Throwable e) {
                    act.runOnUiThread(new Runnable() {
                        @Override public void run() { toast(t("自检无法执行")); }
                    });
                    return;
                }
                final String rep = out[0] != null ? out[0] : "";
                // 若首次启动自检与用户快速开游撞车，引擎已自动切为只读保护模式；本次不标记 done，待下次空闲大厅再跑完整自检
                if (!rep.contains("active-game")) {
                    prefs.edit().putBoolean("selfcheck.done", true).apply();
                }
                act.runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (bad == 0) {
                            Log.i("YCore", "自检通过：" + rep.replace('\n', ' '));
                            return;      // 通过就静默，不打扰用户
                        }
                        // 失败：把报告写进 crash.log，让「导出日志」能带走
                        try {
                            FileOutputStream fo = new FileOutputStream(crashFile(), true);
                            fo.write(("==== 自检失败 " + new Date().toString() + " ====\n").getBytes("UTF-8"));
                            fo.write(rep.getBytes("UTF-8"));
                            fo.close();
                        } catch (Throwable ignored) { }
                        final boolean dark = host.themeIsDark();
                        final int[] pal = host.currentPalette();
                        final int bg = dark ? pal[0] : pal[2];
                        final int fg = dark ? pal[1] : pal[3];
                        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
                        UiStyle.themedDialog(act, dark)
                                .setTitle(t("自检未通过"))
                                .setView(DialogsHelper.makeMessageBody(act, dark, bg, fg, accent,
                                        t("有 ") + bad + t(" 项检查未通过，可能影响运行。可以导出日志反馈。")))
                                .setPositiveButton(t("导出日志"), new DialogInterface.OnClickListener() {
                                    @Override public void onClick(DialogInterface d, int w) { exportLogs(); }
                                })
                                .setNegativeButton(t("忽略"), null)
                                .show();
                    }
                });
            }
        }).start();
    }

    // ===== R1270: 崩溃兜底（写文件，不指望崩溃时 UI）=====
    private java.io.File crashFile() {
        return new java.io.File(host.activity().getFilesDir(), "crash.log");
    }

    void triggerInstallCrashHandler() { installCrashHandler(); }

    private void installCrashHandler() {
        final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
        Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
            @Override public void uncaughtException(Thread th, Throwable ex) {
                // 崩溃时只写文件 —— Dialog/Toast 此刻都不可靠，甚至可能再崩
                try {
                    FileOutputStream fo = new FileOutputStream(crashFile(), true);
                    PrintWriter pw = new PrintWriter(new OutputStreamWriter(fo, "UTF-8"));
                    pw.println("==== " + new Date().toString() + " thread=" + th.getName() + " ====");
                    ex.printStackTrace(pw);
                    pw.println();
                    pw.flush();
                    pw.close();
                } catch (Throwable ignored) { }
                if (prev != null) prev.uncaughtException(th, ex);
            }
        });
    }

    // 上次是否崩溃过（有 crash.log），且这次是新崩溃（长度与上次提示时不同）
    private boolean hasCrashLog() {
        java.io.File f = crashFile();
        if (!f.exists() || f.length() == 0) return false;
        // R1319b: 同一次崩溃只提示一次 —— 否则只要历史崩过，每次启动都弹
        final int notified = prefs.getInt("crash.notifiedLen", -1);
        return (int) f.length() != notified;
    }

    // R1319b: 记下"已提示到哪个长度"，之后同样的日志不再弹
    private void markCrashNotified() {
        try {
            java.io.File f = crashFile();
            prefs.edit().putInt("crash.notifiedLen", f.exists() ? (int) f.length() : -1).apply();
        } catch (Throwable ignored) { }
    }

    // 读日志文本（含最近 logcat），必须在后台线程调用
    private String readAllLogs() {
        return MediaCodecCompat.readCrashAndLogcat(crashFile());
    }

    void triggerExportLogs() { exportLogs(); }

    // 导出日志（后台读，主线程弹分享）
    private void exportLogs() {
        toast(t("正在收集日志…"));
        new Thread(new Runnable() {
            @Override public void run() {
                final String all = readAllLogs();
                final Activity act = host.activity();
                act.runOnUiThread(new Runnable() {
                    @Override public void run() {
                        if (all.trim().isEmpty()) { toast(t("没有日志")); return; }
                        try {
                            // R1270c: 写到 recDir()，用自家 RecProvider 分享（本工程无 AndroidX）
                            java.io.File out = new java.io.File(recDir(), "y-log.txt");
                            FileOutputStream fo = new FileOutputStream(out);
                            fo.write(all.getBytes("UTF-8"));
                            fo.close();
                            Uri uri = recUri(out);
                            Intent it = new Intent(Intent.ACTION_SEND);
                            it.setType("text/plain");
                            it.putExtra(Intent.EXTRA_STREAM, uri);
                            it.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
                            act.startActivity(Intent.createChooser(it, t("导出日志")));
                        } catch (Throwable e) {
                            toast(t("导出失败: ") + e);
                        }
                    }
                });
            }
        }).start();
    }

    // 启动时若检测到新的崩溃，提示一次（R1319b: 同一次只提示一次）
    void checkCrashOnStart() {
        if (!hasCrashLog()) return;
        markCrashNotified();          // R1319b: 先标记，避免旋转屏/重入时重复弹
        final Activity act = host.activity();
        final boolean dark = host.themeIsDark();
        final int[] pal = host.currentPalette();
        final int bg = dark ? pal[0] : pal[2];
        final int fg = dark ? pal[1] : pal[3];
        final int accent = UiStyle.accentForPalette(host.paletteIdx(), dark);
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        CheatsUiHelper.showCrashPrompt(act, dark, bg, fg, accent, tr, new CheatsUiHelper.CrashActions() {
            @Override public void onExportLogs() { exportLogs(); }
            @Override public void onClearRecord() {
                crashFile().delete();
                toast(t("已清除崩溃记录"));
            }
        });
    }
}
