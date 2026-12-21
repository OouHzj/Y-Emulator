package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.UriPermission;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.FileInputStream;
import java.io.InputStreamReader;
import java.io.IOException;
import java.util.regex.Pattern;
import java.util.regex.Matcher;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Comparator;
import java.util.List;
import java.util.Locale;

// R1813: Android SAF 零权限文件夹扫库 + 持久化卡带导入 + 友好装载诊断弹窗
//   完全零新增权限（兼容 Android 5.0–15 / API 21–35），彻底解决 Android 11+
//   旧版全盘扫描因缺少 MANAGE_EXTERNAL_STORAGE 而无法使用的历史硬伤。
final class SafRomScanner {

    static final int REQ_TREE = 1003;
    private static final int MAX_DEPTH = 6;
    private static final int MAX_ITEMS = 500;

    static final class Entry {
        final Uri uri;
        final String name;
        final String relDir;
        final long size;
        final long lastMod;

        Entry(Uri uri, String name, String relDir, long size, long lastMod) {
            this.uri = uri;
            this.name = name;
            this.relDir = relDir;
            this.size = size;
            this.lastMod = lastMod;
        }
    }

    static final class ImportedRom {
        final String path;
        final String displayName;
        final boolean reusedCache;

        ImportedRom(String path, String displayName, boolean reusedCache) {
            this.path = path;
            this.displayName = displayName;
            this.reusedCache = reusedCache;
        }
    }

    interface PickCallback {
        void onEntrySelected(Entry entry);
        void onRepickFolder();
    }

    interface ErrorActionCallback {
        void onPickFile();
        void onScanFolder();
    }

    private SafRomScanner() {}

