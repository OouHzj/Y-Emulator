package ou.zz.hsh;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Environment;
import android.util.Log;

import java.io.File;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.Date;
import java.util.List;
import java.util.Locale;

// R1828: 独立跨端游戏库存储（library.json 迁移与读写）及传统目录 ROM 扫描器（从 YActivity.java 抽离，零块注释）
final class RomLibraryStore {

    static final int LIB_MAX = 60;

    interface Host {
        Context context();
        SharedPreferences prefs();
        String[] exts();
        String nativeCoreName();
        boolean nativeLibLoad(String path);
        boolean nativeLibSave(String path);
        int nativeLibCount();
        String[] nativeLibEntry(int idx);
        int nativeLibTouch(String path);
        int nativeLibToggleFav(String path);
        boolean nativeLibRemove(String path);
    }

    private final Host host;
    private final SharedPreferences prefs;

    RomLibraryStore(Host host) {
        this.host = host;
        this.prefs = host.prefs();
    }

    // 一行：path / core / display / lastMs
    // R1275: library.json 路径（App 私有，不需要任何权限）
    private String libJsonPath() {
        return new File(host.context().getFilesDir(), "library.json").getAbsolutePath();
    }

    // 旧版把库存在 prefs 里；首次切到 library.json 时导入一次，然后删掉旧键
    private void libMigrateIfNeeded() {
        if (prefs.getBoolean("lib.migrated", false)) return;
        final String path = libJsonPath();
        File f = new File(path);
        if (!f.exists()) {
            String raw = prefs.getString("lib.entries", "");
            if (raw != null && raw.length() > 0) {
                int n = 0;
                for (String ln : raw.split("\n")) {
                    if (ln.length() == 0) continue;
                    String[] parts = ln.split("\t", -1);
                    if (parts.length < 1 || parts[0].length() == 0) continue;
                    host.nativeLibTouch(parts[0]);   // title/coreId 由库自己从路径推导
                    n++;
                }
                host.nativeLibSave(path);
                Log.i("YCore", "游戏库已迁移 " + n + " 条到 library.json");
            }
        }
        prefs.edit().putBoolean("lib.migrated", true).remove("lib.entries").apply();
    }

    List<String[]> loadAll() { return libLoad(); }

    // R1858: 按扩展名推导真实核心，修复历史 library.json 错标（如 GBA 被错标成 NDS）
    private static String resolveCoreForPath(String path, String stored) {
        if (path != null) {
            String low = path.toLowerCase(Locale.US);
            if (low.endsWith(".gba")) return "gba";
            if (low.endsWith(".nds") || low.endsWith(".dsi")) return "nds";
            if (low.endsWith(".gb") || low.endsWith(".gbc")) return "gb";
            if (low.endsWith(".nes") || low.endsWith(".fds")) return "nes";
            if (low.endsWith(".sfc") || low.endsWith(".smc") || low.endsWith(".swc")) return "sfc";
            if (low.endsWith(".md") || low.endsWith(".gen") || low.endsWith(".smd")) return "md";
            if (low.endsWith(".pce") || low.endsWith(".tg16") || low.endsWith(".sgx")) return "pce";
            if (low.endsWith(".ws") || low.endsWith(".wsc")) return "wsc";
            if (low.endsWith(".ngp") || low.endsWith(".ngc")) return "ngp";
            if (low.endsWith(".vb") || low.endsWith(".vboy")) return "vb";
            if (low.endsWith(".elf") || low.endsWith(".prx") || low.endsWith(".psp")) return "psp";
            if (low.endsWith(".n64") || low.endsWith(".z64") || low.endsWith(".v64")) return "n64";
            if (low.endsWith(".sms") || low.endsWith(".gg")) return "sms";
            if (low.endsWith(".cso") || low.endsWith(".chd") || low.endsWith(".iso") || low.endsWith(".m3u")) return "psx";
            if (low.endsWith(".jar") || low.endsWith(".jad")) return "j2me";
        }
        return stored != null ? stored : "";
    }

    // R1847: 供 Switch / Eden 选游戏大厅读取完整游戏卡片（含真实游玩次数与收藏标志）
    List<String[]> loadRich() {
        List<String[]> out = new ArrayList<String[]>();
        libMigrateIfNeeded();
        final String jp = libJsonPath();
        host.nativeLibLoad(jp);
        final int n = host.nativeLibCount();
        for (int i = 0; i < n; i++) {
            String[] e = host.nativeLibEntry(i);
            if (e == null || e.length < 5) continue;
            String fav = (e.length >= 6) ? e[5] : "0";
            String cid = resolveCoreForPath(e[0], e[2]);
            out.add(new String[] { e[0], cid, e[1], e[3], e[4], fav });
        }
        Collections.sort(out, new Comparator<String[]>() {
            @Override public int compare(String[] a, String[] b) {
                long la = 0L, lb = 0L;
                try { la = Long.parseLong(a[3]); } catch (Throwable ignored) { }
                try { lb = Long.parseLong(b[3]); } catch (Throwable ignored) { }
                return Long.compare(lb, la);
            }
        });
        return out;
    }

    boolean toggleFavorite(String path) {
        if (path == null || path.length() == 0) return false;
        libMigrateIfNeeded();
        final String jp = libJsonPath();
        host.nativeLibLoad(jp);
        int r = host.nativeLibToggleFav(path);
        if (r >= 0) {
            host.nativeLibSave(jp);
            return r == 1;
        }
        return false;
    }

