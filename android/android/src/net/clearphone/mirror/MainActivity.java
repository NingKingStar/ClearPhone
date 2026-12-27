package net.clearphone.mirror;

import android.app.Activity;
import android.app.Dialog;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.DialogInterface;
import android.content.Intent;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.media.projection.MediaProjectionManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.PersistableBundle;
import android.os.SystemClock;
import android.provider.Settings;
import android.text.InputFilter;
import android.text.InputType;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.StyleSpan;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputMethodManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.Space;
import android.widget.Switch;
import android.widget.TextView;

import java.util.Locale;
import java.util.List;
import java.util.ArrayList;

/**
 * Local-only ClearPhone control surface. The UI deliberately uses platform
 * widgets and leaves all pairing, TLS, projection and touch rules in
 * MirrorService and TouchService.
 */
public final class MainActivity extends Activity {
    private static final int SCREEN = 71;
    private static final int SCREEN_REVERSE = 72;
    private static final int SCAN_PC = 73;
    private static final int RESUME_SCREEN = 74;
    private static final int SHARE_NOTIFICATIONS = 75;

    private static final int BG = PlatinumUi.BG;
    private static final int SHELL = PlatinumUi.SHELL;
    private static final int SHELF = PlatinumUi.SHELF;
    private static final int SURFACE = PlatinumUi.SURFACE;
    private static final int LIGHT = PlatinumUi.LIGHT;
    private static final int RECESS = PlatinumUi.RECESS;
    private static final int INK = PlatinumUi.INK;
    private static final int MUTED = PlatinumUi.MUTED;
    private static final int FAINT = PlatinumUi.FAINT;
    private static final int HAIR = PlatinumUi.HAIR;
    private static final int HAIR_STRONG = PlatinumUi.HAIR_STRONG;
    private static final int GRAPHITE = PlatinumUi.GRAPHITE;
    private static final int COPPER = PlatinumUi.COPPER;
    private static final int COPPER_SOFT = PlatinumUi.COPPER_SOFT;
    private static final int COPPER_BORDER = PlatinumUi.COPPER_BORDER;
    private static final int GREEN = PlatinumUi.GREEN;
    private static final int GREEN_SOFT = PlatinumUi.GREEN_SOFT;
    private static final int RED = PlatinumUi.RED;
    private static final int RED_SOFT = PlatinumUi.RED_SOFT;
    private static final int RED_BORDER = PlatinumUi.RED_BORDER;
    private static final int ON_DARK = PlatinumUi.ON_DARK;
    private static final int ON_DARK_MUTED = PlatinumUi.ON_DARK_MUTED;

    private static final int BUTTON_PRIMARY = PlatinumUi.BUTTON_PRIMARY;
    private static final int BUTTON_SECONDARY = PlatinumUi.BUTTON_SECONDARY;
    private static final int BUTTON_DANGER = PlatinumUi.BUTTON_DANGER;
    private static final int BUTTON_GHOST = PlatinumUi.BUTTON_GHOST;

    private static final String CLIP_MARKER = "net.clearphone.mirror.invitation";
    private static final String[] QUALITIES = {"native", "1080p", "720p"};
    private static final String[] QUALITY_LABELS = {"原始", "1080p", "720p"};
    private static final int[] FRAMES = {120, 60, 30};

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final Runnable refresh = new Runnable() {
        @Override public void run() {
            draw();
            if (refreshing) ui.postDelayed(this, 340);
        }
    };

    private LinearLayout homeView;
    private LinearLayout shareView;
    private TextView homeStatus;
    private TextView shareStatus;
    private TextView shareTitle;
    private TextView shareTimer;
    private TextView shareTimerNote;
    private TextView shareState;
    private TextView shareQuality;
    private TextView shareCap;
    private TextView shareTransport;
    private TextView shareTls;
    private TextView certificate;
    private TextView shareDiagnostic;
    private TextView stateView;
    private TextView accessibilityView;
    private TextView accessibilityShareView;
    private TextView diagnosticsView;
    private TextView preparingView;
    private TextView ipView;
    private Button resumeCapture;
    private Button scanButton;
    private LinearLayout nearbyList;
    private TextView nearbyStatus;
    private ImageView nearbyRefresh;
    private boolean findingNearby;
    private boolean wasSharing;
    private int nearbyGeneration;
    private String presence = LanDiscovery.newRequestId();
    private boolean unlocked() {
        android.app.KeyguardManager lock = getSystemService(android.app.KeyguardManager.class);
        android.os.PowerManager power = getSystemService(android.os.PowerManager.class);
        return lock != null && power != null && power.isInteractive()
                && !lock.isDeviceLocked() && !lock.isKeyguardLocked();
    }
    private LanDiscovery.Request nearbyRequest;
    private Dialog nearbyDialog;
    private Dialog computerCodeDialog;
    private Dialog cp02Dialog;
    private Dialog settingsDialog;
    private Button nearbyPrimary;
    private Button nearbyClose;
    private TextView nearbySheetStatus;
    private String nearbyApprovedCode;
    private boolean nearbyDismissing;
    private LanDiscovery.Device nearbyDevice;
    private LinearLayout shareNotice;
    private LinearLayout touchTile;
    private LinearLayout audioTile;
    private TextView touchTitle;
    private TextView touchSubtitle;
    private TextView audioTitle;
    private TextView audioSubtitle;
    private TextView audioHint;
    private TextView accessibilityAction;
    private PlatinumUi.RingStage ringStage;
    private PlatinumUi.AudioBars audioBars;
    private TextView cp02CodeView;
    private View accessStatusDot;
    private final Runnable nearbyRefreshTask = () -> refreshNearby();
    private Button pasteButton;
    private Button createButton;
    private Button connectButton;
    private Button stopButton, directAction, directReject;
    private String directState = "";
    private boolean directBusy() {
        String state = DirectBridge.current();
        return !state.isEmpty() && !"idle".equals(state);
    }
    private Button enableNotifications;
    private LinearLayout pastePanel;
    private EditText pairField;
    private Switch controlSwitch;
    private Switch shareControlSwitch,audioSwitch;
    private MirrorService pendingAudio;
    private final Button[] qualityButtons = new Button[QUALITIES.length];
    private final Button[] frameButtons = new Button[FRAMES.length];

    private boolean preparing;
    private boolean cp02Continuing;
    private int tileStyleState = -1;
    private boolean createLabelPreparing;
    private int accessDotState = -1;
    private int shareStatusStyleState = -1;
    private boolean refreshing;
    private boolean syncingControl;
    private long resumeTicket;
    private String invitation;
    private String clipboardCleanup;
    private String pendingCode;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        int lights = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR;
        if (Build.VERSION.SDK_INT >= 26) lights |= View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
        getWindow().getDecorView().setSystemUiVisibility(lights);

