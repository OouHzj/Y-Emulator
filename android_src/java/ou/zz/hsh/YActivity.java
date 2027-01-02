package ou.zz.hsh;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.ContentValues;   // R1213
import android.media.AudioAttributes;   // R1215
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.media.MediaMuxer;
import android.media.MediaFormat;
import android.media.MediaCodec;
import android.graphics.Canvas;
import android.graphics.BitmapFactory;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.Environment;
import android.provider.Settings;
import android.provider.MediaStore;
import android.util.Log;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;   // R1216
import android.widget.EditText;   // R1258: 金手指码输入框
import android.widget.TextView;

import java.io.File;
import java.io.FileOutputStream;
import java.util.zip.ZipOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;

// Y —— Android 端（★ 第 204 轮：双屏 + 虚拟按键 + 触屏）
// 1) 双屏：NDS 上下两屏，默认上下排布；「屏」按钮循环 上下 / 仅上 / 仅下
// 2) 虚拟按键：十字键 + ABXY + L/R + Start/Select，覆盖层自绘，支持多点触控
// 3) 触屏：非按键区域的手指位置反算成模拟器坐标，落在下屏即为触摸输入
public class YActivity extends Activity implements SurfaceHolder.Callback {

    static {
        System.loadLibrary("ycore");
    }

    // 与 core_api.h 的 KEY_* 一致
    // R1231b: 档位取值（移到外层：内部类不允许静态字段）
    private static final float[] SIZE_STEPS = { 0.75f, 1.0f, 1.3f };
    private static final float[] ALPHA_STEPS = { 0.45f, 0.75f, 1.0f };
    private static final int K_A = 1 << 0, K_B = 1 << 1, K_SELECT = 1 << 2, K_START = 1 << 3;
    private static final int K_RIGHT = 1 << 4, K_LEFT = 1 << 5, K_UP = 1 << 6, K_DOWN = 1 << 7;
    private static final int K_R = 1 << 8, K_L = 1 << 9, K_X = 1 << 10, K_Y = 1 << 11;

    // R1804: 补全全部 18 核 + J2ME + C64 + .zip 压缩包直读识别
    private static final String[] EXTS = {
            ".nds", ".srl", ".gba", ".gb", ".gbc", ".nes", ".fds",
            ".md", ".gen", ".smd", ".bin", ".sfc", ".smc", ".pce", ".tg16",
            ".ws", ".wsc", ".ngp", ".ngc", ".vb", ".vboy", ".elf", ".prx", ".psp", ".pbp", ".n64", ".z64", ".v64", ".com", ".exe",
            ".psx", ".ps-exe", ".iso", ".cue", ".ss", ".sat",
            ".cps", ".cps1", ".cps2", ".sms", ".gg", ".msx", ".rom",
            ".z80", ".sna", ".tap", ".neo", ".jar", ".prg", ".cia", ".zip", ".7z", ".cso", ".chd", ".m3u"
    };
    private static final int REQ_PICK = 1001;
    private static final int REQ_ALLFILES = 1002;

    private SurfaceView surfaceView;
    private PadView pad;
    private TextView status;
    private Button screenBtn;
    private Button changeBtn;
    private Button padBtn;
    private Button menuBtn;
    private android.widget.LinearLayout drawer;
    private boolean drawerOpen = false;
    private boolean fromIntent = false;
    private boolean loaded = false;
    private AlertDialog shown = null;
    private android.content.SharedPreferences prefs;
    private String lastRom = null;
    private boolean scanWanted = false;
    private int layoutMode = 0;

    private static native void nativeSetSurface(Surface surface, int w, int h);
    private static native void nativeReleaseSurface();
    private static native void nativeStart(String romPath);
    private static native String nativeLastError();   // R1804: 回传装载/ZIP解压失败原因
    private static native String nativeSanitizeImportName(String rawName);   // R1813: SAF 文件名规范化
    private static native String[] nativeDiagnoseError(String rawErr, String romPath);   // R1813: 友好错误诊断
    private static native String nativeGameConfigKey(String romPath);   // R1837: 逐游戏独立配置指纹键
    private static native void nativeSetNdsLid(boolean closed);         // R1839: NDS 合盖/开盖 IRQ22
    private static native void nativeSetNdsMicBlow(boolean active);     // R1839: NDS 零权限软件模拟吹麦
    private static native void nativeSetNdsRtc(boolean useReal, long offsetSec);  // R1839: NDS RTC 自定义偏移
    private static native String nativeNdsHdPack(String root, String expectedId, int[] stats);
    private static native void nativeSetNds3DScale(int scale);          // R1901: 1–6× 双屏输出，3D 光栅上限 3×
    private static native void nativeSetLcdColor(boolean on);           // GBA/GBC 硬件 LCD 液晶校色
    private static native void nativeSetPsxScale(int scale);            // PS1 3D 内部分辨率倍率（1=原生 2=高清2×）
    private static native void nativeSetVbPalette(int mode);            // Virtual Boy 立体配色（0=红黑 1=红青3D 2=灰度）
    private static native void nativeSetDisplayOptions(int aspectMode, boolean integerScale, int gbPalette);  // R1840
    private static native void nativeSetFrameSkip(int mode);   // R1840: 动态智能/固定跳帧
    private static native void nativeSetSmooth120(boolean on); // R1857: 120Hz 原速平滑补帧
    private static native void nativeMemSearchReset();         // R1842: 跨 16 核实时内存搜索器
    private static native int nativeMemSearchRun(int width, int op, long targetVal);
    private static native String[] nativeMemSearchResults(int maxCount);
    private static native boolean nativeMemPoke(int addr, int width, long val);
    private static native boolean nativeMemFreezeSet(int addr, int width, long val, boolean enabled, String label);
    private static native boolean nativeMemFreezeRemove(int addr);
    private static native String[] nativeMemFreezeList();
    private static native String nativeRomGameCode();           // R1843: ROM 4 字游戏码自动提取
    private static native String nativeCheatDbLoad(String path, String cfgPath);
    private static native String nativeCheatDbStatus();
    private static native String[] nativeCheatDbSearchGames(String query, int maxCount);
    private static native boolean nativeCheatDbSelectGame(int idx, String cfgPath);
    private static native String[] nativeCheatDbItems(String filter, int maxCount);
    private static native boolean nativeCheatDbSetEnabled(int idx, boolean on, String cfgPath);
    private static native void nativeCheatDbClearEnabled(String cfgPath);
    private static native String[] nativeBiosStatusRows();           // R1864: 多机种 BIOS / 固件管理
    private static native String nativeBiosImport(String srcPath);
    private static native boolean nativeBiosRemove(String slotId);
    private static native int nativeGetDiscCount();                  // R1869: 多碟光盘(.m3u)无缝热换碟
    private static native int nativeGetDiscIndex();
    private static native String[] nativeGetDiscLabels();
    private static native String nativeSwapDisc(int idx);
    private static native boolean nativeFlushBattery();   // R1812: 主动原子落盘电池 .sav
    private static native int nativeFlushBatteryStatus(); // 区分 OK/UNCHANGED/WRITE_FAILED/CORRUPT_SOURCE
    private static native void nativeStop();
    private static native void nativeSetPaused(boolean on);   // R1268
    private static native void nativeSetKeys(int mask);
    private static native void nativeSetTurbo(int mask, int halfPeriod);   // R1819: 帧同步连发器
    private static native void nativeSetTurboEx(int mask, int toggleMask, int hz);   // R1844: 5-30Hz 按住/开关双模式连发
    private static native boolean nativeSendKeyChar(int ascii, boolean down);   // R1820: 微机折叠键盘直通输入
    private GamepadManager gamepadMgr = null;        // R1820: 蓝牙/USB 手柄热插拔管理
    private MiniKeyboardOverlay miniKbd = null;      // R1820: 微机核折叠小键盘
    // R1215 / R1809 / R1828 / R1832: 独立会话与管理模块
    private AudioSessionHelper audioSession = null;
    private DiagnosticsSaveHelper diagHelper = null;
    private RomLibraryStore romLibStore = null;
    private SlotCheatRewindHelper slotCheatRewind = null;
    private KeymapOnboardHelper keymapOnboard = null;
    private DrawerBuilder drawerBuilder = null;
    private ThemePaletteHelper themeHelper = null;
    private PerGameConfigStore perGameStore = null;   // R1837: 逐游戏独立配置（Per-Game Overrides）
    private BackupRestoreHelper backupHelper = null;  // R1838: 整机备份/恢复 ZIP 模块
    private NdsToolsHelper ndsToolsHelper = null;     // R1839: NDS 旗舰专属工具（合盖/吹麦/双屏瞬切/RTC）
    private DisplayOptionsHelper displayOptHelper = null;  // R1840: 进阶纯平画质与显示自由度面板
    private MemSearchHelper memSearchHelper = null;        // R1842: 跨 16 核实时内存搜索器与冻结锁
    private CheatDbHelper cheatDbHelper = null;            // R1843: 离线金手指库（usrcheat.dat / .cht）
    private BiosManagerHelper biosManagerHelper = null;    // R1864: 多机种 BIOS / 固件管理中心
    private AdvancedControlsHelper advControlsHelper = null; // R1844: 高级操控（宏键/快捷钮/多布局/5-30Hz/皮肤边框）
    private HomeLauncherView homeLauncher = null;          // R1847: Switch / Eden 风格独立全屏选游戏大厅
    private StartupIntroView startupIntroView = null;      // R1857: 加速版矢量启动开屏动画（可在设置中开关）
    private boolean inHomeMode = false;                    // R1847: 当前是否处于选游戏大厅
    private long playSessionStartMs = 0L;                  // R1847: 本局开始时间戳（用于累计游玩时长）
    private android.os.Handler autoSaveHandler = null;     // R1849: 游戏内定时自动存档调度器
    private final Runnable autoSaveTick = new Runnable() {
        @Override public void run() {
            if (!loaded || inHomeMode || paused) return;
            final int min = prefs != null ? prefs.getInt("save.autoIntervalMin", 3) : 0;
            if (min <= 0) return;
            flushBatteryChecked("auto-timer");
            try { scr().triggerSaveAutoSlot(); } catch (Throwable ignored) { }
            if (autoSaveHandler != null) {
                autoSaveHandler.postDelayed(this, min * 60000L);
            }
        }
    };
    private TextView fqLidTv = null;                  // R1839: 悬浮快捷条合盖状态标签
    private String lastDisplay = "";                  // R1837: 当前装载卡带的展示名
    private AlertDialog dlgSlots = null;   // R1216: 存档槽浮层
    private Button saveBtn = null;
    private AlertDialog dlgCheats = null;   // R1217: 金手指浮层
    private Button cheatBtn = null;
    // R1218 的 speedBtn 已在上面声明

    // R1216: 存档槽
    // R1217: 金手指
    // R1218: 倍速
    // R1219: 截图 / 录屏
    private static native String nativeCoreName();   // R1221
    private static native int nativeScreenSize(int which);
    // R1232: 抓屏转 NV12（供 MediaCodec）
    private static native int nativeGrabNv12(int which, byte[] dst, int tw, int th);
    private static native boolean nativeGrabPixels(int which, short[] dst, int tw, int th);

    private static native void nativeSetSpeed(int milli);
    private static native void nativeSetFastHold(boolean on);

    // R1258: 自由文本码（返回写入条数；-1 = 该核不支持）
    private static native int nativeCheatText(String codes);
    private static native int nativeMemAccessible();
    // R1271: 安装包自检（reportOut[0] 回传报告）
    private static native int nativeSelfCheck(String[] reportOut);
    // R1272: 性能统计（读后清零；长度 7 时第 7 项为采样窗口微秒）
    private static native void nativePerfStats(long[] out);
    // R1854: HUD 浮字非破坏式帧计数快照（与性能面板并发读取互不干扰）
    private static native void nativeHudFpsSnapshot(long[] out);
    // R1274: 画面缩放（0.5–3.0）
    private static native float nativeSetZoom(float z);

    // R1275: 游戏库（与桌面同一份 library.json）
    private static native boolean nativeLibLoad(String path);
    private static native boolean nativeLibSave(String path);
    private static native int nativeLibCount();
    private static native String[] nativeLibEntry(int idx);
    private static native int nativeLibTouch(String path);
    private static native int nativeLibToggleFav(String path);   // R1847: 收藏切换
    private static native boolean nativeLibRemove(String path);  // R1847: 真实移出游戏库

    // R1261: 倒带（环形快照）
    private static native void nativeRewindConfig(boolean on, int snaps, int maxBytes, int stride);
    private static native boolean nativeRewindPop();
    private static native int nativeRewindCount();
    private static native int nativeCheatCount();
    private static native String nativeCheatName(int idx);
    private static native String nativeCheatDesc(int idx);
    private static native boolean nativeCheatEnabled(int idx);
    private static native void nativeSetCheat(int idx, boolean on);

    private static native int nativeSaveSize();
    private static native int nativeSaveState(byte[] buf);
    private static native boolean nativeLoadState(byte[] buf);
    private static native boolean nativeGrabThumb(short[] dst, int tw, int th);

    private static native int nativeSampleRate();
    private static native int nativePopAudio(short[] buf);
    private static native boolean nativeAudioStart(float vol, boolean muted);
    private static native void nativeAudioStop();
    private static native void nativeAudioSetGain(float vol, boolean muted);
    private static native boolean nativeAudioActive();
    private static native void nativeAudioInfo(int[] out);
    private static native void nativeSetLayout(int mode);
    private static native void nativeSetScreenCustom(int idx, boolean enabled, float cx, float cy, float scale);
    private static native void nativeSetSwapScreens(boolean swap);
    private static native void nativeGetScreenRects(int[] out10);
    private static native void nativeSetShader(int mode);   // R1805: OpenGL ES GPU 着色器模式
    private static native boolean nativeGpuActive();        // R1805: 当前是否启用 OpenGL ES GPU 呈现
    private static native void nativeSetPadScale(float k);   // R1326: 按键大小档位
    private static native void nativeSetStateDir(String dir);   // R1328d: 存档临时目录
    private static native int nativeScreenCount();
    private static native void nativeSetTouch(int x, int y, boolean down);
    private static native void nativeSetTouchCalib(int ofsX, int ofsY, float scX, float scY);

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        prefs = getSharedPreferences("y", MODE_PRIVATE);
        // R1328d: 把应用私有目录告诉 native —— 存档临时文件写这里
        //   （Android 上 cwd=/ 只读、/data/local/tmp 对普通应用不可写）
        try { nativeSetStateDir(getFilesDir().getAbsolutePath()); } catch (Throwable ignored) { }
        installCrashHandler();   // R1270: 崩溃写文件（不指望崩溃时 UI）
        showDisclaimerOnce();   // R1279: 首次必须先看内测说明
        runSelfCheckOnce();      // R1271: 首次启动自检（装完就知道能不能跑）
        applyQuickBarVisible(prefs.getBoolean("ui.quickbar", true));   // R1273: 恢复快捷条
        lastRom = prefs.getString("lastRom", null);
        layoutMode = prefs.getInt("layout", 0);
        highRefreshDevice = detectHighRefreshDevice();
        try {
            nativeSetShader(prefs.getInt("gpu.shader", 0));
            nativeSetDisplayOptions(prefs.getInt("gpu.aspect", 0),
                    prefs.getBoolean("gpu.integer", false),
                    prefs.getInt("gpu.gbPal", 0));
            nativeSetLcdColor(prefs.getBoolean("gpu.lcdColor", false));
            nativeSetPsxScale(clampPsxScale(prefs.getInt("gpu.psxScale", 1)));
            nativeSetVbPalette(clampVbPalette(prefs.getInt("gpu.vbPal", 0)));
            nativeSetFrameSkip(prefs.getInt("emu.frameSkip", 0));
            nativeSetSmooth120(effectiveSmooth120());
            nativeSetNds3DScale(NdsToolsHelper.clampHdScale(prefs.getInt("nds.3dScale", 1)));
        } catch (Throwable ignored) { }
        requestHighRefreshRate(null);
        FrameLayout root = new FrameLayout(this);