    private java.util.List<String[]> libLoad() {
        // R1275: 改读 library.json（与桌面同一份实现）
        java.util.List<String[]> out = new ArrayList<String[]>();
        libMigrateIfNeeded();
        final String jp = libJsonPath();
        host.nativeLibLoad(jp);
        final int n = host.nativeLibCount();
        for (int i = 0; i < n; i++) {
            String[] e = host.nativeLibEntry(i);   // {path,title,coreId,lastPlayedSec,playCount}
            if (e == null || e.length < 5) continue;
            // 沿用旧的四列口径：{path, core, display, lastMs}
            out.add(new String[]{ e[0], resolveCoreForPath(e[0], e[2]), e[1], e[3] });
        }
        return out;
    }

    private void libSave(java.util.List<String[]> list, String touchedPath) {
        // 按 lastMs 降序，截断到 LIB_MAX
        Collections.sort(list, new Comparator<String[]>() {
            @Override public int compare(String[] a, String[] b) {
                return Long.compare(Long.parseLong(b[3]), Long.parseLong(a[3]));
            }
        });
        libMigrateIfNeeded();
        final String jp = libJsonPath();
        host.nativeLibLoad(jp);
        if (touchedPath != null && touchedPath.length() > 0) {
            host.nativeLibTouch(touchedPath);
        }
        // R1858: 按 LIB_MAX 截断超出上限的旧条目（不重复 touch 其它游戏，避免污染核心角标与游玩次数）
        int kept = 0;
        for (int i = 0; i < list.size() && i < LIB_MAX; i++) kept++;
        for (int i = kept; i < list.size(); i++) {
            String[] f = list.get(i);
            if (f != null && f.length > 0 && f[0] != null && f[0].length() > 0) {
                host.nativeLibRemove(f[0]);
            }
        }
        host.nativeLibSave(jp);
    }

    void upsert(String path, String display) { libUpsert(path, display); }

    // 装载成功后调用：存在则更新（路径去重），不存在则插入
    private void libUpsert(String path, String display) {
        final String core = resolveCoreForPath(path, host.nativeCoreName());
        java.util.List<String[]> list = libLoad();
        boolean hit = false;
        for (String[] f : list) {
            if (f[0].equals(path)) {
                f[1] = core == null ? "" : core;
                f[2] = display;
                f[3] = String.valueOf(System.currentTimeMillis());
                hit = true;
                break;
            }
        }
        if (!hit) {
            list.add(new String[] { path, core == null ? "" : core, display,
                    String.valueOf(System.currentTimeMillis()) });
        }
        libSave(list, path);
        Log.i("YCore", "游戏库：记录 " + display + "（核 " + core + "）");
    }

    void remove(String path) { libRemove(path); }

    // R1849: 批量移除游戏库条目（清理 hmds 测试项 / 失效路径，仅读写一次 library.json）
    int removeBatch(List<String> paths) {
        if (paths == null || paths.isEmpty()) return 0;
        libMigrateIfNeeded();
        final String jp = libJsonPath();
        host.nativeLibLoad(jp);
        int removed = 0;
        for (int i = 0; i < paths.size(); i++) {
            String p = paths.get(i);
            if (p != null && p.length() > 0 && host.nativeLibRemove(p)) {
                removed++;
            }
        }
        if (removed > 0) host.nativeLibSave(jp);
        return removed;
    }

    private void libRemove(String path) {
        libMigrateIfNeeded();
        final String jp = libJsonPath();
        host.nativeLibLoad(jp);
        host.nativeLibRemove(path);
        host.nativeLibSave(jp);
    }

    static String formatTime(String ms) {
        try {
            long v = Long.parseLong(ms);
            return new SimpleDateFormat("MM-dd HH:mm", Locale.US).format(new Date(v));
        } catch (Throwable t) {
            return "?";
        }
    }

    boolean isRom(String name) {
        String n = name.toLowerCase(Locale.US);
        for (String e : host.exts()) if (n.endsWith(e)) return true;
        return false;
    }

    List<File> scanAll() {
        List<File> out = new ArrayList<File>();
        List<File> roots = new ArrayList<File>();
        try {
            File ext = Environment.getExternalStorageDirectory();
            if (ext != null) roots.add(ext);
        } catch (Exception ignored) {
        }
        try {
            for (File f : host.context().getExternalFilesDirs(null)) if (f != null) roots.add(f);
        } catch (Exception ignored) {
        }
        for (File r : roots) {
            walk(r, 0, out);
            if (out.size() > 300) break;
        }
        return out;
    }

    private void walk(File dir, int depth, List<File> out) {
        if (dir == null || depth > 6 || out.size() > 300) return;
        File[] fs;
        try {
            fs = dir.listFiles();
        } catch (Exception e) {
            return;
        }
        if (fs == null) return;
        for (File f : fs) {
            if (f == null) continue;
            String n = f.getName();
            if (f.isDirectory()) {
                if (n.startsWith(".") || n.equalsIgnoreCase("Android") || n.equalsIgnoreCase("DCIM")) continue;
                walk(f, depth + 1, out);
            } else if (isRom(n)) {
                out.add(f);
            }
            if (out.size() > 300) return;
        }
    }
}
