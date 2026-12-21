package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.DialogInterface;
import android.graphics.Bitmap;
import android.graphics.Typeface;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

// R1824: 从遗留 YActivity.java 抽离的截图编码保存与录屏文件管理弹窗模块（零块注释）
final class CaptureUiHelper {
    private CaptureUiHelper() {}

    interface RecordingsActions {
        void onPlay(File f);
        void onZipInfo();
        void onShare(File f);
        void onExport(File f);
        void onDeleted(File f);
        void onDeleteFailed();
        void onClearAll();
    }

    static void decodeRgb565Into(short[] px, int[] argb, int base) {
        for (int k = 0; k < px.length; k++) {
            final int v = px[k] & 0xFFFF;
            final int r = ((v >> 11) & 0x1F) * 255 / 31;
            final int g = ((v >> 5) & 0x3F) * 255 / 63;
            final int b = (v & 0x1F) * 255 / 31;
            argb[base + k] = 0xFF000000 | (r << 16) | (g << 8) | b;
        }
    }

    static File saveArgbPng(File dir, int outW, int outH, int[] argb) throws Exception {
        Bitmap bmp = Bitmap.createBitmap(argb, outW, outH, Bitmap.Config.ARGB_8888);
        dir.mkdirs();
        File f = new File(dir, "shot_" + System.currentTimeMillis() + ".png");
        FileOutputStream fo = new FileOutputStream(f);
        try {
            bmp.compress(Bitmap.CompressFormat.PNG, 100, fo);
        } finally {
            fo.close();
            bmp.recycle();
        }
        return f;
    }

    static String humanSize(long bytes) {
        if (bytes < 1024) return bytes + " B";
        if (bytes < 1024 * 1024) return (bytes / 1024) + " KB";
        return String.format(Locale.US, "%.1f MB", bytes / 1048576.0);
    }