        surfaceView = new SurfaceView(this);
        surfaceView.getHolder().addCallback(this);
        root.addView(surfaceView, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        pad = new PadView(this, new PadView.Host() {
            @Override public SharedPreferences prefs() { return prefs; }
            @Override public String t(String cn) { return YActivity.this.t(cn); }
            @Override public void toast(String m) { YActivity.this.toast(m); }
            @Override public int hwMask() { return hwMask; }
            @Override public void syncKeys() { YActivity.this.syncKeys(); }
            @Override public void vibrateKey() { YActivity.this.vibrateKey(); }
            @Override public void onCalibDone() { YActivity.this.onCalibDone(); }
            @Override public void onLayoutEditStateChanged(boolean editing) {
                YActivity.this.onLayoutEditStateChanged(editing);
            }
            @Override public void nativeSetZoom(float z) { YActivity.nativeSetZoom(z); }
            @Override public void nativeSetPadScale(float s) { YActivity.nativeSetPadScale(s); }
            @Override public void nativeSetTouchCalib(int ox, int oy, float sx, float sy) { YActivity.nativeSetTouchCalib(ox, oy, sx, sy); }
            @Override public void nativeSetTouch(int x, int y, boolean down) { YActivity.nativeSetTouch(x, y, down); }
            @Override public void nativeSetScreenCustom(int idx, boolean en, float cx, float cy, float sc) { YActivity.nativeSetScreenCustom(idx, en, cx, cy, sc); }
            @Override public void nativeGetScreenRects(int[] out) { YActivity.nativeGetScreenRects(out); }
            @Override public String nativeCoreName() { return YActivity.nativeCoreName(); }
            @Override public void nativeSetTurbo(int m, int p) { YActivity.nativeSetTurbo(m, p); }
            @Override public void nativeSetTurboEx(int m, int toggleMask, int hz) {
                YActivity.nativeSetTurboEx(m, toggleMask, hz);
            }
            @Override public void onTriggerExtraHotkey(int action) {
                YActivity.this.handleExtraHotkey(action);
            }
        });
        pad.attachAdvancedControls(advControls());
        root.addView(pad, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        // R1228: 抽屉**先建**，后面的按钮要往它里面放（设置页整合）
        drawer = buildDrawer();
        // R1320: **不要**单独把 drawer 设 GONE —— 它是 drawerScroll 的子 view，
        //   设了之后 toggleDrawer 只切父容器 ⇒ 内容永远不显示（真机抽屉打不开）。
        //   可见性统一由 drawerScroll 控制。
        // R1228b / R1807: 现代磨砂圆角抽屉（268dp 宽、封顶 72% 屏高，安全避开顶栏胶囊）
        drawerScroll = new android.widget.ScrollView(this);
        drawerScroll.addView(drawer);
        drawerScroll.setVisibility(View.GONE);
        final android.util.DisplayMetrics dmInit = getResources().getDisplayMetrics();
        final int dh = (int) (dmInit.heightPixels * 0.72f);
        FrameLayout.LayoutParams dbp = new FrameLayout.LayoutParams(
                computeDrawerWidth(dmInit),
                dh, Gravity.LEFT | Gravity.TOP);
        dbp.leftMargin = UiStyle.dp(dmInit, 12f);
        dbp.topMargin = UiStyle.dp(dmInit, 54f);
        root.addView(drawerScroll, dbp);
        applyOrientation(prefs.getInt("emu.orient", 0));   // R1220: 启动时恢复方向
        applyTheme();   // R1224: 主题（跟随系统需在 onConfig 再求值）
        refreshLabels();   // R1225: 应用语言
        maybeShowOnboard();   // R1227: 首启动引导（只显示一次）

        status = new TextView(this);
        status.setTextColor(Color.WHITE);
        status.setTextSize(12f);
        status.setText("");
        FrameLayout.LayoutParams slp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER_HORIZONTAL | Gravity.TOP);
        slp.topMargin = UiStyle.dp(dmInit, 10f);   // R1807: 顶部居中胶囊，彻底告别与 ☰ 重叠
        root.addView(status, slp);

        // R1225: 语言按钮（中文 / English）
        langBtn = new Button(this);
        langBtn.setText(t("语言"));
        langBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { cycleLang(); }
        });
        FrameLayout.LayoutParams lgLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        lgLp.rightMargin = 16;
        lgLp.topMargin = 680;

        // R1224: 主题按钮（点击循环 自动/浅/深）
        themeBtn = new Button(this);
        themeBtn.setText(themeLabel());
        themeBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { cycleTheme(); }
        });
        FrameLayout.LayoutParams thLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        thLp.rightMargin = 16;
        thLp.topMargin = 620;

        // R1222: 触摸校准按钮（点=两点校准，长按=恢复默认）
        calBtn = new Button(this);
        calBtn.setText(t("校准"));
        calBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { pad.startCalib(); }
        });
        calBtn.setOnLongClickListener(new View.OnLongClickListener() {
            @Override public boolean onLongClick(View v) {
                pad.resetCalib();
                return true;
            }
        });
        FrameLayout.LayoutParams calLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        calLp.rightMargin = 16;
        calLp.topMargin = 560;

        // R1221: 游戏库按钮
        libBtn = new Button(this);
        libBtn.setText(t("游戏库"));
        libBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { showLibrary(); }
        });
        FrameLayout.LayoutParams libLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        libLp.rightMargin = 16;
        libLp.topMargin = 500;

        // R1220: 横竖屏按钮
        rotateBtn = new Button(this);
        rotateBtn.setText(prefs.getInt("emu.orient", 0) == 1 ? t("竖屏") : t("横屏"));
        rotateBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { toggleOrientation(); }
        });
        FrameLayout.LayoutParams rotLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        rotLp.rightMargin = 16;
        rotLp.topMargin = 440;

        // R1219: 截图 / 录屏按钮
        shotBtn = new Button(this);
        shotBtn.setText(t("截图"));
        shotBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { takeScreenshot(); }
        });
        shotBtn.setOnLongClickListener(new View.OnLongClickListener() {
            @Override public boolean onLongClick(View v) {
                toggleRecording();
                shotBtn.setText(isRecordingNow() ? t("● 录制中") : t("截图"));
                return true;
            }
        });
        FrameLayout.LayoutParams shotLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        shotLp.rightMargin = 16;
        shotLp.topMargin = 380;

        // R1218: 倍速按钮（点=循环，长按=临时 4× 快进）
        speedBtn = new Button(this);
        speedBtn.setText(speedLabel(speedMilli));
        speedBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                if (!skipSpeedClick) cycleSpeed();
                skipSpeedClick = false;
            }
        });
        speedBtn.setOnTouchListener(new View.OnTouchListener() {
            @Override public boolean onTouch(View v, android.view.MotionEvent e) {
                switch (e.getActionMasked()) {
                    case android.view.MotionEvent.ACTION_DOWN:
                        skipSpeedClick = false;
                        v.postDelayed(fastStart, 500);
                        break;
                    case android.view.MotionEvent.ACTION_UP:
                    case android.view.MotionEvent.ACTION_CANCEL:
                        v.removeCallbacks(fastStart);
                        if (fastHolding) {
                            fastHolding = false;
                            nativeSetFastHold(false);
                            speedBtn.setText(speedLabel(speedMilli));
                            scheduleRefreshRateSync();
                        }
                        if (e.getActionMasked() == android.view.MotionEvent.ACTION_CANCEL) skipSpeedClick = false;
                        break;
                    default:
                        break;
                }
                return false;   // 让点击继续传给 OnClickListener
            }
        });
        FrameLayout.LayoutParams spdLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        spdLp.rightMargin = 16;
        spdLp.topMargin = 320;

        // R1217: 金手指按钮
        cheatBtn = new Button(this);
        cheatBtn.setText(t("金手指"));
        cheatBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { showCheats(); }
        });
        FrameLayout.LayoutParams cheatLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        cheatLp.rightMargin = 16;
        cheatLp.topMargin = 260;

        // R1216 / R1807: 顶栏右上胶囊按钮组（存档 + 换游戏水平排布，彻底避开 R 肩键）
        saveBtn = new Button(this);
        saveBtn.setText(t("存档"));
        saveBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { showSlots(); }
        });
        FrameLayout.LayoutParams saveLp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        saveLp.rightMargin = UiStyle.dp(dmInit, 12f);
        saveLp.topMargin = UiStyle.dp(dmInit, 10f);   // R1228/R1807: 主界面胶囊 HUD
        root.addView(saveBtn, saveLp);

        changeBtn = new Button(this);
        changeBtn.setText(t("换游戏"));
        changeBtn.setVisibility(View.GONE);
        changeBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                confirmReturnToHomeHub();
            }
        });
        FrameLayout.LayoutParams blp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        blp.rightMargin = UiStyle.dp(dmInit, 86f);
        blp.topMargin = UiStyle.dp(dmInit, 10f);      // R1807: 与存档水平并列，零遮挡
        root.addView(changeBtn, blp);

        padBtn = new Button(this);
        padBtn.setText(t(padSizeLabel()));
        padBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                int k = (pad.sizeLevel() + 1) % 3;      // R1231b
                pad.setSizeScale(SIZE_STEPS[k]);
                pad.invalidate();
                padBtn.setText(t(padSizeLabel()));
                pad.invalidate();
            }
        });
        FrameLayout.LayoutParams pbp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.RIGHT | Gravity.TOP);
        pbp.rightMargin = 16;
        pbp.topMargin = 120;

        screenBtn = new Button(this);
        screenBtn.setText(t("屏·上下"));
        screenBtn.setVisibility(View.GONE);
        screenBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                layoutMode = (layoutMode + 1) % 3;
                nativeSetLayout(layoutMode);
                screenBtn.setText(layoutMode == 0 ? "屏·上下" : (layoutMode == 1 ? "屏·仅上" : "屏·仅下"));
                prefs.edit().putInt("layout", layoutMode).apply();
            }
        });
        FrameLayout.LayoutParams sbp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.CENTER_VERTICAL | Gravity.RIGHT);
        sbp.rightMargin = 8;

        padBtn.setText(t(padSizeLabel()));
        menuBtn = new Button(this);
        menuBtn.setText("☰");
        menuBtn.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                toggleDrawer();
            }
        });
        FrameLayout.LayoutParams mbp = new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
                Gravity.LEFT | Gravity.TOP);
        mbp.leftMargin = UiStyle.dp(dmInit, 12f);
        mbp.topMargin = UiStyle.dp(dmInit, 10f);
        root.addView(menuBtn, mbp);

        // R1810: 左侧低调箭头「>」+ 展开式半透明毛玻璃悬浮快捷工具条（呼应用户参考图）+ 右上角实时 FPS 浮字
        setupFloatQuickBar(root, dmInit);
        setupFpsOverlay(root, dmInit);
        // R1820: 蓝牙/USB 手柄热插拔管理器 + 微机核折叠小键盘（默认隐身零重叠）
        gamepadMgr = new GamepadManager(this, new GamepadManager.Host() {
            @Override public void onGamepadStatusToast(String msg) { toast(msg); }
            @Override public void onApplyBrandPreset(int presetIdx) { applyPadPreset(presetIdx); }
            @Override public void onDeadzoneChanged(int pct) {
                prefs.edit().putInt("pad.deadzone", pct).apply();
                toast(t("外接手柄死区已设为 ") + pct + "%");
            }
        });
        miniKbd = new MiniKeyboardOverlay(this, root, dmInit, new MiniKeyboardOverlay.KeySink() {
            @Override public void onAsciiKey(int code, boolean down) {
                try { nativeSendKeyChar(code, down); } catch (Throwable ignored) { }
            }
        });
        swapScreensOn = prefs.getBoolean("layout.swap", false);
        try { nativeSetSwapScreens(swapScreensOn); } catch (Throwable ignored) { }

        refillDrawer();   // R1229: 控件齐全后再填充分组抽屉
        loadBinds();   // R1230: 载入键位映射
        applyTheme();   // R1807: 全部 HUD/抽屉控件就绪后统一刷现代胶囊与主题配色
        homeLauncher = createHomeLauncher();
        homeLauncher.setVisibility(View.GONE);
        root.addView(homeLauncher, new FrameLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        setContentView(root);
        applyCalib();
        if (pad != null) pad.syncScreenLayoutToNative();
        openFromIntent(getIntent());
        if (!loaded) enterHomeLauncher(false);
        if (prefs.getBoolean("ui.startupIntro", true)) {
            startupIntroView = new StartupIntroView(this, new Runnable() {
                @Override public void run() {
                    startupIntroView = null;
                }
            });
            root.addView(startupIntroView, new FrameLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            startupIntroView.start();
        }
    }

    // ★ 支持"用其他应用打开"（ACTION_VIEW / content:// 与 file:// Intent）
    private void openFromIntent(android.content.Intent it) {
        if (it == null) return;
        Uri d = it.getData();
        if (d == null) return;
        final String scheme = d.getScheme();
        if ("content".equalsIgnoreCase(scheme)) {
            fromIntent = true;
            importAndStartUri(d, null, -1L);
            return;
        }
        if (scheme != null && !"file".equalsIgnoreCase(scheme)) {
            return;
        }
        String p = d.getPath();
        if (p == null || p.isEmpty()) return;
        java.io.File f = new java.io.File(p);
        if (!f.exists()) {
            alert(t("打不开"), t("文件不存在：") + p);
            return;
        }
        fromIntent = true;
        startRom(p, f.getName());
    }

    @Override
    protected void onNewIntent(android.content.Intent it) {
        super.onNewIntent(it);
        setIntent(it);
        openFromIntent(it);
    }

    // ===== R1229 / R1835: 分组抽屉菜单（已抽离至 DrawerBuilder.java）=====
    private DrawerBuilder drawerBuilder() {
        if (drawerBuilder == null) {
            drawerBuilder = new DrawerBuilder(new DrawerBuilder.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public void setStatus(String s) { if (status != null) status.setText(s); }
                @Override public android.widget.ScrollView drawerScroll() { return drawerScroll; }
                @Override public void onDrawerTitleCreated(TextView title) { drawerTitle = title; }
                @Override public void onDrawerRecBtnCreated(Button recBtn) { drawerRecBtn = recBtn; }
                @Override public void onCloseDrawer() { drawerOpen = true; toggleDrawer(); }
                @Override public void onToggleDrawer() { toggleDrawer(); }
                @Override public Button screenBtn() { return screenBtn; }
                @Override public Button padBtn() { return padBtn; }
                @Override public Button libBtn() { return libBtn; }
                @Override public Button changeBtn() { return changeBtn; }
                @Override public Button calBtn() { return calBtn; }
                @Override public Button themeBtn() { return themeBtn; }
                @Override public Button langBtn() { return langBtn; }
                @Override public PadView padView() { return pad; }
                @Override public GamepadManager gamepadMgr() { return gamepadMgr; }
                @Override public MiniKeyboardOverlay miniKbd() { return miniKbd; }
                @Override public String currentCoreName() {
                    try { return YActivity.nativeCoreName(); } catch (Throwable ignored) { return ""; }
                }
                @Override public boolean isRecordingNow() { return YActivity.this.isRecordingNow(); }
                @Override public boolean isPaused() { return paused; }
                @Override public void setPaused(boolean p) { paused = p; nativeSetPaused(p); }
                @Override public boolean isAudioMuted() { return prefs.getBoolean("audio.muted", false); }
                @Override public void setAudioMuted(boolean muted) { audio().setAudioMuted(muted); }
                @Override public boolean isFpsShown() { return fpsShow; }
                @Override public void toggleFpsOverlay() { YActivity.this.toggleFpsOverlay(); }
                @Override public boolean isSmooth120Enabled() { return effectiveSmooth120(); }
                @Override public void setSmooth120Enabled(boolean on) {
                    prefs.edit().putBoolean("emu.smooth120", on).apply();
                    try { nativeSetSmooth120(on); } catch (Throwable ignored) { }
                    scheduleRefreshRateSync();
                    if (fpsShow) resetFpsHudAnchor(false);
                }
                @Override public boolean isIntegerScaleEnabled() { return perGame().effectiveIntegerScale(); }
                @Override public void setIntegerScaleEnabled(boolean on) {
                    if (!perGame().interceptIntegerScale(on)) {
                        prefs.edit().putBoolean("gpu.integer", on).apply();
                        applyEffectiveGameSettings();
                    }
                }
                @Override public boolean isSwapScreensEnabled() { return swapScreensOn; }
                @Override public boolean isQuickBarVisible() { return prefs.getBoolean("ui.quickbar", true); }
                @Override public int getLayoutMode() { return layoutMode; }
                @Override public void setLayoutMode(int mode) { layoutMode = mode; nativeSetLayout(mode); }
                @Override public int effectiveShader() { return perGame().effectiveShader(); }
                @Override public int effectiveAspectMode() { return perGame().effectiveAspectMode(); }
                @Override public int effectiveNds3dScale() { return perGame().effectiveNds3dScale(); }
                @Override public int effectiveStickMode() { return perGame().effectiveStickMode(); }
                @Override public int effectiveTurboMode() { return perGame().effectiveTurboMode(); }
                @Override public boolean isPerGameActive() { return perGame().isActive(); }
                @Override public void onSelectShader(int mode) { YActivity.this.onSelectShader(mode); }
                @Override public void onSelectAspectMode(int mode) {
                    if (!perGame().interceptAspectMode(mode)) {
                        prefs.edit().putInt("gpu.aspect", mode).apply();
                        applyEffectiveGameSettings();
                    }
                }
                @Override public void onSelectNds3dScale(int scale) {
                    YActivity.this.onSelectNds3dScale(scale);
                }
                @Override public void onSelectLayoutMode(int mode) { YActivity.this.onSelectLayoutMode(mode); }
                @Override public void onSelectStickMode(int mode) { YActivity.this.onSelectStickMode(mode); }
                @Override public void onSelectTurboMode(int mode) { YActivity.this.onSelectTurboMode(mode); }
                @Override public int currentPalette() { return themeHelper().currentPaletteIdx(); }
                @Override public void onSelectPalette(int idx) { themeHelper().triggerSelectPalette(idx); }
                @Override public void onSelectFineSpeed(int milli) { setSpeed(milli); }
                @Override public void showPerGameConfig() { perGame().showDialog(); }
                @Override public void showNdsTools() { ndsTools().showDialog(); }
                @Override public void showDisplayOptions() { displayOpts().showDialog(); }
                @Override public void showAdvancedControls() { advControls().showDialog(); }
                @Override public void showMemSearch() { memSearch().showDialog(); }
                @Override public void showCheatDb() { cheatDb().showDialog(); }
                @Override public void showBiosManager() { biosMgr().showDialog(); }
                @Override public int discCount() { return loaded ? nativeGetDiscCount() : 0; }
                @Override public int discIndex() { return loaded ? nativeGetDiscIndex() : 0; }
                @Override public void showDiscSwapDialog() { YActivity.this.showDiscSwapDialog(); }
                @Override public void nativeSetShader(int mode) { YActivity.nativeSetShader(mode); }
                @Override public void nativeSetZoom(float z) { YActivity.nativeSetZoom(z); }
                @Override public void enterLayoutEditMode() { YActivity.this.enterLayoutEditMode(); }
                @Override public void toggleSwapScreens() { YActivity.this.toggleSwapScreens(); }
                @Override public void applyOrientation(int mode) { YActivity.this.applyOrientation(mode); }
                @Override public void showSlots() { YActivity.this.showSlots(); }
                @Override public void showRewindDialog() { YActivity.this.showRewindDialog(); }
                @Override public void showCheats() { YActivity.this.showCheats(); }
                @Override public int currentSpeedMilli() { return speedMilli; }
                @Override public void showSpeedPicker() { displayOpts().showSpeedPicker(); }
                @Override public void takeShot() { YActivity.this.takeShot(); }
                @Override public void toggleRecording() { YActivity.this.toggleRecording(); }
                @Override public int recQuality() { return recorder().getRecQuality(); }
                @Override public void setRecQuality(int idx) { recorder().setRecQuality(idx); }
                @Override public void cycleRecQuality() { YActivity.this.cycleRecQuality(); }
                @Override public void showRecordings() { YActivity.this.showRecordings(); }
                @Override public void showCheatTextDialog() { YActivity.this.showCheatTextDialog(); }
                @Override public void toggleQuickBar() { YActivity.this.toggleQuickBar(); }
                @Override public void vibrateKey() { YActivity.this.vibrateKey(); }
                @Override public void showAbout() { YActivity.this.showAbout(); }
                @Override public void exportAllSaves() { YActivity.this.exportAllSaves(); }
                @Override public void showBackupRestore() { backup().showMenuDialog(); }
                @Override public void returnToHomeHub() { confirmReturnToHomeHub(); }
                @Override public void captureCurrentAsCover() { captureLiveCover(true); }
                @Override public String lastAutoSaveTime() { return scr().lastAutoSaveTimeText(); }
                @Override public void onAutoSaveConfigChanged() { scheduleAutoSaveTimer(); }
                @Override public void showPerfPanel() { YActivity.this.showPerfPanel(); }
                @Override public void exportLogs() { YActivity.this.exportLogs(); }
                @Override public void cyclePadPreset() { YActivity.this.cyclePadPreset(); }
                @Override public void cyclePalette() { YActivity.this.cyclePalette(); }
                @Override public void resetAllSettings() { YActivity.this.resetAllSettings(); }
                @Override public void refillDrawer() { YActivity.this.refillDrawer(); }
            });
        }
        return drawerBuilder;
    }

    // 抽屉：所有可调项集中在这儿，随时收起
    private android.widget.LinearLayout buildDrawer() {
        final android.widget.LinearLayout box = new android.widget.LinearLayout(this);
        box.setOrientation(android.widget.LinearLayout.VERTICAL);
        box.setBackgroundColor(0xE6101418);
        box.setPadding(16, 16, 16, 16);
        fillDrawer(box);   // R1229: 内容统一由 fillDrawer 排布
        return box;
    }

    void fillDrawer(android.widget.LinearLayout box) {
        drawerBuilder().fill(box);
    }

    private void refillDrawer() {
        if (drawer != null) fillDrawer(drawer);
    }

    private void applyCalib() {
        // R1222: 偏移与缩放统一交给 PadView 的校准，这里只负责触发
        if (pad != null) pad.loadCalib();
        status.setText(t("触摸校准：已应用"));
    }

    private int computeDrawerWidth(android.util.DisplayMetrics dm) {
        if (dm == null) return 640;
        final boolean landscape = dm.widthPixels > dm.heightPixels;
        final int cap = UiStyle.dp(dm, landscape ? 396f : 336f);
        final int ratio = (int) (dm.widthPixels * (landscape ? 0.56f : 0.88f));
        return Math.max(UiStyle.dp(dm, 268f), Math.min(cap, ratio));
    }

    private void updateDrawerBounds() {
        if (drawerScroll == null) return;
        final android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        final int dh = (int) (dm.heightPixels * 0.72f);
        final int dw = computeDrawerWidth(dm);
        FrameLayout.LayoutParams lp = (FrameLayout.LayoutParams) drawerScroll.getLayoutParams();
        if (lp != null && (lp.width != dw || lp.height != dh)) {
            lp.width = dw;
            lp.height = dh;
            drawerScroll.setLayoutParams(lp);
        }
    }

    private void toggleDrawer() {
        drawerOpen = !drawerOpen;
        if (drawerOpen) {
            updateDrawerBounds();
            refillDrawer();
        }
        drawerScroll.setVisibility(drawerOpen ? View.VISIBLE : View.GONE);
    }

    private boolean paused = false;

    // 截图：把当前 Surface 内容存到 /sdcard/Pictures/Y/
    private void takeShot() {
        try {
            final int cnt = Math.max(1, nativeScreenCount());
            final int wh = nativeScreenSize(0);
            int sw = (wh >> 16) & 0xFFFF;
            int sh = wh & 0xFFFF;
            if (cnt > 1) {
                final int wh1 = nativeScreenSize(1);
                final int sw1 = (wh1 >> 16) & 0xFFFF;
                final int sh1 = wh1 & 0xFFFF;
                if (sw1 > sw) sw = sw1;
                if (sh1 > sh) sh = sh1;
            }
            if (sw <= 0 || sh <= 0) { status.setText(t("截图失败：") + "尺寸为 0"); return; }

            final int outW = sw;
            final int outH = (cnt > 1) ? sh * 2 : sh;
            final int[] argb = new int[outW * outH];
            final short[] px = new short[sw * sh];
            for (int i = 0; i < Math.min(cnt, 2); i++) {
                if (!nativeGrabPixels(i, px, sw, sh)) continue;
                CaptureUiHelper.decodeRgb565Into(px, argb, (i == 0) ? 0 : sw * sh);
            }
            java.io.File dir = getExternalFilesDir(android.os.Environment.DIRECTORY_PICTURES);
            if (dir == null) dir = getFilesDir();
            java.io.File f = CaptureUiHelper.saveArgbPng(dir, outW, outH, argb);
            status.setText(t("已截图：") + f.getName() + " (" + outW + "x" + outH + ")");
        } catch (Throwable e) {
            status.setText(t("截图失败：") + e);
        }
    }

    // ---------------- 键盘 / 手柄 ----------------
    // ===== R1231: 设置项总表 =====
    // 一行一条：键名 + 说明。它是**文档**，也是**重置清单**，也是闸门的**基准**。
    private static final String[][] PREF_TABLE = {
        { "ui.theme", "主题模式 0/1/2" },
        { "ui.palette", "配色 0=中性/1=暖/2=冷" },
        { "ui.lang", "语言 0=中 1=英" },
        { "emu.orient", "横竖屏 0=横 1=竖" },
        { "emu.speed", "倍速千分比 0=无上限 或 250..8000" },
        { "layout", "画面布局 0=上下 1=仅上 2=仅下" },
        { "layout.screens", "R1810 自定义屏幕中心与倍率（横竖屏独立）" },
        { "layout.padExt", "R1810 扩展按键位置与独立倍率（横竖屏独立）" },
        { "layout.swap", "R1810 双屏交换上下屏开关" },
        { "ui.fps", "R1810 右上角实时 FPS 浮字开关" },
        { "gpu.shader", "GPU 着色器 0=锐利像素 1=锐化双线性 2=平铺扫描线 3=掌机LCD 4=鲜艳 5=软件回退" },
        { "lastRom", "上次装载的 ROM 路径" },
        { "rom.treeUri", "R1813 SAF 零权限授权的 ROM 文件夹 URI" },
        { "pad.size", "按键大小（连续值，唯一真源）" },
        { "pad.alpha", "按键透明度（连续值，唯一真源）" },
        { "pad.custom", "是否用过自定义布局" },
        { "pad.nx<i> / pad.ny<i>", "五个可拖实体的归一化坐标" },
        { "cal.sx / cal.sy", "触摸校准缩放" },
        { "cal.ox / cal.oy", "触摸校准偏移" },
        { "cal.step", "微调方向 ±1" },
        { "audio.vol", "音量 0..1" },
        { "audio.muted", "静音" },
        { "cheat.on", "已启用的金手指名字集合" },
        { "lib.entries", "游戏库条目" },
        { "lib.onlyCur", "游戏库只看当前核" },
        { "slots.onlyUsed", "存档槽仅看已存槽位开关" },
        { "onboard.done", "首启动引导已完成" },
        { "rec.quality", "录屏质量档 0/1/2" },
        { "pad.preset", "手柄映射预设 0/1" },
        { "bind.<i>", "12 个动作的键位" },
        { "rewind.on", "倒带开关 0=关 1=开" },
        { "rewind.snaps", "倒带最多保存份数" },
        { "rewind.bytes", "倒带总字节上限" },
        { "rewind.stride", "倒带采样间隔（帧）" },
        { "cheat.last", "上次输入的金手指码文本" },
        { "selfcheck.done", "安装包自检已跑过（只跑一次）" },
        { "ui.quickbar", "快捷条是否显示 0=收起 1=显示" },
        { "ui.floatBarY", "R1876 悬浮快捷栏停靠纵坐标（px，-1=默认）" },
        { "crash.notifiedLen", "已提示过的崩溃日志长度（R1319b：同一次崩溃只弹一次）" },
        { "pad.vibrate", "按键震动开关（默认关）" },
        { "pad.swipeDir", "单指滑动=方向（默认关，开启后触摸屏不可用）" },
        { "pad.adaptCore", "R1819 分机种虚拟手柄自动适配（默认开，NDS 位置不变）" },
        { "pad.stickMode", "R1819 左侧操控模式 0=自动 1=始终十字键 2=始终摇杆" },
        { "pad.turboMode", "R1819 帧同步连发模式 0=关 1=A 2=B 3=A+B 4=全动作" },
        { "pad.deadzone", "R1820 外接蓝牙/USB 手柄摇杆死区百分比 20..50（默认 35）" },
        { "save.autoPause", "R1838 切后台自动存专用自动存档槽（默认开）" },
        { "save.autoIntervalMin", "R1849 游戏内定时自动存档间隔（分钟：0=关 1/3/5/10，默认 3）" },
        { "save.autoResume", "R1849 启动游戏时自动读取该游戏自动存档（默认关）" },
        { "nds.rtcOffsetHrs", "R1839 NDS RTC 时钟偏移（小时，默认 0）" },
        { "nds.3dScale", "R1901 NDS 双屏 1–6× 输出，默认 1×，3D 最高 3×" },
        { "nds.hdAutoLoad", "R1911 NDS 开局自动加载外置高清图块开关（默认关）" },
        { "gpu.aspect", "R1840 屏幕宽高比 0=原比例 1=4:3 2=16:9 3=铺满" },
        { "gpu.integer", "R1840 整数像素缩放开关（默认关）" },
        { "gpu.gbPal", "R1840 GB 经典四色调色板 0=关 1..4=绿/灰/琥珀/冰蓝" },
        { "gpu.lcdColor", "GBA/GBC 硬件液晶校色开关（默认关）" },
        { "gpu.psxScale", "PS1 3D 渲染倍率 1=原生320x240 2=高清640x480（默认 1）" },
        { "gpu.vbPal", "Virtual Boy 立体配色 0=经典红黑 1=红青3D 2=护眼灰度（默认 0）" },
        { "emu.frameSkip", "R1840 跳帧节能档位 0=关 1=智能自动 2=跳1帧 3=跳2帧" },
        { "emu.smooth120", "R1857 1x原速120帧硬件PPU子帧插值开关（120Hz高刷屏默认开）" },
        { "ui.startupIntro", "R1857 启动开屏动画开关（加速版矢量开屏，默认开）" },
        { "lib.migrated", "旧 lib.entries 已迁移到 library.json" },
        { "disclaimer.done", "首次内测声明已确认" },
    };

    private static int clampPsxScale(int scale) {
        return scale >= 2 ? 2 : 1;
    }

    private static int clampVbPalette(int mode) {
        return (mode < 0 || mode > 2) ? 0 : mode;
    }

    private void resetAllSettings() {
        prefs.edit().clear().apply();
        // 立刻能生效的部分；其余（布局坐标、键位）下次启动读回默认
        try {
            nativeSetLcdColor(false);
            nativeSetPsxScale(1);
            nativeSetVbPalette(0);
        } catch (Throwable ignored) { }
        loadBinds();
        if (pad != null) {
            pad.loadPadLayout();
            pad.loadCalib();
            pad.refreshCoreProfile();
        }
        applyTheme();
        refreshLabels();
        refillDrawer();
        toast(t("已重置全部设置（布局与键位下次启动生效）"));
        Log.i("YCore", "设置：已全部重置");
    }

    // ===== R1227 / R1230 / R1241 / R1832: 键位映射、手柄预设与首启动引导（已抽离至 KeymapOnboardHelper.java）=====
    private AlertDialog dlgKeymap = null;
    private int hwMask = 0;
    private int onboardStep = 0;           // 0=选卡带 1=校准 2=试按
    private boolean awaitingFirstKey = false;   // R1227b: 第 2 步等按键

    private KeymapOnboardHelper keyOnboard() {
        if (keymapOnboard == null) {
            keymapOnboard = new KeymapOnboardHelper(new KeymapOnboardHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public boolean themeIsDark() { return YActivity.this.themeIsDark(); }
                @Override public int[] currentPalette() { return YActivity.this.currentPalette(); }
                @Override public int paletteIdx() { return YActivity.this.paletteIdx(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public void onRequestShowChooser() { showChooser(true); }
                @Override public void onRequestStartCalib() { if (pad != null) pad.startCalib(); }
                @Override public void onSetAwaitingFirstKey(boolean on) { awaitingFirstKey = on; }
                @Override public int getOnboardStep() { return onboardStep; }
                @Override public void setOnboardStep(int step) { onboardStep = step; }
                @Override public void onKeymapDialogUpdated(AlertDialog dlg) { dlgKeymap = dlg; }
            });
        }
        return keymapOnboard;
    }

    void applyPadPreset(int p) { keyOnboard().triggerApplyPadPreset(p); }
    void cyclePadPreset() { keyOnboard().triggerCyclePadPreset(); }
    void loadBinds() { keyOnboard().loadBinds(); }
    void saveBind(int i, int code) { keyOnboard().saveBind(i, code); }
    int keyToMask(int code) { return keyOnboard().lookupKeyMask(code); }
    String bindLabel(int i) { return keyOnboard().bindLabel(i); }
    void showKeymap() { keyOnboard().showKeymap(); }
    void maybeShowOnboard() { keyOnboard().triggerMaybeShowOnboard(); }
    void finishOnboard(boolean skipped) { keyOnboard().triggerFinishOnboard(skipped); }
    void showOnboardStep() { keyOnboard().triggerShowOnboardStep(); }
    void refreshOnboardText() { keyOnboard().refreshOnboardText(); }

    // 校准完成时由 PadView 回调，推进到第 2 步
    void onCalibDone() {
        if (prefs.getBoolean("onboard.done", false)) return;
        if (onboardStep == 1) {
            onboardStep = 2;
            showOnboardStep();
        }
    }

    // ===== R1225 / R1823: i18n（词表已抽离至 I18nCatalog.java，保持原样回退语义）=====
    private static String shaderLabel(int mode) { return I18nCatalog.shaderLabel(mode); }

    private int lang() { return prefs.getInt("ui.lang", 0); }

    // 查表；查不到或本来就是中文 → 原样返回
    private String t(String cn) {
        if (lang() == 0) return cn;
        return I18nCatalog.translate(1, cn);
    }

    // 需要占位的句子用这个重载（词表里写 %s / %d）
    private String t(String cn, Object... args) {
        final String f = t(cn);
        try {
            return String.format(java.util.Locale.US, f, args);
        } catch (Throwable e) {
            return f;
        }
    }

    // 语言切换后统一重刷按钮与标题（不重载 ROM）
    private void refreshLabels() {
        if (themeBtn != null) themeBtn.setText(themeLabel());
        if (calBtn != null) calBtn.setText(t("校准"));
        if (libBtn != null) libBtn.setText(t("游戏库"));
        if (shotBtn != null) shotBtn.setText(t("截图"));
        if (cheatBtn != null) cheatBtn.setText(t("金手指"));
        if (saveBtn != null) saveBtn.setText(t("存档"));
        if (changeBtn != null) changeBtn.setText(t("换游戏"));
        if (langBtn != null) langBtn.setText(t("语言"));
        if (padBtn != null) padBtn.setText(t(padSizeLabel()));
        if (screenBtn != null) screenBtn.setText(t("屏·上下"));
        if (rotateBtn != null) rotateBtn.setText(t(
                prefs.getInt("emu.orient", 0) == 1 ? "竖屏" : "横屏"));
        if (drawerTitle != null) drawerTitle.setText(t("控制中心"));
        Log.i("YCore", "语言 -> " + (lang() == 0 ? "中文" : "English") + "（不重载 ROM）");
    }

    private void cycleLang() {
        prefs.edit().putInt("ui.lang", lang() == 0 ? 1 : 0).apply();
        refreshLabels();
        refillDrawer();   // R1229: 抽屉行的文案是创建时固化的，必须重建
    }

    private String padSizeLabel() {
        final int k = (pad != null) ? pad.sizeLevel() : 1;   // R1231b
        return k == 0 ? "键·小" : (k == 1 ? "键·中" : "键·大");
    }

    // ===== R1224 / R1242 / R1835: 主题与配色（已抽离至 ThemePaletteHelper.java）=====
    private Button themeBtn = null;
    private Button langBtn = null;   // R1225: 语言
    private AlertDialog dlgRecs = null;   // R1236: 录屏文件浮层
    private android.widget.TextView drawerTitle = null;   // R1225: 抽屉标题
    private android.widget.ScrollView drawerScroll = null;   // R1228b: 抽屉滚动容器

    private ThemePaletteHelper themeHelper() {
        if (themeHelper == null) {
            themeHelper = new ThemePaletteHelper(new ThemePaletteHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public TextView statusView() { return status; }
                @Override public Button menuBtn() { return menuBtn; }
                @Override public Button saveBtn() { return saveBtn; }
                @Override public Button changeBtn() { return changeBtn; }
                @Override public Button themeBtn() { return themeBtn; }
                @Override public android.widget.ScrollView drawerScroll() { return drawerScroll; }
                @Override public android.widget.LinearLayout drawerBox() { return drawer; }
                @Override public TextView drawerTitle() { return drawerTitle; }
                @Override public PadView padView() { return pad; }
                @Override public void onRefillDrawer() { refillDrawer(); }
            });
        }
        return themeHelper;
    }

    int paletteIdx() { return themeHelper().currentPaletteIdx(); }
    int[] currentPalette() { return themeHelper().currentPalette(); }
    boolean themeIsDark() { return themeHelper().themeIsDark(); }
    ThemePaletteHelper.Colors themeColors() { return themeHelper().colors(); }
    String themeLabel() { return themeHelper().themeLabel(); }
    void cyclePalette() { themeHelper().triggerCyclePalette(); }
    void applyTheme() {
        themeHelper().triggerApplyTheme();
        if (homeLauncher != null && inHomeMode) homeLauncher.onOrientationOrThemeChanged();
    }
    void cycleTheme() {
        themeHelper().triggerCycleTheme();
        if (homeLauncher != null && inHomeMode) homeLauncher.onOrientationOrThemeChanged();
    }

    // ===== R1223: 手柄 =====
    // 实体键与虚拟键**必须合成**，否则一方会覆盖另一方
    private void syncKeys() {
        int m = hwMask | (pad != null ? pad.maskNow() : 0);
        nativeSetKeys(m);
        // R1227b: 引导第 2 步 —— 见到第一次真实按键就算完成
        if (awaitingFirstKey && m != 0) {
            awaitingFirstKey = false;
            finishOnboard(false);
            toast(t("引导完成，随时可以从「☰」重看设置"));
        }
    }

    // 摇杆死区与滞回：死区 0.40，回到 0.30 才松开，避免临界抖动
    private static final float STICK_ON = 0.40f;
    private static final float STICK_OFF = 0.30f;
    private boolean[] stickState = new boolean[4];   // 上 下 左 右

    private void applyStick(int idx, float v, boolean positive) {
        // idx: 0=上/1=下/2=左/3=右；v 已按方向归一（R1820 支持外接手柄死区设置，保留滞回）
        final float dzOn = (prefs != null) ? GamepadManager.deadzoneFromPercent(prefs.getInt("pad.deadzone", 35)) : STICK_ON;
        final float dzOff = Math.max(0.10f, dzOn - (STICK_ON - STICK_OFF));
        if (!stickState[idx]) {
            if (v > dzOn) stickState[idx] = true;
        } else {
            if (v < dzOff) stickState[idx] = false;
        }
    }

    @Override
    public boolean onGenericMotionEvent(android.view.MotionEvent e) {
        if ((e.getSource() & android.view.InputDevice.SOURCE_JOYSTICK) == 0
                && (e.getSource() & android.view.InputDevice.SOURCE_GAMEPAD) == 0) {
            return super.onGenericMotionEvent(e);
        }
        // 十字键（部分手柄走 HAT 轴）
        float hatX = e.getAxisValue(android.view.MotionEvent.AXIS_HAT_X);
        float hatY = e.getAxisValue(android.view.MotionEvent.AXIS_HAT_Y);
        // 左摇杆
        float lx = e.getAxisValue(android.view.MotionEvent.AXIS_X);
        float ly = e.getAxisValue(android.view.MotionEvent.AXIS_Y);
        // 右摇杆（映射到 X / Y 按钮）
        float rx = e.getAxisValue(android.view.MotionEvent.AXIS_Z);
        float ry = e.getAxisValue(android.view.MotionEvent.AXIS_RZ);
        // 扳机
        float lt = Math.max(e.getAxisValue(android.view.MotionEvent.AXIS_LTRIGGER),
                            e.getAxisValue(android.view.MotionEvent.AXIS_BRAKE));
        float rt = Math.max(e.getAxisValue(android.view.MotionEvent.AXIS_RTRIGGER),
                            e.getAxisValue(android.view.MotionEvent.AXIS_GAS));

        final boolean prevUp = stickState[0];
        final boolean prevDown = stickState[1];
        final boolean prevLeft = stickState[2];
        final boolean prevRight = stickState[3];

        applyStick(0, Math.max(-hatY, -ly), true);
        applyStick(1, Math.max(hatY, ly), true);
        applyStick(2, Math.max(-hatX, -lx), true);
        applyStick(3, Math.max(hatX, lx), true);

        // R1849: 在选游戏大厅内将外接手柄左摇杆 / HAT 轴边沿跳变直通给大厅卡片导航
        if (inHomeMode && homeLauncher != null) {
            if (!prevUp && stickState[0]) homeLauncher.onHubKeyDown(android.view.KeyEvent.KEYCODE_DPAD_UP);
            if (!prevDown && stickState[1]) homeLauncher.onHubKeyDown(android.view.KeyEvent.KEYCODE_DPAD_DOWN);
            if (!prevLeft && stickState[2]) homeLauncher.onHubKeyDown(android.view.KeyEvent.KEYCODE_DPAD_LEFT);
            if (!prevRight && stickState[3]) homeLauncher.onHubKeyDown(android.view.KeyEvent.KEYCODE_DPAD_RIGHT);
            return true;
        }

        int m = 0;
        if (stickState[0]) m |= K_UP;
        if (stickState[1]) m |= K_DOWN;
        if (stickState[2]) m |= K_LEFT;
        if (stickState[3]) m |= K_RIGHT;
        if (lt > 0.5f) m |= K_L;
        if (rt > 0.5f) m |= K_R;
        // 右摇杆当 X / Y 按钮（阈值同为死区）
        if (rx < -STICK_ON) m |= K_X;
        if (rx > STICK_ON) m |= K_Y;
        if (ry < -STICK_ON) m |= K_Y;
        if (ry > STICK_ON) m |= K_X;

        final int before = hwMask;
        hwMask = m;
        if (hwMask != before) syncKeys();
        return true;
    }

    @Override
    public boolean onKeyDown(int code, android.view.KeyEvent e) {
        // R1230: 等待重绑时，这个事件只用来写槽，不传给游戏
        final KeymapOnboardHelper kh = keyOnboard();
        if (kh.awaitingBind >= 0) {
            final int slot = kh.awaitingBind;
            kh.awaitingBind = -1;
            if (code == android.view.KeyEvent.KEYCODE_BACK) {
                toast(t("已取消重绑"));
                return true;
            }
            saveBind(slot, code);
            toast(t("已绑定：") + t(KeymapOnboardHelper.BIND_NAMES[slot]) + " = " + bindLabel(slot));
            return true;
        }
        if (code == android.view.KeyEvent.KEYCODE_BACK) {
            if (inHomeMode && homeLauncher != null) {
                if (homeLauncher.handleBackPressed()) return true;
                return super.onKeyDown(code, e);
            }
            toggleDrawer();
            return true;
        }
        if (inHomeMode && homeLauncher != null && homeLauncher.onHubKeyDown(code)) {
            return true;
        }
        int k = keyToMask(code);
        if (k != 0) {
            hwMask |= k;
            syncKeys();   // R1223: 与虚拟键合成
            return true;
        }
        return super.onKeyDown(code, e);
    }

    @Override
    public boolean onKeyUp(int code, android.view.KeyEvent e) {
        int k = keyToMask(code);
        if (k != 0) {
            hwMask &= ~k;
            syncKeys();   // R1223: 与虚拟键合成
            return true;
        }
        return super.onKeyUp(code, e);
    }

    // ===== R1221 / R1828: 游戏库（存储/迁移/扫描已抽离至 RomLibraryStore.java）=====
    private Button libBtn = null;
    private Button calBtn = null;   // R1222: 触摸校准

    private RomLibraryStore libStore() {
        if (romLibStore == null) {
            romLibStore = new RomLibraryStore(new RomLibraryStore.Host() {
                @Override public android.content.Context context() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public String[] exts() { return EXTS; }
                @Override public String nativeCoreName() { return YActivity.nativeCoreName(); }
                @Override public boolean nativeLibLoad(String path) { return YActivity.nativeLibLoad(path); }
                @Override public boolean nativeLibSave(String path) { return YActivity.nativeLibSave(path); }
                @Override public int nativeLibCount() { return YActivity.nativeLibCount(); }
                @Override public String[] nativeLibEntry(int idx) { return YActivity.nativeLibEntry(idx); }
                @Override public int nativeLibTouch(String path) { return YActivity.nativeLibTouch(path); }
                @Override public int nativeLibToggleFav(String path) { return YActivity.nativeLibToggleFav(path); }
                @Override public boolean nativeLibRemove(String path) { return YActivity.nativeLibRemove(path); }
            });
        }
        return romLibStore;
    }

    void libUpsert(String path, String display) { libStore().upsert(path, display); }

    private void showLibrary() {
        final ThemePaletteHelper.Colors th = themeColors();
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        dlgLib = LibrarySlotsUi.showLibrary(this, prefs, th.dark, th.bg, th.fg, th.accent,
                libStore().loadAll(), nativeCoreName(), RomLibraryStore.LIB_MAX, tr, new LibrarySlotsUi.LibraryActions() {
                    @Override public void onStartRom(String path, String display) {
                        dlgLib = null;
                        startRom(path, display);
                    }
                    @Override public void onRemove(String path, String display) {
                        libStore().remove(path);
                        toast(t("已从库中移除：") + display);
                        dlgLib = null;
                        showLibrary();
                    }
                    @Override public void onReopen() {
                        dlgLib = null;
                        showLibrary();
                    }
                    @Override public String formatTime(String ms) { return RomLibraryStore.formatTime(ms); }
                });
    }

    // ===== R1220: 横竖屏 =====
    private Button rotateBtn = null;
    private AlertDialog dlgLib = null;   // R1221: 游戏库浮层

    // 0=横 1=竖。用 setRequestedOrientation 而不是重建 Activity
    private void applyOrientation(int mode) {
        final int want = (mode == 1)
                ? android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                : android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE;
        setRequestedOrientation(want);
        prefs.edit().putInt("emu.orient", mode).apply();
        if (rotateBtn != null) rotateBtn.setText(mode == 1 ? "竖屏" : "横屏");
        Log.i("YCore", "方向 -> " + (mode == 1 ? "竖" : "横"));
    }

    private void toggleOrientation() {
        applyOrientation(prefs.getInt("emu.orient", 0) == 1 ? 0 : 1);
    }

    // 旋转后系统不会重建 Activity（configChanges 已声明），这里只重排按键并让画面重设
    @Override
    public void onConfigurationChanged(android.content.res.Configuration cfg) {
        super.onConfigurationChanged(cfg);
        if (pad != null) {
            pad.requestLayout();
            pad.syncScreenLayoutToNative();
            pad.invalidate();
        }
        applyTheme();   // R1224: 「跟随系统」必须在这里重新求值
        if (homeLauncher != null && inHomeMode) homeLauncher.onOrientationOrThemeChanged();
        Log.i("YCore", "配置变化：不重载 ROM");
    }

    // ===== R1237: 分享 / 播放（走自家 Provider；播放/分享逻辑已抽离至 SlotCheatRewindHelper.java）=====
    private Uri recUri(File f) {
        return Uri.parse("content://ou.zz.hsh.rec/" + Uri.encode(f.getName()));
    }

    // ===== R1273 / R1810 / R1876: 快捷键条 + 左侧边沿折叠悬浮快捷栏 2.0 + 实时 FPS 浮字 =====
    private PerfOverlayHelper.QuickBarRefs floatQuickRefs = null;
    private FrameLayout floatQuickWrap = null;
    private android.widget.HorizontalScrollView floatBarScroll = null;
    private TextView floatToggleBtn = null;
    private boolean floatBarOpen = false;
    private TextView fqSpeedTv = null, fqFpsTv = null, fqRewTv = null;
    private AlertDialog hubQuickDlg = null;
    private TextView fpsBadge = null;
    private android.os.Handler fpsHandler = null;
    private boolean fpsShow = false;
    private boolean highRefreshDevice = false;
    private boolean hudAnchored = false;
    private long hudPrevFrames = 0L;
    private long hudPrevPresentFrames = 0L;
    private long hudPrevUs = 0L;
    private long hudPrevGen = 0L;
    private boolean swapScreensOn = false;

    private boolean effectiveSmooth120() {
        return prefs != null && prefs.getBoolean("emu.smooth120", highRefreshDevice);
    }

    // R1854 / R1857: 重锚 HUD 单调窗口（同时锚定逻辑帧与真实呈递帧，消除残缺窗口假 FPS）
    private void resetFpsHudAnchor(boolean clearBadge) {
        hudAnchored = false;
        if (clearBadge && fpsBadge != null) {
            fpsBadge.setText("FPS: --");
        }
        try {
            final long[] snap = new long[5];
            nativeHudFpsSnapshot(snap);
            if (snap[3] != 0L) {
                hudPrevFrames = snap[0];
                hudPrevUs = snap[1];
                hudPrevGen = snap[2];
                hudPrevPresentFrames = snap[4];
                hudAnchored = true;
            }
        } catch (Throwable ignored) { }
        if (fpsHandler != null) {
            fpsHandler.removeCallbacks(fpsTick);
            if (fpsShow) fpsHandler.postDelayed(fpsTick, 1000);
        }
    }

    private final Runnable fpsTick = new Runnable() {
        @Override public void run() {
            if (!fpsShow || fpsBadge == null) return;
            try {
                // R1854 / R1857: 非破坏式单调快照，1x 硬件插帧下实测真实呈递帧率（snap[4]）
                final long[] snap = new long[5];
                nativeHudFpsSnapshot(snap);
                final long totalFrames = snap[0];
                final long nowUs = snap[1];
                final long gen = snap[2];
                final boolean active = (snap[3] != 0L);
                final long totalPresent = snap[4];
                if (!active) {
                    hudAnchored = false;
                    fpsBadge.setText("FPS: --");
                } else if (!hudAnchored || gen != hudPrevGen || totalFrames < hudPrevFrames
                        || totalPresent < hudPrevPresentFrames || nowUs <= hudPrevUs) {
                    hudPrevFrames = totalFrames;
                    hudPrevPresentFrames = totalPresent;
                    hudPrevUs = nowUs;
                    hudPrevGen = gen;
                    hudAnchored = true;
                } else {
                    final long dtUs = nowUs - hudPrevUs;
                    if (dtUs >= 250_000L) {
                        final double logicFps = (double) (totalFrames - hudPrevFrames) * 1_000_000.0 / (double) dtUs;
                        final double presentFps = (double) (totalPresent - hudPrevPresentFrames) * 1_000_000.0 / (double) dtUs;
                        hudPrevFrames = totalFrames;
                        hudPrevPresentFrames = totalPresent;
                        hudPrevUs = nowUs;
                        hudPrevGen = gen;
                        if (speedMilli == 1000 && !fastHolding && effectiveSmooth120() && presentFps > logicFps * 1.25) {
                            fpsBadge.setText(String.format(java.util.Locale.US, "FPS: %.1f (1×)", presentFps));
                        } else {
                            fpsBadge.setText(String.format(java.util.Locale.US, "FPS: %.1f", logicFps));
                        }
                    }
                }
            } catch (Throwable ignored) { }
            if (fpsHandler != null && fpsShow) fpsHandler.postDelayed(this, 1000);
        }
    };

    private void setupFpsOverlay(FrameLayout root, android.util.DisplayMetrics dm) {
        fpsShow = prefs.getBoolean("ui.fps", false);
        fpsBadge = PerfOverlayHelper.createFpsBadge(this, root, dm, fpsShow);
        fpsHandler = new android.os.Handler(android.os.Looper.getMainLooper());
        if (fpsShow) resetFpsHudAnchor(true);
    }

    private void toggleFpsOverlay() {
        fpsShow = !fpsShow;
        prefs.edit().putBoolean("ui.fps", fpsShow).apply();
        if (fpsBadge != null) fpsBadge.setVisibility(fpsShow ? View.VISIBLE : View.GONE);
        if (fpsShow) {
            resetFpsHudAnchor(true);
        } else {
            hudAnchored = false;
            if (fpsHandler != null) fpsHandler.removeCallbacks(fpsTick);
        }
        refreshFloatQuickLabels();
    }

    private void toggleSwapScreens() {
        swapScreensOn = !swapScreensOn;
        if (!perGame().interceptSwapScreens(swapScreensOn)) {
            prefs.edit().putBoolean("layout.swap", swapScreensOn).apply();
            try { nativeSetSwapScreens(swapScreensOn); } catch (Throwable ignored) { }
        }
        toast(t("已切换上下屏"));
        if (pad != null) pad.invalidate();
    }

    // ===== R1837: 逐游戏独立配置（Per-Game Overrides）委托与生效链路 =====
    private PerGameConfigStore perGame() {
        if (perGameStore == null) {
            perGameStore = new PerGameConfigStore(new PerGameConfigStore.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public java.io.File filesDir() { return getFilesDir(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String currentRomPath() { return lastRom != null ? lastRom : ""; }
                @Override public String currentRomDisplay() { return lastDisplay; }
                @Override public String currentCoreName() {
                    try { return nativeCoreName(); } catch (Throwable ignored) { return ""; }
                }
                @Override public String nativeGameConfigKey(String romPath) {
                    return YActivity.nativeGameConfigKey(romPath);
                }
                @Override public int globalShader() { return prefs.getInt("gpu.shader", 0); }
                @Override public int globalSpeedMilli() { return prefs.getInt("emu.speed", 1000); }
                @Override public int globalLayoutMode() { return prefs.getInt("layout", 0); }
                @Override public boolean globalSwapScreens() { return prefs.getBoolean("layout.swap", false); }
                @Override public int globalStickMode() { return prefs.getInt("pad.stickMode", 0); }
                @Override public int globalTurboMode() { return prefs.getInt("pad.turboMode", 0); }
                @Override public int globalAudioVolPct() {
                    return Math.round(prefs.getFloat("audio.vol", 0.8f) * 100f);
                }
                @Override public boolean globalAutoSaveOnPause() {
                    return prefs.getBoolean("save.autoPause", true);
                }
                @Override public int globalAspectMode() { return prefs.getInt("gpu.aspect", 0); }
                @Override public boolean globalIntegerScale() { return prefs.getBoolean("gpu.integer", false); }
                @Override public int globalGbPalette() { return prefs.getInt("gpu.gbPal", 0); }
                @Override public int globalFrameSkip() { return prefs.getInt("emu.frameSkip", 0); }
                @Override public int globalNds3dScale() {
                    return NdsToolsHelper.clampHdScale(prefs.getInt("nds.3dScale", 1));
                }
                @Override public void onEffectiveSettingsChanged() {
                    applyEffectiveGameSettings();
                }
            });
        }
        return perGameStore;
    }

    // ===== R1838: 整机一键备份/无损恢复（ZIP）委托 =====
    private BackupRestoreHelper backup() {
        if (backupHelper == null) {
            backupHelper = new BackupRestoreHelper(new BackupRestoreHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public java.io.File filesDir() { return getFilesDir(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String nativeCoreName() {
                    try { return YActivity.nativeCoreName(); } catch (Throwable ignored) { return ""; }
                }
                @Override public boolean nativeFlushBattery() {
                    try { return YActivity.nativeFlushBattery(); } catch (Throwable ignored) { return false; }
                }
                @Override public void onBackupRestored() {
                    if (lastRom != null && lastRom.length() > 0) {
                        String cn = "";
                        try { cn = nativeCoreName(); } catch (Throwable ignored) { }
                        perGame().loadForRom(lastRom, lastDisplay, cn);
                        applyEffectiveGameSettings();
                    }
                }
            });
        }
        return backupHelper;
    }

    // ===== R1839: NDS 旗舰专属工具（合盖 / 吹麦 / 双屏布局瞬切 / RTC 时钟偏移）=====
    private NdsToolsHelper ndsTools() {
        if (ndsToolsHelper == null) {
            ndsToolsHelper = new NdsToolsHelper(new NdsToolsHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public String currentCoreName() {
                    try { return YActivity.nativeCoreName(); } catch (Throwable ignored) { return ""; }
                }
                @Override public void nativeSetNdsLid(boolean closed) { YActivity.nativeSetNdsLid(closed); }
                @Override public void nativeSetNdsMicBlow(boolean active) { YActivity.nativeSetNdsMicBlow(active); }
                @Override public String ndsHdPack(String dir, String romId, int[] stats) {
                    return YActivity.nativeNdsHdPack(dir, romId, stats);
                }
                @Override public void nativeSetNdsRtc(boolean useReal, long offsetSec) {
                    YActivity.nativeSetNdsRtc(useReal, offsetSec);
                }
                @Override public int effectiveNds3dScale() {
                    return perGame().effectiveNds3dScale();
                }
                @Override public void onSelectNds3dScale(int scale) {
                    YActivity.this.onSelectNds3dScale(scale);
                }
                @Override public void applyDualScreenPreset(int preset) {
                    if (preset == 3) {
                        onSelectLayoutMode(1);
                    } else {
                        onSelectLayoutMode(0);
                    }
                    if (pad != null) pad.applyDualScreenPreset(preset);
                }
                @Override public void onStateChanged() {
                    refreshFloatQuickLabels();
                }
            });
        }
        return ndsToolsHelper;
    }

    // ===== R1840: 进阶纯平画质与显示自由度面板 =====
    private DisplayOptionsHelper displayOpts() {
        if (displayOptHelper == null) {
            displayOptHelper = new DisplayOptionsHelper(new DisplayOptionsHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public int effectiveShader() { return perGame().effectiveShader(); }
                @Override public int effectiveAspectMode() { return perGame().effectiveAspectMode(); }
                @Override public int effectiveNds3dScale() { return perGame().effectiveNds3dScale(); }
                @Override public boolean effectiveIntegerScale() { return perGame().effectiveIntegerScale(); }
                @Override public int effectiveGbPalette() { return perGame().effectiveGbPalette(); }
                @Override public int effectiveFrameSkip() { return perGame().effectiveFrameSkip(); }
                @Override public boolean lcdColorEnabled() { return prefs.getBoolean("gpu.lcdColor", false); }
                @Override public int psxScale() { return clampPsxScale(prefs.getInt("gpu.psxScale", 1)); }
                @Override public int vbPalette() { return clampVbPalette(prefs.getInt("gpu.vbPal", 0)); }
                @Override public boolean smooth120Enabled() { return effectiveSmooth120(); }
                @Override public boolean startupIntroEnabled() { return prefs.getBoolean("ui.startupIntro", true); }
                @Override public int currentSpeedMilli() { return speedMilli; }
                @Override public void onSelectShader(int mode) { YActivity.this.onSelectShader(mode); }
                @Override public void onSelectAspectMode(int mode) {
                    if (!perGame().interceptAspectMode(mode)) {
                        prefs.edit().putInt("gpu.aspect", mode).apply();
                        applyEffectiveGameSettings();
                    }
                }
                @Override public void onSelectNds3dScale(int scale) {
                    YActivity.this.onSelectNds3dScale(scale);
                }
                @Override public void onSelectIntegerScale(boolean on) {
                    if (!perGame().interceptIntegerScale(on)) {
                        prefs.edit().putBoolean("gpu.integer", on).apply();
                        applyEffectiveGameSettings();
                    }
                }
                @Override public void onSelectGbPalette(int pal) {
                    if (!perGame().interceptGbPalette(pal)) {
                        prefs.edit().putInt("gpu.gbPal", pal).apply();
                        applyEffectiveGameSettings();
                    }
                }
                @Override public void onSelectFrameSkip(int mode) {
                    if (!perGame().interceptFrameSkip(mode)) {
                        prefs.edit().putInt("emu.frameSkip", mode).apply();
                        applyEffectiveGameSettings();
                    }
                }
                @Override public void onSelectLcdColor(boolean on) {
                    prefs.edit().putBoolean("gpu.lcdColor", on).apply();
                    try { nativeSetLcdColor(on); } catch (Throwable ignored) { }
                }
                @Override public void onSelectPsxScale(int scale) {
                    int sc = clampPsxScale(scale);
                    prefs.edit().putInt("gpu.psxScale", sc).apply();
                    try { nativeSetPsxScale(sc); } catch (Throwable ignored) { }
                }
                @Override public void onSelectVbPalette(int mode) {
                    int m = clampVbPalette(mode);
                    prefs.edit().putInt("gpu.vbPal", m).apply();
                    try { nativeSetVbPalette(m); } catch (Throwable ignored) { }
                }
                @Override public void onSelectSmooth120(boolean on) {
                    prefs.edit().putBoolean("emu.smooth120", on).apply();
                    try { nativeSetSmooth120(on); } catch (Throwable ignored) { }
                    scheduleRefreshRateSync();
                    if (fpsShow) resetFpsHudAnchor(false);
                }
                @Override public void onSelectStartupIntro(boolean on) {
                    prefs.edit().putBoolean("ui.startupIntro", on).apply();
                }
                @Override public void onSelectFineSpeed(int milli) {
                    setSpeed(milli);
                }
            });
        }
        return displayOptHelper;
    }

    // ===== R1842: 跨 16 核游戏内实时内存搜索器与每帧冻结锁 =====
    private MemSearchHelper memSearch() {
        if (memSearchHelper == null) {
            memSearchHelper = new MemSearchHelper(new MemSearchHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public String currentCoreName() {
                    try { return YActivity.nativeCoreName(); } catch (Throwable ignored) { return ""; }
                }
                @Override public int nativeMemAccessible() { return YActivity.nativeMemAccessible(); }
                @Override public void nativeMemSearchReset() { YActivity.nativeMemSearchReset(); }
                @Override public int nativeMemSearchRun(int width, int op, long targetVal) {
                    return YActivity.nativeMemSearchRun(width, op, targetVal);
                }
                @Override public String[] nativeMemSearchResults(int maxCount) {
                    return YActivity.nativeMemSearchResults(maxCount);
                }
                @Override public boolean nativeMemPoke(int addr, int width, long val) {
                    return YActivity.nativeMemPoke(addr, width, val);
                }
                @Override public boolean nativeMemFreezeSet(int addr, int width, long val, boolean enabled, String label) {
                    return YActivity.nativeMemFreezeSet(addr, width, val, enabled, label);
                }
                @Override public boolean nativeMemFreezeRemove(int addr) {
                    return YActivity.nativeMemFreezeRemove(addr);
                }
                @Override public String[] nativeMemFreezeList() {
                    return YActivity.nativeMemFreezeList();
                }
            });
        }
        return memSearchHelper;
    }

    // ===== R1843: 离线金手指库（usrcheat.dat / RetroArch .cht / AR）与游戏 ID 自动匹配 =====
    private CheatDbHelper cheatDb() {
        if (cheatDbHelper == null) {
            cheatDbHelper = new CheatDbHelper(new CheatDbHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public File filesDir() { return getFilesDir(); }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public String currentGameConfigKey() {
                    if (lastRom == null || lastRom.length() == 0) return "";
                    try { return YActivity.nativeGameConfigKey(lastRom); } catch (Throwable ignored) { return ""; }
                }
                @Override public String nativeRomGameCode() { return YActivity.nativeRomGameCode(); }
                @Override public String nativeCheatDbLoad(String path, String cfgPath) {
                    return YActivity.nativeCheatDbLoad(path, cfgPath);
                }
                @Override public String nativeCheatDbStatus() { return YActivity.nativeCheatDbStatus(); }
                @Override public String[] nativeCheatDbSearchGames(String query, int maxCount) {
                    return YActivity.nativeCheatDbSearchGames(query, maxCount);
                }
                @Override public boolean nativeCheatDbSelectGame(int idx, String cfgPath) {
                    return YActivity.nativeCheatDbSelectGame(idx, cfgPath);
                }
                @Override public String[] nativeCheatDbItems(String filter, int maxCount) {
                    return YActivity.nativeCheatDbItems(filter, maxCount);
                }
                @Override public boolean nativeCheatDbSetEnabled(int idx, boolean on, String cfgPath) {
                    return YActivity.nativeCheatDbSetEnabled(idx, on, cfgPath);
                }
                @Override public void nativeCheatDbClearEnabled(String cfgPath) {
                    YActivity.nativeCheatDbClearEnabled(cfgPath);
                }
            });
        }
        return cheatDbHelper;
    }

    // ===== R1864: 多机种 BIOS / 固件管理中心（PS1 / Saturn / GBA / NDS）=====
    private BiosManagerHelper biosMgr() {
        if (biosManagerHelper == null) {
            biosManagerHelper = new BiosManagerHelper(new BiosManagerHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public File filesDir() { return getFilesDir(); }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public String[] nativeBiosStatusRows() { return YActivity.nativeBiosStatusRows(); }
                @Override public String nativeBiosImport(String srcPath) { return YActivity.nativeBiosImport(srcPath); }
                @Override public boolean nativeBiosRemove(String slotId) { return YActivity.nativeBiosRemove(slotId); }
            });
        }
        return biosManagerHelper;
    }

    // ===== R1869 / R1885: 多碟光盘(.m3u)现代高亮卡片热换碟弹窗（PS1 / Saturn，零旧式纯文字列表）=====
    private void showDiscSwapDialog() {
        final String[] labels = nativeGetDiscLabels();
        if (labels == null || labels.length <= 1) {
            toast(t("当前游戏未包含多张光盘"));
            return;
        }
        final ThemePaletteHelper.Colors th = themeColors();
        final android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        final int subFg = (th.fg & 0x00FFFFFF) | 0xA8000000;
        final int[] curRef = { nativeGetDiscIndex() };
        final LinearLayout box = DialogsHelper.makeSurface(this, th.dark, th.bg);
        final AlertDialog[] holder = new AlertDialog[1];

        TextView head = new TextView(this);
        head.setText(t("运行中直接点击目标光盘即可无缝热换碟，无需重启模拟器"));
        head.setTextSize(12.5f);
        head.setTextColor(subFg);
        head.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        box.addView(head);

        final TextView[] statusViews = new TextView[labels.length];
        final Button[] pickBtns = new Button[labels.length];

        final Runnable syncDiscCards = new Runnable() {
            @Override public void run() {
                for (int i = 0; i < labels.length; i++) {
                    final boolean active = (i == curRef[0]);
                    if (statusViews[i] != null) {
                        statusViews[i].setText(active ? t("当前光盘") : t("待机光盘"));
                        statusViews[i].setTextColor(active ? th.accent : subFg);
                    }
                    if (pickBtns[i] != null) {
                        pickBtns[i].setText(active ? t("当前光盘") : t("点击切换"));
                        UiStyle.styleCompactPill(pickBtns[i], active, true, th.dark, th.fg, th.accent, dm);
                    }
                }
            }
        };

        for (int i = 0; i < labels.length; i++) {
            final int idx = i;
            LinearLayout card = new LinearLayout(this);
            card.setOrientation(LinearLayout.HORIZONTAL);
            card.setGravity(Gravity.CENTER_VERTICAL);
            UiStyle.styleCard(card, th.dark, th.accent, dm);

            TextView badge = UiStyle.makeCoreBadge(this, "D" + (i + 1), dm);
            LinearLayout.LayoutParams blp = new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
            blp.rightMargin = UiStyle.dp(dm, 10f);
            card.addView(badge, blp);

            LinearLayout meta = new LinearLayout(this);
            meta.setOrientation(LinearLayout.VERTICAL);
            TextView nameTv = new TextView(this);
            nameTv.setText(labels[i]);
            nameTv.setTextColor(th.fg);
            nameTv.setTextSize(14f);
            nameTv.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
            nameTv.setSingleLine(true);
            nameTv.setEllipsize(android.text.TextUtils.TruncateAt.MIDDLE);
            meta.addView(nameTv);

            TextView stTv = new TextView(this);
            stTv.setTextSize(11.5f);
            statusViews[i] = stTv;
            meta.addView(stTv);
            card.addView(meta, new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            Button btn = new Button(this);
            pickBtns[i] = btn;
            View.OnClickListener swapAction = new View.OnClickListener() {
                @Override public void onClick(View v) {
                    if (idx == curRef[0]) {
                        toast(t("当前已在该光盘"));
                        return;
                    }
                    final String res = nativeSwapDisc(idx);
                    if (res != null && res.startsWith("OK|")) {
                        curRef[0] = idx;
                        syncDiscCards.run();
                        toast(t("已切换至光盘：") + res.substring(3));
                        refillDrawer();
                        if (holder[0] != null) holder[0].dismiss();
                    } else {
                        final String msg = (res != null && res.startsWith("ERR|")) ? res.substring(4) : t("未知错误");
                        toast(t("切换光盘失败：") + msg);
                    }
                }
            };
            btn.setOnClickListener(swapAction);
            card.setOnClickListener(swapAction);
            card.addView(btn);
            box.addView(card);
        }
        syncDiscCards.run();

        holder[0] = UiStyle.themedDialog(this, th.dark)
                .setTitle(t("切换光盘（多碟热换碟）"))
                .setView(DialogsHelper.wrapScroll(this, th.bg, box))
                .setNegativeButton(t("关闭"), null)
                .create();
        holder[0].show();
    }

    // ===== R1844: 高级操控与外观（组合宏 / 悬浮快捷钮 / 多套布局 / 5-30Hz 连发 / 皮肤边框）=====
    private AdvancedControlsHelper advControls() {
        if (advControlsHelper == null) {
            advControlsHelper = new AdvancedControlsHelper(new AdvancedControlsHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public File filesDir() { return getFilesDir(); }
                @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public String exportCurrentLayoutSnapshot() {
                    return pad != null ? pad.exportLayoutSnapshot() : "";
                }
                @Override public boolean applyLayoutSnapshot(String encoded) {
                    return pad != null && pad.applyLayoutSnapshot(encoded);
                }
                @Override public void onControlsVisualChanged() {
                    if (pad != null) pad.invalidate();
                }
                @Override public void onTurboConfigChanged() {
                    if (pad != null) pad.refreshCoreProfile();
                }
                @Override public void onTriggerHotkey(int action) {
                    handleExtraHotkey(action);
                }
            });
        }
        return advControlsHelper;
    }

    // ===== R1847: Switch / Eden 风格独立全屏选游戏大厅 + 自主横竖屏切换 + 游戏库 2.0 =====
    private HomeLauncherView createHomeLauncher() {
        return new HomeLauncherView(this, new HomeLauncherView.Host() {
            @Override public Activity activity() { return YActivity.this; }
            @Override public File filesDir() { return getFilesDir(); }
            @Override public ThemePaletteHelper.Colors themeColors() { return YActivity.this.themeColors(); }
            @Override public String t(String cn) { return YActivity.this.t(cn); }
            @Override public void toast(String m) { YActivity.this.toast(m); }
            @Override public int currentOrientationMode() { return prefs.getInt("emu.orient", 0); }
            @Override public void onSwitchOrientation(int mode) {
                applyOrientation(mode);
                if (homeLauncher != null) {
                    homeLauncher.post(new Runnable() {
                        @Override public void run() {
                            if (homeLauncher != null && inHomeMode) homeLauncher.onOrientationOrThemeChanged();
                        }
                    });
                }
            }
            @Override public void onToggleTheme() { cycleTheme(); }
            @Override public void onPickFile() { pickFile(); }
            @Override public void onScanFolder() { startSafFolderScan(false); }
            @Override public void onOpenBackup() { backup().showMenuDialog(); }
            @Override public void onOpenQuickSettings() { showHubQuickSettings(); }
            @Override public boolean startupIntroEnabled() { return prefs.getBoolean("ui.startupIntro", true); }
            @Override public void onToggleStartupIntro() {
                boolean nxt = !prefs.getBoolean("ui.startupIntro", true);
                prefs.edit().putBoolean("ui.startupIntro", nxt).apply();
                toast(t("启动开屏动画：") + t(nxt ? "开启" : "关闭"));
            }
            @Override public void onStartGame(String path, String title) { startRom(path, title); }
            @Override public List<HomeLauncherView.GameCard> loadGameCards() {
                List<String[]> raw = libStore().loadRich();
                List<HomeLauncherView.GameCard> out = new ArrayList<HomeLauncherView.GameCard>();
                for (int i = 0; i < raw.size(); i++) {
                    String[] r = raw.get(i);
                    long ms = 0L;
                    int pc = 0;
                    try { ms = Long.parseLong(r[3]); } catch (Throwable ignored) { }
                    try { pc = Integer.parseInt(r[4]); } catch (Throwable ignored) { }
                    boolean fav = "1".equals(r[5]);
                    String cid = r[1] != null ? r[1] : "";
                    String key = gameKeyFor(cid, r[0]);
                    out.add(new HomeLauncherView.GameCard(r[0], cid, r[2], ms, pc, fav, key));
                }
                return out;
            }
            @Override public boolean toggleFavorite(String path) { return libStore().toggleFavorite(path); }
            @Override public void removeGame(String path, String title) {
                libStore().remove(path);
                toast(t("已从库中移除：") + title);
            }
            @Override public int removeGamesBatch(List<String> paths) {
                return libStore().removeBatch(paths);
            }
            @Override public String lastRomPath() { return lastRom != null ? lastRom : ""; }
            @Override public String gameKeyFor(String coreId, String path) {
                if (path == null || path.length() == 0) return "game";
                String k = "";
                try { k = YActivity.nativeGameConfigKey(path); } catch (Throwable ignored) { }
                if (k != null && k.length() > 0) return k;
                return Integer.toHexString((coreId + "|" + path).hashCode());
            }
        });
    }

    private void flushPlaySession() {
        if (playSessionStartMs > 0L && lastRom != null && lastRom.length() > 0 && homeLauncher != null) {
            long sec = (System.currentTimeMillis() - playSessionStartMs) / 1000L;
            if (sec > 0L && sec < 86400L) {
                String k = "";
                try { k = YActivity.nativeGameConfigKey(lastRom); } catch (Throwable ignored) { }
                if (k != null && k.length() > 0) homeLauncher.recordPlaySeconds(k, sec);
            }
        }
        playSessionStartMs = 0L;
    }

    private void captureLiveCover(boolean overwriteCustom) {
        if (!loaded || lastRom == null || lastRom.length() == 0 || homeLauncher == null) return;
        try {
            final int wh = nativeScreenSize(0);
            int sw = (wh >> 16) & 0xFFFF;
            int sh = wh & 0xFFFF;
            if (sw <= 0 || sh <= 0) return;
            // 4×–6× 的自动封面在 JNI 抓取时缩小，避免大厅缓存多张全尺寸纹理。截图保留原输出。
            if (!overwriteCustom && sw > 768 && sw % 256 == 0 && sh == (sw / 256) * 192) {
                sw = 512;
                sh = 384;
            }
            final short[] px = new short[sw * sh];
            if (!nativeGrabPixels(0, px, sw, sh)) return;
            final int[] argb = new int[sw * sh];
            CaptureUiHelper.decodeRgb565Into(px, argb, 0);
            Bitmap bmp = Bitmap.createBitmap(argb, sw, sh, Bitmap.Config.ARGB_8888);
            String k = "";
            try { k = YActivity.nativeGameConfigKey(lastRom); } catch (Throwable ignored) { }
            if (k != null && k.length() > 0) {
                homeLauncher.saveCapturedCover(k, bmp, overwriteCustom);
                if (overwriteCustom) toast(t("已将当前画面设为游戏封面"));
            }
            bmp.recycle();
        } catch (Throwable ignored) { }
    }

    // R1848: 从运行中的游戏返回选游戏大厅前弹窗确认（防误触，返回前自动保存电池与自动存档）
    private void confirmReturnToHomeHub() {
        if (!loaded) {
            enterHomeLauncher(false);
            return;
        }
        final ThemePaletteHelper.Colors th = themeColors();
        UiStyle.themedDialog(this, th.dark)
                .setTitle(t("返回选游戏大厅"))
                .setView(DialogsHelper.makeMessageBody(this, th.dark, th.bg, th.fg, th.accent,
                        t("确定退出当前游戏并返回选游戏大厅吗？\n\n退出前会自动保存电池存档与自动存档，下次可随时继续。")))
                .setPositiveButton(t("保存并返回大厅"), new android.content.DialogInterface.OnClickListener() {
                    @Override public void onClick(android.content.DialogInterface d, int w) {
                        enterHomeLauncher(true);
                    }
                })
                .setNegativeButton(t("继续游玩"), null)
                .show();
    }

    // R1849: 定时自动存档调度器启停（仅在游戏实际运行期计时，切后台/回大厅/退出自动停表）
    private void scheduleAutoSaveTimer() {
        stopAutoSaveTimer();
        if (!loaded || inHomeMode || paused || prefs == null) return;
        final int min = prefs.getInt("save.autoIntervalMin", 3);
        if (min <= 0) return;
        if (autoSaveHandler == null) {
            autoSaveHandler = new android.os.Handler(android.os.Looper.getMainLooper());
        }
        autoSaveHandler.postDelayed(autoSaveTick, min * 60000L);
    }

    private void stopAutoSaveTimer() {
        if (autoSaveHandler != null) autoSaveHandler.removeCallbacks(autoSaveTick);
    }

    private void enterHomeLauncher(boolean fromGame) {
        stopAutoSaveTimer();
        if (fromGame && loaded) {
            flushPlaySession();
            captureLiveCover(false);
            nativeSetPaused(true);
            flushBatteryChecked("enter-home");
            if (perGame().effectiveAutoSaveOnPause()) {
                try { scr().triggerSaveAutoSlot(); } catch (Throwable ignored) { }
            }
            stopAudio();
        }
        inHomeMode = true;
        drawerOpen = false;
        if (drawerScroll != null) drawerScroll.setVisibility(View.GONE);
        if (pad != null) pad.setVisibility(View.GONE);
        if (menuBtn != null) menuBtn.setVisibility(View.GONE);
        if (saveBtn != null) saveBtn.setVisibility(View.GONE);
        if (changeBtn != null) changeBtn.setVisibility(View.GONE);
        if (status != null) status.setVisibility(View.GONE);
        if (floatQuickWrap != null) floatQuickWrap.setVisibility(View.GONE);
        if (fpsBadge != null) fpsBadge.setVisibility(View.GONE);
        if (miniKbd != null) miniKbd.onCoreChanged(false);
        if (homeLauncher != null) {
            homeLauncher.setVisibility(View.VISIBLE);
            homeLauncher.refresh();
        }
    }

    private void exitHomeLauncher() {
        inHomeMode = false;
        if (homeLauncher != null) homeLauncher.setVisibility(View.GONE);
        if (pad != null) pad.setVisibility(View.VISIBLE);
        if (menuBtn != null) menuBtn.setVisibility(View.VISIBLE);
        if (saveBtn != null) saveBtn.setVisibility(View.VISIBLE);
        if (changeBtn != null) changeBtn.setVisibility(View.VISIBLE);
        if (status != null) status.setVisibility(View.VISIBLE);
        if (floatQuickWrap != null) {
            floatQuickWrap.setVisibility(prefs.getBoolean("ui.quickbar", true) ? View.VISIBLE : View.GONE);
        }
        if (fpsBadge != null) {
            fpsBadge.setVisibility(fpsShow ? View.VISIBLE : View.GONE);
        }
    }

    private void handleExtraHotkey(int action) {
        vibrateKey();
        switch (action) {
            case AdvancedControlsHelper.ACT_QUICK_SAVE:
                saveToSlot(0);
                break;
            case AdvancedControlsHelper.ACT_QUICK_LOAD:
                loadFromSlot(0);
                break;
            case AdvancedControlsHelper.ACT_FAST_FWD:
                setSpeed(speedMilli > 1000 ? 1000 : 2000);
                break;
            case AdvancedControlsHelper.ACT_REWIND:
                if (nativeRewindPop()) toast(t("已倒带一步"));
                else toast(t("尚未开启倒带或缓冲为空"));
                break;
            case AdvancedControlsHelper.ACT_NDS_LID:
                ndsTools().toggleLid();
                break;
            case AdvancedControlsHelper.ACT_NDS_MIC:
                ndsTools().pulseMicBlow();
                break;
            case AdvancedControlsHelper.ACT_SWAP_SCR:
                toggleSwapScreens();
                break;
            case AdvancedControlsHelper.ACT_TURBO_TOG:
                advControls().toggleTurboArmed();
                break;
            default:
                break;
        }
    }

    private void onSelectShader(int next) {
        if (!perGame().interceptShader(next)) {
            prefs.edit().putInt("gpu.shader", next).apply();
            nativeSetShader(next);
        }
    }

    private void onSelectLayoutMode(int lm) {
        if (!perGame().interceptLayoutMode(lm)) {
            layoutMode = lm;
            nativeSetLayout(lm);
            prefs.edit().putInt("layout", lm).apply();
        }
    }

    private void onSelectStickMode(int next) {
        if (!perGame().interceptStickMode(next)) {
            prefs.edit().putInt("pad.stickMode", next).apply();
            if (pad != null) pad.refreshCoreProfile();
        }
    }

    private void onSelectTurboMode(int next) {
        if (!perGame().interceptTurboMode(next)) {
            prefs.edit().putInt("pad.turboMode", next).apply();
            if (pad != null) pad.refreshCoreProfile();
        }
    }

    private void onSelectNds3dScale(int requestedScale) {
        final int scale = NdsToolsHelper.clampHdScale(requestedScale);
        if (!perGame().interceptNds3dScale(scale)) {
            prefs.edit().putInt("nds.3dScale", scale).apply();
            applyEffectiveGameSettings();
        }
    }

    private void applyEffectiveGameSettings() {
        final PerGameConfigStore pg = perGame();
        layoutMode = pg.effectiveLayoutMode();
        nativeSetLayout(layoutMode);
        swapScreensOn = pg.effectiveSwapScreens();
        try { nativeSetSwapScreens(swapScreensOn); } catch (Throwable ignored) { }
        try {
            nativeSetShader(pg.effectiveShader());
            nativeSetDisplayOptions(pg.effectiveAspectMode(),
                    pg.effectiveIntegerScale(),
                    pg.effectiveGbPalette());
            nativeSetLcdColor(prefs.getBoolean("gpu.lcdColor", false));
            nativeSetPsxScale(clampPsxScale(prefs.getInt("gpu.psxScale", 1)));
            nativeSetVbPalette(clampVbPalette(prefs.getInt("gpu.vbPal", 0)));
            nativeSetFrameSkip(pg.effectiveFrameSkip());
            nativeSetSmooth120(effectiveSmooth120());
            nativeSetNds3DScale(pg.effectiveNds3dScale());
        } catch (Throwable ignored) { }
        final int effSpd = pg.effectiveSpeedMilli();
        speedMilli = (effSpd >= 0) ? effSpd : 1000;
        nativeSetSpeed(speedMilli);
        requestHighRefreshRate(surfaceView != null ? surfaceView.getHolder().getSurface() : null);
        if (fpsShow) resetFpsHudAnchor(false);
        if (speedBtn != null && !fastHolding) speedBtn.setText(speedLabel(speedMilli));
        if (pad != null) {
            final int sOv = pg.isActive() ? pg.current().stickMode : -1;
            final int tOv = pg.isActive() ? pg.current().turboMode : -1;
            pad.setPerGamePadOverrides(sOv, tOv);
        }
        if (audioSession != null) {
            audioSession.applyPerGameVolumeOverride(pg.effectiveAudioVolPctOverride());
        }
        refreshFloatQuickLabels();
        refillDrawer();
    }

    private void enterLayoutEditMode() {
        if (drawerOpen) { drawerOpen = true; toggleDrawer(); }
        setFloatBarOpen(false);
        if (pad != null) pad.enterEditMode();
    }

    void onLayoutEditStateChanged(boolean editing) {
        final int vis = editing ? View.GONE : View.VISIBLE;
        if (menuBtn != null) menuBtn.setVisibility(vis);
        if (saveBtn != null) saveBtn.setVisibility(vis);
        if (status != null) status.setVisibility(vis);
        if (changeBtn != null && !editing) changeBtn.setVisibility(View.GONE);
        if (floatQuickWrap != null) floatQuickWrap.setVisibility(vis);
        if (fpsBadge != null) fpsBadge.setVisibility((!editing && fpsShow) ? View.VISIBLE : View.GONE);
    }

    private void setFloatBarOpen(boolean open) {
        floatBarOpen = open;
        if (floatToggleBtn != null) floatToggleBtn.setVisibility(open ? View.GONE : View.VISIBLE);
        if (floatBarScroll != null) floatBarScroll.setVisibility(open ? View.VISIBLE : View.GONE);
        if (open) refreshFloatQuickLabels();
    }

    private void showHubQuickSettings() {
        final ThemePaletteHelper.Colors th = themeColors();
        final android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        try { if (hubQuickDlg != null) hubQuickDlg.dismiss(); } catch (Throwable ignored) { }

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(root, th.dark, th.bg, dm);

        TextView tip = new TextView(this);
        tip.setText(t("常用开关一键直达，进入游戏前即可完成配置；游玩时左侧悬浮柄支持拖动可调整高度。"));
        tip.setTextColor((th.fg & 0x00FFFFFF) | 0xB4000000);
        tip.setTextSize(12f);
        tip.setPadding(UiStyle.dp(dm, 2f), 0, UiStyle.dp(dm, 2f), UiStyle.dp(dm, 8f));
        root.addView(tip);

        final UiStyle.SwitchTile sw120 = UiStyle.makeSwitchTile(
                this, t("120Hz 顺滑"), t("高刷插帧"), t("原生帧率"),
                effectiveSmooth120(), th.dark, th.fg, th.accent, dm);
        sw120.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean nxt = !effectiveSmooth120();
                prefs.edit().putBoolean("emu.smooth120", nxt).apply();
                try { nativeSetSmooth120(nxt); } catch (Throwable ignored) { }
                scheduleRefreshRateSync();
                UiStyle.updateSwitchTile(sw120, nxt, t("高刷插帧"), t("原生帧率"),
                        th.dark, th.fg, th.accent, dm);
            }
        });

        final UiStyle.SwitchTile swIntro = UiStyle.makeSwitchTile(
                this, t("启动开屏动画"), t("已开启"), t("已关闭"),
                prefs.getBoolean("ui.startupIntro", true), th.dark, th.fg, th.accent, dm);
        swIntro.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean nxt = !prefs.getBoolean("ui.startupIntro", true);
                prefs.edit().putBoolean("ui.startupIntro", nxt).apply();
                UiStyle.updateSwitchTile(swIntro, nxt, t("已开启"), t("已关闭"),
                        th.dark, th.fg, th.accent, dm);
            }
        });
        addHubSwitchRow(root, sw120.root, swIntro.root, dm, false);

        final UiStyle.SwitchTile swFps = UiStyle.makeSwitchTile(
                this, t("显示 FPS"), t("已显示"), t("已隐藏"),
                fpsShow, th.dark, th.fg, th.accent, dm);
        swFps.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                toggleFpsOverlay();
                UiStyle.updateSwitchTile(swFps, fpsShow, t("已显示"), t("已隐藏"),
                        th.dark, th.fg, th.accent, dm);
            }
        });

        final UiStyle.SwitchTile swMute = UiStyle.makeSwitchTile(
                this, t("静音"), t("已静音"), t("正常发声"),
                prefs.getBoolean("audio.muted", false), th.dark, th.fg, th.accent, dm);
        swMute.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean nxt = !prefs.getBoolean("audio.muted", false);
                audio().setAudioMuted(nxt);
                UiStyle.updateSwitchTile(swMute, nxt, t("已静音"), t("正常发声"),
                        th.dark, th.fg, th.accent, dm);
            }
        });
        addHubSwitchRow(root, swFps.root, swMute.root, dm, true);

        final UiStyle.SwitchTile swVib = UiStyle.makeSwitchTile(
                this, t("按键震动"), t("已开启"), t("已关闭"),
                prefs.getBoolean("pad.vibrate", false), th.dark, th.fg, th.accent, dm);
        swVib.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean nxt = !prefs.getBoolean("pad.vibrate", false);
                prefs.edit().putBoolean("pad.vibrate", nxt).apply();
                if (nxt) vibrateKey();
                UiStyle.updateSwitchTile(swVib, nxt, t("已开启"), t("已关闭"),
                        th.dark, th.fg, th.accent, dm);
            }
        });

        final UiStyle.SwitchTile swAuto = UiStyle.makeSwitchTile(
                this, t("切后台自存"), t("已开启"), t("已关闭"),
                prefs.getBoolean("save.autoPause", true), th.dark, th.fg, th.accent, dm);
        swAuto.root.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                boolean nxt = !prefs.getBoolean("save.autoPause", true);
                prefs.edit().putBoolean("save.autoPause", nxt).apply();
                UiStyle.updateSwitchTile(swAuto, nxt, t("已开启"), t("已关闭"),
                        th.dark, th.fg, th.accent, dm);
            }
        });
        addHubSwitchRow(root, swVib.root, swAuto.root, dm, true);

        LinearLayout toolRow = new LinearLayout(this);
        toolRow.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams trlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        trlp.topMargin = UiStyle.dp(dm, 10f);

        Button biosBtn = new Button(this);
        biosBtn.setText(t("BIOS 固件"));
        UiStyle.styleCompactPill(biosBtn, true, true, th.dark, th.fg, th.accent, dm);
        biosBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                try { if (hubQuickDlg != null) hubQuickDlg.dismiss(); } catch (Throwable ignored) { }
                biosMgr().showDialog();
            }
        });
        Button langSwitchBtn = new Button(this);
        langSwitchBtn.setText(lang() == 0 ? "中文 → EN" : "EN → 中文");
        UiStyle.styleCompactPill(langSwitchBtn, false, true, th.dark, th.fg, th.accent, dm);
        langSwitchBtn.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                cycleLang();
                if (homeLauncher != null && inHomeMode) homeLauncher.refresh();
                showHubQuickSettings();
            }
        });
        LinearLayout.LayoutParams b1 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        LinearLayout.LayoutParams b2 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f);
        b2.leftMargin = UiStyle.dp(dm, 6f);
        toolRow.addView(biosBtn, b1);
        toolRow.addView(langSwitchBtn, b2);
        root.addView(toolRow, trlp);

        android.widget.ScrollView sc = new android.widget.ScrollView(this);
        sc.addView(root);
        hubQuickDlg = UiStyle.themedDialog(this, th.dark)
                .setTitle(t("快捷设置"))
                .setView(sc)
                .setNegativeButton(t("关闭"), null)
                .show();
    }

    private void addHubSwitchRow(LinearLayout parent, View left, View right,
                                 android.util.DisplayMetrics dm, boolean topGap) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams rlp = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        if (topGap) rlp.topMargin = UiStyle.dp(dm, 6f);
        LinearLayout.LayoutParams l1 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        LinearLayout.LayoutParams l2 = new LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.MATCH_PARENT, 1f);
        l2.leftMargin = UiStyle.dp(dm, 6f);
        row.addView(left, l1);
        row.addView(right, l2);
        parent.addView(row, rlp);
    }

    private void refreshFloatQuickLabels() {
        final ThemePaletteHelper.Colors th = themeColors();
        final android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        final boolean mutedNow = prefs != null && prefs.getBoolean("audio.muted", false);
        final boolean s120Now = effectiveSmooth120();
        final boolean rewNow = scr().isRewindOn();
        final boolean lidNow = (ndsToolsHelper != null && ndsToolsHelper.isLidClosed());
        if (fqSpeedTv != null) fqSpeedTv.setText(speedLabel(speedMilli));
        if (fqFpsTv != null) fqFpsTv.setText(fpsShow ? "FPS:ON" : "FPS");
        if (fqRewTv != null) fqRewTv.setText(rewNow ? t("倒带:开") : t("倒带"));
        if (fqLidTv != null) fqLidTv.setText(lidNow ? t("合盖:开") : t("合盖"));
        if (floatQuickRefs != null) {
            if (floatQuickRefs.pauseTv != null) floatQuickRefs.pauseTv.setText(paused ? t("继续") : t("暂停"));
            if (floatQuickRefs.muteTv != null) floatQuickRefs.muteTv.setText(mutedNow ? t("静音") : t("有声"));
            if (floatQuickRefs.smooth120Tv != null) floatQuickRefs.smooth120Tv.setText(s120Now ? "120Hz" : "60Hz");
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.pauseCell, floatQuickRefs.pauseTv, paused, 0xFFF59E0B, dm);
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.speedCell, fqSpeedTv, speedMilli != 1000, th.accent, dm);
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.muteCell, floatQuickRefs.muteTv, mutedNow, 0xFFEF4444, dm);
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.smooth120Cell, floatQuickRefs.smooth120Tv, s120Now, th.accent, dm);
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.fpsCell, fqFpsTv, fpsShow, th.accent, dm);
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.rewCell, fqRewTv, rewNow, th.accent, dm);
            PerfOverlayHelper.styleQuickItemState(floatQuickRefs.lidCell, fqLidTv, lidNow, 0xFFF59E0B, dm);
            String cn = "";
            try { cn = nativeCoreName(); } catch (Throwable ignored) { }
            boolean isNds = (cn == null || cn.length() == 0 || "nds".equalsIgnoreCase(cn));
            PerfOverlayHelper.setNdsItemsVisible(floatQuickRefs, isNds);
        }
    }

    private void setupFloatQuickBar(FrameLayout root, android.util.DisplayMetrics dm) {
        int savedY = prefs != null ? prefs.getInt("ui.floatBarY", -1) : -1;
        LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        PerfOverlayHelper.QuickBarRefs refs = PerfOverlayHelper.createFloatQuickBar(
                this, root, dm, savedY, tr, new PerfOverlayHelper.QuickBarActions() {
                    @Override public void onSetOpen(boolean open) { setFloatBarOpen(open); }
                    @Override public void onToggleDrawer() { setFloatBarOpen(false); toggleDrawer(); }
                    @Override public void onTogglePause() {
                        paused = !paused;
                        nativeSetPaused(paused);
                        refreshFloatQuickLabels();
                        toast(paused ? t("已暂停") : t("已继续"));
                    }
                    @Override public void onToggleMute() {
                        boolean nxt = !prefs.getBoolean("audio.muted", false);
                        audio().setAudioMuted(nxt);
                        refreshFloatQuickLabels();
                        toast(nxt ? t("已静音音频") : t("已恢复声音"));
                    }
                    @Override public void onToggleSmooth120() {
                        boolean nxt = !effectiveSmooth120();
                        prefs.edit().putBoolean("emu.smooth120", nxt).apply();
                        try { nativeSetSmooth120(nxt); } catch (Throwable ignored) { }
                        scheduleRefreshRateSync();
                        refreshFloatQuickLabels();
                        toast(nxt ? t("120Hz 顺滑已开启") : t("120Hz 顺滑已关闭"));
                    }
                    @Override public void onQuickSave() {
                        setFloatBarOpen(false);
                        if (saveToSlot(0)) toast(t("已存档：槽 ") + 1);
                        else toast(t("存档失败"));
                    }
                    @Override public void onTakeShot() { setFloatBarOpen(false); takeShot(); }
                    @Override public void onQuickLoad() {
                        setFloatBarOpen(false);
                        if (loadFromSlot(0)) toast(t("已读档：槽 ") + 1);
                        else toast(t("槽 ") + 1 + t(" 没有存档"));
                    }
                    @Override public void onSelectSpeed() { displayOpts().showSpeedPicker(); }
                    @Override public void onToggleFps() { toggleFpsOverlay(); refreshFloatQuickLabels(); }
                    @Override public void onEnterLayoutEdit() { enterLayoutEditMode(); }
                    @Override public void onShowRewind() { setFloatBarOpen(false); showRewindDialog(); }
                    @Override public void onToggleSwapScreens() { toggleSwapScreens(); }
                    @Override public void onPulseMic() { ndsTools().pulseMicBlow(); }
                    @Override public void onToggleLid() { ndsTools().toggleLid(); refreshFloatQuickLabels(); }
                    @Override public void onCycleDualLayout() { ndsTools().cycleDualLayout(); }
                    @Override public void onReturnHub() { setFloatBarOpen(false); confirmReturnToHomeHub(); }
                    @Override public void onSaveBarY(int yPx) {
                        if (prefs != null) prefs.edit().putInt("ui.floatBarY", yPx).apply();
                    }
                });
        floatQuickRefs = refs;
        floatQuickWrap = refs.wrap;
        floatToggleBtn = refs.toggleBtn;
        floatBarScroll = refs.scroll;
        fqSpeedTv = refs.speedTv;
        fqFpsTv = refs.fpsTv;
        fqRewTv = refs.rewTv;
        fqLidTv = refs.lidTv;
        refreshFloatQuickLabels();
    }

    private Button[] quickBarButtons() {
        return new Button[]{ saveBtn, cheatBtn, speedBtn, shotBtn, rotateBtn };
    }

    private void applyQuickBarVisible(boolean on) {
        int vis = on ? View.VISIBLE : View.GONE;
        for (Button b : quickBarButtons()) {
            if (b != null) b.setVisibility(vis);
        }
        prefs.edit().putBoolean("ui.quickbar", on).apply();
    }

    private void toggleQuickBar() {
        boolean cur = prefs.getBoolean("ui.quickbar", true);
        applyQuickBarVisible(!cur);
        toast(!cur ? t("快捷条已显示") : t("快捷条已收起"));
    }

    // ===== R1273 / R1814: 按键震动（R219 · 零 deprecation 告警兼容层）=====
    private void vibrateKey() {
        if (!prefs.getBoolean("pad.vibrate", false)) return;   // 默认关
        HapticCompat.vibrateTap(this, 18L);
    }

    // ===== R1270 / R1271 / R1277 / R1279 / R1828: 声明、存档 ZIP 导出、自检与崩溃诊断（已抽离至 DiagnosticsSaveHelper.java）=====
    private DiagnosticsSaveHelper diag() {
        if (diagHelper == null) {
            diagHelper = new DiagnosticsSaveHelper(new DiagnosticsSaveHelper.Host() {
                @Override public Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public boolean themeIsDark() { return YActivity.this.themeIsDark(); }
                @Override public int[] currentPalette() { return YActivity.this.currentPalette(); }
                @Override public int paletteIdx() { return YActivity.this.paletteIdx(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public File saveDir() { return scr().saveDir(); }
                @Override public File slotFile(int i) { return scr().slotFile(i); }
                @Override public File slotThumb(int i) { return scr().slotThumb(i); }
                @Override public int slotCount() { return SlotCheatRewindHelper.SLOT_COUNT; }
                @Override public File recDir() { return YActivity.this.recDir(); }
                @Override public Uri recUri(File f) { return YActivity.this.recUri(f); }
                @Override public String nativeCoreName() { return YActivity.nativeCoreName(); }
                @Override public boolean nativeFlushBattery() { return YActivity.nativeFlushBattery(); }
                @Override public int nativeSelfCheck(String[] reportOut) { return YActivity.nativeSelfCheck(reportOut); }
            });
        }
        return diagHelper;
    }

    void showDisclaimerOnce() { diag().triggerDisclaimerOnce(); }
    void showAbout() { diag().showAbout(); }
    void exportAllSaves() { diag().triggerExportAllSaves(); }
    void runSelfCheckOnce() { diag().runSelfCheckOnce(); }
    void installCrashHandler() { diag().triggerInstallCrashHandler(); }
    void exportLogs() { diag().triggerExportLogs(); }
    void checkCrashOnStart() { diag().checkCrashOnStart(); }

    // ===== R1272: 性能剖析 =====
    private AlertDialog perfDlg = null;
    private android.os.Handler perfHandler = null;

    private void showPerfPanel() {
        if (perfDlg != null && perfDlg.isShowing()) { perfDlg.dismiss(); return; }
        final android.util.DisplayMetrics dm = getResources().getDisplayMetrics();
        final ThemePaletteHelper.Colors th = themeColors();

        LinearLayout wrap = new LinearLayout(this);
        wrap.setOrientation(LinearLayout.VERTICAL);
        UiStyle.styleDialogSurface(wrap, th.dark, th.bg, dm);

        final TextView tv = new TextView(this);
        tv.setTextSize(13f);
        tv.setTextColor(th.fg);
        tv.setTypeface(android.graphics.Typeface.MONOSPACE);
        tv.setLineSpacing(UiStyle.dp(dm, 3f), 1.0f);
        UiStyle.styleCard(tv, th.dark, th.accent, dm);
        tv.setText(t("采集中…（1 秒后出数）"));
        wrap.addView(tv);

        perfDlg = UiStyle.themedDialog(this, th.dark)
                .setTitle(t("性能"))
                .setView(wrap)
                .setNegativeButton(t("关闭"), null)
                .create();
        perfDlg.setOnDismissListener(new android.content.DialogInterface.OnDismissListener() {
            @Override public void onDismiss(android.content.DialogInterface d) {
                if (perfHandler != null) { perfHandler.removeCallbacksAndMessages(null); perfHandler = null; }
                perfDlg = null;
            }
        });
        perfDlg.show();

        perfHandler = new android.os.Handler(android.os.Looper.getMainLooper());
        // 先清一次窗口，避免把面板打开前攒的数据算进来
        nativePerfStats(new long[7]);
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        final Runnable tick = new Runnable() {
            @Override public void run() {
                if (perfDlg == null || !perfDlg.isShowing()) return;
                final long[] v = new long[7];
                nativePerfStats(v);
                final int[] ai = new int[6];
                nativeAudioInfo(ai);
                tv.setText(PerfOverlayHelper.formatPerfReport(
                        v, prefs.getInt("gpu.shader", 0), nativeGpuActive(), ai, nativeSampleRate(), tr));
                perfHandler.postDelayed(this, 1000);
            }
        };
        perfHandler.postDelayed(tick, 1000);
    }

    // ===== R1236: 录屏目录单一来源 =====
    private File recDir() {
        File d = new File(getExternalFilesDir(Environment.DIRECTORY_MOVIES), "Y");
        if (!d.exists()) d.mkdirs();
        return d;
    }

    // ===== R1832: 10 槽存档、金手指、倒带与录屏管理（已抽离至 SlotCheatRewindHelper.java）=====
    private SlotCheatRewindHelper scr() {
        if (slotCheatRewind == null) {
            slotCheatRewind = new SlotCheatRewindHelper(new SlotCheatRewindHelper.Host() {
                @Override public android.app.Activity activity() { return YActivity.this; }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public boolean themeIsDark() { return YActivity.this.themeIsDark(); }
                @Override public int[] currentPalette() { return YActivity.this.currentPalette(); }
                @Override public int paletteIdx() { return YActivity.this.paletteIdx(); }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public File recDir() { return YActivity.this.recDir(); }
                @Override public Uri recUri(File f) { return YActivity.this.recUri(f); }
                @Override public int nativeSaveSize() { return YActivity.nativeSaveSize(); }
                @Override public int nativeSaveState(byte[] buf) { return YActivity.nativeSaveState(buf); }
                @Override public boolean nativeLoadState(byte[] buf) {
                    final boolean ok = YActivity.nativeLoadState(buf);
                    if (ok && fpsShow) resetFpsHudAnchor(false);
                    return ok;
                }
                @Override public boolean nativeGrabThumb(short[] dst, int tw, int th) { return YActivity.nativeGrabThumb(dst, tw, th); }
                @Override public int nativeCheatCount() { return YActivity.nativeCheatCount(); }
                @Override public String nativeCheatName(int idx) { return YActivity.nativeCheatName(idx); }
                @Override public String nativeCheatDesc(int idx) { return YActivity.nativeCheatDesc(idx); }
                @Override public boolean nativeCheatEnabled(int idx) { return YActivity.nativeCheatEnabled(idx); }
                @Override public void nativeSetCheat(int idx, boolean on) { YActivity.nativeSetCheat(idx, on); }
                @Override public int nativeMemAccessible() { return YActivity.nativeMemAccessible(); }
                @Override public int nativeCheatText(String codes) { return YActivity.nativeCheatText(codes != null ? codes : ""); }
                @Override public void nativeRewindConfig(boolean on, int snaps, int maxBytes, int stride) { YActivity.nativeRewindConfig(on, snaps, maxBytes, stride); }
                @Override public boolean nativeRewindPop() { return YActivity.nativeRewindPop(); }
                @Override public void onDialogsUpdated(AlertDialog slots, AlertDialog cheats, AlertDialog recs) {
                    dlgSlots = slots;
                    dlgCheats = cheats;
                    dlgRecs = recs;
                }
            });
        }
        return slotCheatRewind;
    }

    void restoreRewindFromPrefs() { scr().triggerRestoreRewind(); }
    void showRewindDialog() { scr().triggerShowRewindDialog(); }
    void showCheatTextDialog() { scr().triggerShowCheatTextDialog(); }
    void showRecordings() { scr().triggerShowRecordings(); }
    void applyCheatsByName() { scr().triggerApplyCheatsByName(); }
    void showCheats() { scr().triggerShowCheats(); }
    boolean saveToSlot(int i) { return scr().triggerSaveToSlot(i); }
    boolean loadFromSlot(int i) { return scr().triggerLoadFromSlot(i); }
    void showSlots() { scr().triggerShowSlots(); }

    // ===== R1219 / R1233 / R1827: 截图与 MP4/AAC/ZIP 录屏（已抽离至 Mp4RecorderHelper.java）=====
    private Button shotBtn = null;
    private Button drawerRecBtn = null;   // R1333: 抽屉里的独立录屏按钮
    private Mp4RecorderHelper recorder = null;

    private Mp4RecorderHelper recorder() {
        if (recorder == null) {
            recorder = new Mp4RecorderHelper(new Mp4RecorderHelper.Host() {
                @Override public int nativeScreenSize(int which) { return YActivity.nativeScreenSize(which); }
                @Override public int nativeGrabNv12(int which, byte[] dst, int tw, int th) { return YActivity.nativeGrabNv12(which, dst, tw, th); }
                @Override public boolean nativeGrabPixels(int which, short[] dst, int tw, int th) { return YActivity.nativeGrabPixels(which, dst, tw, th); }
                @Override public int nativeSampleRate() { return YActivity.nativeSampleRate(); }
                @Override public File recDir() { return YActivity.this.recDir(); }
                @Override public File getCacheDir() { return YActivity.this.getCacheDir(); }
                @Override public File getExternalFilesDir(String type) { return YActivity.this.getExternalFilesDir(type); }
                @Override public android.content.ContentResolver getContentResolver() { return YActivity.this.getContentResolver(); }
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public String t(String cn) { return YActivity.this.t(cn); }
                @Override public void toast(String m) { YActivity.this.toast(m); }
                @Override public void setShotBtnText(String text) { if (shotBtn != null) shotBtn.setText(text); }
                @Override public boolean isAaudioOn() { return audio().isAaudioOn(); }
                @Override public boolean isPreferAudioTrack() { return audio().isPreferAudioTrack(); }
                @Override public void setPreferAudioTrackAndRestartAudio(boolean prefer) {
                    audio().setPreferAudioTrackAndRestart(prefer);
                }
            });
        }
        return recorder;
    }

    private boolean isRecordingNow() { return recorder != null && recorder.isRecording(); }
    private void cycleRecQuality() { recorder().cycleRecQuality(); }
    private void takeScreenshot() { recorder().takeScreenshot(); }
    private void toggleRecording() { recorder().toggleRecording(); }
    private void stopMp4Recorder() { if (recorder != null) recorder.stopMp4Recorder(); }

    // ===== R1218: 倍速 =====
    private static final int[] SPEEDS = { 250, 500, 1000, 2000, 4000 };
    private int speedMilli = 1000;
    private Button speedBtn = null;
    private boolean fastHolding = false;
    private boolean skipSpeedClick = false;
    private final Runnable fastStart = new Runnable() {
        @Override public void run() {
            fastHolding = true;
            skipSpeedClick = true;
            nativeSetFastHold(true);
            if (speedBtn != null) speedBtn.setText("▶▶ 快进");
            scheduleRefreshRateSync();
        }
    };

    private static String speedLabel(int milli) {
        return DisplayOptionsHelper.fineSpeedLabel(milli);
    }

    private void setSpeed(int milli) {
        speedMilli = milli;
        if (!perGame().interceptSpeed(milli)) {
            nativeSetSpeed(milli);
            if (fpsShow) resetFpsHudAnchor(false);
            prefs.edit().putInt("emu.speed", milli).apply();
            if (speedBtn != null && !fastHolding) speedBtn.setText(speedLabel(milli));
            refreshFloatQuickLabels();
            if (drawerOpen) refillDrawer();
        }
        Log.i("YCore", "倍速 -> " + speedLabel(milli));
        scheduleRefreshRateSync();
    }

    private void cycleSpeed() {
        int idx = 0;
        for (int i = 0; i < SPEEDS.length; i++) {
            if (SPEEDS[i] == speedMilli) { idx = i; break; }
        }
        setSpeed(SPEEDS[(idx + 1) % SPEEDS.length]);
    }

    private void toast(String m) {
        android.widget.Toast.makeText(this, m, android.widget.Toast.LENGTH_SHORT).show();
    }

    // ===== R1215 / R1809 / R1828: 音频会话委托（已抽离至 AudioSessionHelper.java）=====
    private AudioSessionHelper audio() {
        if (audioSession == null) {
            audioSession = new AudioSessionHelper(new AudioSessionHelper.Host() {
                @Override public SharedPreferences prefs() { return prefs; }
                @Override public int nativeSampleRate() { return YActivity.nativeSampleRate(); }
                @Override public int nativePopAudio(short[] buf) { return YActivity.nativePopAudio(buf); }
                @Override public boolean nativeAudioStart(float vol, boolean muted) { return YActivity.nativeAudioStart(vol, muted); }
                @Override public void nativeAudioStop() { YActivity.nativeAudioStop(); }
                @Override public void nativeAudioSetGain(float vol, boolean muted) { YActivity.nativeAudioSetGain(vol, muted); }
                @Override public void onAudioSamples(short[] buf, int pairs) {
                    if (recorder != null) recorder.pushAudio(buf, pairs);
                }
            });
        }
        return audioSession;
    }

    private void startAudio() { audio().startAudio(); }
    private void stopAudio() { if (audioSession != null) audioSession.stopAudio(); }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (recorder != null) {
            recorder.onDestroyCleanup();
            if (recorder.hasActiveMp4()) stopMp4Recorder();   // R1233
        }
        if (fpsHandler != null) fpsHandler.removeCallbacks(fpsTick);
        if (startupIntroView != null) { startupIntroView.stop(); startupIntroView = null; }
        stopAutoSaveTimer();
        if (ndsToolsHelper != null) ndsToolsHelper.release();
        if (gamepadMgr != null) gamepadMgr.stopListening();
        stopAudio();      // R1215: 先停音频（会 join 播放线程），再停核
        nativeStop();
    }

    private String extList() {
        StringBuilder sb = new StringBuilder();
        for (int i = 0; i < EXTS.length; i++) {
            if (i > 0) sb.append(' ');
            sb.append(EXTS[i]);
        }
        return sb.toString();
    }

    private void showChooser() { showChooser(false); }

    private void showChooser(boolean force) {
        if (loaded && !force) return;   // ★ 已装载就别再弹（修'对话框压在上面'）
        chooserDialog();
    }

    private void chooserDialog() {
        final ThemePaletteHelper.Colors th = themeColors();
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        LibrarySlotsUi.showChooserDialog(this, th.dark, th.bg, th.fg, th.accent, extList(), tr,
                new LibrarySlotsUi.ChooserActions() {
                    @Override public void onPickFile() { pickFile(); }
                    @Override public void onSafFolderScan() { startSafFolderScan(false); }
                    @Override public void onLegacyScan() { startScan(); }
                });
    }

    private void alert(String title, String msg) {
        final ThemePaletteHelper.Colors th = themeColors();
        UiStyle.themedDialog(this, th.dark)
                .setTitle(title)
                .setView(DialogsHelper.makeMessageBody(this, th.dark, th.bg, th.fg, th.accent, msg))
                .setPositiveButton(t("知道了"), null)
                .show();
    }

    private void startScan() {
        if (Build.VERSION.SDK_INT >= 30 && !Environment.isExternalStorageManager()) {
            scanWanted = true;
            final ThemePaletteHelper.Colors th = themeColors();
            UiStyle.themedDialog(this, th.dark)
                    .setTitle(t("需要「所有文件访问」权限"))
                    .setView(DialogsHelper.makeMessageBody(this, th.dark, th.bg, th.fg, th.accent,
                            "Android 11 以后，扫描整机存储需要这个权限。\n\n"
                            + "点「去开启」会跳到系统设置，找到本应用并打开开关，然后返回即可继续扫描。"))
                    .setPositiveButton("去开启", new android.content.DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(android.content.DialogInterface d, int w) {
                            try {
                                Intent i = new Intent(Settings.ACTION_MANAGE_APP_ALL_FILES_ACCESS_PERMISSION);
                                i.setData(Uri.parse("package:" + getPackageName()));
                                startActivity(i);
                            } catch (Exception e) {
                                alert("打不开设置", "请到 设置 → 应用 → 权限 里手动开启");
                            }
                        }
                    })
                    .setNegativeButton("改用选择文件", new android.content.DialogInterface.OnClickListener() {
                        @Override
                        public void onClick(android.content.DialogInterface d, int w) {
                            scanWanted = false;
                            pickFile();
                        }
                    })
                    .show();
            return;
        }
        scanWanted = false;
        status.setText(t("正在扫描存储…"));
        new Thread(new Runnable() {
            @Override
            public void run() {
                final List<File> found = scanAll();
                runOnUiThread(new Runnable() {
                    @Override
                    public void run() {
                        status.setText("");
                        onScanDone(found);
                    }
                });
            }
        }).start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!inHomeMode) {
            // R1268: 恢复推进（若之前已装载核心）
            nativeSetPaused(false);
            scheduleRefreshRateSync();
            if (fpsShow) resetFpsHudAnchor(false);
            if (loaded && lastRom != null) {
                playSessionStartMs = System.currentTimeMillis();
                startAudio();   // R1268b: 有上次装载的 ROM 才恢复音频
                scheduleAutoSaveTimer();   // R1849: 恢复定时自动存档
            }
        } else if (homeLauncher != null) {
            homeLauncher.refresh();
        }
        if (gamepadMgr != null) gamepadMgr.startListening();
        // 从"所有文件访问"设置页返回：如果已授权且刚才想扫，就接着扫
        if (scanWanted && Build.VERSION.SDK_INT >= 30 && Environment.isExternalStorageManager()) {
            startScan();
        }
    }

    private List<File> scanAll() { return libStore().scanAll(); }

    private void onScanDone(List<File> found) {
        final ThemePaletteHelper.Colors th = themeColors();
        final LibrarySlotsUi.Translator tr = new LibrarySlotsUi.Translator() {
            @Override public String tr(String cn) { return t(cn); }
        };
        LibrarySlotsUi.showScanResults(this, th.dark, th.bg, th.fg, th.accent, found, extList(), tr,
                new LibrarySlotsUi.ScanActions() {
                    @Override public void onPickFile() { pickFile(); }
                    @Override public void onStartRom(String path, String name) { startRom(path, name); }
                });
    }

    private void pickFile() {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType("*/*");
        try {
            startActivityForResult(i, REQ_PICK);
        } catch (Exception e) {
            alert("打不开文件选择器", String.valueOf(e));
        }
    }

    private void startSafFolderScan(boolean forceRepick) {
        if (!forceRepick) {
            final String saved = prefs.getString("rom.treeUri", "");
            final Uri treeUri = SafRomScanner.parseUsableSavedTree(this, saved);
            if (treeUri != null) {
                runSafTreeScan(treeUri);
                return;
            }
        }
        if (!SafRomScanner.openFolderPicker(this)) {
            alert("打不开文件夹选择器", "当前系统不支持文件夹授权，请改用「选择文件导入」。");
        }
    }

    private void runSafTreeScan(final Uri treeUri) {
        status.setText(t("正在扫描文件夹…"));
        new Thread(new Runnable() {
            @Override public void run() {
                final List<SafRomScanner.Entry> entries = SafRomScanner.scanTree(
                        YActivity.this, treeUri, EXTS);
                String folderLbl = treeUri.getLastPathSegment();
                if (folderLbl == null || folderLbl.length() == 0) folderLbl = "已授权目录";
                final String finalLbl = folderLbl;
                runOnUiThread(new Runnable() {
                    @Override public void run() {
                        status.setText("");
                        final ThemePaletteHelper.Colors th = themeColors();
                        SafRomScanner.showTreeResultsDialog(
                                YActivity.this, th.dark, th.bg, th.fg, th.accent, finalLbl, entries,
                                new SafRomScanner.PickCallback() {
                                    @Override public void onEntrySelected(SafRomScanner.Entry entry) {
                                        importAndStartUri(entry.uri, entry.name, entry.size, treeUri, entry);
                                    }
                                    @Override public void onRepickFolder() {
                                        startSafFolderScan(true);
                                    }
                                });
                    }
                });
            }
        }, "y-saf-scan").start();
    }

    private void importAndStartUri(final Uri uri, final String hintName, final long expectedSize) {
        importAndStartUri(uri, hintName, expectedSize, null, null);
    }

    private void importAndStartUri(final Uri uri, final String hintName, final long expectedSize,
                                   final Uri tree, final SafRomScanner.Entry entry) {
        status.setText(t("正在导入卡带…"));
        new Thread(new Runnable() {
            @Override public void run() {
                try {
                    String disp = (hintName != null && hintName.trim().length() > 0)
                            ? hintName.trim() : SafRomScanner.resolveDisplayName(YActivity.this, uri);
                    boolean discSet = SafRomScanner.isDiscDescriptor(disp);
                    if (discSet && tree == null) {
                        runOnUiThread(new Runnable() {
                            @Override public void run() {
                                status.setText("");
                                toast(t("请选择包含光盘和轨道的文件夹，然后点选列表或 CUE 文件"));
                                startSafFolderScan(false);
                            }
                        });
                        return;
                    }
                    String safeName = disp;
                    try {
                        String sn = nativeSanitizeImportName(disp);
                        if (sn != null && sn.length() > 0) safeName = sn;
                    } catch (Throwable ignored) {}
                    final SafRomScanner.ImportedRom res = discSet
                            ? SafRomScanner.importDiscSet(YActivity.this, tree, entry)
                            : SafRomScanner.importUriToPersistentStorage(
                            YActivity.this, uri, disp, expectedSize, safeName);
                    runOnUiThread(new Runnable() {
                        @Override public void run() {
                            startRom(res.path, res.displayName);
                        }
                    });
                } catch (final Throwable e) {
                    runOnUiThread(new Runnable() {
                        @Override public void run() {
                            status.setText("");
                            showFriendlyLoadError(hintName != null ? hintName : String.valueOf(uri),
                                    "", String.valueOf(e));
                        }
                    });
                }
            }
        }, "y-rom-import").start();
    }

    private void showFriendlyLoadError(String display, String romPath, String rawErr) {
        String[] diag4 = null;
        try { diag4 = nativeDiagnoseError(rawErr != null ? rawErr : "", romPath != null ? romPath : ""); }
        catch (Throwable ignored) {}
        final ThemePaletteHelper.Colors th = themeColors();
        SafRomScanner.showLoadErrorDialog(this, th.dark, th.bg, th.fg, th.accent, display, diag4, rawErr,
                new SafRomScanner.ErrorActionCallback() {
                    @Override public void onPickFile() { pickFile(); }
                    @Override public void onScanFolder() { startSafFolderScan(false); }
                });
    }

    @Override
    protected void onActivityResult(int req, int res, Intent data) {
        super.onActivityResult(req, res, data);
        if (res != RESULT_OK || data == null || data.getData() == null) return;
        Uri u = data.getData();
        if (req == SafRomScanner.REQ_TREE) {
            Uri persisted = SafRomScanner.persistTreePermission(this, u);
            if (persisted != null) {
                prefs.edit().putString("rom.treeUri", persisted.toString()).apply();
                runSafTreeScan(persisted);
            }
            return;
        }
        if (req == BackupRestoreHelper.REQ_BACKUP_CREATE) {
            backup().handleExportUri(u);
            return;
        }
        if (req == BackupRestoreHelper.REQ_BACKUP_RESTORE) {
            backup().handleRestoreUri(u);
            return;
        }
        if (req == CheatDbHelper.REQ_CHEAT_DB_IMPORT) {
            cheatDb().handleImportUri(u);
            return;
        }
        if (req == BiosManagerHelper.REQ_BIOS_IMPORT) {
            biosMgr().handleImportUri(u);
            return;
        }
        if (req == AdvancedControlsHelper.REQ_IMPORT_SKIN
                || req == AdvancedControlsHelper.REQ_IMPORT_BEZEL) {
            advControls().handleImageImportUri(req, u);
            return;
        }
        if (req == HomeLauncherView.REQ_IMPORT_COVER) {
            if (homeLauncher != null) homeLauncher.handleCoverImportUri(u);
            return;
        }
        if (req != REQ_PICK) return;
        importAndStartUri(u, null, -1L);
    }

    private void startRom(String path, String display) {
        Log.i("YCore", "start rom: " + path);
        flushPlaySession();
        exitHomeLauncher();               // R1847: 退出选游戏大厅，切入对应模拟器界面
        perGame().clearActiveSession();   // R1837: 先清空旧会话，防装载初始化污染上一款游戏的 .cfg
        scr().clearUndoSnapshot();        // R1838: 换卡带清空上次读档撤销快照，防止跨游戏误恢复
        if (memSearchHelper != null) memSearchHelper.onRomSwitched();   // R1842: 换卡带重置搜索器 UI 计数
        lastDisplay = (display != null) ? display : "";
        status.setText(display);
        loaded = true;
        try { if (shown != null) { shown.dismiss(); shown = null; } } catch (Throwable ignored) {}
        changeBtn.setVisibility(View.VISIBLE);
        lastRom = path;
        prefs.edit().putString("lastRom", path).putInt("layout", layoutMode).apply();
        nativeSetLayout(layoutMode);
        nativeSetShader(prefs.getInt("gpu.shader", 0));
        try {
            nativeSetLcdColor(prefs.getBoolean("gpu.lcdColor", false));
            nativeSetPsxScale(clampPsxScale(prefs.getInt("gpu.psxScale", 1)));
            nativeSetVbPalette(clampVbPalette(prefs.getInt("gpu.vbPal", 0)));
        } catch (Throwable ignored) { }
        nativeStart(path);
        if (fpsShow) resetFpsHudAnchor(true);
        String loadErr = null;
        try { loadErr = nativeLastError(); } catch (Throwable ignored) {}
        if (loadErr != null && loadErr.length() > 0) {
            loaded = false;
            enterHomeLauncher(false);
            status.setText(t("装载失败：") + loadErr);
            showFriendlyLoadError(display, path, loadErr);
            return;
        }
        libUpsert(path, display);   // R1221: 装载成功即入库
        // R1227b: 引导第 0 步完成 → 接第 1 步（校准）
        if (!prefs.getBoolean("onboard.done", false) && onboardStep == 0) {
            onboardStep = 1;
            showOnboardStep();
        }
        // R1807: 切核前先停旧 AudioTrack，避免 NDS(32768Hz) 切 GBA/NES(44100Hz) 后音调变慢
        stopAudio();
        startAudio();     // R1215: 音频独立于画面，失败不影响游戏
        setSpeed(prefs.getInt("emu.speed", 1000));   // R1218: 恢复倍速
        applyCheatsByName();   // R1217: 按名字回放已启用的金手指
        restoreRewindFromPrefs();   // R1265: 恢复倒带开关（必须在 nativeStart 之后）
        checkCrashOnStart();     // R1270: 上次崩溃过就提示（只提示一次）
        int cnt = nativeScreenCount();
        screenBtn.setVisibility(cnt > 1 ? View.VISIBLE : View.GONE);
        screenBtn.setText(t("屏·上下"));
        if (pad != null) pad.refreshCoreProfile();   // R1819: 装载新核后同步分机种手柄与连发配置
        if (miniKbd != null && pad != null) miniKbd.onCoreChanged(pad.profile.isMicroComputer);   // R1820: 微机核自动显 KB 唤醒胶囊
        // R1837: 加载并生效本游戏独立配置（若未开启则自动沿用全局配置）
        String coreNow = "";
        try { coreNow = nativeCoreName(); } catch (Throwable ignored) { }
        perGame().loadForRom(path, display, coreNow);
        scr().setCurrentGameKey(perGame().currentKey());   // R1849: 绑定每款游戏专属自动存档槽
        applyEffectiveGameSettings();
        ndsTools().onRomStarted();   // R1839: 复位合盖/吹麦并应用实时时钟+自定义 RTC 偏移
        cheatDb().autoMatchOnRomStart();   // R1843: 自动载入已导离线金手指库并按 4 字码匹配
        if (advControlsHelper != null) advControlsHelper.resetRuntimeOnRomSwitch();   // R1844: 换游戏停开关锁连发
        playSessionStartMs = System.currentTimeMillis();   // R1847: 开始累计本局游玩时长
        if (prefs.getBoolean("save.autoResume", false) && scr().hasAutoSlot()) {
            if (scr().triggerLoadAutoSlot()) {
                toast(t("已自动续档（自动存档）"));
            }
        }
        scheduleAutoSaveTimer();   // R1849: 启动定时自动存档
    }

    // R1857: 探测屏幕是否支持 >=110Hz 高刷，作为 1x 原速 120 帧的智能默认值
    @SuppressWarnings("deprecation")
    private boolean detectHighRefreshDevice() {
        try {
            if (android.os.Build.VERSION.SDK_INT >= 23) {
                android.view.Display d = (android.os.Build.VERSION.SDK_INT >= 30)
                        ? getDisplay()
                        : getWindowManager().getDefaultDisplay();
                if (d != null) {
                    android.view.Display.Mode[] modes = d.getSupportedModes();
                    if (modes != null) {
                        for (android.view.Display.Mode m : modes) {
                            if (m.getRefreshRate() >= 110.0f) return true;
                        }
                    }
                }
            }
        } catch (Throwable ignored) { }
        return false;
    }

    // R1857: 立即并在弹窗退场后复申面板刷新率，避免从 2x/4x 切回 1x 时被对话框焦点挡掉
    private final Runnable refreshRateRetry = new Runnable() {
        @Override public void run() {
            if (!inHomeMode && !isFinishing()) {
                requestHighRefreshRate(surfaceView != null ? surfaceView.getHolder().getSurface() : null);
            }
        }
    };

    private void scheduleRefreshRateSync() {
        requestHighRefreshRate(surfaceView != null ? surfaceView.getHolder().getSurface() : null);
        if (surfaceView != null) {
            surfaceView.removeCallbacks(refreshRateRetry);
            surfaceView.postDelayed(refreshRateRetry, 220L);
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus && !inHomeMode) {
            requestHighRefreshRate(surfaceView != null ? surfaceView.getHolder().getSurface() : null);
        }
    }

    // R1857: 动态面板刷新率切换 —— 1x 硬件插帧锁定最高 120Hz (FIXED_SOURCE + ALWAYS)，快进倍速稳锁 60Hz
    @SuppressWarnings("deprecation")
    private void requestHighRefreshRate(android.view.Surface surf) {
        final boolean want120 = (speedMilli == 1000 && !fastHolding && effectiveSmooth120());
        float targetHz = 60.0f;
        try {
            if (android.os.Build.VERSION.SDK_INT >= 23 && getWindow() != null) {
                android.view.Display d = (android.os.Build.VERSION.SDK_INT >= 30)
                        ? getDisplay()
                        : getWindowManager().getDefaultDisplay();
                if (d != null) {
                    android.view.Display.Mode cur = d.getMode();
                    android.view.Display.Mode[] modes = d.getSupportedModes();
                    android.view.Display.Mode bestHigh = cur;
                    android.view.Display.Mode best60 = null;
                    if (cur != null && modes != null) {
                        for (android.view.Display.Mode m : modes) {
                            if (m.getPhysicalWidth() != cur.getPhysicalWidth()
                                    || m.getPhysicalHeight() != cur.getPhysicalHeight()) continue;
                            if (m.getRefreshRate() > bestHigh.getRefreshRate() + 0.5f) {
                                bestHigh = m;
                            }
                            if (Math.abs(m.getRefreshRate() - 60.0f) < 2.0f) {
                                best60 = m;
                            }
                        }
                    }
                    final android.view.Display.Mode chosen = want120 ? bestHigh : (best60 != null ? best60 : cur);
                    if (chosen != null) {
                        targetHz = want120 ? chosen.getRefreshRate() : 60.0f;
                        android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
                        if (lp.preferredDisplayModeId != chosen.getModeId()
                                || Math.abs(lp.preferredRefreshRate - targetHz) > 0.5f) {
                            lp.preferredDisplayModeId = chosen.getModeId();
                            lp.preferredRefreshRate = targetHz;
                            getWindow().setAttributes(lp);
                            Log.i("YCore", "显示刷新率模式切换: target=" + targetHz + "Hz (modeId=" + chosen.getModeId()
                                    + ", want120=" + want120 + ")");
                        }
                    }
                }
            }
        } catch (Throwable ignored) { }
        try {
            if (surf != null && android.os.Build.VERSION.SDK_INT >= 30 && surf.isValid()) {
                final float reqHz = want120 ? targetHz : 60.0f;
                final int compat = want120 ? 1 : 0;
                if (android.os.Build.VERSION.SDK_INT >= 31) {
                    final int strat = want120 ? 1 : 0;
                    java.lang.reflect.Method m3 = android.view.Surface.class.getMethod(
                            "setFrameRate", float.class, int.class, int.class);
                    m3.invoke(surf, reqHz, compat, strat);
                    Log.i("YCore", "Surface.setFrameRate(" + reqHz + "Hz, compat=" + compat + ", strat=" + strat + ")");
                } else {
                    java.lang.reflect.Method m2 = android.view.Surface.class.getMethod(
                            "setFrameRate", float.class, int.class);
                    m2.invoke(surf, reqHz, compat);
                    Log.i("YCore", "Surface.setFrameRate(" + reqHz + "Hz, compat=" + compat + ")");
                }
            }
        } catch (Throwable ignored) { }
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        requestHighRefreshRate(holder.getSurface());
        nativeSetSurface(holder.getSurface(), surfaceView.getWidth(), surfaceView.getHeight());
        // ★ 不再在 surfaceCreated 里直接弹框：等 1.2 秒，如果这期间没有装载 ROM 才弹。
        //   原因：surfaceCreated 可能触发多次，且"从打开方式进来"与"继续上次"会互相打断。
        // 不再在这里弹框（改到 onCreate 末尾，且已装载就不弹）
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int fmt, int w, int h) {
        nativeSetSurface(holder.getSurface(), w, h);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        nativeReleaseSurface();
    }

    // R1276: 多窗口（分屏/自由窗口）—— configChanges 已防重建，这里补布局重算
    @Override
    public void onMultiWindowModeChanged(boolean inMultiWindow, android.content.res.Configuration cfg) {
        super.onMultiWindowModeChanged(inMultiWindow, cfg);
        // 抽屉高度是屏高的 72%，分屏/横竖屏切换后必须重算，否则会溢出
        if (drawerScroll != null) updateDrawerBounds();
        if (pad != null) pad.invalidate();   // 按键半径按尺寸算，需重绘
        Log.i("YCore", "多窗口模式：" + inMultiWindow);
    }

    private void flushBatteryChecked(String scene) {
        try {
            final int st = nativeFlushBatteryStatus();
            if (st == 4) {
                Log.e("YCore", "[" + scene + "] battery save write failed; dirty flag preserved for retry");
            } else if (st == 5) {
                Log.e("YCore", "[" + scene + "] battery save source corrupt/empty; refused overwrite to protect file");
            }
        } catch (Throwable ignored) { }
    }

    protected void onPause() {
        super.onPause();
        if (speedBtn != null) speedBtn.removeCallbacks(fastStart);
        if (fastHolding) {
            fastHolding = false;
            nativeSetFastHold(false);
            speedBtn.setText(speedLabel(speedMilli));
        }
        // R1268: **不再 nativeStop()** —— 那会 yeng::Unload() 把游戏卸掉，回来是黑屏。
        //   只暂停推进，线程与核心状态全部保留。
        flushPlaySession();
        stopAutoSaveTimer();
        nativeSetPaused(true);
        if (loaded && !inHomeMode) {
            flushBatteryChecked("on-pause");
            if (perGame().effectiveAutoSaveOnPause()) {
                try { scr().triggerSaveAutoSlot(); } catch (Throwable ignored) { }
            }
        }
        if (gamepadMgr != null) gamepadMgr.stopListening();
        stopAudio();
    }

    // ================= 虚拟按键 + 触屏（R1833 已抽离为顶层独立模块 PadView.java）=================
}