        LinearLayout shell = new LinearLayout(this);
        shell.setOrientation(LinearLayout.VERTICAL);
        shell.setBackgroundColor(BG);
        shell.setOnApplyWindowInsetsListener((view, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets bars = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            }
            return insets;
        });
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        scroll.setBackgroundColor(BG);
        scroll.setClipToPadding(false);
        LinearLayout content = new LinearLayout(this);
        content.setOrientation(LinearLayout.VERTICAL);
        content.setPadding(dp(20), dp(14), dp(20), dp(36));
        scroll.addView(content, new ScrollView.LayoutParams(-1, -2));
        shell.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        stopButton = button("断开连接", BUTTON_DANGER);
        stopButton.setOnClickListener(view -> MirrorService.stopSharing());
        LinearLayout.LayoutParams stopParams = new LinearLayout.LayoutParams(-1, -2);
        stopParams.setMargins(dp(20), dp(8), dp(20), dp(12));
        shell.addView(stopButton, stopParams);
        setContentView(shell);

        homeView = new LinearLayout(this);
        homeView.setOrientation(LinearLayout.VERTICAL);
        content.addView(homeView, new LinearLayout.LayoutParams(-1, -2));
        buildHome();

        shareView = new LinearLayout(this);
        shareView.setOrientation(LinearLayout.VERTICAL);
        shareView.setVisibility(View.GONE);
        content.addView(shareView, new LinearLayout.LayoutParams(-1, -2));
        buildSharing();
        draw();
    }

    private void buildHome() {
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.addView(new PlatinumUi.BrandMark(this, INK),
                new LinearLayout.LayoutParams(dp(30), dp(30)));
        TextView brand = text("轻投屏", 22, INK, true);
        LinearLayout.LayoutParams brandParams = new LinearLayout.LayoutParams(-2, -2);
        brandParams.leftMargin = dp(9);
        header.addView(brand, brandParams);
        TextView version = pill("0.14.1", LIGHT, FAINT);
        version.setTextSize(9);
        version.setPadding(dp(7), dp(3), dp(7), dp(3));
        LinearLayout.LayoutParams versionParams = new LinearLayout.LayoutParams(-2, -2);
        versionParams.leftMargin = dp(8);
        header.addView(version, versionParams);
        header.addView(new Space(this), new LinearLayout.LayoutParams(0, 1, 1));
        ImageView settings = iconButton(PlatinumUi.GlyphDrawable.GEAR,
                "设置、画质与诊断", INK, SURFACE, HAIR);
        settings.setOnClickListener(view -> showSettingsSheet());
        header.addView(settings, new LinearLayout.LayoutParams(dp(42), dp(42)));
        add(homeView, header, 0, 0);

        LinearLayout meta = new LinearLayout(this);
        meta.setGravity(Gravity.CENTER_VERTICAL);
        ipView = mono("正在读取本机地址…", 11, FAINT);
        meta.addView(ipView, new LinearLayout.LayoutParams(0, -2, 1));
        homeStatus = text("本机待连接", 11, MUTED, true);
        meta.addView(homeStatus);
        add(homeView, meta, 6, 2);
        Button pc = button("电脑直控    ·    观看或操作电脑", BUTTON_SECONDARY);
        pc.setOnClickListener(v -> startActivity(new Intent(this, PcActivity.class)));
        add(homeView, pc, 10, 0);
        directAction = button("ADB 直控", BUTTON_PRIMARY);
        directReject = button("拒绝直控", BUTTON_DANGER);
        directAction.setOnClickListener(view -> {
            DirectBridge.choose(directState, true);
            draw();
        });
        directReject.setOnClickListener(view -> {
            DirectBridge.choose(directState, false);
            draw();
        });
        add(homeView, directAction, 6, 0);
        add(homeView, directReject, 6, 0);

        LinearLayout shelf = new LinearLayout(this);
        shelf.setOrientation(LinearLayout.VERTICAL);
        shelf.setPadding(dp(15), dp(15), dp(15), dp(14));
        shelf.setBackground(round(SHELF, 24, HAIR));

        LinearLayout shelfHeader = new LinearLayout(this);
        shelfHeader.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout shelfCopy = new LinearLayout(this);
        shelfCopy.setOrientation(LinearLayout.VERTICAL);
        shelfCopy.addView(section("NEARBY"), new LinearLayout.LayoutParams(-1, -2));
        shelfCopy.addView(text("附近可直连电脑", 17, INK, true),
                new LinearLayout.LayoutParams(-1, -2));
        shelfHeader.addView(shelfCopy, new LinearLayout.LayoutParams(0, -2, 1));
        nearbyRefresh = iconButton(PlatinumUi.GlyphDrawable.REFRESH,
                "刷新附近电脑", INK, SURFACE, HAIR);
        nearbyRefresh.setOnClickListener(view -> refreshNearby());
        shelfHeader.addView(nearbyRefresh, new LinearLayout.LayoutParams(dp(40), dp(40)));
        add(shelf, shelfHeader, 0, 0);

        nearbyStatus = text("正在查找同一 Wi‑Fi 下的电脑…", 11, FAINT, false);
        nearbyStatus.setPadding(dp(2), dp(7), dp(2), 0);
        add(shelf, nearbyStatus, 0, 0);
        nearbyList = new LinearLayout(this);
        nearbyList.setOrientation(LinearLayout.VERTICAL);
        add(shelf, nearbyList, 2, 0);
        add(homeView, shelf, 16, 0);

        preparingView = text("", 12, MUTED, false);
        preparingView.setGravity(Gravity.CENTER);
        preparingView.setPadding(dp(12), dp(10), dp(12), dp(10));
        preparingView.setBackground(round(LIGHT, 14, HAIR));
        preparingView.setVisibility(View.GONE);
        add(homeView, preparingView, 10, 0);

        LinearLayout perms = card(14, SURFACE, HAIR_STRONG, 22);
        add(homeView, perms, 14, 0);

        LinearLayout controlCapsule = new LinearLayout(this);
        controlCapsule.setGravity(Gravity.CENTER_VERTICAL);
        controlCapsule.setPadding(dp(13), dp(10), dp(12), dp(10));
        controlCapsule.setBackground(round(LIGHT, 17, 0));
        ImageView touchIcon = glyphImage(PlatinumUi.GlyphDrawable.TOUCH, INK);
        controlCapsule.addView(touchIcon, new LinearLayout.LayoutParams(dp(24), dp(24)));
        LinearLayout controlCopy = new LinearLayout(this);
        controlCopy.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams controlCopyParams = new LinearLayout.LayoutParams(0, -2, 1);
        controlCopyParams.leftMargin = dp(10);
        controlCopy.addView(text("共享期间允许单指触控", 14, INK, true),
                new LinearLayout.LayoutParams(-1, -2));
        controlCopy.addView(text("仅画面可见且未锁屏时生效", 11, FAINT, false),
                new LinearLayout.LayoutParams(-1, -2));
        controlCapsule.addView(controlCopy, controlCopyParams);
        controlSwitch = new Switch(this);
        styleSwitch(controlSwitch, false);
        controlSwitch.setOnCheckedChangeListener((button, checked) -> {
            if (!syncingControl) {
                MirrorService.setControlPreference(this, checked);
                draw();
            }
        });
        controlCapsule.addView(controlSwitch);
        add(perms, controlCapsule, 0, 0);

        LinearLayout accessCapsule = new LinearLayout(this);
        accessCapsule.setGravity(Gravity.CENTER_VERTICAL);
        accessCapsule.setPadding(dp(13), dp(10), dp(8), dp(10));
        accessCapsule.setBackground(round(LIGHT, 17, 0));
        accessStatusDot = new View(this);
        accessStatusDot.setBackground(circle(GREEN));
        LinearLayout.LayoutParams dotParams = new LinearLayout.LayoutParams(dp(7), dp(7));
        dotParams.leftMargin = dp(4);
        dotParams.rightMargin = dp(7);
        accessCapsule.addView(accessStatusDot, dotParams);
        LinearLayout accessCopy = new LinearLayout(this);
        accessCopy.setOrientation(LinearLayout.VERTICAL);
        accessCopy.addView(text("无障碍服务「轻投屏触控」", 13, INK, true),
                new LinearLayout.LayoutParams(-1, -2));
        accessibilityView = text("", 11, MUTED, false);
        accessibilityView.setMaxLines(2);
        accessCopy.addView(accessibilityView, new LinearLayout.LayoutParams(-1, -2));
        accessCapsule.addView(accessCopy, new LinearLayout.LayoutParams(0, -2, 1));
        accessibilityAction = button("设置", BUTTON_SECONDARY);
        accessibilityAction.setTextSize(12);
        accessibilityAction.setMinHeight(dp(36));
        accessibilityAction.setMinimumHeight(dp(36));
        accessibilityAction.setPadding(dp(10), 0, dp(10), 0);
        accessibilityAction.setOnClickListener(view -> promptAccessibility());
        accessCapsule.addView(accessibilityAction, new LinearLayout.LayoutParams(dp(58), dp(36)));
        accessCapsule.setOnClickListener(view -> promptAccessibility());
        add(perms, accessCapsule, 8, 0);

        stateView = text("", 12, MUTED, false);
        stateView.setLineSpacing(dp(3), 1f);
        stateView.setPadding(dp(14), dp(11), dp(14), dp(11));
        stateView.setBackground(round(LIGHT, 15, HAIR));
        stateView.setVisibility(View.GONE);
        add(homeView, stateView, 10, 0);

        LinearLayout island = new LinearLayout(this);
        island.setOrientation(LinearLayout.HORIZONTAL);
        island.setPadding(dp(6), dp(6), dp(6), dp(6));
        island.setBackground(round(SURFACE, 22, HAIR_STRONG));
        scanButton = islandButton("扫码连接", "电脑二维码", PlatinumUi.GlyphDrawable.SCAN);
        scanButton.setOnClickListener(view -> {
            if (!MirrorService.active) {
                startActivityForResult(new Intent(this, PairScanActivity.class), SCAN_PC);
            }
        });
        pasteButton = islandButton("粘贴电脑码", "CP03R", PlatinumUi.GlyphDrawable.PASTE);
        pasteButton.setOnClickListener(view -> revealComputerCode());
        createButton = islandButton("手机出码", "CP02", PlatinumUi.GlyphDrawable.PHONE);
        createButton.setOnClickListener(view -> generateAndShare());
        addSegment(island, scanButton, 0);
        addSegment(island, pasteButton, 1);
        addSegment(island, createButton, 2);
        scanButton.getLayoutParams().height = dp(68);
        pasteButton.getLayoutParams().height = dp(68);
        createButton.getLayoutParams().height = dp(68);
        add(homeView, island, 14, 0);

        TextView footer = text("仅本地网络 · 配对码不保存 · 零云端", 10, FAINT, false);
        footer.setGravity(Gravity.CENTER);
        add(homeView, footer, 14, 0);
    }

    private void buildSharing() {
        LinearLayout header = new LinearLayout(this);
        header.setGravity(Gravity.CENTER_VERTICAL);
        header.addView(new PlatinumUi.BrandMark(this, INK),
                new LinearLayout.LayoutParams(dp(28), dp(28)));
        TextView brand = text("轻投屏", 20, INK, true);
        LinearLayout.LayoutParams brandParams = new LinearLayout.LayoutParams(-2, -2);
        brandParams.leftMargin = dp(9);
        header.addView(brand, brandParams);
        header.addView(new Space(this), new LinearLayout.LayoutParams(0, 1, 1));
        shareStatus = pill("● 准备中", LIGHT, MUTED);
        header.addView(shareStatus);
        add(shareView, header, 0, 0);

        LinearLayout session = new LinearLayout(this);
        session.setOrientation(LinearLayout.VERTICAL);
        session.setGravity(Gravity.CENTER_HORIZONTAL);
        session.setBackground(round(SURFACE, 26, HAIR_STRONG));
        session.setPadding(dp(16), dp(8), dp(16), dp(20));
        add(shareView, session, 16, 0);

        FrameLayout ringWrap = new FrameLayout(this);
        ringStage = new PlatinumUi.RingStage(this);
        ringStage.setContentDescription("本地屏幕共享中");
        ringWrap.addView(ringStage, new FrameLayout.LayoutParams(dp(204), dp(204), Gravity.CENTER));
        LinearLayout timerCopy = new LinearLayout(this);
        timerCopy.setOrientation(LinearLayout.VERTICAL);
        timerCopy.setGravity(Gravity.CENTER);
        shareTimer = mono("00:00:00", 28, INK);
        shareTimer.setGravity(Gravity.CENTER);
        shareTimer.setIncludeFontPadding(false);
        timerCopy.addView(shareTimer, new LinearLayout.LayoutParams(-2, -2));
        shareTimerNote = text("正在建立安全连接", 11, FAINT, false);
        shareTimerNote.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams noteParams = new LinearLayout.LayoutParams(-2, -2);
        noteParams.topMargin = dp(3);
        timerCopy.addView(shareTimerNote, noteParams);
        ringWrap.addView(timerCopy, new FrameLayout.LayoutParams(-2, -2, Gravity.CENTER));
        session.addView(ringWrap, new LinearLayout.LayoutParams(-1, dp(236)));

        shareTitle = text("正在连接", 16, INK, true);
        shareTitle.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams titleParams = add(session, shareTitle, 0, 18);
        titleParams.gravity = Gravity.CENTER;
        TextView stageHint = text("仅本地局域网加密传输，不经过云端", 11, FAINT, false);
        stageHint.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams hintParams = add(session, stageHint, 4, 18);
        hintParams.gravity = Gravity.CENTER;

        shareNotice = new LinearLayout(this);
        shareNotice.setOrientation(LinearLayout.VERTICAL);
        shareNotice.setPadding(dp(15), dp(14), dp(15), dp(14));
        shareNotice.setBackground(round(COPPER_SOFT, 19, COPPER_BORDER));
        LinearLayout noticeHeader = new LinearLayout(this);
        noticeHeader.setGravity(Gravity.CENTER_VERTICAL);
        ImageView warningIcon = glyphImage(PlatinumUi.GlyphDrawable.WARNING, COPPER);
        noticeHeader.addView(warningIcon, new LinearLayout.LayoutParams(dp(20), dp(20)));
        TextView noticeTitle = text("本次共享需要注意", 13, COPPER, true);
        LinearLayout.LayoutParams noticeTitleParams = new LinearLayout.LayoutParams(0, -2, 1);
        noticeTitleParams.leftMargin = dp(8);
        noticeHeader.addView(noticeTitle, noticeTitleParams);
        add(shareNotice, noticeHeader, 0, 0);
        shareState = text("", 12, MUTED, false);
        shareState.setLineSpacing(dp(3), 1f);
        add(shareNotice, shareState, 7, 0);
        resumeCapture = button("重新授权屏幕", BUTTON_PRIMARY);
        resumeCapture.setOnClickListener(view -> requestResumeConsent());
        add(shareNotice, resumeCapture, 11, 0);
        shareNotice.setVisibility(View.GONE);
        add(shareView, shareNotice, 12, 0);

        LinearLayout strip = new LinearLayout(this);
        strip.setOrientation(LinearLayout.HORIZONTAL);
        strip.setBackground(round(SURFACE, 18, HAIR_STRONG));
        strip.setPadding(0, 0, 0, 0);
        shareQuality = specCell(strip, "清晰度", 0);
        shareCap = specCell(strip, "帧率上限", 1);
        shareTransport = specCell(strip, "连接方式", 2);
        add(shareView, strip, 14, 0);
        shareTls = mono("", 11, FAINT);
        shareTls.setGravity(Gravity.CENTER);
        add(shareView, shareTls, 8, 4);
        certificate = mono("", 11, FAINT);
        certificate.setVisibility(View.GONE);

        touchTile = new LinearLayout(this);
        touchTile.setOrientation(LinearLayout.VERTICAL);
        touchTile.setPadding(dp(15), dp(14), dp(15), dp(14));
        touchTile.setBackground(round(SURFACE, 22, HAIR_STRONG));
        LinearLayout touchRow = new LinearLayout(this);
        touchRow.setGravity(Gravity.CENTER_VERTICAL);
        touchRow.addView(glyphBox(PlatinumUi.GlyphDrawable.TOUCH, INK),
                new LinearLayout.LayoutParams(dp(40), dp(40)));
        LinearLayout touchCopy = new LinearLayout(this);
        touchCopy.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams touchCopyParams = new LinearLayout.LayoutParams(0, -2, 1);
        touchCopyParams.leftMargin = dp(11);
        touchTitle = text("允许本次电脑单指触控", 14, INK, true);
        touchCopy.addView(touchTitle, new LinearLayout.LayoutParams(-1, -2));
        touchSubtitle = text("共享开关与无障碍服务需同时满足", 11, FAINT, false);
        touchCopy.addView(touchSubtitle, new LinearLayout.LayoutParams(-1, -2));
        touchRow.addView(touchCopy, touchCopyParams);
        shareControlSwitch = new Switch(this);
        styleSwitch(shareControlSwitch, false);
        shareControlSwitch.setOnCheckedChangeListener((button, checked) -> {
            if (!syncingControl) {
                MirrorService.setControlPreference(this, checked);
                draw();
            }
        });
        touchRow.addView(shareControlSwitch);
        add(touchTile, touchRow, 0, 0);
        accessibilityShareView = text("", 11, MUTED, false);
        accessibilityShareView.setLineSpacing(dp(2), 1f);
        add(touchTile, accessibilityShareView, 9, 0);
        accessibilityAction = button("打开无障碍设置", BUTTON_SECONDARY);
        accessibilityAction.setTextSize(12);
        accessibilityAction.setMinHeight(dp(38));
        accessibilityAction.setMinimumHeight(dp(38));
        accessibilityAction.setOnClickListener(view -> promptAccessibility());
        add(touchTile, accessibilityAction, 9, 0);
        add(shareView, touchTile, 14, 0);

        audioTile = new LinearLayout(this);
        audioTile.setOrientation(LinearLayout.VERTICAL);
        audioTile.setPadding(dp(15), dp(14), dp(15), dp(14));
        audioTile.setBackground(round(SURFACE, 22, HAIR_STRONG));
        LinearLayout audioRow = new LinearLayout(this);
        audioRow.setGravity(Gravity.CENTER_VERTICAL);
        audioRow.addView(glyphBox(PlatinumUi.GlyphDrawable.AUDIO, INK),
                new LinearLayout.LayoutParams(dp(40), dp(40)));
        LinearLayout audioCopy = new LinearLayout(this);
        audioCopy.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams audioCopyParams = new LinearLayout.LayoutParams(0, -2, 1);
        audioCopyParams.leftMargin = dp(11);
        audioTitle = text("允许本次共享媒体声音", 14, INK, true);
        audioCopy.addView(audioTitle, new LinearLayout.LayoutParams(-1, -2));
        audioSubtitle = text("仅媒体/游戏声音，不采集麦克风", 11, FAINT, false);
        audioCopy.addView(audioSubtitle, new LinearLayout.LayoutParams(-1, -2));
        audioRow.addView(audioCopy, audioCopyParams);
        audioBars = new PlatinumUi.AudioBars(this);
        LinearLayout.LayoutParams barsParams = new LinearLayout.LayoutParams(dp(28), dp(24));
        barsParams.leftMargin = dp(4);
        audioRow.addView(audioBars, barsParams);
        audioSwitch = new Switch(this);
        styleSwitch(audioSwitch, false);
        audioSwitch.setOnCheckedChangeListener((button,checked)->{
            if(syncingControl)return;
            MirrorService sharing=MirrorService.audioSession();
            if(sharing==null)return;
            if(checked&&checkSelfPermission(android.Manifest.permission.RECORD_AUDIO)!=android.content.pm.PackageManager.PERMISSION_GRANTED){
                pendingAudio=sharing;
                requestPermissions(new String[]{android.Manifest.permission.RECORD_AUDIO},701);
            }else {
                sharing.allowAudio(checked);
                draw();
            }
        });
        audioRow.addView(audioSwitch);
        add(audioTile, audioRow, 0, 0);
        audioHint = text("开启后系统会请求录音权限，仅共享允许采集的媒体/游戏声音，不采集麦克风。在电脑设置中选择电脑播放。",
                11, FAINT, false);
        add(audioTile, audioHint, 8, 0);
        add(shareView, audioTile, 12, 0);

        LinearLayout diagnostic = card(15, SURFACE, HAIR_STRONG, 18);
        add(shareView, diagnostic, 14, 0);
        LinearLayout diagHeader = new LinearLayout(this);
        diagHeader.setGravity(Gravity.CENTER_VERTICAL);
        diagHeader.addView(text("连接诊断", 13, MUTED, true),
                new LinearLayout.LayoutParams(0, -2, 1));
        final TextView diagToggle = text("展开", 11, MUTED, true);
        diagHeader.addView(diagToggle);
        add(diagnostic, diagHeader, 0, 0);
        shareDiagnostic = mono("", 11, MUTED);
        shareDiagnostic.setLineSpacing(dp(3), 1f);
        shareDiagnostic.setVisibility(View.GONE);
        add(diagnostic, shareDiagnostic, 8, 0);
        diagHeader.setOnClickListener(view -> {
            boolean show = shareDiagnostic.getVisibility() != View.VISIBLE;
            shareDiagnostic.setVisibility(show ? View.VISIBLE : View.GONE);
            diagToggle.setText(show ? "收起" : "展开");
        });

        TextView privacyNote = text("锁屏只会暂停画面与触控。断开连接会结束本次共享并作废配对码。",
                11, FAINT, false);
        privacyNote.setLineSpacing(dp(3), 1f);
        add(shareView, privacyNote, 12, 2);
        enableNotifications = button("允许在通知栏断开连接", BUTTON_SECONDARY);
        enableNotifications.setOnClickListener(view -> {
            if (Build.VERSION.SDK_INT >= 33) {
                requestPermissions(new String[]{android.Manifest.permission.POST_NOTIFICATIONS},
                        SHARE_NOTIFICATIONS);
            }
        });
        add(shareView, enableNotifications, 12, 0);
    }

    private int dp(float value) {
        return PlatinumUi.dp(this, value);
    }

    private TextView text(String value, int size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(Typeface.create(bold ? "sans-serif-medium" : "sans-serif", Typeface.NORMAL));
        view.setLineSpacing(dp(3), 1f);
        return view;
    }

    private TextView mono(String value, int size, int color) {
        TextView view = text(value, size, color, false);
        view.setTypeface(Typeface.create("monospace", Typeface.NORMAL));
        view.setFontFeatureSettings("tnum");
        return view;
    }

    private TextView section(String value) {
        TextView view = text(value, 10, FAINT, true);
        view.setLetterSpacing(.08f);
        return view;
    }

    private TextView pill(String value, int background, int foreground) {
        TextView view = text(value, 11, foreground, true);
        view.setGravity(Gravity.CENTER);
        view.setPadding(dp(10), dp(6), dp(10), dp(6));
        view.setBackground(round(background, 99, 0));
        return view;
    }

    private GradientDrawable round(int color, int radius, int border) {
        return PlatinumUi.round(this, color, radius, border);
    }

    private GradientDrawable circle(int color) {
        return PlatinumUi.circle(this, color, 0);
    }

    private void addAfter(LinearLayout parent, View child, int margin) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-2, -2);
        params.leftMargin = dp(margin);
        parent.addView(child, params);
    }

    private ImageView glyphImage(int kind, int color) {
        ImageView view = new ImageView(this);
        view.setImageDrawable(new PlatinumUi.GlyphDrawable(this, kind, color));
        view.setScaleType(ImageView.ScaleType.CENTER_INSIDE);
        view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        return view;
    }

    private ImageView glyphBox(int kind, int color) {
        ImageView view = glyphImage(kind, color);
        view.setPadding(dp(9), dp(9), dp(9), dp(9));
        view.setBackground(round(SHELF, 14, 0));
        return view;
    }

    private ImageView iconButton(int kind, String description, int glyphColor, int background, int border) {
        ImageView view = glyphImage(kind, glyphColor);
        view.setPadding(dp(8), dp(8), dp(8), dp(8));
        view.setBackground(PlatinumUi.surfaceRipple(this, round(background, 99, border), 99, false));
        view.setContentDescription(description);
        view.setClickable(true);
        view.setFocusable(true);
        return view;
    }

    private LinearLayout.LayoutParams add(LinearLayout parent, View child, int top, int horizontal) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(top);
        params.leftMargin = dp(horizontal);
        params.rightMargin = dp(horizontal);
        parent.addView(child, params);
        return params;
    }

    private void addEqual(LinearLayout parent, View child, int index) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, -2, 1);
        params.leftMargin = index == 0 ? 0 : dp(3);
        params.rightMargin = index == 2 ? 0 : dp(3);
        parent.addView(child, params);
    }

    private void addSegment(LinearLayout parent, View child, int index) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(0, -2, 1);
        params.leftMargin = index == 0 ? 0 : dp(2);
        params.rightMargin = index == 2 ? 0 : dp(2);
        parent.addView(child, params);
    }

    private LinearLayout card(int padding, int background, int border, int radius) {
        LinearLayout view = new LinearLayout(this);
        view.setOrientation(LinearLayout.VERTICAL);
        view.setPadding(dp(padding), dp(padding), dp(padding), dp(padding));
        view.setBackground(round(background, radius, border));
        return view;
    }

    private Button button(String label, int style) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(label);
        button.setTextSize(14);
        button.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        int normal = style == BUTTON_PRIMARY ? Color.WHITE
                : style == BUTTON_DANGER ? RED : INK;
        button.setTextColor(new ColorStateList(
                new int[][]{new int[]{-android.R.attr.state_enabled}, new int[]{}},
                new int[]{FAINT, normal}));
        button.setMinHeight(dp(48));
        button.setStateListAnimator(null);
        button.setPadding(dp(14), dp(8), dp(14), dp(8));
        button.setBackground(PlatinumUi.buttonBackground(this, style, true));
        return button;
    }

    private void setIslandCopy(Button button, String title, String subtitle) {
        SpannableStringBuilder value = new SpannableStringBuilder(title);
        value.setSpan(new StyleSpan(Typeface.BOLD), 0, title.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        int split = value.length();
        value.append("\n").append(subtitle);
        value.setSpan(new RelativeSizeSpan(.78f), split + 1, value.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        value.setSpan(new ForegroundColorSpan(FAINT), split + 1, value.length(), Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        button.setText(value);
    }

    private Button islandButton(String title, String subtitle, int glyph) {
        Button button = button("", BUTTON_GHOST);
        button.setGravity(Gravity.CENTER);
        button.setTextSize(11);
        button.setIncludeFontPadding(false);
        button.setCompoundDrawablesWithIntrinsicBounds(
                null, new PlatinumUi.GlyphDrawable(this, glyph, INK), null, null);
        button.setCompoundDrawablePadding(dp(4));
        button.setPadding(dp(4), dp(8), dp(4), dp(8));
        button.setMinHeight(dp(68));
        button.setMinimumHeight(dp(68));
        setIslandCopy(button, title, subtitle);
        return button;
    }

    private Button optionButton(String label) {
        Button button = new Button(this);
        button.setAllCaps(false);
        button.setText(label);
        button.setTextSize(13);
        button.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        button.setMinHeight(dp(40));
        button.setMinimumHeight(dp(40));
        button.setStateListAnimator(null);
        button.setPadding(dp(5), dp(4), dp(5), dp(4));
        button.setBackground(PlatinumUi.buttonBackground(this, BUTTON_GHOST, true));
        return button;
    }

    private void styleSwitch(Switch view, boolean dark) {
        int[][] states = {new int[]{-android.R.attr.state_checked}, new int[]{}};
        view.setThumbTintList(new ColorStateList(states,
                new int[]{dark ? 0xFFB8BEC9 : FAINT, Color.WHITE}));
        view.setTrackTintList(new ColorStateList(states,
                new int[]{dark ? 0x33FFFFFF : RECESS, dark ? 0xFF4E5563 : GRAPHITE}));
    }

    private void updateOptionButtons() {
        String quality = MirrorService.qualityPreferred(this);
        int fps = MirrorService.fpsPreferred(this);
        for (int i = 0; i < qualityButtons.length; i++) {
            Button button = qualityButtons[i];
            if (button == null) continue;
            boolean on = QUALITIES[i].equals(quality);
            button.setTextColor(on ? Color.WHITE : MUTED);
            button.setBackground(on ? PlatinumUi.obsidian(this, 11)
                    : round(Color.TRANSPARENT, 11, 0));
        }
        for (int i = 0; i < frameButtons.length; i++) {
            Button button = frameButtons[i];
            if (button == null) continue;
            boolean on = FRAMES[i] == fps;
            button.setTextColor(on ? Color.WHITE : MUTED);
            button.setBackground(on ? PlatinumUi.obsidian(this, 11)
                    : round(Color.TRANSPARENT, 11, 0));
        }
    }

    private TextView specCell(LinearLayout parent, String label, int index) {
        LinearLayout cell = new LinearLayout(this);
        cell.setOrientation(LinearLayout.VERTICAL);
        cell.setPadding(dp(12), dp(11), dp(10), dp(11));
        add(cell, text(label, 10, FAINT, false), 0, 0);
        TextView value = text("—", 12, INK, true);
        value.setMaxLines(2);
        add(cell, value, 4, 0);
        parent.addView(cell, new LinearLayout.LayoutParams(0, dp(64), 1));
        if (index < 2) {
            View divider = new View(this);
            divider.setBackgroundColor(HAIR);
            LinearLayout.LayoutParams dividerParams =
                    new LinearLayout.LayoutParams(dp(1), dp(64));
            parent.addView(divider, dividerParams);
        }
        return value;
    }

    private void refreshTiles() {
        if (audioTile == null || touchTile == null) return;
        boolean audioOn = audioSwitch.isChecked();
        boolean touchOn = shareControlSwitch.isChecked();
        int state = (audioOn ? 1 : 0) | (touchOn ? 2 : 0);
        if (state == tileStyleState) return;
        tileStyleState = state;

        audioTile.setBackground(audioOn ? PlatinumUi.obsidian(this, 22)
                : round(SURFACE, 22, HAIR_STRONG));
        audioTitle.setTextColor(audioOn ? ON_DARK : INK);
        audioSubtitle.setTextColor(audioOn ? ON_DARK_MUTED : FAINT);
        audioHint.setTextColor(audioOn ? ON_DARK_MUTED : FAINT);
        styleSwitch(audioSwitch, audioOn);
        audioBars.setActive(audioOn, audioOn ? 0xFFD5B06A : FAINT);

        touchTile.setBackground(touchOn ? PlatinumUi.obsidian(this, 22)
                : round(SURFACE, 22, HAIR_STRONG));
        touchTitle.setTextColor(touchOn ? ON_DARK : INK);
        touchSubtitle.setTextColor(touchOn ? ON_DARK_MUTED : FAINT);
        accessibilityShareView.setTextColor(touchOn ? ON_DARK_MUTED : MUTED);
        styleSwitch(shareControlSwitch, touchOn);
        accessibilityAction.setTextColor(touchOn ? ON_DARK : INK);
        accessibilityAction.setBackground(touchOn
                ? PlatinumUi.surfaceRipple(this, round(0x1AFFFFFF, 12, 0x33FFFFFF), 12, true)
                : PlatinumUi.buttonBackground(this, BUTTON_SECONDARY, true));
    }

    private LinearLayout buildSettingsBody() {
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);

        Switch ask = new Switch(this);
        ask.setText("每次连接前询问");
        ask.setTextColor(INK);
        ask.setTextSize(14);
        styleSwitch(ask, false);
        ask.setChecked(LanDiscovery.askBeforeConnect(this));
        ask.setOnCheckedChangeListener((button, checked) ->
                getSharedPreferences("sharing_preferences", MODE_PRIVATE).edit()
                        .putBoolean("ask_before_connect", checked).apply());
        add(body, ask, 0, 1);
        add(body, text("开启后，电脑发起投屏或直控时需在本机确认，请保持轻投屏在前台。首次配对和系统共享授权始终需要确认。",
                11, MUTED, false), 6, 1);
        Button forget = button("忘记已配对的电脑", BUTTON_SECONDARY);
        forget.setOnClickListener(view -> {
            getSharedPreferences("trusted_computers", MODE_PRIVATE).edit().clear().apply();
            forget.setText("下次局域网连接需重新确认");
            forget.setEnabled(false);
        });
        add(body, forget, 8, 1);
        add(body, section("共享画质"), 18, 1);
        LinearLayout qualities = new LinearLayout(this);
        qualities.setOrientation(LinearLayout.HORIZONTAL);
        qualities.setPadding(dp(4), dp(4), dp(4), dp(4));
        qualities.setBackground(round(RECESS, 14, 0));
        for (int i = 0; i < QUALITIES.length; i++) {
            final int index = i;
            Button choice = optionButton(QUALITY_LABELS[i]);
            choice.setOnClickListener(view -> {
                MirrorService.setStreamPreference(this, QUALITIES[index],
                        MirrorService.fpsPreferred(this));
                updateOptionButtons();
            });
            qualityButtons[i] = choice;
            addSegment(qualities, choice, i);
        }
        add(body, qualities, 8, 0);
        add(body, text("原始优先保持屏幕分辨率；其他档位为编码上限。", 11, FAINT, false), 6, 1);

        add(body, section("帧率上限（fps）"), 18, 1);
        LinearLayout frames = new LinearLayout(this);
        frames.setOrientation(LinearLayout.HORIZONTAL);
        frames.setPadding(dp(4), dp(4), dp(4), dp(4));
        frames.setBackground(round(RECESS, 14, 0));
        for (int i = 0; i < FRAMES.length; i++) {
            final int index = i;
            Button choice = optionButton(String.valueOf(FRAMES[index]));
            choice.setOnClickListener(view -> {
                MirrorService.setStreamPreference(this, MirrorService.qualityPreferred(this),
                        FRAMES[index]);
                updateOptionButtons();
            });
            frameButtons[i] = choice;
            addSegment(frames, choice, i);
        }
        add(body, frames, 8, 0);
        add(body, text("帧率是编码上限，不代表实际达到的帧率。", 11, FAINT, false), 6, 1);

        View divider = new View(this);
        divider.setBackgroundColor(HAIR);
        add(body, divider, 18, 0).height = dp(1);

        LinearLayout diagHeader = new LinearLayout(this);
        diagHeader.setGravity(Gravity.CENTER_VERTICAL);
        diagHeader.addView(text("连接诊断", 13, MUTED, true),
                new LinearLayout.LayoutParams(0, -2, 1));
        final TextView diagToggle = text("展开", 11, MUTED, true);
        diagHeader.addView(diagToggle);
        add(body, diagHeader, 14, 0);
        diagnosticsView = mono("", 11, MUTED);
        diagnosticsView.setLineSpacing(dp(3), 1f);
        diagnosticsView.setText(MirrorService.diagnostic
                + "\n证书指纹 " + fingerprint(MirrorService.tlsFingerprint));
        diagnosticsView.setVisibility(View.GONE);
        add(body, diagnosticsView, 8, 0);
        diagHeader.setOnClickListener(view -> {
            boolean show = diagnosticsView.getVisibility() != View.VISIBLE;
            diagnosticsView.setVisibility(show ? View.VISIBLE : View.GONE);
            diagToggle.setText(show ? "收起" : "展开");
        });

        updateOptionButtons();
        return body;
    }

    private void showSettingsSheet() {
        settingsDialog = showSheet("连接、画质与诊断", buildSettingsBody(), 0.78f, null);
        settingsDialog.setOnDismissListener(dialog -> settingsDialog = null);
    }

    private LinearLayout buildComputerCodeBody() {
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        add(body, text("粘贴电脑端「扫码连接」里复制的完整配对码。仅在本机校验，不上传、不保存。",
                12, MUTED, false), 0, 1);

        pairField = new EditText(this);
        pairField.setSingleLine(true);
        pairField.setSaveEnabled(false);
        pairField.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD
                | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        pairField.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        pairField.setImeOptions(EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING
                | EditorInfo.IME_ACTION_DONE);
        pairField.setTextColor(INK);
        pairField.setHintTextColor(FAINT);
        pairField.setTextSize(12);
        pairField.setTypeface(Typeface.create("monospace", Typeface.NORMAL));
        pairField.setHint("CP03R| 开头的完整电脑配对码");
        pairField.setBackground(round(LIGHT, 14, HAIR_STRONG));
        pairField.setPadding(dp(12), dp(10), dp(12), dp(10));
        pairField.setMinHeight(dp(54));
        pairField.setFilters(new InputFilter[]{new InputFilter.LengthFilter(256)});
        add(body, pairField, 12, 0);

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button clip = button("从剪贴板粘贴", BUTTON_SECONDARY);
        clip.setOnClickListener(view -> pasteIntoPairField());
        addSegment(actions, clip, 0);
        connectButton = button("核验指纹并连接", BUTTON_PRIMARY);
        connectButton.setOnClickListener(view -> confirmComputerCode());
        addSegment(actions, connectButton, 1);
        add(body, actions, 12, 0);

        pairField.setOnEditorActionListener((view, action, event) -> {
            if (action == EditorInfo.IME_ACTION_DONE) {
                confirmComputerCode();
                return true;
            }
            return false;
        });
        pastePanel = body;
        return body;
    }

    private void showComputerCodeSheet() {
        computerCodeDialog = showSheet("粘贴电脑配对码", buildComputerCodeBody(), 0.62f, null);
        computerCodeDialog.setOnDismissListener(dialog -> computerCodeDialog = null);
    }

    private void pasteIntoPairField() {
        if (pairField == null) return;
        try {
            ClipboardManager manager = getSystemService(ClipboardManager.class);
            ClipData data = manager == null ? null : manager.getPrimaryClip();
            CharSequence raw = data == null || data.getItemCount() == 0
                    ? null : data.getItemAt(0).coerceToText(this);
            if (raw == null || raw.length() > 256) {
                pairField.setError("剪贴板里没有可用的电脑配对码。");
                return;
            }
            String candidate = raw.toString().trim();
            ReversePair.parse(candidate);
            pairField.setText(candidate);
            pairField.setSelection(candidate.length());
            pairField.setError(null);
        } catch (IllegalArgumentException error) {
            pairField.setError("剪贴板内容不是完整的 CP03R 配对码。");
        } catch (RuntimeException ignored) {
            pairField.setError("无法读取剪贴板，请手动粘贴。");
        }
    }

    private boolean copyInvitationToClipboard(String value) {
        try {
            ClipboardManager clipboard = getSystemService(ClipboardManager.class);
            if (clipboard == null) return false;
            ClipData item = ClipData.newPlainText("轻投屏配对码", value);
            PersistableBundle extra = new PersistableBundle();
            extra.putBoolean("android.content.extra.IS_SENSITIVE", true);
            extra.putBoolean(CLIP_MARKER, true);
            item.getDescription().setExtras(extra);
            clipboard.setPrimaryClip(item);
            ui.postDelayed(() -> clearOwnedClipboard(value), MirrorService.INVITATION_TTL);
            return true;
        } catch (RuntimeException error) {
            return false;
        }
    }

    private void showInvitationSheet(final String value) {
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);

        LinearLayout codeCard = new LinearLayout(this);
        codeCard.setOrientation(LinearLayout.VERTICAL);
        codeCard.setPadding(dp(15), dp(14), dp(15), dp(14));
        codeCard.setBackground(round(LIGHT, 18, HAIR_STRONG));
        codeCard.addView(text("手机配对码 CP02", 11, MUTED, true),
                new LinearLayout.LayoutParams(-1, -2));
        cp02CodeView = mono(value, 15, INK);
        cp02CodeView.setTextIsSelectable(true);
        cp02CodeView.setHorizontallyScrolling(false);
        cp02CodeView.setLineSpacing(dp(3), 1f);
        add(codeCard, cp02CodeView, 7, 0);
        add(body, codeCard, 6, 0);

        final TextView inviteStatus = text("", 11, FAINT, false);
        add(body, inviteStatus, 9, 1);
        if (copyInvitationToClipboard(value)) {
            inviteStatus.setText("已复制到剪贴板；90 秒内有效，仅用于本次本地配对。");
        } else {
            inviteStatus.setText("90 秒内有效，仅用于本次本地配对。");
        }

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button copy = button("复制配对码", BUTTON_SECONDARY);
        copy.setOnClickListener(view -> {
            boolean ok = copyInvitationToClipboard(value);
            inviteStatus.setText(ok ? "已复制到剪贴板；90 秒内有效。"
                    : "未能写入剪贴板，请选择上方配对码手动复制。");
        });
        addSegment(actions, copy, 0);
        Button close = button("关闭", BUTTON_GHOST);
        close.setOnClickListener(view -> {
            Dialog dialog = cp02Dialog;
            cp02Dialog = null;
            if (dialog != null) dialog.dismiss();
        });
        addSegment(actions, close, 1);
        Button go = button("继续共享", BUTTON_PRIMARY);
        go.setOnClickListener(view -> {
            cp02Continuing = true;
            Dialog dialog = cp02Dialog;
            cp02Dialog = null;
            if (dialog != null) dialog.dismiss();
            cp02Continuing = false;
            begin(null);
        });
        addSegment(actions, go, 2);
        add(body, actions, 14, 0);
        add(body, text("继续后会打开系统屏幕共享确认。配对码不会保存到磁盘。", 11, FAINT, false),
                10, 1);

        cp02Dialog = showSheet("手机出码 CP02", body, 0.68f, null);
        cp02Dialog.setOnDismissListener(dialog -> {
            if (cp02Dialog == dialog) cp02Dialog = null;
            if (!cp02Continuing && invitation != null) abandonInvitation();
        });
    }

    private void abandonInvitation() {
        String value = invitation;
        invitation = null;
        if (value != null) {
            MirrorService.expireInvitation(value);
            clearOwnedClipboard(value);
        }
        if (!MirrorService.active && preparingView != null) {
            preparingView.setText("配对码已失效，可重新生成。");
            preparingView.setVisibility(View.VISIBLE);
        }
        draw();
    }

    private Dialog showSheet(CharSequence title, View body, float fraction,
                             DialogInterface.OnCancelListener cancelListener) {
        final Dialog dialog = new Dialog(this);
        dialog.requestWindowFeature(Window.FEATURE_NO_TITLE);
        LinearLayout sheet = new LinearLayout(this);
        sheet.setOrientation(LinearLayout.VERTICAL);
        sheet.setBackground(PlatinumUi.roundTop(this, SURFACE, 28));
        sheet.setPadding(dp(20), dp(10), dp(20), dp(22));

        View handle = new View(this);
        handle.setBackground(round(RECESS, 2, 0));
        LinearLayout.LayoutParams handleParams =
                new LinearLayout.LayoutParams(dp(38), dp(4));
        handleParams.gravity = Gravity.CENTER_HORIZONTAL;
        handleParams.bottomMargin = dp(12);
        sheet.addView(handle, handleParams);

        if (title != null && title.length() > 0) {
            LinearLayout head = new LinearLayout(this);
            head.setGravity(Gravity.CENTER_VERTICAL);
            head.addView(text(title.toString(), 18, INK, true),
                    new LinearLayout.LayoutParams(0, -2, 1));
            ImageView close = iconButton(PlatinumUi.GlyphDrawable.CLOSE,
                    "关闭弹层", INK, LIGHT, 0);
            close.setOnClickListener(view -> dialog.dismiss());
            head.addView(close, new LinearLayout.LayoutParams(dp(38), dp(38)));
            LinearLayout.LayoutParams headParams = new LinearLayout.LayoutParams(-1, -2);
            headParams.bottomMargin = dp(12);
            sheet.addView(head, headParams);
        }

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(false);
        scroll.setClipToPadding(false);
        scroll.addView(body, new ScrollView.LayoutParams(-1, -2));
        sheet.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1));
        sheet.setLayoutParams(new ViewGroup.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        dialog.setContentView(sheet);
        dialog.setCanceledOnTouchOutside(true);
        dialog.setCancelable(true);
        if (cancelListener != null) dialog.setOnCancelListener(cancelListener);

        Window window = dialog.getWindow();
        if (window != null) {
            window.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            window.addFlags(WindowManager.LayoutParams.FLAG_DIM_BEHIND);
            window.setDimAmount(.32f);
            window.setGravity(Gravity.BOTTOM);
            window.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        }
        dialog.show();
        if (window != null) {
            int height = Math.round(getResources().getDisplayMetrics().heightPixels * fraction);
            window.setLayout(WindowManager.LayoutParams.MATCH_PARENT, height);
        }
        return dialog;
    }

    private boolean isRemembered(String address) {
        return getSharedPreferences("sharing_preferences", MODE_PRIVATE)
                .getBoolean("nearby_trusted_" + address.replace('.', '_'), false);
    }

    private void rememberNearby(String address) {
        getSharedPreferences("sharing_preferences", MODE_PRIVATE).edit()
                .putBoolean("nearby_trusted_" + address.replace('.', '_'), true)
                .apply();
    }

    private static String qualityLabel(String value) {
        if ("4k".equals(value)) return "4K";
        if ("2k".equals(value)) return "2K";
        if ("1080p".equals(value)) return "1080p";
        if ("720p".equals(value)) return "720p";
        return "原始分辨率";
    }

    private void generateAndShare() {
        if (preparing || MirrorService.active || invitation != null) return;
        preparing = true;
        preparingView.setText("正在选择同网接口并准备本地 TLS…");
        preparingView.setVisibility(View.VISIBLE);
        draw();
        MirrorService.prepareInvitation(this, value -> {
            preparing = false;
            if (isFinishing() || isDestroyed() || !hasWindowFocus() || value == null) {
                MirrorService.expireInvitation(value);
                if (!isDestroyed()) {
                    preparingView.setText("未生成配对码，请确认连接 Wi‑Fi 后重试。");
                    draw();
                }
                return;
            }
            invitation = value;
            preparingView.setText("配对码已准备好，请在底部弹层确认是否继续共享。");
            draw();
            showInvitationSheet(value);
        });
    }

    private void clearOwnedClipboard(String value) {
        if (!hasWindowFocus()) {
            clipboardCleanup = value;
            return;
        }
        try {
            ClipboardManager clipboard = getSystemService(ClipboardManager.class);
            ClipData clip = clipboard == null ? null : clipboard.getPrimaryClip();
            if (clip == null || clip.getItemCount() != 1 || clip.getDescription().getExtras() == null
                    || !clip.getDescription().getExtras().getBoolean(CLIP_MARKER)) return;
            CharSequence current = clip.getItemAt(0).getText();
            if (current != null && value.contentEquals(current)) clipboard.clearPrimaryClip();
        } catch (RuntimeException ignored) {
        }
    }

    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if (focused && clipboardCleanup != null) {
            String code = clipboardCleanup;
            clipboardCleanup = null;
            clearOwnedClipboard(code);
        }
    }

    private void refreshNearby() {
        ui.removeCallbacks(nearbyRefreshTask);
        if (!refreshing || directBusy() || MirrorService.active || preparing || invitation != null || nearbyRequest != null
                || pendingCode != null || findingNearby) return;
        if (!unlocked()) {
            ui.postDelayed(nearbyRefreshTask, 1500);
            return;
        }
        String currentPresence = presence;
        findingNearby = true;
        final int generation = ++nearbyGeneration;
        nearbyStatus.setText("正在查找附近电脑…");
        nearbyRefresh.setEnabled(false);
        new Thread(() -> {
            List<LanDiscovery.Device> devices;
            try { devices = LanDiscovery.find(getApplicationContext(), currentPresence); }
            catch (Exception e) { devices = new ArrayList<>(); }
            final List<LanDiscovery.Device> found = devices;
            ui.post(() -> {
                if (generation != nearbyGeneration || isDestroyed()) return;
                findingNearby = false;
                nearbyRefresh.setEnabled(true);
                if (!refreshing || directBusy() || MirrorService.active || preparing || nearbyRequest != null || pendingCode != null) return;
                if (invitation != null || !unlocked()) {
                    ui.postDelayed(nearbyRefreshTask, 1500);
                    return;
                }
                for (LanDiscovery.Device device : found) {
                    if (!device.invite.isEmpty()) {
                        connectNearby(device);
                        return;
                    }
                }
                nearbyList.removeAllViews();
                if(found.isEmpty()) {
                    nearbyStatus.setText(MirrorService.currentLanAddress(this) == null
                            ? "请先连接 Wi-Fi。"
                            : "暂无电脑。请在同一局域网打开电脑轻投屏。");
                    LinearLayout empty = new LinearLayout(this);
                    empty.setOrientation(LinearLayout.VERTICAL);
                    empty.setGravity(Gravity.CENTER_HORIZONTAL);
                    empty.setPadding(dp(16), dp(18), dp(16), dp(18));
                    empty.setBackground(round(SURFACE, 18, HAIR));
                    empty.addView(glyphBox(PlatinumUi.GlyphDrawable.MONITOR, FAINT),
                            new LinearLayout.LayoutParams(dp(44), dp(44)));
                    TextView emptyTitle = text("还没有发现电脑", 14, INK, true);
                    emptyTitle.setGravity(Gravity.CENTER);
                    add(empty, emptyTitle, 10, 0).gravity = Gravity.CENTER_HORIZONTAL;
                    TextView emptyHint = text("确认电脑轻投屏正在运行，且两端局域网互通。",
                            11, FAINT, false);
                    emptyHint.setGravity(Gravity.CENTER);
                    emptyHint.setLineSpacing(dp(2), 1f);
                    add(empty, emptyHint, 4, 4);
                    add(nearbyList, empty, 8, 0);
                } else {
                    nearbyStatus.setText("轻点电脑卡片即可发起连接，无需扫码或输入配对码。");
                    for(LanDiscovery.Device device : found) {
                        nearbyList.addView(nearbyCard(device), nearbyCardParams());
                    }
                }
                ui.postDelayed(nearbyRefreshTask, 1400);
            });
        }, "clearphone-discovery").start();
    }

    private LinearLayout.LayoutParams nearbyCardParams() {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = dp(8);
        return params;
    }

    private View nearbyCard(final LanDiscovery.Device device) {
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setPadding(dp(12), dp(12), dp(12), dp(12));
        card.setBackground(PlatinumUi.surfaceRipple(this, round(SURFACE, 18, HAIR), 18, false));
        card.addView(glyphBox(PlatinumUi.GlyphDrawable.MONITOR, INK),
                new LinearLayout.LayoutParams(dp(42), dp(42)));

        LinearLayout copy = new LinearLayout(this);
        copy.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams copyParams = new LinearLayout.LayoutParams(0, -2, 1);
        copyParams.leftMargin = dp(11);
        copy.addView(text(device.name, 15, INK, true),
                new LinearLayout.LayoutParams(-1, -2));
        copy.addView(mono(device.address + " · 局域网", 11, FAINT),
                new LinearLayout.LayoutParams(-1, -2));
        card.addView(copy, copyParams);

        TextView badge = isRemembered(device.address)
                ? pill("曾连接", COPPER_SOFT, COPPER)
                : pill("可直连", LIGHT, MUTED);
        badge.setTextSize(10);
        badge.setPadding(dp(8), dp(4), dp(8), dp(4));
        card.addView(badge);
        card.setContentDescription("连接电脑 " + device.name + "，" + device.address);
        card.setOnClickListener(view -> connectNearby(device));
        return card;
    }

    private void cancelNearby() {
        if (nearbyDismissing) return;
        nearbyDismissing = true;
        LanDiscovery.Request request = nearbyRequest;
        nearbyRequest = null;
        if (request != null) {
            pendingCode = null;
            request.cancel();
        }
        presence = LanDiscovery.newRequestId();
        Dialog dialog = nearbyDialog;
        nearbyDialog = null;
        if (dialog != null) dialog.dismiss();
        nearbyApprovedCode = null;
        nearbyDevice = null;
        nearbyDismissing = false;
        if (refreshing && !isDestroyed()) ui.post(nearbyRefreshTask);
    }

    private void connectNearby(LanDiscovery.Device device) {
        if(!refreshing||directBusy()||!unlocked()||MirrorService.active||preparing||invitation!=null
                ||nearbyRequest!=null||pendingCode!=null)return;
        ui.removeCallbacks(nearbyRefreshTask);
        final String id=LanDiscovery.newRequestId();
        final LanDiscovery.Request request = new LanDiscovery.Request();
        nearbyRequest = request;
        nearbyDevice = device;
        nearbyApprovedCode = null;
        // Avoid flashing the approval sheet during a trusted handshake.
        ui.postDelayed(() -> {
            if (nearbyRequest == request && pendingCode == null && nearbyDialog == null && refreshing)
                showNearbySheet(device, id);
        }, 450);
        ui.postDelayed(() -> {
            if (nearbyRequest == request) cancelNearby();
        }, 80000);
        draw();
        new Thread(() -> {
            try {
                request.pair(getApplicationContext(),device,id,Build.MODEL,code -> ui.post(() -> {
                    if (nearbyRequest != request || isDestroyed()) return;
                    if (!refreshing || !unlocked() || MirrorService.active || directBusy()) {
                        cancelNearby();
                        return;
                    }
                    nearbyApprovedCode = code;
                    boolean known = !request.computerIdentity.isEmpty()
                            && getSharedPreferences("trusted_computers", MODE_PRIVATE)
                                    .getBoolean(request.computerIdentity, false);
                    if (known && (device.invite.isEmpty() || !LanDiscovery.askBeforeConnect(this))) {
                        continueNearby();
                        return;
                    }
                    if (nearbyDialog == null) showNearbySheet(device, id);
                    nearbySheetStatus.setText("电脑已允许连接。确认后将继续 Android 系统屏幕共享授权。");
                    nearbyPrimary.setEnabled(true);
                    draw();
                }));
            } catch (Exception ended) {
                android.util.Log.i("ClearPhone", "Nearby closed: " + ended.getClass().getSimpleName()
                        + " at " + (ended.getStackTrace().length > 0 ? ended.getStackTrace()[0] : "unknown"));
                ui.post(() -> {
                    if (nearbyRequest != request || isDestroyed()) return;
                    cancelNearby();
                    android.widget.Toast.makeText(this, "请求已取消、拒绝或超时。", android.widget.Toast.LENGTH_SHORT).show();
                    draw();
                });
            }
        },"clearphone-nearby-pair").start();
    }

    private void showNearbySheet(final LanDiscovery.Device device, final String id) {
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        add(body, text("核对电脑端显示的确认码是否与下方一致，再在电脑点「允许连接」。仅连接你信任的电脑。",
                12, MUTED, false), 0, 1);

        LinearLayout codeCard = new LinearLayout(this);
        codeCard.setOrientation(LinearLayout.VERTICAL);
        codeCard.setPadding(dp(16), dp(16), dp(16), dp(16));
        codeCard.setBackground(round(COPPER_SOFT, 18, COPPER_BORDER));
        TextView codeLabel = text("确认码", 10, COPPER, true);
        codeLabel.setGravity(Gravity.CENTER);
        codeCard.addView(codeLabel, new LinearLayout.LayoutParams(-1, -2));
        TextView code = mono(LanDiscovery.check(device.pin, id), 26, COPPER);
        code.setGravity(Gravity.CENTER);
        code.setLetterSpacing(.12f);
        add(codeCard, code, 8, 0);
        add(body, codeCard, 14, 0);

        nearbySheetStatus = text("等待电脑端显示确认码并允许连接…", 12, MUTED, false);
        add(body, nearbySheetStatus, 12, 1);

        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        nearbyClose = button(device.invite.isEmpty() ? "取消请求" : "拒绝", BUTTON_SECONDARY);
        nearbyClose.setOnClickListener(view -> cancelNearby());
        addSegment(actions, nearbyClose, 0);
        nearbyPrimary = button("确认并开始共享", BUTTON_PRIMARY);
        nearbyPrimary.setEnabled(false);
        nearbyPrimary.setOnClickListener(view -> continueNearby());
        addSegment(actions, nearbyPrimary, 1);
        add(body, actions, 14, 0);
        add(body, text("首次请核对确认码。记住设备后可直接进入系统共享授权，可在设置中开启每次询问。",
                11, FAINT, false), 10, 1);

        nearbyDialog = showSheet(device.invite.isEmpty() ? "连接 " + device.name : device.name + " 请求投屏",
                body, 0.64f, null);
        nearbyDialog.setOnDismissListener(dialog -> { if (dialog == nearbyDialog) cancelNearby(); });
    }

    private void continueNearby() {
        if (!refreshing || nearbyApprovedCode == null || nearbyRequest == null || !unlocked()) return;
        String approved = nearbyApprovedCode;
        nearbyApprovedCode = null;
        Dialog dialog = nearbyDialog;
        nearbyDialog = null;
        if (dialog != null) dialog.dismiss();
        begin(approved);
    }

    private void revealComputerCode() {
        if (MirrorService.active || preparing || invitation != null) return;
        showComputerCodeSheet();
    }

    private void confirmComputerCode() {
        if (MirrorService.active || preparing || invitation != null) return;
        if (pairField == null) return;
        String value = pairField.getText().toString().trim();
        try {
            ReversePair.parse(value);
        } catch (IllegalArgumentException error) {
            pairField.setError("请输入完整、有效的电脑配对码。");
            return;
        }
        pairField.setText("");
        InputMethodManager keyboard = getSystemService(InputMethodManager.class);
        if (keyboard != null) keyboard.hideSoftInputFromWindow(pairField.getWindowToken(), 0);
        Dialog dialog = computerCodeDialog;
        computerCodeDialog = null;
        if (dialog != null) dialog.dismiss();
        begin(value);
    }

    private void requestResumeConsent() {
        long ticket = MirrorService.resumeConsentTicket();
        MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
        if (ticket == 0 || manager == null || resumeTicket != 0) return;
        resumeTicket = ticket;
        startActivityForResult(manager.createScreenCaptureIntent(), RESUME_SCREEN);
    }

    private void begin(String value) {
        if (directBusy() || MirrorService.active) return;
        MediaProjectionManager manager = getSystemService(MediaProjectionManager.class);
        if (manager == null) return;
        pendingCode = value;
        Intent intent = manager.createScreenCaptureIntent();
        startActivityForResult(intent, value == null ? SCREEN : SCREEN_REVERSE);
    }

    private void promptAccessibility() {
        if (TouchService.available()) {
            startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS));
            return;
        }
        LinearLayout body = new LinearLayout(this);
        body.setOrientation(LinearLayout.VERTICAL);
        add(body, text("在“已下载的服务”里找到“轻投屏触控（ClearPhone）”并开启。",
                13, MUTED, false), 0, 1);
        add(body, text("若 Android 提示受限设置，请先在系统应用信息页右上角选择“允许受限设置”。启用后电脑端会自动恢复触控，无需重新连接。",
                12, FAINT, false), 10, 1);
        LinearLayout actions = new LinearLayout(this);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        Button cancel = button("取消", BUTTON_SECONDARY);
        addSegment(actions, cancel, 0);
        Button open = button("打开设置", BUTTON_PRIMARY);
        addSegment(actions, open, 1);
        add(body, actions, 16, 0);
        final Dialog dialog = showSheet("开启单指触控", body, 0.46f, null);
        cancel.setOnClickListener(view -> dialog.dismiss());
        open.setOnClickListener(view -> {
            dialog.dismiss();
            try {
                startActivity(new Intent(Settings.ACTION_ACCESSIBILITY_SETTINGS));
            } catch (RuntimeException ignored) {
            }
        });
    }

    @Override protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request == RESUME_SCREEN) {
            long ticket = resumeTicket;
            resumeTicket = 0;
            if (ticket != 0 && ticket == MirrorService.resumeConsentTicket()
                    && result == RESULT_OK && data != null) {
                startForegroundService(new Intent(this, MirrorService.class)
                        .setAction(MirrorService.RESUME_CAPTURE)
                        .putExtra("resumeTicket", ticket)
                        .putExtra("result", result)
                        .putExtra("permissionData", data));
            }
            draw();
            return;
        }
        if (request == SCAN_PC) {
            if (result == RESULT_OK && data != null && !MirrorService.active) {
                String value = data.getStringExtra(PairScanActivity.DATA);
                try {
                    ReversePair.parse(value);
                    begin(value);
                } catch (IllegalArgumentException ignored) {
                }
            }
            return;
        }
        if (request != SCREEN && request != SCREEN_REVERSE) return;
        cp02Continuing = false;
        String value = pendingCode;
        pendingCode = null;
        String invite = request == SCREEN ? invitation : null;
        invitation = null;
        if (result != RESULT_OK || data == null || !unlocked() || directBusy() || MirrorService.active
                || (request == SCREEN_REVERSE && value == null)
                || (request == SCREEN && !MirrorService.invitationIsPending(invite))) {
            if (nearbyRequest != null) cancelNearby();
            if (invite != null) {
                MirrorService.expireInvitation(invite);
                clearOwnedClipboard(invite);
                preparingView.setText("未共享，配对码已失效。");
            }
            draw();
            return;
        }
        if (nearbyRequest != null) {
            // The service opens its authenticated control socket before the held
            // discovery socket closes. Never close it at consent handoff.
            if (!nearbyRequest.computerIdentity.isEmpty())
                getSharedPreferences("trusted_computers", MODE_PRIVATE).edit()
                        .putBoolean(nearbyRequest.computerIdentity, true).apply();
            nearbyRequest = null;
            rememberNearby(nearbyDevice.address);
            nearbyDevice = null;
        }
        Intent service = new Intent(this, MirrorService.class)
                .putExtra("result", result)
                .putExtra("permissionData", data);
        if (value != null) service.putExtra("reverseCode", value);
        if (invite != null) service.putExtra("invitationCode", invite);
        startForegroundService(service);
        draw();
    }

    @Override public void onRequestPermissionsResult(int code,String[] permissions,int[] results){
        super.onRequestPermissionsResult(code,permissions,results);
        if(code!=701)return;
        MirrorService session=pendingAudio;pendingAudio=null;
        if(session!=null&&results.length>0&&results[0]==android.content.pm.PackageManager.PERMISSION_GRANTED)session.allowAudio(true);
    }
    @Override protected void onResume() {
        super.onResume();
        refreshing = true;
        boolean needsPermission = Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS)
                != android.content.pm.PackageManager.PERMISSION_GRANTED;
        enableNotifications.setVisibility(needsPermission ? View.VISIBLE : View.GONE);
        if (!MirrorService.active && invitation != null
                && !MirrorService.invitationIsPending(invitation)) {
            if (cp02Dialog != null) {
                cp02Continuing = true;
                Dialog dialog = cp02Dialog;
                cp02Dialog = null;
                dialog.dismiss();
                cp02Continuing = false;
            }
            abandonInvitation();
        }
        ui.removeCallbacks(refresh);
        ui.post(refresh);
        ui.post(nearbyRefreshTask);
    }

    @Override protected void onPause() {
        refreshing = false;
        DirectBridge.visibility(false, pendingCode != null || invitation != null);
        nearbyGeneration++;findingNearby=false;
        ui.removeCallbacks(nearbyRefreshTask);
        presence = LanDiscovery.newRequestId();
        if(nearbyRequest!=null && pendingCode==null)cancelNearby();
        ui.removeCallbacks(refresh);
        super.onPause();
    }

    @Override protected void onDestroy() {
        if (nearbyRequest != null) cancelNearby();
        if (nearbyDialog != null) {
            Dialog dialog = nearbyDialog;
            nearbyDialog = null;
            nearbyDismissing = true;
            dialog.dismiss();
            nearbyDismissing = false;
        }
        if (computerCodeDialog != null) {
            Dialog dialog = computerCodeDialog;
            computerCodeDialog = null;
            dialog.dismiss();
        }
        if (settingsDialog != null) {
            Dialog dialog = settingsDialog;
            settingsDialog = null;
            dialog.dismiss();
        }
        if (cp02Dialog != null) {
            cp02Continuing = true;
            Dialog dialog = cp02Dialog;
            cp02Dialog = null;
            dialog.dismiss();
            cp02Continuing = false;
        }
        super.onDestroy();
    }

    private void draw() {
        if (homeStatus == null || shareStatus == null) return;
        boolean active = MirrorService.active;
        boolean lanBusy = active || preparing || invitation != null || nearbyRequest != null || pendingCode != null;
        DirectBridge.visibility(refreshing && unlocked(), lanBusy);
        String next = DirectBridge.current();
        if (!directState.equals(next) && refreshing && !directBusy()) ui.post(nearbyRefreshTask);
        directState = next;
        directAction.setVisibility(!lanBusy && !next.isEmpty() ? View.VISIBLE : View.GONE);
        directAction.setEnabled(!"stop".equals(next));
        directReject.setVisibility(!lanBusy && "ask".equals(next) ? View.VISIBLE : View.GONE);
        switch (next) {
            case "ask": directAction.setText("允许已授权电脑发起 ADB 直控"); break;
            case "idle": directAction.setText("请求上次的电脑重新直控"); break;
            case "request": directAction.setText("取消直控请求"); break;
            case "stop": directAction.setText("等待电脑确认断开…"); break;
            default: directAction.setText("断开 ADB 直控");
        }
        if(wasSharing&&!active&&refreshing)ui.post(nearbyRefreshTask);
        wasSharing=active;
        homeView.setVisibility(active ? View.GONE : View.VISIBLE);
        shareView.setVisibility(active ? View.VISIBLE : View.GONE);
        stopButton.setVisibility(active ? View.VISIBLE : View.GONE);
        if (active) {
            if (preparingView != null) preparingView.setText("");
            if (computerCodeDialog != null) {
                Dialog dialog = computerCodeDialog;
                computerCodeDialog = null;
                dialog.dismiss();
            }
            if (nearbyDialog != null) {
                Dialog dialog = nearbyDialog;
                nearbyDialog = null;
                nearbyDismissing = true;
                dialog.dismiss();
                nearbyDismissing = false;
            }
            if (cp02Dialog != null) {
                cp02Continuing = true;
                Dialog dialog = cp02Dialog;
                cp02Dialog = null;
                dialog.dismiss();
                cp02Continuing = false;
            }
            if (settingsDialog != null) {
                Dialog dialog = settingsDialog;
                settingsDialog = null;
                dialog.dismiss();
            }
        }

        boolean accessibility = TouchService.available();
        boolean control = MirrorService.controlPreferred(this);
        syncingControl = true;
        MirrorService session=MirrorService.audioSession();
        audioSwitch.setEnabled(session!=null&&pendingAudio==null);
        audioSwitch.setChecked(session!=null&&session.audioAllowed());
        if (controlSwitch.isChecked() != control) controlSwitch.setChecked(control);
        if (shareControlSwitch.isChecked() != control) shareControlSwitch.setChecked(control);
        syncingControl = false;
        int accessState = accessibility ? 1 : 0;
        if (accessState != accessDotState) {
            accessDotState = accessState;
            accessStatusDot.setBackground(circle(accessibility ? GREEN : COPPER));
        }
        accessibilityView.setText(accessibility
                ? (control ? "轻投屏触控已开启" : "无障碍已开启 · 共享触控关闭")
                : "尚未开启 · 需授权无障碍服务");
        accessibilityShareView.setText(accessibility
                ? (control ? "触控已就绪：共享开关与无障碍服务均已满足"
                        : "触控未就绪：请开启「允许本次电脑单指触控」")
                : "触控未就绪：请在系统无障碍中开启「轻投屏触控」");
        refreshTiles();

        String ip = MirrorService.currentLanAddress(this);
        ipView.setText(ip == null ? "等待 Wi‑Fi 地址" : ip);
        if (diagnosticsView != null) {
            diagnosticsView.setText(MirrorService.diagnostic
                    + "\n证书指纹 " + fingerprint(MirrorService.tlsFingerprint));
        }
        updateOptionButtons();

        boolean inactive = !directBusy() && !active && !preparing && invitation == null && nearbyRequest == null && pendingCode == null;
        nearbyRefresh.setEnabled(inactive&&!findingNearby);
        scanButton.setEnabled(inactive);
        pasteButton.setEnabled(inactive);
        createButton.setEnabled(inactive);
        if (connectButton != null) connectButton.setEnabled(inactive);
        if (pairField != null) pairField.setEnabled(inactive);
        homeStatus.setText(preparing ? "正在准备"
                : invitation != null ? "等待确认" : "本机待连接");
        preparingView.setVisibility(preparing || invitation != null || preparingView.getText().length() > 0
                ? View.VISIBLE : View.GONE);
        if (createLabelPreparing != preparing) {
            createLabelPreparing = preparing;
            setIslandCopy(createButton, preparing ? "正在准备" : "手机出码",
                    preparing ? "本地 TLS" : "CP02");
        }
        String idleStatus = MirrorService.status == null ? "" : MirrorService.status.trim();
        stateView.setVisibility(idleStatus.isEmpty() || "未共享。".equals(idleStatus)
                ? View.GONE : View.VISIBLE);
        stateView.setText(MirrorService.status);

        boolean paused = MirrorService.pausedForLock;
        boolean grant = MirrorService.grantRequired;
        String tls = MirrorService.tlsNegotiated == null || MirrorService.tlsNegotiated.isEmpty()
                ? "TLS" : MirrorService.tlsNegotiated.replace("TLSv", "TLS ");
        shareStatus.setText(grant ? "● 等待授权" : paused ? "● 锁屏暂停" : "● 正在共享");
        shareStatus.setTextColor(grant || paused ? COPPER : GREEN);
        int statusStyle = grant || paused ? 1 : 0;
        if (statusStyle != shareStatusStyleState) {
            shareStatusStyleState = statusStyle;
            shareStatus.setBackground(round(statusStyle == 1 ? COPPER_SOFT : GREEN_SOFT, 99, 0));
        }
        ringStage.setAccent(grant || paused ? COPPER : GREEN);
        shareTitle.setText(grant ? "原电脑仍已配对"
                : paused ? "手机已锁屏 · 画面与控制暂停" : "正在共享到你的电脑");
        shareState.setText(grant
                ? "Android 结束了上一次采集。重新同意系统共享即可恢复，无需重新扫码或输码。"
                : paused ? "原电脑的加密认证通道仍在局域网保持中。锁屏期间不采集画面也不接受触控，解锁后自动恢复。"
                : MirrorService.status);
        shareNotice.setVisibility(grant || paused ? View.VISIBLE : View.GONE);
        shareDiagnostic.setText(MirrorService.diagnostic);
        long started = MirrorService.startedAt;
        long elapsed = started > 0 ? Math.max(0, (SystemClock.elapsedRealtime() - started) / 1000L) : 0;
        String clock = String.format(Locale.US, "%02d:%02d:%02d",
                elapsed / 3600, (elapsed / 60) % 60, elapsed % 60);
        shareTimer.setText(clock);
        shareTimerNote.setText(paused || grant ? "本地连接已保留 · 解锁后恢复" : "已持续 · 仅本地局域网");
        shareTimerNote.setTextColor(paused || grant ? COPPER : FAINT);
        String quality = MirrorService.qualityPreferred(this);
        int requested = MirrorService.fpsPreferred(this);
        shareQuality.setText(qualityLabel(quality));
        shareCap.setText(paused ? "已暂停" : MirrorService.activeFrameLimit > 0
                ? MirrorService.activeFrameLimit + " fps" : "准备中 · 上限 " + requested);
        shareTransport.setText("局域网 " + tls);
        shareTls.setText(MirrorService.tlsFingerprint == null || MirrorService.tlsFingerprint.isEmpty()
                ? "等待握手" : "证书 " + fingerprint(MirrorService.tlsFingerprint));
        certificate.setText(MirrorService.tlsFingerprint == null || MirrorService.tlsFingerprint.isEmpty()
                ? "证书固定在本次配对中" : "固定证书 " + fingerprint(MirrorService.tlsFingerprint));
        resumeCapture.setVisibility(grant ? View.VISIBLE : View.GONE);
        resumeCapture.setEnabled(resumeTicket == 0 && MirrorService.resumeConsentTicket() != 0);
        if (!grant) resumeTicket = 0;
    }

    private static String fingerprint(String value) {
        if (value == null || value.isEmpty()) return "等待握手";
        return value.length() > 20 ? value.substring(0, 10) + "…" + value.substring(value.length() - 10) : value;
    }
}