    static AlertDialog showRecordingsDialog(final Activity act, final File[] fs,
            final boolean dark, final int bg, final int fg, final int accent,
            final LibrarySlotsUi.Translator tr, final RecordingsActions actions) {
        final DisplayMetrics dm = act.getResources().getDisplayMetrics();
        final int subFg = (fg & 0x00FFFFFF) | 0xA8000000;
        final LinearLayout box = DialogsHelper.makeSurface(act, dark, bg);
        final AlertDialog[] holder = new AlertDialog[1];
        final List<File> liveFiles = new ArrayList<File>();
        for (File f : fs) liveFiles.add(f);

        final TextView head = new TextView(act);
        head.setTextSize(13f);
        head.setTextColor(subFg);
        head.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        box.addView(head);

        final LinearLayout listBox = new LinearLayout(act);
        listBox.setOrientation(LinearLayout.VERTICAL);
        box.addView(listBox);

        final Runnable refreshHeader = new Runnable() {
            @Override public void run() {
                long total = 0;
                for (File f : liveFiles) total += f.length();
                head.setText(liveFiles.isEmpty()
                        ? tr.tr("还没有录制文件。长按「截图」开始录屏。")
                        : tr.tr("共 ") + liveFiles.size() + tr.tr(" 个文件，合计 ") + humanSize(total));
            }
        };
        refreshHeader.run();

        // R1885: 告别隐藏式长按旧列表，每条录屏直接呈现「播放/相册/分享/删」现代胶囊，删除原位移除不跳顶
        final SimpleDateFormat fmt = new SimpleDateFormat("MM-dd HH:mm", Locale.US);
        for (int i = 0; i < fs.length; i++) {
            final File ff = fs[i];
            final boolean isMp4 = ff.getName().endsWith(".mp4");
            final LinearLayout card = new LinearLayout(act);
            card.setOrientation(LinearLayout.VERTICAL);
            UiStyle.styleCard(card, dark, accent, dm);

            LinearLayout topRow = new LinearLayout(act);
            topRow.setOrientation(LinearLayout.HORIZONTAL);
            topRow.setGravity(Gravity.CENTER_VERTICAL);
            TextView badge = UiStyle.makeCoreBadge(act, isMp4 ? "MP4" : "ZIP", dm);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            blp.rightMargin = UiStyle.dp(dm, 8f);
            topRow.addView(badge, blp);

            LinearLayout meta = new LinearLayout(act);
            meta.setOrientation(LinearLayout.VERTICAL);
            TextView titleTv = new TextView(act);
            titleTv.setText(ff.getName());
            titleTv.setTextColor(fg);
            titleTv.setTextSize(13.5f);
            titleTv.setTypeface(Typeface.DEFAULT_BOLD);
            titleTv.setSingleLine(true);
            titleTv.setEllipsize(TextUtils.TruncateAt.MIDDLE);
            meta.addView(titleTv);

            TextView subTv = new TextView(act);
            subTv.setText(humanSize(ff.length()) + "  ·  " + fmt.format(new Date(ff.lastModified())));
            subTv.setTextColor(subFg);
            subTv.setTextSize(11.5f);
            meta.addView(subTv);
            topRow.addView(meta, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));
            card.addView(topRow);

            LinearLayout actRow = new LinearLayout(act);
            actRow.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams arlp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            arlp.topMargin = UiStyle.dp(dm, 8f);

            Button playBtn = new Button(act);
            playBtn.setText(isMp4 ? tr.tr("播放") : tr.tr("说明"));
            UiStyle.styleCompactPill(playBtn, true, true, dark, fg, accent, dm);
            playBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (isMp4) actions.onPlay(ff);
                    else actions.onZipInfo();
                }
            });
            LinearLayout.LayoutParams p1 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            actRow.addView(playBtn, p1);

            if (isMp4) {
                Button expBtn = new Button(act);
                expBtn.setText(tr.tr("相册"));
                UiStyle.styleCompactPill(expBtn, false, true, dark, fg, accent, dm);
                expBtn.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) { actions.onExport(ff); }
                });
                LinearLayout.LayoutParams p2 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
                p2.leftMargin = UiStyle.dp(dm, 6f);
                actRow.addView(expBtn, p2);
            }

            Button shareBtn = new Button(act);
            shareBtn.setText(tr.tr("分享"));
            UiStyle.styleCompactPill(shareBtn, false, true, dark, fg, accent, dm);
            shareBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) { actions.onShare(ff); }
            });
            LinearLayout.LayoutParams p3 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
            p3.leftMargin = UiStyle.dp(dm, 6f);
            actRow.addView(shareBtn, p3);

            Button delBtn = new Button(act);
            delBtn.setText(tr.tr("删"));
            UiStyle.styleCompactPill(delBtn, false, true, dark, fg, accent, dm);
            delBtn.setOnClickListener(new View.OnClickListener() {
                @Override public void onClick(View v) {
                    UiStyle.themedDialog(act, dark)
                            .setTitle(tr.tr("确定删除录屏"))
                            .setMessage(tr.tr("确定删除 ") + ff.getName() + tr.tr(" 吗？此操作无法恢复。"))
                            .setPositiveButton(tr.tr("删除"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d, int w) {
                                    if (ff.delete()) {
                                        liveFiles.remove(ff);
                                        listBox.removeView(card);
                                        refreshHeader.run();
                                        actions.onDeleted(ff);
                                    } else {
                                        actions.onDeleteFailed();
                                    }
                                }
                            })
                            .setNegativeButton(tr.tr("取消"), null)
                            .show();
                }
            });
            LinearLayout.LayoutParams p4 = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            p4.leftMargin = UiStyle.dp(dm, 6f);
            actRow.addView(delBtn, p4);

            card.addView(actRow, arlp);
            listBox.addView(card);
        }

        AlertDialog.Builder db = UiStyle.themedDialog(act, dark)
                .setTitle(tr.tr("录屏文件"))
                .setView(DialogsHelper.wrapScroll(act, bg, box))
                .setNegativeButton(tr.tr("关闭"), null);
        if (!liveFiles.isEmpty()) {
            db.setPositiveButton(tr.tr("清空全部"), new DialogInterface.OnClickListener() {
                @Override public void onClick(DialogInterface d, int w) {
                    UiStyle.themedDialog(act, dark)
                            .setTitle(tr.tr("确定清空全部录屏"))
                            .setMessage(tr.tr("确定删除全部 ") + liveFiles.size() + tr.tr(" 个录屏文件吗？"))
                            .setPositiveButton(tr.tr("确定清空"), new DialogInterface.OnClickListener() {
                                @Override public void onClick(DialogInterface d2, int w2) {
                                    actions.onClearAll();
                                }
                            })
                            .setNegativeButton(tr.tr("取消"), null)
                            .show();
                }
            });
        }
        holder[0] = db.create();
        holder[0].show();
        return holder[0];
    }
}