    static boolean openFolderPicker(Activity act) {
        try {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
            intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION
                    | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION
                    | Intent.FLAG_GRANT_PREFIX_URI_PERMISSION);
            act.startActivityForResult(intent, REQ_TREE);
            return true;
        } catch (Throwable t) {
            Log.e("YCore", "打不开 SAF 文件夹选择器: " + t);
            return false;
        }
    }

    static Uri persistTreePermission(Context ctx, Uri treeUri) {
        if (treeUri == null) return null;
        try {
            ctx.getContentResolver().takePersistableUriPermission(
                    treeUri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } catch (Throwable t) {
            Log.w("YCore", "SAF 持久化授权降级为会话有效: " + t);
        }
        return treeUri;
    }

    static Uri parseUsableSavedTree(Context ctx, String savedUriStr) {
        if (savedUriStr == null || savedUriStr.trim().length() == 0) return null;
        try {
            Uri u = Uri.parse(savedUriStr);
            List<UriPermission> perms = ctx.getContentResolver().getPersistedUriPermissions();
            if (perms != null) {
                for (UriPermission p : perms) {
                    if (p != null && p.isReadPermission() && u.equals(p.getUri())) {
                        return u;
                    }
                }
            }
            // 若某些定制 ROM 未列出持久化列表，尝试探测根节点是否可读
            String rootDocId = DocumentsContract.getTreeDocumentId(u);
            Uri probe = DocumentsContract.buildChildDocumentsUriUsingTree(u, rootDocId);
            Cursor c = ctx.getContentResolver().query(
                    probe,
                    new String[] { DocumentsContract.Document.COLUMN_DOCUMENT_ID },
                    null, null, null);
            if (c != null) {
                c.close();
                return u;
            }
        } catch (Throwable ignored) {
        }
        return null;
    }

    static String resolveDisplayName(Context ctx, Uri uri) {
        if (uri == null) return "rom.bin";
        Cursor c = null;
        try {
            c = ctx.getContentResolver().query(
                    uri,
                    new String[] { OpenableColumns.DISPLAY_NAME },
                    null, null, null);
            if (c != null && c.moveToFirst()) {
                int idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (idx >= 0) {
                    String dn = c.getString(idx);
                    if (dn != null && dn.trim().length() > 0) return dn.trim();
                }
            }
        } catch (Throwable ignored) {
        } finally {
            if (c != null) {
                try { c.close(); } catch (Throwable ignored) {}
            }
        }
        String seg = uri.getLastPathSegment();
        if (seg == null || seg.trim().length() == 0) return "rom.bin";
        int sl = Math.max(seg.lastIndexOf('/'), seg.lastIndexOf('\\'));
        if (sl >= 0 && sl + 1 < seg.length()) seg = seg.substring(sl + 1);
        int col = seg.lastIndexOf(':');
        if (col >= 0 && col + 1 < seg.length()) seg = seg.substring(col + 1);
        return seg;
    }

    static long resolveFileSize(Context ctx, Uri uri) {
        if (uri == null) return -1L;
        Cursor c = null;
        try {
            c = ctx.getContentResolver().query(
                    uri,
                    new String[] { OpenableColumns.SIZE },
                    null, null, null);
            if (c != null && c.moveToFirst()) {
                int idx = c.getColumnIndex(OpenableColumns.SIZE);
                if (idx >= 0 && !c.isNull(idx)) return c.getLong(idx);
            }
        } catch (Throwable ignored) {
        } finally {
            if (c != null) {
                try { c.close(); } catch (Throwable ignored) {}
            }
        }
        return -1L;
    }

    static List<Entry> scanTree(Context ctx, Uri treeUri, String[] exts) {
        List<Entry> out = new ArrayList<Entry>();
        if (treeUri == null || exts == null) return out;
        try {
            String rootDocId = DocumentsContract.getTreeDocumentId(treeUri);
            walkTree(ctx.getContentResolver(), treeUri, rootDocId, "", 0, exts, out);
        } catch (Throwable t) {
            Log.e("YCore", "SAF 扫描目录失败: " + t);
        }
        Collections.sort(out, new Comparator<Entry>() {
            @Override public int compare(Entry a, Entry b) {
                int c1 = a.relDir.compareToIgnoreCase(b.relDir);
                if (c1 != 0) return c1;
                return a.name.compareToIgnoreCase(b.name);
            }
        });
        return out;
    }

    private static boolean hasRomExt(String name, String[] exts) {
        if (name == null) return false;
        String lower = name.toLowerCase(Locale.US);
        for (String e : exts) {
            if (lower.endsWith(e)) return true;
        }
        return false;
    }

    private static void walkTree(ContentResolver cr, Uri treeUri, String parentDocId,
                                 String relDir, int depth, String[] exts, List<Entry> out) {
        if (depth > MAX_DEPTH || out.size() >= MAX_ITEMS) return;
        Uri childrenUri = DocumentsContract.buildChildDocumentsUriUsingTree(treeUri, parentDocId);
        final String[] proj = {
                DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                DocumentsContract.Document.COLUMN_MIME_TYPE,
                DocumentsContract.Document.COLUMN_SIZE,
                DocumentsContract.Document.COLUMN_LAST_MODIFIED
        };
        Cursor c = null;
        try {
            c = cr.query(childrenUri, proj, null, null, null);
            if (c == null) return;
            while (c.moveToNext() && out.size() < MAX_ITEMS) {
                String docId = c.getString(0);
                String name = c.getString(1);
                String mime = c.getString(2);
                long size = c.isNull(3) ? 0L : c.getLong(3);
                long mod = c.isNull(4) ? 0L : c.getLong(4);
                if (docId == null || name == null || name.length() == 0) continue;
                if (DocumentsContract.Document.MIME_TYPE_DIR.equals(mime)) {
                    if (name.startsWith(".") || name.equalsIgnoreCase("Android")
                            || name.equalsIgnoreCase("DCIM")
                            || name.equalsIgnoreCase("Alarms")
                            || name.equalsIgnoreCase("Notifications")) {
                        continue;
                    }
                    String nextRel = relDir.length() == 0 ? name : (relDir + "/" + name);
                    walkTree(cr, treeUri, docId, nextRel, depth + 1, exts, out);
                } else if (hasRomExt(name, exts)) {
                    Uri docUri = DocumentsContract.buildDocumentUriUsingTree(treeUri, docId);
                    out.add(new Entry(docUri, name, relDir, size, mod));
                }
            }
        } catch (Throwable t) {
            Log.w("YCore", "SAF 子目录跳过(" + relDir + "): " + t);
        } finally {
            if (c != null) {
                try { c.close(); } catch (Throwable ignored) {}
            }
        }
    }

    private static String fnv1aHex8(String s) {
        int h = 0x811c9dc5;
        if (s != null) {
            for (int i = 0; i < s.length(); i++) {
                h ^= (s.charAt(i) & 0xFF);
                h *= 0x01000193;
            }
        }
        return String.format(Locale.US, "%08x", h);
    }

    // 拷贝到 App 私有持久化目录 <filesDir>/roms/（不被系统清缓存冲毁，确保 .sav 长期绑定稳定）
    static ImportedRom importUriToPersistentStorage(Context ctx, Uri uri,
                                                    String displayName,
                                                    long expectedSize,
                                                    String sanitizedName) throws Exception {
        File romDir = new File(ctx.getFilesDir(), "roms");
        if (!romDir.exists()) romDir.mkdirs();

        String safeName = (sanitizedName != null && sanitizedName.length() > 0)
                ? sanitizedName : "rom.bin";
        String key = (uri != null ? uri.toString() : "") + "|" + safeName;
        String fileName = fnv1aHex8(key) + "_" + safeName;
        File dst = new File(romDir, fileName);

        long knownSize = expectedSize > 0L ? expectedSize : resolveFileSize(ctx, uri);
        if (dst.isFile() && dst.length() > 0L && knownSize > 0L && dst.length() == knownSize) {
            return new ImportedRom(dst.getAbsolutePath(), displayName, true);
        }

        File tmp = new File(romDir, fileName + ".tmp");
        InputStream in = ctx.getContentResolver().openInputStream(uri);
        if (in == null) {
            throw new java.io.IOException("无法打开所选文件输入流");
        }
        FileOutputStream out = null;
        try {
            out = new FileOutputStream(tmp);
            byte[] buf = new byte[1 << 16];
            int n;
            long total = 0L;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
                total += n;
            }
            out.flush();
            out.close();
            out = null;
            if (total <= 0L) {
                tmp.delete();
                throw new java.io.IOException("所选文件为空（0 字节）");
            }
            if (dst.exists()) dst.delete();
            if (!tmp.renameTo(dst)) {
                throw new java.io.IOException("无法写入私有持久化目录");
            }
            return new ImportedRom(dst.getAbsolutePath(), displayName, false);
        } finally {
            try { in.close(); } catch (Throwable ignored) {}
            if (out != null) {
                try { out.close(); } catch (Throwable ignored) {}
            }
            if (tmp.exists()) tmp.delete();
        }
    }

    static boolean isDiscDescriptor(String name) {
        String lower = name.toLowerCase(Locale.US);
        return lower.endsWith(".m3u") || lower.endsWith(".cue");
    }

    // Resolve relative to the descriptor inside the tree chosen in the system picker.
    static String discRelativePath(String parent, String reference) throws IOException {
        String path = reference.replace('\\', '/');
        if (path.isEmpty() || path.startsWith("/") || path.indexOf(':') >= 0 || path.indexOf('\0') >= 0) {
            throw new IOException("光盘列表需要使用相对路径：" + reference);
        }
        ArrayList<String> parts = new ArrayList<String>();
        for (String part : (parent + "/" + path).split("/")) {
            if (part.isEmpty() || part.equals(".")) continue;
            if (part.equals("..")) {
                if (parts.isEmpty()) throw new IOException("光盘文件在所选文件夹之外：" + reference);
                parts.remove(parts.size() - 1);
            } else {
                parts.add(part);
            }
        }
        if (parts.isEmpty()) throw new IOException("缺少光盘文件名");
        return android.text.TextUtils.join("/", parts);
    }

    private static final Pattern CUE_FILE = Pattern.compile(
            "^\\s*FILE\\s+(?:\"([^\"]+)\"|(\\S+))\\s+\\S+.*$", Pattern.CASE_INSENSITIVE);

    static List<String> discReferences(File descriptor) throws IOException {
        boolean cue = descriptor.getName().toLowerCase(Locale.US).endsWith(".cue");
        List<String> refs = new ArrayList<String>();
        try (BufferedReader reader = new BufferedReader(new InputStreamReader(
                new FileInputStream(descriptor), java.nio.charset.StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) {
                line = line.replace("\uFEFF", "").trim();
                if (line.isEmpty() || line.startsWith("#")) continue;
                if (cue) {
                    Matcher file = CUE_FILE.matcher(line);
                    if (file.matches()) refs.add(file.group(1) != null ? file.group(1) : file.group(2));
                } else {
                    if (line.length() > 1 && line.startsWith("\"") && line.endsWith("\"")) {
                        line = line.substring(1, line.length() - 1);
                    }
                    if (!line.toLowerCase(Locale.US).matches(".*\\.(?:cue|bin|iso|cso|chd)$")) {
                        throw new IOException("列表中包含不支持的光盘：" + line);
                    }
                    refs.add(line);
                }
            }
        }
        if (refs.isEmpty()) throw new IOException("光盘描述文件中没有可读轨道");
        return refs;
    }

    private static Entry treeFile(Context ctx, Uri tree, String relative) throws IOException {
        String id = DocumentsContract.getTreeDocumentId(tree);
        String[] parts = relative.split("/");
        for (int i = 0; i < parts.length; i++) {
            Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, id);
            String[] columns = { DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                    OpenableColumns.DISPLAY_NAME, DocumentsContract.Document.COLUMN_MIME_TYPE, OpenableColumns.SIZE };
            boolean wantDir = i + 1 < parts.length;
            String next = null;
            try (Cursor c = ctx.getContentResolver().query(children, columns, null, null, null)) {
                while (c != null && c.moveToNext()) {
                    if (!parts[i].equals(c.getString(1))
                            || wantDir != DocumentsContract.Document.MIME_TYPE_DIR.equals(c.getString(2))) continue;
                    next = c.getString(0);
                    if (!wantDir) {
                        return new Entry(DocumentsContract.buildDocumentUriUsingTree(tree, next),
                                parts[i], "", c.isNull(3) ? -1L : c.getLong(3), 0L);
                    }
                    break;
                }
            }
            if (next == null) throw new IOException("所选文件夹中找不到：" + relative);
            id = next;
        }
        throw new IOException("缺少轨道：" + relative);
    }

    private static String digestHex(byte[] bytes) {
        StringBuilder hex = new StringBuilder();
        for (byte b : bytes) hex.append(String.format(Locale.US, "%02x", b & 255));
        return hex.toString();
    }

    private static void removeImportTemp(File file) {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) removeImportTemp(child);
        file.delete();
    }

    static synchronized ImportedRom importDiscSet(Context ctx, Uri tree, Entry entry) throws Exception {
        File romDir = new File(ctx.getFilesDir(), "roms");
        if (!romDir.isDirectory() && !romDir.mkdirs()) throw new IOException("无法新建游戏目录");
        String session = java.util.UUID.randomUUID().toString();
        File stage = new File(romDir, ".disc-import-" + session);
        File link = new File(romDir, ".disc-link-" + session);
        String first = discRelativePath(entry.relDir, entry.name);
        ArrayList<String> pending = new ArrayList<String>();
        java.util.Set<String> queued = new java.util.HashSet<String>();
        pending.add(first);
        queued.add(first);
        java.security.MessageDigest setHash = java.security.MessageDigest.getInstance("SHA-256");
        byte[] buf = new byte[65536];
        if (!stage.mkdir()) throw new IOException("无法新建光盘缓存");
        try {
            for (int i = 0; i < pending.size(); i++) {
                String rel = pending.get(i);
                Entry item = i == 0 ? entry : treeFile(ctx, tree, rel);
                File dest = new File(stage, rel);
                File parent = dest.getParentFile();
                if (!parent.isDirectory() && !parent.mkdirs()) throw new IOException("无法创建光盘子目录");
                java.security.MessageDigest hash = java.security.MessageDigest.getInstance("SHA-256");
                long total = 0;
                boolean descriptor = isDiscDescriptor(rel);
                try (InputStream in = ctx.getContentResolver().openInputStream(item.uri);
                     FileOutputStream out = new FileOutputStream(dest)) {
                    if (in == null) throw new IOException("无法读取：" + rel);
                    int n;
                    while ((n = in.read(buf)) != -1) {
                        total += n;
                        if (descriptor && total > 1048576L) throw new IOException("光盘描述文件过大");
                        out.write(buf, 0, n);
                        hash.update(buf, 0, n);
                    }
                }
                if (total == 0 || (item.size > 0 && total != item.size)) throw new IOException("读取不完整：" + rel);
                setHash.update(rel.getBytes(java.nio.charset.StandardCharsets.UTF_8));
                setHash.update((byte) 0);
                setHash.update(hash.digest());
                if (descriptor) {
                    int slash = rel.lastIndexOf('/');
                    String dir = slash < 0 ? "" : rel.substring(0, slash);
                    for (String ref : discReferences(dest)) {
                        String child = discRelativePath(dir, ref);
                        if (rel.toLowerCase(Locale.US).endsWith(".cue") && isDiscDescriptor(child)) {
                            throw new IOException("CUE 需要引用轨道文件：" + ref);
                        }
                        if (queued.add(child)) pending.add(child);
                    }
                }
            }
            File complete = new File(romDir, "disc-data-" + digestHex(setHash.digest()));
            if (!complete.isDirectory() && !stage.renameTo(complete)) throw new IOException("无法保存光盘组");
            String key = digestHex(java.security.MessageDigest.getInstance("SHA-256")
                    .digest(entry.uri.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8)));
            File current = new File(romDir, "disc-" + key);
            android.system.Os.symlink(complete.getName(), link.getPath());
            android.system.Os.rename(link.getPath(), current.getPath());
            return new ImportedRom(new File(current, first).getAbsolutePath(), entry.name, false);
        } finally {
            if (stage.exists()) removeImportTemp(stage);
            link.delete();
        }
    }

    static String formatSize(long bytes) {
        if (bytes <= 0L) return "未知大小";
        long kb = Math.max(1L, (bytes + 1023L) / 1024L);
        if (kb >= 1024L) {
            return String.format(Locale.US, "%.1f MB", kb / 1024.0);
        }
        return kb + " KB";
    }

    static void showTreeResultsDialog(Activity act, boolean dark, int bg, int fg, int accent,
                                      String folderLabel, List<Entry> entries,
                                      final PickCallback cb) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;

        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        TextView head = new TextView(act);
        if (entries.isEmpty()) {
            head.setText("在目录「" + folderLabel + "」下未找到支持的卡带或 .zip。\n"
                    + "可点下方「更换文件夹」选择存放 ROM 的目录。");
        } else {
            head.setText("目录：" + folderLabel + "（共 " + entries.size()
                    + " 个卡带 · 点选即自动缓存并绑定 .sav）");
        }
        head.setTextColor(subFg);
        head.setTextSize(12.5f);
        head.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        box.addView(head);

        final AlertDialog[] holder = new AlertDialog[1];
        for (int i = 0; i < entries.size(); i++) {
            final Entry item = entries.get(i);
            LinearLayout card = new LinearLayout(act);
            card.setOrientation(LinearLayout.HORIZONTAL);
            card.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(card, dark, accent, dm);

            TextView badge = UiStyle.makeCoreBadge(act, UiStyle.extToCoreLabel(item.name), dm);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            blp.rightMargin = UiStyle.dp(dm, 10f);
            card.addView(badge, blp);

            LinearLayout meta = new LinearLayout(act);
            meta.setOrientation(LinearLayout.VERTICAL);

            TextView titleTv = new TextView(act);
            titleTv.setText(item.name);
            titleTv.setTextColor(fg);
            titleTv.setTextSize(14f);
            titleTv.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
            titleTv.setSingleLine(true);
            titleTv.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            meta.addView(titleTv);

            TextView subTv = new TextView(act);
            String prefix = item.relDir.length() > 0 ? (item.relDir + "  ·  ") : "";
            subTv.setText(prefix + formatSize(item.size));
            subTv.setTextColor(subFg);
            subTv.setTextSize(11.5f);
            meta.addView(subTv);

            card.addView(meta, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            card.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (holder[0] != null) holder[0].dismiss();
                    if (cb != null) cb.onEntrySelected(item);
                }
            });
            box.addView(card);
        }

        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(box);

        final int lang = act.getSharedPreferences("y", android.content.Context.MODE_PRIVATE).getInt("ui.lang", 0);
        holder[0] = UiStyle.themedDialog(act, dark)
                .setTitle(I18nCatalog.translate(lang, "文件夹卡带列表"))
                .setView(sv)
                .setNeutralButton("更换文件夹", new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int w) {
                        if (cb != null) cb.onRepickFolder();
                    }
                })
                .setNegativeButton(I18nCatalog.translate(lang, "关闭"), null)
                .create();
        holder[0].show();
    }

    static void showLoadErrorDialog(Activity act, boolean dark, int bg, int fg, int accent,
                                    String displayName, String[] diag4, String rawErr,
                                    final ErrorActionCallback cb) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xB8000000;
        final String title = (diag4 != null && diag4.length > 1 && diag4[1] != null)
                ? diag4[1] : "卡带装载失败";
        final String detail = (diag4 != null && diag4.length > 2 && diag4[2] != null)
                ? diag4[2] : (rawErr != null ? rawErr : "未知错误");
        final String hint = (diag4 != null && diag4.length > 3 && diag4[3] != null)
                ? diag4[3] : "请重新选择卡带文件。";

        LinearLayout box = new LinearLayout(act);
        box.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(box, dark, bg, dm);

        LinearLayout card = new LinearLayout(act);
        card.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleCard(card, dark, accent, dm);

        TextView fileTv = new TextView(act);
        fileTv.setText("目标文件：" + (displayName != null ? displayName : "(未命名)"));
        fileTv.setTextColor(fg);
        fileTv.setTextSize(13.5f);
        fileTv.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        card.addView(fileTv);

        TextView reasonTv = new TextView(act);
        reasonTv.setText("\n原因：" + detail);
        reasonTv.setTextColor(fg);
        reasonTv.setTextSize(13f);
        card.addView(reasonTv);

        TextView hintTv = new TextView(act);
        hintTv.setText("\n建议：" + hint);
        hintTv.setTextColor(subFg);
        hintTv.setTextSize(12.5f);
        card.addView(hintTv);

        if (rawErr != null && rawErr.length() > 0) {
            TextView rawTv = new TextView(act);
            rawTv.setText("\n诊断详情：" + rawErr);
            rawTv.setTextColor((fg & 0x00FFFFFF) | 0x80000000);
            rawTv.setTextSize(11f);
            card.addView(rawTv);
        }

        box.addView(card);
        ScrollView sv = new ScrollView(act);
        sv.setBackgroundColor(bg);
        sv.addView(box);

        UiStyle.themedDialog(act, dark)
                .setTitle(title)
                .setView(sv)
                .setPositiveButton("选择文件", new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int w) {
                        if (cb != null) cb.onPickFile();
                    }
                })
                .setNeutralButton("扫描文件夹", new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int w) {
                        if (cb != null) cb.onScanFolder();
                    }
                })
                .setNegativeButton("关闭", null)
                .show();
    }
}
