package ou.zz.hsh;

// ============================================================================
// RecProvider —— R1237：只读、只放出录屏目录的最小 ContentProvider
//
//   为什么不用 FileProvider：本工程没有 AndroidX 依赖。
//   为什么不用 file://：API 24 起系统直接抛 FileUriExposedException。
//
//   安全边界（**任何一条松掉都等于把私有目录开放出去**）：
//     · 清单里 exported="false"：外部应用不能直接访问本 Provider；
//     · 只接受**单段路径**（不含 / 与 ..），并且必须能在 recDir() 里找到同名文件；
//     · openFile 只开 MODE_READ_ONLY。
// ============================================================================
import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;

public class RecProvider extends ContentProvider {

    public static final String AUTHORITY = "ou.zz.hsh.rec";

    // 与 YActivity.recDir() 同一个目录
    private File recDir() {
        Context c = getContext();
        if (c == null) return null;
        File d = new File(c.getExternalFilesDir(Environment.DIRECTORY_MOVIES), "Y");
        return d;
    }

    // 把 uri 的最后一段解析成 recDir 里的文件；不合法一律返回 null
    private File resolve(Uri uri) {
        if (uri == null) return null;
        if (!AUTHORITY.equals(uri.getAuthority())) return null;
        if (uri.getPathSegments().size() != 1) return null;      // 只允许一段
        final String name = uri.getLastPathSegment();
        if (name == null || name.length() == 0) return null;
        if (name.contains("..") || name.contains("/") || name.contains("\\")) return null;
        final File dir = recDir();
        if (dir == null) return null;
        final File f = new File(dir, name);
        // 规范化后必须仍在 recDir 之下（双保险）
        try {
            final String base = dir.getCanonicalPath();
            final String path = f.getCanonicalPath();
            if (!path.startsWith(base + File.separator)) return null;
        } catch (Exception e) {
            return null;
        }
        if (!f.isFile()) return null;
        return f;
    }

    @Override
    public boolean onCreate() { return true; }

    @Override
    public String getType(Uri uri) {
        File f = resolve(uri);
        if (f == null) return null;
        return f.getName().endsWith(".mp4") ? "video/mp4" : "application/zip";
    }

    @Override
    public Cursor query(Uri uri, String[] projection, String selection,
                        String[] selectionArgs, String sortOrder) {
        File f = resolve(uri);
        if (f == null) return null;
        final String[] cols = { OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE };
        MatrixCursor cur = new MatrixCursor(cols, 1);
        cur.addRow(new Object[] { f.getName(), f.length() });
        return cur;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode)
            throws java.io.FileNotFoundException {
        // 只允许只读：任何写模式一律拒绝
        if (mode != null && mode.contains("w")) {
            throw new java.io.FileNotFoundException("read-only provider");
        }
        File f = resolve(uri);
        if (f == null) throw new java.io.FileNotFoundException(String.valueOf(uri));
        return ParcelFileDescriptor.open(f, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) { return null; }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) { return 0; }

    @Override
    public int update(Uri uri, ContentValues values, String selection,
                      String[] selectionArgs) { return 0; }
}
